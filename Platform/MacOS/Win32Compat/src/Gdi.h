// Internal definitions for the GDI part of the Win32 compatibility layer
#ifndef __WIN32COMPAT_GDI_H__
#define __WIN32COMPAT_GDI_H__
#include "Common.h"
#include <CoreGraphics/CoreGraphics.h>
#include <memory>
#include <string>
#include <vector>

// A bitmap which can be drawn to. All drawing coordinates are given in points, with the surface holding "scale" pixels for
// each point, so that text and lines are drawn at the full resolution on high density displays. Pixels are stored as
// premultiplied 32-bit ARGB values, with the first row at the top.
struct Surface
{
	Surface(int width, int height, int scale, uint32_t fill);
	~Surface();
	Surface(const Surface&) = delete;
	Surface& operator=(const Surface&) = delete;
	uint32_t* Row(int pixelY) { return pixels.data() + ((size_t)pixelY * pixelWidth); }
	const uint32_t* Row(int pixelY) const { return pixels.data() + ((size_t)pixelY * pixelWidth); }

	int width;
	int height;
	int scale;
	int pixelWidth;
	int pixelHeight;
	std::vector<uint32_t> pixels;
	CGContextRef context; // Uses a flipped coordinate system, with the origin at the top left, in points.
};
typedef std::shared_ptr<Surface> SurfacePtr;

enum class GdiObjectType { Brush, Pen, Font, Bitmap, Region, Icon };
struct GdiObject
{
	GdiObject(GdiObjectType type) :type(type), stock(false) { }
	virtual ~GdiObject() { }
	GdiObjectType type;
	bool stock; // Stock and shared objects are never deleted
};
struct BrushObject :GdiObject { BrushObject(COLORREF color, bool null) :GdiObject(GdiObjectType::Brush), color(color), null(null) { } COLORREF color; bool null; };
struct PenObject :GdiObject { PenObject(COLORREF color, int width, bool null, bool alternate) :GdiObject(GdiObjectType::Pen), color(color), width(width), null(null), alternate(alternate) { } COLORREF color; int width; bool null; bool alternate; };
struct BitmapObject :GdiObject { BitmapObject() :GdiObject(GdiObjectType::Bitmap), bits(nullptr), bitsPerPixel(0), topDown(false) { } ~BitmapObject() { free(bits); } SurfacePtr surface; void* bits; int bitsPerPixel; bool topDown; };
struct RegionObject :GdiObject { RegionObject(const RECT& rect) :GdiObject(GdiObjectType::Region), rect(rect) { } RECT rect; };
struct FontObject;

// Icons and cursors
struct IconObject :GdiObject
{
	IconObject() :GdiObject(GdiObjectType::Icon), hotSpotX(0), hotSpotY(0), systemCursorID(0) { }
	SurfacePtr image;
	int hotSpotX, hotSpotY;
	int systemCursorID;
};

struct DeviceContext
{
	SurfacePtr surface;
	HWND window = nullptr; // Only set for a window device context
	int originX = 0, originY = 0;
	RECT bounds = {}; // Limits of the drawable area, relative to the surface.
	RECT clip = {}; // Selected clipping region, relative to the surface.
	BrushObject* brush = nullptr;
	PenObject* pen = nullptr;
	FontObject* font = nullptr;
	BitmapObject* bitmap = nullptr;
	COLORREF textColor = RGB(0, 0, 0);
	COLORREF backgroundColor = RGB(255, 255, 255);
	int backgroundMode = OPAQUE;
	UINT textAlign = TA_LEFT | TA_TOP;
	POINT position = {};
};

int GetDisplayScale();
inline uint32_t ColorToPixel(COLORREF color) { return 0xFF000000u | ((uint32_t)GetRValue(color) << 16) | ((uint32_t)GetGValue(color) << 8) | GetBValue(color); }
inline bool IntersectRects(RECT& target, const RECT& other)
{
	target.left = __max(target.left, other.left);
	target.top = __max(target.top, other.top);
	target.right = __min(target.right, other.right);
	target.bottom = __min(target.bottom, other.bottom);
	return (target.left < target.right) && (target.top < target.bottom);
}

DeviceContext* CreateDeviceContext(const SurfacePtr& surface);
void SetDeviceContextBounds(DeviceContext* dc, const RECT& bounds, int originX, int originY);
// Blends one surface over another. The target position and clipping rectangle are in points.
void CompositeSurface(Surface& target, const Surface& source, int x, int y, const RECT& clip);
void ClearSurface(Surface& surface, const RECT& rect);
// Averages each block of pixels from the source, which has a scale that is a multiple of the scale of the target.
void ReduceSurface(Surface& target, const Surface& source);
void DrawIconObject(HDC hdc, const IconObject* icon, int x, int y, int width, int height, bool disabled);
IconObject* CreateIconFromImageData(const unsigned char* data, size_t size, bool hasHotSpot);
IconObject* LoadIconFile(const unsigned char* data, size_t size, int preferredWidth);
CGImageRef CreateImageFromSurface(const Surface& surface);
HFONT GetDefaultGuiFont();

// Selects a font for drawing text, and provides shorthand functions for simple drawing operations.
class DrawingContext
{
public:
	DrawingContext(HDC hdc, HFONT font) :hdc(hdc), previousFont(SelectObject(hdc, (font != nullptr)? font: GetDefaultGuiFont())) { SetBkMode(hdc, TRANSPARENT); }
	~DrawingContext() { SelectObject(hdc, previousFont); }
	void Fill(const RECT& rect, COLORREF color) { HBRUSH brush = CreateSolidBrush(color); FillRect(hdc, &rect, brush); DeleteObject(brush); }
	void Frame(const RECT& rect, COLORREF color) { HBRUSH brush = CreateSolidBrush(color); FrameRect(hdc, &rect, brush); DeleteObject(brush); }
	void Line(int x1, int y1, int x2, int y2, COLORREF color)
	{
		HGDIOBJ previousPen = SelectObject(hdc, CreatePen(PS_SOLID, 1, color));
		MoveToEx(hdc, x1, y1, nullptr);
		LineTo(hdc, x2, y2);
		DeleteObject(SelectObject(hdc, previousPen));
	}
	void Text(const std::wstring& text, RECT rect, UINT flags) { DrawText(hdc, text.c_str(), (int)text.size(), &rect, flags); }

	HDC hdc;
private:
	HGDIOBJ previousFont;
};

#endif
