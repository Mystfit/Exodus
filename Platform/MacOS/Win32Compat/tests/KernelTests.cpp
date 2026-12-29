#include "Common.h"
#include "Test.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <thread>

static std::wstring CreateTestFolder()
{
	char path[] = "/tmp/Win32CompatTestsXXXXXX";
	return FromUTF8(mkdtemp(path));
}

TEST(TextUsesSurrogatePairs)
{
	// A game controller emoji, which is U+1F3AE
	std::wstring text = FromUTF8("a\xC3\xA9\xE6\x97\xA5\xF0\x9F\x8E\xAE");
	CHECK(text == std::wstring({L'a', (wchar_t)0xE9, (wchar_t)0x65E5, (wchar_t)0xD83C, (wchar_t)0xDFAE}));
	CHECK(ToUTF8(text.c_str()) == "a\xC3\xA9\xE6\x97\xA5\xF0\x9F\x8E\xAE");
}

TEST(TextConversionHandlesInvalidContent)
{
	const std::string replacement = "\xEF\xBF\xBD";
	const wchar_t unpairedStart[] = {(wchar_t)0xD83C, L'a', 0};
	const wchar_t unpairedEnd[] = {(wchar_t)0xDFAE, 0};
	const wchar_t truncated[] = {L'a', (wchar_t)0xD83C, 0};
	const wchar_t wholeCodePoint[] = {(wchar_t)0x1F3AE, 0};
	CHECK(ToUTF8(unpairedStart) == (replacement + "a"));
	CHECK(ToUTF8(unpairedEnd) == replacement);
	CHECK(ToUTF8(truncated) == ("a" + replacement));
	CHECK(ToUTF8(wholeCodePoint) == "\xF0\x9F\x8E\xAE");
	CHECK(ToUTF8(nullptr).empty());
	CHECK(FromUTF8(nullptr).empty());
}

TEST(FilesWithUnicodeNames)
{
	std::wstring folder = CreateTestFolder();
	std::wstring name = FromUTF8("t\xC3\xA9st \xE6\x97\xA5 \xF0\x9F\x8E\xAE.bin");
	std::wstring path = folder + L"\\" + name;
	HANDLE file = CreateFile(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	CHECK(file != INVALID_HANDLE_VALUE);
	DWORD count = 0;
	CHECK(WriteFile(file, "data", 4, &count, nullptr) && (count == 4));
	CloseHandle(file);

	file = CreateFile(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	CHECK(file != INVALID_HANDLE_VALUE);
	char buffer[8] = {};
	CHECK(ReadFile(file, buffer, sizeof(buffer), &count, nullptr) && (count == 4) && (strcmp(buffer, "data") == 0));
	CloseHandle(file);

	WIN32_FIND_DATA findData;
	HANDLE search = FindFirstFile((folder + L"\\*.bin").c_str(), &findData);
	CHECK(search != INVALID_HANDLE_VALUE);
	CHECK(name == findData.cFileName);
	FindClose(search);

	CHECK(DeleteFile(path.c_str()));
	CHECK(CreateFile(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) == INVALID_HANDLE_VALUE);
	CHECK(GetLastError() == ERROR_FILE_NOT_FOUND);
	rmdir(ToUTF8(folder.c_str()).c_str());
}

TEST(WaitForAnyEvent)
{
	HANDLE events[] = {CreateEvent(nullptr, FALSE, FALSE, nullptr), CreateEvent(nullptr, TRUE, FALSE, nullptr)};
	CHECK(WaitForMultipleObjects(2, events, FALSE, 0) == WAIT_TIMEOUT);
	SetEvent(events[1]);
	CHECK(WaitForMultipleObjects(2, events, FALSE, 0) == (WAIT_OBJECT_0 + 1));
	CHECK(WaitForMultipleObjects(2, events, FALSE, 0) == (WAIT_OBJECT_0 + 1));
	SetEvent(events[0]);
	CHECK(WaitForMultipleObjects(2, events, FALSE, 0) == WAIT_OBJECT_0);
	CHECK(WaitForMultipleObjects(2, events, FALSE, 0) == (WAIT_OBJECT_0 + 1));
	for (HANDLE event : events) CloseHandle(event);
}

TEST(WaitForAllEvents)
{
	HANDLE events[] = {CreateEvent(nullptr, FALSE, TRUE, nullptr), CreateEvent(nullptr, FALSE, FALSE, nullptr)};
	CHECK(WaitForMultipleObjects(2, events, TRUE, 0) == WAIT_TIMEOUT);
	CHECK(WaitForSingleObject(events[0], 0) == WAIT_OBJECT_0); // This must not have been reset by the wait which failed
	SetEvent(events[0]);
	std::thread thread([&] { SetEvent(events[1]); });
	CHECK(WaitForMultipleObjects(2, events, TRUE, 5000) == WAIT_OBJECT_0);
	thread.join();
	CHECK(WaitForSingleObject(events[0], 0) == WAIT_TIMEOUT);
	CHECK(WaitForSingleObject(events[1], 0) == WAIT_TIMEOUT);
	for (HANDLE event : events) CloseHandle(event);
}

static DWORD WINAPI ThreadFunction(LPVOID parameter)
{
	*(int*)parameter = 42;
	return 0;
}

TEST(SuspendedThreadStartsWhenResumed)
{
	int value = 0;
	DWORD threadID;
	HANDLE thread = CreateThread(nullptr, 0, ThreadFunction, &value, CREATE_SUSPENDED, &threadID);
	CHECK(WaitForSingleObject(thread, 20) == WAIT_TIMEOUT);
	CHECK(ResumeThread(thread) == 1);
	CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
	CHECK(value == 42);
	CloseHandle(thread);
}
