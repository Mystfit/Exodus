// Parts of the user interface which are shared by the debugger windows
#ifndef __DEBUGGERWIDGETS_H__
#define __DEBUGGERWIDGETS_H__
#include "GenericAccess/GenericAccess.pkg"
#include "IDebuggerPlatform.h"
#include "imgui.h"
#include <string>
#include <vector>

// Colours for text and backgrounds
static const ImU32 ChangedColor = IM_COL32(255, 110, 100, 255);
static const ImU32 LockedColor = IM_COL32(255, 190, 90, 255);
static const ImU32 CurrentRowColor = IM_COL32(40, 130, 60, 180);
static const ImU32 CurrentMarkerColor = IM_COL32(255, 220, 80, 255);
static const ImU32 SelectedRowColor = IM_COL32(60, 100, 170, 140);
static const ImU32 BreakpointColor = IM_COL32(220, 60, 60, 255);
static const ImU32 BreakpointRowColor = IM_COL32(150, 40, 40, 110);

// How often a window copies a log which is changing, in seconds
static const double LogUpdateInterval = 0.1;

std::string ToHex(unsigned int value, unsigned int digits);

// The width of a number of characters, for text by itself and for a box to edit it
float GetTextWidth(unsigned int characters);
float GetEditWidth(unsigned int characters);

// Boxes for editing a value. These return true once, when a different value has been entered.
bool EditText(const char* id, float width, const std::string& value, std::string& newValue, ImGuiInputTextFlags flags = 0);
bool EditHex(const char* id, unsigned int value, unsigned int digits, unsigned int& newValue);
bool EditDecimal(const char* id, unsigned int value, unsigned int digits, unsigned int& newValue);

// A box for an address to go to, which stays empty. This returns true when one is entered.
bool EnterAddress(const char* label, unsigned int digits, unsigned int& address);

// Shows a value from a device, and lets it be edited. Values which can be locked have a menu for it. Zero uses the usual width.
// Some devices don't describe their values, and the number of digits is only used for those.
void DrawGenericData(IGenericAccess& device, unsigned int dataID, const IGenericAccess::DataContext* context, float width = 0.0f, unsigned int digits = 2);

// A picture which is made from pixels, and drawn at a larger size
class PixelView
{
public:
	PixelView() = default;
	PixelView(const PixelView&) = delete;
	PixelView& operator=(const PixelView&) = delete;
	~PixelView();
	void SetSize(int width, int height);
	int GetWidth() const { return _width; }
	int GetHeight() const { return _height; }
	ImU32& Pixel(int x, int y) { return _pixels[((size_t)y * (size_t)_width) + (size_t)x]; }
	void Fill(ImU32 color);

	// Draws the picture. Returns true if the mouse is over it, with the pixel it's over.
	bool Draw(IDebuggerPlatform& platform, float zoom, int& mouseX, int& mouseY);
	void DrawOutline(int x, int y, int width, int height, ImU32 color) const;

private:
	void DestroyTexture();

private:
	IDebuggerPlatform* _platform = nullptr;
	ImTextureID _texture = ImTextureID_Invalid;
	int _width = 0;
	int _height = 0;
	int _textureWidth = 0;
	int _textureHeight = 0;
	float _zoom = 1.0f;
	ImVec2 _position;
	std::vector<ImU32> _pixels;
};

#endif
