#include "User.h"
#include "Test.h"
#include <atomic>
#include <set>
#include <thread>

void ReplacePasteboard(); // Defined in TestPasteboard.mm

static void ProcessMessages()
{
	MSG message;
	while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessage(&message);
}

static LRESULT CALLBACK TestWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
	case WM_APP: // Destroys the window, and runs a nested message loop before returning
		DestroyWindow(hwnd);
		ProcessMessages();
		return 1;
	case WM_APP + 1: // Destroys the parent window from a message sent to the child
		DestroyWindow(GetParent(hwnd));
		ProcessMessages();
		return 1;
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

static HWND CreateTestWindow(HWND parent = nullptr)
{
	static bool registered = false;
	if (!registered)
	{
		WNDCLASSEX windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.lpfnWndProc = TestWindowProc;
		windowClass.lpszClassName = L"Test";
		registered = (RegisterClassEx(&windowClass) != 0);
	}
	return CreateWindowEx(0, L"Test", L"", (parent != nullptr)? WS_CHILD: WS_POPUP, 10, 20, 100, 50, parent, nullptr, nullptr, nullptr);
}

TEST(HandlesAreNeverReused)
{
	std::set<HWND> handles;
	for (int i = 0; i < 500; ++i)
	{
		HWND hwnd = CreateTestWindow();
		CHECK(IsWindow(hwnd));
		CHECK(handles.insert(hwnd).second);
		CHECK(DestroyWindow(hwnd));
		CHECK(!IsWindow(hwnd));
		ProcessMessages();
	}
	for (HWND hwnd : handles) CHECK(!IsWindow(hwnd));
}

TEST(WindowCanBeDestroyedByItsOwnMessage)
{
	HWND hwnd = CreateTestWindow();
	HWND child = CreateTestWindow(hwnd);
	CHECK(SendMessage(hwnd, WM_APP, 0, 0) == 1);
	CHECK(!IsWindow(hwnd) && !IsWindow(child));

	hwnd = CreateTestWindow();
	child = CreateTestWindow(hwnd);
	HWND button = CreateWindowEx(0, L"Button", L"Test", WS_CHILD, 0, 0, 10, 10, child, nullptr, nullptr, nullptr);
	CHECK(SendMessage(child, WM_APP + 1, 0, 0) == 1);
	CHECK(!IsWindow(hwnd) && !IsWindow(child) && !IsWindow(button));
	ProcessMessages();
}

TEST(PropertiesOfDestroyedWindows)
{
	HWND hwnd = CreateTestWindow();
	DestroyWindow(hwnd);
	ProcessMessages();
	RECT rect;
	CHECK(!GetClientRect(hwnd, &rect) && !GetWindowRect(hwnd, &rect));
	CHECK((GetWindowLongPtr(hwnd, GWLP_USERDATA) == 0) && (GetParent(hwnd) == nullptr));
	CHECK(!PostMessage(hwnd, WM_NULL, 0, 0));
}

TEST(PropertiesCanBeReadWhileMainThreadIsBusy)
{
	// This would never finish if reading a property needed the main thread
	HWND hwnd = CreateTestWindow();
	SetWindowLongPtr(hwnd, GWLP_USERDATA, 1234);
	bool succeeded = false;
	std::thread thread([&]
	{
		RECT rect;
		succeeded = GetClientRect(hwnd, &rect) && (rect.right == 100) && (rect.bottom == 50) && (GetWindowLongPtr(hwnd, GWLP_USERDATA) == 1234) && !IsWindowVisible(hwnd) && (GetFocus() == nullptr);
	});
	thread.join();
	CHECK(succeeded);
	DestroyWindow(hwnd);
}

TEST(PropertiesAreConsistentBetweenThreads)
{
	// The width and height are always changed together, so a reader should never see a size with only one of them changed.
	std::atomic<HWND> target(CreateTestWindow());
	std::atomic<bool> finished(false);
	std::atomic<int> mismatches(0), reads(0);
	std::thread thread([&]
	{
		while (!finished)
		{
			HWND hwnd = target;
			RECT rect;
			if (!GetClientRect(hwnd, &rect)) continue;
			if ((rect.right != 100) && (rect.right != rect.bottom)) ++mismatches;
			GetWindowRect(hwnd, &rect);
			GetParent(hwnd);
			GetAncestor(hwnd, GA_ROOT);
			GetWindowLongPtr(hwnd, GWL_STYLE);
			++reads;
		}
	});
	HWND parent = CreateTestWindow();
	for (int i = 0; i < 3000; ++i)
	{
		HWND hwnd = target;
		SetWindowPos(hwnd, nullptr, i % 7, i % 5, 50 + (i % 40), 50 + (i % 40), SWP_NOZORDER | SWP_NOACTIVATE);
		SetWindowLongPtr(hwnd, GWLP_USERDATA, i);
		if ((i % 10) == 0) SetParent(hwnd, ((i % 20) == 0)? parent: nullptr);
		if ((i % 100) == 99)
		{
			target = CreateTestWindow();
			DestroyWindow(hwnd);
			ProcessMessages();
		}
	}
	while (reads == 0) std::this_thread::yield();
	finished = true;
	thread.join();
	CHECK(mismatches == 0);
	DestroyWindow(target);
	DestroyWindow(parent);
	ProcessMessages();
}

static void SetClipboard(UINT format, const void* data, size_t size)
{
	HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
	memcpy(GlobalLock(memory), data, size);
	GlobalUnlock(memory);
	SetClipboardData(format, memory);
}

TEST(ClipboardText)
{
	ReplacePasteboard();

	// The hex editor only provides this type of text, and it can contain any value.
	const char data[] = "A9\x80\xFF";
	OpenClipboard(nullptr);
	SetClipboard(CF_TEXT, data, sizeof(data));
	CloseClipboard();
	OpenClipboard(nullptr);
	CHECK(IsClipboardFormatAvailable(CF_TEXT));
	CHECK(strcmp((const char*)GetClipboardData(CF_TEXT), data) == 0);
	CloseClipboard();

	// The unicode text is retained when both types are provided
	std::wstring text = FromUTF8("\xE6\x97\xA5 \xF0\x9F\x8E\xAE");
	OpenClipboard(nullptr);
	EmptyClipboard();
	CHECK(!IsClipboardFormatAvailable(CF_UNICODETEXT));
	SetClipboard(CF_UNICODETEXT, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
	SetClipboard(CF_TEXT, "?", 2);
	CHECK(text == (const wchar_t*)GetClipboardData(CF_UNICODETEXT));
	CloseClipboard();
}
