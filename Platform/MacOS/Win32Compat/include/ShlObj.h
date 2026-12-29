// Win32 compatibility layer for macOS - shell folder selection
#ifndef __WIN32COMPAT_SHLOBJ_H__
#define __WIN32COMPAT_SHLOBJ_H__
#include "windows.h"
#define BFFM_INITIALIZED 1
#define BFFM_SELCHANGED 2
#define BFFM_SETSELECTION (WM_USER+103)
#define BIF_USENEWUI 0x50
struct ITEMIDLIST;
typedef ITEMIDLIST* LPITEMIDLIST;
typedef int (CALLBACK* BFFCALLBACK)(HWND, UINT, LPARAM, LPARAM);
// On macOS, lParam must be a pointer to a null-terminated path for the initially selected folder, or null.
typedef struct _browseinfo { HWND hwndOwner; LPITEMIDLIST pidlRoot; LPWSTR pszDisplayName; LPCWSTR lpszTitle; UINT ulFlags; BFFCALLBACK lpfn; LPARAM lParam; int iImage; } BROWSEINFO;
WIN32COMPAT_API LPITEMIDLIST SHBrowseForFolder(BROWSEINFO* info);
WIN32COMPAT_API BOOL SHGetPathFromIDList(LPITEMIDLIST list, LPWSTR path);
inline void CoTaskMemFree(LPVOID memory) { free(memory); }
#endif
