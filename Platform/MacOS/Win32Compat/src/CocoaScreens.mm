// Win32 compatibility layer - information about the displays. See Platform.h for a description of these functions.
#include "CocoaShared.h"
#include <algorithm>
#include <atomic>
#include <cmath>

static std::atomic<int> maxDisplayScale(0);

CGFloat GetPrimaryScreenHeight() { return NSScreen.screens.firstObject.frame.size.height; }

PlatformRect FromCocoaRect(NSRect rect)
{
	CGFloat screenHeight = GetPrimaryScreenHeight();
	int left = (int)lround(rect.origin.x);
	int top = (int)lround(screenHeight - NSMaxY(rect));
	return PlatformRect{left, top, left + (int)lround(rect.size.width), top + (int)lround(rect.size.height)};
}

NSRect ToCocoaRect(const PlatformRect& rect)
{
	return NSMakeRect(rect.left, GetPrimaryScreenHeight() - rect.bottom, std::max(1, rect.right - rect.left), std::max(1, rect.bottom - rect.top));
}

void UpdateDisplayScale()
{
	CGFloat scale = 1;
	for (NSScreen* screen in NSScreen.screens) scale = std::max(scale, screen.backingScaleFactor);
	maxDisplayScale = (int)ceil(scale);
}

int PlatformGetMaxDisplayScale()
{
	if (maxDisplayScale == 0)
	{
		if (!NSThread.isMainThread) return 1;
		UpdateDisplayScale();
	}
	return maxDisplayScale;
}

std::vector<PlatformScreen> PlatformGetScreens()
{
	std::vector<PlatformScreen> screens;
	for (NSScreen* screen in NSScreen.screens) screens.push_back(PlatformScreen{FromCocoaRect(screen.frame), FromCocoaRect(screen.visibleFrame)});
	if (screens.empty()) screens.push_back(PlatformScreen{{0, 0, 1280, 800}, {0, 0, 1280, 800}});
	return screens;
}

void PlatformGetCursorPosition(int& x, int& y)
{
	// The event position from Core Graphics already has the origin at the top left, and can be used from any thread.
	CGEventRef event = CGEventCreate(nullptr);
	CGPoint position = CGEventGetLocation(event);
	CFRelease(event);
	x = (int)floor(position.x);
	y = (int)floor(position.y);
}
