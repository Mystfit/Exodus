// Win32 compatibility layer for macOS - common controls
#ifndef __WIN32COMPAT_COMMCTRL_H__
#define __WIN32COMPAT_COMMCTRL_H__
#include "windows.h"

#define ICC_BAR_CLASSES 0x4
#define ICC_TAB_CLASSES 0x8
#define ICC_PROGRESS_CLASS 0x20
#define ICC_LISTVIEW_CLASSES 0x1
#define ICC_STANDARD_CLASSES 0x4000
#define ICC_LINK_CLASS 0x8000
#define ICC_WIN95_CLASSES 0xFF
typedef struct tagINITCOMMONCONTROLSEX { DWORD dwSize; DWORD dwICC; } INITCOMMONCONTROLSEX;
WIN32COMPAT_API BOOL InitCommonControlsEx(const INITCOMMONCONTROLSEX* params);

#define WC_BUTTON L"Button"
#define WC_STATIC L"Static"
#define WC_EDIT L"Edit"
#define WC_LISTBOX L"ListBox"
#define WC_COMBOBOX L"ComboBox"
#define WC_HEADER L"SysHeader32"
#define WC_LINK L"SysLink"
#define WC_TABCONTROL L"SysTabControl32"
#define TOOLTIPS_CLASS L"tooltips_class32"
#define STATUSCLASSNAME L"msctls_statusbar32"
#define PROGRESS_CLASS L"msctls_progress32"

#define NM_FIRST (0U-0U)
#define NM_CLICK (NM_FIRST-2)
#define NM_DBLCLK (NM_FIRST-3)
#define NM_RETURN (NM_FIRST-4)
#define NM_RELEASEDCAPTURE (NM_FIRST-16)

// Window subclassing
WIN32COMPAT_API BOOL SetWindowSubclass(HWND hwnd, SUBCLASSPROC callback, UINT_PTR subclassID, DWORD_PTR refData);
WIN32COMPAT_API BOOL GetWindowSubclass(HWND hwnd, SUBCLASSPROC callback, UINT_PTR subclassID, DWORD_PTR* refData);
WIN32COMPAT_API BOOL RemoveWindowSubclass(HWND hwnd, SUBCLASSPROC callback, UINT_PTR subclassID);
WIN32COMPAT_API LRESULT DefSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

// Header control
#define HDS_BUTTONS 0x2
#define HDS_HOTTRACK 0x4
#define HDS_DRAGDROP 0x40
#define HDS_FULLDRAG 0x80
#define HDI_WIDTH 0x1
#define HDI_HEIGHT HDI_WIDTH
#define HDI_TEXT 0x2
#define HDI_FORMAT 0x4
#define HDI_LPARAM 0x8
#define HDI_ORDER 0x80
#define HDF_LEFT 0
#define HDF_STRING 0x4000
#define HDM_FIRST 0x1200
#define HDM_GETITEMCOUNT (HDM_FIRST+0)
#define HDM_DELETEITEM (HDM_FIRST+2)
#define HDM_LAYOUT (HDM_FIRST+5)
#define HDM_INSERTITEM (HDM_FIRST+10)
#define HDM_GETITEM (HDM_FIRST+11)
#define HDM_SETITEM (HDM_FIRST+12)
#define HDN_FIRST (0U-300U)
#define HDN_ITEMCHANGING (HDN_FIRST-20)
#define HDN_ITEMCHANGED (HDN_FIRST-21)
#define HDN_ITEMCLICK (HDN_FIRST-22)
#define HDN_ENDTRACK (HDN_FIRST-27)
#define HDN_BEGINDRAG (HDN_FIRST-10)
#define HDN_ENDDRAG (HDN_FIRST-11)
typedef struct _HD_ITEM { UINT mask; int cxy; LPWSTR pszText; HBITMAP hbm; int cchTextMax; int fmt; LPARAM lParam; int iImage; int iOrder; UINT type; void* pvFilter; } HDITEM;
typedef struct _HD_LAYOUT { RECT* prc; WINDOWPOS* pwpos; } HDLAYOUT;
typedef struct tagNMHEADER { NMHDR hdr; int iItem; int iButton; HDITEM* pitem; } NMHEADER, *LPNMHEADER;

// Tab control
#define TCIF_TEXT 0x1
#define TCIF_IMAGE 0x2
#define TCIF_PARAM 0x8
#define TCHT_NOWHERE 1
#define TCHT_ONITEM 6
#define TCM_FIRST 0x1300
#define TCM_GETITEMCOUNT (TCM_FIRST+4)
#define TCM_DELETEITEM (TCM_FIRST+8)
#define TCM_DELETEALLITEMS (TCM_FIRST+9)
#define TCM_GETITEMRECT (TCM_FIRST+10)
#define TCM_GETCURSEL (TCM_FIRST+11)
#define TCM_SETCURSEL (TCM_FIRST+12)
#define TCM_HITTEST (TCM_FIRST+13)
#define TCM_ADJUSTRECT (TCM_FIRST+40)
#define TCM_GETITEM (TCM_FIRST+60)
#define TCM_SETITEM (TCM_FIRST+61)
#define TCM_INSERTITEM (TCM_FIRST+62)
#define TCN_FIRST (0U-550U)
#define TCN_SELCHANGE (TCN_FIRST-1)
#define TCN_SELCHANGING (TCN_FIRST-2)
typedef struct tagTCITEM { UINT mask; DWORD dwState; DWORD dwStateMask; LPWSTR pszText; int cchTextMax; int iImage; LPARAM lParam; } TCITEM;
typedef struct tagTCHITTESTINFO { POINT pt; UINT flags; } TCHITTESTINFO;

// Tooltips
#define TTS_ALWAYSTIP 0x1
#define TTS_NOPREFIX 0x2
#define TTS_NOFADE 0x20
#define TTS_BALLOON 0x40
#define TTF_IDISHWND 0x1
#define TTF_SUBCLASS 0x10
#define TTF_TRACK 0x20
#define TTF_ABSOLUTE 0x80
#define TTDT_AUTOMATIC 0
#define TTDT_RESHOW 1
#define TTDT_AUTOPOP 2
#define TTDT_INITIAL 3
#define TTM_SETDELAYTIME (WM_USER+3)
#define TTM_TRACKACTIVATE (WM_USER+17)
#define TTM_TRACKPOSITION (WM_USER+18)
#define TTM_SETMAXTIPWIDTH (WM_USER+24)
#define TTM_GETBUBBLESIZE (WM_USER+30)
#define TTM_ADDTOOL (WM_USER+50)
#define TTM_DELTOOL (WM_USER+51)
#define TTM_UPDATETIPTEXT (WM_USER+57)
typedef struct tagTOOLINFO { UINT cbSize; UINT uFlags; HWND hwnd; UINT_PTR uId; RECT rect; HINSTANCE hinst; LPWSTR lpszText; LPARAM lParam; void* lpReserved; } TOOLINFO;

// Status bar
#define SBARS_SIZEGRIP 0x100
#define SB_SETPARTS (WM_USER+4)
#define SB_SETTEXT (WM_USER+11)

// Progress bar
#define PBS_SMOOTH 1
#define PBS_MARQUEE 8
#define PBM_SETRANGE (WM_USER+1)
#define PBM_SETPOS (WM_USER+2)
#define PBM_SETRANGE32 (WM_USER+6)
#define PBM_SETMARQUEE (WM_USER+10)

// Link control
#define MAX_LINKID_TEXT 48
#define L_MAX_URL_LENGTH 2084
#define LM_GETIDEALHEIGHT (WM_USER+0x301)
typedef struct tagLITEM { UINT mask; int iLink; UINT state; UINT stateMask; WCHAR szID[MAX_LINKID_TEXT]; WCHAR szUrl[L_MAX_URL_LENGTH]; } LITEM;
typedef struct tagNMLINK { NMHDR hdr; LITEM item; } NMLINK, *PNMLINK;

// Tree view (Only used to adjust the folder selection dialog on Windows)
typedef struct _TREEITEM* HTREEITEM;
#define TVM_GETNEXTITEM 0x110A
#define TVM_ENSUREVISIBLE 0x1114
#define TVGN_CARET 9

// Visual styles
#define BP_CHECKBOX 3
#define CBS_UNCHECKEDNORMAL 1
#define CBS_CHECKEDNORMAL 5
WIN32COMPAT_API HTHEME OpenThemeData(HWND hwnd, LPCWSTR classList);
WIN32COMPAT_API HRESULT CloseThemeData(HTHEME theme);
WIN32COMPAT_API HRESULT DrawThemeBackground(HTHEME theme, HDC hdc, int partID, int stateID, const RECT* rect, const RECT* clipRect);

#endif
