// Win32 compatibility layer - standard and common controls.
//
// These implement the parts of each control which are used by Exodus. All the controls are drawn here, so that existing code
// which overrides or combines the drawing of a control continues to work.
#include "User.h"
#include <algorithm>
#include <cmath>

//----------------------------------------------------------------------------------------------------------------------
// Shared functions
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct ControlState
{
	virtual ~ControlState() { }
	HFONT font = nullptr;
	HWND notifyTarget = nullptr; // The parent window given when the control was created
};

const COLORREF borderColor = RGB(173, 173, 173);
const COLORREF accentColor = RGB(0, 110, 215);
}

template<class T> static T* GetState(HWND hwnd)
{
	Window* window = GetWindowObject(hwnd);
	return (window != nullptr)? (T*)(ControlState*)window->controlData: nullptr;
}

// Handles the messages which are the same for every control. Returns true if the message was handled.
template<class T> static bool HandleCommonMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result)
{
	Window* window = GetWindowObject(hwnd);
	T* state = GetState<T>(hwnd);
	result = 0;
	if (message == WM_NCCREATE)
	{
		state = new T();
		state->notifyTarget = ((const CREATESTRUCT*)lParam)->hwndParent;
		window->controlData = (ControlState*)state;
		result = TRUE;
		return true;
	}
	if (state == nullptr)
	{
		result = DefWindowProc(hwnd, message, wParam, lParam);
		return true;
	}
	switch (message)
	{
	case WM_NCDESTROY:
		window->controlData = nullptr;
		delete (ControlState*)state;
		return true;
	case WM_SETFONT:
		state->font = (HFONT)wParam;
		InvalidateRect(hwnd, nullptr, TRUE);
		return true;
	case WM_GETFONT:
		result = (LRESULT)state->font;
		return true;
	case WM_ERASEBKGND:
		// Controls draw their background when they're painted
		result = 1;
		return true;
	case WM_SETTEXT:
		result = DefWindowProc(hwnd, message, wParam, lParam);
		InvalidateRect(hwnd, nullptr, TRUE);
		return true;
	}
	return false;
}

static HWND GetNotifyTarget(HWND hwnd)
{
	Window* window = GetWindowObject(hwnd);
	return (window->parent != nullptr)? window->parent->Handle(): ((ControlState*)window->controlData)->notifyTarget;
}

static void SendCommand(HWND hwnd, int code)
{
	if (GetWindowObject(hwnd) != nullptr) SendMessage(GetNotifyTarget(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), code), (LPARAM)hwnd);
}

static LRESULT SendNotify(HWND hwnd, NMHDR& header, UINT code)
{
	header.hwndFrom = hwnd;
	header.idFrom = (UINT_PTR)GetDlgCtrlID(hwnd);
	header.code = code;
	return SendMessage(GetNotifyTarget(hwnd), WM_NOTIFY, header.idFrom, (LPARAM)&header);
}

static LRESULT SendNotify(HWND hwnd, UINT code)
{
	NMHDR header;
	return SendNotify(hwnd, header, code);
}

// Fills the background of a control using the brush provided by the parent window
static void FillControlBackground(HWND hwnd, HDC hdc, const RECT& rect, UINT message)
{
	HWND target = GetNotifyTarget(hwnd);
	HBRUSH brush = (HBRUSH)SendMessage(target, message, (WPARAM)hdc, (LPARAM)hwnd);
	if (brush == nullptr) brush = (HBRUSH)DefWindowProc(target, message, (WPARAM)hdc, (LPARAM)hwnd);
	if (brush == nullptr) brush = GetSysColorBrush((message == WM_CTLCOLORSTATIC)? COLOR_3DFACE: COLOR_WINDOW);
	const DeviceContext* dc = (const DeviceContext*)hdc;
	if (((const BrushObject*)(GdiObject*)brush)->null && (dc->window == hwnd))
	{
		ClearSurface(*dc->surface, RECT{rect.left + dc->originX, rect.top + dc->originY, rect.right + dc->originX, rect.bottom + dc->originY});
		return;
	}
	FillRect(hdc, &rect, brush);
}

template<class F> static void PaintControl(HWND hwnd, F draw)
{
	PAINTSTRUCT paint;
	HDC hdc = BeginPaint(hwnd, &paint);
	RECT rect;
	GetClientRect(hwnd, &rect);
	draw(hdc, rect);
	EndPaint(hwnd, &paint);
}

static SIZE MeasureText(HFONT font, const std::wstring& text)
{
	HDC hdc = CreateCompatibleDC(nullptr);
	SelectObject(hdc, (font != nullptr)? font: GetDefaultGuiFont());
	SIZE size = {};
	GetTextExtentPoint32(hdc, text.c_str(), (int)text.size(), &size);
	DeleteDC(hdc);
	return size;
}

static int GetFontHeight(HFONT font) { return MeasureText(font, L"Ag").cy; }
static POINT GetMessagePoint(LPARAM lParam) { return POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; }

//----------------------------------------------------------------------------------------------------------------------
// Scroll bars
//----------------------------------------------------------------------------------------------------------------------
static LRESULT CALLBACK ScrollBarProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<ControlState>(hwnd, message, wParam, lParam, result)) return result;
	Window* window = GetWindowObject(hwnd);
	bool vertical = ((window->style & SBS_VERT) != 0);
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect) { DrawScrollBar(hdc, rect, vertical, window->scroll[0], IsWindowEnabled(hwnd)); });
		return 0;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	{
		RECT rect;
		GetWindowRect(hwnd, &rect);
		POINT point = GetMessagePoint(lParam);
		ClientToScreen(hwnd, &point);
		TrackScrollBar(window, GetNotifyTarget(hwnd), hwnd, rect, vertical, window->scroll[0], point, [=] { InvalidateRect(hwnd, nullptr, TRUE); });
		return 0;
	}
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Buttons
//----------------------------------------------------------------------------------------------------------------------
namespace { struct ButtonState :ControlState { int check = BST_UNCHECKED; bool pushed = false; bool focused = false; HANDLE image = nullptr; }; }

static void DrawCheckBox(HDC hdc, const RECT& rect, int check, bool radio, bool enabled, bool pushed)
{
	DrawingContext context(hdc, nullptr);
	COLORREF frameColor = enabled? RGB(110, 110, 110): RGB(190, 190, 190);
	COLORREF markColor = enabled? RGB(30, 30, 30): RGB(160, 160, 160);
	COLORREF fillColor = pushed? RGB(215, 225, 235): (enabled? RGB(255, 255, 255): RGB(246, 246, 246));
	if (radio)
	{
		HGDIOBJ previousPen = SelectObject(hdc, CreatePen(PS_SOLID, 1, frameColor));
		HGDIOBJ previousBrush = SelectObject(hdc, CreateSolidBrush(fillColor));
		RoundRect(hdc, rect.left, rect.top, rect.right, rect.bottom, rect.right - rect.left, rect.bottom - rect.top);
		DeleteObject(SelectObject(hdc, previousBrush));
		if (check == BST_CHECKED)
		{
			previousBrush = SelectObject(hdc, CreateSolidBrush(markColor));
			RoundRect(hdc, rect.left + 4, rect.top + 4, rect.right - 4, rect.bottom - 4, rect.right - rect.left - 8, rect.bottom - rect.top - 8);
			DeleteObject(SelectObject(hdc, previousBrush));
		}
		DeleteObject(SelectObject(hdc, previousPen));
		return;
	}
	context.Fill(rect, fillColor);
	context.Frame(rect, frameColor);
	if (check == BST_CHECKED)
	{
		int size = rect.right - rect.left;
		int startX = rect.left + ((size * 3) / 13);
		int middleX = rect.left + ((size * 5) / 13);
		int endX = rect.left + ((size * 10) / 13);
		int middleY = rect.top + ((size * 9) / 13);
		for (int i = 0; i < 2; ++i)
		{
			context.Line(startX, (middleY - (middleX - startX)) - i, middleX, middleY - i, markColor);
			context.Line(middleX, middleY - i, endX, (middleY - (endX - middleX)) - i, markColor);
		}
	}
	else if (check == BST_INDETERMINATE)
	{
		context.Fill(RECT{rect.left + 3, rect.top + 3, rect.right - 3, rect.bottom - 3}, markColor);
	}
}

static bool IsCheckButton(DWORD type) { return (type >= BS_CHECKBOX) && (type <= BS_AUTORADIOBUTTON) && (type != BS_GROUPBOX); }
static bool IsRadioButton(DWORD type) { return (type == BS_RADIOBUTTON) || (type == BS_AUTORADIOBUTTON); }

static void DrawButton(HWND hwnd, ButtonState* state, HDC hdc, RECT rect)
{
	Window* window = GetWindowObject(hwnd);
	DWORD type = window->style & BS_TYPEMASK;
	bool enabled = IsWindowEnabled(hwnd);
	DrawingContext context(hdc, state->font);
	COLORREF textColor = GetSysColor(enabled? COLOR_WINDOWTEXT: COLOR_GRAYTEXT);
	if (type == BS_GROUPBOX)
	{
		const DeviceContext* dc = (const DeviceContext*)hdc;
		if (dc->window == hwnd) ClearSurface(*dc->surface, window->client);
		SIZE textSize = MeasureText(state->font, window->text);
		int top = rect.top + (textSize.cy / 2);
		int textStart = rect.left + 8;
		int textEnd = textStart + (window->text.empty()? 0: (textSize.cx + 4));
		const COLORREF frameColor = RGB(205, 205, 205);
		context.Line(rect.left, top, textStart, top, frameColor);
		context.Line(textEnd, top, rect.right, top, frameColor);
		context.Line(rect.left, top, rect.left, rect.bottom, frameColor);
		context.Line(rect.right - 1, top, rect.right - 1, rect.bottom, frameColor);
		context.Line(rect.left, rect.bottom - 1, rect.right, rect.bottom - 1, frameColor);
		SetTextColor(hdc, textColor);
		context.Text(window->text, RECT{textStart + 2, rect.top, rect.right, rect.top + textSize.cy}, DT_SINGLELINE);
		return;
	}
	if (IsCheckButton(type))
	{
		FillControlBackground(hwnd, hdc, rect, WM_CTLCOLORSTATIC);
		SetBkMode(hdc, TRANSPARENT);
		if (!enabled) SetTextColor(hdc, textColor);
		const int boxSize = 13;
		int top = rect.top + (((rect.bottom - rect.top) - boxSize) / 2);
		if ((window->style & BS_VCENTER) == BS_TOP) top = rect.top;
		bool textOnLeft = ((window->style & BS_LEFTTEXT) != 0);
		int left = textOnLeft? (rect.right - boxSize): rect.left;
		DrawCheckBox(hdc, RECT{left, top, left + boxSize, top + boxSize}, state->check, IsRadioButton(type), enabled, state->pushed);
		RECT textRect = rect;
		if (textOnLeft) textRect.right -= boxSize + 4;
		else textRect.left += boxSize + 4;
		if ((window->style & BS_MULTILINE) != 0)
		{
			RECT measureRect = textRect;
			DrawText(hdc, window->text.c_str(), (int)window->text.size(), &measureRect, DT_WORDBREAK | DT_CALCRECT);
			textRect.top += (int)((textRect.bottom - textRect.top) - (measureRect.bottom - measureRect.top)) / 2;
			context.Text(window->text, textRect, DT_WORDBREAK);
		}
		else
		{
			context.Text(window->text, textRect, DT_SINGLELINE | DT_VCENTER);
		}
		return;
	}

	bool defaultButton = (type == BS_DEFPUSHBUTTON);
	context.Fill(rect, state->pushed? RGB(204, 228, 247): (enabled? RGB(250, 250, 250): RGB(238, 238, 238)));
	context.Frame(rect, (state->focused || defaultButton || state->pushed)? accentColor: (enabled? borderColor: RGB(210, 210, 210)));
	if (((window->style & (BS_ICON | BS_BITMAP)) != 0) && (state->image != nullptr))
	{
		const IconObject* icon = (const IconObject*)(GdiObject*)state->image;
		if ((icon->type == GdiObjectType::Icon) && (icon->image != nullptr))
		{
			int width = std::min({icon->image->width, (int)(rect.right - rect.left) - 2, 16});
			int left = (rect.left + rect.right - width) / 2;
			int top = (rect.top + rect.bottom - width) / 2;
			DrawIconObject(hdc, icon, left, top, width, width, !enabled);
		}
		return;
	}
	SetTextColor(hdc, textColor);
	if ((window->style & BS_MULTILINE) != 0)
	{
		RECT measureRect = rect;
		DrawText(hdc, window->text.c_str(), (int)window->text.size(), &measureRect, DT_WORDBREAK | DT_CALCRECT);
		rect.top += std::max(0, (int)((rect.bottom - rect.top) - (measureRect.bottom - measureRect.top)) / 2);
		context.Text(window->text, rect, DT_WORDBREAK | DT_CENTER);
	}
	else
	{
		context.Text(window->text, rect, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
	}
}

static void ClickButton(HWND hwnd)
{
	Window* window = GetWindowObject(hwnd);
	ButtonState* state = GetState<ButtonState>(hwnd);
	DWORD type = window->style & BS_TYPEMASK;
	if (type == BS_AUTOCHECKBOX) SendMessage(hwnd, BM_SETCHECK, (state->check == BST_CHECKED)? BST_UNCHECKED: BST_CHECKED, 0);
	else if (type == BS_AUTO3STATE) SendMessage(hwnd, BM_SETCHECK, (state->check + 1) % 3, 0);
	else if (type == BS_AUTORADIOBUTTON)
	{
		// Clear the other radio buttons in the same group. A group starts at a control with the group style.
		std::vector<Window*> group;
		bool groupFound = false;
		if (window->parent != nullptr)
		{
			for (Window* sibling : window->parent->children)
			{
				if ((sibling->style & WS_GROUP) != 0)
				{
					if (groupFound) break;
					group.clear();
				}
				group.push_back(sibling);
				groupFound |= (sibling == window);
			}
		}
		for (Window* sibling : group)
		{
			bool isRadioButton = (sibling->windowClass == window->windowClass) && ((sibling->style & BS_TYPEMASK) == BS_AUTORADIOBUTTON);
			if (isRadioButton && (sibling != window)) SendMessage(sibling->Handle(), BM_SETCHECK, BST_UNCHECKED, 0);
		}
		SendMessage(hwnd, BM_SETCHECK, BST_CHECKED, 0);
	}
	SendCommand(hwnd, BN_CLICKED);
}

static LRESULT CALLBACK ButtonProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<ButtonState>(hwnd, message, wParam, lParam, result)) return result;
	Window* window = GetWindowObject(hwnd);
	ButtonState* state = GetState<ButtonState>(hwnd);
	DWORD type = window->style & BS_TYPEMASK;
	auto setPushed = [&](bool pushed)
	{
		if (state->pushed == pushed) return;
		state->pushed = pushed;
		InvalidateRect(hwnd, nullptr, TRUE);
	};
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect) { DrawButton(hwnd, state, hdc, rect); });
		return 0;
	case WM_PRINTCLIENT:
	{
		RECT rect;
		GetClientRect(hwnd, &rect);
		DrawButton(hwnd, state, (HDC)wParam, rect);
		return 0;
	}
	case WM_NCHITTEST:
		if (type == BS_GROUPBOX) return HTTRANSPARENT;
		break;
	case WM_GETDLGCODE:
		if (type == BS_GROUPBOX) return DLGC_STATIC;
		if (IsRadioButton(type)) return DLGC_BUTTON | DLGC_RADIOBUTTON;
		return DLGC_BUTTON | ((type == BS_DEFPUSHBUTTON)? DLGC_DEFPUSHBUTTON: 0);
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
		SetFocus(hwnd);
		if (GetWindowObject(hwnd) == nullptr) return 0;
		SetCapture(hwnd);
		setPushed(true);
		return 0;
	case WM_MOUSEMOVE:
		if (GetCapture() == hwnd)
		{
			RECT rect;
			GetClientRect(hwnd, &rect);
			setPushed(PtInRect(&rect, GetMessagePoint(lParam)));
		}
		return 0;
	case WM_LBUTTONUP:
	{
		if (GetCapture() != hwnd) return 0;
		bool clicked = state->pushed;
		setPushed(false);
		ReleaseCapture();
		if (clicked) ClickButton(hwnd);
		return 0;
	}
	case WM_CAPTURECHANGED:
		setPushed(false);
		return 0;
	case WM_KEYDOWN:
		if (wParam == VK_SPACE) setPushed(true);
		return 0;
	case WM_KEYUP:
		if ((wParam == VK_SPACE) && state->pushed)
		{
			setPushed(false);
			ClickButton(hwnd);
		}
		return 0;
	case WM_SETFOCUS:
	case WM_KILLFOCUS:
		state->focused = (message == WM_SETFOCUS);
		InvalidateRect(hwnd, nullptr, TRUE);
		if (!state->focused) setPushed(false);
		if ((window->style & BS_NOTIFY) != 0) SendCommand(hwnd, state->focused? BN_SETFOCUS: BN_KILLFOCUS);
		return 0;
	case BM_CLICK:
		ClickButton(hwnd);
		return 0;
	case BM_GETCHECK:
		return state->check;
	case BM_SETCHECK:
		if (state->check != (int)wParam)
		{
			state->check = (int)wParam;
			InvalidateRect(hwnd, nullptr, TRUE);
		}
		return 0;
	case BM_GETSTATE:
		return state->check | (state->pushed? 4: 0) | (state->focused? 8: 0);
	case BM_SETSTATE:
		setPushed(wParam != 0);
		return 0;
	case BM_SETSTYLE:
		ModifyWindowStyle(window, BS_TYPEMASK, (DWORD)wParam & BS_TYPEMASK);
		InvalidateRect(hwnd, nullptr, TRUE);
		return 0;
	case BM_GETIMAGE:
		return (LRESULT)state->image;
	case BM_SETIMAGE:
	{
		HANDLE previous = state->image;
		state->image = (HANDLE)lParam;
		InvalidateRect(hwnd, nullptr, TRUE);
		return (LRESULT)previous;
	}
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Static text and images
//----------------------------------------------------------------------------------------------------------------------
namespace { struct StaticState :ControlState { HANDLE image = nullptr; }; }

static LRESULT CALLBACK StaticProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<StaticState>(hwnd, message, wParam, lParam, result)) return result;
	Window* window = GetWindowObject(hwnd);
	StaticState* state = GetState<StaticState>(hwnd);
	DWORD type = window->style & SS_TYPEMASK;
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			DrawingContext context(hdc, state->font);
			FillControlBackground(hwnd, hdc, rect, WM_CTLCOLORSTATIC);
			if (type == SS_ICON)
			{
				const IconObject* icon = (const IconObject*)(GdiObject*)state->image;
				if ((icon != nullptr) && (icon->image != nullptr)) DrawIconObject(hdc, icon, 0, 0, rect.right, rect.bottom, false);
				return;
			}
			if (type == SS_BITMAP) return;
			UINT flags = (type == SS_CENTER)? DT_CENTER: ((type == SS_RIGHT)? DT_RIGHT: DT_LEFT);
			if ((window->style & SS_NOPREFIX) != 0) flags |= DT_NOPREFIX;
			if ((window->style & SS_CENTERIMAGE) != 0) flags |= DT_SINGLELINE | DT_VCENTER;
			else if ((type == SS_LEFTNOWORDWRAP) || (type == SS_SIMPLE)) flags |= DT_SINGLELINE;
			else flags |= DT_WORDBREAK;
			if (!IsWindowEnabled(hwnd)) SetTextColor(hdc, GetSysColor(COLOR_GRAYTEXT));
			SetBkMode(hdc, TRANSPARENT);
			context.Text(window->text, rect, flags);
		});
		return 0;
	case WM_NCHITTEST:
		if ((window->style & SS_NOTIFY) == 0) return HTTRANSPARENT;
		break;
	case WM_GETDLGCODE:
		return DLGC_STATIC;
	case WM_LBUTTONDOWN:
		if ((window->style & SS_NOTIFY) != 0) SendCommand(hwnd, STN_CLICKED);
		return 0;
	case WM_LBUTTONDBLCLK:
		if ((window->style & SS_NOTIFY) != 0) SendCommand(hwnd, STN_DBLCLK);
		return 0;
	case STM_GETIMAGE:
		return (LRESULT)state->image;
	case STM_SETIMAGE:
	{
		HANDLE previous = state->image;
		state->image = (HANDLE)lParam;
		InvalidateRect(hwnd, nullptr, TRUE);
		return (LRESULT)previous;
	}
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Edit control. Only a single line of text is supported.
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct EditState :ControlState
{
	int anchor = 0;
	int position = 0;
	int scroll = 0;
	size_t limit = 0x7FFF;
	bool focused = false;
	std::wstring undoText;
	int SelectionStart() const { return std::min(anchor, position); }
	int SelectionEnd() const { return std::max(anchor, position); }
};
}
static const int editMargin = 2;

static int GetEditTextOrigin(Window* window, EditState* state)
{
	// Calculates the horizontal position of the start of the text
	int width = (window->client.right - window->client.left) - (editMargin * 2);
	int textWidth = MeasureText(state->font, window->text).cx;
	if (textWidth <= width)
	{
		if ((window->style & ES_CENTER) != 0) return editMargin + ((width - textWidth) / 2);
		if ((window->style & ES_RIGHT) != 0) return editMargin + (width - textWidth);
		return editMargin;
	}
	return editMargin - state->scroll;
}

static void UpdateEditCaret(HWND hwnd)
{
	// Ensure the caret is visible, and update its position.
	Window* window = GetWindowObject(hwnd);
	EditState* state = GetState<EditState>(hwnd);
	int width = (window->client.right - window->client.left) - (editMargin * 2);
	int textWidth = MeasureText(state->font, window->text).cx;
	int caretOffset = MeasureText(state->font, window->text.substr(0, (size_t)state->position)).cx;
	if (textWidth <= width) state->scroll = 0;
	else
	{
		state->scroll = std::min(state->scroll, caretOffset);
		state->scroll = std::max(state->scroll, caretOffset - width);
		state->scroll = std::max(0, std::min(state->scroll, textWidth - width));
	}
	if (state->focused)
	{
		int height = window->client.bottom - window->client.top;
		SetCaretPos(GetEditTextOrigin(window, state) + caretOffset, (height - GetFontHeight(state->font)) / 2);
	}
	InvalidateRect(hwnd, nullptr, TRUE);
}

static int GetEditCharacterFromPoint(Window* window, EditState* state, int x)
{
	int offset = x - GetEditTextOrigin(window, state);
	int previousWidth = 0;
	for (size_t i = 1; i <= window->text.size(); ++i)
	{
		int width = MeasureText(state->font, window->text.substr(0, i)).cx;
		if (offset < ((previousWidth + width) / 2)) return (int)i - 1;
		previousWidth = width;
	}
	return (int)window->text.size();
}

static void ReplaceEditSelection(HWND hwnd, std::wstring newText, bool userInput)
{
	Window* window = GetWindowObject(hwnd);
	EditState* state = GetState<EditState>(hwnd);
	if (userInput)
	{
		// Apply the restrictions for text which is entered by the user
		std::wstring filteredText;
		for (wchar_t character : newText)
		{
			if ((character == L'\r') || (character == L'\n')) break;
			if (character < L' ') continue;
			if (((window->style & ES_NUMBER) != 0) && !iswdigit((wint_t)character)) continue;
			filteredText.push_back(character);
		}
		size_t remainingLength = window->text.size() - (size_t)(state->SelectionEnd() - state->SelectionStart());
		size_t available = (state->limit > remainingLength)? (state->limit - remainingLength): 0;
		newText = filteredText.substr(0, available);
	}
	if ((window->style & ES_UPPERCASE) != 0) { for (wchar_t& character : newText) character = (wchar_t)towupper((wint_t)character); }
	if ((window->style & ES_LOWERCASE) != 0) { for (wchar_t& character : newText) character = (wchar_t)towlower((wint_t)character); }
	if (newText.empty() && (state->anchor == state->position)) return;
	state->undoText = window->text;
	int start = state->SelectionStart();
	window->text.replace((size_t)start, (size_t)(state->SelectionEnd() - start), newText);
	state->anchor = state->position = start + (int)newText.size();
	UpdateEditCaret(hwnd);
	SendCommand(hwnd, EN_CHANGE);
}

static void CopyEditSelection(HWND hwnd)
{
	Window* window = GetWindowObject(hwnd);
	EditState* state = GetState<EditState>(hwnd);
	if (state->anchor != state->position) PlatformSetClipboardText(window->text.substr((size_t)state->SelectionStart(), (size_t)(state->SelectionEnd() - state->SelectionStart())));
}

static int FindEditWord(const std::wstring& text, int position, int direction)
{
	int length = (int)text.size();
	if (direction < 0)
	{
		while ((position > 0) && iswspace((wint_t)text[(size_t)position - 1])) --position;
		while ((position > 0) && !iswspace((wint_t)text[(size_t)position - 1])) --position;
	}
	else
	{
		while ((position < length) && !iswspace((wint_t)text[(size_t)position])) ++position;
		while ((position < length) && iswspace((wint_t)text[(size_t)position])) ++position;
	}
	return position;
}

static LRESULT CALLBACK EditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if ((message != WM_SETTEXT) && HandleCommonMessage<EditState>(hwnd, message, wParam, lParam, result))
	{
		if ((message == WM_SETFONT) && (GetFocus() == hwnd)) SendMessage(hwnd, WM_SETFOCUS, 0, 0);
		return result;
	}
	Window* window = GetWindowObject(hwnd);
	EditState* state = GetState<EditState>(hwnd);
	bool readOnly = ((window->style & ES_READONLY) != 0);
	bool shift = (GetKeyState(VK_SHIFT) < 0);
	auto setPosition = [&](int position, bool extendSelection)
	{
		state->position = std::max(0, std::min(position, (int)window->text.size()));
		if (!extendSelection) state->anchor = state->position;
		UpdateEditCaret(hwnd);
	};
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			DrawingContext context(hdc, state->font);
			bool enabled = IsWindowEnabled(hwnd);
			FillControlBackground(hwnd, hdc, rect, (readOnly || !enabled)? WM_CTLCOLORSTATIC: WM_CTLCOLOREDIT);
			SetBkMode(hdc, TRANSPARENT);
			if (!enabled) SetTextColor(hdc, GetSysColor(COLOR_GRAYTEXT));
			int originX = GetEditTextOrigin(window, state);
			int fontHeight = GetFontHeight(state->font);
			int top = (rect.bottom - fontHeight) / 2;
			TextOut(hdc, originX, top, window->text.c_str(), (int)window->text.size());
			if (state->focused && (state->anchor != state->position))
			{
				// Draw the selected text over the top of the original text
				RECT selectionRect = rect;
				selectionRect.left = originX + MeasureText(state->font, window->text.substr(0, (size_t)state->SelectionStart())).cx;
				selectionRect.right = originX + MeasureText(state->font, window->text.substr(0, (size_t)state->SelectionEnd())).cx;
				selectionRect.top = top;
				selectionRect.bottom = top + fontHeight;
				DeviceContext* dc = (DeviceContext*)hdc;
				IntersectRects(dc->clip, RECT{selectionRect.left + dc->originX, selectionRect.top + dc->originY, selectionRect.right + dc->originX, selectionRect.bottom + dc->originY});
				context.Fill(selectionRect, GetSysColor(COLOR_HIGHLIGHT));
				SetTextColor(hdc, GetSysColor(COLOR_HIGHLIGHTTEXT));
				TextOut(hdc, originX, top, window->text.c_str(), (int)window->text.size());
			}
		});
		return 0;
	case WM_SETTEXT:
	{
		std::wstring newText = (lParam != 0)? (const wchar_t*)lParam: L"";
		if ((window->style & ES_UPPERCASE) != 0) { for (wchar_t& character : newText) character = (wchar_t)towupper((wint_t)character); }
		if (newText == window->text) return TRUE;
		window->text = newText;
		state->anchor = state->position = 0;
		UpdateEditCaret(hwnd);
		SendCommand(hwnd, EN_CHANGE);
		return TRUE;
	}
	case WM_SIZE:
		UpdateEditCaret(hwnd);
		return 0;
	case WM_ENABLE:
		InvalidateRect(hwnd, nullptr, TRUE);
		return 0;
	case WM_GETDLGCODE:
		return DLGC_HASSETSEL | DLGC_WANTCHARS | DLGC_WANTARROWS;
	case WM_SETFOCUS:
	{
		bool wasFocused = state->focused;
		state->focused = true;
		CreateCaret(hwnd, nullptr, 1, GetFontHeight(state->font));
		if (!readOnly) ShowCaret(hwnd);
		UpdateEditCaret(hwnd);
		if (!wasFocused) SendCommand(hwnd, EN_SETFOCUS);
		return 0;
	}
	case WM_KILLFOCUS:
		state->focused = false;
		DestroyCaret();
		InvalidateRect(hwnd, nullptr, TRUE);
		SendCommand(hwnd, EN_KILLFOCUS);
		return 0;
	case WM_LBUTTONDOWN:
		SetFocus(hwnd);
		if (GetWindowObject(hwnd) == nullptr) return 0;
		SetCapture(hwnd);
		setPosition(GetEditCharacterFromPoint(window, state, GET_X_LPARAM(lParam)), shift);
		return 0;
	case WM_MOUSEMOVE:
		if (GetCapture() == hwnd) setPosition(GetEditCharacterFromPoint(window, state, GET_X_LPARAM(lParam)), true);
		return 0;
	case WM_LBUTTONUP:
		if (GetCapture() == hwnd) ReleaseCapture();
		return 0;
	case WM_LBUTTONDBLCLK:
		state->anchor = FindEditWord(window->text, std::min(state->position + 1, (int)window->text.size()), -1);
		setPosition(FindEditWord(window->text, state->position, 1), true);
		return 0;
	case WM_KEYDOWN:
	{
		bool control = (GetKeyState(VK_CONTROL) < 0);
		bool hasSelection = (state->anchor != state->position);
		switch (wParam)
		{
		case VK_LEFT:
		case VK_RIGHT:
		{
			int direction = (wParam == VK_LEFT)? -1: 1;
			if (hasSelection && !shift) setPosition((direction < 0)? state->SelectionStart(): state->SelectionEnd(), false);
			else setPosition(control? FindEditWord(window->text, state->position, direction): (state->position + direction), shift);
			return 0;
		}
		case VK_HOME: case VK_UP: setPosition(0, shift); return 0;
		case VK_END: case VK_DOWN: setPosition((int)window->text.size(), shift); return 0;
		case VK_DELETE:
			if (readOnly) return 0;
			if (!hasSelection && (state->position < (int)window->text.size())) state->anchor = state->position + 1;
			ReplaceEditSelection(hwnd, L"", true);
			return 0;
		}
		return 0;
	}
	case WM_CHAR:
		switch (wParam)
		{
		case 0x01: SendMessage(hwnd, EM_SETSEL, 0, -1); return 0;
		case 0x03: CopyEditSelection(hwnd); return 0;
		}
		if (readOnly) return 0;
		switch (wParam)
		{
		case 0x08:
			if ((state->anchor == state->position) && (state->position > 0)) state->anchor = state->position - 1;
			ReplaceEditSelection(hwnd, L"", true);
			return 0;
		case 0x16:
		{
			std::wstring text;
			if (PlatformGetClipboardText(text)) ReplaceEditSelection(hwnd, text, true);
			return 0;
		}
		case 0x18:
			CopyEditSelection(hwnd);
			ReplaceEditSelection(hwnd, L"", true);
			return 0;
		case 0x1A:
			std::swap(window->text, state->undoText);
			setPosition((int)window->text.size(), false);
			SendCommand(hwnd, EN_CHANGE);
			return 0;
		}
		if (wParam >= L' ') ReplaceEditSelection(hwnd, std::wstring(1, (wchar_t)wParam), true);
		return 0;
	case EM_GETSEL:
		if (wParam != 0) *(DWORD*)wParam = (DWORD)state->SelectionStart();
		if (lParam != 0) *(DWORD*)lParam = (DWORD)state->SelectionEnd();
		return MAKELONG(state->SelectionStart(), state->SelectionEnd());
	case EM_SETSEL:
	{
		int length = (int)window->text.size();
		int start = (int)wParam;
		int end = (int)lParam;
		state->anchor = (start < 0)? state->position: std::min(start, length);
		state->position = (start < 0)? state->position: (((end < 0) || (end > length))? length: end);
		UpdateEditCaret(hwnd);
		return 0;
	}
	case EM_REPLACESEL:
		ReplaceEditSelection(hwnd, (const wchar_t*)lParam, false);
		return 0;
	case EM_SETLIMITTEXT:
		state->limit = (wParam != 0)? (size_t)wParam: 0x7FFFFFFE;
		return 0;
	case EM_SETREADONLY:
		ModifyWindowStyle(window, ES_READONLY, (wParam != 0)? ES_READONLY: 0);
		InvalidateRect(hwnd, nullptr, TRUE);
		return TRUE;
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// List box
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct ListItem { std::wstring text; LPARAM data; };
struct ListBoxState :ControlState
{
	std::vector<ListItem> items;
	int selection = -1;
	int topIndex = 0;
	int itemHeight = 0;
	int horizontalExtent = 0;
	int horizontalScroll = 0;
};
}

static void DrawTabbedText(HDC hdc, int x, int y, const std::wstring& text)
{
	const int tabWidth = 48;
	size_t start = 0;
	int offset = 0;
	while (true)
	{
		size_t end = text.find(L'\t', start);
		std::wstring section = text.substr(start, (end != std::wstring::npos)? (end - start): end);
		TextOut(hdc, x + offset, y, section.c_str(), (int)section.size());
		if (end == std::wstring::npos) return;
		SIZE size = {};
		GetTextExtentPoint32(hdc, section.c_str(), (int)section.size(), &size);
		offset = (((offset + size.cx) / tabWidth) + 1) * tabWidth;
		start = end + 1;
	}
}

static int GetListBoxItemHeight(ListBoxState* state) { return (state->itemHeight > 0)? state->itemHeight: GetFontHeight(state->font); }
static int GetListBoxVisibleCount(Window* window, ListBoxState* state) { return std::max(1, (int)(window->client.bottom - window->client.top) / GetListBoxItemHeight(state)); }

static void UpdateListBox(HWND hwnd)
{
	Window* window = GetWindowObject(hwnd);
	ListBoxState* state = GetState<ListBoxState>(hwnd);
	int visibleCount = GetListBoxVisibleCount(window, state);
	int maxTopIndex = std::max(0, (int)state->items.size() - visibleCount);
	state->topIndex = std::max(0, std::min(state->topIndex, maxTopIndex));
	SCROLLINFO info = {};
	info.cbSize = sizeof(info);
	info.fMask = SIF_ALL | (((window->style & LBS_DISABLENOSCROLL) != 0)? SIF_DISABLENOSCROLL: 0);
	info.nMax = std::max(0, (int)state->items.size() - 1);
	info.nPage = (UINT)visibleCount;
	info.nPos = state->topIndex;
	SetScrollInfo(hwnd, SB_VERT, &info, TRUE);
	if ((state->horizontalExtent > 0) || ((window->style & WS_HSCROLL) != 0))
	{
		info.nMax = std::max(0, state->horizontalExtent - 1);
		info.nPage = (UINT)(window->client.right - window->client.left);
		info.nPos = state->horizontalScroll;
		SetScrollInfo(hwnd, SB_HORZ, &info, TRUE);
	}
	InvalidateRect(hwnd, nullptr, TRUE);
}

static void SetListBoxSelection(HWND hwnd, int index, bool ensureVisible)
{
	Window* window = GetWindowObject(hwnd);
	ListBoxState* state = GetState<ListBoxState>(hwnd);
	state->selection = ((index >= 0) && (index < (int)state->items.size()))? index: -1;
	if (ensureVisible && (state->selection >= 0))
	{
		int visibleCount = GetListBoxVisibleCount(window, state);
		if (state->selection < state->topIndex) state->topIndex = state->selection;
		if (state->selection >= (state->topIndex + visibleCount)) state->topIndex = (state->selection - visibleCount) + 1;
	}
	UpdateListBox(hwnd);
}

static int HandleScrollCommand(HWND hwnd, WPARAM wParam, int bar, int lineSize)
{
	// Calculates a new scroll position from a scroll message
	SCROLLINFO info = {};
	info.cbSize = sizeof(info);
	info.fMask = SIF_ALL;
	GetScrollInfo(hwnd, bar, &info);
	int position = info.nPos;
	switch (LOWORD(wParam))
	{
	case SB_LINEUP: position -= lineSize; break;
	case SB_LINEDOWN: position += lineSize; break;
	case SB_PAGEUP: position -= (int)info.nPage; break;
	case SB_PAGEDOWN: position += (int)info.nPage; break;
	case SB_THUMBTRACK: case SB_THUMBPOSITION: position = info.nTrackPos; break;
	case SB_TOP: position = info.nMin; break;
	case SB_BOTTOM: position = info.nMax; break;
	}
	return std::max(info.nMin, std::min(position, (info.nMax - (int)info.nPage) + 1));
}

static LRESULT CALLBACK ListBoxProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<ListBoxState>(hwnd, message, wParam, lParam, result))
	{
		if (message == WM_SETFONT) UpdateListBox(hwnd);
		return result;
	}
	Window* window = GetWindowObject(hwnd);
	ListBoxState* state = GetState<ListBoxState>(hwnd);
	bool validIndex = (wParam < state->items.size());
	bool notify = ((window->style & LBS_NOTIFY) != 0);
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			DrawingContext context(hdc, state->font);
			FillControlBackground(hwnd, hdc, rect, WM_CTLCOLORLISTBOX);
			SetBkMode(hdc, TRANSPARENT);
			COLORREF textColor = IsWindowEnabled(hwnd)? ((DeviceContext*)hdc)->textColor: GetSysColor(COLOR_GRAYTEXT);
			int itemHeight = GetListBoxItemHeight(state);
			for (int i = state->topIndex; i < (int)state->items.size(); ++i)
			{
				int top = (i - state->topIndex) * itemHeight;
				if (top >= rect.bottom) break;
				bool selected = (i == state->selection);
				if (selected) context.Fill(RECT{0, top, rect.right, top + itemHeight}, GetSysColor(COLOR_HIGHLIGHT));
				SetTextColor(hdc, selected? GetSysColor(COLOR_HIGHLIGHTTEXT): textColor);
				if ((window->style & LBS_USETABSTOPS) != 0) DrawTabbedText(hdc, 2 - state->horizontalScroll, top, state->items[i].text);
				else TextOut(hdc, 2 - state->horizontalScroll, top, state->items[i].text.c_str(), (int)state->items[i].text.size());
			}
		});
		return 0;
	case WM_SIZE:
		UpdateListBox(hwnd);
		return 0;
	case WM_GETDLGCODE:
		return DLGC_WANTARROWS | DLGC_WANTCHARS;
	case WM_VSCROLL:
		SendMessage(hwnd, LB_SETTOPINDEX, (WPARAM)HandleScrollCommand(hwnd, wParam, SB_VERT, 1), 0);
		return 0;
	case WM_HSCROLL:
		state->horizontalScroll = HandleScrollCommand(hwnd, wParam, SB_HORZ, 10);
		UpdateListBox(hwnd);
		return 0;
	case WM_MOUSEWHEEL:
	{
		int lines = -(GET_WHEEL_DELTA_WPARAM(wParam) * 3) / WHEEL_DELTA;
		if (lines == 0) lines = (GET_WHEEL_DELTA_WPARAM(wParam) > 0)? -1: 1;
		SendMessage(hwnd, LB_SETTOPINDEX, (WPARAM)std::max(0, state->topIndex + lines), 0);
		return 0;
	}
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	{
		SetFocus(hwnd);
		if (GetWindowObject(hwnd) == nullptr) return 0;
		int index = state->topIndex + (GET_Y_LPARAM(lParam) / GetListBoxItemHeight(state));
		if (index >= (int)state->items.size()) return 0;
		if (message == WM_LBUTTONDBLCLK)
		{
			if (notify) SendCommand(hwnd, LBN_DBLCLK);
			return 0;
		}
		SetCapture(hwnd);
		if (state->selection != index) SetListBoxSelection(hwnd, index, true);
		return 0;
	}
	case WM_MOUSEMOVE:
		if (GetCapture() == hwnd)
		{
			int offset = GET_Y_LPARAM(lParam);
			int index = state->topIndex + ((offset >= 0)? (offset / GetListBoxItemHeight(state)): -1);
			index = std::max(0, std::min(index, (int)state->items.size() - 1));
			if (state->selection != index) SetListBoxSelection(hwnd, index, true);
		}
		return 0;
	case WM_LBUTTONUP:
		if (GetCapture() == hwnd)
		{
			ReleaseCapture();
			if (notify) SendCommand(hwnd, LBN_SELCHANGE);
		}
		return 0;
	case WM_KEYDOWN:
	{
		int index = state->selection;
		int page = GetListBoxVisibleCount(window, state);
		int count = (int)state->items.size();
		switch (wParam)
		{
		case VK_UP: --index; break;
		case VK_DOWN: ++index; break;
		case VK_PRIOR: index -= page; break;
		case VK_NEXT: index += page; break;
		case VK_HOME: index = 0; break;
		case VK_END: index = count - 1; break;
		default: return 0;
		}
		index = std::max(0, std::min(index, count - 1));
		if ((count > 0) && (index != state->selection))
		{
			SetListBoxSelection(hwnd, index, true);
			if (notify) SendCommand(hwnd, LBN_SELCHANGE);
		}
		return 0;
	}
	case WM_SETFOCUS:
		if (notify) SendCommand(hwnd, LBN_SETFOCUS);
		return 0;
	case WM_KILLFOCUS:
		if (notify) SendCommand(hwnd, LBN_KILLFOCUS);
		return 0;
	case LB_ADDSTRING:
	case LB_INSERTSTRING:
	{
		ListItem item = {(const wchar_t*)lParam, 0};
		size_t index = state->items.size();
		if ((message == LB_INSERTSTRING) && validIndex) index = (size_t)wParam;
		else if ((message == LB_ADDSTRING) && ((window->style & LBS_SORT) != 0))
		{
			index = 0;
			while ((index < state->items.size()) && (wcscasecmp(state->items[index].text.c_str(), item.text.c_str()) <= 0)) ++index;
		}
		state->items.insert(state->items.begin() + (ptrdiff_t)index, item);
		if (state->selection >= (int)index) ++state->selection;
		UpdateListBox(hwnd);
		return (LRESULT)index;
	}
	case LB_DELETESTRING:
		if (!validIndex) return LB_ERR;
		state->items.erase(state->items.begin() + (ptrdiff_t)wParam);
		if (state->selection == (int)wParam) state->selection = -1;
		else if (state->selection > (int)wParam) --state->selection;
		UpdateListBox(hwnd);
		return (LRESULT)state->items.size();
	case LB_RESETCONTENT:
		state->items.clear();
		state->selection = -1;
		state->topIndex = 0;
		UpdateListBox(hwnd);
		return 0;
	case LB_GETCOUNT: return (LRESULT)state->items.size();
	case LB_GETCURSEL: return state->selection;
	case LB_SETCURSEL:
		SetListBoxSelection(hwnd, (int)wParam, true);
		return state->selection;
	case LB_GETTEXTLEN: return validIndex? (LRESULT)state->items[wParam].text.size(): LB_ERR;
	case LB_GETTEXT:
		if (!validIndex) return LB_ERR;
		wcscpy((wchar_t*)lParam, state->items[wParam].text.c_str());
		return (LRESULT)state->items[wParam].text.size();
	case LB_GETITEMDATA: return validIndex? (LRESULT)state->items[wParam].data: LB_ERR;
	case LB_SETITEMDATA:
		if (!validIndex) return LB_ERR;
		state->items[wParam].data = lParam;
		return LB_OKAY;
	case LB_GETTOPINDEX: return state->topIndex;
	case LB_SETTOPINDEX:
		state->topIndex = (int)wParam;
		UpdateListBox(hwnd);
		return 0;
	case LB_GETITEMHEIGHT: return GetListBoxItemHeight(state);
	case LB_SETITEMHEIGHT:
		state->itemHeight = (int)LOWORD(lParam);
		UpdateListBox(hwnd);
		return 0;
	case LB_SETHORIZONTALEXTENT:
		state->horizontalExtent = (int)wParam;
		UpdateListBox(hwnd);
		return 0;
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Combo box
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct ComboBoxState :ControlState
{
	std::vector<ListItem> items;
	int selection = -1;
	HWND edit = nullptr;
	bool focused = false;
};
}
static const int comboButtonWidth = 17;
static const int comboEditID = 1001;

static int GetComboBoxHeight(ComboBoxState* state) { return GetFontHeight(state->font) + 8; }

static void SetComboBoxSelection(HWND hwnd, int index)
{
	ComboBoxState* state = GetState<ComboBoxState>(hwnd);
	state->selection = ((index >= 0) && (index < (int)state->items.size()))? index: -1;
	if (state->edit != nullptr) SetWindowText(state->edit, (state->selection >= 0)? state->items[state->selection].text.c_str(): L"");
	InvalidateRect(hwnd, nullptr, TRUE);
}

static void LayoutComboBox(HWND hwnd)
{
	ComboBoxState* state = GetState<ComboBoxState>(hwnd);
	Window* window = GetWindowObject(hwnd);
	int width = window->rect.right - window->rect.left;
	int height = GetComboBoxHeight(state);
	if ((window->rect.bottom - window->rect.top) != height) SetWindowPos(hwnd, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	if (state->edit != nullptr) MoveWindow(state->edit, 2, 2, std::max(0, width - (comboButtonWidth + 3)), height - 4, TRUE);
	InvalidateRect(hwnd, nullptr, TRUE);
}

static LRESULT CALLBACK ComboBoxProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if ((message != WM_SETTEXT) && HandleCommonMessage<ComboBoxState>(hwnd, message, wParam, lParam, result))
	{
		if (message == WM_SETFONT)
		{
			HWND edit = GetState<ComboBoxState>(hwnd)->edit;
			if (edit != nullptr) SendMessage(edit, WM_SETFONT, wParam, lParam);
			LayoutComboBox(hwnd);
		}
		return result;
	}
	Window* window = GetWindowObject(hwnd);
	ComboBoxState* state = GetState<ComboBoxState>(hwnd);
	bool validIndex = (wParam < state->items.size());
	switch (message)
	{
	case WM_CREATE:
		if ((window->style & CBS_DROPDOWNLIST) != CBS_DROPDOWNLIST)
		{
			state->edit = CreateWindowEx(0, WC_EDIT, L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd, (HMENU)(LONG_PTR)comboEditID, window->instance, nullptr);
		}
		LayoutComboBox(hwnd);
		return 0;
	case WM_SIZE:
		LayoutComboBox(hwnd);
		return 0;
	case WM_WINDOWPOSCHANGING:
		// The height given for a combo box includes the drop down list, so we always override it.
		((WINDOWPOS*)lParam)->cy = GetComboBoxHeight(state);
		return 0;
	case WM_ENABLE:
		if (state->edit != nullptr) EnableWindow(state->edit, (BOOL)wParam);
		return 0;
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			DrawingContext context(hdc, state->font);
			bool enabled = IsWindowEnabled(hwnd);
			context.Fill(rect, enabled? RGB(255, 255, 255): RGB(240, 240, 240));
			context.Frame(rect, state->focused? accentColor: borderColor);
			DrawArrow(hdc, rect.right - (comboButtonWidth / 2) - 1, rect.bottom / 2, true, true, enabled? RGB(80, 80, 80): RGB(170, 170, 170));
			if ((state->edit == nullptr) && (state->selection >= 0))
			{
				SetTextColor(hdc, GetSysColor(enabled? COLOR_WINDOWTEXT: COLOR_GRAYTEXT));
				context.Text(state->items[state->selection].text, RECT{5, 0, rect.right - comboButtonWidth, rect.bottom}, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
			}
		});
		return 0;
	case WM_GETDLGCODE:
		return DLGC_WANTARROWS | DLGC_WANTCHARS;
	case WM_SETFOCUS:
		if (state->edit != nullptr)
		{
			SetFocus(state->edit);
			return 0;
		}
		state->focused = true;
		InvalidateRect(hwnd, nullptr, TRUE);
		return 0;
	case WM_KILLFOCUS:
		state->focused = false;
		InvalidateRect(hwnd, nullptr, TRUE);
		return 0;
	case WM_COMMAND:
		if ((state->edit != nullptr) && ((HWND)lParam == state->edit))
		{
			if (HIWORD(wParam) == EN_CHANGE)
			{
				if (state->selection >= 0)
				{
					std::wstring text = GetWindowObject(state->edit)->text;
					if (text != state->items[state->selection].text) state->selection = -1;
					else return 0;
				}
				SendCommand(hwnd, CBN_EDITCHANGE);
			}
		}
		return 0;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	case CB_SHOWDROPDOWN:
	{
		if ((message == CB_SHOWDROPDOWN) && (wParam == 0)) return TRUE;
		SetFocus(hwnd);
		SendCommand(hwnd, CBN_DROPDOWN);
		if (GetWindowObject(hwnd) == nullptr) return 0;
		std::vector<std::wstring> itemText;
		for (const ListItem& item : state->items) itemText.push_back(item.text);
		RECT rect;
		GetWindowRect(hwnd, &rect);
		int index = !itemText.empty()? ShowSelectionMenu(hwnd, itemText, state->selection, rect.left, rect.bottom): -1;
		if (GetWindowObject(hwnd) == nullptr) return 0;
		SendCommand(hwnd, CBN_CLOSEUP);
		if ((index >= 0) && (GetWindowObject(hwnd) != nullptr))
		{
			SetComboBoxSelection(hwnd, index);
			SendCommand(hwnd, CBN_SELCHANGE);
		}
		return TRUE;
	}
	case WM_KEYDOWN:
	{
		if ((wParam != VK_UP) && (wParam != VK_DOWN)) return 0;
		int index = state->selection + ((wParam == VK_UP)? -1: 1);
		if ((index >= 0) && (index < (int)state->items.size()))
		{
			SetComboBoxSelection(hwnd, index);
			SendCommand(hwnd, CBN_SELCHANGE);
		}
		return 0;
	}
	case WM_SETTEXT:
		if (state->edit != nullptr) return SendMessage(state->edit, message, wParam, lParam);
		return FALSE;
	case WM_GETTEXT:
	case WM_GETTEXTLENGTH:
		if (state->edit != nullptr) return SendMessage(state->edit, message, wParam, lParam);
		window->text = (state->selection >= 0)? state->items[state->selection].text: L"";
		return DefWindowProc(hwnd, message, wParam, lParam);
	case CB_ADDSTRING:
	case CB_INSERTSTRING:
	{
		ListItem item = {(const wchar_t*)lParam, 0};
		size_t index = state->items.size();
		if ((message == CB_INSERTSTRING) && validIndex) index = (size_t)wParam;
		else if ((message == CB_ADDSTRING) && ((window->style & CBS_SORT) != 0))
		{
			index = 0;
			while ((index < state->items.size()) && (wcscasecmp(state->items[index].text.c_str(), item.text.c_str()) <= 0)) ++index;
		}
		state->items.insert(state->items.begin() + (ptrdiff_t)index, item);
		if (state->selection >= (int)index) ++state->selection;
		return (LRESULT)index;
	}
	case CB_DELETESTRING:
		if (!validIndex) return CB_ERR;
		state->items.erase(state->items.begin() + (ptrdiff_t)wParam);
		if (state->selection == (int)wParam) state->selection = -1;
		else if (state->selection > (int)wParam) --state->selection;
		InvalidateRect(hwnd, nullptr, TRUE);
		return (LRESULT)state->items.size();
	case CB_RESETCONTENT:
		state->items.clear();
		SetComboBoxSelection(hwnd, -1);
		return 0;
	case CB_GETCOUNT: return (LRESULT)state->items.size();
	case CB_GETCURSEL: return state->selection;
	case CB_SETCURSEL:
		SetComboBoxSelection(hwnd, (int)wParam);
		return state->selection;
	case CB_GETLBTEXTLEN: return validIndex? (LRESULT)state->items[wParam].text.size(): CB_ERR;
	case CB_GETLBTEXT:
		if (!validIndex) return CB_ERR;
		wcscpy((wchar_t*)lParam, state->items[wParam].text.c_str());
		return (LRESULT)state->items[wParam].text.size();
	case CB_GETITEMDATA: return validIndex? (LRESULT)state->items[wParam].data: CB_ERR;
	case CB_SETITEMDATA:
		if (!validIndex) return CB_ERR;
		state->items[wParam].data = lParam;
		return 0;
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Header control
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct HeaderItem { std::wstring text; int width; int format; LPARAM lParam; };
struct HeaderState :ControlState
{
	std::vector<HeaderItem> items;
	std::vector<int> order; // The index of each item, in the order they're displayed.
	int dragItem = -1; // Position of the item being resized or moved in the display order
	bool resizing = false;
	bool moving = false;
	int dragStart = 0;
	int dragStartWidth = 0;
	int dragPosition = 0;
};
}

static int GetHeaderItemStart(const HeaderState* state, int position)
{
	int x = 0;
	for (int i = 0; i < position; ++i) x += state->items[state->order[i]].width;
	return x;
}

static int GetHeaderItemFromPoint(const HeaderState* state, int x)
{
	int start = 0;
	for (size_t i = 0; i < state->order.size(); ++i)
	{
		start += state->items[state->order[i]].width;
		if (x < start) return (int)i;
	}
	return -1;
}

static int GetHeaderDividerFromPoint(const HeaderState* state, int x)
{
	// Search in reverse, so that columns which have been resized to have no width can be expanded again.
	for (int i = (int)state->order.size() - 1; i >= 0; --i)
	{
		if (abs(x - GetHeaderItemStart(state, i + 1)) <= 4) return i;
	}
	return -1;
}

static void DrawHeader(HWND hwnd, HeaderState* state, HDC hdc, const RECT& rect)
{
	DrawingContext context(hdc, state->font);
	int totalWidth = std::max((int)rect.right, GetHeaderItemStart(state, (int)state->order.size()));
	const DeviceContext* dc = (const DeviceContext*)hdc;
	totalWidth = std::max(totalWidth, (int)(dc->bounds.right - dc->bounds.left));
	context.Fill(RECT{0, 0, totalWidth, rect.bottom}, RGB(246, 246, 246));
	context.Line(0, rect.bottom - 1, totalWidth, rect.bottom - 1, RGB(213, 213, 213));
	SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
	int x = 0;
	for (size_t i = 0; i < state->order.size(); ++i)
	{
		const HeaderItem& item = state->items[state->order[i]];
		RECT itemRect = {x, 0, x + item.width, rect.bottom};
		if (state->moving && ((int)i == state->dragItem)) context.Fill(RECT{itemRect.left, 0, itemRect.right, rect.bottom - 1}, RGB(217, 235, 249));
		if (item.width > 8) context.Text(item.text, RECT{itemRect.left + 5, 0, itemRect.right - 3, rect.bottom}, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
		x += item.width;
		context.Line(x - 1, 2, x - 1, rect.bottom - 2, RGB(213, 213, 213));
	}
}

static void SetHeaderItemWidth(HWND hwnd, HeaderState* state, int index, int width)
{
	NMHEADER notification = {};
	HDITEM item = {};
	item.mask = HDI_WIDTH;
	item.cxy = width;
	notification.iItem = index;
	notification.pitem = &item;
	if (SendNotify(hwnd, notification.hdr, HDN_ITEMCHANGING) != 0) return;
	state->items[index].width = width;
	InvalidateRect(hwnd, nullptr, TRUE);
	SendNotify(hwnd, notification.hdr, HDN_ITEMCHANGED);
}

static LRESULT CALLBACK HeaderProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<HeaderState>(hwnd, message, wParam, lParam, result)) return result;
	Window* window = GetWindowObject(hwnd);
	HeaderState* state = GetState<HeaderState>(hwnd);
	bool validIndex = (wParam < state->items.size());
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect) { DrawHeader(hwnd, state, hdc, rect); });
		return 0;
	case WM_PRINTCLIENT:
	{
		RECT rect;
		GetClientRect(hwnd, &rect);
		DrawHeader(hwnd, state, (HDC)wParam, rect);
		return 0;
	}
	case HDM_LAYOUT:
	{
		HDLAYOUT* layout = (HDLAYOUT*)lParam;
		int height = GetFontHeight(state->font) + 6;
		*layout->pwpos = WINDOWPOS{hwnd, nullptr, layout->prc->left, layout->prc->top, layout->prc->right - layout->prc->left, height, 0};
		layout->prc->top += height;
		return TRUE;
	}
	case HDM_GETITEMCOUNT:
		return (LRESULT)state->items.size();
	case HDM_INSERTITEM:
	{
		const HDITEM* source = (const HDITEM*)lParam;
		HeaderItem item = {};
		if (((source->mask & HDI_TEXT) != 0) && (source->pszText != nullptr)) item.text = source->pszText;
		if ((source->mask & HDI_WIDTH) != 0) item.width = std::max(0, source->cxy);
		if ((source->mask & HDI_LPARAM) != 0) item.lParam = source->lParam;
		if ((source->mask & HDI_FORMAT) != 0) item.format = source->fmt;
		int index = validIndex? (int)wParam: (int)state->items.size();
		for (int& entry : state->order) { if (entry >= index) ++entry; }
		state->items.insert(state->items.begin() + index, item);
		state->order.insert(state->order.begin() + index, index);
		InvalidateRect(hwnd, nullptr, TRUE);
		return index;
	}
	case HDM_DELETEITEM:
		if (!validIndex) return FALSE;
		state->items.erase(state->items.begin() + (ptrdiff_t)wParam);
		state->order.erase(std::find(state->order.begin(), state->order.end(), (int)wParam));
		for (int& entry : state->order) { if (entry > (int)wParam) --entry; }
		InvalidateRect(hwnd, nullptr, TRUE);
		return TRUE;
	case HDM_GETITEM:
	{
		if (!validIndex) return FALSE;
		HDITEM* target = (HDITEM*)lParam;
		const HeaderItem& item = state->items[wParam];
		if ((target->mask & HDI_WIDTH) != 0) target->cxy = item.width;
		if ((target->mask & HDI_FORMAT) != 0) target->fmt = item.format;
		if ((target->mask & HDI_LPARAM) != 0) target->lParam = item.lParam;
		if ((target->mask & HDI_ORDER) != 0) target->iOrder = (int)(std::find(state->order.begin(), state->order.end(), (int)wParam) - state->order.begin());
		if (((target->mask & HDI_TEXT) != 0) && (target->cchTextMax > 0))
		{
			wcsncpy(target->pszText, item.text.c_str(), (size_t)target->cchTextMax - 1);
			target->pszText[target->cchTextMax - 1] = L'\0';
		}
		return TRUE;
	}
	case HDM_SETITEM:
	{
		if (!validIndex) return FALSE;
		const HDITEM* source = (const HDITEM*)lParam;
		HeaderItem& item = state->items[wParam];
		if (((source->mask & HDI_TEXT) != 0) && (source->pszText != nullptr)) item.text = source->pszText;
		if ((source->mask & HDI_FORMAT) != 0) item.format = source->fmt;
		if ((source->mask & HDI_LPARAM) != 0) item.lParam = source->lParam;
		if ((source->mask & HDI_ORDER) != 0)
		{
			state->order.erase(std::find(state->order.begin(), state->order.end(), (int)wParam));
			state->order.insert(state->order.begin() + std::max(0, std::min(source->iOrder, (int)state->order.size())), (int)wParam);
		}
		if ((source->mask & HDI_WIDTH) != 0) SetHeaderItemWidth(hwnd, state, (int)wParam, std::max(0, source->cxy));
		InvalidateRect(hwnd, nullptr, TRUE);
		return TRUE;
	}
	case WM_SETCURSOR:
		if (LOWORD(lParam) == HTCLIENT)
		{
			POINT point;
			GetCursorPos(&point);
			ScreenToClient(hwnd, &point);
			SetCursor(LoadCursor(nullptr, (GetHeaderDividerFromPoint(state, point.x) >= 0)? IDC_SIZEWE: IDC_ARROW));
			return TRUE;
		}
		break;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	{
		int x = GET_X_LPARAM(lParam);
		state->dragItem = GetHeaderDividerFromPoint(state, x);
		state->resizing = (state->dragItem >= 0);
		state->moving = false;
		if (!state->resizing) state->dragItem = GetHeaderItemFromPoint(state, x);
		if (state->dragItem < 0) return 0;
		state->dragStart = x;
		state->dragStartWidth = state->items[state->order[state->dragItem]].width;
		SetCapture(hwnd);
		return 0;
	}
	case WM_MOUSEMOVE:
	{
		if ((GetCapture() != hwnd) || (state->dragItem < 0)) return 0;
		int x = GET_X_LPARAM(lParam);
		if (state->resizing)
		{
			int width = std::max(0, state->dragStartWidth + (x - state->dragStart));
			int index = state->order[state->dragItem];
			if (state->items[index].width != width) SetHeaderItemWidth(hwnd, state, index, width);
			return 0;
		}
		if ((window->style & HDS_DRAGDROP) == 0) return 0;
		if (!state->moving && (abs(x - state->dragStart) < 5)) return 0;
		state->moving = true;

		// Move the column once the mouse is over another column, as long as it'll still be over the moved column.
		int position = GetHeaderItemFromPoint(state, x);
		if ((position >= 0) && (position != state->dragItem))
		{
			int itemWidth = state->items[state->order[state->dragItem]].width;
			int targetStart = GetHeaderItemStart(state, position);
			int targetWidth = state->items[state->order[position]].width;
			bool moveNeeded = (position > state->dragItem)? (x >= ((targetStart + targetWidth) - itemWidth)): (x < (targetStart + itemWidth));
			if (moveNeeded)
			{
				int index = state->order[state->dragItem];
				state->order.erase(state->order.begin() + state->dragItem);
				state->order.insert(state->order.begin() + position, index);
				state->dragItem = position;
			}
		}
		InvalidateRect(hwnd, nullptr, TRUE);
		return 0;
	}
	case WM_LBUTTONUP:
	{
		if (GetCapture() != hwnd) return 0;
		int item = state->dragItem;
		bool clicked = !state->resizing && !state->moving && (item >= 0) && (item < (int)state->order.size());
		state->dragItem = -1;
		state->resizing = false;
		state->moving = false;
		ReleaseCapture();
		InvalidateRect(hwnd, nullptr, TRUE);
		NMHEADER notification = {};
		if (clicked)
		{
			notification.iItem = state->order[item];
			SendNotify(hwnd, notification.hdr, HDN_ITEMCLICK);
		}
		if (GetWindowObject(hwnd) != nullptr) SendNotify(hwnd, NM_RELEASEDCAPTURE);
		return 0;
	}
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Tab control
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct TabItem { std::wstring text; LPARAM lParam; int width; };
struct TabState :ControlState { std::vector<TabItem> items; int selection = -1; int firstVisible = 0; };
}

static int GetTabHeight(TabState* state) { return GetFontHeight(state->font) + 8; }

static RECT GetTabRect(TabState* state, int index)
{
	int x = 2;
	int offset = 0;
	for (int i = 0; i < index; ++i)
	{
		x += state->items[i].width;
		if (i < state->firstVisible) offset += state->items[i].width;
	}
	if (index < state->firstVisible) offset = x + state->items[index].width;
	x -= offset;
	return RECT{x, 0, x + state->items[index].width, GetTabHeight(state)};
}

static void UpdateTabs(HWND hwnd)
{
	// Scroll the tabs as required to keep the selected tab visible
	Window* window = GetWindowObject(hwnd);
	TabState* state = GetState<TabState>(hwnd);
	for (TabItem& item : state->items) item.width = MeasureText(state->font, item.text).cx + 14;
	int width = window->client.right - window->client.left;
	int totalWidth = 4;
	for (const TabItem& item : state->items) totalWidth += item.width;
	if (totalWidth <= width) state->firstVisible = 0;
	else if (state->selection >= 0)
	{
		state->firstVisible = std::min(state->firstVisible, state->selection);
		while ((state->firstVisible < state->selection) && (GetTabRect(state, state->selection).right > width)) ++state->firstVisible;
	}
	InvalidateRect(hwnd, nullptr, TRUE);
}

static int GetTabFromPoint(TabState* state, POINT point)
{
	for (int i = 0; i < (int)state->items.size(); ++i)
	{
		RECT rect = GetTabRect(state, i);
		if (PtInRect(&rect, point)) return i;
	}
	return -1;
}

static LRESULT CALLBACK TabProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<TabState>(hwnd, message, wParam, lParam, result))
	{
		if (message == WM_SETFONT) UpdateTabs(hwnd);
		return result;
	}
	Window* window = GetWindowObject(hwnd);
	TabState* state = GetState<TabState>(hwnd);
	bool validIndex = (wParam < state->items.size());
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			// The area below the tabs is left transparent, so that windows which are displayed there are visible even if
			// they're lower in the Z order.
			const DeviceContext* dc = (const DeviceContext*)hdc;
			ClearSurface(*dc->surface, window->client);
			DrawingContext context(hdc, state->font);
			const COLORREF frameColor = RGB(200, 200, 200);
			int tabHeight = GetTabHeight(state);
			context.Fill(RECT{0, 0, rect.right, tabHeight}, GetSysColor(COLOR_3DFACE));
			context.Frame(RECT{0, tabHeight - 1, rect.right, rect.bottom}, frameColor);
			SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
			for (int i = 0; i < (int)state->items.size(); ++i)
			{
				RECT tabRect = GetTabRect(state, i);
				if ((tabRect.right <= 0) || (tabRect.left >= rect.right)) continue;
				bool selected = (i == state->selection);
				if (!selected) tabRect.top += 2;
				context.Fill(tabRect, selected? RGB(255, 255, 255): RGB(236, 236, 236));
				RECT frameRect = {tabRect.left, tabRect.top, tabRect.right + 1, tabRect.bottom + (selected? 1: 0)};
				if (selected)
				{
					context.Line(frameRect.left, frameRect.top, frameRect.left, frameRect.bottom - 1, frameColor);
					context.Line(frameRect.right - 1, frameRect.top, frameRect.right - 1, frameRect.bottom - 1, frameColor);
					context.Fill(RECT{frameRect.left, frameRect.top, frameRect.right, frameRect.top + 2}, accentColor);
				}
				else context.Frame(frameRect, frameColor);
				context.Text(state->items[i].text, tabRect, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
			}
		});
		return 0;
	case WM_SIZE:
		UpdateTabs(hwnd);
		return 0;
	case WM_GETDLGCODE:
		return DLGC_WANTARROWS | DLGC_WANTCHARS;
	case WM_NCHITTEST:
	{
		POINT point = GetMessagePoint(lParam);
		ScreenToClient(hwnd, &point);
		if (GetTabFromPoint(state, point) < 0) return HTTRANSPARENT;
		break;
	}
	case WM_MOUSEWHEEL:
		state->firstVisible = std::max(0, std::min(state->firstVisible + ((GET_WHEEL_DELTA_WPARAM(wParam) > 0)? -1: 1), (int)state->items.size() - 1));
		InvalidateRect(hwnd, nullptr, TRUE);
		return 0;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	{
		int index = GetTabFromPoint(state, GetMessagePoint(lParam));
		if ((index < 0) || (index == state->selection)) return 0;
		if (SendNotify(hwnd, TCN_SELCHANGING) != 0) return 0;
		state->selection = index;
		UpdateTabs(hwnd);
		SendNotify(hwnd, TCN_SELCHANGE);
		return 0;
	}
	case WM_KEYDOWN:
	{
		int index = state->selection + ((wParam == VK_LEFT)? -1: ((wParam == VK_RIGHT)? 1: 0));
		if ((index == state->selection) || (index < 0) || (index >= (int)state->items.size())) return 0;
		state->selection = index;
		UpdateTabs(hwnd);
		SendNotify(hwnd, TCN_SELCHANGE);
		return 0;
	}
	case TCM_GETITEMCOUNT: return (LRESULT)state->items.size();
	case TCM_GETCURSEL: return state->selection;
	case TCM_SETCURSEL:
	{
		int previous = state->selection;
		state->selection = validIndex? (int)wParam: -1;
		UpdateTabs(hwnd);
		return previous;
	}
	case TCM_INSERTITEM:
	{
		const TCITEM* source = (const TCITEM*)lParam;
		int index = validIndex? (int)wParam: (int)state->items.size();
		TabItem item = {};
		if (((source->mask & TCIF_TEXT) != 0) && (source->pszText != nullptr)) item.text = source->pszText;
		if ((source->mask & TCIF_PARAM) != 0) item.lParam = source->lParam;
		state->items.insert(state->items.begin() + index, item);
		if (state->items.size() == 1) state->selection = 0;
		else if (index <= state->selection) ++state->selection;
		UpdateTabs(hwnd);
		return index;
	}
	case TCM_SETITEM:
	{
		if (!validIndex) return FALSE;
		const TCITEM* source = (const TCITEM*)lParam;
		if (((source->mask & TCIF_TEXT) != 0) && (source->pszText != nullptr)) state->items[wParam].text = source->pszText;
		if ((source->mask & TCIF_PARAM) != 0) state->items[wParam].lParam = source->lParam;
		UpdateTabs(hwnd);
		return TRUE;
	}
	case TCM_GETITEM:
	{
		if (!validIndex) return FALSE;
		TCITEM* target = (TCITEM*)lParam;
		if ((target->mask & TCIF_PARAM) != 0) target->lParam = state->items[wParam].lParam;
		if (((target->mask & TCIF_TEXT) != 0) && (target->cchTextMax > 0))
		{
			wcsncpy(target->pszText, state->items[wParam].text.c_str(), (size_t)target->cchTextMax - 1);
			target->pszText[target->cchTextMax - 1] = L'\0';
		}
		return TRUE;
	}
	case TCM_DELETEITEM:
		if (!validIndex) return FALSE;
		state->items.erase(state->items.begin() + (ptrdiff_t)wParam);
		if (state->selection == (int)wParam) state->selection = -1;
		else if (state->selection > (int)wParam) --state->selection;
		UpdateTabs(hwnd);
		return TRUE;
	case TCM_DELETEALLITEMS:
		state->items.clear();
		state->selection = -1;
		UpdateTabs(hwnd);
		return TRUE;
	case TCM_GETITEMRECT:
		if (!validIndex) return FALSE;
		*(RECT*)lParam = GetTabRect(state, (int)wParam);
		return TRUE;
	case TCM_HITTEST:
	{
		TCHITTESTINFO* info = (TCHITTESTINFO*)lParam;
		int index = GetTabFromPoint(state, info->pt);
		info->flags = (index >= 0)? TCHT_ONITEM: TCHT_NOWHERE;
		return index;
	}
	case TCM_ADJUSTRECT:
	{
		const int margin = 2;
		int direction = (wParam != 0)? -1: 1;
		RECT* rect = (RECT*)lParam;
		rect->left += margin * direction;
		rect->right -= margin * direction;
		rect->bottom -= margin * direction;
		rect->top += (GetTabHeight(state) + 1) * direction;
		return 0;
	}
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Tooltips
//----------------------------------------------------------------------------------------------------------------------
namespace {
struct Tool { HWND hwnd; UINT_PTR id; UINT flags; std::wstring text; };
struct TooltipState :ControlState { std::list<Tool> tools; int maxWidth = -1; Tool* activeTool = nullptr; };
}

static Tool* FindTool(TooltipState* state, const TOOLINFO* info)
{
	for (Tool& tool : state->tools)
	{
		if ((tool.hwnd == info->hwnd) && (tool.id == info->uId)) return &tool;
	}
	return nullptr;
}

static SIZE GetTooltipSize(TooltipState* state, const Tool* tool)
{
	RECT rect = {0, 0, (state->maxWidth > 0)? state->maxWidth: 1000, 0};
	HDC hdc = CreateCompatibleDC(nullptr);
	SelectObject(hdc, (state->font != nullptr)? state->font: GetDefaultGuiFont());
	DrawText(hdc, tool->text.c_str(), (int)tool->text.size(), &rect, DT_CALCRECT | DT_NOPREFIX | ((state->maxWidth > 0)? DT_WORDBREAK: 0));
	DeleteDC(hdc);
	return SIZE{(rect.right - rect.left) + 10, (rect.bottom - rect.top) + 6};
}

static LRESULT CALLBACK TooltipToolProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR subclassID, DWORD_PTR refData)
{
	HWND tooltip = (HWND)refData;
	TooltipState* state = GetState<TooltipState>(tooltip);
	if (state == nullptr) return DefSubclassProc(hwnd, message, wParam, lParam);
	switch (message)
	{
	case WM_NCDESTROY:
		RemoveWindowSubclass(hwnd, TooltipToolProc, subclassID);
		break;
	case WM_MOUSEMOVE:
		if (state->activeTool == nullptr)
		{
			for (Tool& tool : state->tools)
			{
				if (tool.id != (UINT_PTR)hwnd) continue;
				state->activeTool = &tool;
				SIZE size = GetTooltipSize(state, &tool);
				POINT point;
				GetCursorPos(&point);
				MONITORINFO monitorInfo;
				monitorInfo.cbSize = sizeof(monitorInfo);
				GetMonitorInfo(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitorInfo);
				int x = std::min((int)point.x + 12, (int)monitorInfo.rcWork.right - (int)size.cx);
				int y = ((point.y + 18 + size.cy) <= monitorInfo.rcWork.bottom)? (point.y + 18): (point.y - size.cy - 6);
				SetWindowPos(tooltip, HWND_TOP, x, y, size.cx, size.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
				InvalidateRect(tooltip, nullptr, TRUE);
				TRACKMOUSEEVENT trackMouseEvent = {sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0};
				TrackMouseEvent(&trackMouseEvent);
				break;
			}
		}
		break;
	case WM_MOUSELEAVE:
	case WM_LBUTTONDOWN:
		state->activeTool = nullptr;
		ShowWindow(tooltip, SW_HIDE);
		break;
	}
	return DefSubclassProc(hwnd, message, wParam, lParam);
}

static LRESULT CALLBACK TooltipProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	Window* window = GetWindowObject(hwnd);
	if (message == WM_NCCREATE) SetWindowLongPtr(hwnd, GWL_EXSTYLE, (LONG_PTR)(window->exStyle | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE));
	if (HandleCommonMessage<TooltipState>(hwnd, message, wParam, lParam, result)) return result;
	TooltipState* state = GetState<TooltipState>(hwnd);
	const TOOLINFO* info = (const TOOLINFO*)lParam;
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			DrawingContext context(hdc, state->font);
			context.Fill(rect, RGB(255, 255, 255));
			context.Frame(rect, RGB(118, 118, 118));
			SetTextColor(hdc, RGB(60, 60, 60));
			RECT textRect = {5, 3, rect.right - 5, rect.bottom - 3};
			if (state->activeTool != nullptr) context.Text(state->activeTool->text, textRect, DT_NOPREFIX | ((state->maxWidth > 0)? DT_WORDBREAK: 0));
		});
		return 0;
	case WM_NCHITTEST:
		return HTTRANSPARENT;
	case TTM_ADDTOOL:
		state->tools.push_back(Tool{info->hwnd, info->uId, info->uFlags, (info->lpszText != nullptr)? info->lpszText: L""});
		if ((info->uFlags & (TTF_SUBCLASS | TTF_IDISHWND)) == (TTF_SUBCLASS | TTF_IDISHWND)) SetWindowSubclass((HWND)info->uId, TooltipToolProc, (UINT_PTR)hwnd, (DWORD_PTR)hwnd);
		return TRUE;
	case TTM_DELTOOL:
		if (Tool* tool = FindTool(state, info))
		{
			if (state->activeTool == tool) state->activeTool = nullptr;
			state->tools.remove_if([&](const Tool& entry) { return (&entry == tool); });
		}
		return 0;
	case TTM_UPDATETIPTEXT:
		if (Tool* tool = FindTool(state, info))
		{
			tool->text = (info->lpszText != nullptr)? info->lpszText: L"";
			if (tool == state->activeTool)
			{
				SIZE size = GetTooltipSize(state, tool);
				SetWindowPos(hwnd, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
				InvalidateRect(hwnd, nullptr, TRUE);
			}
		}
		return 0;
	case TTM_TRACKACTIVATE:
		state->activeTool = (wParam != 0)? FindTool(state, info): nullptr;
		if (state->activeTool != nullptr)
		{
			SIZE size = GetTooltipSize(state, state->activeTool);
			SetWindowPos(hwnd, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
		ShowWindow(hwnd, (state->activeTool != nullptr)? SW_SHOWNA: SW_HIDE);
		return 0;
	case TTM_TRACKPOSITION:
		SetWindowPos(hwnd, nullptr, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		return 0;
	case TTM_GETBUBBLESIZE:
	{
		Tool* tool = FindTool(state, info);
		if (tool == nullptr) return 0;
		SIZE size = GetTooltipSize(state, tool);
		return MAKELONG(size.cx, size.cy);
	}
	case TTM_SETMAXTIPWIDTH:
	{
		int previous = state->maxWidth;
		state->maxWidth = (int)lParam;
		return previous;
	}
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Status bar
//----------------------------------------------------------------------------------------------------------------------
namespace { struct StatusBarState :ControlState { std::vector<int> parts = std::vector<int>(1, -1); std::vector<std::wstring> text = std::vector<std::wstring>(1); }; }

static LRESULT CALLBACK StatusBarProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<StatusBarState>(hwnd, message, wParam, lParam, result)) return result;
	StatusBarState* state = GetState<StatusBarState>(hwnd);
	switch (message)
	{
	case WM_SIZE:
	{
		// The status bar is always positioned along the bottom of the parent window
		RECT rect;
		GetClientRect(GetParent(hwnd), &rect);
		int height = GetFontHeight(state->font) + 7;
		SetWindowPos(hwnd, nullptr, 0, rect.bottom - height, rect.right, height, SWP_NOZORDER | SWP_NOACTIVATE);
		return 0;
	}
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			DrawingContext context(hdc, state->font);
			context.Fill(rect, GetSysColor(COLOR_3DFACE));
			context.Line(0, 0, rect.right, 0, RGB(215, 215, 215));
			SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
			int left = 0;
			for (size_t i = 0; i < state->parts.size(); ++i)
			{
				int right = ((state->parts[i] < 0) || (state->parts[i] > rect.right))? (int)rect.right: state->parts[i];
				context.Text(state->text[i], RECT{left + 4, 1, right - 2, rect.bottom}, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
				if (right < rect.right) context.Line(right - 1, 3, right - 1, rect.bottom - 2, RGB(215, 215, 215));
				left = right;
			}
		});
		return 0;
	case SB_SETPARTS:
		state->parts.assign((const int*)lParam, (const int*)lParam + wParam);
		state->text.resize(state->parts.size());
		InvalidateRect(hwnd, nullptr, TRUE);
		return TRUE;
	case SB_SETTEXT:
	{
		size_t index = wParam & 0xFF;
		if (index >= state->text.size()) return FALSE;
		state->text[index] = (lParam != 0)? (const wchar_t*)lParam: L"";
		InvalidateRect(hwnd, nullptr, TRUE);
		return TRUE;
	}
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Progress bar
//----------------------------------------------------------------------------------------------------------------------
namespace { struct ProgressState :ControlState { int min = 0; int max = 100; int position = 0; bool marquee = false; int marqueePosition = 0; }; }

static LRESULT CALLBACK ProgressProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<ProgressState>(hwnd, message, wParam, lParam, result)) return result;
	ProgressState* state = GetState<ProgressState>(hwnd);
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			DrawingContext context(hdc, nullptr);
			context.Fill(rect, RGB(230, 230, 230));
			context.Frame(rect, RGB(188, 188, 188));
			int width = rect.right - 2;
			RECT barRect = {1, 1, 1, rect.bottom - 1};
			if (state->marquee)
			{
				int barWidth = width / 4;
				int start = ((state->marqueePosition * (width + barWidth)) / 100) - barWidth;
				barRect.left = 1 + std::max(0, start);
				barRect.right = 1 + std::min(width, start + barWidth);
			}
			else if (state->max > state->min)
			{
				barRect.right = 1 + (int)(((int64_t)width * (state->position - state->min)) / (state->max - state->min));
			}
			if (barRect.right > barRect.left) context.Fill(barRect, accentColor);
		});
		return 0;
	case WM_TIMER:
		state->marqueePosition = (state->marqueePosition + 2) % 100;
		InvalidateRect(hwnd, nullptr, TRUE);
		return 0;
	case PBM_SETMARQUEE:
		state->marquee = (wParam != 0);
		if (state->marquee) SetTimer(hwnd, 1, (lParam > 0)? (UINT)lParam: 30, nullptr);
		else KillTimer(hwnd, 1);
		InvalidateRect(hwnd, nullptr, TRUE);
		return TRUE;
	case PBM_SETPOS:
	{
		int previous = state->position;
		state->position = std::max(state->min, std::min((int)wParam, state->max));
		if (previous != state->position) InvalidateRect(hwnd, nullptr, TRUE);
		return previous;
	}
	case PBM_SETRANGE:
	case PBM_SETRANGE32:
		state->min = (message == PBM_SETRANGE)? (int)LOWORD(lParam): (int)wParam;
		state->max = (message == PBM_SETRANGE)? (int)HIWORD(lParam): (int)lParam;
		InvalidateRect(hwnd, nullptr, TRUE);
		return 0;
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Link control
//----------------------------------------------------------------------------------------------------------------------
namespace { struct LinkSection { std::wstring text; std::wstring url; }; }

static std::vector<LinkSection> ParseLinkText(const std::wstring& text)
{
	std::vector<LinkSection> sections;
	size_t position = 0;
	while (position < text.size())
	{
		size_t tagStart = text.find(L"<a", position);
		if (tagStart == std::wstring::npos) tagStart = text.find(L"<A", position);
		size_t tagEnd = (tagStart != std::wstring::npos)? text.find(L'>', tagStart): std::wstring::npos;
		size_t linkEnd = (tagEnd != std::wstring::npos)? std::min(text.find(L"</a>", tagEnd), text.find(L"</A>", tagEnd)): std::wstring::npos;
		if (linkEnd == std::wstring::npos)
		{
			sections.push_back(LinkSection{text.substr(position), L""});
			break;
		}
		if (tagStart > position) sections.push_back(LinkSection{text.substr(position, tagStart - position), L""});
		std::wstring tag = text.substr(tagStart, tagEnd - tagStart);
		std::wstring linkText = text.substr(tagEnd + 1, linkEnd - (tagEnd + 1));
		size_t urlStart = tag.find(L'"');
		size_t urlEnd = (urlStart != std::wstring::npos)? tag.find(L'"', urlStart + 1): std::wstring::npos;
		sections.push_back(LinkSection{linkText, (urlEnd != std::wstring::npos)? tag.substr(urlStart + 1, urlEnd - (urlStart + 1)): linkText});
		position = linkEnd + 4;
	}
	return sections;
}

static LRESULT CALLBACK LinkProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (HandleCommonMessage<ControlState>(hwnd, message, wParam, lParam, result)) return result;
	Window* window = GetWindowObject(hwnd);
	ControlState* state = GetState<ControlState>(hwnd);
	auto findLink = [&](int x)
	{
		int start = 0;
		for (const LinkSection& section : ParseLinkText(window->text))
		{
			int width = MeasureText(state->font, section.text).cx;
			if ((x >= start) && (x < (start + width))) return section.url;
			start += width;
		}
		return std::wstring();
	};
	auto sendLink = [&](UINT code, const std::wstring& url)
	{
		NMLINK notification = {};
		wcsncpy(notification.item.szUrl, url.c_str(), L_MAX_URL_LENGTH - 1);
		SendNotify(hwnd, notification.hdr, code);
	};
	switch (message)
	{
	case WM_PAINT:
		PaintControl(hwnd, [&](HDC hdc, const RECT& rect)
		{
			DrawingContext context(hdc, state->font);
			FillControlBackground(hwnd, hdc, rect, WM_CTLCOLORSTATIC);
			SetBkMode(hdc, TRANSPARENT);
			COLORREF textColor = ((DeviceContext*)hdc)->textColor;
			int x = 0;
			for (const LinkSection& section : ParseLinkText(window->text))
			{
				SIZE size = MeasureText(state->font, section.text);
				bool isLink = !section.url.empty();
				SetTextColor(hdc, isLink? GetSysColor(COLOR_HOTLIGHT): textColor);
				TextOut(hdc, x, 0, section.text.c_str(), (int)section.text.size());
				if (isLink) context.Line(x, size.cy - 1, x + size.cx, size.cy - 1, GetSysColor(COLOR_HOTLIGHT));
				x += size.cx;
			}
		});
		return 0;
	case WM_SETCURSOR:
	{
		POINT point;
		GetCursorPos(&point);
		ScreenToClient(hwnd, &point);
		SetCursor(LoadCursor(nullptr, findLink(point.x).empty()? IDC_ARROW: IDC_HAND));
		return TRUE;
	}
	case WM_LBUTTONDOWN:
		SetFocus(hwnd);
		return 0;
	case WM_LBUTTONUP:
	{
		std::wstring url = findLink(GET_X_LPARAM(lParam));
		if (!url.empty()) sendLink(NM_CLICK, url);
		return 0;
	}
	case WM_KEYDOWN:
		if (wParam == VK_SPACE)
		{
			for (const LinkSection& section : ParseLinkText(window->text))
			{
				if (section.url.empty()) continue;
				sendLink(NM_RETURN, section.url);
				break;
			}
		}
		return 0;
	case LM_GETIDEALHEIGHT:
		return GetFontHeight(state->font);
	}
	return DefWindowProc(hwnd, message, wParam, lParam);
}

//----------------------------------------------------------------------------------------------------------------------
// Visual styles
//----------------------------------------------------------------------------------------------------------------------
HTHEME OpenThemeData(HWND, LPCWSTR) { return (HTHEME)1; }
HRESULT CloseThemeData(HTHEME) { return S_OK; }

HRESULT DrawThemeBackground(HTHEME, HDC hdc, int partID, int stateID, const RECT* rect, const RECT*)
{
	if (partID != BP_CHECKBOX) return E_FAIL;
	DrawCheckBox(hdc, *rect, (stateID == CBS_CHECKEDNORMAL)? BST_CHECKED: BST_UNCHECKED, false, true, false);
	return S_OK;
}

//----------------------------------------------------------------------------------------------------------------------
// Registration
//----------------------------------------------------------------------------------------------------------------------
BOOL InitCommonControlsEx(const INITCOMMONCONTROLSEX*) { return TRUE; }

void RegisterStandardControls()
{
	struct ControlClass { const wchar_t* name; WNDPROC procedure; LPCWSTR cursor; };
	const ControlClass controlClasses[] = {
		{WC_BUTTON, ButtonProc, IDC_ARROW}, {WC_STATIC, StaticProc, IDC_ARROW}, {WC_EDIT, EditProc, IDC_IBEAM}, {WC_LISTBOX, ListBoxProc, IDC_ARROW},
		{WC_COMBOBOX, ComboBoxProc, IDC_ARROW}, {L"ScrollBar", ScrollBarProc, IDC_ARROW}, {WC_HEADER, HeaderProc, IDC_ARROW}, {WC_TABCONTROL, TabProc, IDC_ARROW},
		{TOOLTIPS_CLASS, TooltipProc, IDC_ARROW}, {STATUSCLASSNAME, StatusBarProc, IDC_ARROW}, {PROGRESS_CLASS, ProgressProc, IDC_ARROW}, {WC_LINK, LinkProc, IDC_ARROW}};
	for (const ControlClass& entry : controlClasses)
	{
		WNDCLASSEX windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.style = CS_DBLCLKS | CS_GLOBALCLASS;
		windowClass.lpfnWndProc = entry.procedure;
		windowClass.hCursor = LoadCursor(nullptr, entry.cursor);
		windowClass.lpszClassName = entry.name;
		RegisterClassEx(&windowClass);
	}
}
