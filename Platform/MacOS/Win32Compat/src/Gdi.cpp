// Win32 compatibility layer - GDI. Everything is drawn into bitmaps in memory, using CoreGraphics and CoreText.
#include "Gdi.h"
#include "Platform.h"
#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <unordered_map>

//----------------------------------------------------------------------------------------------------------------------
// Surfaces
//----------------------------------------------------------------------------------------------------------------------
static CGColorSpaceRef GetColorSpace()
{
	static CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
	return colorSpace;
}

int GetDisplayScale() { return PlatformGetMaxDisplayScale(); }

Surface::Surface(int width, int height, int scale, uint32_t fill)
:width(__max(width, 1)), height(__max(height, 1)), scale(scale)
{
	pixelWidth = this->width * scale;
	pixelHeight = this->height * scale;
	pixels.assign((size_t)pixelWidth * pixelHeight, fill);
	context = CGBitmapContextCreate(pixels.data(), pixelWidth, pixelHeight, 8, (size_t)pixelWidth * 4, GetColorSpace(), (uint32_t)kCGImageAlphaPremultipliedFirst | (uint32_t)kCGBitmapByteOrder32Little);
	CGContextTranslateCTM(context, 0, pixelHeight);
	CGContextScaleCTM(context, scale, -scale);
	CGContextSetTextMatrix(context, CGAffineTransformMakeScale(1, -1));

	// Subpixel smoothing can't be used since the text may be drawn over a transparent background
	CGContextSetShouldSmoothFonts(context, false);
	CGContextSetShouldSubpixelQuantizeFonts(context, false);
}

Surface::~Surface() { CGContextRelease(context); }

CGImageRef CreateImageFromSurface(const Surface& surface)
{
	CGContextFlush(surface.context);
	return CGBitmapContextCreateImage(surface.context);
}

void ClearSurface(Surface& surface, const RECT& rect)
{
	RECT area = {0, 0, surface.width, surface.height};
	if (!IntersectRects(area, rect)) return;
	for (int y = area.top * surface.scale; y < area.bottom * surface.scale; ++y)
	{
		std::fill(surface.Row(y) + (area.left * surface.scale), surface.Row(y) + (area.right * surface.scale), 0);
	}
}

static inline uint32_t BlendPixel(uint32_t target, uint32_t source)
{
	uint32_t alpha = source >> 24;
	if (alpha == 0xFF) return source;
	if (alpha == 0) return target;
	uint32_t inverse = 255 - alpha;
	uint32_t rb = (target & 0x00FF00FF) * inverse + 0x00800080;
	rb = ((rb + ((rb >> 8) & 0x00FF00FF)) >> 8) & 0x00FF00FF;
	uint32_t ag = ((target >> 8) & 0x00FF00FF) * inverse + 0x00800080;
	ag = (ag + ((ag >> 8) & 0x00FF00FF)) & 0xFF00FF00;
	return source + (rb | ag);
}

void CompositeSurface(Surface& target, const Surface& source, int x, int y, const RECT& clip)
{
	RECT area = {x, y, x + source.width, y + source.height};
	RECT targetArea = {0, 0, target.width, target.height};
	if (!IntersectRects(area, clip) || !IntersectRects(area, targetArea)) return;
	int columnStart = area.left * target.scale;
	int columnCount = (area.right - area.left) * target.scale;
	for (int row = area.top * target.scale; row < area.bottom * target.scale; ++row)
	{
		int sourceRow = ((row - (y * target.scale)) * source.scale) / target.scale;
		uint32_t* targetPixels = target.Row(row) + columnStart;
		const uint32_t* sourcePixels = source.Row(sourceRow);
		int sourceOffset = columnStart - (x * target.scale);
		if (source.scale == target.scale)
		{
			sourcePixels += sourceOffset;
			for (int i = 0; i < columnCount; ++i) targetPixels[i] = BlendPixel(targetPixels[i], sourcePixels[i]);
		}
		else
		{
			for (int i = 0; i < columnCount; ++i) targetPixels[i] = BlendPixel(targetPixels[i], sourcePixels[((sourceOffset + i) * source.scale) / target.scale]);
		}
	}
}

void ReduceSurface(Surface& target, const Surface& source)
{
	int factor = source.scale / target.scale;
	unsigned int samples = (unsigned int)(factor * factor);
	for (int y = 0; y < target.pixelHeight; ++y)
	{
		uint32_t* targetRow = target.Row(y);
		for (int x = 0; x < target.pixelWidth; ++x)
		{
			unsigned int blue = 0, green = 0, red = 0;
			for (int sampleY = 0; sampleY < factor; ++sampleY)
			{
				const uint32_t* sourcePixel = source.Row((y * factor) + sampleY) + (x * factor);
				for (int sampleX = 0; sampleX < factor; ++sampleX)
				{
					blue += sourcePixel[sampleX] & 0xFF;
					green += (sourcePixel[sampleX] >> 8) & 0xFF;
					red += (sourcePixel[sampleX] >> 16) & 0xFF;
				}
			}
			unsigned int rounding = samples / 2;
			targetRow[x] = 0xFF000000u | (((red + rounding) / samples) << 16) | (((green + rounding) / samples) << 8) | ((blue + rounding) / samples);
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Fonts
//----------------------------------------------------------------------------------------------------------------------
struct FontObject :GdiObject
{
	FontObject(const LOGFONT& logFont);
	~FontObject() { CFRelease(font); }


	LOGFONT logFont;
	CTFontRef font;
	bool fixedPitch;
	int characterWidth;
	int ascent, descent;
};

FontObject::FontObject(const LOGFONT& logFont)
:GdiObject(GdiObjectType::Font), logFont(logFont)
{
	// Select a font which is present on macOS, with metrics which are close to the requested Windows font. The dialog
	// layouts are designed for Tahoma, which is included with macOS.
	std::wstring faceName = logFont.lfFaceName;
	bool isDialogFont = (faceName.find(L"MS ") == 0) || (faceName == L"Tahoma");
	fixedPitch = (!isDialogFont && ((logFont.lfPitchAndFamily & 0x3) == FIXED_PITCH)) || (faceName.find(L"Courier") == 0) || (faceName.find(L"Consolas") == 0) || (faceName.find(L"Lucida Console") == 0);
	CFStringRef name = fixedPitch? CFSTR("Menlo"): CFSTR("Tahoma");
	double size = (logFont.lfHeight != 0)? std::abs((double)logFont.lfHeight): 11.0;
	font = CTFontCreateWithName(name, size, nullptr);
	if (logFont.lfHeight > 0)
	{
		// A positive height specifies the height of the whole character cell, instead of the em height.
		double cellHeight = CTFontGetAscent(font) + CTFontGetDescent(font);
		CFRelease(font);
		size = std::max(1.0, std::floor((size * size) / cellHeight));
		font = CTFontCreateWithName(name, size, nullptr);
	}
	if (logFont.lfWeight >= 600)
	{
		CTFontRef boldFont = CTFontCreateCopyWithSymbolicTraits(font, 0, nullptr, kCTFontTraitBold, kCTFontTraitBold);
		if (boldFont != nullptr)
		{
			CFRelease(font);
			font = boldFont;
		}
	}
	ascent = (int)std::lround(CTFontGetAscent(font));
	descent = (int)std::ceil(CTFontGetDescent(font) - 0.25);
	UniChar character = fixedPitch? '0': 'x';
	CGGlyph glyph;
	CGSize advance = {};
	CTFontGetGlyphsForCharacters(font, &character, &glyph, 1);
	CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &advance, 1);
	characterWidth = std::max(1, (int)std::lround(advance.width));
}

static CFStringRef CreateCFString(const wchar_t* text, int length)
{
	std::vector<UniChar> characters(text, text + length);
	return CFStringCreateWithCharacters(nullptr, characters.data(), length);
}

static CTLineRef CreateTextLine(FontObject* font, const wchar_t* text, int length)
{
	CFStringRef string = CreateCFString(text, length);
	// Hinted text at small sizes is slightly narrower on Windows. Dialogs are designed for that width, so match it.
	double kerningValue = (!font->fixedPitch && (CTFontGetSize(font->font) < 12.0))? -0.25: 0.0;
	CFNumberRef kerning = CFNumberCreate(nullptr, kCFNumberDoubleType, &kerningValue);
	const void* keys[] = {kCTFontAttributeName, kCTForegroundColorFromContextAttributeName, kCTKernAttributeName};
	const void* values[] = {font->font, kCFBooleanTrue, kerning};
	CFDictionaryRef attributes = CFDictionaryCreate(nullptr, keys, values, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CFAttributedStringRef attributedString = CFAttributedStringCreate(nullptr, string, attributes);
	CTLineRef line = CTLineCreateWithAttributedString(attributedString);
	CFRelease(attributedString);
	CFRelease(attributes);
	CFRelease(kerning);
	CFRelease(string);
	return line;
}

static int MeasureTextWidth(FontObject* font, const wchar_t* text, int length)
{
	if (length <= 0) return 0;
	if (font->fixedPitch) return font->characterWidth * length;
	CTLineRef line = CreateTextLine(font, text, length);
	double width = CTLineGetTypographicBounds(line, nullptr, nullptr, nullptr);
	CFRelease(line);
	return (int)std::ceil(width);
}

//----------------------------------------------------------------------------------------------------------------------
// Object management
//----------------------------------------------------------------------------------------------------------------------
template<class T> static T* MakeStock(T* object) { object->stock = true; return object; }

HGDIOBJ GetStockObject(int index)
{
	static GdiObject* whiteBrush = MakeStock(new BrushObject(RGB(255, 255, 255), false));
	static GdiObject* blackBrush = MakeStock(new BrushObject(RGB(0, 0, 0), false));
	static GdiObject* nullBrush = MakeStock(new BrushObject(RGB(0, 0, 0), true));
	static GdiObject* blackPen = MakeStock(new PenObject(RGB(0, 0, 0), 1, false, false));
	static GdiObject* nullPen = MakeStock(new PenObject(RGB(0, 0, 0), 1, true, false));
	switch (index)
	{
	case WHITE_BRUSH: return whiteBrush;
	case BLACK_BRUSH: return blackBrush;
	case NULL_BRUSH: return nullBrush;
	case BLACK_PEN: return blackPen;
	case NULL_PEN: return nullPen;
	case SYSTEM_FONT:
	case DEFAULT_GUI_FONT: return GetDefaultGuiFont();
	}
	return nullptr;
}

HFONT GetDefaultGuiFont()
{
	static GdiObject* font = []
	{
		LOGFONT logFont = {};
		logFont.lfHeight = -11;
		logFont.lfWeight = FW_NORMAL;
		wcscpy(logFont.lfFaceName, L"MS Shell Dlg");
		return MakeStock(new FontObject(logFont));
	}();
	return (HFONT)font;
}

BOOL DeleteObject(HGDIOBJ object)
{
	if ((object == nullptr) || (object == HGDI_ERROR)) return FALSE;
	GdiObject* gdiObject = (GdiObject*)object;
	if (!gdiObject->stock) delete gdiObject;
	return TRUE;
}

int GetObject(HANDLE object, int bufferSize, LPVOID buffer)
{
	GdiObject* gdiObject = (GdiObject*)object;
	if ((gdiObject == nullptr) || (gdiObject->type != GdiObjectType::Font) || (bufferSize < (int)sizeof(LOGFONT))) return 0;
	memcpy(buffer, &((FontObject*)gdiObject)->logFont, sizeof(LOGFONT));
	return sizeof(LOGFONT);
}

HBRUSH CreateSolidBrush(COLORREF color) { return (HBRUSH)(GdiObject*)new BrushObject(color, false); }
HPEN CreatePen(int style, int width, COLORREF color) { return (HPEN)(GdiObject*)new PenObject(color, std::max(width, 1), style == PS_NULL, style == PS_DOT); }
HPEN ExtCreatePen(DWORD penStyle, DWORD width, const LOGBRUSH* brush, DWORD, const DWORD*) { return (HPEN)(GdiObject*)new PenObject(brush->lbColor, (int)std::max(width, (DWORD)1), false, (penStyle & 0xF) == PS_ALTERNATE); }
HRGN CreateRectRgnIndirect(const RECT* rect) { return (HRGN)(GdiObject*)new RegionObject(*rect); }
HFONT CreateFontIndirect(const LOGFONT* font) { return (HFONT)(GdiObject*)new FontObject(*font); }

HFONT CreateFont(int height, int width, int, int, int weight, DWORD italic, DWORD underline, DWORD strikeOut, DWORD charSet, DWORD, DWORD, DWORD, DWORD pitchAndFamily, LPCWSTR faceName)
{
	LOGFONT logFont = {};
	logFont.lfHeight = height;
	logFont.lfWidth = width;
	logFont.lfWeight = weight;
	logFont.lfItalic = (BYTE)italic;
	logFont.lfUnderline = (BYTE)underline;
	logFont.lfStrikeOut = (BYTE)strikeOut;
	logFont.lfCharSet = (BYTE)charSet;
	logFont.lfPitchAndFamily = (BYTE)pitchAndFamily;
	if (faceName != nullptr) wcsncpy(logFont.lfFaceName, faceName, LF_FACESIZE - 1);
	return CreateFontIndirect(&logFont);
}

//----------------------------------------------------------------------------------------------------------------------
// System colors
//----------------------------------------------------------------------------------------------------------------------
DWORD GetSysColor(int index)
{
	switch (index)
	{
	case COLOR_WINDOW: case COLOR_HIGHLIGHTTEXT: case COLOR_BTNHIGHLIGHT: return RGB(255, 255, 255);
	case COLOR_HIGHLIGHT: return RGB(0, 99, 225);
	case COLOR_3DFACE: case COLOR_MENU: case COLOR_SCROLLBAR: return RGB(240, 240, 240);
	case COLOR_3DSHADOW: return RGB(160, 160, 160);
	case COLOR_3DDKSHADOW: case COLOR_WINDOWFRAME: return RGB(105, 105, 105);
	case COLOR_3DLIGHT: return RGB(227, 227, 227);
	case COLOR_GRAYTEXT: return RGB(131, 131, 131);
	case COLOR_APPWORKSPACE: return RGB(171, 171, 171);
	case COLOR_ACTIVECAPTION: return RGB(191, 205, 219);
	case COLOR_INACTIVECAPTION: return RGB(222, 226, 231);
	case COLOR_INFOBK: return RGB(255, 255, 230);
	case COLOR_HOTLIGHT: return RGB(0, 102, 204);
	}
	return RGB(0, 0, 0);
}

HBRUSH GetSysColorBrush(int index)
{
	static std::mutex mutex;
	static std::map<int, HBRUSH> brushes;
	std::unique_lock<std::mutex> lock(mutex);
	HBRUSH& brush = brushes[index];
	if (brush == nullptr)
	{
		brush = CreateSolidBrush(GetSysColor(index));
		((GdiObject*)brush)->stock = true;
	}
	return brush;
}

//----------------------------------------------------------------------------------------------------------------------
// Device contexts
//----------------------------------------------------------------------------------------------------------------------
DeviceContext* CreateDeviceContext(const SurfacePtr& surface)
{
	DeviceContext* dc = new DeviceContext();
	dc->surface = surface;
	dc->brush = (BrushObject*)GetStockObject(WHITE_BRUSH);
	dc->pen = (PenObject*)GetStockObject(BLACK_PEN);
	dc->font = (FontObject*)(GdiObject*)GetStockObject(SYSTEM_FONT);
	SetDeviceContextBounds(dc, RECT{0, 0, surface->width, surface->height}, 0, 0);
	return dc;
}

void SetDeviceContextBounds(DeviceContext* dc, const RECT& bounds, int originX, int originY)
{
	dc->originX = originX;
	dc->originY = originY;
	dc->bounds = RECT{0, 0, dc->surface->width, dc->surface->height};
	if (!IntersectRects(dc->bounds, bounds)) dc->bounds = RECT{0, 0, 0, 0};
	dc->clip = dc->bounds;
}

HDC CreateCompatibleDC(HDC)
{
	return (HDC)CreateDeviceContext(std::make_shared<Surface>(1, 1, 1, 0xFF000000u));
}

BOOL DeleteDC(HDC hdc)
{
	delete (DeviceContext*)hdc;
	return TRUE;
}

HBITMAP CreateCompatibleBitmap(HDC, int width, int height)
{
	BitmapObject* bitmap = new BitmapObject();
	bitmap->surface = std::make_shared<Surface>(width, height, GetDisplayScale(), 0xFF000000u);
	return (HBITMAP)(GdiObject*)bitmap;
}

// Loads image data from a device independent bitmap into a surface. If the bitmap has an alpha channel, the color data is
// already premultiplied, as required by AlphaBlend.
static void LoadDIBits(Surface& surface, const BITMAPINFOHEADER& header, const RGBQUAD* palette, const void* bits, int startLine, int lineCount)
{
	int height = std::abs(header.biHeight);
	size_t stride = ((((size_t)header.biWidth * header.biBitCount) + 31) / 32) * 4;
	for (int line = 0; line < lineCount; ++line)
	{
		const unsigned char* source = (const unsigned char*)bits + (stride * line);
		int bitmapRow = startLine + line;
		int targetRow = (header.biHeight < 0)? bitmapRow: ((height - 1) - bitmapRow);
		if ((targetRow < 0) || (targetRow >= surface.height)) continue;
		for (int x = 0; x < std::min(surface.width, (int)header.biWidth); ++x)
		{
			uint32_t pixel;
			switch (header.biBitCount)
			{
			case 32: memcpy(&pixel, source + (x * 4), 4); break;
			case 24: pixel = 0xFF000000u | ((uint32_t)source[x * 3 + 2] << 16) | ((uint32_t)source[x * 3 + 1] << 8) | source[x * 3]; break;
			default:
			{
				unsigned int index = (source[(x * header.biBitCount) / 8] >> (8 - header.biBitCount - ((x * header.biBitCount) % 8))) & ((1u << header.biBitCount) - 1);
				pixel = 0xFF000000u | ((uint32_t)palette[index].rgbRed << 16) | ((uint32_t)palette[index].rgbGreen << 8) | palette[index].rgbBlue;
			}
			}
			for (int pixelY = 0; pixelY < surface.scale; ++pixelY)
			{
				std::fill_n(surface.Row((targetRow * surface.scale) + pixelY) + (x * surface.scale), surface.scale, pixel);
			}
		}
	}
}

HBITMAP CreateDIBSection(HDC, const BITMAPINFO* info, UINT, void** bits, HANDLE, DWORD)
{
	// The caller is able to write to the buffer we return here directly at any time, so its content needs to be converted
	// each time the bitmap is used as a source.
	BitmapObject* bitmap = new BitmapObject();
	const BITMAPINFOHEADER& header = info->bmiHeader;
	int height = std::abs(header.biHeight);
	size_t stride = ((((size_t)header.biWidth * header.biBitCount) + 31) / 32) * 4;
	bitmap->surface = std::make_shared<Surface>(header.biWidth, height, 1, 0);
	bitmap->bits = calloc(height, stride);
	bitmap->bitsPerPixel = header.biBitCount;
	bitmap->topDown = (header.biHeight < 0);
	if (bits != nullptr) *bits = bitmap->bits;
	return (HBITMAP)(GdiObject*)bitmap;
}

static void UpdateDIBSection(BitmapObject* bitmap)
{
	if ((bitmap == nullptr) || (bitmap->bits == nullptr)) return;
	BITMAPINFOHEADER header = {};
	header.biWidth = bitmap->surface->width;
	header.biHeight = bitmap->topDown? -bitmap->surface->height: bitmap->surface->height;
	header.biBitCount = (WORD)bitmap->bitsPerPixel;
	LoadDIBits(*bitmap->surface, header, nullptr, bitmap->bits, 0, bitmap->surface->height);
}

int SetDIBits(HDC, HBITMAP bitmap, UINT startLine, UINT lineCount, const void* bits, const BITMAPINFO* info, UINT)
{
	BitmapObject* target = (BitmapObject*)(GdiObject*)bitmap;
	if (target->bits != nullptr)
	{
		size_t stride = ((((size_t)target->surface->width * target->bitsPerPixel) + 31) / 32) * 4;
		memcpy((char*)target->bits + (startLine * stride), bits, lineCount * stride);
		return (int)lineCount;
	}
	LoadDIBits(*target->surface, info->bmiHeader, &info->bmiColors[0], bits, (int)startLine, (int)lineCount);
	if (info->bmiHeader.biBitCount == 32)
	{
		// A device dependent bitmap has no alpha channel
		for (uint32_t& pixel : target->surface->pixels) pixel |= 0xFF000000u;
	}
	return (int)lineCount;
}

HGDIOBJ SelectObject(HDC hdc, HGDIOBJ object)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	GdiObject* gdiObject = (GdiObject*)object;
	if ((dc == nullptr) || (gdiObject == nullptr)) return nullptr;
	auto exchange = [&](auto*& target)
	{
		GdiObject* previous = target;
		target = static_cast<std::remove_reference_t<decltype(target)>>(gdiObject);
		return (HGDIOBJ)previous;
	};
	switch (gdiObject->type)
	{
	case GdiObjectType::Brush: return exchange(dc->brush);
	case GdiObjectType::Pen: return exchange(dc->pen);
	case GdiObjectType::Font: return exchange(dc->font);
	case GdiObjectType::Bitmap:
	{
		// A placeholder bitmap is provided as the previous object for a new device context, since callers treat a null
		// result as an error.
		static BitmapObject* defaultBitmap = []
		{
			BitmapObject* bitmap = MakeStock(new BitmapObject());
			bitmap->surface = std::make_shared<Surface>(1, 1, 1, 0xFF000000u);
			return bitmap;
		}();
		if (dc->bitmap == nullptr) dc->bitmap = defaultBitmap;
		HGDIOBJ previous = exchange(dc->bitmap);
		dc->surface = dc->bitmap->surface;
		SetDeviceContextBounds(dc, RECT{0, 0, dc->surface->width, dc->surface->height}, 0, 0);
		return previous;
	}
	default:
		return nullptr;
	}
}

int GetDeviceCaps(HDC, int index) { return ((index == LOGPIXELSX) || (index == LOGPIXELSY))? 96: 0; }

int SelectClipRgn(HDC hdc, HRGN region)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	dc->clip = dc->bounds;
	if (region == nullptr) return SIMPLEREGION;
	RECT rect = ((RegionObject*)(GdiObject*)region)->rect;

	// Clipping regions for a window are always given in client coordinates
	rect.left += dc->originX; rect.right += dc->originX;
	rect.top += dc->originY; rect.bottom += dc->originY;
	if (IntersectRects(dc->clip, rect)) return SIMPLEREGION;
	dc->clip = RECT{0, 0, 0, 0};
	return NULLREGION;
}

template<class T> static T ExchangeValue(T& target, T value) { T previous = target; target = value; return previous; }
COLORREF SetTextColor(HDC hdc, COLORREF color) { return ExchangeValue(((DeviceContext*)hdc)->textColor, color); }
COLORREF SetBkColor(HDC hdc, COLORREF color) { return ExchangeValue(((DeviceContext*)hdc)->backgroundColor, color); }
int SetBkMode(HDC hdc, int mode) { return ExchangeValue(((DeviceContext*)hdc)->backgroundMode, mode); }
UINT SetTextAlign(HDC hdc, UINT align) { return ExchangeValue(((DeviceContext*)hdc)->textAlign, align); }
int SetStretchBltMode(HDC, int) { return COLORONCOLOR; }

//----------------------------------------------------------------------------------------------------------------------
// Drawing helpers
//----------------------------------------------------------------------------------------------------------------------
// Runs a function for each row of pixels within a rectangle, given in logical coordinates.
template<class F> static void ForEachRow(DeviceContext* dc, RECT rect, F function)
{
	rect.left += dc->originX; rect.right += dc->originX;
	rect.top += dc->originY; rect.bottom += dc->originY;
	if (!IntersectRects(rect, dc->clip)) return;
	Surface& surface = *dc->surface;
	int count = (rect.right - rect.left) * surface.scale;
	for (int y = rect.top * surface.scale; y < rect.bottom * surface.scale; ++y)
	{
		function(surface.Row(y) + (rect.left * surface.scale), count);
	}
}

static void FillArea(DeviceContext* dc, const RECT& rect, COLORREF color)
{
	uint32_t pixel = ColorToPixel(color);
	ForEachRow(dc, rect, [&](uint32_t* pixels, int count) { std::fill_n(pixels, count, pixel); });
}

namespace {
// Prepares the CoreGraphics context for the surface for drawing in logical coordinates
struct ScopedContext
{
	ScopedContext(DeviceContext* dc) :context(dc->surface->context)
	{
		CGContextSaveGState(context);
		CGContextClipToRect(context, CGRectMake(dc->clip.left, dc->clip.top, dc->clip.right - dc->clip.left, dc->clip.bottom - dc->clip.top));
		CGContextTranslateCTM(context, dc->originX, dc->originY);
	}
	~ScopedContext() { CGContextRestoreGState(context); }
	void SetFill(COLORREF color) { CGContextSetRGBFillColor(context, GetRValue(color) / 255.0, GetGValue(color) / 255.0, GetBValue(color) / 255.0, 1.0); }
	void SetStroke(COLORREF color) { CGContextSetRGBStrokeColor(context, GetRValue(color) / 255.0, GetGValue(color) / 255.0, GetBValue(color) / 255.0, 1.0); }
	CGContextRef context;
};
}

static void PaintPath(DeviceContext* dc, CGPathRef path)
{
	ScopedContext scoped(dc);
	if (!dc->brush->null)
	{
		scoped.SetFill(dc->brush->color);
		CGContextAddPath(scoped.context, path);
		CGContextFillPath(scoped.context);
	}
	if (!dc->pen->null)
	{
		scoped.SetStroke(dc->pen->color);
		CGContextSetLineWidth(scoped.context, dc->pen->width);
		CGContextAddPath(scoped.context, path);
		CGContextStrokePath(scoped.context);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Drawing functions
//----------------------------------------------------------------------------------------------------------------------
BOOL PatBlt(HDC hdc, int x, int y, int width, int height, DWORD rop)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	RECT rect = {x, y, x + width, y + height};
	switch (rop)
	{
	case PATCOPY: if (!dc->brush->null) FillArea(dc, rect, dc->brush->color); break;
	case BLACKNESS: FillArea(dc, rect, RGB(0, 0, 0)); break;
	case WHITENESS: FillArea(dc, rect, RGB(255, 255, 255)); break;
	case DSTINVERT: ForEachRow(dc, rect, [](uint32_t* pixels, int count) { for (int i = 0; i < count; ++i) pixels[i] = (~pixels[i] & 0x00FFFFFFu) | 0xFF000000u; }); break;
	default: return FALSE;
	}
	return TRUE;
}

BOOL BitBlt(HDC hdc, int x, int y, int width, int height, HDC hdcSource, int sourceX, int sourceY, DWORD rop)
{
	if (rop != SRCCOPY) return PatBlt(hdc, x, y, width, height, rop);
	return StretchBlt(hdc, x, y, width, height, hdcSource, sourceX, sourceY, width, height, rop);
}

static void StretchSurface(DeviceContext* target, RECT rect, DeviceContext* source, int sourceX, int sourceY, int sourceWidth, int sourceHeight, bool blend, uint32_t constantAlpha)
{
	UpdateDIBSection(source->bitmap);
	int width = rect.right - rect.left;
	int height = rect.bottom - rect.top;
	if ((width <= 0) || (height <= 0) || (sourceWidth <= 0) || (sourceHeight <= 0)) return;
	RECT area = {rect.left + target->originX, rect.top + target->originY, rect.right + target->originX, rect.bottom + target->originY};
	int areaLeft = area.left;
	int areaTop = area.top;
	if (!IntersectRects(area, target->clip)) return;
	Surface& targetSurface = *target->surface;
	const Surface& sourceSurface = *source->surface;
	int64_t targetPixelWidth = (int64_t)width * targetSurface.scale;
	int64_t targetPixelHeight = (int64_t)height * targetSurface.scale;
	int64_t sourcePixelWidth = (int64_t)sourceWidth * sourceSurface.scale;
	int64_t sourcePixelHeight = (int64_t)sourceHeight * sourceSurface.scale;
	int sourceLeft = (sourceX + source->originX) * sourceSurface.scale;
	int sourceTop = (sourceY + source->originY) * sourceSurface.scale;
	bool sameSize = (targetPixelWidth == sourcePixelWidth);
	for (int row = area.top * targetSurface.scale; row < area.bottom * targetSurface.scale; ++row)
	{
		int64_t sourceRow = sourceTop + (((row - ((int64_t)areaTop * targetSurface.scale)) * sourcePixelHeight) / targetPixelHeight);
		if ((sourceRow < 0) || (sourceRow >= sourceSurface.pixelHeight)) continue;
		const uint32_t* sourcePixels = sourceSurface.Row((int)sourceRow);
		uint32_t* targetPixels = targetSurface.Row(row);
		int columnStart = area.left * targetSurface.scale;
		int columnEnd = area.right * targetSurface.scale;
		int64_t columnOffset = (int64_t)areaLeft * targetSurface.scale;
		if (sameSize && !blend)
		{
			int64_t sourceColumn = sourceLeft + (columnStart - columnOffset);
			int64_t skip = std::max((int64_t)0, -sourceColumn);
			int64_t count = std::min((int64_t)(columnEnd - columnStart), sourceSurface.pixelWidth - sourceColumn) - skip;
			if (count > 0) memmove(targetPixels + columnStart + skip, sourcePixels + sourceColumn + skip, (size_t)count * 4);
			continue;
		}
		for (int column = columnStart; column < columnEnd; ++column)
		{
			int64_t sourceColumn = sourceLeft + (((column - columnOffset) * sourcePixelWidth) / targetPixelWidth);
			if ((sourceColumn < 0) || (sourceColumn >= sourceSurface.pixelWidth)) continue;
			uint32_t pixel = sourcePixels[sourceColumn];
			if (blend && (constantAlpha != 255))
			{
				uint32_t scaled = 0;
				for (int shift = 0; shift < 32; shift += 8) scaled |= ((((pixel >> shift) & 0xFF) * constantAlpha) / 255) << shift;
				pixel = scaled;
			}
			targetPixels[column] = blend? BlendPixel(targetPixels[column], pixel): pixel;
		}
	}
}

BOOL StretchBlt(HDC hdc, int x, int y, int width, int height, HDC hdcSource, int sourceX, int sourceY, int sourceWidth, int sourceHeight, DWORD)
{
	StretchSurface((DeviceContext*)hdc, RECT{x, y, x + width, y + height}, (DeviceContext*)hdcSource, sourceX, sourceY, sourceWidth, sourceHeight, false, 255);
	return TRUE;
}

BOOL AlphaBlend(HDC hdc, int x, int y, int width, int height, HDC hdcSource, int sourceX, int sourceY, int sourceWidth, int sourceHeight, BLENDFUNCTION blend)
{
	StretchSurface((DeviceContext*)hdc, RECT{x, y, x + width, y + height}, (DeviceContext*)hdcSource, sourceX, sourceY, sourceWidth, sourceHeight, true, blend.SourceConstantAlpha);
	return TRUE;
}

int FillRect(HDC hdc, const RECT* rect, HBRUSH brush)
{
	if (((ULONG_PTR)brush > 0) && ((ULONG_PTR)brush <= 32)) brush = GetSysColorBrush((int)(ULONG_PTR)brush - 1);
	BrushObject* object = (BrushObject*)(GdiObject*)brush;
	if ((object != nullptr) && !object->null) FillArea((DeviceContext*)hdc, *rect, object->color);
	return 1;
}

int FrameRect(HDC hdc, const RECT* rect, HBRUSH brush)
{
	const RECT edges[] = {{rect->left, rect->top, rect->right, rect->top + 1}, {rect->left, rect->bottom - 1, rect->right, rect->bottom},
		{rect->left, rect->top, rect->left + 1, rect->bottom}, {rect->right - 1, rect->top, rect->right, rect->bottom}};
	for (const RECT& edge : edges) FillRect(hdc, &edge, brush);
	return 1;
}

BOOL MoveToEx(HDC hdc, int x, int y, POINT* previous)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	if (previous != nullptr) *previous = dc->position;
	dc->position = POINT{x, y};
	return TRUE;
}

BOOL LineTo(HDC hdc, int x, int y)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	POINT start = dc->position;
	dc->position = POINT{x, y};
	if (dc->pen->null) return TRUE;
	if ((start.x == x) || (start.y == y))
	{
		// The end point of a line isn't drawn
		RECT rect = {std::min(start.x, (LONG)x), std::min(start.y, (LONG)y), std::max(start.x, (LONG)x), std::max(start.y, (LONG)y)};
		if (start.x == x)
		{
			if (y < start.y) { ++rect.top; ++rect.bottom; }
			rect.left -= (dc->pen->width - 1) / 2;
			rect.right = rect.left + dc->pen->width;
		}
		else
		{
			if (x < start.x) { ++rect.left; ++rect.right; }
			rect.top -= (dc->pen->width - 1) / 2;
			rect.bottom = rect.top + dc->pen->width;
		}
		if (!dc->pen->alternate)
		{
			FillArea(dc, rect, dc->pen->color);
			return TRUE;
		}
		for (int pointY = rect.top; pointY < rect.bottom; ++pointY)
		{
			for (int pointX = rect.left; pointX < rect.right; ++pointX)
			{
				if (((pointX + pointY) & 1) == 0) FillArea(dc, RECT{pointX, pointY, pointX + 1, pointY + 1}, dc->pen->color);
			}
		}
		return TRUE;
	}
	ScopedContext scoped(dc);
	scoped.SetStroke(dc->pen->color);
	CGContextSetLineWidth(scoped.context, dc->pen->width);
	CGContextMoveToPoint(scoped.context, start.x + 0.5, start.y + 0.5);
	CGContextAddLineToPoint(scoped.context, x + 0.5, y + 0.5);
	CGContextStrokePath(scoped.context);
	return TRUE;
}

BOOL Rectangle(HDC hdc, int left, int top, int right, int bottom)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	RECT rect = {left, top, right, bottom};
	if (!dc->brush->null) FillArea(dc, rect, dc->brush->color);
	if (!dc->pen->null)
	{
		BrushObject brush(dc->pen->color, false);
		FrameRect(hdc, &rect, (HBRUSH)(GdiObject*)&brush);
	}
	return TRUE;
}

BOOL RoundRect(HDC hdc, int left, int top, int right, int bottom, int width, int height)
{
	CGRect rect = CGRectMake(left + 0.5, top + 0.5, right - left - 1, bottom - top - 1);
	if ((rect.size.width <= 0) || (rect.size.height <= 0)) return TRUE;
	CGPathRef path = CGPathCreateWithRoundedRect(rect, std::min(width / 2.0, rect.size.width / 2.0), std::min(height / 2.0, rect.size.height / 2.0), nullptr);
	PaintPath((DeviceContext*)hdc, path);
	CGPathRelease(path);
	return TRUE;
}

BOOL Polygon(HDC hdc, const POINT* points, int count)
{
	CGMutablePathRef path = CGPathCreateMutable();
	for (int i = 0; i < count; ++i)
	{
		if (i == 0) CGPathMoveToPoint(path, nullptr, points[i].x + 0.5, points[i].y + 0.5);
		else CGPathAddLineToPoint(path, nullptr, points[i].x + 0.5, points[i].y + 0.5);
	}
	CGPathCloseSubpath(path);
	PaintPath((DeviceContext*)hdc, path);
	CGPathRelease(path);
	return TRUE;
}

COLORREF GetPixel(HDC hdc, int x, int y)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	COLORREF result = CLR_INVALID;
	ForEachRow(dc, RECT{x, y, x + 1, y + 1}, [&](uint32_t* pixels, int) { result = RGB(*pixels >> 16, *pixels >> 8, *pixels); });
	return result;
}

COLORREF SetPixel(HDC hdc, int x, int y, COLORREF color)
{
	FillArea((DeviceContext*)hdc, RECT{x, y, x + 1, y + 1}, color);
	return color;
}

//----------------------------------------------------------------------------------------------------------------------
// Text
//----------------------------------------------------------------------------------------------------------------------
BOOL GetTextMetrics(HDC hdc, TEXTMETRIC* metrics)
{
	FontObject* font = ((DeviceContext*)hdc)->font;
	*metrics = {};
	metrics->tmAscent = font->ascent;
	metrics->tmDescent = font->descent;
	metrics->tmHeight = font->ascent + font->descent;
	metrics->tmAveCharWidth = font->characterWidth;
	metrics->tmMaxCharWidth = font->characterWidth * (font->fixedPitch? 1: 2);
	metrics->tmWeight = font->logFont.lfWeight;
	return TRUE;
}

BOOL GetTextExtentPoint32(HDC hdc, LPCWSTR text, int length, SIZE* size)
{
	FontObject* font = ((DeviceContext*)hdc)->font;
	size->cx = MeasureTextWidth(font, text, length);
	size->cy = font->ascent + font->descent;
	return TRUE;
}

static void DrawTextRun(DeviceContext* dc, int x, int y, const wchar_t* text, int length)
{
	FontObject* font = dc->font;
	if (length <= 0) return;
	if (dc->backgroundMode == OPAQUE)
	{
		FillArea(dc, RECT{x, y, x + MeasureTextWidth(font, text, length), y + font->ascent + font->descent}, dc->backgroundColor);
	}
	ScopedContext scoped(dc);
	scoped.SetFill(dc->textColor);
	CGContextSetTextMatrix(scoped.context, CGAffineTransformMakeScale(1, -1));
	if (font->fixedPitch)
	{
		// Fixed width text needs to have each character positioned on a whole pixel, as callers rely on each character
		// having the same width.
		std::vector<UniChar> characters(length);
		bool simpleText = true;
		for (int i = 0; i < length; ++i)
		{
			simpleText &= ((uint32_t)text[i] < 0xD800);
			characters[i] = (text[i] < L' ')? ' ': (UniChar)text[i];
		}
		std::vector<CGGlyph> glyphs(length);
		CTFontGetGlyphsForCharacters(font->font, characters.data(), glyphs.data(), length);
		std::vector<CGPoint> positions(length);
		for (int i = 0; i < length; ++i) positions[i] = CGPointMake((double)i * font->characterWidth, 0);
		if (simpleText)
		{
			CGContextTranslateCTM(scoped.context, x, y + font->ascent);
			CGContextScaleCTM(scoped.context, 1, -1);
			CGContextSetTextMatrix(scoped.context, CGAffineTransformIdentity);
			CTFontDrawGlyphs(font->font, glyphs.data(), positions.data(), length, scoped.context);
			return;
		}
	}
	CTLineRef line = CreateTextLine(font, text, length);
	CGContextSetTextPosition(scoped.context, x, y + font->ascent);
	CTLineDraw(line, scoped.context);
	CFRelease(line);
}

BOOL TextOut(HDC hdc, int x, int y, LPCWSTR text, int length)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	int baselineOffset = ((dc->textAlign & TA_BASELINE) == TA_BASELINE)? dc->font->ascent: 0;

	// Callers can specify a length which extends past the terminator
	length = (int)wcsnlen(text, length);
	int escapement = dc->font->logFont.lfEscapement;
	if (escapement != 0)
	{
		// Draw rotated text. The angle is specified in tenths of a degree, counter clockwise.
		CTLineRef line = CreateTextLine(dc->font, text, length);
		ScopedContext scoped(dc);
		scoped.SetFill(dc->textColor);
		CGContextTranslateCTM(scoped.context, x, y);
		CGContextRotateCTM(scoped.context, -(escapement / 10.0) * (M_PI / 180.0));
		CGContextSetTextMatrix(scoped.context, CGAffineTransformMakeScale(1, -1));
		CGContextSetTextPosition(scoped.context, 0, dc->font->ascent - baselineOffset);
		CTLineDraw(line, scoped.context);
		CFRelease(line);
		return TRUE;
	}
	DrawTextRun(dc, x, y - baselineOffset, text, length);
	return TRUE;
}

int DrawText(HDC hdc, LPCWSTR text, int length, RECT* rect, UINT format)
{
	DeviceContext* dc = (DeviceContext*)hdc;
	FontObject* font = dc->font;
	std::wstring content = (length < 0)? std::wstring(text): std::wstring(text, wcsnlen(text, length));
	int lineHeight = font->ascent + font->descent;
	int availableWidth = rect->right - rect->left;

	// Break the text up into lines
	std::vector<std::wstring> lines;
	if ((format & DT_SINGLELINE) != 0)
	{
		std::replace_if(content.begin(), content.end(), [](wchar_t c) { return (c == L'\r') || (c == L'\n'); }, L' ');
		lines.push_back(content);
	}
	else
	{
		std::wstring line;
		size_t lastBreak = std::wstring::npos;
		for (size_t i = 0; i <= content.size(); ++i)
		{
			if ((i == content.size()) || (content[i] == L'\n'))
			{
				lines.push_back(line);
				line.clear();
				lastBreak = std::wstring::npos;
				continue;
			}
			if (content[i] == L'\r') continue;
			if (content[i] == L' ') lastBreak = line.size();
			line += content[i];
			if (((format & DT_WORDBREAK) != 0) && (lastBreak != std::wstring::npos) && (content[i] != L' ') && (MeasureTextWidth(font, line.c_str(), (int)line.size()) > availableWidth))
			{
				lines.push_back(line.substr(0, lastBreak));
				line = line.substr(lastBreak + 1);
				lastBreak = std::wstring::npos;
			}
		}
		if ((lines.size() > 1) && lines.back().empty()) lines.pop_back();
	}
	int totalHeight = lineHeight * (int)lines.size();

	if ((format & DT_CALCRECT) != 0)
	{
		int width = 0;
		for (const std::wstring& line : lines) width = std::max(width, MeasureTextWidth(font, line.c_str(), (int)line.size()));
		rect->right = rect->left + width;
		rect->bottom = rect->top + totalHeight;
		return totalHeight;
	}

	int y = rect->top;
	if ((format & DT_SINGLELINE) != 0)
	{
		if ((format & DT_VCENTER) != 0) y = rect->top + (((rect->bottom - rect->top) - lineHeight) / 2);
		else if ((format & DT_BOTTOM) != 0) y = rect->bottom - lineHeight;
	}

	RECT savedClip = dc->clip;
	if ((format & DT_NOCLIP) == 0)
	{
		RECT clip = {rect->left + dc->originX, rect->top + dc->originY, rect->right + dc->originX, rect->bottom + dc->originY};
		if (!IntersectRects(dc->clip, clip)) dc->clip = RECT{0, 0, 0, 0};
	}
	for (std::wstring& line : lines)
	{
		int width = MeasureTextWidth(font, line.c_str(), (int)line.size());
		if (((format & (DT_END_ELLIPSIS | DT_WORD_ELLIPSIS | DT_PATH_ELLIPSIS)) != 0) && (width > availableWidth))
		{
			bool shortenMiddle = ((format & DT_PATH_ELLIPSIS) != 0);
			std::wstring head = shortenMiddle? line.substr(0, line.size() / 2): line;
			std::wstring tail = shortenMiddle? line.substr(line.size() / 2): L"";
			while ((width > availableWidth) && !(head.empty() && tail.empty()))
			{
				if (!head.empty() && (head.size() >= tail.size())) head.pop_back();
				else tail.erase(0, 1);
				line = head + L"..." + tail;
				width = MeasureTextWidth(font, line.c_str(), (int)line.size());
			}
		}
		int x = rect->left;
		if ((format & DT_CENTER) != 0) x = rect->left + ((availableWidth - width) / 2);
		else if ((format & DT_RIGHT) != 0) x = rect->right - width;
		DrawTextRun(dc, x, y, line.c_str(), (int)line.size());
		y += lineHeight;
	}
	dc->clip = savedClip;
	return totalHeight;
}

//----------------------------------------------------------------------------------------------------------------------
// Icons
//----------------------------------------------------------------------------------------------------------------------
IconObject* CreateIconFromImageData(const unsigned char* data, size_t size, bool hasHotSpot)
{
	IconObject* icon = new IconObject();
	if (hasHotSpot && (size > 4))
	{
		icon->hotSpotX = data[0] | (data[1] << 8);
		icon->hotSpotY = data[2] | (data[3] << 8);
		data += 4;
		size -= 4;
	}
	static const unsigned char pngSignature[] = {0x89, 'P', 'N', 'G'};
	if ((size > 8) && (memcmp(data, pngSignature, sizeof(pngSignature)) == 0))
	{
		CFDataRef imageData = CFDataCreate(nullptr, data, (CFIndex)size);
		CGImageSourceRef source = CGImageSourceCreateWithData(imageData, nullptr);
		CGImageRef image = (source != nullptr)? CGImageSourceCreateImageAtIndex(source, 0, nullptr): nullptr;
		if (image != nullptr)
		{
			int width = (int)CGImageGetWidth(image);
			int height = (int)CGImageGetHeight(image);
			icon->image = std::make_shared<Surface>(width, height, 1, 0);
			CGContextRef context = icon->image->context;
			CGContextSaveGState(context);
			CGContextTranslateCTM(context, 0, height);
			CGContextScaleCTM(context, 1, -1);
			CGContextDrawImage(context, CGRectMake(0, 0, width, height), image);
			CGContextRestoreGState(context);
			CGImageRelease(image);
		}
		if (source != nullptr) CFRelease(source);
		CFRelease(imageData);
	}
	else if (size > sizeof(BITMAPINFOHEADER))
	{
		// The bitmap has the color image, followed by a 1 bit per pixel mask of which pixels are transparent. The height
		// given in the header includes both images.
		BITMAPINFOHEADER header;
		memcpy(&header, data, sizeof(header));
		header.biHeight /= 2;
		size_t paletteSize = (header.biBitCount <= 8)? ((header.biClrUsed != 0)? header.biClrUsed: ((size_t)1 << header.biBitCount)): 0;
		const RGBQUAD* palette = (const RGBQUAD*)(data + header.biSize);
		const unsigned char* colorBits = data + header.biSize + (paletteSize * sizeof(RGBQUAD));
		size_t colorStride = ((((size_t)header.biWidth * header.biBitCount) + 31) / 32) * 4;
		size_t maskStride = (((size_t)header.biWidth + 31) / 32) * 4;
		const unsigned char* maskBits = colorBits + (colorStride * header.biHeight);
		icon->image = std::make_shared<Surface>(header.biWidth, header.biHeight, 1, 0);
		if (colorBits + (colorStride * header.biHeight) <= data + size)
		{
			LoadDIBits(*icon->image, header, palette, colorBits, 0, header.biHeight);
		}
		bool hasAlpha = false;
		if (header.biBitCount == 32)
		{
			for (uint32_t pixel : icon->image->pixels) hasAlpha |= ((pixel >> 24) != 0);
		}
		bool hasMask = (maskBits + (maskStride * header.biHeight) <= data + size);
		for (int y = 0; y < header.biHeight; ++y)
		{
			for (int x = 0; x < header.biWidth; ++x)
			{
				uint32_t& pixel = icon->image->Row(y)[x];
				if (hasAlpha)
				{
					uint32_t alpha = pixel >> 24;
					uint32_t result = alpha << 24;
					for (int shift = 0; shift < 24; shift += 8) result |= ((((pixel >> shift) & 0xFF) * alpha) / 255) << shift;
					pixel = result;
				}
				else
				{
					bool transparent = hasMask && ((maskBits[(((header.biHeight - 1) - y) * maskStride) + (x / 8)] & (0x80 >> (x % 8))) != 0);
					// A pixel which is both masked and white inverts the background. We draw these in black instead.
					bool invert = transparent && ((pixel & 0x00FFFFFFu) == 0x00FFFFFFu);
					pixel = invert? 0xFF000000u: (transparent? 0: (pixel | 0xFF000000u));
				}
			}
		}
	}
	if (icon->image == nullptr) icon->image = std::make_shared<Surface>(1, 1, 1, 0);
	return icon;
}

IconObject* LoadIconFile(const unsigned char* data, size_t size, int preferredWidth)
{
	int count = data[4] | (data[5] << 8);
	const unsigned char* bestEntry = nullptr;
	int bestScore = 0;
	for (int i = 0; i < count; ++i)
	{
		const unsigned char* entry = data + 6 + (i * 16);
		int width = (entry[0] == 0)? 256: entry[0];
		int bitCount = entry[6] | (entry[7] << 8);

		// Prefer an image at least as large as what was requested, with the highest color depth.
		int score = ((width >= preferredWidth)? (100000 - ((width - preferredWidth) * 100)): (width * 100)) + bitCount;
		if ((bestEntry == nullptr) || (score > bestScore))
		{
			bestEntry = entry;
			bestScore = score;
		}
	}
	if (bestEntry == nullptr) return nullptr;
	uint32_t imageSize, imageOffset;
	memcpy(&imageSize, bestEntry + 8, 4);
	memcpy(&imageOffset, bestEntry + 12, 4);
	return ((size_t)imageOffset + imageSize <= size)? CreateIconFromImageData(data + imageOffset, imageSize, false): nullptr;
}

void DrawIconObject(HDC hdc, const IconObject* icon, int x, int y, int width, int height, bool disabled)
{
	if ((icon == nullptr) || (icon->image == nullptr)) return;
	DeviceContext* dc = (DeviceContext*)hdc;
	CGImageRef image = CreateImageFromSurface(*icon->image);
	ScopedContext scoped(dc);
	CGContextSetInterpolationQuality(scoped.context, ((icon->image->width * 2) <= width)? kCGInterpolationNone: kCGInterpolationHigh);
	if (disabled) CGContextSetAlpha(scoped.context, 0.4);
	CGContextTranslateCTM(scoped.context, x, y + height);
	CGContextScaleCTM(scoped.context, 1, -1);
	CGContextDrawImage(scoped.context, CGRectMake(0, 0, width, height), image);
	CGImageRelease(image);
}
