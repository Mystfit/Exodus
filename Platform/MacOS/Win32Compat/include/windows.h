/*
Win32 compatibility layer for macOS - main header.

This header declares the subset of the Win32 API which Exodus uses, so that the existing user interface code can be
built unmodified on macOS. The functions declared here are implemented in the Win32Compat library, on top of POSIX,
CoreGraphics, CoreText, AudioToolbox, OpenGL and Cocoa.

Notes:
-Only what Exodus needs is provided. If a new Win32 call is used in the main code, it needs to be added here too.
-Only the "wide" API is provided. wchar_t is 32 bits wide on macOS, but still holds a single UTF-16 code unit as on Windows.
-Fixed width types are used where Windows uses "long", since a long is 64 bits wide on macOS.
-Constants have the same values as they do on Windows.
*/
#ifndef __WIN32COMPAT_WINDOWS_H__
#define __WIN32COMPAT_WINDOWS_H__
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>

#define WIN32COMPAT_API __attribute__((visibility("default")))

//----------------------------------------------------------------------------------------------------------------------
// Calling conventions and compiler extensions
//----------------------------------------------------------------------------------------------------------------------
#define WINAPI
#define APIENTRY
#define CALLBACK
#define CONST const
#define __stdcall
#define __cdecl
#define _CRT_WIDE_(s) L ## s
#define _CRT_WIDE(s) _CRT_WIDE_(s)
#define UNREFERENCED_PARAMETER(p) (void)(p)

//----------------------------------------------------------------------------------------------------------------------
// Basic types
//----------------------------------------------------------------------------------------------------------------------
#ifndef WIN32COMPAT_NO_BOOL
typedef int BOOL;
#endif
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef uint32_t UINT;
typedef int INT;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef uint64_t DWORD64;
typedef short SHORT;
typedef unsigned short USHORT;
typedef char CHAR;
typedef unsigned char UCHAR;
typedef float FLOAT;
typedef wchar_t WCHAR;
typedef wchar_t TCHAR;
typedef intptr_t INT_PTR;
typedef uintptr_t UINT_PTR;
typedef intptr_t LONG_PTR;
typedef uintptr_t ULONG_PTR;
typedef uintptr_t DWORD_PTR;
typedef size_t SIZE_T;
typedef UINT_PTR WPARAM;
typedef LONG_PTR LPARAM;
typedef LONG_PTR LRESULT;
typedef LONG HRESULT;
typedef WORD ATOM;
typedef DWORD COLORREF;
typedef void* PVOID;
typedef void* LPVOID;
typedef const void* LPCVOID;
typedef void* HANDLE;
typedef void* HGDIOBJ;
typedef HANDLE HGLOBAL;
typedef char* LPSTR;
typedef const char* LPCSTR;
typedef wchar_t* LPWSTR;
typedef const wchar_t* LPCWSTR;
typedef wchar_t* LPTSTR;
typedef const wchar_t* LPCTSTR;
typedef DWORD* LPDWORD;
typedef BYTE* LPBYTE;
typedef BYTE* PBYTE;
typedef BOOL* LPBOOL;

#define WIN32COMPAT_DECLARE_HANDLE(name) struct name##__; typedef struct name##__* name
WIN32COMPAT_DECLARE_HANDLE(HWND);
WIN32COMPAT_DECLARE_HANDLE(HDC);
WIN32COMPAT_DECLARE_HANDLE(HINSTANCE);
typedef HINSTANCE HMODULE;
WIN32COMPAT_DECLARE_HANDLE(HMENU);
WIN32COMPAT_DECLARE_HANDLE(HICON);
typedef HICON HCURSOR;
WIN32COMPAT_DECLARE_HANDLE(HBRUSH);
WIN32COMPAT_DECLARE_HANDLE(HPEN);
WIN32COMPAT_DECLARE_HANDLE(HFONT);
WIN32COMPAT_DECLARE_HANDLE(HBITMAP);
WIN32COMPAT_DECLARE_HANDLE(HRGN);
WIN32COMPAT_DECLARE_HANDLE(HACCEL);
WIN32COMPAT_DECLARE_HANDLE(HHOOK);
WIN32COMPAT_DECLARE_HANDLE(HMONITOR);
WIN32COMPAT_DECLARE_HANDLE(HGLRC);
WIN32COMPAT_DECLARE_HANDLE(HDWP);
WIN32COMPAT_DECLARE_HANDLE(HTHEME);
WIN32COMPAT_DECLARE_HANDLE(HWAVEOUT);
WIN32COMPAT_DECLARE_HANDLE(HRSRC);

typedef intptr_t (*FARPROC)();
typedef LRESULT (CALLBACK* WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef INT_PTR (CALLBACK* DLGPROC)(HWND, UINT, WPARAM, LPARAM);
typedef LRESULT (CALLBACK* SUBCLASSPROC)(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
typedef LRESULT (CALLBACK* HOOKPROC)(int, WPARAM, LPARAM);
typedef BOOL (CALLBACK* WNDENUMPROC)(HWND, LPARAM);
typedef void (CALLBACK* TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
typedef DWORD (WINAPI* LPTHREAD_START_ROUTINE)(LPVOID);

typedef union _LARGE_INTEGER { struct { DWORD LowPart; LONG HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct tagPOINT { LONG x; LONG y; } POINT, *LPPOINT;
typedef struct tagPOINTS { SHORT x; SHORT y; } POINTS;
typedef struct tagSIZE { LONG cx; LONG cy; } SIZE, *LPSIZE;
typedef struct tagRECT { LONG left; LONG top; LONG right; LONG bottom; } RECT, *LPRECT;
typedef const RECT* LPCRECT;
typedef struct _GUID { DWORD Data1; WORD Data2; WORD Data3; BYTE Data4[8]; } GUID;
typedef struct _FILETIME { DWORD dwLowDateTime; DWORD dwHighDateTime; } FILETIME;
typedef struct _SYSTEMTIME { WORD wYear; WORD wMonth; WORD wDayOfWeek; WORD wDay; WORD wHour; WORD wMinute; WORD wSecond; WORD wMilliseconds; } SYSTEMTIME;

#define LOWORD(l) ((WORD)(((DWORD_PTR)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))
#define LOBYTE(w) ((BYTE)(((DWORD_PTR)(w)) & 0xff))
#define HIBYTE(w) ((BYTE)((((DWORD_PTR)(w)) >> 8) & 0xff))
#define MAKEWORD(a, b) ((WORD)(((BYTE)(((DWORD_PTR)(a)) & 0xff)) | ((WORD)((BYTE)(((DWORD_PTR)(b)) & 0xff))) << 8))
#define MAKELONG(a, b) ((LONG)(((WORD)(((DWORD_PTR)(a)) & 0xffff)) | ((DWORD)((WORD)(((DWORD_PTR)(b)) & 0xffff))) << 16))
#define MAKEWPARAM(l, h) ((WPARAM)(DWORD)MAKELONG(l, h))
#define MAKELPARAM(l, h) ((LPARAM)(DWORD)MAKELONG(l, h))
#define MAKELRESULT(l, h) ((LRESULT)(DWORD)MAKELONG(l, h))
#define GET_X_LPARAM(lp) ((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp) ((int)(short)HIWORD(lp))
#define GET_WHEEL_DELTA_WPARAM(wParam) ((short)HIWORD(wParam))
#define WHEEL_DELTA 120
#define HandleToLong(h) ((LONG)(LONG_PTR)(h))
#define LongToHandle(h) ((HANDLE)(LONG_PTR)(h))
#define MAKEINTRESOURCE(i) ((LPWSTR)((ULONG_PTR)((WORD)(i))))
#define IS_INTRESOURCE(r) ((((ULONG_PTR)(r)) >> 16) == 0)
#define RGB(r, g, b) ((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(rgb) ((BYTE)(rgb))
#define GetGValue(rgb) ((BYTE)((rgb) >> 8))
#define GetBValue(rgb) ((BYTE)((rgb) >> 16))
#define CLR_INVALID 0xFFFFFFFF
#define ZeroMemory(p, n) memset((p), 0, (n))
#define CopyMemory(d, s, n) memcpy((d), (s), (n))
#ifndef __max
#define __max(a, b) (((a) > (b))? (a): (b))
#define __min(a, b) (((a) < (b))? (a): (b))
#endif

//----------------------------------------------------------------------------------------------------------------------
// Kernel
//----------------------------------------------------------------------------------------------------------------------
#define MAX_PATH 1024
#define INVALID_HANDLE_VALUE ((HANDLE)(LONG_PTR)-1)
#define INVALID_FILE_SIZE ((DWORD)0xFFFFFFFF)
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define INFINITE 0xFFFFFFFF
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 258
#define WAIT_FAILED ((DWORD)0xFFFFFFFF)
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_ACCESS_DENIED 5
#define ERROR_INVALID_HANDLE 6
#define ERROR_NO_MORE_FILES 18
#define ERROR_GEN_FAILURE 31
#define ERROR_INVALID_PARAMETER 87
#define ERROR_MOD_NOT_FOUND 126
#define ERROR_ALREADY_EXISTS 183
#define ERROR_CLASS_ALREADY_EXISTS 1410
#define S_OK ((HRESULT)0)
#define S_FALSE ((HRESULT)1)
#define E_FAIL ((HRESULT)0x80004005)
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define FILE_ATTRIBUTE_READONLY 0x1
#define FILE_ATTRIBUTE_HIDDEN 0x2
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_TEMPORARY 0x100
#define FILE_FLAG_SEQUENTIAL_SCAN 0x08000000
#define FILE_FLAG_RANDOM_ACCESS 0x10000000
#define CREATE_SUSPENDED 0x4
#define THREAD_PRIORITY_IDLE (-15)
#define THREAD_PRIORITY_LOWEST (-2)
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define THREAD_PRIORITY_NORMAL 0
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define GET_MODULE_HANDLE_EX_FLAG_PIN 1
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 2
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS 4
#define GMEM_MOVEABLE 0x2
#define STD_INPUT_HANDLE ((DWORD)-10)
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define STD_ERROR_HANDLE ((DWORD)-12)

struct SECURITY_ATTRIBUTES;
struct OVERLAPPED;
typedef struct _WIN32_FIND_DATA { DWORD dwFileAttributes; FILETIME ftCreationTime; FILETIME ftLastAccessTime; FILETIME ftLastWriteTime; DWORD nFileSizeHigh; DWORD nFileSizeLow; DWORD dwReserved0; DWORD dwReserved1; WCHAR cFileName[MAX_PATH]; WCHAR cAlternateFileName[14]; } WIN32_FIND_DATA;
typedef struct _CRITICAL_SECTION { void* mutex; } CRITICAL_SECTION, *LPCRITICAL_SECTION;

WIN32COMPAT_API DWORD GetLastError();
WIN32COMPAT_API void SetLastError(DWORD errorCode);
WIN32COMPAT_API void Sleep(DWORD milliseconds);
WIN32COMPAT_API DWORD GetTickCount();
WIN32COMPAT_API BOOL QueryPerformanceCounter(LARGE_INTEGER* count);
WIN32COMPAT_API BOOL QueryPerformanceFrequency(LARGE_INTEGER* frequency);
WIN32COMPAT_API void GetLocalTime(SYSTEMTIME* time);
WIN32COMPAT_API BOOL SystemTimeToFileTime(const SYSTEMTIME* systemTime, FILETIME* fileTime);
WIN32COMPAT_API BOOL FileTimeToDosDateTime(const FILETIME* fileTime, WORD* fatDate, WORD* fatTime);
WIN32COMPAT_API DWORD GetCurrentThreadId();
WIN32COMPAT_API HANDLE GetCurrentThread();
WIN32COMPAT_API DWORD GetCurrentProcessId();
WIN32COMPAT_API HANDLE CreateThread(SECURITY_ATTRIBUTES* attributes, SIZE_T stackSize, LPTHREAD_START_ROUTINE startAddress, LPVOID parameter, DWORD creationFlags, LPDWORD threadID);
WIN32COMPAT_API BOOL SetThreadPriority(HANDLE thread, int priority);
WIN32COMPAT_API DWORD ResumeThread(HANDLE thread);
WIN32COMPAT_API BOOL TerminateThread(HANDLE thread, DWORD exitCode);
WIN32COMPAT_API void InitializeCriticalSection(CRITICAL_SECTION* section);
WIN32COMPAT_API void DeleteCriticalSection(CRITICAL_SECTION* section);
WIN32COMPAT_API void EnterCriticalSection(CRITICAL_SECTION* section);
WIN32COMPAT_API void LeaveCriticalSection(CRITICAL_SECTION* section);
WIN32COMPAT_API HANDLE CreateEvent(SECURITY_ATTRIBUTES* attributes, BOOL manualReset, BOOL initialState, LPCWSTR name);
WIN32COMPAT_API BOOL SetEvent(HANDLE event);
WIN32COMPAT_API BOOL ResetEvent(HANDLE event);
WIN32COMPAT_API DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds);
WIN32COMPAT_API DWORD WaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD milliseconds);
WIN32COMPAT_API BOOL CloseHandle(HANDLE handle);
WIN32COMPAT_API void RaiseException(DWORD exceptionCode, DWORD exceptionFlags, DWORD argumentCount, const ULONG_PTR* arguments);
inline LONG InterlockedCompareExchange(volatile LONG* destination, LONG exchange, LONG comparand) { return __sync_val_compare_and_swap(destination, comparand, exchange); }
inline LONG InterlockedIncrement(volatile LONG* value) { return __sync_add_and_fetch(value, 1); }
inline LONG InterlockedDecrement(volatile LONG* value) { return __sync_sub_and_fetch(value, 1); }
#define MemoryBarrier() __sync_synchronize()

WIN32COMPAT_API HANDLE CreateFile(LPCWSTR fileName, DWORD desiredAccess, DWORD shareMode, SECURITY_ATTRIBUTES* attributes, DWORD creationDisposition, DWORD flagsAndAttributes, HANDLE templateFile);
WIN32COMPAT_API BOOL ReadFile(HANDLE file, LPVOID buffer, DWORD bytesToRead, LPDWORD bytesRead, OVERLAPPED* overlapped);
WIN32COMPAT_API BOOL WriteFile(HANDLE file, LPCVOID buffer, DWORD bytesToWrite, LPDWORD bytesWritten, OVERLAPPED* overlapped);
WIN32COMPAT_API BOOL SetFilePointerEx(HANDLE file, LARGE_INTEGER distanceToMove, LARGE_INTEGER* newFilePointer, DWORD moveMethod);
WIN32COMPAT_API BOOL GetFileSizeEx(HANDLE file, LARGE_INTEGER* fileSize);
WIN32COMPAT_API BOOL DeleteFile(LPCWSTR fileName);
WIN32COMPAT_API DWORD GetFileAttributes(LPCWSTR fileName);
WIN32COMPAT_API BOOL CreateDirectory(LPCWSTR pathName, SECURITY_ATTRIBUTES* attributes);
WIN32COMPAT_API DWORD GetCurrentDirectory(DWORD bufferLength, LPWSTR buffer);
WIN32COMPAT_API BOOL SetCurrentDirectory(LPCWSTR pathName);
WIN32COMPAT_API DWORD GetFullPathName(LPCWSTR fileName, DWORD bufferLength, LPWSTR buffer, LPWSTR* filePart);
WIN32COMPAT_API HANDLE FindFirstFile(LPCWSTR fileName, WIN32_FIND_DATA* findData);
WIN32COMPAT_API BOOL FindNextFile(HANDLE findFile, WIN32_FIND_DATA* findData);
WIN32COMPAT_API BOOL FindClose(HANDLE findFile);
WIN32COMPAT_API DWORD GetEnvironmentVariable(LPCWSTR name, LPWSTR buffer, DWORD size);
WIN32COMPAT_API BOOL SetEnvironmentVariable(LPCWSTR name, LPCWSTR value);
WIN32COMPAT_API LPWSTR GetEnvironmentStrings();

// A handle to the main executable is returned when a null module name is given. Module handles are always the base load
// address of the image. When loading a module, a request for "Name.dll" loads "Name.dylib".
WIN32COMPAT_API HMODULE LoadLibrary(LPCWSTR fileName);
WIN32COMPAT_API BOOL FreeLibrary(HMODULE module);
WIN32COMPAT_API FARPROC GetProcAddress(HMODULE module, LPCSTR procName);
WIN32COMPAT_API HMODULE GetModuleHandle(LPCWSTR moduleName);
WIN32COMPAT_API BOOL GetModuleHandleEx(DWORD flags, LPCWSTR moduleName, HMODULE* module);
WIN32COMPAT_API DWORD GetModuleFileName(HMODULE module, LPWSTR fileName, DWORD size);

WIN32COMPAT_API HGLOBAL GlobalAlloc(UINT flags, SIZE_T bytes);
WIN32COMPAT_API LPVOID GlobalLock(HGLOBAL memory);
WIN32COMPAT_API BOOL GlobalUnlock(HGLOBAL memory);
WIN32COMPAT_API HGLOBAL GlobalFree(HGLOBAL memory);
WIN32COMPAT_API SIZE_T GlobalSize(HGLOBAL memory);
inline int MulDiv(int number, int numerator, int denominator)
{
	if (denominator == 0) return -1;
	int64_t product = (int64_t)number * numerator;
	int64_t rounding = llabs((int64_t)denominator) / 2;
	return (int)((((product < 0) != (denominator < 0))? (product - ((denominator < 0)? -rounding: rounding)): (product + ((denominator < 0)? -rounding: rounding))) / denominator);
}
inline BOOL AllocConsole() { return TRUE; }
inline BOOL FreeConsole() { return TRUE; }

//----------------------------------------------------------------------------------------------------------------------
// GDI
//----------------------------------------------------------------------------------------------------------------------
#define HGDI_ERROR ((HGDIOBJ)(LONG_PTR)-1)
#define SRCCOPY 0x00CC0020
#define BLACKNESS 0x00000042
#define WHITENESS 0x00FF0062
#define PATCOPY 0x00F00021
#define DSTINVERT 0x00550009
#define TRANSPARENT 1
#define OPAQUE 2
#define TA_LEFT 0
#define TA_TOP 0
#define TA_BASELINE 24
#define PS_SOLID 0
#define PS_DOT 2
#define PS_NULL 5
#define PS_INSIDEFRAME 6
#define PS_ALTERNATE 8
#define PS_COSMETIC 0
#define BS_SOLID 0
#define BS_NULL 1
#define COLORONCOLOR 3
#define LOGPIXELSX 88
#define LOGPIXELSY 90
#define BI_RGB 0
#define BI_RLE8 1
#define BI_RLE4 2
#define BI_BITFIELDS 3
#define BI_JPEG 4
#define BI_PNG 5
#define DIB_RGB_COLORS 0
#define AC_SRC_OVER 0
#define AC_SRC_ALPHA 1
#define WHITE_BRUSH 0
#define BLACK_BRUSH 4
#define NULL_BRUSH 5
#define HOLLOW_BRUSH NULL_BRUSH
#define BLACK_PEN 7
#define NULL_PEN 8
#define SYSTEM_FONT 13
#define DEFAULT_GUI_FONT 17
#define FW_NORMAL 400
#define FW_BOLD 700
#define ANSI_CHARSET 0
#define DEFAULT_CHARSET 1
#define OUT_DEFAULT_PRECIS 0
#define CLIP_DEFAULT_PRECIS 0
#define DEFAULT_QUALITY 0
#define DEFAULT_PITCH 0
#define FIXED_PITCH 1
#define VARIABLE_PITCH 2
#define FF_DONTCARE 0
#define FF_MODERN 0x30
#define LF_FACESIZE 32
#define ERROR 0
#define NULLREGION 1
#define SIMPLEREGION 2
#define DT_TOP 0x0
#define DT_LEFT 0x0
#define DT_CENTER 0x1
#define DT_RIGHT 0x2
#define DT_VCENTER 0x4
#define DT_BOTTOM 0x8
#define DT_WORDBREAK 0x10
#define DT_SINGLELINE 0x20
#define DT_NOCLIP 0x100
#define DT_CALCRECT 0x400
#define DT_NOPREFIX 0x800
#define DT_PATH_ELLIPSIS 0x4000
#define DT_END_ELLIPSIS 0x8000
#define DT_WORD_ELLIPSIS 0x40000

typedef struct tagRGBQUAD { BYTE rgbBlue; BYTE rgbGreen; BYTE rgbRed; BYTE rgbReserved; } RGBQUAD;
typedef struct tagBITMAPFILEHEADER { WORD bfType; DWORD bfSize; WORD bfReserved1; WORD bfReserved2; DWORD bfOffBits; } __attribute__((packed)) BITMAPFILEHEADER;
typedef struct tagBITMAPINFOHEADER { DWORD biSize; LONG biWidth; LONG biHeight; WORD biPlanes; WORD biBitCount; DWORD biCompression; DWORD biSizeImage; LONG biXPelsPerMeter; LONG biYPelsPerMeter; DWORD biClrUsed; DWORD biClrImportant; } BITMAPINFOHEADER;
typedef struct tagBITMAPCOREHEADER { DWORD bcSize; WORD bcWidth; WORD bcHeight; WORD bcPlanes; WORD bcBitCount; } BITMAPCOREHEADER;
typedef struct tagRGBTRIPLE { BYTE rgbtBlue; BYTE rgbtGreen; BYTE rgbtRed; } RGBTRIPLE;
typedef struct tagBITMAPINFO { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO;
typedef struct tagTEXTMETRIC { LONG tmHeight; LONG tmAscent; LONG tmDescent; LONG tmInternalLeading; LONG tmExternalLeading; LONG tmAveCharWidth; LONG tmMaxCharWidth; LONG tmWeight; LONG tmOverhang; LONG tmDigitizedAspectX; LONG tmDigitizedAspectY; WCHAR tmFirstChar; WCHAR tmLastChar; WCHAR tmDefaultChar; WCHAR tmBreakChar; BYTE tmItalic; BYTE tmUnderlined; BYTE tmStruckOut; BYTE tmPitchAndFamily; BYTE tmCharSet; } TEXTMETRIC;
typedef struct tagLOGFONT { LONG lfHeight; LONG lfWidth; LONG lfEscapement; LONG lfOrientation; LONG lfWeight; BYTE lfItalic; BYTE lfUnderline; BYTE lfStrikeOut; BYTE lfCharSet; BYTE lfOutPrecision; BYTE lfClipPrecision; BYTE lfQuality; BYTE lfPitchAndFamily; WCHAR lfFaceName[LF_FACESIZE]; } LOGFONT;
typedef struct tagLOGBRUSH { UINT lbStyle; COLORREF lbColor; ULONG_PTR lbHatch; } LOGBRUSH;
typedef struct tagBLENDFUNCTION { BYTE BlendOp; BYTE BlendFlags; BYTE SourceConstantAlpha; BYTE AlphaFormat; } BLENDFUNCTION;
typedef struct tagPAINTSTRUCT { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore; BOOL fIncUpdate; BYTE rgbReserved[32]; } PAINTSTRUCT;

WIN32COMPAT_API HDC GetDC(HWND hwnd);
WIN32COMPAT_API int ReleaseDC(HWND hwnd, HDC hdc);
WIN32COMPAT_API HDC BeginPaint(HWND hwnd, PAINTSTRUCT* paint);
WIN32COMPAT_API BOOL EndPaint(HWND hwnd, const PAINTSTRUCT* paint);
WIN32COMPAT_API HDC CreateCompatibleDC(HDC hdc);
WIN32COMPAT_API BOOL DeleteDC(HDC hdc);
WIN32COMPAT_API HBITMAP CreateCompatibleBitmap(HDC hdc, int width, int height);
WIN32COMPAT_API HBITMAP CreateDIBSection(HDC hdc, const BITMAPINFO* info, UINT usage, void** bits, HANDLE section, DWORD offset);
WIN32COMPAT_API int SetDIBits(HDC hdc, HBITMAP bitmap, UINT startLine, UINT lineCount, const void* bits, const BITMAPINFO* info, UINT colorUse);
WIN32COMPAT_API HGDIOBJ SelectObject(HDC hdc, HGDIOBJ object);
WIN32COMPAT_API BOOL DeleteObject(HGDIOBJ object);
WIN32COMPAT_API HGDIOBJ GetStockObject(int index);
WIN32COMPAT_API int GetObject(HANDLE object, int bufferSize, LPVOID buffer);
WIN32COMPAT_API HBRUSH CreateSolidBrush(COLORREF color);
WIN32COMPAT_API HPEN CreatePen(int style, int width, COLORREF color);
WIN32COMPAT_API HPEN ExtCreatePen(DWORD penStyle, DWORD width, const LOGBRUSH* brush, DWORD styleCount, const DWORD* style);
WIN32COMPAT_API HFONT CreateFont(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline, DWORD strikeOut, DWORD charSet, DWORD outPrecision, DWORD clipPrecision, DWORD quality, DWORD pitchAndFamily, LPCWSTR faceName);
WIN32COMPAT_API HFONT CreateFontIndirect(const LOGFONT* font);
WIN32COMPAT_API HRGN CreateRectRgnIndirect(const RECT* rect);
WIN32COMPAT_API int SelectClipRgn(HDC hdc, HRGN region);
WIN32COMPAT_API BOOL PatBlt(HDC hdc, int x, int y, int width, int height, DWORD rop);
WIN32COMPAT_API BOOL BitBlt(HDC hdc, int x, int y, int width, int height, HDC hdcSource, int sourceX, int sourceY, DWORD rop);
WIN32COMPAT_API BOOL StretchBlt(HDC hdc, int x, int y, int width, int height, HDC hdcSource, int sourceX, int sourceY, int sourceWidth, int sourceHeight, DWORD rop);
WIN32COMPAT_API BOOL AlphaBlend(HDC hdc, int x, int y, int width, int height, HDC hdcSource, int sourceX, int sourceY, int sourceWidth, int sourceHeight, BLENDFUNCTION blend);
WIN32COMPAT_API int SetStretchBltMode(HDC hdc, int mode);
WIN32COMPAT_API COLORREF SetTextColor(HDC hdc, COLORREF color);
WIN32COMPAT_API COLORREF SetBkColor(HDC hdc, COLORREF color);
WIN32COMPAT_API int SetBkMode(HDC hdc, int mode);
WIN32COMPAT_API UINT SetTextAlign(HDC hdc, UINT align);
WIN32COMPAT_API BOOL TextOut(HDC hdc, int x, int y, LPCWSTR text, int length);
WIN32COMPAT_API int DrawText(HDC hdc, LPCWSTR text, int length, RECT* rect, UINT format);
WIN32COMPAT_API BOOL GetTextExtentPoint32(HDC hdc, LPCWSTR text, int length, SIZE* size);
WIN32COMPAT_API BOOL GetTextMetrics(HDC hdc, TEXTMETRIC* metrics);
WIN32COMPAT_API int GetDeviceCaps(HDC hdc, int index);
WIN32COMPAT_API BOOL MoveToEx(HDC hdc, int x, int y, POINT* previous);
WIN32COMPAT_API BOOL LineTo(HDC hdc, int x, int y);
WIN32COMPAT_API BOOL Rectangle(HDC hdc, int left, int top, int right, int bottom);
WIN32COMPAT_API BOOL RoundRect(HDC hdc, int left, int top, int right, int bottom, int width, int height);
WIN32COMPAT_API BOOL Polygon(HDC hdc, const POINT* points, int count);
WIN32COMPAT_API int FillRect(HDC hdc, const RECT* rect, HBRUSH brush);
WIN32COMPAT_API int FrameRect(HDC hdc, const RECT* rect, HBRUSH brush);
WIN32COMPAT_API COLORREF GetPixel(HDC hdc, int x, int y);
WIN32COMPAT_API COLORREF SetPixel(HDC hdc, int x, int y, COLORREF color);
inline BOOL DPtoLP(HDC, POINT*, int) { return TRUE; }

//----------------------------------------------------------------------------------------------------------------------
// Window messages
//----------------------------------------------------------------------------------------------------------------------
#define WM_NULL 0x0000
#define WM_CREATE 0x0001
#define WM_DESTROY 0x0002
#define WM_MOVE 0x0003
#define WM_SIZE 0x0005
#define WM_ACTIVATE 0x0006
#define WM_SETFOCUS 0x0007
#define WM_KILLFOCUS 0x0008
#define WM_ENABLE 0x000A
#define WM_SETREDRAW 0x000B
#define WM_SETTEXT 0x000C
#define WM_GETTEXT 0x000D
#define WM_GETTEXTLENGTH 0x000E
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_QUIT 0x0012
#define WM_ERASEBKGND 0x0014
#define WM_SHOWWINDOW 0x0018
#define WM_CANCELMODE 0x001F
#define WM_SETCURSOR 0x0020
#define WM_MOUSEACTIVATE 0x0021
#define WM_GETMINMAXINFO 0x0024
#define WM_SETFONT 0x0030
#define WM_GETFONT 0x0031
#define WM_WINDOWPOSCHANGING 0x0046
#define WM_WINDOWPOSCHANGED 0x0047
#define WM_NOTIFY 0x004E
#define WM_CONTEXTMENU 0x007B
#define WM_STYLECHANGED 0x007D
#define WM_GETICON 0x007F
#define WM_SETICON 0x0080
#define WM_NCCREATE 0x0081
#define WM_NCDESTROY 0x0082
#define WM_NCCALCSIZE 0x0083
#define WM_NCHITTEST 0x0084
#define WM_NCPAINT 0x0085
#define WM_NCACTIVATE 0x0086
#define WM_GETDLGCODE 0x0087
#define WM_NCMOUSEMOVE 0x00A0
#define WM_NCLBUTTONDOWN 0x00A1
#define WM_NCLBUTTONUP 0x00A2
#define WM_NCLBUTTONDBLCLK 0x00A3
#define WM_NCRBUTTONDOWN 0x00A4
#define WM_NCRBUTTONUP 0x00A5
#define WM_KEYFIRST 0x0100
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_SYSKEYDOWN 0x0104
#define WM_SYSKEYUP 0x0105
#define WM_SYSCHAR 0x0106
#define WM_KEYLAST 0x0109
#define WM_INITDIALOG 0x0110
#define WM_COMMAND 0x0111
#define WM_SYSCOMMAND 0x0112
#define WM_TIMER 0x0113
#define WM_HSCROLL 0x0114
#define WM_VSCROLL 0x0115
#define WM_INITMENU 0x0116
#define WM_INITMENUPOPUP 0x0117
#define WM_CTLCOLORMSGBOX 0x0132
#define WM_CTLCOLOREDIT 0x0133
#define WM_CTLCOLORLISTBOX 0x0134
#define WM_CTLCOLORBTN 0x0135
#define WM_CTLCOLORDLG 0x0136
#define WM_CTLCOLORSCROLLBAR 0x0137
#define WM_CTLCOLORSTATIC 0x0138
#define WM_MOUSEFIRST 0x0200
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_RBUTTONDBLCLK 0x0206
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define WM_MBUTTONDBLCLK 0x0209
#define WM_MOUSEWHEEL 0x020A
#define WM_MOUSELAST 0x020E
#define WM_PARENTNOTIFY 0x0210
#define WM_SIZING 0x0214
#define WM_CAPTURECHANGED 0x0215
#define WM_MOVING 0x0216
#define WM_ENTERSIZEMOVE 0x0231
#define WM_EXITSIZEMOVE 0x0232
#define WM_MOUSELEAVE 0x02A3
#define WM_CUT 0x0300
#define WM_COPY 0x0301
#define WM_PASTE 0x0302
#define WM_CLEAR 0x0303
#define WM_UNDO 0x0304
#define WM_PRINT 0x0317
#define WM_PRINTCLIENT 0x0318
#define WM_USER 0x0400
#define WM_APP 0x8000

#define PRF_NONCLIENT 2
#define PRF_CLIENT 4
#define PRF_ERASEBKGND 8
#define PRF_CHILDREN 16
#define WA_INACTIVE 0
#define WA_ACTIVE 1
#define WA_CLICKACTIVE 2
#define SIZE_RESTORED 0
#define SIZE_MINIMIZED 1
#define SIZE_MAXIMIZED 2
#define MK_LBUTTON 0x1
#define MK_RBUTTON 0x2
#define MK_SHIFT 0x4
#define MK_CONTROL 0x8
#define MK_MBUTTON 0x10
#define DLGC_WANTARROWS 0x1
#define DLGC_WANTTAB 0x2
#define DLGC_WANTALLKEYS 0x4
#define DLGC_WANTMESSAGE 0x4
#define DLGC_HASSETSEL 0x8
#define DLGC_DEFPUSHBUTTON 0x10
#define DLGC_BUTTON 0x2000
#define DLGC_RADIOBUTTON 0x40
#define DLGC_WANTCHARS 0x80
#define DLGC_STATIC 0x100

#define HTERROR (-2)
#define HTTRANSPARENT (-1)
#define HTNOWHERE 0
#define HTCLIENT 1
#define HTCAPTION 2
#define HTSYSMENU 3
#define HTHSCROLL 6
#define HTVSCROLL 7
#define HTMINBUTTON 8
#define HTMAXBUTTON 9
#define HTLEFT 10
#define HTRIGHT 11
#define HTTOP 12
#define HTTOPLEFT 13
#define HTTOPRIGHT 14
#define HTBOTTOM 15
#define HTBOTTOMLEFT 16
#define HTBOTTOMRIGHT 17
#define HTBORDER 18
#define HTCLOSE 20

#define WMSZ_LEFT 1
#define WMSZ_RIGHT 2
#define WMSZ_TOP 3
#define WMSZ_TOPLEFT 4
#define WMSZ_TOPRIGHT 5
#define WMSZ_BOTTOM 6
#define WMSZ_BOTTOMLEFT 7
#define WMSZ_BOTTOMRIGHT 8

#define SC_SIZE 0xF000
#define SC_MOVE 0xF010
#define SC_MINIMIZE 0xF020
#define SC_MAXIMIZE 0xF030
#define SC_CLOSE 0xF060
#define SC_KEYMENU 0xF100
#define SC_RESTORE 0xF120

//----------------------------------------------------------------------------------------------------------------------
// Window styles
//----------------------------------------------------------------------------------------------------------------------
#define WS_OVERLAPPED 0x00000000u
#define WS_POPUP 0x80000000u
#define WS_CHILD 0x40000000u
#define WS_MINIMIZE 0x20000000u
#define WS_VISIBLE 0x10000000u
#define WS_DISABLED 0x08000000u
#define WS_CLIPSIBLINGS 0x04000000u
#define WS_CLIPCHILDREN 0x02000000u
#define WS_MAXIMIZE 0x01000000u
#define WS_CAPTION 0x00C00000u
#define WS_BORDER 0x00800000u
#define WS_DLGFRAME 0x00400000u
#define WS_VSCROLL 0x00200000u
#define WS_HSCROLL 0x00100000u
#define WS_SYSMENU 0x00080000u
#define WS_THICKFRAME 0x00040000u
#define WS_SIZEBOX WS_THICKFRAME
#define WS_GROUP 0x00020000u
#define WS_TABSTOP 0x00010000u
#define WS_MINIMIZEBOX 0x00020000u
#define WS_MAXIMIZEBOX 0x00010000u
#define WS_OVERLAPPEDWINDOW (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
#define WS_POPUPWINDOW (WS_POPUP | WS_BORDER | WS_SYSMENU)
#define WS_CHILDWINDOW WS_CHILD
#define WS_EX_DLGMODALFRAME 0x00000001u
#define WS_EX_NOPARENTNOTIFY 0x00000004u
#define WS_EX_TOPMOST 0x00000008u
#define WS_EX_ACCEPTFILES 0x00000010u
#define WS_EX_TRANSPARENT 0x00000020u
#define WS_EX_TOOLWINDOW 0x00000080u
#define WS_EX_WINDOWEDGE 0x00000100u
#define WS_EX_CLIENTEDGE 0x00000200u
#define WS_EX_CONTROLPARENT 0x00010000u
#define WS_EX_STATICEDGE 0x00020000u
#define WS_EX_APPWINDOW 0x00040000u
#define WS_EX_LAYERED 0x00080000u
#define WS_EX_COMPOSITED 0x02000000u
#define WS_EX_NOACTIVATE 0x08000000u
#define CS_VREDRAW 1
#define CS_HREDRAW 2
#define CS_GLOBALCLASS 0x4000
#define CS_DBLCLKS 8
#define CS_OWNDC 0x20
#define CW_USEDEFAULT ((int)0x80000000)
#define DS_ABSALIGN 0x01
#define DS_SYSMODAL 0x02
#define DS_3DLOOK 0x04
#define DS_FIXEDSYS 0x08
#define DS_NOFAILCREATE 0x10
#define DS_SETFONT 0x40
#define DS_MODALFRAME 0x80
#define DS_CONTROL 0x400
#define DS_CENTER 0x800
#define DS_SHELLFONT (DS_SETFONT | DS_FIXEDSYS)

#define ES_LEFT 0x0
#define ES_CENTER 0x1
#define ES_RIGHT 0x2
#define ES_MULTILINE 0x4
#define ES_UPPERCASE 0x8
#define ES_LOWERCASE 0x10
#define ES_AUTOVSCROLL 0x40
#define ES_AUTOHSCROLL 0x80
#define ES_READONLY 0x800
#define ES_WANTRETURN 0x1000
#define ES_NUMBER 0x2000
#define SS_LEFT 0x0
#define SS_CENTER 0x1
#define SS_RIGHT 0x2
#define SS_ICON 0x3
#define SS_SIMPLE 0xB
#define SS_LEFTNOWORDWRAP 0xC
#define SS_BITMAP 0xE
#define SS_NOPREFIX 0x80
#define SS_NOTIFY 0x100
#define SS_CENTERIMAGE 0x200
#define SS_TYPEMASK 0x1F
#define BS_PUSHBUTTON 0x0
#define BS_DEFPUSHBUTTON 0x1
#define BS_CHECKBOX 0x2
#define BS_AUTOCHECKBOX 0x3
#define BS_RADIOBUTTON 0x4
#define BS_3STATE 0x5
#define BS_AUTO3STATE 0x6
#define BS_GROUPBOX 0x7
#define BS_AUTORADIOBUTTON 0x9
#define BS_TYPEMASK 0xF
#define BS_LEFTTEXT 0x20
#define BS_ICON 0x40
#define BS_BITMAP 0x80
#define BS_LEFT 0x100
#define BS_RIGHT 0x200
#define BS_CENTER 0x300
#define BS_TOP 0x400
#define BS_BOTTOM 0x800
#define BS_VCENTER 0xC00
#define BS_PUSHLIKE 0x1000
#define BS_MULTILINE 0x2000
#define BS_NOTIFY 0x4000
#define LBS_NOTIFY 0x1
#define LBS_SORT 0x2
#define LBS_NOREDRAW 0x4
#define LBS_USETABSTOPS 0x80
#define LBS_NOINTEGRALHEIGHT 0x100
#define LBS_DISABLENOSCROLL 0x1000
#define SBS_HORZ 0x0
#define SBS_VERT 0x1
#define CBS_SIMPLE 0x1
#define CBS_DROPDOWN 0x2
#define CBS_DROPDOWNLIST 0x3
#define CBS_AUTOHSCROLL 0x40
#define CBS_SORT 0x100

//----------------------------------------------------------------------------------------------------------------------
// Standard control messages
//----------------------------------------------------------------------------------------------------------------------
#define BM_GETCHECK 0xF0
#define BM_SETCHECK 0xF1
#define BM_GETSTATE 0xF2
#define BM_SETSTATE 0xF3
#define BM_SETSTYLE 0xF4
#define BM_CLICK 0xF5
#define BM_GETIMAGE 0xF6
#define BM_SETIMAGE 0xF7
#define BN_CLICKED 0
#define BN_SETFOCUS 6
#define BN_KILLFOCUS 7
#define BST_UNCHECKED 0
#define BST_CHECKED 1
#define BST_INDETERMINATE 2
#define STM_SETIMAGE 0x172
#define STM_GETIMAGE 0x173
#define STN_CLICKED 0
#define STN_DBLCLK 1
#define EM_GETSEL 0xB0
#define EM_SETSEL 0xB1
#define EM_REPLACESEL 0xC2
#define EM_SETLIMITTEXT 0xC5
#define EM_LIMITTEXT 0xC5
#define EM_SETREADONLY 0xCF
#define EN_SETFOCUS 0x100
#define EN_KILLFOCUS 0x200
#define EN_CHANGE 0x300
#define EN_UPDATE 0x400
#define LB_OKAY 0
#define LB_ERR (-1)
#define LB_ADDSTRING 0x180
#define LB_INSERTSTRING 0x181
#define LB_DELETESTRING 0x182
#define LB_RESETCONTENT 0x184
#define LB_SETCURSEL 0x186
#define LB_GETCURSEL 0x188
#define LB_GETTEXT 0x189
#define LB_GETTEXTLEN 0x18A
#define LB_GETCOUNT 0x18B
#define LB_GETTOPINDEX 0x18E
#define LB_SETHORIZONTALEXTENT 0x194
#define LB_SETTOPINDEX 0x197
#define LB_GETITEMDATA 0x199
#define LB_SETITEMDATA 0x19A
#define LB_SETITEMHEIGHT 0x1A0
#define LB_GETITEMHEIGHT 0x1A1
#define LBN_SELCHANGE 1
#define LBN_DBLCLK 2
#define LBN_SELCANCEL 3
#define LBN_SETFOCUS 4
#define LBN_KILLFOCUS 5
#define CB_ERR (-1)
#define CB_ADDSTRING 0x143
#define CB_DELETESTRING 0x144
#define CB_GETCOUNT 0x146
#define CB_GETCURSEL 0x147
#define CB_GETLBTEXT 0x148
#define CB_GETLBTEXTLEN 0x149
#define CB_INSERTSTRING 0x14A
#define CB_RESETCONTENT 0x14B
#define CB_SETCURSEL 0x14E
#define CB_SHOWDROPDOWN 0x14F
#define CB_GETITEMDATA 0x150
#define CB_SETITEMDATA 0x151
#define CBN_SELCHANGE 1
#define CBN_EDITCHANGE 5
#define CBN_DROPDOWN 7
#define CBN_CLOSEUP 8

//----------------------------------------------------------------------------------------------------------------------
// Other window related constants
//----------------------------------------------------------------------------------------------------------------------
#define SWP_NOSIZE 0x1
#define SWP_NOMOVE 0x2
#define SWP_NOZORDER 0x4
#define SWP_NOREDRAW 0x8
#define SWP_NOACTIVATE 0x10
#define SWP_FRAMECHANGED 0x20
#define SWP_SHOWWINDOW 0x40
#define SWP_HIDEWINDOW 0x80
#define SWP_NOCOPYBITS 0x100
#define SWP_NOOWNERZORDER 0x200
#define SWP_NOREPOSITION SWP_NOOWNERZORDER
#define SWP_NOSENDCHANGING 0x400
#define HWND_TOP ((HWND)0)
#define HWND_BOTTOM ((HWND)1)
#define HWND_TOPMOST ((HWND)(LONG_PTR)-1)
#define HWND_NOTOPMOST ((HWND)(LONG_PTR)-2)
#define SW_HIDE 0
#define SW_SHOWNORMAL 1
#define SW_SHOWMINIMIZED 2
#define SW_SHOWMAXIMIZED 3
#define SW_MAXIMIZE 3
#define SW_SHOWNOACTIVATE 4
#define SW_SHOW 5
#define SW_MINIMIZE 6
#define SW_SHOWNA 8
#define SW_RESTORE 9
#define SW_SHOWDEFAULT 10
#define GWL_WNDPROC (-4)
#define GWLP_WNDPROC (-4)
#define GWLP_HINSTANCE (-6)
#define GWLP_HWNDPARENT (-8)
#define GWLP_ID (-12)
#define GWL_ID (-12)
#define GWL_STYLE (-16)
#define GWL_EXSTYLE (-20)
#define GWLP_USERDATA (-21)
#define DWLP_MSGRESULT 0
#define DWLP_DLGPROC 8
#define DWLP_USER 16
#define GW_HWNDFIRST 0
#define GW_HWNDLAST 1
#define GW_HWNDNEXT 2
#define GW_HWNDPREV 3
#define GW_OWNER 4
#define GW_CHILD 5
#define GA_PARENT 1
#define GA_ROOT 2
#define GA_ROOTOWNER 3
#define CWP_ALL 0
#define CWP_SKIPINVISIBLE 1
#define SB_HORZ 0
#define SB_VERT 1
#define SB_CTL 2
#define SB_BOTH 3
#define SB_LINEUP 0
#define SB_LINELEFT 0
#define SB_LINEDOWN 1
#define SB_LINERIGHT 1
#define SB_PAGEUP 2
#define SB_PAGELEFT 2
#define SB_PAGEDOWN 3
#define SB_PAGERIGHT 3
#define SB_THUMBPOSITION 4
#define SB_THUMBTRACK 5
#define SB_TOP 6
#define SB_LEFT 6
#define SB_BOTTOM 7
#define SB_RIGHT 7
#define SB_ENDSCROLL 8
#define SIF_RANGE 1
#define SIF_PAGE 2
#define SIF_POS 4
#define SIF_DISABLENOSCROLL 8
#define SIF_TRACKPOS 16
#define SIF_ALL (SIF_RANGE | SIF_PAGE | SIF_POS | SIF_TRACKPOS)
#define RDW_INVALIDATE 1
#define RDW_ERASE 4
#define RDW_ALLCHILDREN 0x80
#define RDW_UPDATENOW 0x100
#define RDW_FRAME 0x400
#define LWA_COLORKEY 1
#define LWA_ALPHA 2
#define TME_LEAVE 2
#define TME_CANCEL 0x80000000
#define HOVER_DEFAULT 0xFFFFFFFF
#define WH_KEYBOARD 2
#define HC_ACTION 0
#define MONITOR_DEFAULTTONULL 0
#define MONITOR_DEFAULTTOPRIMARY 1
#define MONITOR_DEFAULTTONEAREST 2
#define IDC_ARROW MAKEINTRESOURCE(32512)
#define IDC_IBEAM MAKEINTRESOURCE(32513)
#define IDC_WAIT MAKEINTRESOURCE(32514)
#define IDC_CROSS MAKEINTRESOURCE(32515)
#define IDC_SIZENWSE MAKEINTRESOURCE(32642)
#define IDC_SIZENESW MAKEINTRESOURCE(32643)
#define IDC_SIZEWE MAKEINTRESOURCE(32644)
#define IDC_SIZENS MAKEINTRESOURCE(32645)
#define IDC_SIZEALL MAKEINTRESOURCE(32646)
#define IDC_NO MAKEINTRESOURCE(32648)
#define IDC_HAND MAKEINTRESOURCE(32649)
#define IMAGE_BITMAP 0
#define IMAGE_ICON 1
#define IMAGE_CURSOR 2
#define ICON_SMALL 0
#define ICON_BIG 1
#define LR_DEFAULTCOLOR 0
#define LR_DEFAULTSIZE 0x40
#define LR_SHARED 0x8000
#define CF_TEXT 1
#define CF_UNICODETEXT 13
#define IDOK 1
#define IDCANCEL 2
#define IDABORT 3
#define IDRETRY 4
#define IDIGNORE 5
#define IDYES 6
#define IDNO 7
#define MB_OK 0x0
#define MB_OKCANCEL 0x1
#define MB_YESNOCANCEL 0x3
#define MB_YESNO 0x4
#define MB_ICONHAND 0x10
#define MB_ICONERROR 0x10
#define MB_ICONQUESTION 0x20
#define MB_ICONEXCLAMATION 0x30
#define MB_ICONWARNING 0x30
#define MB_ICONINFORMATION 0x40
#define PM_NOREMOVE 0
#define PM_REMOVE 1

#define COLOR_SCROLLBAR 0
#define COLOR_ACTIVECAPTION 2
#define COLOR_INACTIVECAPTION 3
#define COLOR_MENU 4
#define COLOR_WINDOW 5
#define COLOR_WINDOWFRAME 6
#define COLOR_MENUTEXT 7
#define COLOR_WINDOWTEXT 8
#define COLOR_CAPTIONTEXT 9
#define COLOR_APPWORKSPACE 12
#define COLOR_HIGHLIGHT 13
#define COLOR_HIGHLIGHTTEXT 14
#define COLOR_BTNFACE 15
#define COLOR_3DFACE 15
#define COLOR_BTNSHADOW 16
#define COLOR_3DSHADOW 16
#define COLOR_GRAYTEXT 17
#define COLOR_BTNTEXT 18
#define COLOR_INACTIVECAPTIONTEXT 19
#define COLOR_BTNHIGHLIGHT 20
#define COLOR_3DDKSHADOW 21
#define COLOR_3DLIGHT 22
#define COLOR_INFOTEXT 23
#define COLOR_INFOBK 24
#define COLOR_HOTLIGHT 26

#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_CXVSCROLL 2
#define SM_CYHSCROLL 3
#define SM_CYCAPTION 4
#define SM_CXBORDER 5
#define SM_CYBORDER 6
#define SM_CXDLGFRAME 7
#define SM_CXFIXEDFRAME 7
#define SM_CYDLGFRAME 8
#define SM_CYFIXEDFRAME 8
#define SM_CXICON 11
#define SM_CYICON 12
#define SM_CYMENU 15
#define SM_CXSIZEFRAME 32
#define SM_CXFRAME 32
#define SM_CYSIZEFRAME 33
#define SM_CYFRAME 33
#define SM_CXEDGE 45
#define SM_CYEDGE 46
#define SM_CXSMICON 49
#define SM_CYSMICON 50
#define SM_CYSMCAPTION 51

#define MF_BYCOMMAND 0x0
#define MF_BYPOSITION 0x400
#define MF_STRING 0x0
#define MF_ENABLED 0x0
#define MF_GRAYED 0x1
#define MF_DISABLED 0x2
#define MF_UNCHECKED 0x0
#define MF_CHECKED 0x8
#define MF_POPUP 0x10
#define MF_SEPARATOR 0x800
#define MFT_STRING 0x0
#define MFT_RADIOCHECK 0x200
#define MFT_SEPARATOR 0x800
#define MFS_ENABLED 0x0
#define MFS_DISABLED 0x3
#define MFS_GRAYED 0x3
#define MFS_UNCHECKED 0x0
#define MFS_CHECKED 0x8
#define MIIM_STATE 0x1
#define MIIM_ID 0x2
#define MIIM_SUBMENU 0x4
#define MIIM_CHECKMARKS 0x8
#define MIIM_TYPE 0x10
#define MIIM_DATA 0x20
#define MIIM_STRING 0x40
#define MIIM_BITMAP 0x80
#define MIIM_FTYPE 0x100
#define TPM_LEFTALIGN 0x0
#define TPM_LEFTBUTTON 0x0
#define TPM_RIGHTBUTTON 0x2
#define TPM_NONOTIFY 0x80
#define TPM_RETURNCMD 0x100

#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_MBUTTON 0x04
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_SNAPSHOT 0x2C
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_APPS 0x5D
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SEPARATOR 0x6C
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_NUMLOCK 0x90
#define VK_SCROLL 0x91
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE
#define VK_OEM_8 0xDF
#define VK_OEM_AX 0xE1
#define VK_OEM_102 0xE2

//----------------------------------------------------------------------------------------------------------------------
// Window structures
//----------------------------------------------------------------------------------------------------------------------
typedef struct tagMSG { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; } MSG;
typedef struct tagWNDCLASSEX { UINT cbSize; UINT style; WNDPROC lpfnWndProc; int cbClsExtra; int cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground; LPCWSTR lpszMenuName; LPCWSTR lpszClassName; HICON hIconSm; } WNDCLASSEX;
typedef struct tagCREATESTRUCT { LPVOID lpCreateParams; HINSTANCE hInstance; HMENU hMenu; HWND hwndParent; int cy; int cx; int y; int x; LONG style; LPCWSTR lpszName; LPCWSTR lpszClass; DWORD dwExStyle; } CREATESTRUCT, *LPCREATESTRUCT;
typedef struct tagWINDOWPOS { HWND hwnd; HWND hwndInsertAfter; int x; int y; int cx; int cy; UINT flags; } WINDOWPOS;
typedef struct tagWINDOWPLACEMENT { UINT length; UINT flags; UINT showCmd; POINT ptMinPosition; POINT ptMaxPosition; RECT rcNormalPosition; } WINDOWPLACEMENT;
typedef struct tagMINMAXINFO { POINT ptReserved; POINT ptMaxSize; POINT ptMaxPosition; POINT ptMinTrackSize; POINT ptMaxTrackSize; } MINMAXINFO;
typedef struct tagSCROLLINFO { UINT cbSize; UINT fMask; int nMin; int nMax; UINT nPage; int nPos; int nTrackPos; } SCROLLINFO;
typedef struct tagTRACKMOUSEEVENT { DWORD cbSize; DWORD dwFlags; HWND hwndTrack; DWORD dwHoverTime; } TRACKMOUSEEVENT;
typedef struct tagMONITORINFO { DWORD cbSize; RECT rcMonitor; RECT rcWork; DWORD dwFlags; } MONITORINFO;
typedef struct tagMENUITEMINFO { UINT cbSize; UINT fMask; UINT fType; UINT fState; UINT wID; HMENU hSubMenu; HBITMAP hbmpChecked; HBITMAP hbmpUnchecked; ULONG_PTR dwItemData; LPWSTR dwTypeData; UINT cch; HBITMAP hbmpItem; } MENUITEMINFO;
typedef struct tagTPMPARAMS { UINT cbSize; RECT rcExclude; } TPMPARAMS;
typedef struct tagNMHDR { HWND hwndFrom; UINT_PTR idFrom; UINT code; } NMHDR, *LPNMHDR;
struct DLGTEMPLATE;
typedef const DLGTEMPLATE* LPCDLGTEMPLATE;

//----------------------------------------------------------------------------------------------------------------------
// Window functions
//----------------------------------------------------------------------------------------------------------------------
WIN32COMPAT_API ATOM RegisterClassEx(const WNDCLASSEX* windowClass);
WIN32COMPAT_API BOOL UnregisterClass(LPCWSTR className, HINSTANCE instance);
WIN32COMPAT_API HWND CreateWindowEx(DWORD exStyle, LPCWSTR className, LPCWSTR windowName, DWORD style, int x, int y, int width, int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID param);
inline HWND CreateWindow(LPCWSTR className, LPCWSTR windowName, DWORD style, int x, int y, int width, int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID param) { return CreateWindowEx(0, className, windowName, style, x, y, width, height, parent, menu, instance, param); }
WIN32COMPAT_API BOOL DestroyWindow(HWND hwnd);
WIN32COMPAT_API BOOL IsWindow(HWND hwnd);
WIN32COMPAT_API LRESULT DefWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
WIN32COMPAT_API LRESULT SendMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
WIN32COMPAT_API BOOL PostMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
WIN32COMPAT_API void PostQuitMessage(int exitCode);
WIN32COMPAT_API BOOL GetMessage(MSG* message, HWND hwnd, UINT filterMin, UINT filterMax);
WIN32COMPAT_API BOOL PeekMessage(MSG* message, HWND hwnd, UINT filterMin, UINT filterMax, UINT removeMessage);
WIN32COMPAT_API BOOL TranslateMessage(const MSG* message);
WIN32COMPAT_API LRESULT DispatchMessage(const MSG* message);
WIN32COMPAT_API HACCEL LoadAccelerators(HINSTANCE instance, LPCWSTR tableName);
WIN32COMPAT_API BOOL DestroyAcceleratorTable(HACCEL accelerators);
WIN32COMPAT_API int TranslateAccelerator(HWND hwnd, HACCEL accelerators, MSG* message);
WIN32COMPAT_API LONG_PTR GetWindowLongPtr(HWND hwnd, int index);
WIN32COMPAT_API LONG_PTR SetWindowLongPtr(HWND hwnd, int index, LONG_PTR value);
#define GetWindowLongPtrW GetWindowLongPtr
#define GetWindowLongPtrA GetWindowLongPtr
#define SetWindowLongPtrW SetWindowLongPtr
#define SetWindowLongPtrA SetWindowLongPtr
WIN32COMPAT_API BOOL SetWindowPos(HWND hwnd, HWND insertAfter, int x, int y, int width, int height, UINT flags);
WIN32COMPAT_API BOOL MoveWindow(HWND hwnd, int x, int y, int width, int height, BOOL repaint);
WIN32COMPAT_API HDWP BeginDeferWindowPos(int windowCount);
WIN32COMPAT_API HDWP DeferWindowPos(HDWP info, HWND hwnd, HWND insertAfter, int x, int y, int width, int height, UINT flags);
WIN32COMPAT_API BOOL EndDeferWindowPos(HDWP info);
WIN32COMPAT_API BOOL ShowWindow(HWND hwnd, int showCommand);
WIN32COMPAT_API BOOL EnableWindow(HWND hwnd, BOOL enable);
WIN32COMPAT_API BOOL IsWindowEnabled(HWND hwnd);
WIN32COMPAT_API BOOL IsWindowVisible(HWND hwnd);
WIN32COMPAT_API BOOL IsZoomed(HWND hwnd);
WIN32COMPAT_API BOOL IsChild(HWND parent, HWND hwnd);
WIN32COMPAT_API BOOL GetWindowRect(HWND hwnd, RECT* rect);
WIN32COMPAT_API BOOL GetClientRect(HWND hwnd, RECT* rect);
WIN32COMPAT_API BOOL ClientToScreen(HWND hwnd, POINT* point);
WIN32COMPAT_API BOOL ScreenToClient(HWND hwnd, POINT* point);
WIN32COMPAT_API BOOL AdjustWindowRectEx(RECT* rect, DWORD style, BOOL menu, DWORD exStyle);
WIN32COMPAT_API BOOL GetWindowPlacement(HWND hwnd, WINDOWPLACEMENT* placement);
WIN32COMPAT_API BOOL SetWindowPlacement(HWND hwnd, const WINDOWPLACEMENT* placement);
WIN32COMPAT_API BOOL InvalidateRect(HWND hwnd, const RECT* rect, BOOL erase);
WIN32COMPAT_API BOOL ValidateRect(HWND hwnd, const RECT* rect);
WIN32COMPAT_API BOOL UpdateWindow(HWND hwnd);
WIN32COMPAT_API BOOL RedrawWindow(HWND hwnd, const RECT* rect, HRGN region, UINT flags);
WIN32COMPAT_API BOOL SetLayeredWindowAttributes(HWND hwnd, COLORREF key, BYTE alpha, DWORD flags);
WIN32COMPAT_API BOOL SetWindowText(HWND hwnd, LPCWSTR text);
WIN32COMPAT_API int GetWindowText(HWND hwnd, LPWSTR text, int maxCount);
WIN32COMPAT_API int GetWindowTextLength(HWND hwnd);
WIN32COMPAT_API int GetClassName(HWND hwnd, LPWSTR className, int maxCount);
WIN32COMPAT_API HWND GetParent(HWND hwnd);
WIN32COMPAT_API HWND SetParent(HWND hwnd, HWND newParent);
WIN32COMPAT_API HWND GetAncestor(HWND hwnd, UINT flags);
WIN32COMPAT_API HWND GetWindow(HWND hwnd, UINT command);
WIN32COMPAT_API HWND GetDesktopWindow();
WIN32COMPAT_API BOOL EnumChildWindows(HWND parent, WNDENUMPROC callback, LPARAM lParam);
WIN32COMPAT_API BOOL EnumThreadWindows(DWORD threadID, WNDENUMPROC callback, LPARAM lParam);
WIN32COMPAT_API DWORD GetWindowThreadProcessId(HWND hwnd, LPDWORD processID);
WIN32COMPAT_API HWND ChildWindowFromPoint(HWND parent, POINT point);
WIN32COMPAT_API HWND ChildWindowFromPointEx(HWND parent, POINT point, UINT flags);
WIN32COMPAT_API HWND WindowFromPoint(POINT point);
WIN32COMPAT_API HWND GetActiveWindow();
WIN32COMPAT_API HWND SetActiveWindow(HWND hwnd);
WIN32COMPAT_API BOOL SetForegroundWindow(HWND hwnd);
WIN32COMPAT_API BOOL BringWindowToTop(HWND hwnd);
WIN32COMPAT_API HWND GetFocus();
WIN32COMPAT_API HWND SetFocus(HWND hwnd);
WIN32COMPAT_API HWND GetCapture();
WIN32COMPAT_API HWND SetCapture(HWND hwnd);
WIN32COMPAT_API BOOL ReleaseCapture();
WIN32COMPAT_API UINT_PTR SetTimer(HWND hwnd, UINT_PTR eventID, UINT elapse, TIMERPROC callback);
WIN32COMPAT_API BOOL KillTimer(HWND hwnd, UINT_PTR eventID);
WIN32COMPAT_API BOOL TrackMouseEvent(TRACKMOUSEEVENT* trackMouseEvent);
WIN32COMPAT_API SHORT GetKeyState(int virtualKey);
WIN32COMPAT_API BOOL GetCursorPos(POINT* point);
WIN32COMPAT_API HCURSOR SetCursor(HCURSOR cursor);
WIN32COMPAT_API HCURSOR LoadCursor(HINSTANCE instance, LPCWSTR cursorName);
WIN32COMPAT_API BOOL DestroyCursor(HCURSOR cursor);
WIN32COMPAT_API HICON LoadIcon(HINSTANCE instance, LPCWSTR iconName);
WIN32COMPAT_API HANDLE LoadImage(HINSTANCE instance, LPCWSTR name, UINT type, int width, int height, UINT flags);
WIN32COMPAT_API int LookupIconIdFromDirectory(PBYTE directory, BOOL icon);
WIN32COMPAT_API HICON CreateIconFromResourceEx(PBYTE bits, DWORD size, BOOL icon, DWORD version, int desiredWidth, int desiredHeight, UINT flags);
WIN32COMPAT_API int GetSystemMetrics(int index);
WIN32COMPAT_API DWORD GetSysColor(int index);
WIN32COMPAT_API HBRUSH GetSysColorBrush(int index);
WIN32COMPAT_API int SetScrollInfo(HWND hwnd, int bar, const SCROLLINFO* info, BOOL redraw);
WIN32COMPAT_API BOOL GetScrollInfo(HWND hwnd, int bar, SCROLLINFO* info);
WIN32COMPAT_API BOOL CreateCaret(HWND hwnd, HBITMAP bitmap, int width, int height);
WIN32COMPAT_API BOOL DestroyCaret();
WIN32COMPAT_API BOOL ShowCaret(HWND hwnd);
WIN32COMPAT_API BOOL HideCaret(HWND hwnd);
WIN32COMPAT_API BOOL SetCaretPos(int x, int y);
WIN32COMPAT_API HHOOK SetWindowsHookEx(int hookID, HOOKPROC callback, HINSTANCE instance, DWORD threadID);
WIN32COMPAT_API BOOL UnhookWindowsHookEx(HHOOK hook);
WIN32COMPAT_API LRESULT CallNextHookEx(HHOOK hook, int code, WPARAM wParam, LPARAM lParam);
WIN32COMPAT_API HMONITOR MonitorFromWindow(HWND hwnd, DWORD flags);
WIN32COMPAT_API HMONITOR MonitorFromPoint(POINT point, DWORD flags);
WIN32COMPAT_API BOOL GetMonitorInfo(HMONITOR monitor, MONITORINFO* info);
WIN32COMPAT_API BOOL OpenClipboard(HWND owner);
WIN32COMPAT_API BOOL CloseClipboard();
WIN32COMPAT_API BOOL EmptyClipboard();
WIN32COMPAT_API BOOL IsClipboardFormatAvailable(UINT format);
WIN32COMPAT_API HANDLE GetClipboardData(UINT format);
WIN32COMPAT_API HANDLE SetClipboardData(UINT format, HANDLE memory);
WIN32COMPAT_API int MessageBox(HWND owner, LPCWSTR text, LPCWSTR caption, UINT type);
inline BOOL PtInRect(const RECT* rect, POINT point) { return (point.x >= rect->left) && (point.x < rect->right) && (point.y >= rect->top) && (point.y < rect->bottom); }
inline BOOL SetRect(RECT* rect, int left, int top, int right, int bottom) { rect->left = left; rect->top = top; rect->right = right; rect->bottom = bottom; return TRUE; }
WIN32COMPAT_API int MapWindowPoints(HWND from, HWND to, POINT* points, UINT count);

// Menus
WIN32COMPAT_API HMENU CreateMenu();
WIN32COMPAT_API HMENU CreatePopupMenu();
WIN32COMPAT_API HMENU LoadMenu(HINSTANCE instance, LPCWSTR menuName);
WIN32COMPAT_API BOOL DestroyMenu(HMENU menu);
WIN32COMPAT_API HMENU GetMenu(HWND hwnd);
WIN32COMPAT_API BOOL SetMenu(HWND hwnd, HMENU menu);
WIN32COMPAT_API BOOL DrawMenuBar(HWND hwnd);
WIN32COMPAT_API int GetMenuItemCount(HMENU menu);
WIN32COMPAT_API HMENU GetSubMenu(HMENU menu, int position);
WIN32COMPAT_API BOOL InsertMenuItem(HMENU menu, UINT item, BOOL byPosition, const MENUITEMINFO* info);
WIN32COMPAT_API BOOL GetMenuItemInfo(HMENU menu, UINT item, BOOL byPosition, MENUITEMINFO* info);
WIN32COMPAT_API BOOL SetMenuItemInfo(HMENU menu, UINT item, BOOL byPosition, const MENUITEMINFO* info);
WIN32COMPAT_API BOOL AppendMenu(HMENU menu, UINT flags, UINT_PTR newItemID, LPCWSTR newItem);
WIN32COMPAT_API BOOL DeleteMenu(HMENU menu, UINT position, UINT flags);
WIN32COMPAT_API BOOL RemoveMenu(HMENU menu, UINT position, UINT flags);
WIN32COMPAT_API DWORD CheckMenuItem(HMENU menu, UINT itemID, UINT check);
WIN32COMPAT_API BOOL EnableMenuItem(HMENU menu, UINT itemID, UINT enable);
WIN32COMPAT_API BOOL TrackPopupMenuEx(HMENU menu, UINT flags, int x, int y, HWND hwnd, TPMPARAMS* params);

// Dialogs
WIN32COMPAT_API HWND CreateDialogParam(HINSTANCE instance, LPCWSTR templateName, HWND parent, DLGPROC dialogProc, LPARAM initParam);
inline HWND CreateDialog(HINSTANCE instance, LPCWSTR templateName, HWND parent, DLGPROC dialogProc) { return CreateDialogParam(instance, templateName, parent, dialogProc, 0); }
WIN32COMPAT_API INT_PTR DialogBoxParam(HINSTANCE instance, LPCWSTR templateName, HWND parent, DLGPROC dialogProc, LPARAM initParam);
inline INT_PTR DialogBox(HINSTANCE instance, LPCWSTR templateName, HWND parent, DLGPROC dialogProc) { return DialogBoxParam(instance, templateName, parent, dialogProc, 0); }
WIN32COMPAT_API INT_PTR DialogBoxIndirectParam(HINSTANCE instance, LPCDLGTEMPLATE dialogTemplate, HWND parent, DLGPROC dialogProc, LPARAM initParam);
inline INT_PTR DialogBoxIndirect(HINSTANCE instance, LPCDLGTEMPLATE dialogTemplate, HWND parent, DLGPROC dialogProc) { return DialogBoxIndirectParam(instance, dialogTemplate, parent, dialogProc, 0); }
WIN32COMPAT_API BOOL EndDialog(HWND hwnd, INT_PTR result);
WIN32COMPAT_API BOOL IsDialogMessage(HWND hwnd, MSG* message);
WIN32COMPAT_API BOOL MapDialogRect(HWND hwnd, RECT* rect);
WIN32COMPAT_API HWND GetDlgItem(HWND hwnd, int controlID);
WIN32COMPAT_API int GetDlgCtrlID(HWND hwnd);
WIN32COMPAT_API BOOL SetDlgItemText(HWND hwnd, int controlID, LPCWSTR text);
WIN32COMPAT_API UINT GetDlgItemText(HWND hwnd, int controlID, LPWSTR text, int maxCount);
WIN32COMPAT_API LRESULT SendDlgItemMessage(HWND hwnd, int controlID, UINT message, WPARAM wParam, LPARAM lParam);
WIN32COMPAT_API BOOL CheckDlgButton(HWND hwnd, int controlID, UINT check);
WIN32COMPAT_API UINT IsDlgButtonChecked(HWND hwnd, int controlID);
WIN32COMPAT_API BOOL CheckRadioButton(HWND hwnd, int firstControlID, int lastControlID, int checkControlID);

//----------------------------------------------------------------------------------------------------------------------
// Version info. Exodus only reads string values from the version info table, along with the translation table.
//----------------------------------------------------------------------------------------------------------------------
WIN32COMPAT_API DWORD GetFileVersionInfoSize(LPCWSTR fileName, LPDWORD handle);
WIN32COMPAT_API BOOL GetFileVersionInfo(LPCWSTR fileName, DWORD handle, DWORD length, LPVOID data);
WIN32COMPAT_API BOOL VerQueryValue(LPCVOID block, LPCWSTR subBlock, LPVOID* buffer, UINT* length);

//----------------------------------------------------------------------------------------------------------------------
// OpenGL window system binding
//----------------------------------------------------------------------------------------------------------------------
#define PFD_DOUBLEBUFFER 0x1
#define PFD_DRAW_TO_WINDOW 0x4
#define PFD_SUPPORT_OPENGL 0x20
#define PFD_TYPE_RGBA 0
#define PFD_MAIN_PLANE 0
typedef struct tagPIXELFORMATDESCRIPTOR { WORD nSize; WORD nVersion; DWORD dwFlags; BYTE iPixelType; BYTE cColorBits; BYTE cRedBits; BYTE cRedShift; BYTE cGreenBits; BYTE cGreenShift; BYTE cBlueBits; BYTE cBlueShift; BYTE cAlphaBits; BYTE cAlphaShift; BYTE cAccumBits; BYTE cAccumRedBits; BYTE cAccumGreenBits; BYTE cAccumBlueBits; BYTE cAccumAlphaBits; BYTE cDepthBits; BYTE cStencilBits; BYTE cAuxBuffers; BYTE iLayerType; BYTE bReserved; DWORD dwLayerMask; DWORD dwVisibleMask; DWORD dwDamageMask; } PIXELFORMATDESCRIPTOR;
WIN32COMPAT_API int ChoosePixelFormat(HDC hdc, const PIXELFORMATDESCRIPTOR* descriptor);
WIN32COMPAT_API BOOL SetPixelFormat(HDC hdc, int format, const PIXELFORMATDESCRIPTOR* descriptor);
WIN32COMPAT_API HGLRC wglCreateContext(HDC hdc);
WIN32COMPAT_API BOOL wglDeleteContext(HGLRC context);
WIN32COMPAT_API BOOL wglMakeCurrent(HDC hdc, HGLRC context);
WIN32COMPAT_API BOOL SwapBuffers(HDC hdc);

//----------------------------------------------------------------------------------------------------------------------
// Multimedia
//----------------------------------------------------------------------------------------------------------------------
typedef UINT MMRESULT;
#define MMSYSERR_NOERROR 0
#define MMSYSERR_ERROR 1
#define MMSYSERR_BADDEVICEID 2
#define JOYERR_NOERROR 0
#define JOYERR_UNPLUGGED 167
#define WAVE_FORMAT_PCM 1
#define WAVE_FORMAT_EXTENSIBLE 0xFFFE
#define WAVE_MAPPER ((UINT)-1)
#define CALLBACK_FUNCTION 0x00030000
#define WOM_OPEN 0x3BB
#define WOM_CLOSE 0x3BC
#define WOM_DONE 0x3BD
#define WHDR_DONE 1
#define WHDR_PREPARED 2
#define WHDR_INQUEUE 16
#define MAXPNAMELEN 32
typedef struct wavehdr_tag { LPSTR lpData; DWORD dwBufferLength; DWORD dwBytesRecorded; DWORD_PTR dwUser; DWORD dwFlags; DWORD dwLoops; struct wavehdr_tag* lpNext; DWORD_PTR reserved; } WAVEHDR;
typedef struct tWAVEFORMATEX { WORD wFormatTag; WORD nChannels; DWORD nSamplesPerSec; DWORD nAvgBytesPerSec; WORD nBlockAlign; WORD wBitsPerSample; WORD cbSize; } WAVEFORMATEX;
typedef struct tagWAVEOUTCAPS { WORD wMid; WORD wPid; UINT vDriverVersion; WCHAR szPname[MAXPNAMELEN]; DWORD dwFormats; WORD wChannels; WORD wReserved1; DWORD dwSupport; } WAVEOUTCAPS, WAVEOUTCAPSW;
WIN32COMPAT_API UINT waveOutGetNumDevs();
WIN32COMPAT_API MMRESULT waveOutGetDevCaps(UINT_PTR deviceID, WAVEOUTCAPS* capabilities, UINT size);
WIN32COMPAT_API MMRESULT waveOutOpen(HWAVEOUT* device, UINT deviceID, const WAVEFORMATEX* format, DWORD_PTR callback, DWORD_PTR instance, DWORD flags);
WIN32COMPAT_API MMRESULT waveOutClose(HWAVEOUT device);
WIN32COMPAT_API MMRESULT waveOutPrepareHeader(HWAVEOUT device, WAVEHDR* header, UINT size);
WIN32COMPAT_API MMRESULT waveOutUnprepareHeader(HWAVEOUT device, WAVEHDR* header, UINT size);
WIN32COMPAT_API MMRESULT waveOutWrite(HWAVEOUT device, WAVEHDR* header, UINT size);
WIN32COMPAT_API MMRESULT waveOutReset(HWAVEOUT device);

// RIFF file support. Only what's needed to read and write wave files is provided.
WIN32COMPAT_DECLARE_HANDLE(HMMIO);
typedef DWORD FOURCC;
#define mmioFOURCC(a, b, c, d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))
#define MMIO_CREATERIFF 0x20
#define MMIO_FINDCHUNK 0x10
#define MMIO_FINDRIFF 0x20
#define MMIOERR_CHUNKNOTFOUND 265
typedef struct _MMCKINFO { FOURCC ckid; DWORD cksize; FOURCC fccType; DWORD dwDataOffset; DWORD dwFlags; } MMCKINFO;
WIN32COMPAT_API HMMIO Win32CompatMmioOpenHandle(HANDLE file); // Takes ownership of the file handle
WIN32COMPAT_API MMRESULT mmioClose(HMMIO file, UINT flags);
WIN32COMPAT_API LONG mmioRead(HMMIO file, char* buffer, LONG byteCount);
WIN32COMPAT_API LONG mmioWrite(HMMIO file, const char* buffer, LONG byteCount);
WIN32COMPAT_API MMRESULT mmioDescend(HMMIO file, MMCKINFO* chunk, const MMCKINFO* parent, UINT flags);
WIN32COMPAT_API MMRESULT mmioAscend(HMMIO file, MMCKINFO* chunk, UINT flags);
WIN32COMPAT_API MMRESULT mmioCreateChunk(HMMIO file, MMCKINFO* chunk, UINT flags);

#define JOY_RETURNX 0x1
#define JOY_RETURNY 0x2
#define JOY_RETURNZ 0x4
#define JOY_RETURNR 0x8
#define JOY_RETURNU 0x10
#define JOY_RETURNV 0x20
#define JOY_RETURNPOV 0x40
#define JOY_RETURNBUTTONS 0x80
#define JOY_RETURNPOVCTS 0x200
#define JOY_RETURNALL 0xFF
#define JOY_POVCENTERED ((WORD)-1)
#define JOYCAPS_HASZ 1
#define JOYCAPS_HASR 2
#define JOYCAPS_HASU 4
#define JOYCAPS_HASV 8
#define JOYCAPS_HASPOV 16
typedef struct tagJOYINFOEX { DWORD dwSize; DWORD dwFlags; DWORD dwXpos; DWORD dwYpos; DWORD dwZpos; DWORD dwRpos; DWORD dwUpos; DWORD dwVpos; DWORD dwButtons; DWORD dwButtonNumber; DWORD dwPOV; DWORD dwReserved1; DWORD dwReserved2; } JOYINFOEX;
typedef struct tagJOYCAPS { WORD wMid; WORD wPid; WCHAR szPname[MAXPNAMELEN]; UINT wXmin; UINT wXmax; UINT wYmin; UINT wYmax; UINT wZmin; UINT wZmax; UINT wNumButtons; UINT wPeriodMin; UINT wPeriodMax; UINT wRmin; UINT wRmax; UINT wUmin; UINT wUmax; UINT wVmin; UINT wVmax; UINT wCaps; UINT wMaxAxes; UINT wNumAxes; UINT wMaxButtons; } JOYCAPS;
WIN32COMPAT_API UINT joyGetNumDevs();
WIN32COMPAT_API MMRESULT joyGetDevCaps(UINT_PTR joystickID, JOYCAPS* capabilities, UINT size);
WIN32COMPAT_API MMRESULT joyGetPosEx(UINT joystickID, JOYINFOEX* info);

//----------------------------------------------------------------------------------------------------------------------
// Common dialogs and shell
//----------------------------------------------------------------------------------------------------------------------
#define OFN_HIDEREADONLY 0x4
#define OFN_NOCHANGEDIR 0x8
#define OFN_OVERWRITEPROMPT 0x2
#define OFN_PATHMUSTEXIST 0x800
#define OFN_FILEMUSTEXIST 0x1000
#define OFN_DONTADDTORECENT 0x02000000
typedef struct tagOFN { DWORD lStructSize; HWND hwndOwner; HINSTANCE hInstance; LPCWSTR lpstrFilter; LPWSTR lpstrCustomFilter; DWORD nMaxCustFilter; DWORD nFilterIndex; LPWSTR lpstrFile; DWORD nMaxFile; LPWSTR lpstrFileTitle; DWORD nMaxFileTitle; LPCWSTR lpstrInitialDir; LPCWSTR lpstrTitle; DWORD Flags; WORD nFileOffset; WORD nFileExtension; LPCWSTR lpstrDefExt; LPARAM lCustData; void* lpfnHook; LPCWSTR lpTemplateName; } OPENFILENAME;
WIN32COMPAT_API BOOL GetOpenFileName(OPENFILENAME* params);
WIN32COMPAT_API BOOL GetSaveFileName(OPENFILENAME* params);
inline DWORD CommDlgExtendedError() { return 0; }
WIN32COMPAT_API HINSTANCE ShellExecute(HWND hwnd, LPCWSTR operation, LPCWSTR file, LPCWSTR parameters, LPCWSTR directory, int showCommand);

// COM isn't used on macOS
#define COINIT_APARTMENTTHREADED 2
inline HRESULT CoInitializeEx(LPVOID, DWORD) { return S_OK; }
inline void CoUninitialize() { }

#endif
