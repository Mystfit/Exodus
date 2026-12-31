#include "DebuggerWidgets.h"
#include "DataConversion/DataConversion.pkg"
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

//----------------------------------------------------------------------------------------------------------------------
// Text
//----------------------------------------------------------------------------------------------------------------------
std::string ToHex(unsigned int value, unsigned int digits)
{
	char text[16];
	snprintf(text, sizeof(text), "%0*X", (int)digits, value);
	return text;
}

//----------------------------------------------------------------------------------------------------------------------
float GetTextWidth(unsigned int characters)
{
	return ImGui::CalcTextSize("0").x * (float)characters;
}

//----------------------------------------------------------------------------------------------------------------------
float GetEditWidth(unsigned int characters)
{
	return GetTextWidth(characters + 1) + (ImGui::GetStyle().FramePadding.x * 2);
}

//----------------------------------------------------------------------------------------------------------------------
bool EditText(const char* id, float width, const std::string& value, std::string& newValue, ImGuiInputTextFlags flags)
{
	// While this is being edited, ImGui keeps its own copy of the text, so a value which keeps changing doesn't replace it
	char buffer[1024];
	snprintf(buffer, sizeof(buffer), "%s", value.c_str());
	ImGui::SetNextItemWidth(width);
	ImGui::InputText(id, buffer, sizeof(buffer), flags | ImGuiInputTextFlags_AutoSelectAll);
	if (!ImGui::IsItemDeactivatedAfterEdit() || ImGui::IsKeyPressed(ImGuiKey_Escape) || (value == buffer))
	{
		return false;
	}
	newValue = buffer;
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
static bool ParseNumber(const std::string& text, int base, unsigned int& value)
{
	// Accept the usual ways of writing a hexadecimal number
	size_t start = text.find_first_not_of(" ");
	if ((base == 16) && (start != std::string::npos) && (text[start] == '$'))
	{
		++start;
	}
	if ((start == std::string::npos) || (start >= text.size()))
	{
		return false;
	}
	char* end = nullptr;
	unsigned long long result = strtoull(text.c_str() + start, &end, base);
	if ((end == (text.c_str() + start)) || (*end != '\0') || (result > 0xFFFFFFFF))
	{
		return false;
	}
	value = (unsigned int)result;
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool EditHex(const char* id, unsigned int value, unsigned int digits, unsigned int& newValue)
{
	std::string text;
	return EditText(id, GetEditWidth(digits), ToHex(value, digits), text) && ParseNumber(text, 16, newValue);
}

//----------------------------------------------------------------------------------------------------------------------
bool EditDecimal(const char* id, unsigned int value, unsigned int digits, unsigned int& newValue)
{
	std::string text;
	return EditText(id, GetEditWidth(digits), std::to_string(value), text) && ParseNumber(text, 10, newValue);
}

//----------------------------------------------------------------------------------------------------------------------
bool EnterAddress(const char* label, unsigned int digits, unsigned int& address)
{
	char buffer[16] = "";
	ImGui::SetNextItemWidth(GetEditWidth(digits));
	bool entered = ImGui::InputTextWithHint(label, "Go to", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue);
	return entered && ParseNumber(buffer, 16, address);
}

//----------------------------------------------------------------------------------------------------------------------
// Values from devices
//----------------------------------------------------------------------------------------------------------------------
static unsigned int GetCharacterCount(const IGenericAccessDataInfo& info)
{
	switch (info.GetType())
	{
	case IGenericAccessDataValue::DataType::UInt:{
		unsigned int base = (info.GetIntDisplayMode() == IGenericAccessDataValue::IntDisplayMode::Hexadecimal)? 16: ((info.GetIntDisplayMode() == IGenericAccessDataValue::IntDisplayMode::Binary)? 2: 10);
		unsigned int digits = 1;
		for (unsigned int value = info.GetUIntMaxValue(); value >= base; value /= base)
		{
			++digits;
		}
		return std::max(digits, info.GetMinWholeNumberChars());}
	case IGenericAccessDataValue::DataType::Int:
	case IGenericAccessDataValue::DataType::Float:
		return 11;
	case IGenericAccessDataValue::DataType::Double:
		return 18;
	default:
		return 32;
	}
}

//----------------------------------------------------------------------------------------------------------------------
static void DrawLockMenu(IGenericAccess& device, unsigned int dataID, const IGenericAccess::DataContext* context, bool locked)
{
	if (ImGui::BeginPopupContextItem("Lock"))
	{
		if (ImGui::MenuItem("Lock", nullptr, locked))
		{
			device.SetGenericDataLocked(dataID, context, !locked);
		}
		ImGui::TextDisabled("The game can't change values which are locked");
		ImGui::EndPopup();
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Draws a value which the device doesn't have a description of. These are the only two types it's used for.
static void DrawUndescribedData(IGenericAccess& device, unsigned int dataID, const IGenericAccess::DataContext* context, unsigned int digits)
{
	ImGui::PushID((int)dataID);
	bool locked = device.GetGenericDataLocked(dataID, context);
	if (locked)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, LockedColor);
		ImGui::PushStyleColor(ImGuiCol_CheckMark, LockedColor);
	}
	GenericAccessDataValueBool boolValue;
	GenericAccessDataValueUInt uintValue;
	bool supported = true;
	if (device.ReadGenericData(dataID, context, boolValue))
	{
		bool state = boolValue.GetValue();
		if (ImGui::Checkbox("##Value", &state))
		{
			GenericAccessDataValueBool newValue(state);
			device.WriteGenericData(dataID, context, newValue);
		}
	}
	else if (device.ReadGenericData(dataID, context, uintValue))
	{
		unsigned int value;
		if (EditHex("##Value", uintValue.GetValue(), digits, value))
		{
			GenericAccessDataValueUInt newValue(value);
			device.WriteGenericData(dataID, context, newValue);
		}
	}
	else
	{
		ImGui::TextDisabled("-");
		supported = false;
	}
	if (locked)
	{
		ImGui::PopStyleColor(2);
	}
	if (supported)
	{
		DrawLockMenu(device, dataID, context, locked);
	}
	ImGui::PopID();
}

//----------------------------------------------------------------------------------------------------------------------
void DrawGenericData(IGenericAccess& device, unsigned int dataID, const IGenericAccess::DataContext* context, float width, unsigned int digits)
{
	const IGenericAccessDataInfo* info = device.GetGenericDataInfo(dataID);
	if (info == nullptr)
	{
		DrawUndescribedData(device, dataID, context, digits);
		return;
	}
	std::wstring valueUTF16;
	if (!device.ReadGenericData(dataID, context, valueUTF16))
	{
		ImGui::TextDisabled("-");
		return;
	}
	ImGui::PushID((int)dataID);
	bool locked = info->GetLockingSupported() && device.GetGenericDataLocked(dataID, context);
	bool changed = info->GetHighlightUsed() && device.GetGenericDataHighlightState(dataID, context);
	if (locked || changed)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, locked? LockedColor: ChangedColor);
	}
	ImGui::BeginDisabled(info->GetReadOnly());
	if (info->GetType() == IGenericAccessDataValue::DataType::Bool)
	{
		GenericAccessDataValueBool value;
		device.ReadGenericData(dataID, context, value);
		bool state = value.GetValue();
		if (ImGui::Checkbox("##Value", &state))
		{
			GenericAccessDataValueBool newValue(state);
			device.WriteGenericData(dataID, context, newValue);
		}
	}
	else
	{
		std::string newValue;
		if (EditText("##Value", (width > 0.0f)? width: GetEditWidth(std::max(GetCharacterCount(*info), (unsigned int)valueUTF16.size())), UTF16ToUTF8(valueUTF16), newValue))
		{
			device.WriteGenericData(dataID, context, UTF8ToUTF16(newValue));
		}
	}
	ImGui::EndDisabled();
	if (locked || changed)
	{
		ImGui::PopStyleColor();
	}
	if (info->GetLockingSupported())
	{
		DrawLockMenu(device, dataID, context, locked);
	}
	ImGui::PopID();
}

//----------------------------------------------------------------------------------------------------------------------
// Pictures
//----------------------------------------------------------------------------------------------------------------------
PixelView::~PixelView()
{
	SDL_DestroyTexture(_texture);
}

//----------------------------------------------------------------------------------------------------------------------
void PixelView::SetSize(int width, int height)
{
	_width = width;
	_height = height;
	_pixels.resize((size_t)width * (size_t)height);
}

//----------------------------------------------------------------------------------------------------------------------
void PixelView::Fill(ImU32 color)
{
	std::fill(_pixels.begin(), _pixels.end(), color);
}

//----------------------------------------------------------------------------------------------------------------------
bool PixelView::Draw(SDL_Renderer* renderer, float zoom, int& mouseX, int& mouseY)
{
	if ((_texture == nullptr) || (_textureWidth < _width) || (_textureHeight < _height))
	{
		SDL_DestroyTexture(_texture);
		_textureWidth = std::max(_width, _textureWidth);
		_textureHeight = std::max(_height, _textureHeight);
		_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, _textureWidth, _textureHeight);
		SDL_SetTextureScaleMode(_texture, SDL_SCALEMODE_NEAREST);
	}
	_zoom = zoom;
	_position = ImGui::GetCursorScreenPos();
	ImVec2 size((float)_width * zoom, (float)_height * zoom);
	ImGui::Dummy(size);
	if ((_texture == nullptr) || _pixels.empty() || !ImGui::IsItemVisible())
	{
		return false;
	}
	SDL_Rect area = {0, 0, _width, _height};
	void* target;
	int pitch;
	if (SDL_LockTexture(_texture, &area, &target, &pitch))
	{
		for (int y = 0; y < _height; ++y)
		{
			memcpy((char*)target + (y * pitch), &_pixels[(size_t)y * (size_t)_width], (size_t)_width * 4);
		}
		SDL_UnlockTexture(_texture);
	}
	ImVec2 end(_position.x + size.x, _position.y + size.y);
	ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)_texture, _position, end, ImVec2(0, 0), ImVec2((float)_width / (float)_textureWidth, (float)_height / (float)_textureHeight));

	ImVec2 mouse = ImGui::GetMousePos();
	mouseX = -1;
	mouseY = -1;
	if (!ImGui::IsItemHovered())
	{
		return false;
	}
	mouseX = (int)((mouse.x - _position.x) / zoom);
	mouseY = (int)((mouse.y - _position.y) / zoom);
	return (mouseX >= 0) && (mouseY >= 0) && (mouseX < _width) && (mouseY < _height);
}

//----------------------------------------------------------------------------------------------------------------------
void PixelView::DrawOutline(int x, int y, int width, int height, ImU32 color) const
{
	ImVec2 start(_position.x + ((float)x * _zoom), _position.y + ((float)y * _zoom));
	ImGui::GetWindowDrawList()->AddRect(start, ImVec2(start.x + ((float)width * _zoom), start.y + ((float)height * _zoom)), color);
}
