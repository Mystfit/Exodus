// Win32 compatibility layer - dialogs
#include "User.h"
#include <algorithm>

//----------------------------------------------------------------------------------------------------------------------
// Dialogs
//----------------------------------------------------------------------------------------------------------------------
static const wchar_t* dialogClassName = L"#32770";

static LRESULT CALLBACK DialogWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	Window* window = GetWindowObject(hwnd);
	DialogState* dialog = (window != nullptr)? window->dialog: nullptr;
	if ((dialog == nullptr) || (dialog->procedure == nullptr)) return DefWindowProc(hwnd, message, wParam, lParam);
	SetWindowLongPtr(hwnd, DWLP_MSGRESULT, 0);
	INT_PTR handled = dialog->procedure(hwnd, message, wParam, lParam);
	if (GetWindowObject(hwnd) == nullptr) return 0;
	if (handled != 0)
	{
		// These messages return their result directly from the dialog procedure
		bool directResult = ((message >= WM_CTLCOLORMSGBOX) && (message <= WM_CTLCOLORSTATIC)) || (message == WM_INITDIALOG);
		return directResult? (LRESULT)handled: dialog->messageResult;
	}
	switch (message)
	{
	case WM_ERASEBKGND:
	{
		RECT rect;
		GetClientRect(hwnd, &rect);
		HBRUSH brush = (HBRUSH)SendMessage(hwnd, WM_CTLCOLORDLG, wParam, (LPARAM)hwnd);
		FillRect((HDC)wParam, &rect, brush);
		return 1;
	}
	case WM_CLOSE:
		if ((window->style & WS_CHILD) == 0) PostMessage(hwnd, WM_COMMAND, IDCANCEL, (LPARAM)GetDlgItem(hwnd, IDCANCEL));
		return 0;
	case WM_GETFONT:
		return (LRESULT)dialog->font;
	case WM_SETFONT:
		dialog->font = (HFONT)wParam;
		return 0;
	case WM_ACTIVATE:
		if (LOWORD(wParam) == WA_INACTIVE) dialog->savedFocus = GetFocus();
		else if ((GetWindowObject(dialog->savedFocus) != nullptr) && IsChild(hwnd, dialog->savedFocus)) SetFocus(dialog->savedFocus);
		return 0;
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

static int ScaleDialogX(int value) { return MulDiv(value, 6, 4); }
static int ScaleDialogY(int value) { return MulDiv(value, 13, 8); }

static HWND CreateDialogWindow(HINSTANCE instance, LPCWSTR templateName, HWND parent, DLGPROC dialogProc, LPARAM initParam)
{
	InitializeWindowSystem();
	const Win32ResourceTable* resources = FindModuleResources(instance);
	const Win32DialogResource* resource = nullptr;
	for (unsigned int i = 0; (resources != nullptr) && (i < resources->dialogCount); ++i)
	{
		if (resources->dialogs[i].id == (int)(ULONG_PTR)templateName) resource = &resources->dialogs[i];
	}
	if (resource == nullptr) return nullptr;

	// This has no effect if the class is already registered
	WNDCLASSEX dialogClass = {};
	dialogClass.cbSize = sizeof(dialogClass);
	dialogClass.style = CS_DBLCLKS | CS_GLOBALCLASS;
	dialogClass.lpfnWndProc = DialogWindowProc;
	dialogClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
	dialogClass.lpszClassName = dialogClassName;
	RegisterClassEx(&dialogClass);

	RECT rect = {0, 0, ScaleDialogX(resource->width), ScaleDialogY(resource->height)};
	DWORD exStyle = resource->exStyle | (((resource->style & DS_MODALFRAME) != 0)? WS_EX_DLGMODALFRAME: 0);
	AdjustWindowRectEx(&rect, resource->style, FALSE, exStyle);
	int width = rect.right - rect.left;
	int height = rect.bottom - rect.top;
	int x = ScaleDialogX(resource->x);
	int y = ScaleDialogY(resource->y);
	if ((resource->style & WS_CHILD) == 0)
	{
		// Center the dialog over its owner, or on the screen if it doesn't have one.
		RECT ownerRect;
		HWND owner = (parent != nullptr)? GetAncestor(parent, GA_ROOT): nullptr;
		if ((owner == nullptr) || !IsWindowVisible(owner) || !GetWindowRect(owner, &ownerRect)) GetWindowRect(GetDesktopWindow(), &ownerRect);
		x = ownerRect.left + (((ownerRect.right - ownerRect.left) - width) / 2);
		y = ownerRect.top + (((ownerRect.bottom - ownerRect.top) - height) / 3);
	}
	HWND hwnd = CreateWindowEx(exStyle, dialogClassName, resource->caption, resource->style & ~WS_VISIBLE, x, y, width, height, parent, nullptr, instance, nullptr);
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return nullptr;
	{
		WindowStateLock lock;
		window->dialog = new DialogState();
		window->dialog->procedure = dialogProc;
	}

	LOGFONT logFont;
	GetObject(GetDefaultGuiFont(), sizeof(logFont), &logFont);
	logFont.lfHeight = -MulDiv(resource->fontPointSize, 96, 72);
	window->dialog->createdFont = CreateFontIndirect(&logFont);
	window->dialog->font = window->dialog->createdFont;
	SendMessage(hwnd, WM_SETFONT, (WPARAM)window->dialog->font, FALSE);
	for (unsigned int i = 0; i < resource->itemCount; ++i)
	{
		const Win32DialogItemResource& item = resource->items[i];
		HWND control = CreateWindowEx(item.exStyle, item.className, item.text, item.style, ScaleDialogX(item.x), ScaleDialogY(item.y), ScaleDialogX(item.width), ScaleDialogY(item.height), hwnd, (HMENU)(LONG_PTR)item.id, instance, nullptr);
		if (control != nullptr) SendMessage(control, WM_SETFONT, (WPARAM)window->dialog->font, FALSE);
	}
	bool setDefaultFocus = (SendMessage(hwnd, WM_INITDIALOG, 0, initParam) != 0);
	if (GetWindowObject(hwnd) == nullptr) return nullptr;
	if (setDefaultFocus && ((window->style & WS_CHILD) == 0))
	{
		for (Window* child : window->children)
		{
			if (((child->style & (WS_TABSTOP | WS_VISIBLE)) != (WS_TABSTOP | WS_VISIBLE)) || ((child->style & WS_DISABLED) != 0)) continue;
			window->dialog->savedFocus = child->Handle();
			break;
		}
	}
	if ((resource->style & WS_VISIBLE) != 0) ShowWindow(hwnd, SW_SHOW);
	return hwnd;
}

HWND CreateDialogParam(HINSTANCE instance, LPCWSTR templateName, HWND parent, DLGPROC dialogProc, LPARAM initParam)
{
	WIN32COMPAT_MARSHAL(CreateDialogParam(instance, templateName, parent, dialogProc, initParam));
	return CreateDialogWindow(instance, templateName, parent, dialogProc, initParam);
}

INT_PTR DialogBoxParam(HINSTANCE instance, LPCWSTR templateName, HWND parent, DLGPROC dialogProc, LPARAM initParam)
{
	WIN32COMPAT_MARSHAL(DialogBoxParam(instance, templateName, parent, dialogProc, initParam));
	HWND owner = (parent != nullptr)? GetAncestor(parent, GA_ROOT): nullptr;
	HWND hwnd = CreateDialogWindow(instance, templateName, owner, dialogProc, initParam);
	if (hwnd == nullptr) return -1;
	bool ownerWasEnabled = (owner != nullptr) && !EnableWindow(owner, FALSE);
	WindowReleaseGuard guard; // The state of the dialog is needed after its window is destroyed
	Window* window = GetWindowObject(hwnd);
	if (!window->dialog->ended) ShowWindow(hwnd, SW_SHOW);
	INT_PTR result = 0;
	while ((GetWindowObject(hwnd) != nullptr) && !window->dialog->ended)
	{
		MSG message;
		if (GetMessage(&message, nullptr, 0, 0) == 0)
		{
			PostQuitMessage((int)message.wParam);
			break;
		}
		if (!IsDialogMessage(hwnd, &message))
		{
			TranslateMessage(&message);
			DispatchMessage(&message);
		}
	}

	// The owner needs to be enabled before the dialog is destroyed, so that it's able to be activated.
	if (ownerWasEnabled) EnableWindow(owner, TRUE);
	if (GetWindowObject(hwnd) != nullptr)
	{
		result = window->dialog->result;
		DestroyWindow(hwnd);
	}
	return result;
}

// Dialog templates in memory aren't supported, as Exodus only uses dialogs which are defined in resources.
INT_PTR DialogBoxIndirectParam(HINSTANCE, LPCDLGTEMPLATE, HWND, DLGPROC, LPARAM) { return -1; }

BOOL EndDialog(HWND hwnd, INT_PTR result)
{
	WIN32COMPAT_MARSHAL(EndDialog(hwnd, result));
	Window* window = GetWindowObject(hwnd);
	if ((window == nullptr) || (window->dialog == nullptr)) return FALSE;
	window->dialog->ended = true;
	window->dialog->result = result;
	PlatformWakeMainThread();
	return TRUE;
}

static HWND FindNextTabStop(Window* dialog, HWND current, bool reverse)
{
	std::vector<HWND> windows;
	CollectChildren(dialog, windows);
	std::vector<HWND> tabStops;
	for (HWND hwnd : windows)
	{
		Window* window = GetWindowObject(hwnd);
		bool enabled = true;
		for (Window* entry = window; enabled && (entry != nullptr); entry = entry->parent) enabled = ((entry->style & WS_DISABLED) == 0);
		if (enabled && IsVisibleOnScreen(window) && ((window->style & WS_TABSTOP) != 0)) tabStops.push_back(hwnd);
	}
	if (tabStops.empty()) return nullptr;
	auto position = std::find(tabStops.begin(), tabStops.end(), current);
	if (position == tabStops.end()) return reverse? tabStops.back(): tabStops.front();
	size_t index = (size_t)(position - tabStops.begin());
	return tabStops[(index + (reverse? (tabStops.size() - 1): 1)) % tabStops.size()];
}

BOOL IsDialogMessage(HWND hwnd, MSG* message)
{
	Window* window = GetWindowObject(hwnd);
	if ((window == nullptr) || ((message->hwnd != hwnd) && !IsChild(hwnd, message->hwnd))) return FALSE;
	if (message->message == WM_KEYDOWN)
	{
		LRESULT dialogCode = SendMessage(message->hwnd, WM_GETDLGCODE, message->wParam, (LPARAM)message);
		switch (message->wParam)
		{
		case VK_TAB:
		{
			if ((dialogCode & (DLGC_WANTTAB | DLGC_WANTALLKEYS)) != 0) break;
			HWND target = FindNextTabStop(window, message->hwnd, GetKeyState(VK_SHIFT) < 0);
			if (target == nullptr) break;
			SetFocus(target);
			SendMessage(target, EM_SETSEL, 0, -1);
			return TRUE;
		}
		case VK_RETURN:
		case VK_ESCAPE:
		{
			if ((dialogCode & DLGC_WANTALLKEYS) != 0) break;
			int commandID = IDCANCEL;
			HWND button = GetDlgItem(hwnd, IDCANCEL);
			if (message->wParam == VK_RETURN)
			{
				// Activate the focused button if there is one, otherwise the default button.
				button = ((SendMessage(message->hwnd, WM_GETDLGCODE, 0, 0) & (DLGC_BUTTON | DLGC_DEFPUSHBUTTON)) != 0)? message->hwnd: nullptr;
				std::vector<HWND> children;
				CollectChildren(window, children);
				for (HWND child : children)
				{
					if ((button == nullptr) && ((SendMessage(child, WM_GETDLGCODE, 0, 0) & DLGC_DEFPUSHBUTTON) != 0)) button = child;
				}
				commandID = (button != nullptr)? GetDlgCtrlID(button): IDOK;
			}
			if ((button != nullptr) && !IsWindowEnabled(button)) return TRUE;
			SendMessage((button != nullptr)? GetParent(button): hwnd, WM_COMMAND, MAKEWPARAM(commandID, BN_CLICKED), (LPARAM)button);
			return TRUE;
		}
		}
	}
	TranslateMessage(message);
	DispatchMessage(message);
	return TRUE;
}

BOOL MapDialogRect(HWND, RECT* rect)
{
	*rect = RECT{ScaleDialogX(rect->left), ScaleDialogY(rect->top), ScaleDialogX(rect->right), ScaleDialogY(rect->bottom)};
	return TRUE;
}

HWND GetDlgItem(HWND hwnd, int controlID)
{
	WIN32COMPAT_MARSHAL(GetDlgItem(hwnd, controlID));
	Window* window = GetWindowObject(hwnd);
	if (window == nullptr) return nullptr;
	for (Window* child : window->children)
	{
		if ((int)child->id == controlID) return child->Handle();
	}
	return nullptr;
}

int GetDlgCtrlID(HWND hwnd) { WindowStateLock lock; Window* window = GetWindowObject(hwnd); return (window != nullptr)? (int)window->id: 0; }
BOOL SetDlgItemText(HWND hwnd, int controlID, LPCWSTR text) { return SetWindowText(GetDlgItem(hwnd, controlID), text); }
UINT GetDlgItemText(HWND hwnd, int controlID, LPWSTR text, int maxCount) { return (UINT)GetWindowText(GetDlgItem(hwnd, controlID), text, maxCount); }
LRESULT SendDlgItemMessage(HWND hwnd, int controlID, UINT message, WPARAM wParam, LPARAM lParam) { return SendMessage(GetDlgItem(hwnd, controlID), message, wParam, lParam); }
BOOL CheckDlgButton(HWND hwnd, int controlID, UINT check) { SendDlgItemMessage(hwnd, controlID, BM_SETCHECK, check, 0); return TRUE; }
UINT IsDlgButtonChecked(HWND hwnd, int controlID) { return (UINT)SendDlgItemMessage(hwnd, controlID, BM_GETCHECK, 0, 0); }

BOOL CheckRadioButton(HWND hwnd, int firstControlID, int lastControlID, int checkControlID)
{
	for (int id = firstControlID; id <= lastControlID; ++id) CheckDlgButton(hwnd, id, (id == checkControlID)? BST_CHECKED: BST_UNCHECKED);
	return TRUE;
}

int MessageBox(HWND, LPCWSTR text, LPCWSTR caption, UINT type)
{
	WIN32COMPAT_MARSHAL(MessageBox(nullptr, text, caption, type));
	InitializeWindowSystem();
	return PlatformShowMessageBox((text != nullptr)? text: L"", (caption != nullptr)? caption: L"", type);
}
