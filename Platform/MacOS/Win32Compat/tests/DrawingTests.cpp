#include "Gdi.h"
#include "Test.h"

namespace {
struct Canvas
{
	Canvas(int width, int height, int scale = 1) :surface(std::make_shared<Surface>(width, height, scale, 0xFFFFFFFFu)), dc(CreateDeviceContext(surface)) { }
	~Canvas() { DeleteDC((HDC)dc); }
	uint32_t Pixel(int x, int y) const { return surface->Row(y)[x]; }
	bool IsBlank() const { for (uint32_t pixel : surface->pixels) { if (pixel != 0xFFFFFFFFu) return false; } return true; }
	SurfacePtr surface;
	DeviceContext* dc;
};
}

TEST(FillRectUsesExactEdges)
{
	Canvas canvas(10, 10, 2);
	RECT rect = {2, 3, 5, 6};
	HBRUSH brush = CreateSolidBrush(RGB(255, 0, 0));
	FillRect((HDC)canvas.dc, &rect, brush);
	DeleteObject(brush);
	CHECK(canvas.Pixel(4, 6) == 0xFFFF0000u);
	CHECK(canvas.Pixel(9, 11) == 0xFFFF0000u);
	CHECK(canvas.Pixel(3, 6) == 0xFFFFFFFFu);
	CHECK(canvas.Pixel(10, 11) == 0xFFFFFFFFu);
	CHECK(canvas.Pixel(9, 12) == 0xFFFFFFFFu);
}

TEST(ReducedPixelsAreAveraged)
{
	Surface source(2, 1, 2, 0xFFFFFFFFu);
	source.Row(0)[0] = source.Row(1)[1] = 0xFF000000u;
	Surface target(2, 1, 1, 0);
	ReduceSurface(target, source);
	CHECK(target.Row(0)[0] == 0xFF808080u);
	CHECK(target.Row(0)[1] == 0xFFFFFFFFu);
}

TEST(TextIsMeasuredAndDrawn)
{
	Canvas canvas(100, 30);
	SelectObject((HDC)canvas.dc, GetDefaultGuiFont());
	SIZE shortSize, longSize;
	GetTextExtentPoint32((HDC)canvas.dc, L"Exo", 3, &shortSize);
	GetTextExtentPoint32((HDC)canvas.dc, L"Exodus", 6, &longSize);
	CHECK((shortSize.cx > 0) && (longSize.cx > shortSize.cx) && (shortSize.cy == longSize.cy));
	CHECK(canvas.IsBlank());
	TextOut((HDC)canvas.dc, 2, 2, L"Exodus", 6);
	CHECK(!canvas.IsBlank());
}

TEST(TextWithSurrogatePairsIsDrawn)
{
	Canvas canvas(60, 40);
	SelectObject((HDC)canvas.dc, GetDefaultGuiFont());
	std::wstring text = FromUTF8("\xF0\x9F\x8E\xAE");
	TextOut((HDC)canvas.dc, 2, 2, text.c_str(), (int)text.size());
	CHECK(!canvas.IsBlank());
	const wchar_t unpaired[] = {(wchar_t)0xD83C, 0}; // This only needs to be handled without failing
	SIZE size;
	CHECK(GetTextExtentPoint32((HDC)canvas.dc, unpaired, 1, &size));
}
