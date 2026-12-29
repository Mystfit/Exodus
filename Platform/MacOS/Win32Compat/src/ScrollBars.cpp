// Win32 compatibility layer - drawing and tracking of scroll bars, both for windows and for the scroll bar control.
#include "User.h"
#include <algorithm>

//----------------------------------------------------------------------------------------------------------------------
// Scroll bars
//----------------------------------------------------------------------------------------------------------------------
static int GetScrollArrowSize(const RECT& rect, bool vertical)
{
	int length = vertical? (rect.bottom - rect.top): (rect.right - rect.left);
	int thickness = vertical? (rect.right - rect.left): (rect.bottom - rect.top);
	return std::min(thickness, length / 3);
}

bool GetScrollThumb(const RECT& rect, bool vertical, const ScrollBarState& state, int& thumbStart, int& thumbEnd)
{
	// Calculates the position of the thumb, relative to the start of the scroll bar.
	int length = vertical? (rect.bottom - rect.top): (rect.right - rect.left);
	int arrowSize = GetScrollArrowSize(rect, vertical);
	int trackLength = length - (arrowSize * 2);
	int64_t range = ((int64_t)state.max - state.min) + 1;
	int64_t page = std::max(state.page, 1);
	if ((range <= page) || (trackLength < 10)) return false;
	int thumbLength = (state.page > 0)? (int)((trackLength * page) / range): 15;
	thumbLength = std::min(std::max(thumbLength, 15), trackLength - 1);
	thumbStart = arrowSize + (int)(((int64_t)(trackLength - thumbLength) * ((int64_t)state.position - state.min)) / (range - page));
	thumbEnd = thumbStart + thumbLength;
	return true;
}

void DrawArrow(HDC hdc, int centerX, int centerY, bool vertical, bool forward, COLORREF color)
{
	HGDIOBJ previousPen = SelectObject(hdc, CreatePen(PS_SOLID, 1, color));
	for (int i = 0; i < 4; ++i)
	{
		int offset = forward? (2 - i): (i - 2);
		if (vertical)
		{
			MoveToEx(hdc, centerX - i, centerY + offset, nullptr);
			LineTo(hdc, centerX + i + 1, centerY + offset);
		}
		else
		{
			MoveToEx(hdc, centerX + offset, centerY - i, nullptr);
			LineTo(hdc, centerX + offset, centerY + i + 1);
		}
	}
	DeleteObject(SelectObject(hdc, previousPen));
}

void DrawScrollBar(HDC hdc, const RECT& rect, bool vertical, const ScrollBarState& state, bool enabled)
{
	DrawingContext context(hdc, nullptr);
	context.Fill(rect, RGB(240, 240, 240));
	int thumbStart, thumbEnd;
	bool active = GetScrollThumb(rect, vertical, state, thumbStart, thumbEnd) && enabled;
	COLORREF arrowColor = active? RGB(90, 90, 90): RGB(190, 190, 190);
	int arrowSize = GetScrollArrowSize(rect, vertical);
	int centerX = (rect.left + rect.right) / 2;
	int centerY = (rect.top + rect.bottom) / 2;
	if (vertical)
	{
		DrawArrow(hdc, centerX, rect.top + (arrowSize / 2), true, false, arrowColor);
		DrawArrow(hdc, centerX, rect.bottom - (arrowSize / 2) - 1, true, true, arrowColor);
		if (active) context.Fill(RECT{rect.left + 3, rect.top + thumbStart, rect.right - 3, rect.top + thumbEnd}, RGB(180, 180, 180));
	}
	else
	{
		DrawArrow(hdc, rect.left + (arrowSize / 2), centerY, false, false, arrowColor);
		DrawArrow(hdc, rect.right - (arrowSize / 2) - 1, centerY, false, true, arrowColor);
		if (active) context.Fill(RECT{rect.left + thumbStart, rect.top + 3, rect.left + thumbEnd, rect.bottom - 3}, RGB(180, 180, 180));
	}
}

static std::function<void()> scrollRepeatFunction;
static void CALLBACK ScrollRepeatTimer(HWND, UINT, UINT_PTR, DWORD) { if (scrollRepeatFunction) scrollRepeatFunction(); }

void TrackScrollBar(Window* window, HWND target, HWND control, const RECT& screenRect, bool vertical, ScrollBarState& state, POINT start, const std::function<void()>& redraw)
{
	HWND hwnd = window->Handle();
	UINT message = vertical? WM_VSCROLL: WM_HSCROLL;
	int origin = vertical? screenRect.top: screenRect.left;
	int length = vertical? (screenRect.bottom - screenRect.top): (screenRect.right - screenRect.left);
	int startOffset = (vertical? start.y: start.x) - origin;
	int arrowSize = GetScrollArrowSize(screenRect, vertical);
	int thumbStart, thumbEnd;
	if (!GetScrollThumb(screenRect, vertical, state, thumbStart, thumbEnd)) return;

	if ((startOffset >= thumbStart) && (startOffset < thumbEnd))
	{
		// Drag the thumb
		int64_t movableRange = ((int64_t)state.max - state.min) + 1 - std::max(state.page, 1);
		int movableLength = std::max(1, (length - (arrowSize * 2)) - (thumbEnd - thumbStart));
		int startPosition = state.position;
		state.trackPosition = startPosition;
		RunMouseTrackingLoop(hwnd, [&](const MSG& mouseMessage)
		{
			if (mouseMessage.message == WM_LBUTTONUP) return false;
			if (mouseMessage.message != WM_MOUSEMOVE) return true;
			int64_t offset = ((vertical? mouseMessage.pt.y: mouseMessage.pt.x) - origin) - startOffset;
			int64_t position = startPosition + ((offset * movableRange) / movableLength);
			position = std::max<int64_t>(state.min, std::min<int64_t>(position, state.min + movableRange));
			if (position == state.trackPosition) return true;
			state.trackPosition = (int)position;
			SendMessage(target, message, MAKEWPARAM(SB_THUMBTRACK, state.trackPosition), (LPARAM)control);
			if (GetWindowObject(hwnd) == nullptr) return false;
			redraw();
			return true;
		});
		if (GetWindowObject(hwnd) != nullptr) SendMessage(target, message, MAKEWPARAM(SB_THUMBPOSITION, state.trackPosition), (LPARAM)control);
	}
	else
	{
		// Scroll by a line or a page, and repeat until the button is released.
		int command = (startOffset < arrowSize)? SB_LINEUP: ((startOffset >= (length - arrowSize))? SB_LINEDOWN: ((startOffset < thumbStart)? SB_PAGEUP: SB_PAGEDOWN));
		auto scroll = [&]
		{
			if (GetWindowObject(hwnd) == nullptr) return;
			if ((command == SB_PAGEUP) || (command == SB_PAGEDOWN))
			{
				// Stop once the thumb reaches the mouse
				if (!GetScrollThumb(screenRect, vertical, state, thumbStart, thumbEnd)) return;
				if ((command == SB_PAGEUP)? (startOffset >= thumbStart): (startOffset < thumbEnd)) return;
			}
			SendMessage(target, message, (WPARAM)command, (LPARAM)control);
			if (GetWindowObject(hwnd) != nullptr) redraw();
		};
		scroll();
		int repeatCount = 0;
		scrollRepeatFunction = [&] { if (++repeatCount > 5) scroll(); };
		UINT_PTR timerID = SetTimer(nullptr, 0, 60, ScrollRepeatTimer);
		RunMouseTrackingLoop(hwnd, [&](const MSG& mouseMessage) { return (mouseMessage.message != WM_LBUTTONUP); });
		KillTimer(nullptr, timerID);
		scrollRepeatFunction = nullptr;
	}
	if (GetWindowObject(hwnd) != nullptr) SendMessage(target, message, SB_ENDSCROLL, (LPARAM)control);
}
