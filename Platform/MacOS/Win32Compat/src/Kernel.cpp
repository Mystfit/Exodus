// Win32 compatibility layer - threads, synchronization, files, modules, and resources
#include "Common.h"
#include <crt_externs.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach_time.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

//----------------------------------------------------------------------------------------------------------------------
// String conversion
//----------------------------------------------------------------------------------------------------------------------
static void AppendUTF8(std::string& result, uint32_t code)
{
	if (code < 0x80)
	{
		result += (char)code;
		return;
	}
	int extraBytes = (code < 0x800)? 1: (code < 0x10000)? 2: 3;
	static const unsigned char leadingBits[] = {0x00, 0xC0, 0xE0, 0xF0};
	result += (char)(leadingBits[extraBytes] | (code >> (extraBytes * 6)));
	while (--extraBytes >= 0) result += (char)(0x80 | ((code >> (extraBytes * 6)) & 0x3F));
}

std::string ToUTF8(const wchar_t* text, size_t length)
{
	const uint32_t replacementCharacter = 0xFFFD;
	std::string result;
	result.reserve(length);
	for (size_t i = 0; i < length; ++i)
	{
		uint32_t code = (uint32_t)text[i];
		if ((code & 0xFFFFFC00) == 0xD800)
		{
			bool isPair = ((i + 1) < length) && (((uint32_t)text[i + 1] & 0xFFFFFC00) == 0xDC00);
			code = isPair? (0x10000 + ((code & 0x3FF) << 10) + ((uint32_t)text[++i] & 0x3FF)): replacementCharacter;
		}
		else if (((code & 0xFFFFFC00) == 0xDC00) || (code > 0x10FFFF))
		{
			code = replacementCharacter;
		}
		AppendUTF8(result, code);
	}
	return result;
}

std::string ToUTF8(const wchar_t* text) { return (text != nullptr)? ToUTF8(text, wcslen(text)): std::string(); }

//----------------------------------------------------------------------------------------------------------------------
std::wstring FromUTF8(const char* text)
{
	std::wstring result;
	const unsigned char* pos = (const unsigned char*)text;
	while ((pos != nullptr) && (*pos != 0))
	{
		uint32_t code = *(pos++);
		int extraBytes = (code >= 0xF0)? 3: (code >= 0xE0)? 2: (code >= 0xC0)? 1: 0;
		if (extraBytes > 0)
		{
			code &= (0x3F >> extraBytes);
			for (; (extraBytes > 0) && ((*pos & 0xC0) == 0x80); --extraBytes)
			{
				code = (code << 6) | (*(pos++) & 0x3F);
			}
		}
		if (code < 0x10000)
		{
			result += (wchar_t)code;
			continue;
		}
		result += (wchar_t)(0xD800 | ((code - 0x10000) >> 10));
		result += (wchar_t)(0xDC00 | ((code - 0x10000) & 0x3FF));
	}
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
std::string ToNativePath(const wchar_t* path)
{
	std::string result = ToUTF8(path);
	for (char& c : result)
	{
		if (c == '\\') c = '/';
	}
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
static DWORD CopyStringToBuffer(const std::wstring& value, LPWSTR buffer, DWORD bufferSize)
{
	// This follows the convention used by most kernel functions: The return value is the number of characters written
	// without the terminator on success, or the required buffer size including the terminator if it was too small.
	if ((buffer == nullptr) || (bufferSize <= value.size()))
	{
		return (DWORD)value.size() + 1;
	}
	wmemcpy(buffer, value.c_str(), value.size() + 1);
	return (DWORD)value.size();
}

//----------------------------------------------------------------------------------------------------------------------
// Error handling
//----------------------------------------------------------------------------------------------------------------------
static thread_local DWORD lastError = 0;

DWORD GetLastError() { return lastError; }
void SetLastError(DWORD errorCode) { lastError = errorCode; }

static void SetLastErrorFromErrno()
{
	switch (errno)
	{
	case ENOENT: lastError = ERROR_FILE_NOT_FOUND; break;
	case ENOTDIR: lastError = ERROR_PATH_NOT_FOUND; break;
	case EACCES: case EPERM: case EROFS: lastError = ERROR_ACCESS_DENIED; break;
	case EEXIST: lastError = ERROR_ALREADY_EXISTS; break;
	default: lastError = ERROR_GEN_FAILURE; break;
	}
}

void RaiseException(DWORD exceptionCode, DWORD, DWORD, const ULONG_PTR*)
{
	// This is only used to report failed assertions
	std::cerr << "Unhandled exception 0x" << std::hex << exceptionCode << std::endl;
	abort();
}

//----------------------------------------------------------------------------------------------------------------------
// Handles
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct HandleObject
{
	virtual ~HandleObject() { }
};

struct FileObject :public HandleObject
{
	int descriptor;
	virtual ~FileObject() { close(descriptor); }
};

struct FindObject :public HandleObject
{
	std::string directory;
	std::string pattern;
	std::vector<std::string> entries;
	size_t position = 0;
};

// All events and threads share a single lock, which keeps waiting on multiple objects simple. These objects are only
// used at a low frequency by the audio code, so contention isn't a concern.
std::mutex& WaitMutex() { static std::mutex mutex; return mutex; }
std::condition_variable& WaitCondition() { static std::condition_variable condition; return condition; }

struct WaitableObject :public HandleObject
{
	bool signaled = false;
	bool manualReset = true;
};

struct ThreadState
{
	LPTHREAD_START_ROUTINE startAddress;
	LPVOID parameter;
	int priority;
	DWORD threadID;
	bool suspended;
	bool finished;
	std::mutex mutex;
	std::condition_variable condition;
};

struct ThreadObject :public WaitableObject
{
	std::shared_ptr<ThreadState> state;
};
}

//----------------------------------------------------------------------------------------------------------------------
BOOL CloseHandle(HANDLE handle)
{
	if ((handle == nullptr) || (handle == INVALID_HANDLE_VALUE)) return FALSE;
	delete (HandleObject*)handle;
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Time
//----------------------------------------------------------------------------------------------------------------------
void Sleep(DWORD milliseconds)
{
	if (milliseconds == 0)
	{
		sched_yield();
		return;
	}
	usleep((useconds_t)milliseconds * 1000);
}

DWORD GetTickCount() { return (DWORD)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000); }

BOOL QueryPerformanceCounter(LARGE_INTEGER* count)
{
	count->QuadPart = (LONGLONG)mach_absolute_time();
	return TRUE;
}

BOOL QueryPerformanceFrequency(LARGE_INTEGER* frequency)
{
	mach_timebase_info_data_t info;
	mach_timebase_info(&info);
	frequency->QuadPart = (LONGLONG)((1000000000ull * info.denom) / info.numer);
	return TRUE;
}

void GetLocalTime(SYSTEMTIME* time)
{
	timeval now;
	gettimeofday(&now, nullptr);
	tm local;
	localtime_r(&now.tv_sec, &local);
	time->wYear = (WORD)(local.tm_year + 1900);
	time->wMonth = (WORD)(local.tm_mon + 1);
	time->wDayOfWeek = (WORD)local.tm_wday;
	time->wDay = (WORD)local.tm_mday;
	time->wHour = (WORD)local.tm_hour;
	time->wMinute = (WORD)local.tm_min;
	time->wSecond = (WORD)local.tm_sec;
	time->wMilliseconds = (WORD)(now.tv_usec / 1000);
}

// The number of 100ns intervals between the FILETIME epoch in 1601, and the Unix epoch in 1970.
static const uint64_t fileTimeEpochOffset = 116444736000000000ull;

BOOL SystemTimeToFileTime(const SYSTEMTIME* systemTime, FILETIME* fileTime)
{
	tm value = {};
	value.tm_year = systemTime->wYear - 1900;
	value.tm_mon = systemTime->wMonth - 1;
	value.tm_mday = systemTime->wDay;
	value.tm_hour = systemTime->wHour;
	value.tm_min = systemTime->wMinute;
	value.tm_sec = systemTime->wSecond;
	uint64_t intervals = ((uint64_t)timegm(&value) * 10000000ull) + (systemTime->wMilliseconds * 10000ull) + fileTimeEpochOffset;
	fileTime->dwLowDateTime = (DWORD)intervals;
	fileTime->dwHighDateTime = (DWORD)(intervals >> 32);
	return TRUE;
}

BOOL FileTimeToDosDateTime(const FILETIME* fileTime, WORD* fatDate, WORD* fatTime)
{
	uint64_t intervals = ((uint64_t)fileTime->dwHighDateTime << 32) | fileTime->dwLowDateTime;
	time_t seconds = (time_t)((intervals - fileTimeEpochOffset) / 10000000ull);
	tm value;
	gmtime_r(&seconds, &value);
	*fatDate = (WORD)(((value.tm_year - 80) << 9) | ((value.tm_mon + 1) << 5) | value.tm_mday);
	*fatTime = (WORD)((value.tm_hour << 11) | (value.tm_min << 5) | (value.tm_sec / 2));
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Threads
//----------------------------------------------------------------------------------------------------------------------
DWORD GetCurrentThreadId()
{
	static thread_local DWORD threadID = 0;
	if (threadID == 0)
	{
		uint64_t systemThreadID;
		pthread_threadid_np(nullptr, &systemThreadID);
		threadID = (DWORD)systemThreadID;
	}
	return threadID;
}

HANDLE GetCurrentThread() { return (HANDLE)(LONG_PTR)-2; }
DWORD GetCurrentProcessId() { return (DWORD)getpid(); }

static void ApplyCurrentThreadPriority(int priority)
{
	qos_class_t qosClass = QOS_CLASS_USER_INITIATED;
	if (priority >= THREAD_PRIORITY_HIGHEST) qosClass = QOS_CLASS_USER_INTERACTIVE;
	else if (priority < THREAD_PRIORITY_LOWEST) qosClass = QOS_CLASS_BACKGROUND;
	else if (priority < THREAD_PRIORITY_NORMAL) qosClass = QOS_CLASS_UTILITY;
	pthread_set_qos_class_self_np(qosClass, 0);
}

static void* ThreadEntry(void* parameter)
{
	std::shared_ptr<ThreadState> state = *(std::shared_ptr<ThreadState>*)parameter;
	delete (std::shared_ptr<ThreadState>*)parameter;
	{
		std::unique_lock<std::mutex> lock(state->mutex);
		state->threadID = GetCurrentThreadId();
		state->condition.notify_all();
		state->condition.wait(lock, [&] { return !state->suspended; });
		ApplyCurrentThreadPriority(state->priority);
	}
	state->startAddress(state->parameter);
	{
		std::unique_lock<std::mutex> lock(WaitMutex());
		state->finished = true;
	}
	WaitCondition().notify_all();
	return nullptr;
}

HANDLE CreateThread(SECURITY_ATTRIBUTES*, SIZE_T, LPTHREAD_START_ROUTINE startAddress, LPVOID parameter, DWORD creationFlags, LPDWORD threadID)
{
	std::shared_ptr<ThreadState> state = std::make_shared<ThreadState>();
	state->startAddress = startAddress;
	state->parameter = parameter;
	state->priority = THREAD_PRIORITY_NORMAL;
	state->threadID = 0;
	state->suspended = ((creationFlags & CREATE_SUSPENDED) != 0);
	state->finished = false;
	pthread_t thread;
	std::shared_ptr<ThreadState>* threadParam = new std::shared_ptr<ThreadState>(state);
	if (pthread_create(&thread, nullptr, ThreadEntry, threadParam) != 0)
	{
		delete threadParam;
		return nullptr;
	}
	pthread_detach(thread);
	if (threadID != nullptr)
	{
		std::unique_lock<std::mutex> lock(state->mutex);
		state->condition.wait(lock, [&] { return state->threadID != 0; });
		*threadID = state->threadID;
	}
	ThreadObject* object = new ThreadObject();
	object->state = state;
	return (HandleObject*)object;
}

BOOL SetThreadPriority(HANDLE thread, int priority)
{
	if (thread == GetCurrentThread())
	{
		ApplyCurrentThreadPriority(priority);
		return TRUE;
	}

	// macOS only allows a thread to change its own scheduling class, so the priority can only be set before it starts.
	std::shared_ptr<ThreadState> state = ((ThreadObject*)(HandleObject*)thread)->state;
	std::unique_lock<std::mutex> lock(state->mutex);
	state->priority = priority;
	return state->suspended;
}

DWORD ResumeThread(HANDLE thread)
{
	std::shared_ptr<ThreadState> state = ((ThreadObject*)(HandleObject*)thread)->state;
	std::unique_lock<std::mutex> lock(state->mutex);
	DWORD previousSuspendCount = state->suspended? 1: 0;
	state->suspended = false;
	state->condition.notify_all();
	return previousSuspendCount;
}

// There's no safe way to stop another thread. Exodus only attempts this if a new thread can't be resumed, which never fails.
BOOL TerminateThread(HANDLE, DWORD) { return FALSE; }

//----------------------------------------------------------------------------------------------------------------------
// Critical sections and events
//----------------------------------------------------------------------------------------------------------------------
void InitializeCriticalSection(CRITICAL_SECTION* section) { section->mutex = new std::recursive_mutex(); }
void DeleteCriticalSection(CRITICAL_SECTION* section) { delete (std::recursive_mutex*)section->mutex; section->mutex = nullptr; }
void EnterCriticalSection(CRITICAL_SECTION* section) { ((std::recursive_mutex*)section->mutex)->lock(); }
void LeaveCriticalSection(CRITICAL_SECTION* section) { ((std::recursive_mutex*)section->mutex)->unlock(); }

HANDLE CreateEvent(SECURITY_ATTRIBUTES*, BOOL manualReset, BOOL initialState, LPCWSTR)
{
	WaitableObject* event = new WaitableObject();
	event->manualReset = (manualReset != FALSE);
	event->signaled = (initialState != FALSE);
	return (HandleObject*)event;
}

static void SetEventState(HANDLE event, bool state)
{
	std::unique_lock<std::mutex> lock(WaitMutex());
	((WaitableObject*)(HandleObject*)event)->signaled = state;
}

BOOL SetEvent(HANDLE event)
{
	SetEventState(event, true);
	WaitCondition().notify_all();
	return TRUE;
}

BOOL ResetEvent(HANDLE event)
{
	SetEventState(event, false);
	return TRUE;
}

DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds) { return WaitForMultipleObjects(1, &handle, FALSE, milliseconds); }

DWORD WaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD milliseconds)
{
	auto isSignaled = [](HANDLE handle)
	{
		WaitableObject* object = (WaitableObject*)(HandleObject*)handle;
		ThreadObject* thread = dynamic_cast<ThreadObject*>(object);
		return (thread != nullptr)? thread->state->finished: object->signaled;
	};
	DWORD result = WAIT_TIMEOUT;
	auto isWaitComplete = [&]
	{
		// An event which resets automatically is only reset once the wait as a whole has succeeded
		auto consume = [](HANDLE handle)
		{
			WaitableObject* object = (WaitableObject*)(HandleObject*)handle;
			if (!object->manualReset) object->signaled = false;
		};
		if (waitAll)
		{
			if (!std::all_of(handles, handles + count, isSignaled)) return false;
			std::for_each(handles, handles + count, consume);
			result = WAIT_OBJECT_0;
			return true;
		}
		const HANDLE* signaledHandle = std::find_if(handles, handles + count, isSignaled);
		if (signaledHandle == (handles + count)) return false;
		consume(*signaledHandle);
		result = WAIT_OBJECT_0 + (DWORD)(signaledHandle - handles);
		return true;
	};
	std::unique_lock<std::mutex> lock(WaitMutex());
	if (milliseconds == INFINITE)
	{
		WaitCondition().wait(lock, isWaitComplete);
	}
	else
	{
		WaitCondition().wait_for(lock, std::chrono::milliseconds(milliseconds), isWaitComplete);
	}
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
// Files
//----------------------------------------------------------------------------------------------------------------------
// The sharing mode isn't enforced, as macOS doesn't normally prevent a file from being opened by more than one program.
HANDLE CreateFile(LPCWSTR fileName, DWORD desiredAccess, DWORD, SECURITY_ATTRIBUTES*, DWORD creationDisposition, DWORD, HANDLE)
{
	int flags = O_CLOEXEC;
	bool read = (desiredAccess & GENERIC_READ) != 0;
	bool write = (desiredAccess & GENERIC_WRITE) != 0;
	flags |= (read && write)? O_RDWR: (write? O_WRONLY: O_RDONLY);
	switch (creationDisposition)
	{
	case CREATE_NEW: flags |= O_CREAT | O_EXCL; break;
	case CREATE_ALWAYS: flags |= O_CREAT | O_TRUNC; break;
	case OPEN_ALWAYS: flags |= O_CREAT; break;
	case TRUNCATE_EXISTING: flags |= O_TRUNC; break;
	}
	int descriptor = open(ToNativePath(fileName).c_str(), flags, 0644);
	struct stat info;
	if ((descriptor >= 0) && (fstat(descriptor, &info) == 0) && S_ISDIR(info.st_mode))
	{
		close(descriptor);
		descriptor = -1;
		errno = EACCES;
	}
	if (descriptor < 0)
	{
		SetLastErrorFromErrno();
		return INVALID_HANDLE_VALUE;
	}
	FileObject* file = new FileObject();
	file->descriptor = descriptor;
	return (HandleObject*)file;
}

static int GetDescriptor(HANDLE file) { return ((FileObject*)(HandleObject*)file)->descriptor; }

BOOL ReadFile(HANDLE file, LPVOID buffer, DWORD bytesToRead, LPDWORD bytesRead, OVERLAPPED*)
{
	DWORD total = 0;
	bool failed = false;
	while (total < bytesToRead)
	{
		ssize_t result = read(GetDescriptor(file), (char*)buffer + total, bytesToRead - total);
		if ((result < 0) && (errno == EINTR)) continue;
		failed = (result < 0);
		if (result <= 0) break;
		total += (DWORD)result;
	}
	if (failed) SetLastErrorFromErrno();
	if (bytesRead != nullptr) *bytesRead = total;
	return !failed;
}

BOOL WriteFile(HANDLE file, LPCVOID buffer, DWORD bytesToWrite, LPDWORD bytesWritten, OVERLAPPED*)
{
	DWORD total = 0;
	bool failed = false;
	while (total < bytesToWrite)
	{
		ssize_t result = write(GetDescriptor(file), (const char*)buffer + total, bytesToWrite - total);
		if ((result < 0) && (errno == EINTR)) continue;
		failed = (result <= 0);
		if (failed) break;
		total += (DWORD)result;
	}
	if (failed) SetLastErrorFromErrno();
	if (bytesWritten != nullptr) *bytesWritten = total;
	return !failed;
}

BOOL SetFilePointerEx(HANDLE file, LARGE_INTEGER distanceToMove, LARGE_INTEGER* newFilePointer, DWORD moveMethod)
{
	int origin = (moveMethod == FILE_BEGIN)? SEEK_SET: ((moveMethod == FILE_CURRENT)? SEEK_CUR: SEEK_END);
	off_t result = lseek(GetDescriptor(file), (off_t)distanceToMove.QuadPart, origin);
	if (result < 0)
	{
		SetLastErrorFromErrno();
		return FALSE;
	}
	if (newFilePointer != nullptr) newFilePointer->QuadPart = (LONGLONG)result;
	return TRUE;
}

BOOL GetFileSizeEx(HANDLE file, LARGE_INTEGER* fileSize)
{
	struct stat info;
	if (fstat(GetDescriptor(file), &info) != 0)
	{
		SetLastErrorFromErrno();
		return FALSE;
	}
	fileSize->QuadPart = (LONGLONG)info.st_size;
	return TRUE;
}

BOOL DeleteFile(LPCWSTR fileName)
{
	if (unlink(ToNativePath(fileName).c_str()) == 0) return TRUE;
	SetLastErrorFromErrno();
	return FALSE;
}

static DWORD BuildFileAttributes(const struct stat& info, const char* name)
{
	DWORD attributes = S_ISDIR(info.st_mode)? FILE_ATTRIBUTE_DIRECTORY: 0;
	attributes |= ((info.st_mode & S_IWUSR) == 0)? FILE_ATTRIBUTE_READONLY: 0;
	attributes |= (name[0] == '.')? FILE_ATTRIBUTE_HIDDEN: 0;
	return (attributes != 0)? attributes: FILE_ATTRIBUTE_NORMAL;
}

DWORD GetFileAttributes(LPCWSTR fileName)
{
	std::string path = ToNativePath(fileName);
	struct stat info;
	if (stat(path.c_str(), &info) != 0)
	{
		SetLastErrorFromErrno();
		return INVALID_FILE_ATTRIBUTES;
	}
	size_t separatorPos = path.find_last_of('/');
	return BuildFileAttributes(info, path.c_str() + ((separatorPos == std::string::npos)? 0: separatorPos + 1));
}

BOOL CreateDirectory(LPCWSTR pathName, SECURITY_ATTRIBUTES*)
{
	if (mkdir(ToNativePath(pathName).c_str(), 0755) == 0) return TRUE;
	SetLastErrorFromErrno();
	return FALSE;
}

DWORD GetCurrentDirectory(DWORD bufferLength, LPWSTR buffer)
{
	char path[PATH_MAX];
	if (getcwd(path, sizeof(path)) == nullptr)
	{
		SetLastErrorFromErrno();
		return 0;
	}
	return CopyStringToBuffer(FromUTF8(path), buffer, bufferLength);
}

BOOL SetCurrentDirectory(LPCWSTR pathName)
{
	if (chdir(ToNativePath(pathName).c_str()) == 0) return TRUE;
	SetLastErrorFromErrno();
	return FALSE;
}

DWORD GetFullPathName(LPCWSTR fileName, DWORD bufferLength, LPWSTR buffer, LPWSTR* filePart)
{
	char resolvedPath[PATH_MAX];
	if (realpath(ToNativePath(fileName).c_str(), resolvedPath) == nullptr)
	{
		SetLastErrorFromErrno();
		return 0;
	}
	DWORD result = CopyStringToBuffer(FromUTF8(resolvedPath), buffer, bufferLength);
	if ((filePart != nullptr) && (result < bufferLength))
	{
		wchar_t* separator = wcsrchr(buffer, L'/');
		*filePart = (separator != nullptr)? (separator + 1): buffer;
	}
	return result;
}

HANDLE FindFirstFile(LPCWSTR fileName, WIN32_FIND_DATA* findData)
{
	std::string path = ToNativePath(fileName);
	size_t separatorPos = path.find_last_of('/');
	FindObject* find = new FindObject();
	find->directory = (separatorPos == std::string::npos)? ".": path.substr(0, separatorPos + 1);
	find->pattern = (separatorPos == std::string::npos)? path: path.substr(separatorPos + 1);
	if (find->pattern == "*.*") find->pattern = "*";
	DIR* directory = opendir(find->directory.c_str());
	if (directory == nullptr)
	{
		SetLastErrorFromErrno();
		delete find;
		return INVALID_HANDLE_VALUE;
	}
	while (dirent* entry = readdir(directory))
	{
		if (fnmatch(find->pattern.c_str(), entry->d_name, FNM_CASEFOLD) == 0)
		{
			find->entries.push_back(entry->d_name);
		}
	}
	closedir(directory);
	std::sort(find->entries.begin(), find->entries.end());
	if (!FindNextFile((HandleObject*)find, findData))
	{
		delete find;
		lastError = ERROR_FILE_NOT_FOUND;
		return INVALID_HANDLE_VALUE;
	}
	return (HandleObject*)find;
}

BOOL FindNextFile(HANDLE findFile, WIN32_FIND_DATA* findData)
{
	FindObject* find = (FindObject*)(HandleObject*)findFile;
	while (find->position < find->entries.size())
	{
		const std::string& name = find->entries[find->position++];
		struct stat info;
		if (stat((find->directory + "/" + name).c_str(), &info) != 0) continue;
		*findData = {};
		findData->dwFileAttributes = BuildFileAttributes(info, name.c_str());
		findData->nFileSizeLow = (DWORD)info.st_size;
		findData->nFileSizeHigh = (DWORD)((uint64_t)info.st_size >> 32);
		wcsncpy(findData->cFileName, FromUTF8(name.c_str()).c_str(), MAX_PATH - 1);
		return TRUE;
	}
	lastError = ERROR_NO_MORE_FILES;
	return FALSE;
}

BOOL FindClose(HANDLE findFile) { return CloseHandle(findFile); }

//----------------------------------------------------------------------------------------------------------------------
// Environment
//----------------------------------------------------------------------------------------------------------------------
DWORD GetEnvironmentVariable(LPCWSTR name, LPWSTR buffer, DWORD size)
{
	const char* value = getenv(ToUTF8(name).c_str());
	return (value != nullptr)? CopyStringToBuffer(FromUTF8(value), buffer, size): 0;
}

BOOL SetEnvironmentVariable(LPCWSTR name, LPCWSTR value)
{
	return ((value != nullptr)? setenv(ToUTF8(name).c_str(), ToUTF8(value).c_str(), 1): unsetenv(ToUTF8(name).c_str())) == 0;
}

LPWSTR GetEnvironmentStrings()
{
	// The returned block is never freed, as it isn't freed by the caller either.
	std::wstring block;
	for (char** entry = *_NSGetEnviron(); *entry != nullptr; ++entry)
	{
		block += FromUTF8(*entry);
		block += L'\0';
	}
	block += L'\0';
	LPWSTR result = (LPWSTR)malloc((block.size() + 1) * sizeof(wchar_t));
	wmemcpy(result, block.c_str(), block.size() + 1);
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
// Memory
//----------------------------------------------------------------------------------------------------------------------
HGLOBAL GlobalAlloc(UINT, SIZE_T bytes)
{
	SIZE_T* block = (SIZE_T*)calloc(1, bytes + 16);
	*block = bytes;
	return (char*)block + 16;
}
LPVOID GlobalLock(HGLOBAL memory) { return memory; }
BOOL GlobalUnlock(HGLOBAL) { return TRUE; }
HGLOBAL GlobalFree(HGLOBAL memory) { if (memory != nullptr) free((char*)memory - 16); return nullptr; }
SIZE_T GlobalSize(HGLOBAL memory) { return *(SIZE_T*)((char*)memory - 16); }

//----------------------------------------------------------------------------------------------------------------------
// Modules
//----------------------------------------------------------------------------------------------------------------------
static std::mutex& ModuleMutex() { static std::mutex mutex; return mutex; }
static std::map<const void*, const Win32ResourceTable*>& ModuleResources() { static std::map<const void*, const Win32ResourceTable*> resources; return resources; }
static std::map<HMODULE, void*>& ModuleLibraries() { static std::map<HMODULE, void*> libraries; return libraries; }

void Win32CompatRegisterResources(const void* moduleBaseAddress, const Win32ResourceTable* table)
{
	std::unique_lock<std::mutex> lock(ModuleMutex());
	ModuleResources()[moduleBaseAddress] = table;
}

static HMODULE GetMainModule()
{
	for (uint32_t i = 0; i < _dyld_image_count(); ++i)
	{
		const mach_header* header = _dyld_get_image_header(i);
		if (header->filetype == MH_EXECUTE) return (HMODULE)header;
	}
	return nullptr;
}

const Win32ResourceTable* FindModuleResources(HMODULE module)
{
	if (module == nullptr) module = GetMainModule();
	std::unique_lock<std::mutex> lock(ModuleMutex());
	auto entry = ModuleResources().find(module);
	return (entry != ModuleResources().end())? entry->second: nullptr;
}

static std::string GetModulePath(HMODULE module)
{
	if (module == nullptr) module = GetMainModule();
	Dl_info info;
	return ((module != nullptr) && (dladdr(module, &info) != 0))? info.dli_fname: "";
}

HMODULE LoadLibrary(LPCWSTR fileName)
{
	std::string path = ToNativePath(fileName);
	if ((path.size() > 4) && (strcasecmp(path.c_str() + path.size() - 4, ".dll") == 0))
	{
		path = path.substr(0, path.size() - 4) + ".dylib";
	}

	// A module which is specified without a path is searched for within the application bundle
	std::string executableDirectory = GetModulePath(nullptr);
	executableDirectory.erase(executableDirectory.find_last_of('/') + 1);
	std::vector<std::string> searchPaths;
	if (path.find('/') == std::string::npos)
	{
		searchPaths.push_back(executableDirectory + "../Frameworks/" + path);
		searchPaths.push_back(executableDirectory + "../PlugIns/" + path);
		searchPaths.push_back(executableDirectory + path);
		searchPaths.push_back("./" + path);
	}
	else
	{
		searchPaths.push_back(path);
	}
	for (const std::string& searchPath : searchPaths)
	{
		if (access(searchPath.c_str(), F_OK) != 0) continue;
		void* library = dlopen(searchPath.c_str(), RTLD_NOW | RTLD_LOCAL);
		if (library == nullptr)
		{
			std::cerr << "LoadLibrary: " << dlerror() << std::endl;
			lastError = ERROR_MOD_NOT_FOUND;
			return nullptr;
		}

		// Locate the base address of the image we just loaded
		char resolvedPath[PATH_MAX];
		if (realpath(searchPath.c_str(), resolvedPath) == nullptr) continue;
		for (uint32_t i = 0; i < _dyld_image_count(); ++i)
		{
			char resolvedImagePath[PATH_MAX];
			const char* imagePath = _dyld_get_image_name(i);
			if ((imagePath != nullptr) && (realpath(imagePath, resolvedImagePath) != nullptr) && (strcmp(resolvedImagePath, resolvedPath) == 0))
			{
				HMODULE module = (HMODULE)_dyld_get_image_header(i);
				std::unique_lock<std::mutex> lock(ModuleMutex());
				ModuleLibraries()[module] = library;
				return module;
			}
		}
	}
	lastError = ERROR_MOD_NOT_FOUND;
	return nullptr;
}

BOOL FreeLibrary(HMODULE module)
{
	std::unique_lock<std::mutex> lock(ModuleMutex());
	auto entry = ModuleLibraries().find(module);
	if (entry == ModuleLibraries().end()) return FALSE;
	void* library = entry->second;
	lock.unlock();
	return (dlclose(library) == 0);
}

FARPROC GetProcAddress(HMODULE module, LPCSTR procName)
{
	std::unique_lock<std::mutex> lock(ModuleMutex());
	auto entry = ModuleLibraries().find(module);
	return (FARPROC)dlsym((entry != ModuleLibraries().end())? entry->second: RTLD_MAIN_ONLY, procName);
}

HMODULE GetModuleHandle(LPCWSTR moduleName) { return (moduleName == nullptr)? GetMainModule(): nullptr; }

BOOL GetModuleHandleEx(DWORD flags, LPCWSTR moduleName, HMODULE* module)
{
	*module = nullptr;
	if ((flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS) != 0)
	{
		Dl_info info;
		if (dladdr((const void*)moduleName, &info) != 0) *module = (HMODULE)info.dli_fbase;
	}
	else
	{
		*module = GetModuleHandle(moduleName);
	}
	return (*module != nullptr);
}

DWORD GetModuleFileName(HMODULE module, LPWSTR fileName, DWORD size)
{
	std::wstring path = FromUTF8(GetModulePath(module).c_str());
	if (path.empty()) return 0;
	DWORD result = CopyStringToBuffer(path, fileName, size);
	return (result > size)? size: result;
}

//----------------------------------------------------------------------------------------------------------------------
// Version info
//----------------------------------------------------------------------------------------------------------------------
// The version info block is just a pointer to the resource table for the target module
DWORD GetFileVersionInfoSize(LPCWSTR fileName, LPDWORD)
{
	const Win32ResourceTable* table = nullptr;
	return GetFileVersionInfo(fileName, 0, sizeof(table), &table)? (DWORD)sizeof(table): 0;
}

BOOL GetFileVersionInfo(LPCWSTR fileName, DWORD, DWORD length, LPVOID data)
{
	std::string path = ToNativePath(fileName);
	for (uint32_t i = 0; (i < _dyld_image_count()) && (length >= sizeof(void*)); ++i)
	{
		const char* imagePath = _dyld_get_image_name(i);
		if ((imagePath == nullptr) || (path != imagePath)) continue;
		const Win32ResourceTable* table = FindModuleResources((HMODULE)_dyld_get_image_header(i));
		if ((table == nullptr) || (table->versionStringCount == 0)) return FALSE;
		memcpy(data, &table, sizeof(table));
		return TRUE;
	}
	lastError = ERROR_FILE_NOT_FOUND;
	return FALSE;
}

BOOL VerQueryValue(LPCVOID block, LPCWSTR subBlock, LPVOID* buffer, UINT* length)
{
	static const WORD translation[2] = {0x0409, 0x04B0};
	if (wcscmp(subBlock, L"\\VarFileInfo\\Translation") == 0)
	{
		*buffer = (LPVOID)&translation[0];
		*length = sizeof(translation);
		return TRUE;
	}
	const Win32ResourceTable* table;
	memcpy(&table, block, sizeof(table));
	const wchar_t* name = wcsrchr(subBlock, L'\\');
	for (unsigned int i = 0; (name != nullptr) && (i < table->versionStringCount); ++i)
	{
		if (wcscmp(table->versionStrings[i].name, name + 1) == 0)
		{
			*buffer = (LPVOID)table->versionStrings[i].value;
			*length = (UINT)wcslen(table->versionStrings[i].value) + 1;
			return TRUE;
		}
	}
	return FALSE;
}
