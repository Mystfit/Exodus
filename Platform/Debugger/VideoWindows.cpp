// Windows for debugging what the VDP draws
#include "Debugger.h"
#include "DebuggerWidgets.h"
#include "DataConversion/DataConversion.pkg"
#include <algorithm>
#include <cmath>

typedef IS315_5313::IS315_5313DataSource DataSource;
static const unsigned int VRAMSize = IS315_5313::VramSize;
static const char* const ZoomNames = "1x\0" "2x\0" "3x\0" "4x\0" "6x\0" "8x\0";
static const float ZoomLevels[] = {1, 2, 3, 4, 6, 8};

//----------------------------------------------------------------------------------------------------------------------
// The contents of the VDP's memory, and the settings needed to understand it. The windows share one copy, which is updated once for
// each frame that it's needed for.
//----------------------------------------------------------------------------------------------------------------------
struct VideoState
{
	std::vector<unsigned char> vram;
	std::vector<unsigned char> cram;
	std::vector<unsigned char> vsram;
	ImU32 colors[3][64]; // Normal, shadow and highlight
	unsigned int cellHeight;
	bool interlaceMode2;
	bool h40;
	unsigned int screenWidth;
	unsigned int screenHeight;

	unsigned int ReadWord(unsigned int address) const
	{
		return ((unsigned int)vram[address & (VRAMSize - 2)] << 8) | vram[(address & (VRAMSize - 2)) + 1];
	}

	// The position is inside the tile, before it's flipped
	unsigned int ReadPixel(unsigned int patternBase, unsigned int tile, unsigned int x, unsigned int y) const
	{
		unsigned int value = vram[(patternBase + (tile * cellHeight * 4) + (y * 4) + (x / 2)) % VRAMSize];
		return ((x % 2) == 0)? (value >> 4): (value & 0x0F);
	}

	// Reads a pixel using an entry from a mapping table. Returns its index in the palettes, or -1 if it's transparent.
	int ReadMappedPixel(unsigned int patternBase, unsigned int mapping, unsigned int x, unsigned int y) const
	{
		x = ((mapping & 0x0800) != 0)? (7 - x): x;
		y = ((mapping & 0x1000) != 0)? (cellHeight - 1 - y): y;
		unsigned int value = ReadPixel(patternBase, mapping & 0x07FF, x, y);
		return (value == 0)? -1: (int)((((mapping >> 13) & 3) * 16) + value);
	}
};

//----------------------------------------------------------------------------------------------------------------------
static ImU32 GetColor(const IS315_5313& vdp, unsigned int value, bool shadow, bool highlight)
{
	return IM_COL32(vdp.ColorValueTo8BitValue((value >> 1) & 7, shadow, highlight), vdp.ColorValueTo8BitValue((value >> 5) & 7, shadow, highlight), vdp.ColorValueTo8BitValue((value >> 9) & 7, shadow, highlight), 255);
}

//----------------------------------------------------------------------------------------------------------------------
static const VideoState& GetVideoState(IS315_5313& vdp)
{
	static VideoState state;
	static int frame = -1;
	if (frame == ImGui::GetFrameCount())
	{
		return state;
	}
	frame = ImGui::GetFrameCount();
	vdp.LockExternalBuffers();
	vdp.GetVRAMBuffer()->GetLatestBufferCopy(state.vram);
	vdp.GetCRAMBuffer()->GetLatestBufferCopy(state.cram);
	vdp.GetVSRAMBuffer()->GetLatestBufferCopy(state.vsram);
	vdp.UnlockExternalBuffers();
	for (unsigned int i = 0; i < 64; ++i)
	{
		unsigned int value = ((unsigned int)state.cram[i * 2] << 8) | state.cram[(i * 2) + 1];
		state.colors[0][i] = GetColor(vdp, value, false, false);
		state.colors[1][i] = GetColor(vdp, value, true, false);
		state.colors[2][i] = GetColor(vdp, value, false, true);
	}
	state.interlaceMode2 = vdp.RegGetLSM0() && vdp.RegGetLSM1();
	state.cellHeight = state.interlaceMode2? 16: 8;
	state.h40 = vdp.RegGetRS1();
	state.screenWidth = state.h40? 320: 256;
	state.screenHeight = (vdp.RegGetM2()? 30: 28) * state.cellHeight;
	return state;
}

//----------------------------------------------------------------------------------------------------------------------
class VideoWindow :public DebuggerWindow
{
public:
	VideoWindow(Debugger& debugger, const std::string& name, float width, float height)
	:DebuggerWindow(debugger, "VDP", name, width, height)
	{ }

protected:
	virtual void Draw()
	{
		Draw(_debugger.GetHost().GetVDP());
	}
	virtual void Draw(IS315_5313& vdp) = 0;

	static void DrawZoom(int& zoom)
	{
		ImGui::SetNextItemWidth(GetEditWidth(5));
		ImGui::Combo("Zoom", &zoom, ZoomNames);
	}

	// An address which shows the memory there when it's clicked
	void DrawVRAMLink(const char* label, unsigned int address)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();
		if (ImGui::TextLink((ToHex(address % VRAMSize, 4) + "##" + label).c_str()))
		{
			_debugger.ShowVideoMemory(address % VRAMSize);
		}
	}

	static void DrawMappingText(unsigned int mapping)
	{
		ImGui::Text("Tile %03X  Palette %u%s%s%s", mapping & 0x07FF, (mapping >> 13) & 3, ((mapping & 0x8000) != 0)? "  Priority": "", ((mapping & 0x0800) != 0)? "  Flipped X": "", ((mapping & 0x1000) != 0)? "  Flipped Y": "");
	}
};

//----------------------------------------------------------------------------------------------------------------------
// Palette
//----------------------------------------------------------------------------------------------------------------------
class PaletteWindow :public VideoWindow
{
public:
	PaletteWindow(Debugger& debugger)
	:VideoWindow(debugger, "Palette", 50, 13)
	{ }

protected:
	virtual void Draw(IS315_5313& vdp)
	{
		const VideoState& state = GetVideoState(vdp);
		ImGui::SetNextItemWidth(GetEditWidth(12));
		ImGui::Combo("##Mode", &_mode, "Normal\0" "Shadow\0" "Highlight\0");
		ImGui::SameLine();
		ImGui::TextDisabled("Click a colour to change it");
		float size = std::clamp((ImGui::GetContentRegionAvail().x - GetTextWidth(2)) / 16.0f, 8.0f, 48.0f);
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		for (unsigned int row = 0; row < 4; ++row)
		{
			ImVec2 position = ImGui::GetCursorScreenPos();
			drawList->AddText(ImVec2(position.x, position.y + ((size - ImGui::GetTextLineHeight()) * 0.5f)), ImGui::GetColorU32(ImGuiCol_TextDisabled), std::to_string(row).c_str());
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
			for (unsigned int column = 0; column < 16; ++column)
			{
				unsigned int index = (row * 16) + column;
				ImVec2 start(position.x + GetTextWidth(2) + ((float)column * size), position.y);
				ImGui::SetCursorScreenPos(start);
				ImGui::PushID((int)index);
				if (ImGui::InvisibleButton("Color", ImVec2(size, size)))
				{
					_selected = index;
					ImGui::OpenPopup("Edit");
				}
				drawList->AddRectFilled(start, ImVec2(start.x + size - 1, start.y + size - 1), state.colors[_mode][index]);
				unsigned int value = ((unsigned int)state.cram[index * 2] << 8) | state.cram[(index * 2) + 1];
				if (ImGui::BeginItemTooltip())
				{
					ImGui::Text("Palette %u, colour %u\nCRAM %02X: %04X", row, column, index * 2, value);
					ImGui::EndTooltip();
				}
				ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetFontSize() * 0.5f, ImGui::GetFontSize() * 0.25f));
				if (ImGui::BeginPopup("Edit"))
				{
					DrawEditor(vdp, index, value);
					ImGui::EndPopup();
				}
				ImGui::PopStyleVar();
				ImGui::PopID();
			}
			ImGui::PopStyleVar();
		}
	}

private:
	static void DrawEditor(IS315_5313& vdp, unsigned int index, unsigned int value)
	{
		static const char* const names[] = {"Red", "Green", "Blue"};
		bool changed = EditHex("CRAM", value, 4, value);
		for (unsigned int i = 0; i < 3; ++i)
		{
			unsigned int shift = 1 + (i * 4);
			int component = (int)((value >> shift) & 7);
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
			if (ImGui::SliderInt(names[i], &component, 0, 7, "%d", ImGuiSliderFlags_AlwaysClamp))
			{
				value = (value & ~(7u << shift)) | ((unsigned int)component << shift);
				changed = true;
			}
		}
		if (changed)
		{
			vdp.LockExternalBuffers();
			vdp.GetCRAMBuffer()->WriteLatest(index * 2, (unsigned char)(value >> 8));
			vdp.GetCRAMBuffer()->WriteLatest((index * 2) + 1, (unsigned char)value);
			vdp.UnlockExternalBuffers();
		}
	}

private:
	int _mode = 0;
	unsigned int _selected = 0;
};

//----------------------------------------------------------------------------------------------------------------------
// Patterns
//----------------------------------------------------------------------------------------------------------------------
class PatternsWindow :public VideoWindow
{
public:
	PatternsWindow(Debugger& debugger)
	:VideoWindow(debugger, "Patterns", 84, 30)
	{ }

protected:
	virtual void Draw(IS315_5313& vdp)
	{
		const VideoState& state = GetVideoState(vdp);
		DrawZoom(_zoom);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(GetEditWidth(10));
		ImGui::Combo("##Palette", &_palette, "Palette 0\0" "Palette 1\0" "Palette 2\0" "Palette 3\0" "Grey\0" "Grey (inverted)\0");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(GetEditWidth(10));
		ImGui::BeginDisabled(_palette >= GreyPalette);
		ImGui::Combo("##Mode", &_mode, "Normal\0" "Shadow\0" "Highlight\0");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::SetNextItemWidth(GetEditWidth(5));
		ImGui::Combo("per row", &_columnIndex, "16\0" "32\0" "64\0" "128\0");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(GetEditWidth(10));
		ImGui::Combo("##Size", &_tileSize, "Automatic\0" "8x8\0" "8x16\0");
		ImGui::SetItemTooltip("The size of the tiles. They're 8x16 in interlace mode 2.");

		unsigned int height = (_tileSize == 0)? state.cellHeight: ((_tileSize == 2)? 16: 8);
		unsigned int columnCount = 16u << _columnIndex;
		unsigned int tileCount = VRAMSize / (height * 4);
		_view.SetSize((int)(columnCount * 8), (int)((tileCount / columnCount) * height));
		for (unsigned int address = 0; address < VRAMSize; ++address)
		{
			unsigned int tile = address / (height * 4);
			unsigned int row = (address / 4) % height;
			int x = (int)(((tile % columnCount) * 8) + ((address % 4) * 2));
			int y = (int)(((tile / columnCount) * height) + row);
			_view.Pixel(x, y) = GetPixelColor(state, state.vram[address] >> 4);
			_view.Pixel(x + 1, y) = GetPixelColor(state, state.vram[address] & 0x0F);
		}

		if (ImGui::BeginChild("Tiles", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
		{
			int x;
			int y;
			if (_view.Draw(_debugger.GetPlatform(), ZoomLevels[_zoom], x, y))
			{
				unsigned int tile = (((unsigned int)y / height) * columnCount) + ((unsigned int)x / 8);
				unsigned int address = tile * height * 4;
				_view.DrawOutline((x / 8) * 8, (y / (int)height) * (int)height, 8, (int)height, IM_COL32_WHITE);
				if (ImGui::BeginTooltip())
				{
					unsigned int pixelAddress = address + (((unsigned int)y % height) * 4) + (((unsigned int)x % 8) / 2);
					unsigned int value = state.vram[pixelAddress];
					ImGui::Text("Tile %03X at %04X\nPixel %u, %u at %04X: %X", tile, address, (unsigned int)x % 8, (unsigned int)y % height, pixelAddress, (((unsigned int)x % 2) == 0)? (value >> 4): (value & 0x0F));
					ImGui::EndTooltip();
				}
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					_debugger.ShowVideoMemory(address);
				}
			}
		}
		ImGui::EndChild();
	}

private:
	static const int GreyPalette = 4;

	ImU32 GetPixelColor(const VideoState& state, unsigned int value) const
	{
		if (_palette >= GreyPalette)
		{
			unsigned int level = ((_palette == GreyPalette)? value: (15 - value)) * 17;
			return IM_COL32(level, level, level, 255);
		}
		return state.colors[_mode][((unsigned int)_palette * 16) + value];
	}

private:
	PixelView _view;
	int _zoom = 1;
	int _palette = 0;
	int _mode = 0;
	int _columnIndex = 1;
	int _tileSize = 0;
};

//----------------------------------------------------------------------------------------------------------------------
// Sprites
//----------------------------------------------------------------------------------------------------------------------
struct Sprite
{
	unsigned int number;
	unsigned int address;
	unsigned int x;
	unsigned int y;
	unsigned int width;  // In cells
	unsigned int height;
	unsigned int link;
	unsigned int mapping;
};

static Sprite ReadSprite(const VideoState& state, unsigned int tableBase, unsigned int number)
{
	Sprite sprite;
	sprite.number = number;
	sprite.address = (tableBase + (number * 8)) % VRAMSize;
	unsigned int size = state.ReadWord(sprite.address + 2);
	sprite.y = state.ReadWord(sprite.address) & (state.interlaceMode2? 0x3FF: 0x1FF);
	sprite.width = ((size >> 10) & 3) + 1;
	sprite.height = ((size >> 8) & 3) + 1;
	sprite.link = size & 0x7F;
	sprite.mapping = state.ReadWord(sprite.address + 4);
	sprite.x = state.ReadWord(sprite.address + 6) & 0x1FF;
	return sprite;
}

// Follows the links from the first sprite, in the same way as the VDP. The first ones are in front.
static std::vector<Sprite> ReadLinkedSprites(const VideoState& state, unsigned int tableBase)
{
	unsigned int limit = state.h40? 80: 64;
	std::vector<Sprite> sprites;
	unsigned int number = 0;
	do
	{
		sprites.push_back(ReadSprite(state, tableBase, number));
		number = sprites.back().link;
	}
	while ((number != 0) && (number < limit) && (sprites.size() < limit));
	return sprites;
}

static int ReadSpritePixel(const VideoState& state, unsigned int patternBase, const Sprite& sprite, unsigned int x, unsigned int y)
{
	// The tiles go down each column first
	x = ((sprite.mapping & 0x0800) != 0)? ((sprite.width * 8) - 1 - x): x;
	y = ((sprite.mapping & 0x1000) != 0)? ((sprite.height * state.cellHeight) - 1 - y): y;
	unsigned int tile = ((sprite.mapping & 0x07FF) + ((x / 8) * sprite.height) + (y / state.cellHeight)) & 0x07FF;
	unsigned int value = state.ReadPixel(patternBase, tile, x % 8, y % state.cellHeight);
	return (value == 0)? -1: (int)((((sprite.mapping >> 13) & 3) * 16) + value);
}

//----------------------------------------------------------------------------------------------------------------------
class SpritesWindow :public VideoWindow
{
public:
	SpritesWindow(Debugger& debugger)
	:VideoWindow(debugger, "Sprites", 84, 28)
	{ }

protected:
	virtual void Draw(IS315_5313& vdp)
	{
		const VideoState& state = GetVideoState(vdp);
		unsigned int tableBase = vdp.RegGetNameTableBaseSprite();
		std::vector<Sprite> linkedSprites = ReadLinkedSprites(state, tableBase);
		std::vector<int> order(128, -1);
		for (size_t i = 0; i < linkedSprites.size(); ++i)
		{
			order[linkedSprites[i].number] = (int)i;
		}
		ImGui::Checkbox("Only show ones which are linked", &_onlyLinked);
		ImGui::SameLine();
		DrawVRAMLink("Table at", tableBase);
		ImGui::SameLine();
		ImGui::Text("%u linked", (unsigned int)linkedSprites.size());

		float editorHeight = (ImGui::GetFrameHeightWithSpacing() * 3) + ImGui::GetTextLineHeight();
		if (ImGui::BeginTable("Sprites", 10, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp, ImVec2(0, std::max(ImGui::GetContentRegionAvail().y - editorHeight, editorHeight))))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			for (const char* title : {"No.", "Order", "X", "Y", "Size", "Link", "Tile", "Palette", "Priority", "Flip"})
			{
				ImGui::TableSetupColumn(title);
			}
			ImGui::TableHeadersRow();
			for (unsigned int i = 0; i < (state.h40? 80u: 64u); ++i)
			{
				if (_onlyLinked && (order[i] < 0))
				{
					continue;
				}
				Sprite sprite = ReadSprite(state, tableBase, i);
				ImGui::TableNextColumn();
				if (ImGui::Selectable(std::to_string(i).c_str(), i == _selected, ImGuiSelectableFlags_SpanAllColumns))
				{
					_selected = i;
				}
				ImGui::TableNextColumn();
				if (order[i] >= 0) ImGui::Text("%d", order[i]); else ImGui::TextDisabled("-");
				ImGui::TableNextColumn();
				ImGui::Text("%d", (int)sprite.x - 0x80);
				ImGui::TableNextColumn();
				ImGui::Text("%d", (int)sprite.y - (state.interlaceMode2? 0x100: 0x80));
				ImGui::TableNextColumn();
				ImGui::Text("%ux%u", sprite.width, sprite.height);
				ImGui::TableNextColumn();
				ImGui::Text("%u", sprite.link);
				ImGui::TableNextColumn();
				ImGui::Text("%03X", sprite.mapping & 0x07FF);
				ImGui::TableNextColumn();
				ImGui::Text("%u", (sprite.mapping >> 13) & 3);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(((sprite.mapping & 0x8000) != 0)? "Yes": "");
				ImGui::TableNextColumn();
				ImGui::Text("%s%s", ((sprite.mapping & 0x0800) != 0)? "X": "", ((sprite.mapping & 0x1000) != 0)? "Y": "");
			}
			ImGui::EndTable();
		}
		DrawEditor(vdp, state, tableBase);
	}

private:
	void DrawEditor(IS315_5313& vdp, const VideoState& state, unsigned int tableBase)
	{
		// Show what it looks like
		Sprite sprite = ReadSprite(state, tableBase, _selected);
		int width = (int)(sprite.width * 8);
		int height = (int)(sprite.height * state.cellHeight);
		_view.SetSize(width, height);
		for (int y = 0; y < height; ++y)
		{
			for (int x = 0; x < width; ++x)
			{
				int color = ReadSpritePixel(state, vdp.RegGetPatternBaseSprite(), sprite, (unsigned int)x, (unsigned int)y);
				_view.Pixel(x, y) = (color >= 0)? state.colors[0][color]: ((((x / 4) + (y / 4)) % 2) == 0)? IM_COL32(70, 70, 70, 255): IM_COL32(90, 90, 90, 255);
			}
		}
		float previewSize = ImGui::GetFrameHeightWithSpacing() * 3;
		ImVec2 start = ImGui::GetCursorPos();
		int mouseX;
		int mouseY;
		_view.Draw(_debugger.GetPlatform(), std::max(std::floor(previewSize / (float)std::max(width, height)), 1.0f), mouseX, mouseY);
		ImGui::SetCursorPos(ImVec2(start.x + previewSize + ImGui::GetStyle().ItemSpacing.x, start.y));

		ImGui::BeginGroup();
		ImGui::PushID((int)_selected);
		IS315_5313::SpriteMappingTableEntry entry = vdp.GetSpriteMappingTableEntry(tableBase, _selected);
		bool changed = false;
		changed |= EditHex("X", entry.xpos, 3, entry.xpos);
		ImGui::SameLine();
		changed |= EditHex("Y", entry.ypos, 3, entry.ypos);
		ImGui::SameLine();
		int cellWidth = (int)entry.width;
		int cellHeight = (int)entry.height;
		ImGui::SetNextItemWidth(GetEditWidth(4));
		if (ImGui::Combo("Width", &cellWidth, "1\0" "2\0" "3\0" "4\0")) { entry.width = (unsigned int)cellWidth; changed = true; }
		ImGui::SameLine();
		ImGui::SetNextItemWidth(GetEditWidth(4));
		if (ImGui::Combo("Height", &cellHeight, "1\0" "2\0" "3\0" "4\0")) { entry.height = (unsigned int)cellHeight; changed = true; }
		changed |= EditHex("Tile", entry.blockNumber, 3, entry.blockNumber);
		ImGui::SameLine();
		int palette = (int)entry.paletteLine;
		ImGui::SetNextItemWidth(GetEditWidth(4));
		if (ImGui::Combo("Palette", &palette, "0\0" "1\0" "2\0" "3\0")) { entry.paletteLine = (unsigned int)palette; changed = true; }
		ImGui::SameLine();
		changed |= EditDecimal("Link", entry.link, 3, entry.link);
		changed |= ImGui::Checkbox("Priority", &entry.priority);
		ImGui::SameLine();
		changed |= ImGui::Checkbox("Flip X", &entry.hflip);
		ImGui::SameLine();
		changed |= ImGui::Checkbox("Flip Y", &entry.vflip);
		ImGui::SameLine();
		DrawVRAMLink("Entry at", sprite.address);
		if (changed)
		{
			vdp.SetSpriteMappingTableEntry(tableBase, _selected, entry, true);
		}
		ImGui::PopID();
		ImGui::EndGroup();
	}

private:
	PixelView _view;
	unsigned int _selected = 0;
	bool _onlyLinked = false;
};

//----------------------------------------------------------------------------------------------------------------------
// Planes
//----------------------------------------------------------------------------------------------------------------------
class PlanesWindow :public VideoWindow
{
public:
	PlanesWindow(Debugger& debugger)
	:VideoWindow(debugger, "Planes", 80, 32)
	{ }

protected:
	virtual void Draw(IS315_5313& vdp)
	{
		const VideoState& state = GetVideoState(vdp);
		ImGui::RadioButton("Plane A", &_plane, PlaneA);
		ImGui::SameLine();
		ImGui::RadioButton("Plane B", &_plane, PlaneB);
		ImGui::SameLine();
		ImGui::RadioButton("Window", &_plane, WindowPlane);
		ImGui::SameLine();
		ImGui::RadioButton("Sprites", &_plane, SpritePlane);
		ImGui::SameLine();
		DrawZoom(_zoom);

		Settings settings = GetSettings(vdp, state);
		DrawVRAMLink((_plane == SpritePlane)? "Table at": "Mappings at", settings.mappingBase);
		ImGui::SameLine();
		if (_plane != SpritePlane)
		{
			ImGui::Text("%ux%u cells", settings.width, settings.height);
			ImGui::SameLine();
		}
		ImGui::Checkbox("Show the screen", &_showScreen);
		ImGui::SetItemTooltip("Darken everything outside the part which is on the screen now");
		if (_plane == SpritePlane)
		{
			ImGui::SameLine();
			ImGui::Checkbox("Boxes", &_showBoxes);
		}
		ImGui::SameLine();
		ImGui::Checkbox("Change", &_manual[_plane]);
		ImGui::SetItemTooltip("Look somewhere else in memory. This doesn't change the registers.");
		if (_manual[_plane])
		{
			DrawManualSettings(settings);
		}

		if (_plane == SpritePlane)
		{
			DrawSpritePlane(state, settings);
		}
		else
		{
			DrawPlane(vdp, state, settings);
		}
	}

private:
	enum Plane { PlaneA, PlaneB, WindowPlane, SpritePlane, PlaneCount };
	struct Settings
	{
		unsigned int mappingBase = 0;
		unsigned int patternBase = 0;
		unsigned int width = 0; // In cells
		unsigned int height = 0;
	};

private:
	Settings GetSettings(IS315_5313& vdp, const VideoState& state)
	{
		if (_manual[_plane])
		{
			return _settings[_plane];
		}
		Settings& settings = _settings[_plane];
		vdp.CalculateEffectiveCellScrollSize(vdp.RegGetHSZ(), vdp.RegGetVSZ(), settings.width, settings.height);
		switch (_plane)
		{
		case PlaneA:
			settings.mappingBase = vdp.RegGetNameTableBaseScrollA();
			settings.patternBase = vdp.RegGetPatternBaseScrollA();
			break;
		case PlaneB:
			settings.mappingBase = vdp.RegGetNameTableBaseScrollB();
			settings.patternBase = vdp.RegGetPatternBaseScrollB();
			break;
		case WindowPlane:
			settings.mappingBase = vdp.RegGetNameTableBaseWindow();
			settings.patternBase = vdp.RegGetPatternBaseScrollA();
			settings.width = state.h40? 64: 32;
			settings.height = 32;
			break;
		case SpritePlane:
			settings.mappingBase = vdp.RegGetNameTableBaseSprite();
			settings.patternBase = vdp.RegGetPatternBaseSprite();
			break;
		}
		return settings;
	}

	void DrawManualSettings(Settings& settings)
	{
		EditHex((_plane == SpritePlane)? "Table": "Mappings", settings.mappingBase, 5, settings.mappingBase);
		ImGui::SameLine();
		EditHex("Patterns", settings.patternBase, 5, settings.patternBase);
		if (_plane != SpritePlane)
		{
			static const unsigned int sizes[] = {32, 64, 128};
			for (unsigned int* size : {&settings.width, &settings.height})
			{
				int index = (*size == 128)? 2: ((*size == 64)? 1: 0);
				ImGui::SameLine();
				ImGui::SetNextItemWidth(GetEditWidth(5));
				if (ImGui::Combo((size == &settings.width)? "Width": "Height", &index, "32\0" "64\0" "128\0"))
				{
					*size = sizes[index];
				}
			}
		}
		_settings[_plane] = settings;
	}

	// Finds which parts of a plane are on the screen, by following each pixel of the screen in the same way as the VDP
	void FindScreen(IS315_5313& vdp, const VideoState& state, const Settings& settings)
	{
		unsigned int width = settings.width * 8;
		unsigned int height = settings.height * state.cellHeight;
		_onScreen.assign((size_t)width * (size_t)height, false);

		// The window replaces plane A in the areas it covers
		unsigned int windowX = vdp.RegGetWindowBasePointX() * 16;
		unsigned int windowY = vdp.RegGetWindowBasePointY() * state.cellHeight;
		bool windowRight = vdp.RegGetWindowRightAligned();
		bool windowBottom = vdp.RegGetWindowBottomAligned();
		unsigned int hscrollBase = vdp.RegGetHScrollDataBase();
		bool hscr = vdp.RegGetHSCR();
		bool lscr = vdp.RegGetLSCR();
		bool vscr = vdp.RegGetVSCR();
		unsigned int layer = (_plane == PlaneB)? 1: 0;
		auto readVSRAM = [&](unsigned int address) { return ((unsigned int)state.vsram[address] << 8) | state.vsram[address + 1]; };
		for (unsigned int y = 0; y < state.screenHeight; ++y)
		{
			// Scrolling data is for each line of a field
			unsigned int line = state.interlaceMode2? (y / 2): y;
			unsigned int hscrollLine = hscr? (lscr? line: (line & ~7u)): 0;
			unsigned int hscroll = state.ReadWord(hscrollBase + (hscrollLine * 4) + (layer * 2)) & 0x3FF;
			for (unsigned int x = 0; x < state.screenWidth; ++x)
			{
				bool inWindow = (windowRight? (x >= windowX): (x < windowX)) || (windowBottom? (y >= windowY): (y < windowY));
				if ((_plane != PlaneB) && (inWindow != (_plane == WindowPlane)))
				{
					continue;
				}
				unsigned int planeX = x;
				unsigned int planeY = y;
				if (_plane != WindowPlane)
				{
					// Each column moves with the horizontal scroll. If there's part of another one at the left, the real hardware
					// combines the last two values.
					unsigned int columnStart = hscroll % 16;
					unsigned int vscroll = readVSRAM((vscr && (x >= columnStart))? ((((x - columnStart) / 16) * 4) + (layer * 2)): (layer * 2));
					if (vscr && (x < columnStart))
					{
						vscroll = readVSRAM(0x4C) & readVSRAM(0x4E);
					}
					planeX = (x - hscroll) & 0x3FF;
					planeY = y + (vscroll & (state.interlaceMode2? 0x7FF: 0x3FF));
				}
				_onScreen[((size_t)(planeY % height) * width) + (planeX % width)] = true;
			}
		}
	}

	static ImU32 Darken(ImU32 color)
	{
		return ((color >> 2) & 0x003F3F3F) | 0xFF000000;
	}

	void DrawPlane(IS315_5313& vdp, const VideoState& state, const Settings& settings)
	{
		int width = (int)(settings.width * 8);
		int height = (int)(settings.height * state.cellHeight);
		ImU32 background = state.colors[0][(vdp.RegGetBackgroundPaletteRow() * 16) + vdp.RegGetBackgroundPaletteColumn()];
		if (_showScreen)
		{
			FindScreen(vdp, state, settings);
		}
		_view.SetSize(width, height);
		for (int y = 0; y < height; ++y)
		{
			for (int cell = 0; cell < (int)settings.width; ++cell)
			{
				unsigned int mapping = state.ReadWord(settings.mappingBase + ((((unsigned int)y / state.cellHeight) * settings.width) + (unsigned int)cell) * 2);
				for (int i = 0; i < 8; ++i)
				{
					int x = (cell * 8) + i;
					int index = state.ReadMappedPixel(settings.patternBase, mapping, (unsigned int)i, (unsigned int)y % state.cellHeight);
					ImU32 color = (index >= 0)? state.colors[0][index]: background;
					_view.Pixel(x, y) = (_showScreen && !_onScreen[((size_t)y * (size_t)width) + (size_t)x])? Darken(color): color;
				}
			}
		}

		if (ImGui::BeginChild("Plane", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
		{
			int x;
			int y;
			if (_view.Draw(_debugger.GetPlatform(), ZoomLevels[_zoom], x, y))
			{
				unsigned int cellX = (unsigned int)x / 8;
				unsigned int cellY = (unsigned int)y / state.cellHeight;
				unsigned int address = (settings.mappingBase + (((cellY * settings.width) + cellX) * 2)) % VRAMSize;
				_view.DrawOutline((int)cellX * 8, (int)(cellY * state.cellHeight), 8, (int)state.cellHeight, IM_COL32_WHITE);
				if (ImGui::BeginTooltip())
				{
					unsigned int mapping = state.ReadWord(address);
					ImGui::Text("Cell %u, %u  Pixel %d, %d\nMapping at %04X: %04X", cellX, cellY, x, y, address, mapping);
					DrawMappingText(mapping);
					ImGui::EndTooltip();
				}
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					_debugger.ShowVideoMemory(address);
				}
			}
		}
		ImGui::EndChild();
	}

	void DrawSpritePlane(const VideoState& state, const Settings& settings)
	{
		int height = state.interlaceMode2? 1024: 512;
		int screenY = state.interlaceMode2? 0x100: 0x80;
		std::vector<Sprite> sprites = ReadLinkedSprites(state, settings.mappingBase);
		_view.SetSize(512, height);
		_view.Fill(IM_COL32(30, 30, 30, 255));
		for (int y = 0; _showScreen && (y < (int)state.screenHeight); ++y)
		{
			for (int x = 0; x < (int)state.screenWidth; ++x)
			{
				_view.Pixel(x + 0x80, y + screenY) = IM_COL32(60, 60, 60, 255);
			}
		}

		// Draw the ones at the back first
		for (std::vector<Sprite>::const_reverse_iterator sprite = sprites.rbegin(); sprite != sprites.rend(); ++sprite)
		{
			for (unsigned int y = 0; y < (sprite->height * state.cellHeight); ++y)
			{
				for (unsigned int x = 0; x < (sprite->width * 8); ++x)
				{
					int color = ReadSpritePixel(state, settings.patternBase, *sprite, x, y);
					if (color >= 0)
					{
						_view.Pixel((int)((sprite->x + x) % 512), (int)((sprite->y + y) % (unsigned int)height)) = state.colors[0][color];
					}
				}
			}
		}

		if (ImGui::BeginChild("Plane", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
		{
			int x;
			int y;
			bool hovered = _view.Draw(_debugger.GetPlatform(), ZoomLevels[_zoom], x, y);
			const Sprite* hoveredSprite = nullptr;
			for (const Sprite& sprite : sprites)
			{
				int spriteWidth = (int)sprite.width * 8;
				int spriteHeight = (int)(sprite.height * state.cellHeight);
				if (_showBoxes)
				{
					_view.DrawOutline((int)sprite.x, (int)sprite.y, spriteWidth, spriteHeight, IM_COL32(120, 160, 255, 160));
				}
				if (hovered && (hoveredSprite == nullptr) && (x >= (int)sprite.x) && (x < ((int)sprite.x + spriteWidth)) && (y >= (int)sprite.y) && (y < ((int)sprite.y + spriteHeight)))
				{
					hoveredSprite = &sprite;
				}
			}
			if (hoveredSprite != nullptr)
			{
				_view.DrawOutline((int)hoveredSprite->x, (int)hoveredSprite->y, (int)hoveredSprite->width * 8, (int)(hoveredSprite->height * state.cellHeight), IM_COL32_WHITE);
				if (ImGui::BeginTooltip())
				{
					ImGui::Text("Sprite %u at %04X\nPosition %d, %d  Size %ux%u  Link %u", hoveredSprite->number, hoveredSprite->address, (int)hoveredSprite->x - 0x80, (int)hoveredSprite->y - screenY, hoveredSprite->width, hoveredSprite->height, hoveredSprite->link);
					DrawMappingText(hoveredSprite->mapping);
					ImGui::EndTooltip();
				}
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					_debugger.ShowVideoMemory(hoveredSprite->address);
				}
			}
		}
		ImGui::EndChild();
	}

private:
	PixelView _view;
	std::vector<bool> _onScreen;
	int _plane = PlaneA;
	int _zoom = 0;
	bool _showScreen = true;
	bool _showBoxes = true;
	bool _manual[PlaneCount] = {};
	Settings _settings[PlaneCount];
};

//----------------------------------------------------------------------------------------------------------------------
// Registers
//----------------------------------------------------------------------------------------------------------------------
class RegistersWindow :public VideoWindow
{
public:
	RegistersWindow(Debugger& debugger)
	:VideoWindow(debugger, "Registers", 78, 34)
	{ }

protected:
	virtual void Draw(IS315_5313& vdp)
	{
		struct Value { DataSource id; const char* name; const char* description; unsigned int digits = 2; };
		struct Group { const char* name; std::vector<Value> values; };
		static const std::vector<Group> groups = {
			{"Mode", {
				{DataSource::RegDisplayEnabled, "Display", "Register 1, bit 6: show the picture"}, {DataSource::RegIE0, "VINT (IE0)", "Register 1, bit 5: interrupt after the last line"},
				{DataSource::RegIE1, "HINT (IE1)", "Register 0, bit 4: interrupt after a number of lines"}, {DataSource::RegIE2, "EXINT (IE2)", "Register 11, bit 3: interrupt from the controller ports"},
				{DataSource::RegHINTData, "HINT lines", "Register 10: lines between each interrupt"}, {DataSource::RegDMAEnabled, "DMA (M1)", "Register 1, bit 4: allow DMA"},
				{DataSource::RegMode5, "Mode 5", "Register 1, bit 2"}, {DataSource::RegM2, "V30 (M2)", "Register 1, bit 3: 30 rows, for PAL"}, {DataSource::RegM3, "Latch HV (M3)", "Register 0, bit 1: stop the HV counter"},
				{DataSource::RegRS0, "RS0", "Register 12, bit 7: 40 columns"}, {DataSource::RegRS1, "H40 (RS1)", "Register 12, bit 0: 40 columns"}, {DataSource::RegSTE, "S/H (STE)", "Register 12, bit 3: shadow and highlight"},
				{DataSource::RegLSM0, "LSM0", "Register 12, bit 1: interlace"}, {DataSource::RegLSM1, "LSM1", "Register 12, bit 2: double height interlace"}, {DataSource::RegEVRAM, "128KB VRAM", "Register 1, bit 7"},
				{DataSource::RegAutoIncrementData, "Increment", "Register 15: added to the address after each access"}, {DataSource::RegLCB, "Blank left", "Register 0, bit 5: hide the first column"}, {DataSource::RegPS, "Palette (PS)", "Register 0, bit 2"},
				{DataSource::RegES, "ES", "Register 0, bit 0"}, {DataSource::RegVSI, "VSI", "Register 0, bit 7"}, {DataSource::RegHSI, "HSI", "Register 0, bit 6"}, {DataSource::RegSS, "SS", "Register 0, bit 3"},
				{DataSource::RegSZ, "SZ", "Register 1, bit 1"}, {DataSource::RegMAG, "MAG", "Register 1, bit 0"}}},
			{"Tables", {
				{DataSource::RegNameTableBaseA, "Plane A", "Register 2", 5}, {DataSource::RegNameTableBaseB, "Plane B", "Register 4", 5}, {DataSource::RegNameTableBaseWindow, "Window", "Register 3", 5},
				{DataSource::RegNameTableBaseSprite, "Sprites", "Register 5", 5}, {DataSource::RegHScrollDataBase, "H scroll", "Register 13", 5},
				{DataSource::RegPatternBaseA, "Tiles A", "Register 14", 5}, {DataSource::RegPatternBaseB, "Tiles B", "Register 14", 5}, {DataSource::RegPatternBaseSprite, "Tiles sprite", "Register 6", 5}}},
			{"Planes", {
				{DataSource::RegHSZ, "Width (HSZ)", "Register 16: 0 is 32, 1 is 64, 3 is 128", 1}, {DataSource::RegVSZ, "Height (VSZ)", "Register 16: 0 is 32, 1 is 64, 3 is 128", 1},
				{DataSource::RegHSCR, "HSCR", "Register 11, bit 1: scroll each row separately"}, {DataSource::RegLSCR, "LSCR", "Register 11, bit 0: scroll each line separately"}, {DataSource::RegVSCR, "VSCR", "Register 11, bit 2: scroll every 2 columns separately"},
				{DataSource::RegBackgroundPaletteRow, "Back palette", "Register 7", 1}, {DataSource::RegBackgroundPaletteColumn, "Back colour", "Register 7", 1},
				{DataSource::RegWindowBaseX, "Window X", "Register 17"}, {DataSource::RegWindowRight, "Window right", "Register 17, bit 7"},
				{DataSource::RegWindowBaseY, "Window Y", "Register 18"}, {DataSource::RegWindowBottom, "Window down", "Register 18, bit 7"},
				{DataSource::RegBackgroundScrollX, "Mode 4 X", "Register 8"}, {DataSource::RegBackgroundScrollY, "Mode 4 Y", "Register 9"}}},
			{"DMA", {
				{DataSource::RegDMALength, "Length", "Registers 19 and 20", 4}, {DataSource::RegDMASource, "Source", "Registers 21 to 23", 6}, {DataSource::RegDMD1, "DMD1", "Register 23, bit 7: fill or copy"}, {DataSource::RegDMD0, "DMD0", "Register 23, bit 6"}}},
			{"Status", {
				{DataSource::RegStatus, "Status", "What the game reads from the control port", 4}, {DataSource::FlagFIFOEmpty, "FIFO empty", ""}, {DataSource::FlagFIFOFull, "FIFO full", ""}, {DataSource::FlagF, "VINT happened", ""},
				{DataSource::FlagSpriteOverflow, "Overflow", "Too many sprites on a line"}, {DataSource::FlagSpriteCollision, "Collision", "Sprites overlapped"}, {DataSource::FlagOddInterlaceFrame, "Odd frame", ""},
				{DataSource::FlagVBlank, "VBlank", ""}, {DataSource::FlagHBlank, "HBlank", ""}, {DataSource::FlagDMA, "DMA busy", ""}, {DataSource::FlagPAL, "PAL", ""}}},
			{"Ports", {
				{DataSource::RegCode, "Code", "What the data port accesses"}, {DataSource::RegAddress, "Address", "Where the data port accesses", 5}, {DataSource::RegPortWritePending, "Second word", "Waiting for the other half of a command"},
				{DataSource::RegReadBuffer, "Read buffer", "", 4}, {DataSource::RegReadHalfCached, "Half read", ""}, {DataSource::RegReadFullyCached, "Read ready", ""},
				{DataSource::RegVINTPending, "VINT pending", ""}, {DataSource::RegHINTPending, "HINT pending", ""}, {DataSource::RegEXINTPending, "EXINT pending", ""},
				{DataSource::RegHVCounterExternal, "HV counter", "What the game reads", 4}, {DataSource::RegHCounterInternal, "H counter", "", 4}, {DataSource::RegVCounterInternal, "V counter", "", 4},
				{DataSource::RegHCounterLatched, "H latched", "", 4}, {DataSource::RegVCounterLatched, "V latched", "", 4}}}};
		for (const Group& group : groups)
		{
			if (!ImGui::CollapsingHeader(group.name, ImGuiTreeNodeFlags_DefaultOpen))
			{
				continue;
			}
			int columnCount = std::clamp((int)(ImGui::GetContentRegionAvail().x / (GetTextWidth(15) + GetEditWidth(9))), 1, 8);
			if (ImGui::BeginTable(group.name, columnCount * 2, ImGuiTableFlags_SizingFixedFit))
			{
				for (const Value& value : group.values)
				{
					ImGui::TableNextColumn();
					ImGui::AlignTextToFramePadding();
					ImGui::TextUnformatted(value.name);
					if (value.description[0] != '\0')
					{
						ImGui::SetItemTooltip("%s", value.description);
					}
					ImGui::TableNextColumn();
					DrawGenericData(vdp, (unsigned int)value.id, nullptr, 0.0f, value.digits);
				}
				ImGui::EndTable();
			}
		}
		if (ImGui::CollapsingHeader("FIFO", ImGuiTreeNodeFlags_DefaultOpen) && ImGui::BeginTable("FIFO", 6, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV))
		{
			for (const char* title : {"Entry", "Code", "Address", "Data", "Waiting", "Half written"})
			{
				ImGui::TableSetupColumn(title);
			}
			ImGui::TableHeadersRow();
			for (unsigned int i = 0; i < IS315_5313::FifoBufferSize; ++i)
			{
				IS315_5313::FIFOEntryDataContext context(i);
				ImGui::PushID((int)i);
				ImGui::TableNextColumn();
				ImGui::AlignTextToFramePadding();
				ImGui::Text("%u%s%s", i, (vdp.RegGetFIFONextReadEntry() == i)? " read": "", (vdp.RegGetFIFONextWriteEntry() == i)? " write": "");
				for (const auto& value : {std::make_pair(DataSource::RegFIFOCode, 2u), std::make_pair(DataSource::RegFIFOAddress, 5u), std::make_pair(DataSource::RegFIFOData, 4u), std::make_pair(DataSource::RegFIFOWritePending, 0u), std::make_pair(DataSource::RegFIFOWriteHalfWritten, 0u)})
				{
					ImGui::TableNextColumn();
					DrawGenericData(vdp, (unsigned int)value.first, &context, 0.0f, value.second);
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if (ImGui::CollapsingHeader("Raw", ImGuiTreeNodeFlags_DefaultOpen))
		{
			int columnCount = std::clamp((int)(ImGui::GetContentRegionAvail().x / (GetTextWidth(4) + GetEditWidth(3))), 1, 12);
			if (ImGui::BeginTable("Raw", columnCount * 2, ImGuiTableFlags_SizingFixedFit))
			{
				for (unsigned int i = 0; i < IS315_5313::RegisterCount; ++i)
				{
					IS315_5313::RegisterDataContext context(i);
					ImGui::PushID((int)i);
					ImGui::TableNextColumn();
					ImGui::AlignTextToFramePadding();
					ImGui::Text("%u", i);
					ImGui::TableNextColumn();
					DrawGenericData(vdp, (unsigned int)DataSource::RawRegister, &context);
					ImGui::PopID();
				}
				ImGui::EndTable();
			}
		}
	}
};

//----------------------------------------------------------------------------------------------------------------------
// Port monitor
//----------------------------------------------------------------------------------------------------------------------
class PortMonitorWindow :public VideoWindow
{
public:
	PortMonitorWindow(Debugger& debugger)
	:VideoWindow(debugger, "Port Monitor", 70, 26)
	{ }

protected:
	virtual void Draw(IS315_5313& vdp)
	{
		struct Option { const char* name; bool (IS315_5313::*get)() const; void (IS315_5313::*set)(bool); };
		static const Option options[] = {
			{"Status reads", &IS315_5313::GetPortMonitorStatusReadEnabled, &IS315_5313::SetPortMonitorStatusReadEnabled},
			{"Data reads", &IS315_5313::GetPortMonitorDataReadEnabled, &IS315_5313::SetPortMonitorDataReadEnabled},
			{"HV reads", &IS315_5313::GetPortMonitorHVReadEnabled, &IS315_5313::SetPortMonitorHVReadEnabled},
			{"Control writes", &IS315_5313::GetPortMonitorControlWriteEnabled, &IS315_5313::SetPortMonitorControlWriteEnabled},
			{"Data writes", &IS315_5313::GetPortMonitorDataWriteEnabled, &IS315_5313::SetPortMonitorDataWriteEnabled}};
		for (const Option& option : options)
		{
			bool state = (vdp.*option.get)();
			if (ImGui::Checkbox(option.name, &state))
			{
				(vdp.*option.set)(state);
			}
			ImGui::SameLine();
		}
		ImGui::NewLine();
		unsigned int length;
		if (EditDecimal("entries", vdp.GetPortMonitorLength(), 6, length))
		{
			vdp.SetPortMonitorLength(std::min(length, 10000u));
		}
		ImGui::SameLine();
		if (ImGui::Button("Clear"))
		{
			vdp.ClearPortMonitorLog();
			_updateTime = 0;
		}

		// This is copied each time, so don't do it for every frame
		double time = ImGui::GetTime();
		unsigned int token = vdp.GetPortMonitorLogLastModifiedToken();
		if ((_updateTime == 0) || ((token != _token) && ((time - _updateTime) > LogUpdateInterval)))
		{
			std::list<IS315_5313::PortMonitorEntry> entries = vdp.GetPortMonitorLog();
			_entries.assign(entries.begin(), entries.end());
			_token = token;
			_updateTime = time;
		}
		if (ImGui::BeginTable("Entries", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			for (const char* title : {"Access", "Data", "From", "H", "V", "Time (us)"})
			{
				ImGui::TableSetupColumn(title);
			}
			ImGui::TableHeadersRow();
			ImGuiListClipper clipper;
			clipper.Begin((int)_entries.size());
			while (clipper.Step())
			{
				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
				{
					const IS315_5313::PortMonitorEntry& entry = _entries[(size_t)i];
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(UTF16ToUTF8(entry.target).c_str());
					ImGui::TableNextColumn();
					ImGui::Text("%04X", entry.data);
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(UTF16ToUTF8(entry.source).c_str());
					ImGui::TableNextColumn();
					ImGui::Text("%03X", entry.hcounterPos);
					ImGui::TableNextColumn();
					ImGui::Text("%03X", entry.vcounterPos);
					ImGui::TableNextColumn();
					ImGui::Text("%.3f", entry.accessTime / 1000.0);
				}
			}
			ImGui::EndTable();
		}
	}

private:
	std::vector<IS315_5313::PortMonitorEntry> _entries;
	unsigned int _token = 0;
	double _updateTime = 0;
};

//----------------------------------------------------------------------------------------------------------------------
// Information about one pixel of the picture
//----------------------------------------------------------------------------------------------------------------------
class PixelWindow :public VideoWindow
{
public:
	PixelWindow(Debugger& debugger)
	:VideoWindow(debugger, "Pixel Information", 50, 20)
	{ }

protected:
	virtual void Draw(IS315_5313& vdp)
	{
		// The VDP only records this when it's needed, so the first picture doesn't have it
		if (!vdp.GetVideoEnableFullImageBufferInfo())
		{
			vdp.SetVideoEnableFullImageBufferInfo(true);
			_firstToken = vdp.GetImageLastRenderedFrameToken();
		}
		bool showDrawing = vdp.GetVideoSingleBuffering();
		if (ImGui::Checkbox("Show the picture while it's being drawn", &showDrawing))
		{
			vdp.SetVideoSingleBuffering(showDrawing);
		}
		ImGui::SetItemTooltip("Useful when stepping, but moving pictures can tear");

		// Clicking on the picture keeps showing the same place
		unsigned int line;
		unsigned int pixel;
		if (!ImGui::GetIO().WantCaptureMouse && _debugger.GetPictureView().GetPixelAt(ImGui::GetMousePos(), line, pixel))
		{
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			{
				_fixed = !_fixed;
				_line = line;
				_pixel = pixel;
			}
			if (!_fixed)
			{
				_line = line;
				_pixel = pixel;
			}
			_found = true;
		}
		if (!_found)
		{
			ImGui::TextDisabled("Move the mouse over the picture");
			return;
		}
		ImGui::TextDisabled(_fixed? "Click the picture to choose another pixel": "Click the picture to stay on this pixel");
		unsigned int plane = vdp.GetImageCompletedBufferPlaneNo();
		const IS315_5313::ImageBufferInfo* infoPointer = vdp.GetImageBufferInfo(plane, _line, _pixel);
		if ((infoPointer == nullptr) || (vdp.GetImageLastRenderedFrameToken() == _firstToken))
		{
			ImGui::TextDisabled("This is recorded while the game runs");
			return;
		}
		if (_fixed)
		{
			ImVec2 start = _debugger.GetPictureView().GetPosition(_line, (float)_pixel);
			ImVec2 end = _debugger.GetPictureView().GetPosition(_line + 1, (float)(_pixel + 1));
			ImGui::GetBackgroundDrawList()->AddRect(ImVec2(start.x - 2, start.y - 2), ImVec2(end.x + 2, end.y + 2), IM_COL32(255, 255, 0, 255));
		}

		typedef IS315_5313::PixelSource Source;
		static const char* const sourceNames[] = {"Sprite", "Plane A", "Plane B", "Background", "Window", "CRAM write", "Border", "Blanking"};
		const IS315_5313::ImageBufferInfo& info = *infoPointer;
		ImVec2 position = ImGui::GetCursorScreenPos();
		ImU32 color = IM_COL32(vdp.ColorValueTo8BitValue(info.colorComponentR, info.pixelIsShadowed, info.pixelIsHighlighted), vdp.ColorValueTo8BitValue(info.colorComponentG, info.pixelIsShadowed, info.pixelIsHighlighted), vdp.ColorValueTo8BitValue(info.colorComponentB, info.pixelIsShadowed, info.pixelIsHighlighted), 255);
		float size = ImGui::GetTextLineHeight();
		ImGui::GetWindowDrawList()->AddRectFilled(position, ImVec2(position.x + (size * 2), position.y + size), color);
		ImGui::Dummy(ImVec2(size * 2, size));
		ImGui::SameLine();
		ImGui::TextUnformatted(sourceNames[std::min((size_t)info.pixelSource, (size_t)Source::Blanking)]);
		ImGui::Text("Line %u, pixel %u  H %03X  V %03X", _line, _pixel, info.hcounter, info.vcounter);
		if (info.pixelSource == Source::Blanking)
		{
			return;
		}
		ImGui::Text("Red %u  Green %u  Blue %u%s%s", info.colorComponentR, info.colorComponentG, info.colorComponentB, info.pixelIsShadowed? "  Shadow": "", info.pixelIsHighlighted? "  Highlight": "");
		if (info.pixelSource == Source::CRAMWrite)
		{
			return;
		}
		ImGui::Text("Palette %u, colour %u", info.paletteRow, info.paletteEntry);
		if ((info.pixelSource == Source::Sprite) || (info.pixelSource == Source::LayerA) || (info.pixelSource == Source::LayerB) || (info.pixelSource == Source::Window))
		{
			unsigned int mapping = info.mappingData.GetData();
			ImGui::Separator();
			DrawVRAMLink("Mapping at", info.mappingVRAMAddress);
			ImGui::SameLine();
			ImGui::Text("%04X", mapping & 0xFFFF);
			DrawMappingText(mapping);
			ImGui::Text("Row %u, column %u of the tile", info.patternRowNo, info.patternColumnNo);
		}
		if (info.pixelSource == Source::Sprite)
		{
			ImGui::Separator();
			DrawVRAMLink(("Sprite " + std::to_string(info.spriteTableEntryNo) + " at").c_str(), info.spriteTableEntryAddress);
			ImGui::Text("Size %ux%u, cell %u, %u", info.spriteCellWidth, info.spriteCellHeight, info.spriteCellPosX, info.spriteCellPosY);
		}
	}

	virtual void Closed()
	{
		_debugger.GetHost().GetVDP().SetVideoEnableFullImageBufferInfo(false);
	}

private:
	unsigned int _line = 0;
	unsigned int _pixel = 0;
	unsigned int _firstToken = 0;
	bool _found = false;
	bool _fixed = false;
};

//----------------------------------------------------------------------------------------------------------------------
void AddVideoWindows(Debugger& debugger)
{
	debugger.AddWindow(new PaletteWindow(debugger));
	debugger.AddWindow(new PatternsWindow(debugger));
	debugger.AddWindow(new PlanesWindow(debugger));
	debugger.AddWindow(new SpritesWindow(debugger));
	debugger.AddWindow(new RegistersWindow(debugger));
	debugger.AddWindow(new PixelWindow(debugger));
	debugger.AddWindow(new PortMonitorWindow(debugger));
}
