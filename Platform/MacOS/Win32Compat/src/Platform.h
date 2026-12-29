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
#include <string>
#include <vector>

struct PlatformRect { int left, top, right, bottom; };

int PlatformGetMaxDisplayScale();

// Screens
struct PlatformScreen { PlatformRect frame; PlatformRect workArea; };
std::vector<PlatformScreen> PlatformGetScreens();
void PlatformGetCursorPosition(int& x, int& y);

#endif
