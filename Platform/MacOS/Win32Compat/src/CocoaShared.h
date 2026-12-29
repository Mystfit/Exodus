// Internal definitions shared between the source files in the Cocoa backend
#ifndef __WIN32COMPAT_COCOASHARED_H__
#define __WIN32COMPAT_COCOASHARED_H__
#import <Cocoa/Cocoa.h>
#include "Platform.h"
#include "Text.h"

inline NSString* ToNSString(const std::string& text) { return [NSString stringWithUTF8String:text.c_str()]; }
inline NSString* ToNSString(const std::wstring& text) { return ToNSString(ToUTF8(text.c_str())); }
inline std::wstring ToWideString(NSString* text) { return FromUTF8(text.UTF8String); }

// The origin of the screen is at the bottom left in Cocoa
CGFloat GetPrimaryScreenHeight();
PlatformRect FromCocoaRect(NSRect rect);
NSRect ToCocoaRect(const PlatformRect& rect);

void UpdateDisplayScale(); // Called when a display is added, removed, or changed
void CancelMouseTracking(); // Called before showing a menu or dialog, as we won't be notified when the mouse is released.
void InitializeJoysticks();

#endif
