// Win32 compatibility layer - audio output, wave files, joysticks, OpenGL, and shell dialogs
#include "User.h"
#include "ShlObj.h"
#include <AudioToolbox/AudioToolbox.h>
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>

//----------------------------------------------------------------------------------------------------------------------
// Audio output
//----------------------------------------------------------------------------------------------------------------------
namespace {
typedef void (CALLBACK* WaveOutCallbackFunction)(HWAVEOUT, UINT, DWORD_PTR, DWORD, DWORD);
struct WaveOutDevice
{
	AudioStreamBasicDescription format = {};
	AudioQueueRef queue = nullptr;
	WaveOutCallbackFunction callback = nullptr;
	DWORD_PTR instance = 0;
	std::mutex mutex;
	std::map<AudioQueueBufferRef, WAVEHDR*> playingBuffers;
	bool started = false; // Set once the queue has been started successfully
};
}

static void CompleteWaveBuffer(WaveOutDevice* device, WAVEHDR* header)
{
	header->dwFlags = (header->dwFlags & ~(DWORD)WHDR_INQUEUE) | WHDR_DONE;
	if (device->callback != nullptr) device->callback((HWAVEOUT)device, WOM_DONE, device->instance, 0, 0);
}

static void AudioQueueCallback(void* userData, AudioQueueRef queue, AudioQueueBufferRef buffer)
{
	WaveOutDevice* device = (WaveOutDevice*)userData;
	WAVEHDR* header = nullptr;
	{
		std::unique_lock<std::mutex> lock(device->mutex);
		auto entry = device->playingBuffers.find(buffer);
		if (entry == device->playingBuffers.end()) return;
		header = entry->second;
		device->playingBuffers.erase(entry);
	}
	AudioQueueFreeBuffer(queue, buffer);
	CompleteWaveBuffer(device, header);
}

static bool CreateAudioQueue(WaveOutDevice* device)
{
	device->started = false;
	if (AudioQueueNewOutput(&device->format, AudioQueueCallback, device, nullptr, nullptr, 0, &device->queue) == noErr) return true;
	device->queue = nullptr;
	return false;
}

UINT waveOutGetNumDevs() { return 1; }

MMRESULT waveOutGetDevCaps(UINT_PTR deviceID, WAVEOUTCAPS* capabilities, UINT)
{
	if ((deviceID != 0) && ((UINT)deviceID != WAVE_MAPPER)) return MMSYSERR_BADDEVICEID;
	*capabilities = {};
	wcscpy(capabilities->szPname, L"Default audio output");
	capabilities->wChannels = 2;
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutOpen(HWAVEOUT* result, UINT, const WAVEFORMATEX* format, DWORD_PTR callback, DWORD_PTR instance, DWORD flags)
{
	AudioStreamBasicDescription description = {};
	description.mFormatID = kAudioFormatLinearPCM;
	description.mFormatFlags = kAudioFormatFlagIsPacked | ((format->wBitsPerSample > 8)? kAudioFormatFlagIsSignedInteger: 0);
	description.mSampleRate = format->nSamplesPerSec;
	description.mChannelsPerFrame = format->nChannels;
	description.mBitsPerChannel = format->wBitsPerSample;
	description.mBytesPerFrame = format->nBlockAlign;
	description.mBytesPerPacket = format->nBlockAlign;
	description.mFramesPerPacket = 1;
	WaveOutDevice* device = new WaveOutDevice();
	device->callback = (flags == CALLBACK_FUNCTION)? (WaveOutCallbackFunction)callback: nullptr;
	device->instance = instance;
	device->format = description;
	if (!CreateAudioQueue(device))
	{
		delete device;
		return MMSYSERR_ERROR;
	}
	*result = (HWAVEOUT)device;
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutPrepareHeader(HWAVEOUT, WAVEHDR* header, UINT) { header->dwFlags |= WHDR_PREPARED; return MMSYSERR_NOERROR; }
MMRESULT waveOutUnprepareHeader(HWAVEOUT, WAVEHDR* header, UINT) { header->dwFlags &= ~(DWORD)WHDR_PREPARED; return MMSYSERR_NOERROR; }

MMRESULT waveOutWrite(HWAVEOUT handle, WAVEHDR* header, UINT)
{
	// If this fails, the caller still owns the buffer and the device is left as though this was never called, so playback
	// resumes with the next buffer that succeeds. There may be no audio output available for a while, such as when a
	// device is being disconnected.
	WaveOutDevice* device = (WaveOutDevice*)handle;
	if ((device->queue == nullptr) && !CreateAudioQueue(device)) return MMSYSERR_ERROR;
	AudioQueueBufferRef buffer;
	if (AudioQueueAllocateBuffer(device->queue, header->dwBufferLength, &buffer) != noErr) return MMSYSERR_ERROR;
	memcpy(buffer->mAudioData, header->lpData, header->dwBufferLength);
	buffer->mAudioDataByteSize = header->dwBufferLength;
	DWORD previousFlags = header->dwFlags;
	header->dwFlags = (header->dwFlags & ~(DWORD)WHDR_DONE) | WHDR_INQUEUE;
	{
		std::unique_lock<std::mutex> lock(device->mutex);
		device->playingBuffers[buffer] = header;
	}
	auto releaseBuffer = [&]
	{
		std::unique_lock<std::mutex> lock(device->mutex);
		device->playingBuffers.erase(buffer);
		header->dwFlags = previousFlags;
	};
	if (AudioQueueEnqueueBuffer(device->queue, buffer, 0, nullptr) != noErr)
	{
		releaseBuffer();
		AudioQueueFreeBuffer(device->queue, buffer);
		return MMSYSERR_ERROR;
	}
	if (device->started) return MMSYSERR_NOERROR;
	if (AudioQueueStart(device->queue, nullptr) != noErr)
	{
		// This is the only buffer in the queue, as playback starts with the first one. A buffer can't be removed once it's in
		// the queue, so replace the queue. The buffer is released first so that it isn't reported as having been played.
		releaseBuffer();
		AudioQueueDispose(device->queue, true);
		CreateAudioQueue(device);
		return MMSYSERR_ERROR;
	}
	device->started = true;
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutReset(HWAVEOUT handle)
{
	WaveOutDevice* device = (WaveOutDevice*)handle;
	if (device->queue != nullptr) AudioQueueStop(device->queue, true);

	// Return any buffers which weren't already returned by stopping the queue
	std::map<AudioQueueBufferRef, WAVEHDR*> remainingBuffers;
	{
		std::unique_lock<std::mutex> lock(device->mutex);
		remainingBuffers.swap(device->playingBuffers);
	}
	device->started = false;
	for (const auto& entry : remainingBuffers) CompleteWaveBuffer(device, entry.second);
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutClose(HWAVEOUT handle)
{
	WaveOutDevice* device = (WaveOutDevice*)handle;
	if (device->queue != nullptr) AudioQueueDispose(device->queue, true);
	delete device;
	return MMSYSERR_NOERROR;
}

//----------------------------------------------------------------------------------------------------------------------
// RIFF files
//----------------------------------------------------------------------------------------------------------------------
static LONGLONG SeekFile(HANDLE file, LONGLONG offset, DWORD method)
{
	LARGE_INTEGER distance, position;
	distance.QuadPart = offset;
	position.QuadPart = 0;
	SetFilePointerEx(file, distance, &position, method);
	return position.QuadPart;
}

HMMIO Win32CompatMmioOpenHandle(HANDLE file) { return (HMMIO)file; }
MMRESULT mmioClose(HMMIO file, UINT) { CloseHandle((HANDLE)file); return MMSYSERR_NOERROR; }

LONG mmioRead(HMMIO file, char* buffer, LONG byteCount)
{
	DWORD bytesRead = 0;
	return ReadFile((HANDLE)file, buffer, (DWORD)byteCount, &bytesRead, nullptr)? (LONG)bytesRead: -1;
}

LONG mmioWrite(HMMIO file, const char* buffer, LONG byteCount)
{
	DWORD bytesWritten = 0;
	return WriteFile((HANDLE)file, buffer, (DWORD)byteCount, &bytesWritten, nullptr)? (LONG)bytesWritten: -1;
}

MMRESULT mmioDescend(HMMIO file, MMCKINFO* chunk, const MMCKINFO* parent, UINT flags)
{
	const DWORD riffID = mmioFOURCC('R', 'I', 'F', 'F');
	DWORD searchID = ((flags & MMIO_FINDRIFF) != 0)? riffID: chunk->ckid;
	DWORD searchType = chunk->fccType;
	LONGLONG parentEnd = (parent != nullptr)? ((LONGLONG)parent->dwDataOffset + parent->cksize): INT64_MAX;
	while (SeekFile((HANDLE)file, 0, FILE_CURRENT) < parentEnd)
	{
		DWORD header[2];
		if (mmioRead(file, (char*)header, sizeof(header)) != (LONG)sizeof(header)) break;
		LONGLONG dataOffset = SeekFile((HANDLE)file, 0, FILE_CURRENT);
		chunk->ckid = header[0];
		chunk->cksize = header[1];
		chunk->dwDataOffset = (DWORD)dataOffset;
		chunk->dwFlags = 0;
		if (header[0] == riffID) mmioRead(file, (char*)&chunk->fccType, sizeof(chunk->fccType));
		if ((header[0] == searchID) && ((header[0] != riffID) || (searchType == 0) || (chunk->fccType == searchType))) return MMSYSERR_NOERROR;
		SeekFile((HANDLE)file, dataOffset + header[1] + (header[1] & 1), FILE_BEGIN);
	}
	return MMIOERR_CHUNKNOTFOUND;
}

MMRESULT mmioCreateChunk(HMMIO file, MMCKINFO* chunk, UINT flags)
{
	const DWORD unknownSize = 0;
	bool isRiff = ((flags & MMIO_CREATERIFF) != 0);
	if (isRiff) chunk->ckid = mmioFOURCC('R', 'I', 'F', 'F');
	mmioWrite(file, (const char*)&chunk->ckid, sizeof(chunk->ckid));
	mmioWrite(file, (const char*)&unknownSize, sizeof(unknownSize));
	chunk->dwDataOffset = (DWORD)SeekFile((HANDLE)file, 0, FILE_CURRENT);
	chunk->cksize = 0;
	chunk->dwFlags = 0x10000000; // MMIO_DIRTY. The size needs to be written when the chunk is complete.
	if (isRiff) mmioWrite(file, (const char*)&chunk->fccType, sizeof(chunk->fccType));
	return MMSYSERR_NOERROR;
}

MMRESULT mmioAscend(HMMIO file, MMCKINFO* chunk, UINT)
{
	if ((chunk->dwFlags & 0x10000000) != 0)
	{
		LONGLONG endPosition = SeekFile((HANDLE)file, 0, FILE_CURRENT);
		chunk->cksize = (DWORD)(endPosition - chunk->dwDataOffset);
		if ((chunk->cksize & 1) != 0)
		{
			const char padding = 0;
			mmioWrite(file, &padding, 1);
			++endPosition;
		}
		SeekFile((HANDLE)file, (LONGLONG)chunk->dwDataOffset - 4, FILE_BEGIN);
		mmioWrite(file, (const char*)&chunk->cksize, sizeof(chunk->cksize));
		SeekFile((HANDLE)file, endPosition, FILE_BEGIN);
		chunk->dwFlags = 0;
		return MMSYSERR_NOERROR;
	}
	SeekFile((HANDLE)file, (LONGLONG)chunk->dwDataOffset + chunk->cksize + (chunk->cksize & 1), FILE_BEGIN);
	return MMSYSERR_NOERROR;
}

//----------------------------------------------------------------------------------------------------------------------
// Joysticks
//----------------------------------------------------------------------------------------------------------------------
UINT joyGetNumDevs() { return 16; }

MMRESULT joyGetDevCaps(UINT_PTR joystickID, JOYCAPS* capabilities, UINT)
{
	PlatformJoystick joystick = PlatformGetJoystick((unsigned int)joystickID);
	if (!joystick.connected) return JOYERR_UNPLUGGED;
	*capabilities = {};
	wcsncpy(capabilities->szPname, joystick.name.c_str(), MAXPNAMELEN - 1);
	capabilities->wXmax = capabilities->wYmax = capabilities->wZmax = capabilities->wRmax = capabilities->wUmax = capabilities->wVmax = 0xFFFF;
	capabilities->wNumButtons = capabilities->wMaxButtons = (UINT)joystick.buttonCount;
	capabilities->wCaps = JOYCAPS_HASZ | JOYCAPS_HASR | JOYCAPS_HASU | JOYCAPS_HASV | (joystick.hasPov? JOYCAPS_HASPOV: 0);
	capabilities->wNumAxes = capabilities->wMaxAxes = 6;
	return JOYERR_NOERROR;
}

MMRESULT joyGetPosEx(UINT joystickID, JOYINFOEX* info)
{
	PlatformJoystick joystick = PlatformGetJoystick(joystickID);
	if (!joystick.connected) return JOYERR_UNPLUGGED;
	DWORD* axisTargets[] = {&info->dwXpos, &info->dwYpos, &info->dwZpos, &info->dwRpos, &info->dwUpos, &info->dwVpos};
	for (int i = 0; i < 6; ++i) *axisTargets[i] = (DWORD)(((joystick.axes[i] + 1.0f) / 2.0f) * 65535.0f);
	info->dwButtons = joystick.buttons;
	info->dwPOV = (joystick.hasPov && (joystick.povAngle >= 0))? (DWORD)joystick.povAngle: JOY_POVCENTERED;
	return JOYERR_NOERROR;
}

//----------------------------------------------------------------------------------------------------------------------
// OpenGL
//
// The content of a window is rendered into a framebuffer object which is the same size as the client area. It's copied to
// the window surface when the buffers are swapped.
//----------------------------------------------------------------------------------------------------------------------
namespace { struct GLContext { void* context = nullptr; GLuint framebuffer = 0; GLuint colorBuffer = 0; int width = 0; int height = 0; std::vector<uint32_t> pixels; }; }
static thread_local GLContext* currentContext = nullptr;

int ChoosePixelFormat(HDC, const PIXELFORMATDESCRIPTOR*) { return 1; }
BOOL SetPixelFormat(HDC, int, const PIXELFORMATDESCRIPTOR*) { return TRUE; }

HGLRC wglCreateContext(HDC)
{
	void* context = PlatformCreateGLContext();
	if (context == nullptr) return nullptr;
	GLContext* object = new GLContext();
	object->context = context;
	return (HGLRC)object;
}

BOOL wglDeleteContext(HGLRC context)
{
	GLContext* object = (GLContext*)context;
	if (object == nullptr) return FALSE;
	if (currentContext == object) wglMakeCurrent(nullptr, nullptr);
	PlatformDestroyGLContext(object->context);
	delete object;
	return TRUE;
}

BOOL wglMakeCurrent(HDC hdc, HGLRC context)
{
	GLContext* object = (GLContext*)context;
	currentContext = object;
	if (object == nullptr) return PlatformMakeGLContextCurrent(nullptr);
	if (!PlatformMakeGLContextCurrent(object->context)) return FALSE;
	const DeviceContext* dc = (const DeviceContext*)hdc;
	int width = std::max(1, (int)(dc->bounds.right - dc->bounds.left));
	int height = std::max(1, (int)(dc->bounds.bottom - dc->bounds.top));
	if (object->framebuffer == 0)
	{
		glGenFramebuffersEXT(1, &object->framebuffer);
		glGenRenderbuffersEXT(1, &object->colorBuffer);
	}
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, object->framebuffer);
	if ((object->width != width) || (object->height != height))
	{
		glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, object->colorBuffer);
		glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, width, height);
		glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, object->colorBuffer);
		if (object->width == 0) glViewport(0, 0, width, height);
		object->width = width;
		object->height = height;
		object->pixels.resize((size_t)width * (size_t)height);
	}
	return TRUE;
}

BOOL SwapBuffers(HDC hdc)
{
	GLContext* object = currentContext;
	DeviceContext* dc = (DeviceContext*)hdc;
	if ((object == nullptr) || (dc == nullptr)) return FALSE;
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	glPixelStorei(GL_PACK_ROW_LENGTH, 0);
	glReadPixels(0, 0, object->width, object->height, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, object->pixels.data());

	// Copy the image to the window. The first row from OpenGL is at the bottom of the image.
	Surface& surface = *dc->surface;
	int scale = surface.scale;
	int width = std::min(object->width, (int)(dc->bounds.right - dc->bounds.left));
	int height = std::min(object->height, (int)(dc->bounds.bottom - dc->bounds.top));
	for (int y = 0; y < height; ++y)
	{
		const uint32_t* source = object->pixels.data() + ((size_t)(object->height - 1 - y) * (size_t)object->width);
		uint32_t* target = surface.Row((dc->bounds.top + y) * scale) + (dc->bounds.left * scale);
		if (scale == 1)
		{
			for (int x = 0; x < width; ++x) target[x] = source[x] | 0xFF000000u;
			continue;
		}
		for (int x = 0; x < width; ++x)
		{
			uint32_t pixel = source[x] | 0xFF000000u;
			for (int i = 0; i < scale; ++i) target[(x * scale) + i] = pixel;
		}
		for (int i = 1; i < scale; ++i) memcpy(target + ((size_t)i * (size_t)surface.pixelWidth), target, (size_t)(width * scale) * sizeof(uint32_t));
	}
	InvokeOnMainThread([&] { if (Window* window = GetWindowObject(dc->window)) InvalidateSurface(window); });
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// File and folder dialogs
//----------------------------------------------------------------------------------------------------------------------
static std::vector<PlatformFileFilter> ParseFileFilters(const wchar_t* filterString)
{
	// The filter string is a list of pairs of null terminated strings, with a name followed by a list of file patterns.
	std::vector<PlatformFileFilter> filters;
	while ((filterString != nullptr) && (*filterString != L'\0'))
	{
		PlatformFileFilter filter;
		filter.name = filterString;
		filterString += filter.name.size() + 1;
		std::string patterns = ToUTF8(filterString);
		filterString += wcslen(filterString) + 1;
		size_t position = 0;
		while (position <= patterns.size())
		{
			size_t end = std::min(patterns.find(';', position), patterns.size());
			std::string pattern = patterns.substr(position, end - position);
			size_t extension = pattern.rfind('.');
			if (extension != std::string::npos) filter.extensions.push_back(pattern.substr(extension + 1));
			position = end + 1;
		}
		filters.push_back(filter);
	}
	return filters;
}

static BOOL ShowFileDialog(OPENFILENAME* params, bool save)
{
	std::vector<PlatformFileFilter> filters = ParseFileFilters(params->lpstrFilter);
	std::string directory = (params->lpstrInitialDir != nullptr)? ToNativePath(params->lpstrInitialDir): "";
	std::string defaultExtension = (params->lpstrDefExt != nullptr)? ToUTF8(params->lpstrDefExt): "";
	std::string path;
	if (!(save? PlatformShowSaveDialog(filters, directory, defaultExtension, path): PlatformShowOpenDialog(filters, directory, path))) return FALSE;
	std::wstring selectedPath = FromUTF8(path.c_str());
	if (selectedPath.size() >= params->nMaxFile) return FALSE;
	wcscpy(params->lpstrFile, selectedPath.c_str());
	return TRUE;
}

BOOL GetOpenFileName(OPENFILENAME* params) { return CallOnMainThread([&] { return ShowFileDialog(params, false); }); }
BOOL GetSaveFileName(OPENFILENAME* params) { return CallOnMainThread([&] { return ShowFileDialog(params, true); }); }

LPITEMIDLIST SHBrowseForFolder(BROWSEINFO* info)
{
	WIN32COMPAT_MARSHAL(SHBrowseForFolder(info));
	std::string path;
	const wchar_t* initialDirectory = (const wchar_t*)info->lParam;
	if (!PlatformShowFolderDialog(ToUTF8(info->lpszTitle), (initialDirectory != nullptr)? ToNativePath(initialDirectory): "", path)) return nullptr;
	return (LPITEMIDLIST)wcsdup(FromUTF8(path.c_str()).c_str());
}

BOOL SHGetPathFromIDList(LPITEMIDLIST list, LPWSTR path)
{
	if ((list == nullptr) || (wcslen((const wchar_t*)list) >= MAX_PATH)) return FALSE;
	wcscpy(path, (const wchar_t*)list);
	return TRUE;
}

HINSTANCE ShellExecute(HWND, LPCWSTR, LPCWSTR file, LPCWSTR, LPCWSTR, int)
{
	std::string target = ToUTF8(file);
	InvokeOnMainThread([&] { PlatformOpenUrl(target); });
	return (HINSTANCE)33;
}
