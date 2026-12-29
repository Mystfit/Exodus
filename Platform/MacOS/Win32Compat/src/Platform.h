/*
Interface between the portable part of the Win32 compatibility layer, and the Cocoa backend. This only uses basic types,
as the Windows and Cocoa headers can't both be included by the same source file.

All screen coordinates are in points, with the origin at the top left of the primary display. Except where noted, functions
can only be called from the main thread.
*/
#ifndef __WIN32COMPAT_PLATFORM_H__
#define __WIN32COMPAT_PLATFORM_H__
#include <CoreGraphics/CoreGraphics.h>
#include <stdint.h>
#include <functional>
#include <string>
#include <vector>

struct PlatformWindow;
struct PlatformRect { int left, top, right, bottom; };

struct PlatformWindowOptions
{
	void* owner; // Passed back in all events
	bool nativeFrame; // Uses the standard window frame. All other windows draw their own frame.
	bool resizable;
	bool floating; // Stays above windows which aren't floating
	bool topmost;
	bool ignoresMouse;
	bool canActivate;
	PlatformRect rect;
};

enum class PlatformEventType { MouseMove, MouseDown, MouseUp, MouseWheel, MouseLeave, KeyDown, KeyUp, Activate, Deactivate, FrameChanged, Close };
struct PlatformEvent
{
	PlatformEventType type;
	void* owner;
	int x, y;
	int button; // 0 for left, 1 for right, 2 for middle
	int clickCount;
	int wheelDelta;
	int virtualKey;
	bool repeat;
	std::wstring characters;
	PlatformRect frame;
};

struct PlatformMenuItem
{
	std::wstring text;
	unsigned int id;
	bool separator, enabled, checked;
	void* submenu;
};

struct PlatformFileFilter { std::wstring name; std::vector<std::string> extensions; };

// Callbacks implemented by the portable code
void Win32HandleEvent(const PlatformEvent& event);
void Win32PaintWindow(void* owner, CGContextRef context, const PlatformRect& dirtyRect);
void Win32ProcessMessagesFromNestedLoop();
std::vector<PlatformMenuItem> Win32GetMenuItems(void* menu);
void Win32MenuItemSelected(unsigned int id);
void Win32QuitRequested();

// Application
void PlatformInitialize();
void PlatformPumpEvents(double maxWaitInSeconds);
void PlatformWakeMainThread(); // Can be called from any thread
void PlatformActivateApplication();
unsigned int PlatformGetPressedMouseButtons();
bool PlatformIsModifierPressed(int virtualKey);

// Windows
PlatformWindow* PlatformCreateWindow(const PlatformWindowOptions& options);
void PlatformDestroyWindow(PlatformWindow* window);
void PlatformSetWindowFrame(PlatformWindow* window, const PlatformRect& rect);
PlatformRect PlatformGetWindowFrame(PlatformWindow* window);
int PlatformGetTitleBarHeight();
void PlatformSetWindowTitle(PlatformWindow* window, const std::wstring& title);
void PlatformSetWindowAlpha(PlatformWindow* window, double alpha);
void PlatformShowWindow(PlatformWindow* window, bool activate);
void PlatformHideWindow(PlatformWindow* window);
void PlatformActivateWindow(PlatformWindow* window);
void PlatformBringWindowToFront(PlatformWindow* window);
void PlatformZoomWindow(PlatformWindow* window, bool zoomed);
bool PlatformIsWindowZoomed(PlatformWindow* window);
void PlatformInvalidateWindow(PlatformWindow* window, const PlatformRect& rect);
int PlatformGetMaxDisplayScale();

// Screens
struct PlatformScreen { PlatformRect frame; PlatformRect workArea; };
std::vector<PlatformScreen> PlatformGetScreens();
void PlatformGetCursorPosition(int& x, int& y);

// Cursors. A system cursor is identified by the Windows resource ID.
void PlatformSetSystemCursor(int cursorID);
void PlatformSetImageCursor(CGImageRef image, int hotSpotX, int hotSpotY);

// Menus
void PlatformSetMainMenu(void* menu);
void PlatformShowPopupMenu(void* menu, int x, int y);

// Clipboard
bool PlatformGetClipboardText(std::wstring& text);
void PlatformClearClipboard();
void PlatformSetClipboardText(const std::wstring& text);

// Dialogs. These run the message loop, and only return when the dialog is closed.
int PlatformShowMessageBox(const std::wstring& text, const std::wstring& caption, unsigned int type);
bool PlatformShowOpenDialog(const std::vector<PlatformFileFilter>& filters, const std::string& directory, std::string& path);
bool PlatformShowSaveDialog(const std::vector<PlatformFileFilter>& filters, const std::string& directory, const std::string& defaultExtension, std::string& path);
bool PlatformShowFolderDialog(const std::string& title, const std::string& directory, std::string& path);
void PlatformOpenUrl(const std::string& url);

// Joysticks. These can be called from any thread.
struct PlatformJoystick { bool connected; std::wstring name; float axes[6]; bool hasPov; int povAngle; uint32_t buttons; int buttonCount; };
PlatformJoystick PlatformGetJoystick(unsigned int index);

// OpenGL. Contexts can be used from any thread.
void* PlatformCreateGLContext();
void PlatformDestroyGLContext(void* context);
bool PlatformMakeGLContextCurrent(void* context);

#endif
