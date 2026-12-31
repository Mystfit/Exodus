// The numbered places which states are saved in. Each one can have a state of the console, and one of the debugger with its layout.
#ifndef __STATESLOTS_H__
#define __STATESLOTS_H__
#include "../Common/EmulatorHost.h"
#include <SDL3/SDL.h>
#include "imgui.h"
#include <string>

class StateSlots
{
public:
	static const int Count = 10;

public:
	void SetDirectory(const std::string& directory) { _directory = directory; }
	const std::string& GetDirectory() const { return _directory; }
	int GetSelected() const { return _selected; }

	// Selecting a slot also shows them all for a few seconds
	void Select(int slot);

	// The files for the selected slot
	std::string GetStatePath(const EmulatorHost& host) const { return GetPath(host, _selected, ".zip"); }
	std::string GetDebuggerStatePath(const EmulatorHost& host) const { return GetPath(host, _selected, ".debug.zip"); }
	std::string GetLayoutPath(const EmulatorHost& host) const { return GetPath(host, _selected, ".debug.ini"); }

	// User interface
	void DrawMenu(const EmulatorHost& host, SDL_Renderer* renderer);
	void DrawSlots(const EmulatorHost& host, SDL_Renderer* renderer);

private:
	struct Slot
	{
		std::string path;
		SDL_Time stateTime = 0;
		SDL_Time debuggerStateTime = 0;
		std::string date;
		SDL_Texture* picture = nullptr;
	};

private:
	std::string GetPath(const EmulatorHost& host, int slot, const char* extension) const;
	void Update(const EmulatorHost& host, SDL_Renderer* renderer);
	static SDL_Texture* LoadPicture(const EmulatorHost& host, SDL_Renderer* renderer, const std::string& path);
	static void DrawPicture(const Slot& slot, float width);

private:
	std::string _directory;
	int _selected = 0;
	Slot _slots[Count];
	Uint64 _updateTime = 0;
	Uint64 _hideTime = 0;
};

#endif
