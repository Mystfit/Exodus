// Win32 compatibility layer - windows, messages, input, and painting.
//
// Windows only exist within this layer. Each window has its own surface which holds its rendered content, and the surfaces
// for all the windows under a top level window are combined when the native window for it is displayed. This means that,
// unlike on Windows, a window never needs to be repainted just because another window was covering it.
//
// All windows belong to the main thread, as required by Cocoa. Calls made from other threads are run on the main thread.
#include "User.h"
#include <pthread.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <unordered_map>

typedef std::chrono::steady_clock Clock;

//----------------------------------------------------------------------------------------------------------------------
// State
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct Timer { HWND hwnd; UINT_PTR id; std::chrono::milliseconds interval; Clock::time_point due; TIMERPROC callback; };
struct Caret { Window* window = nullptr; int x = 0, y = 0, width = 0, height = 0; int hideCount = 1; bool blinkState = true; Clock::time_point nextBlink; };
struct SubclassFrame { HWND hwnd; std::vector<WindowSubclass> subclasses; size_t index; };
struct Invocation { const std::function<void()>* function; bool done; };

std::unordered_map<HWND, Window*> windowHandles;
std::recursive_mutex windowStateMutex;
std::vector<Window*> releasedWindows; // Destroyed windows which are waiting to be freed
int releaseGuardCount = 0;
std::list<Window*> topLevelWindows; // Ordered from the top of the Z order to the bottom
std::list<WindowClass*> windowClasses;
Window* desktopWindow = nullptr;
Window* focusWindow = nullptr;
Window* activeWindow = nullptr;
Window* captureWindow = nullptr;
Window* mouseLeaveWindow = nullptr;
Window* mainMenuWindow = nullptr;
bool paintNeeded = false;
std::list<Timer> timers;
Caret caret;
std::vector<SubclassFrame> subclassFrames;
HOOKPROC keyboardHook = nullptr;
HCURSOR currentCursor = nullptr;
std::atomic<bool> keyState[256];
std::wstring pendingCharacters;
std::deque<PlatformEvent> inputQueue;

std::mutex messageMutex;
std::condition_variable invocationComplete;
std::deque<MSG> messageQueue;
std::deque<Invocation*> invocationQueue;
bool quitPosted = false;
int quitCode = 0;
}

//----------------------------------------------------------------------------------------------------------------------
// Threads
//----------------------------------------------------------------------------------------------------------------------
bool IsMainThread() { return (pthread_main_np() != 0); }

void InvokeOnMainThread(const std::function<void()>& function)
{
	if (IsMainThread())
	{
		function();
		return;
	}
	Invocation invocation = {&function, false};
	std::unique_lock<std::mutex> lock(messageMutex);
	invocationQueue.push_back(&invocation);
	PlatformWakeMainThread();
	invocationComplete.wait(lock, [&] { return invocation.done; });
}

static void RunPendingInvocations()
{
	std::unique_lock<std::mutex> lock(messageMutex);
	while (!invocationQueue.empty())
	{
		Invocation* invocation = invocationQueue.front();
		invocationQueue.pop_front();
		lock.unlock();
		{
			WindowReleaseGuard guard;
			(*invocation->function)();
		}
		lock.lock();
		invocation->done = true;
		invocationComplete.notify_all();
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Window lookup and geometry
//----------------------------------------------------------------------------------------------------------------------
WindowStateLock::WindowStateLock() { windowStateMutex.lock(); }
WindowStateLock::~WindowStateLock() { windowStateMutex.unlock(); }
WindowReleaseGuard::WindowReleaseGuard() { ++releaseGuardCount; }
WindowReleaseGuard::~WindowReleaseGuard() { --releaseGuardCount; }

Window* GetWindowObject(HWND hwnd)
{
	if (hwnd == nullptr) return nullptr;
	WindowStateLock lock;
	auto entry = windowHandles.find(hwnd);
	return (entry != windowHandles.end())? entry->second: nullptr;
}

static void AddWindowHandle(Window* window)
{
	// Handles are allocated from a 64-bit counter instead of using the address of the window, so they're never reused. This
	// starts above the values which have a special meaning, such as HWND_BROADCAST.
	static ULONG_PTR nextHandle = 0x10000;
	WindowStateLock lock;
	window->handle = (HWND)nextHandle;
	nextHandle += 4;
	windowHandles[window->handle] = window;
}

static void FreeReleasedWindows()
{
	if (releaseGuardCount > 0) return;
	for (Window* window : releasedWindows)
	{
		if ((window->dialog != nullptr) && (window->dialog->createdFont != nullptr)) DeleteObject(window->dialog->createdFont);
		delete window->dialog;
		delete window;
	}
	releasedWindows.clear();
}

void ModifyWindowStyle(Window* window, DWORD stylesToRemove, DWORD stylesToAdd)
{
	WindowStateLock lock;
	window->style = (window->style & ~stylesToRemove) | stylesToAdd;
}

static bool UsesNativeFrame(DWORD style, DWORD exStyle)
{
	return ((style & (WS_CHILD | WS_POPUP)) == 0) && ((style & WS_CAPTION) == WS_CAPTION) && ((exStyle & WS_EX_TOOLWINDOW) == 0);
}

static int GetCaptionHeight(DWORD style, DWORD exStyle)
{
	if ((style & WS_CAPTION) != WS_CAPTION) return 0;
	return GetSystemMetrics(((exStyle & WS_EX_TOOLWINDOW) != 0)? SM_CYSMCAPTION: SM_CYCAPTION);
}

static int GetFrameBorder(DWORD style, DWORD exStyle)
{
	if (UsesNativeFrame(style, exStyle)) return 0;
	if ((style & WS_THICKFRAME) != 0) return GetSystemMetrics(SM_CXSIZEFRAME);
	if (((style & WS_DLGFRAME) != 0) || ((exStyle & WS_EX_DLGMODALFRAME) != 0)) return GetSystemMetrics(SM_CXFIXEDFRAME);
	return ((style & WS_BORDER) != 0)? 1: 0;
}

// Calculates the size of the window frame on each edge, not including scroll bars.
static RECT GetFrameSize(DWORD style, DWORD exStyle)
{
	int border = GetFrameBorder(style, exStyle);
	int edge = border + (((exStyle & WS_EX_CLIENTEDGE) != 0)? 1: 0);
	int caption = UsesNativeFrame(style, exStyle)? PlatformGetTitleBarHeight(): GetCaptionHeight(style, exStyle);
	return RECT{edge, edge + caption, edge, edge};
}

static bool IsTopLevel(const Window* window) { return (window->parent == nullptr); }

static POINT GetScreenPosition(const Window* window)
{
	POINT position = {window->rect.left, window->rect.top};
	for (const Window* parent = window->parent; parent != nullptr; parent = parent->parent)
	{
		position.x += parent->rect.left + parent->client.left;
		position.y += parent->rect.top + parent->client.top;
	}
	return position;
}

static RECT GetScreenRect(const Window* window)
{
	POINT position = GetScreenPosition(window);
	return RECT{position.x, position.y, position.x + (window->rect.right - window->rect.left), position.y + (window->rect.bottom - window->rect.top)};
}

bool IsVisibleOnScreen(const Window* window)
{
	for (; window != nullptr; window = window->parent)
	{
		if ((window->style & WS_VISIBLE) == 0) return false;
	}
	return true;
}

static Window* GetTopLevelWindow(Window* window)
{
	while ((window != nullptr) && (window->parent != nullptr)) window = window->parent;
	return window;
}

static void UpdateClientArea(Window* window)
{
	int width = window->rect.right - window->rect.left;
	int height = window->rect.bottom - window->rect.top;
	RECT frame = GetFrameSize(window->style, window->exStyle);
	RECT client = {frame.left, frame.top, width - frame.right, height - frame.bottom};
	if ((window->style & WS_VSCROLL) != 0) client.right -= GetSystemMetrics(SM_CXVSCROLL);
	if ((window->style & WS_HSCROLL) != 0) client.bottom -= GetSystemMetrics(SM_CYHSCROLL);
	client.right = std::max(client.right, client.left);
	client.bottom = std::max(client.bottom, client.top);
	WindowStateLock lock;
	window->client = client;
}

//----------------------------------------------------------------------------------------------------------------------
// Displaying windows
//----------------------------------------------------------------------------------------------------------------------
static void DisplayRect(Window* window, const RECT& rect)
{
	// Schedule an area of a window to be displayed, with the area given relative to the top left of the window.
	if (!IsVisibleOnScreen(window)) return;
	Window* topLevel = GetTopLevelWindow(window);
	if (topLevel->platform == nullptr) return;
	POINT position = GetScreenPosition(window);
	int offsetX = position.x - topLevel->rect.left;
	int offsetY = position.y - topLevel->rect.top;
	PlatformInvalidateWindow(topLevel->platform, PlatformRect{rect.left + offsetX, rect.top + offsetY, rect.right + offsetX, rect.bottom + offsetY});
}

void InvalidateSurface(Window* window)
{
	DisplayRect(window, RECT{0, 0, window->rect.right - window->rect.left, window->rect.bottom - window->rect.top});
}

static SurfacePtr GetWindowSurface(Window* window)
{
	int width = std::max(1, (int)(window->rect.right - window->rect.left));
	int height = std::max(1, (int)(window->rect.bottom - window->rect.top));
	if ((window->surface == nullptr) || (window->surface->width != width) || (window->surface->height != height))
	{
		// Retain the existing client content until the window is painted, to avoid flickering while resizing.
		SurfacePtr previous = window->surface;
		window->surface = std::make_shared<Surface>(width, height, GetDisplayScale(), 0);
		if (previous != nullptr)
		{
			CompositeSurface(*window->surface, *previous, 0, 0, RECT{window->client.left, window->client.top, window->client.right, window->client.bottom});
		}
		DrawNonClientArea(window);
	}
	return window->surface;
}

static void CompositeWindow(Surface& target, Window* window, int x, int y, RECT clip)
{
	if ((window->style & WS_VISIBLE) == 0) return;
	RECT windowRect = {x, y, x + (window->rect.right - window->rect.left), y + (window->rect.bottom - window->rect.top)};
	if (!IntersectRects(clip, windowRect)) return;
	if (window->surface != nullptr) CompositeSurface(target, *window->surface, x, y, clip);
	RECT clientRect = {x + window->client.left, y + window->client.top, x + window->client.right, y + window->client.bottom};
	if (!IntersectRects(clip, clientRect)) return;
	// Labels in a dialog often overlap the controls which follow them. As they don't clip their siblings, the other
	// controls are painted over them.
	auto isLabel = [](const Window* child) { return ((child->style & WS_CLIPSIBLINGS) == 0) && (child->windowClass->name == L"Static"); };
	for (auto i = window->children.rbegin(); i != window->children.rend(); ++i)
	{
		if (isLabel(*i)) CompositeWindow(target, *i, clientRect.left + (*i)->rect.left, clientRect.top + (*i)->rect.top, clip);
	}
	for (auto i = window->children.rbegin(); i != window->children.rend(); ++i)
	{
		if (!isLabel(*i)) CompositeWindow(target, *i, clientRect.left + (*i)->rect.left, clientRect.top + (*i)->rect.top, clip);
	}
	if ((caret.window == window) && (caret.hideCount <= 0) && caret.blinkState)
	{
		RECT caretRect = {clientRect.left + caret.x, clientRect.top + caret.y, clientRect.left + caret.x + caret.width, clientRect.top + caret.y + caret.height};
		Surface caretSurface(std::max(1, caret.width), std::max(1, caret.height), 1, 0xFF000000u);
		CompositeSurface(target, caretSurface, caretRect.left, caretRect.top, clip);
	}
}

void Win32PaintWindow(void* owner, CGContextRef context, const PlatformRect& dirtyRect)
{
	Window* window = GetWindowObject((HWND)owner);
	if (window == nullptr) return;
	RECT area = {0, 0, window->rect.right - window->rect.left, window->rect.bottom - window->rect.top};
	RECT dirty = {dirtyRect.left, dirtyRect.top, dirtyRect.right, dirtyRect.bottom};
	if (!IntersectRects(area, dirty)) return;
	Surface target(area.right - area.left, area.bottom - area.top, GetDisplayScale(), 0xFFFFFFFFu);
	CompositeWindow(target, window, -area.left, -area.top, RECT{0, 0, target.width, target.height});

	// Windows are drawn using the scale of the sharpest display. If this window is on a display with a lower scale, reduce
	// it here by averaging the pixels. Leaving this to CoreGraphics gives uneven text, which also changes depending on the
	// area which is being updated.
	double contextScale = std::abs(CGContextGetUserSpaceToDeviceSpaceTransform(context).a);
	int reduction = std::max(1, (int)std::lround(target.scale / std::max(contextScale, 0.01)));
	reduction = std::min(reduction, target.scale);
	std::unique_ptr<Surface> reducedTarget;
	if ((reduction > 1) && ((target.scale % reduction) == 0))
	{
		reducedTarget.reset(new Surface(target.width, target.height, target.scale / reduction, 0xFFFFFFFFu));
		ReduceSurface(*reducedTarget, target);
	}
	CGImageRef image = CreateImageFromSurface((reducedTarget != nullptr)? *reducedTarget: target);
	CGContextSaveGState(context);
	CGContextSetInterpolationQuality(context, (contextScale == (double)(target.scale / reduction))? kCGInterpolationNone: kCGInterpolationHigh);
	CGContextSetBlendMode(context, kCGBlendModeCopy);
	CGContextTranslateCTM(context, area.left, area.bottom);
	CGContextScaleCTM(context, 1, -1);
	CGContextDrawImage(context, CGRectMake(0, 0, target.width, target.height), image);
	CGContextRestoreGState(context);
	CGImageRelease(image);
}

//----------------------------------------------------------------------------------------------------------------------
// Non-client area
//----------------------------------------------------------------------------------------------------------------------
static RECT GetCloseButtonRect(Window* window)
{
	int border = GetFrameBorder(window->style, window->exStyle);
	int captionHeight = GetCaptionHeight(window->style, window->exStyle);
	int width = window->rect.right - window->rect.left;
	return RECT{width - border - captionHeight, border, width - border, border + captionHeight};
}

static RECT GetNonClientScrollBarRect(Window* window, bool vertical)
{
	if (vertical) return RECT{window->client.right, window->client.top, window->client.right + GetSystemMetrics(SM_CXVSCROLL), window->client.bottom};
	return RECT{window->client.left, window->client.bottom, window->client.right, window->client.bottom + GetSystemMetrics(SM_CYHSCROLL)};
}

void DrawNonClientArea(Window* window)
{
	SurfacePtr surface = window->surface;
	if (surface == nullptr) return;
	DeviceContext* dc = CreateDeviceContext(surface);
	HDC hdc = (HDC)dc;
	int width = surface->width;
	int height = surface->height;
	int border = GetFrameBorder(window->style, window->exStyle);
	RECT rect = {0, 0, width, height};
	if (border > 0)
	{
		// Draw the frame around the edge of the window
		HBRUSH frameBrush = CreateSolidBrush((border == 1)? RGB(150, 150, 150): (window->active? RGB(120, 130, 145): RGB(165, 170, 178)));
		HBRUSH faceBrush = GetSysColorBrush(COLOR_3DFACE);
		const RECT edges[] = {{0, 0, width, border}, {0, height - border, width, height}, {0, 0, border, height}, {width - border, 0, width, height}};
		for (const RECT& edge : edges) FillRect(hdc, &edge, faceBrush);
		FrameRect(hdc, &rect, frameBrush);
		DeleteObject(frameBrush);
	}
	int captionHeight = UsesNativeFrame(window->style, window->exStyle)? 0: GetCaptionHeight(window->style, window->exStyle);
	if (captionHeight > 0)
	{
		RECT captionRect = {border, border, width - border, border + captionHeight};
		bool active = window->active;
		for (Window* parent = window->parent; !active && (parent != nullptr); parent = parent->parent)
		{
			// A docked window appears active when it contains the focus
			for (Window* focus = focusWindow; !active && (focus != nullptr); focus = focus->parent) active = (focus == window);
			break;
		}
		HBRUSH captionBrush = CreateSolidBrush(active? RGB(191, 205, 219): RGB(222, 226, 231));
		FillRect(hdc, &captionRect, captionBrush);
		DeleteObject(captionBrush);
		SetBkMode(hdc, TRANSPARENT);
		SetTextColor(hdc, active? RGB(20, 20, 20): RGB(90, 90, 90));
		RECT textRect = {captionRect.left + 5, captionRect.top, captionRect.right - 4, captionRect.bottom};
		if ((window->style & WS_SYSMENU) != 0)
		{
			RECT closeRect = GetCloseButtonRect(window);
			textRect.right = closeRect.left - 2;
			int centerX = (closeRect.left + closeRect.right) / 2;
			int centerY = (closeRect.top + closeRect.bottom) / 2;
			HGDIOBJ previousPen = SelectObject(hdc, CreatePen(PS_SOLID, 1, RGB(70, 70, 70)));
			MoveToEx(hdc, centerX - 4, centerY - 4, nullptr);
			LineTo(hdc, centerX + 3, centerY + 3);
			MoveToEx(hdc, centerX - 4, centerY + 3, nullptr);
			LineTo(hdc, centerX + 3, centerY - 4);
			DeleteObject(SelectObject(hdc, previousPen));
		}
		DrawText(hdc, window->text.c_str(), (int)window->text.size(), &textRect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
	}
	if ((window->exStyle & WS_EX_CLIENTEDGE) != 0)
	{
		RECT frame = GetFrameSize(window->style, window->exStyle);
		RECT edgeRect = {frame.left - 1, frame.top - 1, width - (frame.right - 1), height - (frame.bottom - 1)};
		HBRUSH edgeBrush = CreateSolidBrush(RGB(170, 174, 179));
		FrameRect(hdc, &edgeRect, edgeBrush);
		DeleteObject(edgeBrush);
	}
	bool enabled = ((window->style & WS_DISABLED) == 0);
	if ((window->style & WS_VSCROLL) != 0) DrawScrollBar(hdc, GetNonClientScrollBarRect(window, true), true, window->scroll[1], enabled);
	if ((window->style & WS_HSCROLL) != 0) DrawScrollBar(hdc, GetNonClientScrollBarRect(window, false), false, window->scroll[0], enabled);
	if ((window->style & (WS_VSCROLL | WS_HSCROLL)) == (WS_VSCROLL | WS_HSCROLL))
	{
		RECT corner = {window->client.right, window->client.bottom, window->client.right + GetSystemMetrics(SM_CXVSCROLL), window->client.bottom + GetSystemMetrics(SM_CYHSCROLL)};
		FillRect(hdc, &corner, GetSysColorBrush(COLOR_3DFACE));
	}
	DeleteDC(hdc);
	InvalidateSurface(window);
}

static LRESULT HitTestNonClient(Window* window, POINT screenPoint)
{
	RECT rect = GetScreenRect(window);
	if (!PtInRect(&rect, screenPoint)) return HTNOWHERE;
	POINT point = {screenPoint.x - rect.left, screenPoint.y - rect.top};
	if (PtInRect(&window->client, point)) return HTCLIENT;
	if (UsesNativeFrame(window->style, window->exStyle)) return HTCAPTION;
	int width = rect.right - rect.left;
	int height = rect.bottom - rect.top;
	int border = GetFrameBorder(window->style, window->exStyle);
	if ((point.x < border) || (point.y < border) || (point.x >= (width - border)) || (point.y >= (height - border)))
	{
		if ((window->style & WS_THICKFRAME) == 0) return HTBORDER;
		const int cornerSize = 14;
		bool left = (point.x < cornerSize), right = (point.x >= (width - cornerSize));
		bool top = (point.y < cornerSize), bottom = (point.y >= (height - cornerSize));
		if (top && left) return HTTOPLEFT;
		if (top && right) return HTTOPRIGHT;
		if (bottom && left) return HTBOTTOMLEFT;
		if (bottom && right) return HTBOTTOMRIGHT;
		if (point.x < border) return HTLEFT;
		if (point.x >= (width - border)) return HTRIGHT;
		return (point.y < border)? HTTOP: HTBOTTOM;
	}
	if (point.y < (border + GetCaptionHeight(window->style, window->exStyle)))
	{
		RECT closeRect = GetCloseButtonRect(window);
		return (((window->style & WS_SYSMENU) != 0) && PtInRect(&closeRect, point))? HTCLOSE: HTCAPTION;
	}
	RECT scrollRect = GetNonClientScrollBarRect(window, true);
	if (((window->style & WS_VSCROLL) != 0) && PtInRect(&scrollRect, point)) return HTVSCROLL;
	scrollRect = GetNonClientScrollBarRect(window, false);
	if (((window->style & WS_HSCROLL) != 0) && PtInRect(&scrollRect, point)) return HTHSCROLL;
	return HTBORDER;
}

void RunMouseTrackingLoop(HWND hwnd, const std::function<bool(const MSG&)>& callback)
{
	WindowReleaseGuard guard;
	SetCapture(hwnd);
	MSG message;
	while (GetCapture() == hwnd)
	{
		if (GetMessage(&message, nullptr, 0, 0) == 0)
		{
			PostQuitMessage((int)message.wParam);
			break;
		}
		if ((message.hwnd == hwnd) && (message.message >= WM_MOUSEFIRST) && (message.message <= WM_MOUSELAST))
		{
			if (!callback(message)) break;
			continue;
		}
		TranslateMessage(&message);
		DispatchMessage(&message);
	}
	if (GetCapture() == hwnd) ReleaseCapture();
}

static void RunMoveSizeLoop(HWND hwnd, UINT edge)
{
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return;
	POINT start;
	GetCursorPos(&start);
	RECT startRect = GetScreenRect(window);
	bool buttonPressed = ((PlatformGetPressedMouseButtons() & 1) != 0);
	bool sizing = (edge != 0);
	POINT lastPosition = {start.x, start.y};
	SendMessage(hwnd, WM_ENTERSIZEMOVE, 0, 0);
	auto update = [&](POINT cursor)
	{
		if ((cursor.x == lastPosition.x) && (cursor.y == lastPosition.y)) return;
		lastPosition = cursor;
		RECT rect = startRect;
		int deltaX = cursor.x - start.x;
		int deltaY = cursor.y - start.y;
		if (!sizing)
		{
			rect.left += deltaX; rect.right += deltaX;
			rect.top += deltaY; rect.bottom += deltaY;
			SendMessage(hwnd, WM_MOVING, 0, (LPARAM)&rect);
		}
		else
		{
			const int minSize = 40;
			if ((edge == WMSZ_LEFT) || (edge == WMSZ_TOPLEFT) || (edge == WMSZ_BOTTOMLEFT)) rect.left = std::min(rect.left + deltaX, rect.right - minSize);
			if ((edge == WMSZ_RIGHT) || (edge == WMSZ_TOPRIGHT) || (edge == WMSZ_BOTTOMRIGHT)) rect.right = std::max(rect.right + deltaX, rect.left + minSize);
			if ((edge == WMSZ_TOP) || (edge == WMSZ_TOPLEFT) || (edge == WMSZ_TOPRIGHT)) rect.top = std::min(rect.top + deltaY, rect.bottom - minSize);
			if ((edge == WMSZ_BOTTOM) || (edge == WMSZ_BOTTOMLEFT) || (edge == WMSZ_BOTTOMRIGHT)) rect.bottom = std::max(rect.bottom + deltaY, rect.top + minSize);
			SendMessage(hwnd, WM_SIZING, edge, (LPARAM)&rect);
		}

		// The position is always applied here, even if the move operation was just canceled by the handler for the above
		// message. Exodus relies on this when a docked window is being separated from its parent.
		Window* target = GetWindowObject(hwnd);
		if (target == nullptr) return;
		POINT position = {rect.left, rect.top};
		if (target->parent != nullptr) ScreenToClient(target->parent->Handle(), &position);
		SetWindowPos(hwnd, nullptr, position.x, position.y, rect.right - rect.left, rect.bottom - rect.top, SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | (sizing? 0: SWP_NOSIZE));
	};
	RunMouseTrackingLoop(hwnd, [&](const MSG& message)
	{
		if ((message.message == WM_MOUSEMOVE) || (message.message == WM_LBUTTONUP))
		{
			// If the button was already released before we started, finish on the first event.
			update(message.pt);
			return (message.message == WM_MOUSEMOVE) && buttonPressed && (GetWindowObject(hwnd) != nullptr);
		}
		return true;
	});
	SendMessage(hwnd, WM_EXITSIZEMOVE, 0, 0);
}

static void HandleNonClientButtonDown(Window* window, LRESULT hitCode, POINT screenPoint)
{
	HWND hwnd = window->Handle();
	switch (hitCode)
	{
	case HTCLOSE:
	{
		bool overButton = true;
		RunMouseTrackingLoop(hwnd, [&](const MSG& message)
		{
			overButton = (HitTestNonClient(window, message.pt) == HTCLOSE);
			return (message.message != WM_LBUTTONUP);
		});
		if (overButton) PostMessage(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
		return;
	}
	case HTVSCROLL:
	case HTHSCROLL:
	{
		bool vertical = (hitCode == HTVSCROLL);
		RECT rect = GetNonClientScrollBarRect(window, vertical);
		POINT position = GetScreenPosition(window);
		RECT screenRect = {rect.left + position.x, rect.top + position.y, rect.right + position.x, rect.bottom + position.y};
		TrackScrollBar(window, hwnd, nullptr, screenRect, vertical, window->scroll[vertical? 1: 0], screenPoint, [=] { DrawNonClientArea(window); });
		return;
	}
	case HTCAPTION: case HTLEFT: case HTRIGHT: case HTTOP: case HTTOPLEFT: case HTTOPRIGHT: case HTBOTTOM: case HTBOTTOMLEFT: case HTBOTTOMRIGHT: case HTBORDER:
	{
		// Wait for the mouse to move before starting an operation, so that a click can be told apart from a drag.
		bool dragged = false;
		RunMouseTrackingLoop(hwnd, [&](const MSG& message)
		{
			dragged = (message.message == WM_MOUSEMOVE) && ((abs(message.pt.x - screenPoint.x) > 2) || (abs(message.pt.y - screenPoint.y) > 2));
			return !dragged && (message.message != WM_LBUTTONUP);
		});
		if (!dragged)
		{
			PostMessage(hwnd, WM_NCLBUTTONUP, (WPARAM)hitCode, MAKELPARAM(screenPoint.x, screenPoint.y));
			return;
		}
		if (hitCode == HTBORDER) return;
		SendMessage(hwnd, WM_SYSCOMMAND, (hitCode == HTCAPTION)? (SC_MOVE | HTCAPTION): (SC_SIZE | (hitCode - HTLEFT + WMSZ_LEFT)), MAKELPARAM(screenPoint.x, screenPoint.y));
		return;
	}
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Calling window procedures
//----------------------------------------------------------------------------------------------------------------------
static LRESULT CallWindow(Window* window, UINT message, WPARAM wParam, LPARAM lParam)
{
	WindowReleaseGuard guard;
	if (window->subclasses.empty()) return window->procedure(window->Handle(), message, wParam, lParam);
	subclassFrames.push_back(SubclassFrame{window->Handle(), std::vector<WindowSubclass>(window->subclasses.begin(), window->subclasses.end()), 0});
	WindowSubclass subclass = subclassFrames.back().subclasses[0];
	LRESULT result = subclass.callback(window->Handle(), message, wParam, lParam, subclass.id, subclass.refData);
	subclassFrames.pop_back();
	return result;
}

LRESULT DefSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return 0;
	for (size_t i = subclassFrames.size(); i > 0; --i)
	{
		if (subclassFrames[i - 1].hwnd != hwnd) continue;
		size_t nextIndex = ++subclassFrames[i - 1].index;
		LRESULT result;
		if (nextIndex < subclassFrames[i - 1].subclasses.size())
		{
			WindowSubclass subclass = subclassFrames[i - 1].subclasses[nextIndex];
			result = subclass.callback(hwnd, message, wParam, lParam, subclass.id, subclass.refData);
		}
		else
		{
			result = window->procedure(hwnd, message, wParam, lParam);
		}
		--subclassFrames[i - 1].index;
		return result;
	}
	return window->procedure(hwnd, message, wParam, lParam);
}

BOOL SetWindowSubclass(HWND hwnd, SUBCLASSPROC callback, UINT_PTR subclassID, DWORD_PTR refData)
{
	WIN32COMPAT_MARSHAL(SetWindowSubclass(hwnd, callback, subclassID, refData));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	for (WindowSubclass& subclass : window->subclasses)
	{
		if ((subclass.callback == callback) && (subclass.id == subclassID))
		{
			subclass.refData = refData;
			return TRUE;
		}
	}
	window->subclasses.push_front(WindowSubclass{callback, subclassID, refData});
	return TRUE;
}

BOOL GetWindowSubclass(HWND hwnd, SUBCLASSPROC callback, UINT_PTR subclassID, DWORD_PTR* refData)
{
	WIN32COMPAT_MARSHAL(GetWindowSubclass(hwnd, callback, subclassID, refData));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	for (const WindowSubclass& subclass : window->subclasses)
	{
		if ((subclass.callback != callback) || (subclass.id != subclassID)) continue;
		if (refData != nullptr) *refData = subclass.refData;
		return TRUE;
	}
	return FALSE;
}

BOOL RemoveWindowSubclass(HWND hwnd, SUBCLASSPROC callback, UINT_PTR subclassID)
{
	WIN32COMPAT_MARSHAL(RemoveWindowSubclass(hwnd, callback, subclassID));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	window->subclasses.remove_if([&](const WindowSubclass& subclass) { return (subclass.callback == callback) && (subclass.id == subclassID); });
	return TRUE;
}

LRESULT SendMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	WIN32COMPAT_MARSHAL(SendMessage(hwnd, message, wParam, lParam));
	Window* window = GetWindowObject(hwnd);
	return (window != nullptr)? CallWindow(window, message, wParam, lParam): 0;
}

BOOL PostMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	if ((hwnd != nullptr) && (GetWindowObject(hwnd) == nullptr)) return FALSE;
	MSG entry = {hwnd, message, wParam, lParam, GetTickCount(), {}};
	{
		std::unique_lock<std::mutex> lock(messageMutex);
		messageQueue.push_back(entry);
	}
	PlatformWakeMainThread();
	return TRUE;
}

void PostQuitMessage(int exitCode)
{
	std::unique_lock<std::mutex> lock(messageMutex);
	quitPosted = true;
	quitCode = exitCode;
}

//----------------------------------------------------------------------------------------------------------------------
// Input
//----------------------------------------------------------------------------------------------------------------------
static Window* FindWindowFromPoint(Window* window, POINT screenPoint, LRESULT& hitCode)
{
	RECT rect = GetScreenRect(window);
	if (((window->style & WS_VISIBLE) == 0) || !PtInRect(&rect, screenPoint)) return nullptr;
	if ((window->style & WS_DISABLED) != 0) return nullptr;
	RECT clientRect = {rect.left + window->client.left, rect.top + window->client.top, rect.left + window->client.right, rect.top + window->client.bottom};
	if (PtInRect(&clientRect, screenPoint))
	{
		std::vector<Window*> children(window->children.begin(), window->children.end());
		for (Window* child : children)
		{
			Window* result = FindWindowFromPoint(child, screenPoint, hitCode);
			if (result != nullptr) return result;
		}
	}
	LRESULT result = SendMessage(window->Handle(), WM_NCHITTEST, 0, MAKELPARAM(screenPoint.x, screenPoint.y));
	if (result == HTTRANSPARENT) return nullptr;
	hitCode = result;
	return window;
}

static WPARAM GetMouseKeyFlags()
{
	WPARAM flags = 0;
	if (keyState[VK_LBUTTON]) flags |= MK_LBUTTON;
	if (keyState[VK_RBUTTON]) flags |= MK_RBUTTON;
	if (keyState[VK_MBUTTON]) flags |= MK_MBUTTON;
	if (keyState[VK_SHIFT]) flags |= MK_SHIFT;
	if (keyState[VK_CONTROL]) flags |= MK_CONTROL;
	return flags;
}

static void NotifyMouseLeave(Window* newWindow)
{
	if ((mouseLeaveWindow != nullptr) && (mouseLeaveWindow != newWindow))
	{
		HWND hwnd = mouseLeaveWindow->Handle();
		mouseLeaveWindow = nullptr;
		PostMessage(hwnd, WM_MOUSELEAVE, 0, 0);
	}
}

static bool TranslateMouseEvent(const PlatformEvent& event, MSG& message)
{
	static const int buttonKeys[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON};
	if ((event.type == PlatformEventType::MouseDown) || (event.type == PlatformEventType::MouseUp))
	{
		keyState[buttonKeys[event.button]] = (event.type == PlatformEventType::MouseDown);
	}
	POINT screenPoint = {event.x, event.y};
	Window* topLevel = GetWindowObject((HWND)event.owner);
	Window* target = captureWindow;
	LRESULT hitCode = HTCLIENT;
	if (target == nullptr)
	{
		if (topLevel == nullptr) return false;
		if ((topLevel->style & WS_DISABLED) != 0)
		{
			// A modal dialog is open for this window, so bring it to the front.
			if (event.type == PlatformEventType::MouseDown)
			{
				for (Window* window : topLevelWindows)
				{
					if (((window->style & WS_VISIBLE) == 0) || ((window->style & WS_DISABLED) != 0) || (window->owner != topLevel)) continue;
					SetActiveWindow(window->Handle());
					break;
				}
			}
			return false;
		}
		target = FindWindowFromPoint(topLevel, screenPoint, hitCode);
		if (target == nullptr) return false;
	}
	HWND hwnd = target->Handle();
	NotifyMouseLeave(target);

	if (event.type == PlatformEventType::MouseDown)
	{
		// Notify the parent windows of the click, and activate the window.
		static const UINT notifyMessages[] = {WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN};
		if (captureWindow == nullptr)
		{
			for (Window* window = target; (window != nullptr) && (window->parent != nullptr) && ((window->exStyle & WS_EX_NOPARENTNOTIFY) == 0); window = window->parent)
			{
				POINT point = screenPoint;
				ScreenToClient(window->parent->Handle(), &point);
				SendMessage(window->parent->Handle(), WM_PARENTNOTIFY, notifyMessages[event.button], MAKELPARAM(point.x, point.y));
			}
			if ((topLevel != nullptr) && (topLevel != activeWindow) && ((topLevel->exStyle & WS_EX_NOACTIVATE) == 0)) SetActiveWindow(topLevel->Handle());
		}
		if (GetWindowObject(hwnd) == nullptr) return false;
	}
	if ((event.type == PlatformEventType::MouseMove) && (captureWindow == nullptr))
	{
		SendMessage(hwnd, WM_SETCURSOR, (WPARAM)hwnd, MAKELPARAM(hitCode, WM_MOUSEMOVE));
	}

	message = {};
	message.hwnd = hwnd;
	message.time = GetTickCount();
	message.pt = screenPoint;
	if (event.type == PlatformEventType::MouseWheel)
	{
		message.message = WM_MOUSEWHEEL;
		message.wParam = MAKEWPARAM(GetMouseKeyFlags(), event.wheelDelta);
		message.lParam = MAKELPARAM(screenPoint.x, screenPoint.y);
		return true;
	}
	bool client = (hitCode == HTCLIENT);
	static const UINT buttonMessages[] = {WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN};
	UINT mouseMessage = WM_MOUSEMOVE;
	if (event.type != PlatformEventType::MouseMove)
	{
		bool doubleClick = (event.type == PlatformEventType::MouseDown) && ((event.clickCount % 2) == 0) && (!client || ((target->windowClass->style & CS_DBLCLKS) != 0));
		mouseMessage = buttonMessages[event.button] + ((event.type == PlatformEventType::MouseUp)? 1: (doubleClick? 2: 0));
	}
	if (client)
	{
		POINT point = screenPoint;
		ScreenToClient(hwnd, &point);
		message.message = mouseMessage;
		message.wParam = GetMouseKeyFlags();
		message.lParam = MAKELPARAM(point.x, point.y);
	}
	else
	{
		message.message = (mouseMessage - WM_MOUSEMOVE) + WM_NCMOUSEMOVE;
		message.wParam = (WPARAM)hitCode;
		message.lParam = MAKELPARAM(screenPoint.x, screenPoint.y);
	}
	return true;
}

static bool TranslateKeyEvent(const PlatformEvent& event, MSG& message)
{
	bool keyDown = (event.type == PlatformEventType::KeyDown);
	keyState[event.virtualKey & 0xFF] = keyDown;
	Window* target = (focusWindow != nullptr)? focusWindow: activeWindow;
	if ((target == nullptr) || (event.virtualKey == 0)) return false;
	bool systemKey = (event.virtualKey == VK_F10) || (keyState[VK_MENU] && !keyState[VK_CONTROL]);
	message = {};
	message.hwnd = target->Handle();
	message.message = keyDown? (systemKey? WM_SYSKEYDOWN: WM_KEYDOWN): (systemKey? WM_SYSKEYUP: WM_KEYUP);
	message.wParam = (WPARAM)event.virtualKey;
	message.lParam = 1 | ((event.repeat || !keyDown)? ((LPARAM)1 << 30): 0) | (keyDown? 0: ((LPARAM)1 << 31));
	message.time = GetTickCount();
	GetCursorPos(&message.pt);
	pendingCharacters = keyDown? event.characters: L"";
	if ((keyboardHook != nullptr) && (keyboardHook(HC_ACTION, message.wParam, message.lParam) != 0)) return false;
	return true;
}

static void HandleActivation(Window* window, bool active)
{
	if (active)
	{
		if (activeWindow == window) return;
		Window* previous = activeWindow;
		activeWindow = window;
		if ((previous != nullptr) && previous->active)
		{
			previous->active = false;
			SendMessage(previous->Handle(), WM_NCACTIVATE, FALSE, 0);
			SendMessage(previous->Handle(), WM_ACTIVATE, WA_INACTIVE, (LPARAM)window->Handle());
			DrawNonClientArea(previous);
		}
		topLevelWindows.remove(window);
		topLevelWindows.push_front(window);
		window->active = true;
		SendMessage(window->Handle(), WM_NCACTIVATE, TRUE, 0);
		SendMessage(window->Handle(), WM_ACTIVATE, WA_ACTIVE, (LPARAM)((previous != nullptr)? previous->Handle(): nullptr));
		if (GetWindowObject(window->Handle()) != nullptr) DrawNonClientArea(window);
	}
	else if (activeWindow == window)
	{
		activeWindow = nullptr;
		window->active = false;
		SendMessage(window->Handle(), WM_NCACTIVATE, FALSE, 0);
		SendMessage(window->Handle(), WM_ACTIVATE, WA_INACTIVE, 0);
		if (GetWindowObject(window->Handle()) != nullptr) DrawNonClientArea(window);

		// Release any keys which are pressed, as we won't be notified when they're released.
		for (int key = 0; key < 256; ++key)
		{
			bool isMouseButton = (key <= VK_MBUTTON);
			if (keyState[key] && !isMouseButton && (focusWindow != nullptr)) PostMessage(focusWindow->Handle(), WM_KEYUP, (WPARAM)key, ((LPARAM)3 << 30) | 1);
			if (!isMouseButton) keyState[key] = false;
		}
	}
}

static void ApplyWindowRect(Window* window, const RECT& newRect, bool frameChanged);
static void PaintPendingWindows();

void Win32HandleEvent(const PlatformEvent& event)
{
	WindowReleaseGuard guard;
	Window* window = GetWindowObject((HWND)event.owner);
	switch (event.type)
	{
	case PlatformEventType::Activate:
	case PlatformEventType::Deactivate:
		if (window != nullptr) HandleActivation(window, event.type == PlatformEventType::Activate);
		return;
	case PlatformEventType::Close:
		if ((window != nullptr) && ((window->style & WS_DISABLED) == 0)) PostMessage(window->Handle(), WM_CLOSE, 0, 0);
		return;
	case PlatformEventType::FrameChanged:
		// This is received while the native window is being moved or resized, so the content needs to be updated now.
		if (window != nullptr)
		{
			ApplyWindowRect(window, RECT{event.frame.left, event.frame.top, event.frame.right, event.frame.bottom}, false);
			PaintPendingWindows();
		}
		return;
	case PlatformEventType::MouseMove:
		if (!inputQueue.empty() && (inputQueue.back().type == PlatformEventType::MouseMove)) inputQueue.pop_back();
		break;
	default:
		break;
	}
	inputQueue.push_back(event);
}

//----------------------------------------------------------------------------------------------------------------------
// Message loop
//----------------------------------------------------------------------------------------------------------------------
static Window* FindWindowToPaint(Window* window)
{
	if ((window->style & WS_VISIBLE) == 0) return nullptr;
	if (window->updatePending && window->redrawEnabled) return window;
	for (Window* child : window->children)
	{
		Window* result = FindWindowToPaint(child);
		if (result != nullptr) return result;
	}
	return nullptr;
}

static Window* FindWindowToPaint()
{
	if (!paintNeeded) return nullptr;
	for (Window* window : topLevelWindows)
	{
		Window* result = FindWindowToPaint(window);
		if (result != nullptr) return result;
	}
	paintNeeded = false;
	return nullptr;
}

static void PaintPendingWindows()
{
	for (int i = 0; i < 2000; ++i)
	{
		Window* window = FindWindowToPaint();
		if (window == nullptr) return;
		SendMessage(window->Handle(), WM_PAINT, 0, 0);
	}
}

static void UpdateCaretBlink()
{
	if ((caret.window == nullptr) || (caret.hideCount > 0) || (Clock::now() < caret.nextBlink)) return;
	caret.blinkState = !caret.blinkState;
	caret.nextBlink = Clock::now() + std::chrono::milliseconds(530);
	InvalidateSurface(caret.window);
}

static bool RetrieveMessage(MSG& message, HWND filterWindow, UINT filterMin, UINT filterMax, bool remove)
{
	auto matches = [&](const MSG& entry)
	{
		return ((filterWindow == nullptr) || (entry.hwnd == filterWindow)) && (((filterMin == 0) && (filterMax == 0)) || ((entry.message >= filterMin) && (entry.message <= filterMax)));
	};
	FreeReleasedWindows();
	WindowReleaseGuard guard;
	RunPendingInvocations();
	PlatformPumpEvents(0);
	{
		std::unique_lock<std::mutex> lock(messageMutex);
		for (auto i = messageQueue.begin(); i != messageQueue.end(); )
		{
			if ((i->hwnd != nullptr) && (GetWindowObject(i->hwnd) == nullptr))
			{
				i = messageQueue.erase(i);
				continue;
			}
			if (matches(*i))
			{
				message = *i;
				GetCursorPos(&message.pt);
				if (remove) messageQueue.erase(i);
				return true;
			}
			++i;
		}
	}
	while (!inputQueue.empty())
	{
		PlatformEvent event = inputQueue.front();
		inputQueue.pop_front();
		if (event.type == PlatformEventType::MouseLeave)
		{
			if (captureWindow == nullptr) NotifyMouseLeave(nullptr);
			continue;
		}
		bool isKeyEvent = (event.type == PlatformEventType::KeyDown) || (event.type == PlatformEventType::KeyUp);
		if (isKeyEvent? TranslateKeyEvent(event, message): TranslateMouseEvent(event, message)) return true;
	}
	{
		std::unique_lock<std::mutex> lock(messageMutex);
		if (quitPosted)
		{
			message = {};
			message.message = WM_QUIT;
			message.wParam = (WPARAM)quitCode;
			if (remove) quitPosted = false;
			return true;
		}
	}
	Window* paintWindow = FindWindowToPaint();
	if (paintWindow != nullptr)
	{
		message = {};
		message.hwnd = paintWindow->Handle();
		message.message = WM_PAINT;
		if (matches(message)) return true;
	}
	UpdateCaretBlink();
	Clock::time_point now = Clock::now();
	Timer* dueTimer = nullptr;
	for (Timer& timer : timers)
	{
		if ((timer.due <= now) && ((dueTimer == nullptr) || (timer.due < dueTimer->due))) dueTimer = &timer;
	}
	if (dueTimer != nullptr)
	{
		message = {};
		message.hwnd = dueTimer->hwnd;
		message.message = WM_TIMER;
		message.wParam = dueTimer->id;
		message.lParam = (LPARAM)dueTimer->callback;
		if (matches(message))
		{
			if (remove) dueTimer->due = now + dueTimer->interval;
			return true;
		}
	}
	return false;
}

BOOL PeekMessage(MSG* message, HWND hwnd, UINT filterMin, UINT filterMax, UINT removeMessage)
{
	if (!IsMainThread()) return FALSE;
	return RetrieveMessage(*message, hwnd, filterMin, filterMax, (removeMessage & PM_REMOVE) != 0);
}

BOOL GetMessage(MSG* message, HWND hwnd, UINT filterMin, UINT filterMax)
{
	if (!IsMainThread()) return -1;
	while (!RetrieveMessage(*message, hwnd, filterMin, filterMax, true))
	{
		// Wait for something to happen, or for the next timer to be due.
		Clock::time_point wakeTime = Clock::now() + std::chrono::milliseconds(500);
		for (const Timer& timer : timers) wakeTime = std::min(wakeTime, timer.due);
		double waitTime = std::chrono::duration<double>(wakeTime - Clock::now()).count();
		if (waitTime > 0) PlatformPumpEvents(waitTime);
	}
	return (message->message != WM_QUIT);
}

BOOL TranslateMessage(const MSG* message)
{
	if ((message->message != WM_KEYDOWN) && (message->message != WM_SYSKEYDOWN)) return FALSE;
	std::wstring characters = pendingCharacters;
	pendingCharacters.clear();
	for (wchar_t character : characters)
	{
		PostMessage(message->hwnd, (message->message == WM_KEYDOWN)? WM_CHAR: WM_SYSCHAR, (WPARAM)character, message->lParam);
	}
	return !characters.empty();
}

LRESULT DispatchMessage(const MSG* message)
{
	if ((message->message == WM_TIMER) && (message->lParam != 0))
	{
		WindowReleaseGuard guard;
		((TIMERPROC)message->lParam)(message->hwnd, WM_TIMER, message->wParam, GetTickCount());
		return 0;
	}
	return SendMessage(message->hwnd, message->message, message->wParam, message->lParam);
}

void Win32ProcessMessagesFromNestedLoop()
{
	// This is called periodically while Cocoa is running its own event loop, such as when a menu is open, or the window is
	// being resized. Input is left in the queue in this case.
	static bool processing = false;
	if (processing) return;
	processing = true;
	WindowReleaseGuard guard;
	RunPendingInvocations();
	Clock::time_point endTime = Clock::now() + std::chrono::milliseconds(12);
	while (Clock::now() < endTime)
	{
		MSG message = {};
		bool found = false;
		{
			std::unique_lock<std::mutex> lock(messageMutex);
			if (!messageQueue.empty())
			{
				message = messageQueue.front();
				messageQueue.pop_front();
				found = true;
			}
		}
		if (!found)
		{
			Window* paintWindow = FindWindowToPaint();
			Clock::time_point now = Clock::now();
			if (paintWindow != nullptr)
			{
				message.hwnd = paintWindow->Handle();
				message.message = WM_PAINT;
				found = true;
			}
			for (Timer& timer : timers)
			{
				if (found || (timer.due > now)) continue;
				message.hwnd = timer.hwnd;
				message.message = WM_TIMER;
				message.wParam = timer.id;
				message.lParam = (LPARAM)timer.callback;
				timer.due = now + timer.interval;
				found = true;
			}
		}
		if (!found) break;
		DispatchMessage(&message);
		RunPendingInvocations();
	}
	processing = false;
}

UINT_PTR SetTimer(HWND hwnd, UINT_PTR eventID, UINT elapse, TIMERPROC callback)
{
	WIN32COMPAT_MARSHAL(SetTimer(hwnd, eventID, elapse, callback));
	static UINT_PTR nextTimerID = 0x10000;
	if (hwnd == nullptr) eventID = nextTimerID++;
	KillTimer(hwnd, eventID);
	std::chrono::milliseconds interval(std::max(elapse, 10u));
	timers.push_back(Timer{hwnd, eventID, interval, Clock::now() + interval, callback});
	return eventID;
}

BOOL KillTimer(HWND hwnd, UINT_PTR eventID)
{
	WIN32COMPAT_MARSHAL(KillTimer(hwnd, eventID));
	size_t originalSize = timers.size();
	timers.remove_if([&](const Timer& timer) { return (timer.hwnd == hwnd) && (timer.id == eventID); });
	return (timers.size() != originalSize);
}

HHOOK SetWindowsHookEx(int hookID, HOOKPROC callback, HINSTANCE, DWORD)
{
	if (hookID != WH_KEYBOARD) return nullptr;
	keyboardHook = callback;
	return (HHOOK)callback;
}
BOOL UnhookWindowsHookEx(HHOOK hook) { if ((HHOOK)keyboardHook == hook) keyboardHook = nullptr; return TRUE; }
LRESULT CallNextHookEx(HHOOK, int, WPARAM, LPARAM) { return 0; }

HACCEL LoadAccelerators(HINSTANCE instance, LPCWSTR tableName)
{
	struct AcceleratorTable { const Win32ResourceTable* resources; int id; };
	const Win32ResourceTable* resources = FindModuleResources(instance);
	return (resources != nullptr)? (HACCEL)new AcceleratorTable{resources, (int)(ULONG_PTR)tableName}: nullptr;
}

BOOL DestroyAcceleratorTable(HACCEL accelerators) { operator delete((void*)accelerators); return TRUE; }

int TranslateAccelerator(HWND hwnd, HACCEL accelerators, MSG* message)
{
	struct AcceleratorTable { const Win32ResourceTable* resources; int id; };
	const AcceleratorTable* table = (const AcceleratorTable*)accelerators;
	if ((table == nullptr) || ((message->message != WM_KEYDOWN) && (message->message != WM_SYSKEYDOWN))) return 0;
	for (unsigned int i = 0; i < table->resources->acceleratorCount; ++i)
	{
		const Win32AcceleratorResource& entry = table->resources->accelerators[i];
		if ((entry.tableID != table->id) || (entry.virtualKey != message->wParam)) continue;
		if ((entry.shift != keyState[VK_SHIFT]) || (entry.control != keyState[VK_CONTROL]) || (entry.alt != keyState[VK_MENU])) continue;
		SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(entry.command, 1), 0);
		return 1;
	}
	return 0;
}

//----------------------------------------------------------------------------------------------------------------------
// Window classes
//----------------------------------------------------------------------------------------------------------------------
static WindowClass* FindWindowClass(const wchar_t* name, HINSTANCE instance)
{
	// The executable is used when no module is specified. Classes which are available to all modules have no instance.
	if (instance == nullptr) instance = GetModuleHandle(nullptr);
	WindowClass* globalClass = nullptr;
	for (WindowClass* entry : windowClasses)
	{
		if (wcscasecmp(entry->name.c_str(), name) != 0) continue;
		if (entry->instance == instance) return entry;
		if (entry->instance == nullptr) globalClass = entry;
	}
	return globalClass;
}

ATOM RegisterClassEx(const WNDCLASSEX* windowClass)
{
	WIN32COMPAT_MARSHAL(RegisterClassEx(windowClass));
	HINSTANCE instance = (windowClass->hInstance != nullptr)? windowClass->hInstance: GetModuleHandle(nullptr);
	if ((windowClass->style & CS_GLOBALCLASS) != 0) instance = nullptr;
	WindowClass* existingClass = FindWindowClass(windowClass->lpszClassName, windowClass->hInstance);
	if ((existingClass != nullptr) && (existingClass->instance == instance))
	{
		SetLastError(ERROR_CLASS_ALREADY_EXISTS);
		return 0;
	}
	// The background can also be given as the number of a system color plus one, instead of a brush.
	HBRUSH background = windowClass->hbrBackground;
	if ((background != nullptr) && ((ULONG_PTR)background < 0x100)) background = GetSysColorBrush((int)(ULONG_PTR)background - 1);
	windowClasses.push_back(new WindowClass{windowClass->lpszClassName, instance, windowClass->lpfnWndProc, windowClass->style, windowClass->cbWndExtra, background, windowClass->hCursor, windowClass->lpszMenuName});
	return 1;
}

BOOL UnregisterClass(LPCWSTR className, HINSTANCE instance)
{
	WIN32COMPAT_MARSHAL(UnregisterClass(className, instance));
	WindowClass* windowClass = FindWindowClass(className, instance);
	if ((windowClass == nullptr) || (windowClass->instance == nullptr)) return FALSE;

	// The class can't be unregistered while there are still windows using it. The class object itself is never deleted, as
	// it's a small amount of data, and it may still be referenced while a window is being destroyed.
	for (const auto& entry : windowHandles)
	{
		if ((entry.second->windowClass == windowClass) && !entry.second->destroying) return FALSE;
	}
	windowClasses.remove(windowClass);
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Creating and destroying windows
//----------------------------------------------------------------------------------------------------------------------
void InitializeWindowSystem()
{
	static bool initialized = false;
	if (initialized) return;
	initialized = true;
	PlatformInitialize();
	RegisterStandardControls();
	desktopWindow = new Window();
	desktopWindow->procedure = DefWindowProc;
	desktopWindow->windowClass = new WindowClass{L"#32769", nullptr, DefWindowProc, 0, 0, nullptr, nullptr, nullptr};
	PlatformRect screen = PlatformGetScreens()[0].frame;
	desktopWindow->rect = RECT{screen.left, screen.top, screen.right, screen.bottom};
	desktopWindow->client = RECT{0, 0, screen.right - screen.left, screen.bottom - screen.top};
	AddWindowHandle(desktopWindow);
}

static PlatformWindow* CreateNativeWindow(Window* window)
{
	PlatformWindowOptions options;
	options.owner = window->Handle();
	options.nativeFrame = UsesNativeFrame(window->style, window->exStyle);
	options.resizable = ((window->style & WS_THICKFRAME) != 0);
	options.floating = (window->owner != nullptr);
	options.topmost = ((window->exStyle & WS_EX_TOPMOST) != 0);
	options.ignoresMouse = ((window->exStyle & (WS_EX_TRANSPARENT | WS_EX_LAYERED)) == (WS_EX_TRANSPARENT | WS_EX_LAYERED));
	options.canActivate = !options.ignoresMouse && ((window->exStyle & WS_EX_NOACTIVATE) == 0);
	options.rect = PlatformRect{window->rect.left, window->rect.top, window->rect.right, window->rect.bottom};
	PlatformWindow* platform = PlatformCreateWindow(options);
	PlatformSetWindowTitle(platform, window->text);
	return platform;
}

HWND CreateWindowEx(DWORD exStyle, LPCWSTR className, LPCWSTR windowName, DWORD style, int x, int y, int width, int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID param)
{
	WIN32COMPAT_MARSHAL(CreateWindowEx(exStyle, className, windowName, style, x, y, width, height, parent, menu, instance, param));
	InitializeWindowSystem();
	WindowClass* windowClass = FindWindowClass(className, instance);
	if (windowClass == nullptr)
	{
		SetLastError(1407);
		return nullptr;
	}

	bool isChild = ((style & WS_CHILD) != 0);
	Window* parentWindow = GetWindowObject(parent);
	if (isChild && (parentWindow == nullptr)) return nullptr;
	if (x == CW_USEDEFAULT) { x = isChild? 0: 80; y = isChild? 0: 80; }
	if (width == CW_USEDEFAULT) { width = isChild? 0: 640; height = isChild? 0: 480; }

	Window* window = new Window();
	window->windowClass = windowClass;
	window->procedure = windowClass->procedure;
	window->style = style & ~WS_VISIBLE;
	window->exStyle = exStyle;
	window->instance = instance;
	window->extraBytes.resize((size_t)windowClass->extraBytes + 32);
	window->text = (windowName != nullptr)? windowName: L"";
	window->rect = RECT{x, y, x + std::max(width, 0), y + std::max(height, 0)};
	UpdateClientArea(window);

	// An owner window is always a top level window
	if (isChild) window->parent = parentWindow;
	else window->owner = (parentWindow != desktopWindow)? GetTopLevelWindow(parentWindow): nullptr;
	if (isChild) window->id = (LONG_PTR)menu;
	AddWindowHandle(window);
	HWND hwnd = window->Handle();
	if (isChild)
	{
		parentWindow->children.push_back(window);
	}
	else
	{
		topLevelWindows.push_front(window);
		if ((menu == nullptr) && (windowClass->menuName != nullptr)) menu = LoadMenu(instance, windowClass->menuName);
		if (menu != nullptr) SetMenu(hwnd, menu);
	}

	CREATESTRUCT createStruct = {param, instance, menu, parent, height, width, y, x, (LONG)style, windowName, className, exStyle};
	bool created = (SendMessage(hwnd, WM_NCCREATE, 0, (LPARAM)&createStruct) != 0);
	created = created && (SendMessage(hwnd, WM_CREATE, 0, (LPARAM)&createStruct) != -1);
	if (!created || (GetWindowObject(hwnd) == nullptr))
	{
		if (GetWindowObject(hwnd) != nullptr) DestroyWindow(hwnd);
		return nullptr;
	}
	SendMessage(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(window->client.right - window->client.left, window->client.bottom - window->client.top));
	SendMessage(hwnd, WM_MOVE, 0, MAKELPARAM(window->rect.left + window->client.left, window->rect.top + window->client.top));
	if ((style & WS_VISIBLE) != 0) ShowWindow(hwnd, SW_SHOW);
	return hwnd;
}

static void SendDestroyMessages(Window* window)
{
	window->destroying = true;
	SendMessage(window->Handle(), WM_DESTROY, 0, 0);
	std::vector<Window*> children(window->children.begin(), window->children.end());
	for (Window* child : children)
	{
		if (GetWindowObject(child->Handle()) != nullptr) SendDestroyMessages(child);
	}
}

static void ReleaseWindow(Window* window)
{
	std::vector<Window*> children(window->children.begin(), window->children.end());
	for (Window* child : children) ReleaseWindow(child);
	SendMessage(window->Handle(), WM_NCDESTROY, 0, 0);
	{
		WindowStateLock lock;
		windowHandles.erase(window->Handle());
	}
	timers.remove_if([&](const Timer& timer) { return timer.hwnd == window->Handle(); });
	if (window->parent != nullptr) window->parent->children.remove(window);
	topLevelWindows.remove(window);
	for (Window** reference : {&focusWindow, &activeWindow, &captureWindow, &mouseLeaveWindow, &caret.window})
	{
		if (*reference == window) *reference = nullptr;
	}
	if (mainMenuWindow == window)
	{
		mainMenuWindow = nullptr;
		PlatformSetMainMenu(nullptr);
	}
	if (window->platform != nullptr) PlatformDestroyWindow(window->platform);
	window->platform = nullptr;
	window->surface.reset();
	window->children.clear();
	window->subclasses.clear();

	// Callers further up the stack may still be using this window, so it can't be freed yet.
	releasedWindows.push_back(window);
}

BOOL DestroyWindow(HWND hwnd)
{
	WIN32COMPAT_MARSHAL(DestroyWindow(hwnd));
	Window* window = GetWindowObject(hwnd);
	if ((window == nullptr) || (window == desktopWindow)) return FALSE;
	if (window->destroying) return TRUE;
	Window* parent = window->parent;
	Window* owner = window->owner;
	bool wasActive = (activeWindow == window);
	if ((parent != nullptr) && ((window->exStyle & WS_EX_NOPARENTNOTIFY) == 0)) SendMessage(parent->Handle(), WM_PARENTNOTIFY, MAKEWPARAM(WM_DESTROY, window->id), (LPARAM)hwnd);
	ShowWindow(hwnd, SW_HIDE);

	// Destroy any windows which are owned by this window
	bool foundOwnedWindow;
	do
	{
		foundOwnedWindow = false;
		for (Window* entry : topLevelWindows)
		{
			if ((entry->owner == window) && !entry->destroying)
			{
				DestroyWindow(entry->Handle());
				foundOwnedWindow = true;
				break;
			}
		}
	}
	while (foundOwnedWindow);

	SendDestroyMessages(window);
	ReleaseWindow(window);
	if (wasActive && (owner != nullptr) && (GetWindowObject(owner->Handle()) != nullptr)) SetActiveWindow(owner->Handle());
	return TRUE;
}

BOOL IsWindow(HWND hwnd) { return (GetWindowObject(hwnd) != nullptr); }

//----------------------------------------------------------------------------------------------------------------------
// Position and visibility
//----------------------------------------------------------------------------------------------------------------------
static void ApplyWindowRect(Window* window, const RECT& newRect, bool frameChanged)
{
	RECT oldRect = window->rect;
	RECT oldClient = window->client;
	bool moved = (oldRect.left != newRect.left) || (oldRect.top != newRect.top);
	bool sized = ((oldRect.right - oldRect.left) != (newRect.right - newRect.left)) || ((oldRect.bottom - oldRect.top) != (newRect.bottom - newRect.top));
	if (!moved && !sized && !frameChanged) return;
	HWND hwnd = window->Handle();
	if (window->parent != nullptr) InvalidateSurface(window);
	{
		WindowStateLock lock;
		window->rect = newRect;
		UpdateClientArea(window);
	}
	bool clientSized = ((oldClient.right - oldClient.left) != (window->client.right - window->client.left)) || ((oldClient.bottom - oldClient.top) != (window->client.bottom - window->client.top));
	if (window->platform != nullptr) PlatformSetWindowFrame(window->platform, PlatformRect{newRect.left, newRect.top, newRect.right, newRect.bottom});
	if (sized || frameChanged || clientSized)
	{
		InvalidateRect(hwnd, nullptr, TRUE);
		if (window->surface != nullptr)
		{
			if (sized) GetWindowSurface(window);
			else DrawNonClientArea(window);
		}
	}
	InvalidateSurface(window);
	if (moved) SendMessage(hwnd, WM_MOVE, 0, MAKELPARAM(newRect.left + window->client.left, newRect.top + window->client.top));
	if ((sized || clientSized) && (GetWindowObject(hwnd) != nullptr))
	{
		bool maximized = (window->platform != nullptr) && PlatformIsWindowZoomed(window->platform);
		SendMessage(hwnd, WM_SIZE, maximized? SIZE_MAXIMIZED: SIZE_RESTORED, MAKELPARAM(window->client.right - window->client.left, window->client.bottom - window->client.top));
	}
}

static void SetWindowVisibility(Window* window, bool visible, bool activate)
{
	bool wasVisible = ((window->style & WS_VISIBLE) != 0);
	if (visible) ModifyWindowStyle(window, 0, WS_VISIBLE);
	HWND hwnd = window->Handle();
	if (IsTopLevel(window))
	{
		if (visible)
		{
			if (window->platform == nullptr) window->platform = CreateNativeWindow(window);
			if (!wasVisible || activate)
			{
				paintNeeded = true;
				if (!wasVisible) InvalidateRect(hwnd, nullptr, TRUE);
				PlatformShowWindow(window->platform, activate && ((window->style & WS_DISABLED) == 0));
				topLevelWindows.remove(window);
				topLevelWindows.push_front(window);
				if (activate) HandleActivation(window, true);
			}
		}
		else if (window->platform != nullptr)
		{
			PlatformHideWindow(window->platform);
		}
	}
	else if (visible != wasVisible)
	{
		// Surfaces are only created once a window is painted, so a window which has never been visible needs painting now.
		InvalidateSurface(window);
		if (visible && (window->surface == nullptr)) InvalidateRect(hwnd, nullptr, TRUE);
		paintNeeded = true;
	}
	if (!visible)
	{
		ModifyWindowStyle(window, WS_VISIBLE, 0);
		for (Window* focus = focusWindow; focus != nullptr; focus = focus->parent)
		{
			if (focus != window) continue;
			SetFocus((window->parent != nullptr)? window->parent->Handle(): nullptr);
			break;
		}
		if (activeWindow == window)
		{
			Window* owner = window->owner;
			HandleActivation(window, false);
			if ((owner != nullptr) && IsVisibleOnScreen(owner)) SetActiveWindow(owner->Handle());
		}
	}
}

BOOL ShowWindow(HWND hwnd, int showCommand)
{
	WIN32COMPAT_MARSHAL(ShowWindow(hwnd, showCommand));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	bool wasVisible = ((window->style & WS_VISIBLE) != 0);
	bool visible = (showCommand != SW_HIDE);
	if (wasVisible != visible) SendMessage(hwnd, WM_SHOWWINDOW, visible, 0);
	if (GetWindowObject(hwnd) == nullptr) return wasVisible;
	if (visible && !window->shown && IsTopLevel(window))
	{
		// The initial size and position of a window are sent again when it's shown for the first time
		window->shown = true;
		SendMessage(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(window->client.right - window->client.left, window->client.bottom - window->client.top));
		SendMessage(hwnd, WM_MOVE, 0, MAKELPARAM(window->rect.left + window->client.left, window->rect.top + window->client.top));
	}
	bool activate = IsTopLevel(window) && visible && (showCommand != SW_SHOWNA) && (showCommand != SW_SHOWNOACTIVATE) && ((window->exStyle & WS_EX_NOACTIVATE) == 0);
	SetWindowVisibility(window, visible, activate);
	if ((window->platform != nullptr) && UsesNativeFrame(window->style, window->exStyle))
	{
		if ((showCommand == SW_MAXIMIZE) && !PlatformIsWindowZoomed(window->platform))
		{
			window->normalRect = window->rect;
			PlatformZoomWindow(window->platform, true);
		}
		else if (((showCommand == SW_RESTORE) || (showCommand == SW_SHOWNORMAL)) && PlatformIsWindowZoomed(window->platform)) PlatformZoomWindow(window->platform, false);
	}
	return wasVisible;
}

BOOL SetWindowPos(HWND hwnd, HWND insertAfter, int x, int y, int width, int height, UINT flags)
{
	WIN32COMPAT_MARSHAL(SetWindowPos(hwnd, insertAfter, x, y, width, height, flags));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	WINDOWPOS position = {hwnd, insertAfter, x, y, width, height, flags};
	if ((flags & SWP_NOSENDCHANGING) == 0) SendMessage(hwnd, WM_WINDOWPOSCHANGING, 0, (LPARAM)&position);
	if (GetWindowObject(hwnd) == nullptr) return FALSE;
	flags = position.flags;

	RECT rect = window->rect;
	int newWidth = ((flags & SWP_NOSIZE) != 0)? (rect.right - rect.left): std::max(position.cx, 0);
	int newHeight = ((flags & SWP_NOSIZE) != 0)? (rect.bottom - rect.top): std::max(position.cy, 0);
	if ((flags & SWP_NOMOVE) == 0) { rect.left = position.x; rect.top = position.y; }
	rect.right = rect.left + newWidth;
	rect.bottom = rect.top + newHeight;

	if ((flags & SWP_NOZORDER) == 0)
	{
		std::list<Window*>& siblings = (window->parent != nullptr)? window->parent->children: topLevelWindows;
		Window* afterWindow = GetWindowObject(position.hwndInsertAfter);
		siblings.remove(window);
		auto afterPosition = (afterWindow != nullptr)? std::find(siblings.begin(), siblings.end(), afterWindow): siblings.end();
		if (position.hwndInsertAfter == HWND_BOTTOM) siblings.push_back(window);
		else if (afterPosition != siblings.end()) siblings.insert(std::next(afterPosition), window);
		else siblings.push_front(window);
		if (window->parent != nullptr) InvalidateSurface(window);
		else if ((window->platform != nullptr) && ((window->style & WS_VISIBLE) != 0) && (position.hwndInsertAfter != HWND_BOTTOM))
		{
			PlatformBringWindowToFront(window->platform);
			if (afterPosition != siblings.end() && (afterWindow->platform != nullptr)) PlatformBringWindowToFront(afterWindow->platform);
		}
	}
	ApplyWindowRect(window, rect, (flags & SWP_FRAMECHANGED) != 0);
	if (GetWindowObject(hwnd) == nullptr) return TRUE;
	bool activate = IsTopLevel(window) && ((flags & SWP_NOACTIVATE) == 0) && ((window->exStyle & WS_EX_NOACTIVATE) == 0);
	if ((flags & SWP_SHOWWINDOW) != 0) SetWindowVisibility(window, true, activate);
	else if ((flags & SWP_HIDEWINDOW) != 0) SetWindowVisibility(window, false, false);
	return TRUE;
}

BOOL MoveWindow(HWND hwnd, int x, int y, int width, int height, BOOL) { return SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE); }

HDWP BeginDeferWindowPos(int) { return (HDWP)new std::vector<WINDOWPOS>(); }
HDWP DeferWindowPos(HDWP info, HWND hwnd, HWND insertAfter, int x, int y, int width, int height, UINT flags)
{
	if (GetWindowObject(hwnd) == nullptr) return nullptr;
	((std::vector<WINDOWPOS>*)info)->push_back(WINDOWPOS{hwnd, insertAfter, x, y, width, height, flags});
	return info;
}
BOOL EndDeferWindowPos(HDWP info)
{
	std::vector<WINDOWPOS>* entries = (std::vector<WINDOWPOS>*)info;
	if (entries == nullptr) return FALSE;
	for (const WINDOWPOS& entry : *entries) SetWindowPos(entry.hwnd, entry.hwndInsertAfter, entry.x, entry.y, entry.cx, entry.cy, entry.flags);
	delete entries;
	return TRUE;
}

BOOL EnableWindow(HWND hwnd, BOOL enable)
{
	WIN32COMPAT_MARSHAL(EnableWindow(hwnd, enable));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	bool wasDisabled = ((window->style & WS_DISABLED) != 0);
	if (wasDisabled == (enable == FALSE)) return wasDisabled;
	ModifyWindowStyle(window, WS_DISABLED, enable? 0: WS_DISABLED);
	if (!enable && (focusWindow == window)) SetFocus(nullptr);
	SendMessage(hwnd, WM_ENABLE, enable, 0);
	InvalidateRect(hwnd, nullptr, TRUE);
	return wasDisabled;
}

BOOL IsWindowEnabled(HWND hwnd) { WindowStateLock lock; Window* window = GetWindowObject(hwnd); return (window != nullptr) && ((window->style & WS_DISABLED) == 0); }
BOOL IsWindowVisible(HWND hwnd) { WindowStateLock lock; Window* window = GetWindowObject(hwnd); return (window != nullptr) && IsVisibleOnScreen(window); }
BOOL IsZoomed(HWND hwnd) { WIN32COMPAT_MARSHAL(IsZoomed(hwnd)); Window* window = GetWindowObject(hwnd); return (window != nullptr) && (window->platform != nullptr) && UsesNativeFrame(window->style, window->exStyle) && PlatformIsWindowZoomed(window->platform); }

BOOL IsChild(HWND parent, HWND hwnd)
{
	WindowStateLock lock;
	Window* window = GetWindowObject(hwnd);
	while ((window != nullptr) && (window->parent != nullptr))
	{
		window = window->parent;
		if (window->Handle() == parent) return TRUE;
	}
	return FALSE;
}

BOOL GetWindowRect(HWND hwnd, RECT* rect)
{
	WindowStateLock lock;
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	*rect = GetScreenRect(window);
	return TRUE;
}

BOOL GetClientRect(HWND hwnd, RECT* rect)
{
	WindowStateLock lock;
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	*rect = RECT{0, 0, window->client.right - window->client.left, window->client.bottom - window->client.top};
	return TRUE;
}

BOOL ClientToScreen(HWND hwnd, POINT* point)
{
	WindowStateLock lock;
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	POINT position = GetScreenPosition(window);
	point->x += position.x + window->client.left;
	point->y += position.y + window->client.top;
	return TRUE;
}

BOOL ScreenToClient(HWND hwnd, POINT* point)
{
	POINT origin = {0, 0};
	if (!ClientToScreen(hwnd, &origin)) return FALSE;
	point->x -= origin.x;
	point->y -= origin.y;
	return TRUE;
}

int MapWindowPoints(HWND from, HWND to, POINT* points, UINT count)
{
	POINT offset = {0, 0};
	if (from != nullptr) ClientToScreen(from, &offset);
	if (to != nullptr) ScreenToClient(to, &offset);
	for (UINT i = 0; i < count; ++i) { points[i].x += offset.x; points[i].y += offset.y; }
	return MAKELONG(offset.x, offset.y);
}

BOOL AdjustWindowRectEx(RECT* rect, DWORD style, BOOL, DWORD exStyle)
{
	// The menu is always displayed at the top of the screen, so it doesn't affect the size of the window.
	WIN32COMPAT_MARSHAL(AdjustWindowRectEx(rect, style, FALSE, exStyle));
	InitializeWindowSystem();
	RECT frame = GetFrameSize(style, exStyle);
	rect->left -= frame.left;
	rect->top -= frame.top;
	rect->right += frame.right;
	rect->bottom += frame.bottom;
	return TRUE;
}

BOOL GetWindowPlacement(HWND hwnd, WINDOWPLACEMENT* placement)
{
	WIN32COMPAT_MARSHAL(GetWindowPlacement(hwnd, placement));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	bool zoomed = IsZoomed(hwnd);
	placement->flags = 0;
	placement->showCmd = ((window->style & WS_VISIBLE) == 0)? SW_HIDE: (zoomed? SW_SHOWMAXIMIZED: SW_SHOWNORMAL);
	placement->rcNormalPosition = (zoomed && (window->normalRect.right > window->normalRect.left))? window->normalRect: window->rect;
	return TRUE;
}

BOOL SetWindowPlacement(HWND hwnd, const WINDOWPLACEMENT* placement)
{
	const RECT& rect = placement->rcNormalPosition;
	if (IsZoomed(hwnd)) ShowWindow(hwnd, SW_RESTORE);
	SetWindowPos(hwnd, nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
	ShowWindow(hwnd, (int)placement->showCmd);
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Painting
//----------------------------------------------------------------------------------------------------------------------
BOOL InvalidateRect(HWND hwnd, const RECT* rect, BOOL erase)
{
	if (!IsMainThread())
	{
		InvokeOnMainThread([&] { InvalidateRect(hwnd, rect, erase); });
		return TRUE;
	}
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	RECT area = {0, 0, window->client.right - window->client.left, window->client.bottom - window->client.top};
	if ((rect != nullptr) && !IntersectRects(area, *rect)) return TRUE;
	if (window->updatePending)
	{
		window->updateRect.left = std::min(window->updateRect.left, area.left);
		window->updateRect.top = std::min(window->updateRect.top, area.top);
		window->updateRect.right = std::max(window->updateRect.right, area.right);
		window->updateRect.bottom = std::max(window->updateRect.bottom, area.bottom);
	}
	else
	{
		window->updateRect = area;
	}
	window->updatePending = true;
	window->erasePending |= (erase != FALSE);
	paintNeeded = true;
	return TRUE;
}

BOOL ValidateRect(HWND hwnd, const RECT* rect)
{
	WIN32COMPAT_MARSHAL(ValidateRect(hwnd, rect));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	if ((rect == nullptr) || ((rect->left <= window->updateRect.left) && (rect->top <= window->updateRect.top) && (rect->right >= window->updateRect.right) && (rect->bottom >= window->updateRect.bottom)))
	{
		window->updatePending = false;
		window->erasePending = false;
	}
	return TRUE;
}

BOOL UpdateWindow(HWND hwnd)
{
	WIN32COMPAT_MARSHAL(UpdateWindow(hwnd));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	if (window->updatePending && IsVisibleOnScreen(window) && window->redrawEnabled) SendMessage(hwnd, WM_PAINT, 0, 0);
	return TRUE;
}

BOOL RedrawWindow(HWND hwnd, const RECT* rect, HRGN, UINT flags)
{
	WIN32COMPAT_MARSHAL(RedrawWindow(hwnd, rect, nullptr, flags));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	if ((flags & RDW_INVALIDATE) != 0) InvalidateRect(hwnd, rect, (flags & RDW_ERASE) != 0);
	if ((flags & RDW_FRAME) != 0) DrawNonClientArea(window);
	if ((flags & RDW_ALLCHILDREN) != 0)
	{
		for (Window* child : window->children) RedrawWindow(child->Handle(), nullptr, nullptr, flags);
	}
	if ((flags & RDW_UPDATENOW) != 0) UpdateWindow(hwnd);
	return TRUE;
}

HDC GetDC(HWND hwnd)
{
	WIN32COMPAT_MARSHAL(GetDC(hwnd));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return CreateCompatibleDC(nullptr);
	DeviceContext* dc = CreateDeviceContext(GetWindowSurface(window));
	dc->window = hwnd;
	SetDeviceContextBounds(dc, window->client, window->client.left, window->client.top);
	return (HDC)dc;
}

int ReleaseDC(HWND hwnd, HDC hdc)
{
	WIN32COMPAT_MARSHAL(ReleaseDC(hwnd, hdc));
	Window* window = GetWindowObject(hwnd);
	if (window != nullptr) InvalidateSurface(window);
	DeleteDC(hdc);
	return 1;
}

HDC BeginPaint(HWND hwnd, PAINTSTRUCT* paint)
{
	WIN32COMPAT_MARSHAL(BeginPaint(hwnd, paint));
	*paint = {};
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return nullptr;
	paint->hdc = GetDC(hwnd);
	paint->rcPaint = window->updatePending? window->updateRect: RECT{0, 0, 0, 0};
	bool erase = window->erasePending;
	window->updatePending = false;
	window->erasePending = false;
	DeviceContext* dc = (DeviceContext*)paint->hdc;
	RECT clip = {paint->rcPaint.left + dc->originX, paint->rcPaint.top + dc->originY, paint->rcPaint.right + dc->originX, paint->rcPaint.bottom + dc->originY};
	if (!IntersectRects(dc->bounds, clip)) dc->bounds = RECT{0, 0, 0, 0};
	dc->clip = dc->bounds;
	if (erase) paint->fErase = (SendMessage(hwnd, WM_ERASEBKGND, (WPARAM)paint->hdc, 0) == 0);
	return paint->hdc;
}

BOOL EndPaint(HWND hwnd, const PAINTSTRUCT* paint)
{
	WIN32COMPAT_MARSHAL(EndPaint(hwnd, paint));
	Window* window = GetWindowObject(hwnd);
	if (window != nullptr)
	{
		RECT rect = {paint->rcPaint.left + window->client.left, paint->rcPaint.top + window->client.top, paint->rcPaint.right + window->client.left, paint->rcPaint.bottom + window->client.top};
		DisplayRect(window, rect);
	}
	DeleteDC(paint->hdc);
	return TRUE;
}

BOOL SetLayeredWindowAttributes(HWND hwnd, COLORREF, BYTE alpha, DWORD flags)
{
	WIN32COMPAT_MARSHAL(SetLayeredWindowAttributes(hwnd, 0, alpha, flags));
	Window* window = GetWindowObject(hwnd);
	if ((window == nullptr) || !IsTopLevel(window)) return FALSE;
	if (window->platform == nullptr) window->platform = CreateNativeWindow(window);
	if ((flags & LWA_ALPHA) != 0) PlatformSetWindowAlpha(window->platform, alpha / 255.0);
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Window properties
//----------------------------------------------------------------------------------------------------------------------
LONG_PTR GetWindowLongPtr(HWND hwnd, int index)
{
	WindowStateLock lock;
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return 0;
	switch (index)
	{
	case GWLP_WNDPROC: return (LONG_PTR)window->procedure;
	case GWLP_HINSTANCE: return (LONG_PTR)window->instance;
	case GWLP_HWNDPARENT: return (LONG_PTR)GetParent(hwnd);
	case GWLP_ID: return window->id;
	case GWL_STYLE: return (LONG_PTR)window->style;
	case GWL_EXSTYLE: return (LONG_PTR)window->exStyle;
	case GWLP_USERDATA: return window->userData;
	}
	if (window->dialog != nullptr)
	{
		switch (index)
		{
		case DWLP_MSGRESULT: return window->dialog->messageResult;
		case DWLP_DLGPROC: return (LONG_PTR)window->dialog->procedure;
		case DWLP_USER: return window->dialog->userData;
		}
	}
	LONG_PTR value = 0;
	if ((index >= 0) && ((size_t)index + sizeof(value) <= window->extraBytes.size())) memcpy(&value, &window->extraBytes[index], sizeof(value));
	return value;
}

LONG_PTR SetWindowLongPtr(HWND hwnd, int index, LONG_PTR value)
{
	WIN32COMPAT_MARSHAL(SetWindowLongPtr(hwnd, index, value));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return 0;
	LONG_PTR previous = GetWindowLongPtr(hwnd, index);
	if ((index == GWLP_HWNDPARENT) && (window->parent != nullptr))
	{
		SetParent(hwnd, (HWND)value);
		return previous;
	}
	WindowStateLock lock;
	switch (index)
	{
	case GWLP_WNDPROC: window->procedure = (WNDPROC)value; return previous;
	case GWLP_ID: window->id = value; return previous;
	case GWLP_USERDATA: window->userData = value; return previous;
	case GWLP_HWNDPARENT: window->owner = GetTopLevelWindow(GetWindowObject((HWND)value)); return previous;
	case GWL_STYLE:
		// The visible state can only be changed by showing or hiding the window
		ModifyWindowStyle(window, ~(DWORD)WS_VISIBLE, (DWORD)value & ~WS_VISIBLE);
		UpdateClientArea(window);
		return previous;
	case GWL_EXSTYLE:
		window->exStyle = (DWORD)value;
		UpdateClientArea(window);
		return previous;
	}
	if (window->dialog != nullptr)
	{
		switch (index)
		{
		case DWLP_MSGRESULT: window->dialog->messageResult = value; return previous;
		case DWLP_DLGPROC: window->dialog->procedure = (DLGPROC)value; return previous;
		case DWLP_USER: window->dialog->userData = value; return previous;
		}
	}
	if ((index >= 0) && ((size_t)index + sizeof(value) <= window->extraBytes.size())) memcpy(&window->extraBytes[index], &value, sizeof(value));
	return previous;
}

BOOL SetWindowText(HWND hwnd, LPCWSTR text) { return (BOOL)SendMessage(hwnd, WM_SETTEXT, 0, (LPARAM)text); }
int GetWindowText(HWND hwnd, LPWSTR text, int maxCount) { if (maxCount > 0) text[0] = L'\0'; return (int)SendMessage(hwnd, WM_GETTEXT, (WPARAM)maxCount, (LPARAM)text); }
int GetWindowTextLength(HWND hwnd) { return (int)SendMessage(hwnd, WM_GETTEXTLENGTH, 0, 0); }

int GetClassName(HWND hwnd, LPWSTR className, int maxCount)
{
	WindowStateLock lock;
	Window* window = GetWindowObject(hwnd);
	if ((window == nullptr) || (maxCount <= 0)) return 0;
	wcsncpy(className, window->windowClass->name.c_str(), maxCount - 1);
	className[maxCount - 1] = L'\0';
	return (int)wcslen(className);
}

HWND GetParent(HWND hwnd)
{
	WindowStateLock lock;
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return nullptr;
	Window* result = (window->parent != nullptr)? window->parent: window->owner;
	return (result != nullptr)? result->Handle(): nullptr;
}

HWND SetParent(HWND hwnd, HWND newParent)
{
	WIN32COMPAT_MARSHAL(SetParent(hwnd, newParent));
	Window* window = GetWindowObject(hwnd);
	Window* parent = GetWindowObject(newParent);
	if (parent == desktopWindow) parent = nullptr;
	if (window == nullptr) return nullptr;
	HWND previous = (window->parent != nullptr)? window->parent->Handle(): GetDesktopWindow();
	if (window->parent == parent) return previous;
	bool visible = ((window->style & WS_VISIBLE) != 0);
	if (visible) InvalidateSurface(window);
	if (window->parent != nullptr) window->parent->children.remove(window);
	else topLevelWindows.remove(window);
	if (window->platform != nullptr)
	{
		if (activeWindow == window) HandleActivation(window, false);
		PlatformDestroyWindow(window->platform);
		window->platform = nullptr;
	}
	if (parent == nullptr)
	{
		// The window retains the same position on the screen
		RECT rect = GetScreenRect(window);
		{
			WindowStateLock lock;
			window->parent = nullptr;
			window->rect = rect;
		}
		topLevelWindows.push_front(window);
		if (visible)
		{
			window->platform = CreateNativeWindow(window);
			PlatformShowWindow(window->platform, false);
		}
	}
	else
	{
		{
			WindowStateLock lock;
			window->parent = parent;
			window->owner = nullptr;
		}
		parent->children.push_front(window);
	}
	UpdateClientArea(window);
	paintNeeded = true;
	if (visible) InvalidateSurface(window);
	return previous;
}

HWND GetAncestor(HWND hwnd, UINT flags)
{
	WindowStateLock lock;
	Window* window = GetWindowObject(hwnd);
	if ((window == nullptr) || (window == desktopWindow)) return nullptr;
	if (flags == GA_PARENT) return (window->parent != nullptr)? window->parent->Handle(): GetDesktopWindow();
	window = GetTopLevelWindow(window);
	while ((flags == GA_ROOTOWNER) && (window->owner != nullptr)) window = GetTopLevelWindow(window->owner);
	return window->Handle();
}

HWND GetWindow(HWND hwnd, UINT command)
{
	WIN32COMPAT_MARSHAL(GetWindow(hwnd, command));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return nullptr;
	if (command == GW_OWNER) return (window->owner != nullptr)? window->owner->Handle(): nullptr;
	if (command == GW_CHILD) return !window->children.empty()? window->children.front()->Handle(): nullptr;
	std::list<Window*>& siblings = (window->parent != nullptr)? window->parent->children: topLevelWindows;
	auto position = std::find(siblings.begin(), siblings.end(), window);
	if (siblings.empty() || (position == siblings.end())) return nullptr;
	switch (command)
	{
	case GW_HWNDFIRST: return siblings.front()->Handle();
	case GW_HWNDLAST: return siblings.back()->Handle();
	case GW_HWNDNEXT: return (std::next(position) != siblings.end())? (*std::next(position))->Handle(): nullptr;
	case GW_HWNDPREV: return (position != siblings.begin())? (*std::prev(position))->Handle(): nullptr;
	}
	return nullptr;
}

HWND GetDesktopWindow() { return (desktopWindow != nullptr)? desktopWindow->Handle(): nullptr; }

void CollectChildren(Window* window, std::vector<HWND>& result)
{
	for (Window* child : window->children)
	{
		result.push_back(child->Handle());
		CollectChildren(child, result);
	}
}

BOOL EnumChildWindows(HWND parent, WNDENUMPROC callback, LPARAM lParam)
{
	WIN32COMPAT_MARSHAL(EnumChildWindows(parent, callback, lParam));
	Window* window = GetWindowObject(parent);
	if (window == nullptr) return FALSE;
	std::vector<HWND> windows;
	CollectChildren(window, windows);
	for (HWND hwnd : windows)
	{
		if ((GetWindowObject(hwnd) != nullptr) && !callback(hwnd, lParam)) break;
	}
	return TRUE;
}

BOOL EnumThreadWindows(DWORD, WNDENUMPROC callback, LPARAM lParam)
{
	WIN32COMPAT_MARSHAL(EnumThreadWindows(0, callback, lParam));
	std::vector<Window*> windows(topLevelWindows.begin(), topLevelWindows.end());
	for (Window* window : windows)
	{
		if ((GetWindowObject(window->Handle()) != nullptr) && !callback(window->Handle(), lParam)) return FALSE;
	}
	return TRUE;
}

DWORD GetWindowThreadProcessId(HWND, LPDWORD processID)
{
	static DWORD mainThreadID = CallOnMainThread([] { return GetCurrentThreadId(); });
	if (processID != nullptr) *processID = GetCurrentProcessId();
	return mainThreadID;
}

HWND ChildWindowFromPoint(HWND parent, POINT point) { return ChildWindowFromPointEx(parent, point, CWP_ALL); }

HWND ChildWindowFromPointEx(HWND parent, POINT point, UINT flags)
{
	WIN32COMPAT_MARSHAL(ChildWindowFromPointEx(parent, point, flags));
	Window* window = GetWindowObject(parent);
	RECT clientRect;
	if ((window == nullptr) || !GetClientRect(parent, &clientRect) || !PtInRect(&clientRect, point)) return nullptr;
	for (Window* child : window->children)
	{
		if (((flags & CWP_SKIPINVISIBLE) != 0) && ((child->style & WS_VISIBLE) == 0)) continue;
		if (PtInRect(&child->rect, point)) return child->Handle();
	}
	return parent;
}

HWND WindowFromPoint(POINT point)
{
	WIN32COMPAT_MARSHAL(WindowFromPoint(point));
	std::vector<Window*> windows(topLevelWindows.begin(), topLevelWindows.end());
	for (Window* window : windows)
	{
		LRESULT hitCode;
		Window* result = FindWindowFromPoint(window, point, hitCode);
		if (result != nullptr) return result->Handle();
	}
	return nullptr;
}

//----------------------------------------------------------------------------------------------------------------------
// Focus, activation, and capture
//----------------------------------------------------------------------------------------------------------------------
// These belong to the thread which owns the windows. As on Windows, no window is returned for any other thread.
HWND GetActiveWindow() { return (IsMainThread() && (activeWindow != nullptr))? activeWindow->Handle(): nullptr; }

HWND SetActiveWindow(HWND hwnd)
{
	WIN32COMPAT_MARSHAL(SetActiveWindow(hwnd));
	HWND previous = GetActiveWindow();
	Window* window = GetTopLevelWindow(GetWindowObject(hwnd));
	if ((window == nullptr) || ((window->style & WS_VISIBLE) == 0) || ((window->style & WS_DISABLED) != 0) || (window->platform == nullptr)) return previous;
	PlatformActivateWindow(window->platform);
	HandleActivation(window, true);
	return previous;
}

BOOL SetForegroundWindow(HWND hwnd) { WIN32COMPAT_MARSHAL(SetForegroundWindow(hwnd)); PlatformActivateApplication(); SetActiveWindow(hwnd); return TRUE; }
BOOL BringWindowToTop(HWND hwnd) { return SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); }
HWND GetFocus() { return (IsMainThread() && (focusWindow != nullptr))? focusWindow->Handle(): nullptr; }

HWND SetFocus(HWND hwnd)
{
	WIN32COMPAT_MARSHAL(SetFocus(hwnd));
	HWND previous = GetFocus();
	Window* window = GetWindowObject(hwnd);
	if (window == focusWindow) return previous;
	for (Window* entry = window; entry != nullptr; entry = entry->parent)
	{
		if ((entry->style & WS_DISABLED) != 0) return nullptr;
	}
	Window* topLevel = GetTopLevelWindow(window);
	if ((topLevel != nullptr) && (topLevel != activeWindow)) SetActiveWindow(topLevel->Handle());
	Window* previousWindow = focusWindow;
	focusWindow = window;
	if (previousWindow != nullptr) SendMessage(previousWindow->Handle(), WM_KILLFOCUS, (WPARAM)hwnd, 0);
	if ((window != nullptr) && (focusWindow == window)) SendMessage(hwnd, WM_SETFOCUS, (WPARAM)previous, 0);

	// Update the caption for any docked windows which contain either of the windows
	for (Window* entry : {previousWindow, window})
	{
		if ((entry == nullptr) || (GetWindowObject(entry->Handle()) == nullptr)) continue;
		for (; entry != nullptr; entry = entry->parent)
		{
			if ((entry->parent != nullptr) && ((entry->style & WS_CAPTION) == WS_CAPTION)) DrawNonClientArea(entry);
		}
	}
	return previous;
}

HWND GetCapture() { return (IsMainThread() && (captureWindow != nullptr))? captureWindow->Handle(): nullptr; }

HWND SetCapture(HWND hwnd)
{
	WIN32COMPAT_MARSHAL(SetCapture(hwnd));
	HWND previous = GetCapture();
	Window* window = GetWindowObject(hwnd);
	if (window == captureWindow) return previous;
	captureWindow = window;
	if (previous != nullptr) SendMessage(previous, WM_CAPTURECHANGED, 0, (LPARAM)hwnd);
	return previous;
}

BOOL ReleaseCapture() { SetCapture(nullptr); return TRUE; }

BOOL TrackMouseEvent(TRACKMOUSEEVENT* trackMouseEvent)
{
	WIN32COMPAT_MARSHAL(TrackMouseEvent(trackMouseEvent));
	Window* window = GetWindowObject(trackMouseEvent->hwndTrack);
	if ((trackMouseEvent->dwFlags & TME_CANCEL) != 0) mouseLeaveWindow = (mouseLeaveWindow == window)? nullptr: mouseLeaveWindow;
	else if ((trackMouseEvent->dwFlags & TME_LEAVE) != 0) mouseLeaveWindow = window;
	return TRUE;
}

SHORT GetKeyState(int virtualKey)
{
	bool pressed = keyState[virtualKey & 0xFF];
	if ((virtualKey == VK_SHIFT) || (virtualKey == VK_CONTROL) || (virtualKey == VK_MENU)) pressed = CallOnMainThread([&] { return PlatformIsModifierPressed(virtualKey); });
	return pressed? (SHORT)0x8000: 0;
}

BOOL GetCursorPos(POINT* point)
{
	int x, y;
	PlatformGetCursorPosition(x, y);
	*point = POINT{x, y};
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Caret
//----------------------------------------------------------------------------------------------------------------------
static void RestartCaretBlink()
{
	caret.blinkState = true;
	caret.nextBlink = Clock::now() + std::chrono::milliseconds(530);
	if (caret.window != nullptr) InvalidateSurface(caret.window);
}

BOOL CreateCaret(HWND hwnd, HBITMAP, int width, int height)
{
	WIN32COMPAT_MARSHAL(CreateCaret(hwnd, nullptr, width, height));
	DestroyCaret();
	caret = Caret();
	caret.window = GetWindowObject(hwnd);
	caret.width = std::max(width, 1);
	caret.height = height;
	return TRUE;
}

BOOL DestroyCaret()
{
	WIN32COMPAT_MARSHAL(DestroyCaret());
	if (caret.window != nullptr) InvalidateSurface(caret.window);
	caret.window = nullptr;
	return TRUE;
}

BOOL ShowCaret(HWND) { WIN32COMPAT_MARSHAL(ShowCaret(nullptr)); --caret.hideCount; RestartCaretBlink(); return TRUE; }
BOOL HideCaret(HWND) { WIN32COMPAT_MARSHAL(HideCaret(nullptr)); ++caret.hideCount; RestartCaretBlink(); return TRUE; }
BOOL SetCaretPos(int x, int y) { WIN32COMPAT_MARSHAL(SetCaretPos(x, y)); caret.x = x; caret.y = y; RestartCaretBlink(); return TRUE; }

//----------------------------------------------------------------------------------------------------------------------
// Scroll bars
//----------------------------------------------------------------------------------------------------------------------
void UpdateScrollBarState(ScrollBarState& state, const SCROLLINFO& info)
{
	if ((info.fMask & SIF_RANGE) != 0) { state.min = info.nMin; state.max = info.nMax; }
	if ((info.fMask & SIF_PAGE) != 0) state.page = (int)info.nPage;
	if ((info.fMask & SIF_POS) != 0) state.position = info.nPos;
	state.page = std::max(0, std::min(state.page, (state.max - state.min) + 1));
	state.position = std::max(state.min, std::min(state.position, state.max - std::max(state.page - 1, 0)));
}

int SetScrollInfo(HWND hwnd, int bar, const SCROLLINFO* info, BOOL redraw)
{
	WIN32COMPAT_MARSHAL(SetScrollInfo(hwnd, bar, info, redraw));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return 0;
	ScrollBarState& state = window->scroll[(bar == SB_VERT)? 1: 0];
	ScrollBarState previous = state;
	UpdateScrollBarState(state, *info);
	if (bar == SB_CTL)
	{
		InvalidateRect(hwnd, nullptr, TRUE);
		return state.position;
	}

	// The scroll bar is hidden when all the content is visible
	if ((info->fMask & (SIF_RANGE | SIF_PAGE)) != 0)
	{
		DWORD flag = (bar == SB_VERT)? WS_VSCROLL: WS_HSCROLL;
		bool visible = ((state.max - state.min) >= std::max(state.page, 1)) || ((info->fMask & SIF_DISABLENOSCROLL) != 0);
		if (visible != ((window->style & flag) != 0))
		{
			ModifyWindowStyle(window, flag, visible? flag: 0);
			ApplyWindowRect(window, window->rect, true);
			return state.position;
		}
	}
	bool changed = (previous.min != state.min) || (previous.max != state.max) || (previous.page != state.page) || (previous.position != state.position);
	if (changed) DrawNonClientArea(window);
	return state.position;
}

BOOL GetScrollInfo(HWND hwnd, int bar, SCROLLINFO* info)
{
	WIN32COMPAT_MARSHAL(GetScrollInfo(hwnd, bar, info));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	const ScrollBarState& state = window->scroll[(bar == SB_VERT)? 1: 0];
	if ((info->fMask & SIF_RANGE) != 0) { info->nMin = state.min; info->nMax = state.max; }
	if ((info->fMask & SIF_PAGE) != 0) info->nPage = (UINT)state.page;
	if ((info->fMask & SIF_POS) != 0) info->nPos = state.position;
	if ((info->fMask & SIF_TRACKPOS) != 0) info->nTrackPos = state.trackPosition;
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Default message processing
//----------------------------------------------------------------------------------------------------------------------
LRESULT DefWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return 0;
	switch (message)
	{
	case WM_NCCREATE:
		return TRUE;
	case WM_CLOSE:
		DestroyWindow(hwnd);
		return 0;
	case WM_PAINT:
	{
		PAINTSTRUCT paint;
		BeginPaint(hwnd, &paint);
		EndPaint(hwnd, &paint);
		return 0;
	}
	case WM_ERASEBKGND:
	{
		RECT rect;
		GetClientRect(hwnd, &rect);
		if (window->windowClass->background == nullptr) return 0;
		FillRect((HDC)wParam, &rect, window->windowClass->background);
		return 1;
	}
	case WM_SETREDRAW:
		window->redrawEnabled = (wParam != 0);
		if (wParam != 0) paintNeeded = true;
		return 0;
	case WM_SETTEXT:
		window->text = (lParam != 0)? (const wchar_t*)lParam: L"";
		if (window->platform != nullptr) PlatformSetWindowTitle(window->platform, window->text);
		if ((window->style & WS_CAPTION) == WS_CAPTION) DrawNonClientArea(window);
		return TRUE;
	case WM_GETTEXTLENGTH:
		return (LRESULT)window->text.size();
	case WM_GETTEXT:
	{
		if (wParam == 0) return 0;
		size_t length = std::min((size_t)wParam - 1, window->text.size());
		wmemcpy((wchar_t*)lParam, window->text.c_str(), length);
		((wchar_t*)lParam)[length] = L'\0';
		return (LRESULT)length;
	}
	case WM_NCHITTEST:
		return HitTestNonClient(window, POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
	case WM_NCLBUTTONDOWN:
	case WM_NCLBUTTONDBLCLK:
		HandleNonClientButtonDown(window, (LRESULT)wParam, POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
		return 0;
	case WM_SYSCOMMAND:
		switch (wParam & 0xFFF0)
		{
		case SC_MOVE: RunMoveSizeLoop(hwnd, 0); break;
		case SC_SIZE: RunMoveSizeLoop(hwnd, (UINT)(wParam & 0xF)); break;
		case SC_CLOSE: SendMessage(hwnd, WM_CLOSE, 0, 0); break;
		case SC_MAXIMIZE: ShowWindow(hwnd, SW_MAXIMIZE); break;
		case SC_RESTORE: ShowWindow(hwnd, SW_RESTORE); break;
		}
		return 0;
	case WM_CANCELMODE:
		if (captureWindow == window) ReleaseCapture();
		return 0;
	case WM_ACTIVATE:
		if (LOWORD(wParam) != WA_INACTIVE)
		{
			if ((focusWindow == nullptr) || (GetTopLevelWindow(focusWindow) != window)) SetFocus(hwnd);
		}
		return 0;
	case WM_NCACTIVATE:
		return TRUE;
	case WM_MOUSEWHEEL:
	case WM_CONTEXTMENU:
		return (window->parent != nullptr)? SendMessage(window->parent->Handle(), message, wParam, lParam): 0;
	case WM_RBUTTONUP:
	{
		POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
		ClientToScreen(hwnd, &point);
		SendMessage(hwnd, WM_CONTEXTMENU, (WPARAM)hwnd, MAKELPARAM(point.x, point.y));
		return 0;
	}
	case WM_SETCURSOR:
	{
		// The parent window has the first opportunity to set the cursor
		if ((window->parent != nullptr) && (SendMessage(window->parent->Handle(), message, wParam, lParam) != 0)) return TRUE;
		LPCWSTR cursorName = nullptr;
		switch ((short)LOWORD(lParam))
		{
		case HTCLIENT:
			if ((HWND)wParam != hwnd) return FALSE;
			SetCursor((window->windowClass->cursor != nullptr)? window->windowClass->cursor: LoadCursor(nullptr, IDC_ARROW));
			return TRUE;
		case HTLEFT: case HTRIGHT: cursorName = IDC_SIZEWE; break;
		case HTTOP: case HTBOTTOM: cursorName = IDC_SIZENS; break;
		case HTTOPLEFT: case HTBOTTOMRIGHT: cursorName = IDC_SIZENWSE; break;
		case HTTOPRIGHT: case HTBOTTOMLEFT: cursorName = IDC_SIZENESW; break;
		default: cursorName = IDC_ARROW; break;
		}
		if ((HWND)wParam != hwnd) return FALSE;
		SetCursor(LoadCursor(nullptr, cursorName));
		return TRUE;
	}
	case WM_CTLCOLOREDIT:
	case WM_CTLCOLORLISTBOX:
		SetTextColor((HDC)wParam, GetSysColor(COLOR_WINDOWTEXT));
		SetBkColor((HDC)wParam, GetSysColor(COLOR_WINDOW));
		return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
	case WM_CTLCOLORSTATIC:
	case WM_CTLCOLORBTN:
	case WM_CTLCOLORDLG:
	case WM_CTLCOLORSCROLLBAR:
		SetTextColor((HDC)wParam, GetSysColor(COLOR_WINDOWTEXT));
		SetBkColor((HDC)wParam, GetSysColor(COLOR_3DFACE));
		return (LRESULT)GetSysColorBrush(COLOR_3DFACE);
	}
	return 0;
}

//----------------------------------------------------------------------------------------------------------------------
// System information
//----------------------------------------------------------------------------------------------------------------------
int GetSystemMetrics(int index)
{
	switch (index)
	{
	case SM_CXSCREEN: case SM_CYSCREEN:
	{
		WIN32COMPAT_MARSHAL(GetSystemMetrics(index));
		PlatformRect frame = PlatformGetScreens()[0].frame;
		return (index == SM_CXSCREEN)? (frame.right - frame.left): (frame.bottom - frame.top);
	}
	case SM_CXVSCROLL: case SM_CYHSCROLL: return 15;
	case SM_CYCAPTION: return 22;
	case SM_CYSMCAPTION: return 18;
	case SM_CXBORDER: case SM_CYBORDER: case SM_CXEDGE: case SM_CYEDGE: return 1;
	case SM_CXFIXEDFRAME: case SM_CYFIXEDFRAME: return 3;
	case SM_CXSIZEFRAME: case SM_CYSIZEFRAME: return 4;
	case SM_CXICON: case SM_CYICON: return 32;
	case SM_CXSMICON: case SM_CYSMICON: return 16;
	}
	return 0;
}

HMONITOR MonitorFromPoint(POINT point, DWORD)
{
	// A monitor handle is the index of the screen plus one
	WIN32COMPAT_MARSHAL(MonitorFromPoint(point, 0));
	std::vector<PlatformScreen> screens = PlatformGetScreens();
	size_t bestIndex = 0;
	int64_t bestDistance = INT64_MAX;
	for (size_t i = 0; i < screens.size(); ++i)
	{
		const PlatformRect& frame = screens[i].frame;
		int64_t distanceX = std::max({frame.left - point.x, point.x - (frame.right - 1), 0});
		int64_t distanceY = std::max({frame.top - point.y, point.y - (frame.bottom - 1), 0});
		int64_t distance = (distanceX * distanceX) + (distanceY * distanceY);
		if (distance < bestDistance) { bestDistance = distance; bestIndex = i; }
	}
	return (HMONITOR)(ULONG_PTR)(bestIndex + 1);
}

HMONITOR MonitorFromWindow(HWND hwnd, DWORD flags)
{
	RECT rect = {};
	GetWindowRect(hwnd, &rect);
	return MonitorFromPoint(POINT{(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2}, flags);
}

BOOL GetMonitorInfo(HMONITOR monitor, MONITORINFO* info)
{
	WIN32COMPAT_MARSHAL(GetMonitorInfo(monitor, info));
	std::vector<PlatformScreen> screens = PlatformGetScreens();
	size_t index = (size_t)monitor - 1;
	if (index >= screens.size()) return FALSE;
	const PlatformScreen& screen = screens[index];
	info->rcMonitor = RECT{screen.frame.left, screen.frame.top, screen.frame.right, screen.frame.bottom};
	info->rcWork = RECT{screen.workArea.left, screen.workArea.top, screen.workArea.right, screen.workArea.bottom};
	info->dwFlags = (index == 0)? 1: 0;
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Cursors and icons
//----------------------------------------------------------------------------------------------------------------------
HCURSOR LoadCursor(HINSTANCE, LPCWSTR cursorName)
{
	static std::map<int, IconObject*> cursors;
	IconObject*& cursor = cursors[(int)(ULONG_PTR)cursorName];
	if (cursor == nullptr)
	{
		cursor = new IconObject();
		cursor->stock = true;
		cursor->systemCursorID = (int)(ULONG_PTR)cursorName;
	}
	return (HCURSOR)(GdiObject*)cursor;
}

BOOL DestroyCursor(HCURSOR cursor)
{
	if (currentCursor == cursor) SetCursor(LoadCursor(nullptr, IDC_ARROW));
	return DeleteObject(cursor);
}

HCURSOR SetCursor(HCURSOR cursor)
{
	HCURSOR previous = currentCursor;
	currentCursor = cursor;
	const IconObject* icon = (const IconObject*)(GdiObject*)cursor;
	if ((icon == nullptr) || (icon->image == nullptr))
	{
		PlatformSetSystemCursor((icon != nullptr)? icon->systemCursorID: (int)(ULONG_PTR)IDC_ARROW);
		return previous;
	}
	if (previous != cursor)
	{
		CGImageRef image = CreateImageFromSurface(*icon->image);
		PlatformSetImageCursor(image, icon->hotSpotX, icon->hotSpotY);
		CGImageRelease(image);
	}
	return previous;
}

int LookupIconIdFromDirectory(PBYTE directory, BOOL)
{
	// Use the first image listed in the resource directory
	WORD count, id;
	memcpy(&count, directory + 4, sizeof(count));
	memcpy(&id, directory + 6 + 12, sizeof(id));
	return (count > 0)? id: 0;
}

HICON CreateIconFromResourceEx(PBYTE bits, DWORD size, BOOL icon, DWORD, int, int, UINT)
{
	return (HICON)(GdiObject*)CreateIconFromImageData(bits, size, !icon);
}

HANDLE LoadImage(HINSTANCE instance, LPCWSTR name, UINT type, int width, int, UINT)
{
	const Win32ResourceTable* resources = FindModuleResources(instance);
	for (unsigned int i = 0; (type == IMAGE_ICON) && (resources != nullptr) && (i < resources->iconCount); ++i)
	{
		if (resources->icons[i].id != (int)(ULONG_PTR)name) continue;

		// All icons which are loaded from resources are shared
		static std::map<std::pair<const void*, int>, IconObject*> icons;
		IconObject*& icon = icons[std::make_pair((const void*)resources->icons[i].data, width)];
		if (icon == nullptr)
		{
			icon = LoadIconFile(resources->icons[i].data, resources->icons[i].size, ((width > 0)? width: 16) * GetDisplayScale());
			if (icon != nullptr) icon->stock = true;
		}
		return (GdiObject*)icon;
	}
	return nullptr;
}

HICON LoadIcon(HINSTANCE instance, LPCWSTR iconName) { return (HICON)LoadImage(instance, iconName, IMAGE_ICON, 32, 32, LR_SHARED); }

//----------------------------------------------------------------------------------------------------------------------
// Clipboard
//----------------------------------------------------------------------------------------------------------------------
static HGLOBAL clipboardMemory = nullptr;
static bool clipboardHasUnicodeText = false;

// The clipboard on macOS doesn't need to be opened, and its content is replaced as a whole when new text is set.
BOOL OpenClipboard(HWND) { clipboardHasUnicodeText = false; return TRUE; }
BOOL CloseClipboard() { return TRUE; }
BOOL EmptyClipboard() { InvokeOnMainThread([] { PlatformClearClipboard(); }); return TRUE; }

BOOL IsClipboardFormatAvailable(UINT format)
{
	std::wstring text;
	return ((format == CF_UNICODETEXT) || (format == CF_TEXT)) && CallOnMainThread([&] { return PlatformGetClipboardText(text); });
}

HANDLE GetClipboardData(UINT format)
{
	std::wstring text;
	if (!CallOnMainThread([&] { return PlatformGetClipboardText(text); })) return nullptr;
	GlobalFree(clipboardMemory);
	if (format == CF_UNICODETEXT)
	{
		clipboardMemory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
		wcscpy((wchar_t*)clipboardMemory, text.c_str());
	}
	else
	{
		// Each character is a single byte. The hex editor uses this to copy raw data, so every value needs to be retained.
		std::string narrowText;
		for (wchar_t character : text) narrowText += (character < 0x100)? (char)(unsigned char)character: '?';
		clipboardMemory = GlobalAlloc(GMEM_MOVEABLE, narrowText.size() + 1);
		strcpy((char*)clipboardMemory, narrowText.c_str());
	}
	return clipboardMemory;
}

HANDLE SetClipboardData(UINT format, HANDLE memory)
{
	// Only text is supported. If both types are provided, the unicode version is the one to keep.
	if ((format != CF_UNICODETEXT) && (format != CF_TEXT)) return nullptr;
	if ((format == CF_UNICODETEXT) || !clipboardHasUnicodeText)
	{
		std::wstring text;
		if (format == CF_UNICODETEXT) text = (const wchar_t*)memory;
		else for (const unsigned char* character = (const unsigned char*)memory; *character != 0; ++character) text += (wchar_t)*character;
		InvokeOnMainThread([&] { PlatformSetClipboardText(text); });
		clipboardHasUnicodeText = (format == CF_UNICODETEXT);
	}
	GlobalFree(memory);
	return memory;
}

//----------------------------------------------------------------------------------------------------------------------
// Menus
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct MenuItem { UINT id = 0; UINT type = 0; UINT state = 0; std::wstring text; HMENU submenu = nullptr; ULONG_PTR data = 0; };
struct Menu { std::vector<MenuItem> items; };
}

static MenuItem* FindMenuItem(HMENU menu, UINT item, bool byPosition, Menu** foundMenu = nullptr, size_t* foundIndex = nullptr)
{
	Menu* object = (Menu*)menu;
	if (object == nullptr) return nullptr;
	for (size_t i = 0; i < object->items.size(); ++i)
	{
		MenuItem& entry = object->items[i];
		if (byPosition? (i == item): ((entry.id == item) && (entry.submenu == nullptr)))
		{
			if (foundMenu != nullptr) *foundMenu = object;
			if (foundIndex != nullptr) *foundIndex = i;
			return &entry;
		}
		if (!byPosition && (entry.submenu != nullptr))
		{
			MenuItem* result = FindMenuItem(entry.submenu, item, false, foundMenu, foundIndex);
			if (result != nullptr) return result;
		}
	}
	return nullptr;
}

HMENU CreateMenu() { return (HMENU)new Menu(); }
HMENU CreatePopupMenu() { return CreateMenu(); }

HMENU LoadMenu(HINSTANCE instance, LPCWSTR menuName)
{
	const Win32ResourceTable* resources = FindModuleResources(instance);
	for (unsigned int i = 0; (resources != nullptr) && (i < resources->menuCount); ++i)
	{
		const Win32MenuResource& resource = resources->menus[i];
		if (resource.id != (int)(ULONG_PTR)menuName) continue;
		std::vector<HMENU> menuStack(1, CreateMenu());
		for (unsigned int itemNo = 0; itemNo < resource.itemCount; ++itemNo)
		{
			const Win32MenuItemResource& entry = resource.items[itemNo];
			menuStack.resize((size_t)entry.depth + 1);
			MenuItem item;
			item.id = entry.id;
			item.state = entry.state;
			item.type = (entry.text == nullptr)? MFT_SEPARATOR: MFT_STRING;
			item.text = (entry.text != nullptr)? entry.text: L"";
			item.submenu = entry.isPopup? CreateMenu(): nullptr;
			((Menu*)menuStack.back())->items.push_back(item);
			if (entry.isPopup) menuStack.push_back(item.submenu);
		}
		return menuStack.front();
	}
	return nullptr;
}

BOOL DestroyMenu(HMENU menu)
{
	if (menu == nullptr) return FALSE;
	for (MenuItem& item : ((Menu*)menu)->items) DestroyMenu(item.submenu);
	delete (Menu*)menu;
	return TRUE;
}

HMENU GetMenu(HWND hwnd)
{
	WindowStateLock lock;
	// Child windows store their control ID in place of the menu handle, and callers use this function to retrieve it.
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return nullptr;
	return ((window->style & WS_CHILD) != 0)? (HMENU)window->id: window->menu;
}

BOOL SetMenu(HWND hwnd, HMENU menu)
{
	WIN32COMPAT_MARSHAL(SetMenu(hwnd, menu));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return FALSE;
	{
		WindowStateLock lock;
		window->menu = menu;
	}
	mainMenuWindow = window;
	return DrawMenuBar(hwnd);
}

BOOL DrawMenuBar(HWND hwnd)
{
	WIN32COMPAT_MARSHAL(DrawMenuBar(hwnd));
	if ((mainMenuWindow != nullptr) && (mainMenuWindow->Handle() == hwnd)) PlatformSetMainMenu(mainMenuWindow->menu);
	return TRUE;
}

int GetMenuItemCount(HMENU menu) { return (menu != nullptr)? (int)((Menu*)menu)->items.size(): -1; }
HMENU GetSubMenu(HMENU menu, int position) { MenuItem* item = FindMenuItem(menu, (UINT)position, true); return (item != nullptr)? item->submenu: nullptr; }

static void UpdateMenuItem(MenuItem& item, const MENUITEMINFO* info)
{
	if ((info->fMask & (MIIM_FTYPE | MIIM_TYPE)) != 0) item.type = info->fType;
	if ((info->fMask & MIIM_STATE) != 0) item.state = info->fState;
	if ((info->fMask & MIIM_ID) != 0) item.id = info->wID;
	if ((info->fMask & MIIM_SUBMENU) != 0) item.submenu = info->hSubMenu;
	if ((info->fMask & MIIM_DATA) != 0) item.data = info->dwItemData;
	if (((info->fMask & (MIIM_STRING | MIIM_TYPE)) != 0) && (info->dwTypeData != nullptr)) item.text = info->dwTypeData;
}

BOOL InsertMenuItem(HMENU menu, UINT item, BOOL byPosition, const MENUITEMINFO* info)
{
	WIN32COMPAT_MARSHAL(InsertMenuItem(menu, item, byPosition, info));
	Menu* target = (Menu*)menu;
	size_t index = item;
	if (target == nullptr) return FALSE;
	if (!byPosition && (FindMenuItem(menu, item, false, &target, &index) == nullptr)) index = target->items.size();
	MenuItem newItem;
	UpdateMenuItem(newItem, info);
	target->items.insert(target->items.begin() + std::min(index, target->items.size()), newItem);
	return TRUE;
}

BOOL SetMenuItemInfo(HMENU menu, UINT item, BOOL byPosition, const MENUITEMINFO* info)
{
	WIN32COMPAT_MARSHAL(SetMenuItemInfo(menu, item, byPosition, info));
	MenuItem* target = FindMenuItem(menu, item, byPosition != FALSE);
	if (target == nullptr) return FALSE;
	UpdateMenuItem(*target, info);
	return TRUE;
}

BOOL GetMenuItemInfo(HMENU menu, UINT item, BOOL byPosition, MENUITEMINFO* info)
{
	WIN32COMPAT_MARSHAL(GetMenuItemInfo(menu, item, byPosition, info));
	MenuItem* source = FindMenuItem(menu, item, byPosition != FALSE);
	if (source == nullptr) return FALSE;
	if ((info->fMask & (MIIM_FTYPE | MIIM_TYPE)) != 0) info->fType = source->type;
	if ((info->fMask & MIIM_STATE) != 0) info->fState = source->state;
	if ((info->fMask & MIIM_ID) != 0) info->wID = source->id;
	if ((info->fMask & MIIM_SUBMENU) != 0) info->hSubMenu = source->submenu;
	if ((info->fMask & MIIM_DATA) != 0) info->dwItemData = source->data;
	if ((info->fMask & (MIIM_STRING | MIIM_TYPE)) != 0)
	{
		if ((info->dwTypeData != nullptr) && (info->cch > 0))
		{
			wcsncpy(info->dwTypeData, source->text.c_str(), info->cch - 1);
			info->dwTypeData[info->cch - 1] = L'\0';
		}
		info->cch = (UINT)source->text.size();
	}
	return TRUE;
}

BOOL AppendMenu(HMENU menu, UINT flags, UINT_PTR newItemID, LPCWSTR newItem)
{
	MENUITEMINFO info = {};
	info.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_STRING | MIIM_SUBMENU;
	info.fType = flags & MF_SEPARATOR;
	info.fState = flags & (MF_GRAYED | MF_DISABLED | MF_CHECKED);
	info.wID = ((flags & MF_POPUP) != 0)? 0: (UINT)newItemID;
	info.hSubMenu = ((flags & MF_POPUP) != 0)? (HMENU)newItemID: nullptr;
	info.dwTypeData = (LPWSTR)newItem;
	return InsertMenuItem(menu, (UINT)-1, TRUE, &info);
}

BOOL RemoveMenu(HMENU menu, UINT position, UINT flags)
{
	WIN32COMPAT_MARSHAL(RemoveMenu(menu, position, flags));
	Menu* target = nullptr;
	size_t index = 0;
	if (FindMenuItem(menu, position, (flags & MF_BYPOSITION) != 0, &target, &index) == nullptr) return FALSE;
	target->items.erase(target->items.begin() + index);
	return TRUE;
}

BOOL DeleteMenu(HMENU menu, UINT position, UINT flags)
{
	WIN32COMPAT_MARSHAL(DeleteMenu(menu, position, flags));
	MenuItem* item = FindMenuItem(menu, position, (flags & MF_BYPOSITION) != 0);
	if (item == nullptr) return FALSE;
	DestroyMenu(item->submenu);
	item->submenu = nullptr;
	return RemoveMenu(menu, position, flags);
}

DWORD CheckMenuItem(HMENU menu, UINT itemID, UINT check)
{
	WIN32COMPAT_MARSHAL(CheckMenuItem(menu, itemID, check));
	MenuItem* item = FindMenuItem(menu, itemID, (check & MF_BYPOSITION) != 0);
	if (item == nullptr) return (DWORD)-1;
	DWORD previous = item->state & MF_CHECKED;
	item->state = (item->state & ~MF_CHECKED) | (check & MF_CHECKED);
	return previous;
}

BOOL EnableMenuItem(HMENU menu, UINT itemID, UINT enable)
{
	WIN32COMPAT_MARSHAL(EnableMenuItem(menu, itemID, enable));
	MenuItem* item = FindMenuItem(menu, itemID, (enable & MF_BYPOSITION) != 0);
	if (item == nullptr) return -1;
	item->state = (item->state & ~(MF_GRAYED | MF_DISABLED)) | (enable & (MF_GRAYED | MF_DISABLED));
	return TRUE;
}

std::vector<PlatformMenuItem> Win32GetMenuItems(void* menu)
{
	std::vector<PlatformMenuItem> result;
	if (menu == nullptr) return result;
	for (const MenuItem& item : ((Menu*)menu)->items)
	{
		result.push_back(PlatformMenuItem{item.text, item.id, (item.type & MFT_SEPARATOR) != 0, (item.state & (MF_GRAYED | MF_DISABLED)) == 0, (item.state & MF_CHECKED) != 0, item.submenu});
	}
	return result;
}

static HWND popupMenuOwner = nullptr;
static int* selectionMenuResult = nullptr;
void Win32MenuItemSelected(unsigned int id)
{
	if (selectionMenuResult != nullptr)
	{
		*selectionMenuResult = (int)id - 1;
		return;
	}
	HWND target = (popupMenuOwner != nullptr)? popupMenuOwner: ((mainMenuWindow != nullptr)? mainMenuWindow->Handle(): nullptr);
	if (IsWindowEnabled(target)) PostMessage(target, WM_COMMAND, MAKEWPARAM(id, 0), 0);
}

void Win32QuitRequested()
{
	if ((mainMenuWindow != nullptr) && IsWindowEnabled(mainMenuWindow->Handle())) PostMessage(mainMenuWindow->Handle(), WM_CLOSE, 0, 0);
}

BOOL TrackPopupMenuEx(HMENU menu, UINT, int x, int y, HWND hwnd, TPMPARAMS*)
{
	WIN32COMPAT_MARSHAL(TrackPopupMenuEx(menu, 0, x, y, hwnd, nullptr));
	popupMenuOwner = hwnd;
	PlatformShowPopupMenu(menu, x, y);
	popupMenuOwner = nullptr;
	keyState[VK_LBUTTON] = keyState[VK_RBUTTON] = false; // We aren't notified of the button being released
	return TRUE;
}

int ShowSelectionMenu(HWND hwnd, const std::vector<std::wstring>& items, int checkedItem, int x, int y)
{
	int result = -1;
	HMENU menu = CreatePopupMenu();
	for (size_t i = 0; i < items.size(); ++i) AppendMenu(menu, ((int)i == checkedItem)? MF_CHECKED: 0, i + 1, items[i].c_str());
	selectionMenuResult = &result;
	TrackPopupMenuEx(menu, 0, x, y, hwnd, nullptr);
	selectionMenuResult = nullptr;
	DestroyMenu(menu);
	return result;
}
