// Internal definitions for the window management part of the Win32 compatibility layer
#ifndef __WIN32COMPAT_USER_H__
#define __WIN32COMPAT_USER_H__
#include "Gdi.h"
#include "Platform.h"
#include "CommCtrl.h"
#include <functional>
#include <list>
#include <map>
#include <string>
#include <vector>

struct WindowClass
{
	std::wstring name;
	HINSTANCE instance;
	WNDPROC procedure;
	UINT style;
	int extraBytes;
	HBRUSH background;
	HCURSOR cursor;
	LPCWSTR menuName;
};

struct ScrollBarState { int min = 0, max = 100, page = 0, position = 0, trackPosition = 0; bool visible = false; };
struct WindowSubclass { SUBCLASSPROC callback; UINT_PTR id; DWORD_PTR refData; };
struct DialogState { DLGPROC procedure = nullptr; LRESULT messageResult = 0; LONG_PTR userData = 0; bool ended = false; INT_PTR result = 0; HFONT font = nullptr; HFONT createdFont = nullptr; HWND savedFocus = nullptr; };

// Windows belong to the main thread, and any function which changes a window is run on that thread. As on Windows, simple
// properties can still be read from any thread without waiting for the main thread. For this to be safe, the members in the
// first group can only be changed on the main thread while a WindowStateLock is held, and can only be read from another thread
// while it's held. The main thread can read them without a lock. Never send a message or call into Cocoa with the lock held.
struct Window
{
	HWND handle = nullptr;
	WindowClass* windowClass = nullptr;
	WNDPROC procedure = nullptr;
	DWORD style = 0;
	DWORD exStyle = 0;
	HINSTANCE instance = nullptr;
	LONG_PTR id = 0;
	LONG_PTR userData = 0;
	std::vector<unsigned char> extraBytes;
	Window* parent = nullptr;
	Window* owner = nullptr;
	RECT rect = {}; // Relative to the client area of the parent, or in screen coordinates for a top level window.
	RECT client = {}; // Relative to the top left of the window
	DialogState* dialog = nullptr;
	HMENU menu = nullptr;

	// Everything from here on is only used by the main thread
	std::wstring text;
	std::list<Window*> children; // Ordered from the top of the Z order to the bottom
	bool destroying = false;
	bool redrawEnabled = true;
	bool active = false;
	bool shown = false; // Set once the window has been shown for the first time

	// Painting
	SurfacePtr surface;
	bool updatePending = false;
	bool erasePending = false;
	RECT updateRect = {};

	// Non-client scroll bars, with the horizontal bar first.
	ScrollBarState scroll[2];

	std::list<WindowSubclass> subclasses;
	void* controlData = nullptr; // State for the built in controls
	PlatformWindow* platform = nullptr; // Only present for top level windows
	RECT normalRect = {};

	HWND Handle() const { return handle; }
};

class WindowStateLock
{
public:
	WindowStateLock();
	~WindowStateLock();
	WindowStateLock(const WindowStateLock&) = delete;
	WindowStateLock& operator=(const WindowStateLock&) = delete;
};

// Prevents destroyed windows from being freed. This is held while calling any code which could run a nested message loop, as
// the callers further up the stack may still be using a window which gets destroyed.
class WindowReleaseGuard
{
public:
	WindowReleaseGuard();
	~WindowReleaseGuard();
	WindowReleaseGuard(const WindowReleaseGuard&) = delete;
	WindowReleaseGuard& operator=(const WindowReleaseGuard&) = delete;
};

// Returns null if the window handle isn't valid. A handle is never reused, so this is always the case once the window has
// been destroyed. On the main thread, the object can be used until control returns to the outermost message loop. On any
// other thread, it can only be used while a WindowStateLock is held.
Window* GetWindowObject(HWND hwnd);
void ModifyWindowStyle(Window* window, DWORD stylesToRemove, DWORD stylesToAdd);
void InitializeWindowSystem(); // Has no effect after the first call
bool IsVisibleOnScreen(const Window* window);
void CollectChildren(Window* window, std::vector<HWND>& result); // Lists all of the descendants of the window
bool IsMainThread();
void InvokeOnMainThread(const std::function<void()>& function);
template<class F> auto CallOnMainThread(F function) -> decltype(function())
{
	decltype(function()) result;
	InvokeOnMainThread([&] { result = function(); });
	return result;
}
#define WIN32COMPAT_MARSHAL(call) if (!IsMainThread()) return CallOnMainThread([&] { return call; })

// Defined in Controls.cpp
void RegisterStandardControls();

// Defined in ScrollBars.cpp
void DrawArrow(HDC hdc, int centerX, int centerY, bool vertical, bool forward, COLORREF color);
void DrawScrollBar(HDC hdc, const RECT& rect, bool vertical, const ScrollBarState& state, bool enabled);
bool GetScrollThumb(const RECT& rect, bool vertical, const ScrollBarState& state, int& thumbStart, int& thumbEnd);
void TrackScrollBar(Window* window, HWND target, HWND control, const RECT& screenRect, bool vertical, ScrollBarState& state, POINT start, const std::function<void()>& redraw);

// Runs a nested message loop while the mouse is captured. The callback is given each mouse message, and returns false to end
// the loop. The loop also ends if the mouse capture is lost.
void RunMouseTrackingLoop(HWND hwnd, const std::function<bool(const MSG&)>& callback);
void DrawNonClientArea(Window* window);
void UpdateScrollBarState(ScrollBarState& state, const SCROLLINFO& info);
// Shows a popup menu with a list of items, and returns the index of the selected item, or -1 if nothing was selected.
int ShowSelectionMenu(HWND hwnd, const std::vector<std::wstring>& items, int checkedItem, int x, int y);
void InvalidateSurface(Window* window); // Schedules the window to be displayed again, without it being painted.

#endif
