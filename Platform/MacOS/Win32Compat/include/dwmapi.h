// Win32 compatibility layer for macOS - there's no desktop window manager, so there are never any hidden window borders.
#include "windows.h"
#define DWMWA_EXTENDED_FRAME_BOUNDS 9
inline HRESULT DwmGetWindowAttribute(HWND, DWORD, PVOID, DWORD) { return E_FAIL; }
