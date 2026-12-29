// Win32 compatibility layer - Cocoa backend. See Platform.h for a description of these functions.
#include "CocoaShared.h"
#include <algorithm>
#include <atomic>
#include <cmath>

@class ExodusWindow;
struct PlatformWindow
{
	void* owner;
	ExodusWindow* __strong window;
	int contentOffsetY; // Height of the native title bar, which is included in the window coordinates.
	bool floating;
	bool topmost;
};

static std::atomic<bool> applicationInitialized(false);
static std::atomic<bool> wakePending(false);
static bool mouseTracking = false; // Set while a mouse button is held after being pressed in one of our windows
static unsigned int pressedModifiers = 0;
static NSCursor* currentCursor = nil;
static CFAbsoluteTime lastPumpTime = 0;
static const short wakeEventSubtype = 0x4558;

void CancelMouseTracking() { mouseTracking = false; }

//----------------------------------------------------------------------------------------------------------------------
// Keyboard
//----------------------------------------------------------------------------------------------------------------------
static int GetVirtualKey(unsigned short keyCode)
{
	static const unsigned char keyMap[128] = {
		// 0x00: A S D F H G Z X C V (ISO section) B Q W E R
		'A', 'S', 'D', 'F', 'H', 'G', 'Z', 'X', 'C', 'V', 0xE2, 'B', 'Q', 'W', 'E', 'R',
		// 0x10: Y T 1 2 3 4 6 5 = 9 7 - 8 0 ] O
		'Y', 'T', '1', '2', '3', '4', '6', '5', 0xBB, '9', '7', 0xBD, '8', '0', 0xDD, 'O',
		// 0x20: U [ I P Return L J ' K ; \ , / N M .
		'U', 0xDB, 'I', 'P', 0x0D, 'L', 'J', 0xDE, 'K', 0xBA, 0xDC, 0xBC, 0xBF, 'N', 'M', 0xBE,
		// 0x30: Tab Space ` Delete (none) Escape RightCommand Command Shift CapsLock Option Control RightShift RightOption RightControl Fn
		0x09, 0x20, 0xC0, 0x08, 0, 0x1B, 0x11, 0x11, 0x10, 0x14, 0x12, 0x11, 0x10, 0x12, 0x11, 0,
		// 0x40: F17 Keypad: . (none) * (none) + (none) Clear (volume x3) / Enter (none) - F18
		0x80, 0x6E, 0, 0x6A, 0, 0x6B, 0, 0x90, 0, 0, 0, 0x6F, 0x0D, 0, 0x6D, 0x81,
		// 0x50: F19 Keypad: = 0 1 2 3 4 5 6 7 F20 8 9 (JIS keys)
		0x82, 0, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x83, 0x68, 0x69, 0, 0, 0,
		// 0x60: F5 F6 F7 F3 F8 F9 (none) F11 (none) F13 F16 F14 (none) F10 (none) F12
		0x74, 0x75, 0x76, 0x72, 0x77, 0x78, 0, 0x7A, 0, 0x7C, 0x7F, 0x7D, 0, 0x79, 0, 0x7B,
		// 0x70: (none) F15 Help Home PageUp ForwardDelete F4 End F2 PageDown F1 Left Right Down Up (none)
		0, 0x7E, 0x2D, 0x24, 0x21, 0x2E, 0x73, 0x23, 0x71, 0x22, 0x70, 0x25, 0x27, 0x28, 0x26, 0};
	return (keyCode < 128)? keyMap[keyCode]: 0;
}

static std::wstring GetKeyCharacters(NSEvent* event)
{
	// The command key is treated as the control key, so that the standard shortcuts are the ones expected on macOS.
	bool control = ((event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0);
	std::wstring characters = ToWideString((control? event.charactersIgnoringModifiers: event.characters));
	std::wstring result;
	for (wchar_t character : characters)
	{
		if ((character >= 0xF700) && (character <= 0xF8FF)) continue;
		if (character == 0x7F) character = 0x08;
		if (character == 0x03) character = 0x0D;
		if (character == 0x19) character = 0x09;
		if (control)
		{
			if (((character < L'a') || (character > L'z')) && ((character < L'A') || (character > L'Z'))) continue;
			character &= 0x1F;
		}
		result.push_back(character);
	}
	return result;
}

static void SendModifierChanges(void* owner, NSEventModifierFlags flags);

static void SendKeyEvent(void* owner, NSEvent* event, bool keyDown)
{
	// The modifier keys may have been pressed while another application was active
	SendModifierChanges(owner, event.modifierFlags);
	PlatformEvent result = {};
	result.type = keyDown? PlatformEventType::KeyDown: PlatformEventType::KeyUp;
	result.owner = owner;
	result.virtualKey = GetVirtualKey(event.keyCode);
	result.repeat = keyDown && event.isARepeat;
	if (keyDown) result.characters = GetKeyCharacters(event);
	Win32HandleEvent(result);
}

static void SendModifierChanges(void* owner, NSEventModifierFlags flags)
{
	struct Modifier { unsigned int mask; NSEventModifierFlags flags; int virtualKey; };
	const Modifier modifiers[] = {{1, NSEventModifierFlagShift, 0x10}, {2, NSEventModifierFlagControl | NSEventModifierFlagCommand, 0x11}, {4, NSEventModifierFlagOption, 0x12}};
	for (const Modifier& modifier : modifiers)
	{
		bool pressed = ((flags & modifier.flags) != 0);
		if (pressed == ((pressedModifiers & modifier.mask) != 0)) continue;
		pressedModifiers ^= modifier.mask;
		PlatformEvent result = {};
		result.type = pressed? PlatformEventType::KeyDown: PlatformEventType::KeyUp;
		result.owner = owner;
		result.virtualKey = modifier.virtualKey;
		Win32HandleEvent(result);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Windows
//----------------------------------------------------------------------------------------------------------------------
static void SendMouseEvent(void* owner, PlatformEventType type, int button, int clickCount, int wheelDelta)
{
	PlatformEvent result = {};
	result.type = type;
	result.owner = owner;
	PlatformGetCursorPosition(result.x, result.y);
	result.button = button;
	result.clickCount = clickCount;
	result.wheelDelta = wheelDelta;
	Win32HandleEvent(result);
}

@interface ExodusWindow : NSWindow <NSWindowDelegate>
@property (nonatomic) PlatformWindow* platformWindow;
@property (nonatomic) BOOL canActivate;
@end

@interface ExodusView : NSView
{
	CGFloat wheelRemainder;
}
@end

@implementation ExodusWindow
- (BOOL)canBecomeKeyWindow { return self.canActivate; }
- (BOOL)canBecomeMainWindow { return self.canActivate && ((self.styleMask & NSWindowStyleMaskTitled) != 0); }
- (NSRect)constrainFrameRect:(NSRect)frameRect toScreen:(NSScreen*)screen { return ((self.styleMask & NSWindowStyleMaskTitled) != 0)? [super constrainFrameRect:frameRect toScreen:screen]: frameRect; }

- (void)sendWindowEvent:(PlatformEventType)type
{
	if (self.platformWindow == nullptr) return;
	PlatformEvent event = {};
	event.type = type;
	event.owner = self.platformWindow->owner;
	event.frame = FromCocoaRect(self.frame);
	Win32HandleEvent(event);
}
- (void)windowDidBecomeKey:(NSNotification*)notification { [self sendWindowEvent:PlatformEventType::Activate]; }
- (void)windowDidResignKey:(NSNotification*)notification
{
	pressedModifiers = 0;
	[self sendWindowEvent:PlatformEventType::Deactivate];
}
- (void)windowDidResize:(NSNotification*)notification { if ((self.styleMask & NSWindowStyleMaskTitled) != 0) [self sendWindowEvent:PlatformEventType::FrameChanged]; }
- (void)windowDidMove:(NSNotification*)notification { if ((self.styleMask & NSWindowStyleMaskTitled) != 0) [self sendWindowEvent:PlatformEventType::FrameChanged]; }
- (BOOL)windowShouldClose:(NSWindow*)sender
{
	[self sendWindowEvent:PlatformEventType::Close];
	return NO;
}
@end

@implementation ExodusView
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (PlatformWindow*)platformWindow { return ((ExodusWindow*)self.window).platformWindow; }
- (void*)owner { return (self.platformWindow != nullptr)? self.platformWindow->owner: nullptr; }

- (void)updateTrackingAreas
{
	[super updateTrackingAreas];
	for (NSTrackingArea* area in [self.trackingAreas copy]) [self removeTrackingArea:area];
	NSTrackingAreaOptions options = NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect | NSTrackingCursorUpdate;
	[self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:options owner:self userInfo:nil]];
}
- (void)cursorUpdate:(NSEvent*)event { [currentCursor set]; }

// The content needs to be redrawn using the scale of the new display when a window is moved to another display
- (void)viewDidChangeBackingProperties
{
	[super viewDidChangeBackingProperties];
	self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirtyRect
{
	PlatformWindow* window = self.platformWindow;
	if (window == nullptr) return;
	CGContextRef context = NSGraphicsContext.currentContext.CGContext;
	const NSRect* rects;
	NSInteger rectCount;
	[self getRectsBeingDrawn:&rects count:&rectCount];
	CGContextSaveGState(context);
	CGContextTranslateCTM(context, 0, -window->contentOffsetY);
	for (NSInteger i = 0; i < rectCount; ++i)
	{
		int offset = window->contentOffsetY;
		PlatformRect rect = {(int)floor(NSMinX(rects[i])), (int)floor(NSMinY(rects[i])) + offset, (int)ceil(NSMaxX(rects[i])), (int)ceil(NSMaxY(rects[i])) + offset};
		Win32PaintWindow(window->owner, context, rect);
	}
	CGContextRestoreGState(context);
}

- (void)mousePressed:(NSEvent*)event button:(int)button
{
	// The modifier keys may have been pressed while another application was active
	SendModifierChanges(self.owner, event.modifierFlags);
	mouseTracking = true;
	SendMouseEvent(self.owner, PlatformEventType::MouseDown, button, (int)event.clickCount, 0);
}
- (void)mouseDown:(NSEvent*)event { [self mousePressed:event button:0]; }
- (void)rightMouseDown:(NSEvent*)event { [self mousePressed:event button:1]; }
- (void)otherMouseDown:(NSEvent*)event { if (event.buttonNumber == 2) [self mousePressed:event button:2]; }
- (void)mouseMoved:(NSEvent*)event { SendMouseEvent(self.owner, PlatformEventType::MouseMove, 0, 0, 0); }
- (void)mouseExited:(NSEvent*)event { SendMouseEvent(self.owner, PlatformEventType::MouseLeave, 0, 0, 0); }
- (void)scrollWheel:(NSEvent*)event
{
	// Scrolling is sent in units of one step of a mouse wheel, which is 120. For a trackpad, movement is combined until
	// there's enough for a full step.
	if (event.hasPreciseScrollingDeltas)
	{
		if (event.phase == NSEventPhaseBegan) wheelRemainder = 0;
		wheelRemainder += event.scrollingDeltaY / 40.0;
	}
	else
	{
		wheelRemainder = (event.scrollingDeltaY > 0)? ceil(event.scrollingDeltaY / 3.0): floor(event.scrollingDeltaY / 3.0);
	}
	int steps = (int)trunc(wheelRemainder);
	if (steps == 0) return;
	wheelRemainder -= steps;
	SendMouseEvent(self.owner, PlatformEventType::MouseWheel, 0, 0, steps * 120);
}
- (void)keyDown:(NSEvent*)event { SendKeyEvent(self.owner, event, true); }
- (void)flagsChanged:(NSEvent*)event { SendModifierChanges(self.owner, event.modifierFlags); }
- (BOOL)performKeyEquivalent:(NSEvent*)event { return NO; }
@end

static NSMutableSet<ExodusWindow*>* allWindows = nil;

static void UpdateWindowLevel(ExodusWindow* window)
{
	// Windows with an owner are always displayed above it, but they shouldn't be displayed over other applications.
	const PlatformWindow* platformWindow = window.platformWindow;
	NSWindowLevel level = NSNormalWindowLevel;
	if (NSApp.active && platformWindow->topmost) level = NSPopUpMenuWindowLevel;
	else if (NSApp.active && platformWindow->floating) level = NSFloatingWindowLevel;
	else if (NSApp.active && ((window.styleMask & NSWindowStyleMaskTitled) == 0))
	{
		// A window without a frame which fills a display is a full screen window, so show it over the menu bar and dock.
		for (NSScreen* screen in NSScreen.screens)
		{
			if (NSContainsRect(window.frame, screen.frame)) level = NSMainMenuWindowLevel + 1;
		}
	}
	if (window.level != level) window.level = level;
}

PlatformWindow* PlatformCreateWindow(const PlatformWindowOptions& options)
{
	NSWindowStyleMask style = NSWindowStyleMaskBorderless;
	if (options.nativeFrame) style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | (options.resizable? NSWindowStyleMaskResizable: 0);
	NSRect frame = ToCocoaRect(options.rect);
	NSRect contentRect = [NSWindow contentRectForFrameRect:frame styleMask:style];
	ExodusWindow* window = [[ExodusWindow alloc] initWithContentRect:contentRect styleMask:style backing:NSBackingStoreBuffered defer:YES];
	PlatformWindow* result = new PlatformWindow{options.owner, window, options.nativeFrame? PlatformGetTitleBarHeight(): 0, options.floating, options.topmost};
	window.platformWindow = result;
	window.canActivate = options.canActivate;
	window.releasedWhenClosed = NO;
	window.restorable = NO;
	window.ignoresMouseEvents = options.ignoresMouse;
	window.hasShadow = !options.ignoresMouse || !options.floating || !options.topmost;
	window.animationBehavior = NSWindowAnimationBehaviorNone;
	window.collectionBehavior = NSWindowCollectionBehaviorFullScreenNone | (options.nativeFrame? NSWindowCollectionBehaviorManaged: NSWindowCollectionBehaviorFullScreenAuxiliary);
	window.colorSpace = NSColorSpace.sRGBColorSpace;
	window.contentView = [[ExodusView alloc] initWithFrame:NSMakeRect(0, 0, contentRect.size.width, contentRect.size.height)];
	window.delegate = window;
	[window makeFirstResponder:window.contentView];
	[allWindows addObject:window];
	UpdateWindowLevel(window);
	return result;
}

void PlatformDestroyWindow(PlatformWindow* window)
{
	ExodusWindow* cocoaWindow = window->window;
	cocoaWindow.platformWindow = nullptr;
	cocoaWindow.delegate = nil;
	[cocoaWindow orderOut:nil];
	[cocoaWindow close];
	[allWindows removeObject:cocoaWindow];
	delete window;
}

void PlatformSetWindowFrame(PlatformWindow* window, const PlatformRect& rect)
{
	NSRect frame = ToCocoaRect(rect);
	if (NSEqualRects(frame, window->window.frame)) return;
	if (NSEqualSizes(frame.size, window->window.frame.size)) [window->window setFrameOrigin:frame.origin];
	else
	{
		[window->window setFrame:frame display:NO];
		window->window.contentView.needsDisplay = YES;
	}
	UpdateWindowLevel(window->window);
}

PlatformRect PlatformGetWindowFrame(PlatformWindow* window) { return FromCocoaRect(window->window.frame); }

int PlatformGetTitleBarHeight()
{
	static int height = 0;
	if (height == 0)
	{
		NSRect contentRect = NSMakeRect(0, 0, 100, 100);
		height = (int)lround([NSWindow frameRectForContentRect:contentRect styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable)].size.height - contentRect.size.height);
	}
	return height;
}

void PlatformSetWindowTitle(PlatformWindow* window, const std::wstring& title) { window->window.title = ToNSString(title); }
void PlatformSetWindowAlpha(PlatformWindow* window, double alpha) { window->window.alphaValue = alpha; }

void PlatformShowWindow(PlatformWindow* window, bool activate)
{
	if (activate && window->window.canActivate) [window->window makeKeyAndOrderFront:nil];
	else [window->window orderFront:nil];
	window->window.contentView.needsDisplay = YES;
}

void PlatformHideWindow(PlatformWindow* window) { [window->window orderOut:nil]; }
void PlatformActivateWindow(PlatformWindow* window) { if (window->window.canActivate && !window->window.keyWindow) [window->window makeKeyAndOrderFront:nil]; }
void PlatformBringWindowToFront(PlatformWindow* window) { [window->window orderFront:nil]; }
void PlatformZoomWindow(PlatformWindow* window, bool zoomed) { if (PlatformIsWindowZoomed(window) != zoomed) [window->window zoom:nil]; }
bool PlatformIsWindowZoomed(PlatformWindow* window) { return window->window.zoomed; }

void PlatformInvalidateWindow(PlatformWindow* window, const PlatformRect& rect)
{
	[window->window.contentView setNeedsDisplayInRect:NSMakeRect(rect.left, rect.top - window->contentOffsetY, rect.right - rect.left, rect.bottom - rect.top)];
}

//----------------------------------------------------------------------------------------------------------------------
// Cursors
//----------------------------------------------------------------------------------------------------------------------
static void SetCurrentCursor(NSCursor* cursor)
{
	currentCursor = cursor;
	[cursor set];
}

void PlatformSetSystemCursor(int cursorID)
{
	NSCursor* cursor = NSCursor.arrowCursor;
	switch (cursorID)
	{
	case 32513: cursor = NSCursor.IBeamCursor; break;
	case 32515: cursor = NSCursor.crosshairCursor; break;
	case 32642:
	case 32643:
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 150000
		if (@available(macOS 15.0, *))
		{
			cursor = [NSCursor frameResizeCursorFromPosition:((cursorID == 32642)? NSCursorFrameResizePositionTopLeft: NSCursorFrameResizePositionTopRight) inDirections:NSCursorFrameResizeDirectionsAll];
		}
#endif
		break;
	case 32644: cursor = NSCursor.resizeLeftRightCursor; break;
	case 32645: cursor = NSCursor.resizeUpDownCursor; break;
	case 32646: cursor = NSCursor.openHandCursor; break;
	case 32648: cursor = NSCursor.operationNotAllowedCursor; break;
	case 32649: cursor = NSCursor.pointingHandCursor; break;
	}
	SetCurrentCursor(cursor);
}

void PlatformSetImageCursor(CGImageRef image, int hotSpotX, int hotSpotY)
{
	NSImage* cursorImage = [[NSImage alloc] initWithCGImage:image size:NSMakeSize(CGImageGetWidth(image), CGImageGetHeight(image))];
	SetCurrentCursor([[NSCursor alloc] initWithImage:cursorImage hotSpot:NSMakePoint(hotSpotX, hotSpotY)]);
}

//----------------------------------------------------------------------------------------------------------------------
// Menus
//----------------------------------------------------------------------------------------------------------------------
@interface ExodusMenu : NSMenu <NSMenuDelegate>
@property (nonatomic) void* sourceMenu;
@end

static void SetMenuItemShortcut(NSMenuItem* item, NSString* shortcut)
{
	// The shortcuts are only displayed here. The accelerator table for the window is what responds to them.
	NSEventModifierFlags modifiers = 0;
	NSString* key = nil;
	for (NSString* part in [shortcut componentsSeparatedByString:@"+"])
	{
		NSString* name = part.lowercaseString;
		if ([name isEqualToString:@"ctrl"]) modifiers |= NSEventModifierFlagCommand;
		else if ([name isEqualToString:@"shift"]) modifiers |= NSEventModifierFlagShift;
		else if ([name isEqualToString:@"alt"]) modifiers |= NSEventModifierFlagOption;
		else if (name.length == 1) key = name;
		else if ([name hasPrefix:@"f"] && (name.length <= 3)) key = [NSString stringWithFormat:@"%C", (unichar)(NSF1FunctionKey + [name substringFromIndex:1].intValue - 1)];
	}
	if (key == nil) return;
	item.keyEquivalent = key;
	item.keyEquivalentModifierMask = modifiers;
}

@implementation ExodusMenu
- (void)menuItemSelected:(NSMenuItem*)item { Win32MenuItemSelected((unsigned int)item.tag); }
- (BOOL)menuHasKeyEquivalent:(NSMenu*)menu forEvent:(NSEvent*)event target:(id*)target action:(SEL*)action { return NO; }
- (void)menuNeedsUpdate:(NSMenu*)menu
{
	[self removeAllItems];
	for (const PlatformMenuItem& source : Win32GetMenuItems(self.sourceMenu))
	{
		if (source.separator)
		{
			[self addItem:NSMenuItem.separatorItem];
			continue;
		}

		// Remove the markers for the keyboard shortcuts, and separate the accelerator text.
		std::wstring title;
		std::wstring shortcut;
		for (size_t i = 0; i < source.text.size(); ++i)
		{
			if (source.text[i] == L'\t')
			{
				shortcut = source.text.substr(i + 1);
				break;
			}
			if ((source.text[i] == L'&') && ((i + 1) < source.text.size())) ++i;
			title.push_back(source.text[i]);
		}
		NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:ToNSString(title) action:@selector(menuItemSelected:) keyEquivalent:@""];
		item.target = self;
		item.tag = source.id;
		item.enabled = source.enabled;
		item.state = source.checked? NSControlStateValueOn: NSControlStateValueOff;
		if (!shortcut.empty()) SetMenuItemShortcut(item, ToNSString(shortcut));
		if (source.submenu != nullptr)
		{
			item.action = nil;
			item.submenu = [ExodusMenu menuWithSource:source.submenu title:item.title];
		}
		[self addItem:item];
	}
}
+ (ExodusMenu*)menuWithSource:(void*)sourceMenu title:(NSString*)title
{
	ExodusMenu* menu = [[ExodusMenu alloc] initWithTitle:title];
	menu.sourceMenu = sourceMenu;
	menu.autoenablesItems = NO;
	menu.delegate = menu;
	return menu;
}
@end

void PlatformSetMainMenu(void* menu)
{
	NSMenu* mainMenu = [[NSMenu alloc] initWithTitle:@""];
	NSMenuItem* applicationItem = [mainMenu addItemWithTitle:@"" action:nil keyEquivalent:@""];
	NSMenu* applicationMenu = [[NSMenu alloc] initWithTitle:@"Exodus"];
	[applicationMenu addItemWithTitle:@"Hide Exodus" action:@selector(hide:) keyEquivalent:@"h"];
	NSMenuItem* hideOthersItem = [applicationMenu addItemWithTitle:@"Hide Others" action:@selector(hideOtherApplications:) keyEquivalent:@"h"];
	hideOthersItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
	[applicationMenu addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
	[applicationMenu addItem:NSMenuItem.separatorItem];
	[applicationMenu addItemWithTitle:@"Quit Exodus" action:@selector(terminate:) keyEquivalent:@"q"];
	applicationItem.submenu = applicationMenu;
	for (const PlatformMenuItem& source : Win32GetMenuItems(menu))
	{
		if (source.submenu == nullptr) continue;
		std::wstring title = source.text;
		title.erase(std::remove(title.begin(), title.end(), L'&'), title.end());
		NSMenuItem* item = [mainMenu addItemWithTitle:ToNSString(title) action:nil keyEquivalent:@""];
		item.submenu = [ExodusMenu menuWithSource:source.submenu title:item.title];
	}
	NSApp.mainMenu = mainMenu;
}

void PlatformShowPopupMenu(void* menu, int x, int y)
{
	ExodusMenu* popupMenu = [ExodusMenu menuWithSource:menu title:@""];
	[popupMenu menuNeedsUpdate:popupMenu];
	[popupMenu popUpMenuPositioningItem:nil atLocation:NSMakePoint(x, GetPrimaryScreenHeight() - y) inView:nil];
	CancelMouseTracking();
}

//----------------------------------------------------------------------------------------------------------------------
// Application
//----------------------------------------------------------------------------------------------------------------------
@interface ExodusApplicationDelegate : NSObject <NSApplicationDelegate>
@end
@implementation ExodusApplicationDelegate
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender
{
	Win32QuitRequested();
	return NSTerminateCancel;
}
- (BOOL)applicationSupportsSecureRestorableState:(NSApplication*)application { return YES; }
- (void)applicationDidBecomeActive:(NSNotification*)notification { for (ExodusWindow* window in allWindows) UpdateWindowLevel(window); }
- (void)applicationDidResignActive:(NSNotification*)notification { for (ExodusWindow* window in allWindows) UpdateWindowLevel(window); }
- (void)applicationDidChangeScreenParameters:(NSNotification*)notification { UpdateDisplayScale(); }
@end

static void NestedLoopTimerCallback(CFRunLoopTimerRef, void*) { Win32ProcessMessagesFromNestedLoop(); }

void PlatformInitialize()
{
	static ExodusApplicationDelegate* applicationDelegate = nil;
	static id<NSObject> activity __attribute__((unused)) = nil;
	@autoreleasepool
	{
		allWindows = [NSMutableSet set];
		currentCursor = NSCursor.arrowCursor;
		[NSApplication sharedApplication];
		NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
		NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
		NSWindow.allowsAutomaticWindowTabbing = NO;
		applicationDelegate = [[ExodusApplicationDelegate alloc] init];
		NSApp.delegate = applicationDelegate;
		PlatformSetMainMenu(nullptr);
		UpdateDisplayScale();

		// Emulation needs to continue at full speed when our windows aren't visible
		activity = [NSProcessInfo.processInfo beginActivityWithOptions:(NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical) reason:@"Emulation"];

		// Keep processing messages while Cocoa is running its own event loop
		CFRunLoopTimerContext context = {};
		CFRunLoopTimerRef timer = CFRunLoopTimerCreate(nullptr, CFAbsoluteTimeGetCurrent(), 1.0 / 60.0, 0, 0, NestedLoopTimerCallback, &context);
		CFRunLoopAddTimer(CFRunLoopGetMain(), timer, (__bridge CFStringRef)NSEventTrackingRunLoopMode);
		CFRunLoopAddTimer(CFRunLoopGetMain(), timer, (__bridge CFStringRef)NSModalPanelRunLoopMode);

		[NSApp finishLaunching];
		[NSApp activateIgnoringOtherApps:YES];
		InitializeJoysticks();
		applicationInitialized = true;
	}
}

static bool HandleEventDirectly(NSEvent* event)
{
	switch (event.type)
	{
	case NSEventTypeApplicationDefined:
		if (event.subtype != wakeEventSubtype) return false;
		wakePending = false;
		return true;
	case NSEventTypeKeyUp:
		// Cocoa doesn't send these events when the command key is held
		if (![NSApp.keyWindow isKindOfClass:[ExodusWindow class]]) return false;
		if (((ExodusWindow*)NSApp.keyWindow).platformWindow != nullptr) SendKeyEvent(((ExodusWindow*)NSApp.keyWindow).platformWindow->owner, event, false);
		return true;
	case NSEventTypeLeftMouseDragged:
	case NSEventTypeRightMouseDragged:
	case NSEventTypeOtherMouseDragged:
	case NSEventTypeLeftMouseUp:
	case NSEventTypeRightMouseUp:
	case NSEventTypeOtherMouseUp:
	{
		// Cocoa only sends these events to the window where the button was pressed. That window may be destroyed while the
		// button is held, such as when a docked window is being separated, so we need to handle these events here.
		if (!mouseTracking) return false;
		NSWindow* window = [NSApp windowWithWindowNumber:[NSWindow windowNumberAtPoint:NSEvent.mouseLocation belowWindowWithWindowNumber:0]];
		bool isExodusWindow = [window isKindOfClass:[ExodusWindow class]] && (((ExodusWindow*)window).platformWindow != nullptr);
		void* owner = isExodusWindow? ((ExodusWindow*)window).platformWindow->owner: nullptr;
		if ((event.type == NSEventTypeLeftMouseDragged) || (event.type == NSEventTypeRightMouseDragged) || (event.type == NSEventTypeOtherMouseDragged))
		{
			SendMouseEvent(owner, PlatformEventType::MouseMove, 0, 0, 0);
			return true;
		}
		int button = (event.type == NSEventTypeLeftMouseUp)? 0: ((event.type == NSEventTypeRightMouseUp)? 1: 2);
		SendMouseEvent(owner, PlatformEventType::MouseUp, button, 0, 0);
		if (NSEvent.pressedMouseButtons == 0) mouseTracking = false;
		return true;
	}
	default:
		return false;
	}
}

void PlatformPumpEvents(double maxWaitInSeconds)
{
	// Checking for events has a significant cost, so limit how often it's done when there are messages to process.
	CFAbsoluteTime currentTime = CFAbsoluteTimeGetCurrent();
	if ((maxWaitInSeconds <= 0) && ((currentTime - lastPumpTime) < 0.002) && (currentTime >= lastPumpTime)) return;
	@autoreleasepool
	{
		NSDate* waitUntil = (maxWaitInSeconds > 0)? [NSDate dateWithTimeIntervalSinceNow:maxWaitInSeconds]: NSDate.distantPast;
		while (NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:waitUntil inMode:NSDefaultRunLoopMode dequeue:YES])
		{
			if (!HandleEventDirectly(event)) [NSApp sendEvent:event];
			waitUntil = NSDate.distantPast;
		}
	}
	lastPumpTime = CFAbsoluteTimeGetCurrent();
}

void PlatformWakeMainThread()
{
	if (!applicationInitialized || pthread_main_np() || wakePending.exchange(true)) return;
	@autoreleasepool
	{
		NSEvent* event = [NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:wakeEventSubtype data1:0 data2:0];
		[NSApp postEvent:event atStart:NO];
	}
}

void PlatformActivateApplication() { [NSApp activateIgnoringOtherApps:YES]; }
unsigned int PlatformGetPressedMouseButtons() { return (unsigned int)NSEvent.pressedMouseButtons; }

bool PlatformIsModifierPressed(int virtualKey)
{
	NSEventModifierFlags flags = NSEvent.modifierFlags;
	if (virtualKey == 0x10) return (flags & NSEventModifierFlagShift) != 0;
	if (virtualKey == 0x11) return (flags & (NSEventModifierFlagControl | NSEventModifierFlagCommand)) != 0;
	return (flags & NSEventModifierFlagOption) != 0;
}

//----------------------------------------------------------------------------------------------------------------------
// Clipboard
//----------------------------------------------------------------------------------------------------------------------
bool PlatformGetClipboardText(std::wstring& text)
{
	NSString* content = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
	if (content == nil) return false;
	text = ToWideString(content);
	return true;
}

void PlatformClearClipboard() { [NSPasteboard.generalPasteboard clearContents]; }

void PlatformSetClipboardText(const std::wstring& text)
{
	[NSPasteboard.generalPasteboard clearContents];
	[NSPasteboard.generalPasteboard setString:ToNSString(text) forType:NSPasteboardTypeString];
}

//----------------------------------------------------------------------------------------------------------------------
// Message boxes
//----------------------------------------------------------------------------------------------------------------------
int PlatformShowMessageBox(const std::wstring& text, const std::wstring& caption, unsigned int type)
{
	@autoreleasepool
	{
		NSAlert* alert = [[NSAlert alloc] init];
		alert.messageText = ToNSString(caption);
		alert.informativeText = ToNSString(text);
		alert.alertStyle = ((type & 0xF0) == 0x10)? NSAlertStyleCritical: (((type & 0xF0) == 0x40)? NSAlertStyleInformational: NSAlertStyleWarning);
		std::vector<int> results;
		auto addButton = [&](NSString* title, int result, NSString* key)
		{
			NSButton* button = [alert addButtonWithTitle:title];
			if (key != nil) button.keyEquivalent = key;
			results.push_back(result);
		};
		switch (type & 0xF)
		{
		case 1: addButton(@"OK", 1, nil); addButton(@"Cancel", 2, @"\033"); break;
		case 3: addButton(@"Yes", 6, nil); addButton(@"No", 7, nil); addButton(@"Cancel", 2, @"\033"); break;
		case 4: addButton(@"Yes", 6, nil); addButton(@"No", 7, nil); break;
		default: addButton(@"OK", 1, nil); break;
		}
		CancelMouseTracking();
		NSModalResponse response = [alert runModal];
		size_t index = (size_t)(response - NSAlertFirstButtonReturn);
		return (index < results.size())? results[index]: 2;
	}
}
