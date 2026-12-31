#include "StateSlots.h"
#include "imgui_internal.h"
#include <algorithm>
#include <vector>
#include <stdio.h>

static const Uint64 ShowDuration = 5000;  // In milliseconds
static const Uint64 UpdateInterval = 250;

//----------------------------------------------------------------------------------------------------------------------
void StateSlots::Select(int slot)
{
	_selected = (slot + Count) % Count;
	_hideTime = SDL_GetTicks() + ShowDuration;
	_updateTime = 0;
}

//----------------------------------------------------------------------------------------------------------------------
std::string StateSlots::GetPath(const EmulatorHost& host, int slot, const char* extension) const
{
	return _directory + "/" + host.GetROMName() + "." + std::to_string(slot) + extension;
}

//----------------------------------------------------------------------------------------------------------------------
static SDL_Time GetModifiedTime(const std::string& path)
{
	SDL_PathInfo info;
	return SDL_GetPathInfo(path.c_str(), &info)? info.modify_time: 0;
}

//----------------------------------------------------------------------------------------------------------------------
void StateSlots::Update(const EmulatorHost& host, SDL_Renderer* renderer)
{
	Uint64 time = SDL_GetTicks();
	if ((_updateTime != 0) && ((time - _updateTime) < UpdateInterval))
	{
		return;
	}
	_updateTime = time;
	for (int i = 0; i < Count; ++i)
	{
		Slot& slot = _slots[i];
		std::string path = GetPath(host, i, ".zip");
		SDL_Time stateTime = GetModifiedTime(path);
		SDL_Time debuggerStateTime = GetModifiedTime(GetPath(host, i, ".debug.zip"));
		if ((slot.path == path) && (slot.stateTime == stateTime) && (slot.debuggerStateTime == debuggerStateTime))
		{
			continue;
		}
		slot.path = path;
		slot.stateTime = stateTime;
		slot.debuggerStateTime = debuggerStateTime;
		slot.date.clear();
		SDL_DateTime date;
		SDL_Time newestTime = std::max(stateTime, debuggerStateTime);
		if ((newestTime != 0) && SDL_TimeToDateTime(newestTime, &date, true))
		{
			char text[32];
			snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d", date.year, date.month, date.day, date.hour, date.minute);
			slot.date = text;
		}
		SDL_DestroyTexture(slot.picture);
		slot.picture = (stateTime != 0)? LoadPicture(host, renderer, path): nullptr;
	}
}

//----------------------------------------------------------------------------------------------------------------------
SDL_Texture* StateSlots::LoadPicture(const EmulatorHost& host, SDL_Renderer* renderer, const std::string& path)
{
	SDL_Texture* texture = nullptr;
#if SDL_VERSION_ATLEAST(3, 4, 0)
	std::vector<unsigned char> data;
	if (host.ReadFile(path + "|screenshot.png", data) && !data.empty())
	{
		SDL_Surface* surface = SDL_LoadPNG_IO(SDL_IOFromConstMem(data.data(), data.size()), true);
		if (surface != nullptr)
		{
			texture = SDL_CreateTextureFromSurface(renderer, surface);
			SDL_DestroySurface(surface);
		}
	}
#endif
	return texture;
}

//----------------------------------------------------------------------------------------------------------------------
void StateSlots::DrawPicture(const Slot& slot, float width)
{
	ImVec2 size(width, width * 0.75f);
	if (slot.picture != nullptr)
	{
		ImGui::Image((ImTextureID)(intptr_t)slot.picture, size);
		return;
	}
	ImVec2 position = ImGui::GetCursorScreenPos();
	const char* text = (slot.stateTime != 0)? "No picture": ((slot.debuggerStateTime != 0)? "Debugger": "Empty");
	ImVec2 textSize = ImGui::CalcTextSize(text);
	ImGui::GetWindowDrawList()->AddRectFilled(position, ImVec2(position.x + size.x, position.y + size.y), IM_COL32(30, 30, 30, 255));
	ImGui::GetWindowDrawList()->AddText(ImVec2(position.x + ((size.x - textSize.x) * 0.5f), position.y + ((size.y - textSize.y) * 0.5f)), ImGui::GetColorU32(ImGuiCol_TextDisabled), text);
	ImGui::Dummy(size);
}

//----------------------------------------------------------------------------------------------------------------------
void StateSlots::DrawMenu(const EmulatorHost& host, SDL_Renderer* renderer)
{
	Update(host, renderer);
	for (int i = 0; i < Count; ++i)
	{
		const Slot& slot = _slots[i];
		std::string label = std::to_string(i) + "  " + (slot.date.empty()? "Empty": slot.date) + ((slot.debuggerStateTime != 0)? "  +debugger": "");
		if (ImGui::MenuItem(label.c_str(), ("Ctrl+" + std::to_string(i)).c_str(), _selected == i))
		{
			Select(i);
		}
		if ((slot.picture != nullptr) && ImGui::BeginItemTooltip())
		{
			DrawPicture(slot, ImGui::GetFontSize() * 16);
			ImGui::EndTooltip();
		}
	}
	ImGui::Separator();
	ImGui::TextDisabled("F6 and F7 change the slot");
}

//----------------------------------------------------------------------------------------------------------------------
void StateSlots::DrawSlots(const EmulatorHost& host, SDL_Renderer* renderer)
{
	if (SDL_GetTicks() >= _hideTime)
	{
		return;
	}
	Update(host, renderer);
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const ImGuiStyle& style = ImGui::GetStyle();
	float width = std::min(ImGui::GetFontSize() * 9, ((viewport->WorkSize.x - (style.WindowPadding.x * 2)) / (float)Count) - style.ItemSpacing.x);
	ImGui::SetNextWindowPos(ImVec2(viewport->GetWorkCenter().x, viewport->WorkPos.y + viewport->WorkSize.y - (ImGui::GetFontSize() * 3)), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
	ImGui::SetNextWindowBgAlpha(0.85f);
	ImGui::Begin("States", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
	ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
	for (int i = 0; i < Count; ++i)
	{
		const Slot& slot = _slots[i];
		if (i > 0)
		{
			ImGui::SameLine();
		}
		ImGui::BeginGroup();
		ImVec2 start = ImGui::GetCursorScreenPos();
		DrawPicture(slot, width);
		if (i == _selected)
		{
			ImGui::GetWindowDrawList()->AddRect(ImVec2(start.x - 2, start.y - 2), ImVec2(start.x + width + 2, start.y + (width * 0.75f) + 2), ImGui::GetColorU32(ImGuiCol_CheckMark), 0.0f, 0, 2.0f);
		}
		ImGui::Text("%d%s", i, (slot.debuggerStateTime != 0)? " +debugger": "");

		// The date and time are on separate lines, as there isn't much space
		size_t space = slot.date.find(' ');
		ImGui::TextDisabled("%s", slot.date.substr(0, space).c_str());
		ImGui::TextDisabled("%s", (space != std::string::npos)? slot.date.substr(space + 1).c_str(): "");
		ImGui::EndGroup();
	}
	ImGui::End();
}
