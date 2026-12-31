// Manages the windows used to debug a game. Each window belongs to part of the console, like a processor, and finds it by name each
// time it's drawn, as loading a ROM adds and removes parts.
#ifndef __DEBUGGER_H__
#define __DEBUGGER_H__
#include "../Common/EmulatorHost.h"
#include "Memory/IMemory.h"
#include "Settings.h"
#include "VideoOutput.h"
#include <SDL3/SDL.h>
#include "imgui.h"
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

class Debugger;

class DebuggerWindow
{
public:
	DebuggerWindow(Debugger& debugger, const std::string& menuName, const std::string& name, float width, float height);
	virtual ~DebuggerWindow();
	const std::string& GetMenuName() const { return _menuName; }
	const std::string& GetTitle() const { return _title; }
	const char* GetName() const { return _title.c_str() + _menuName.size() + 3; }
	void Show();
	void DrawWindow();

	// Returns true if the window used the key
	virtual bool HandleKeyDown(const SDL_KeyboardEvent& key);
	virtual bool UsesKeyboard() const { return false; }

public:
	bool isOpen = false;
	bool isFocused = false;

protected:
	virtual void Draw() = 0;
	virtual void Closed() { }

protected:
	Debugger& _debugger;

private:
	std::string _menuName;
	std::string _title;
	ImVec2 _defaultSize;
	bool _showRequested = false;
	bool _wasOpen = false;
};

class Debugger
{
public:
	struct FileFilter { const char* name; const char* pattern; };

public:
	Debugger(EmulatorHost& host, SDL_Window* window, SDL_Renderer* renderer, VideoOutput& video);
	void LoadSettings(const Settings& settings);
	void SaveSettings(Settings& settings) const;

	// Layouts, which are which windows are open and where they are. Loading one takes effect in the next frame.
	bool SaveLayout(const std::string& path) const;
	bool LoadLayout(const std::string& path);
	void ApplyLayout();

	// User interface. HandleKeyDown returns true if a window used the key. UsesKeyboard is true if one that has the focus needs the
	// keys which would otherwise go to the game.
	void DrawMenu();
	void DrawWindows();
	bool HandleKeyDown(const SDL_KeyboardEvent& key);
	bool UsesKeyboard() const;
	ImGuiID GetDockSpaceID() const { return _dockSpaceID; }

	// Access to the console. The pointers are only valid until the next frame. If something isn't there, these return null.
	EmulatorHost& GetHost() { return _host; }
	VideoOutput& GetVideo() { return _video; }
	SDL_Renderer* GetRenderer() { return _renderer; }
	IDevice* GetDevice(const std::string& name) const;
	IProcessor* GetProcessor(const std::string& name) const { return dynamic_cast<IProcessor*>(GetDevice(name)); }
	template<class T> T* FindDevice() const
	{
		for (IDevice* device : _devices)
		{
			T* result = dynamic_cast<T*>(device);
			if (result != nullptr)
			{
				return result;
			}
		}
		return nullptr;
	}
	const std::vector<IDevice*>& GetDevices() const { return _devices; }

	// Functions for windows
	void ShowDisassembly(const std::string& processorName, unsigned int address);
	void ShowProcessorMemory(const std::string& processorName, unsigned int address);
	void ShowVideoMemory(unsigned int address);
	void ChooseFolder(const std::string& currentPath, const std::function<void(const std::string&)>& chosen);
	void ChooseFile(bool save, const std::vector<FileFilter>& filters, const std::string& currentPath, const std::function<void(const std::string&)>& chosen);
	void ChooseLayout(bool save);
	void AddWindow(DebuggerWindow* window);

	// Not every desktop adds the extension to the name of a new file
	static std::string AddExtension(const std::string& path, const char* extension);

private:
	void UpdateDevices();
	void OpenWindows(const std::vector<std::string>& titles);
	void ShowStandardLayout();
	DebuggerWindow* FindWindow(const std::string& title) const;
	static void SDLCALL FileChosen(void* request, const char* const* files, int filter);

private:
	struct FileRequest
	{
		Debugger* debugger;
		std::vector<SDL_DialogFileFilter> filters;
		std::function<void(const std::string&)> chosen;
		std::string path;
		std::string errorMessage;
	};

private:
	EmulatorHost& _host;
	SDL_Window* _window;
	SDL_Renderer* _renderer;
	VideoOutput& _video;
	std::vector<IDevice*> _devices;
	std::set<std::string> _knownDeviceNames;
	std::vector<std::unique_ptr<DebuggerWindow>> _windows;
	std::vector<std::string> _openTitles;
	std::mutex _fileMutex;
	std::vector<std::unique_ptr<FileRequest>> _chosenFiles;
	ImGuiID _dockSpaceID = 0;
	bool _standardLayoutRequested = false;
	std::string _loadedLayout;
	std::vector<std::string> _frontTitles;
	int _frontTitlesDelay = 0;
};

// Each group of windows. These add the ones for a device when it first appears.
void AddProcessorWindows(Debugger& debugger, IProcessor& processor, const std::string& name);
void AddMemoryWindow(Debugger& debugger, const std::string& deviceName);
void AddProcessorMemoryWindow(Debugger& debugger, const std::string& processorName);
void AddVideoWindows(Debugger& debugger);
void AddSoundWindows(Debugger& debugger);
void AddSystemWindows(Debugger& debugger);
void AddPageWindows(Debugger& debugger, IGenericAccess& device, const std::string& name);

// Used by Debugger to pass on an address to show
class AddressWindow :public DebuggerWindow
{
public:
	using DebuggerWindow::DebuggerWindow;
	virtual void ShowAddress(unsigned int address) = 0;
};

#endif
