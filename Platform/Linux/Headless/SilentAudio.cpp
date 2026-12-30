// An audio device which discards everything it's given, and a message box which writes to the terminal. Buffers are returned as
// soon as they're received, so audio never limits the speed of emulation.
#include "windows.h"
#include "Text.h"
#include "SilentAudio.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <mutex>
#include <thread>

typedef void (*WaveOutCallbackFunction)(HWAVEOUT, UINT, DWORD_PTR, DWORD_PTR, DWORD_PTR);
struct SilentDevice
{
	WaveOutCallbackFunction callback;
	DWORD_PTR instance;
};

static std::mutex queueMutex;
static std::condition_variable queueChanged;
static std::deque<std::pair<SilentDevice*, WAVEHDR*>> completedBuffers;
static std::atomic<unsigned long long> bytesReceived;

unsigned long long GetAudioBytesReceived() { return bytesReceived; }

// Buffers have to be returned from another thread, as they are on Windows
static void ReturnBuffers()
{
	while (true)
	{
		std::unique_lock<std::mutex> lock(queueMutex);
		queueChanged.wait(lock, [] { return !completedBuffers.empty(); });
		std::pair<SilentDevice*, WAVEHDR*> entry = completedBuffers.front();
		completedBuffers.pop_front();
		lock.unlock();
		entry.second->dwFlags |= WHDR_DONE;
		entry.first->callback((HWAVEOUT)entry.first, WOM_DONE, entry.first->instance, (DWORD_PTR)entry.second, 0);
	}
}

UINT waveOutGetNumDevs() { return 1; }

MMRESULT waveOutGetDevCaps(UINT_PTR, WAVEOUTCAPS* capabilities, UINT)
{
	memset(capabilities, 0, sizeof(*capabilities));
	capabilities->wChannels = 2;
	capabilities->dwFormats = 0xFFFFF;
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutOpen(HWAVEOUT* device, UINT, const WAVEFORMATEX*, DWORD_PTR callback, DWORD_PTR instance, DWORD)
{
	static std::once_flag started;
	std::call_once(started, [] { std::thread(ReturnBuffers).detach(); });
	*device = (HWAVEOUT)new SilentDevice{(WaveOutCallbackFunction)callback, instance};
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutWrite(HWAVEOUT device, WAVEHDR* header, UINT)
{
	bytesReceived += header->dwBufferLength;
	std::unique_lock<std::mutex> lock(queueMutex);
	completedBuffers.push_back(std::make_pair((SilentDevice*)device, header));
	queueChanged.notify_one();
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutPrepareHeader(HWAVEOUT, WAVEHDR* header, UINT) { header->dwFlags |= WHDR_PREPARED; return MMSYSERR_NOERROR; }
MMRESULT waveOutUnprepareHeader(HWAVEOUT, WAVEHDR* header, UINT) { header->dwFlags &= ~WHDR_PREPARED; return MMSYSERR_NOERROR; }
MMRESULT waveOutReset(HWAVEOUT) { return MMSYSERR_NOERROR; }
MMRESULT waveOutClose(HWAVEOUT) { return MMSYSERR_NOERROR; }

int MessageBox(HWND, LPCWSTR text, LPCWSTR, UINT)
{
	std::cerr << "Message: " << ToUTF8(text) << std::endl;
	return IDOK;
}
