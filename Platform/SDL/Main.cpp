// Exodus, using SDL for video, audio and input, and Dear ImGui for the user interface. See Platform/Linux/Readme.md.
#include "../Common/EmulatorHost.h"
#include "../Common/Settings.h"
#include "../Debugger/Debugger.h"
#include "AudioOutput.h"
#include "DebuggerPlatform.h"
#include "Input.h"
#include "StateSlots.h"
#include "VideoOutput.h"
#include "DataConversion/DataConversion.pkg"
#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#include <algorithm>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <stdio.h>
#include <unistd.h>

static const char* const ApplicationName = "Exodus";
static const char* const ApplicationVersion = "2.1";
static const size_t MaximumRecentROMs = 10;

class Application
{
public:
	int Run(int argc, char** argv);

private:
	bool Start();
	void Shutdown();
	void HandleEvent(const SDL_Event& event);
	void HandleKeyDown(const SDL_KeyboardEvent& key);
	void DrawFrame();

	// User interface
	void DrawMenus();
	void DrawControlsWindow();
	void DrawPreferencesWindow();
	void DrawAboutWindow();
	void DrawArchiveWindow();
	void DrawBootROMMenu();
	void DrawMessage();
	void ShowMessage(const std::string& message);

	// Commands
	void ChooseROM();
	void OpenROM(const std::string& path);
	void CloseROM();
	void SetPaused(bool state);
	void RunFrame();
	void SaveState(bool debuggerState);
	void LoadState(bool debuggerState);
	void ChooseStateFile(bool save, bool debuggerState);
	void SetLimitSpeed(bool state);
	void SetBootROM(const std::string& path);
	void Reset(bool hard);
	void SaveScreenshot();
	void SetFullScreen(bool state);
	void LoadFolders();
	std::string GetBreakpointsPath() const;
	void SaveBreakpoints();
	void LoadBreakpoints();
	static void SDLCALL ROMChosen(void* application, const char* const* files, int filter);

private:
	SDL_Window* _window = nullptr;
	SDL_Renderer* _renderer = nullptr;
	Uint32 _romChosenEvent = 0;
	std::string _dataDirectory;
	std::string _layoutPath;
	std::unique_ptr<Settings> _settings;
	std::unique_ptr<EmulatorHost> _host;
	std::unique_ptr<VideoOutput> _video;
	std::unique_ptr<DebuggerPlatform> _debuggerPlatform;
	std::unique_ptr<Debugger> _debugger;
	Input _input;
	std::vector<std::string> _recentROMs;
	std::vector<std::string> _archiveROMs;
	StateSlots _states;

	bool _quit = false;
	bool _fullScreen = false;
	bool _fastForward = false;
	bool _limitSpeed = true;
	bool _showBorders = false;
	bool _wholeMultiples = false;
	bool _smooth = false;
	bool _showControls = false;
	bool _showPreferences = false;
	bool _showAbout = false;
	bool _runWhenOpened = true;
	bool _loadLayoutWithDebuggerState = false;
	int _volume = 100;
	int _bootROMMode = 0;
	std::string _region;
	std::string _screenshotDirectory;

	std::string _message;
	Uint64 _messageEndTime = 0;
	Uint64 _speedStartTime = 0;
	unsigned int _speedFrameCount = 0;
	double _framesPerSecond = 0;
};

// The folders which can be changed
struct Folder { const char* setting; const char* name; const char* defaultName; };
static const Folder StateFolder = {"StateDirectory", "States", "States"};
static const Folder BackupRAMFolder = {"BackupRAMDirectory", "Backup RAM", "PersistentState"};
static const Folder ScreenshotFolder = {"ScreenshotDirectory", "Screenshots", "Screenshots"};
static const Folder CaptureFolder = {"CaptureDirectory", "Recordings and traces", "Captures"};

//----------------------------------------------------------------------------------------------------------------------
// Setup
//----------------------------------------------------------------------------------------------------------------------
bool Application::Start()
{
	SDL_SetAppMetadata(ApplicationName, nullptr, "exodus");
	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
	{
		fprintf(stderr, "Could not start SDL: %s\n", SDL_GetError());
		return false;
	}
	if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
	{
		SDL_Log("There won't be any sound: %s", SDL_GetError());
	}
	_romChosenEvent = SDL_RegisterEvents(1);

	// Load the settings
	char* dataDirectory = SDL_GetPrefPath(nullptr, ApplicationName);
	if (dataDirectory == nullptr)
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, ApplicationName, SDL_GetError(), nullptr);
		return false;
	}
	_dataDirectory = dataDirectory;
	SDL_free(dataDirectory);
	while ((_dataDirectory.size() > 1) && (_dataDirectory.back() == '/'))
	{
		_dataDirectory.pop_back();
	}
	_settings.reset(new Settings(_dataDirectory + "/Settings.xml"));
	_settings->Load();
	_input.LoadSettings(*_settings);
	_limitSpeed = (_settings->GetInt("LimitSpeed", 1) != 0);
	_showBorders = (_settings->GetInt("ShowBorders", 0) != 0);
	_wholeMultiples = (_settings->GetInt("WholeMultiples", 0) != 0);
	_smooth = (_settings->GetInt("Smooth", 0) != 0);
	_volume = std::clamp(_settings->GetInt("Volume", 100), 0, 100);
	_region = _settings->Get("Region");
	_runWhenOpened = (_settings->GetInt("RunWhenOpened", 1) != 0);
	_loadLayoutWithDebuggerState = (_settings->GetInt("LoadLayoutWithDebuggerState", 0) != 0);
	_bootROMMode = std::clamp(_settings->GetInt("BootROMMode", 0), 0, (int)EmulatorHost::BootROMMode::WithLockout);
	LoadFolders();
	for (size_t i = 0; i < MaximumRecentROMs; ++i)
	{
		std::string path = _settings->Get("RecentROM" + std::to_string(i));
		if (!path.empty())
		{
			_recentROMs.push_back(path);
		}
	}
	AudioOutput::SetVolume((float)_volume / 100.0f);

	// Create the window
	int width = std::max(_settings->GetInt("WindowWidth", 960), 320);
	int height = std::max(_settings->GetInt("WindowHeight", 740), 240);
	if (!SDL_CreateWindowAndRenderer(ApplicationName, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &_window, &_renderer))
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, ApplicationName, SDL_GetError(), nullptr);
		return false;
	}
	SDL_SetRenderVSync(_renderer, 1);
	_video.reset(new VideoOutput());

	// Set up the user interface. The size of a window is measured in pixels on X11, but not on Wayland, so only apply the part of
	// the display scale that the window doesn't.
	ImGui::CreateContext();
	_layoutPath = _dataDirectory + "/Layout.ini";
	ImGui::GetIO().IniFilename = _layoutPath.c_str();
	ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	float scale = SDL_GetWindowDisplayScale(_window) / SDL_GetWindowPixelDensity(_window);
	ImGui::GetStyle().ScaleAllSizes(scale);
	ImGui::GetStyle().FontScaleDpi = scale;
	ImGui::GetIO().Fonts->AddFontDefaultVector();
	ImGui_ImplSDL3_InitForSDLRenderer(_window, _renderer);
	ImGui_ImplSDLRenderer3_Init(_renderer);

	// Load the console
	EmulatorHost::Configuration configuration;
	configuration.pluginDirectory = std::string(SDL_GetBasePath()) + "plugins";
	configuration.moduleDirectory = std::string(SDL_GetBasePath()) + "Modules";
	configuration.dataDirectory = _dataDirectory;
	configuration.backupRAMDirectory = _settings->Get(BackupRAMFolder.setting);
	configuration.captureDirectory = _settings->Get(CaptureFolder.setting);
	configuration.enableBackupRAMFiles = (_settings->GetInt("BackupRAMFiles", 1) != 0);
	configuration.enableThrottling = _limitSpeed;
	configuration.createAudioOutput = [](unsigned int channelCount, unsigned int samplesPerSec) { return new AudioOutput(channelCount, samplesPerSec); };
	_host.reset(new EmulatorHost(configuration));
	bool result = _host->Start();
	for (unsigned int port = 0; result && (port < EmulatorHost::ControllerPortCount); ++port)
	{
		int type = _settings->GetInt("Port" + std::to_string(port + 1) + ".Type", (int)EmulatorHost::ControllerType::SixButton);
		result = _host->SetControllerType(port, (EmulatorHost::ControllerType)std::clamp(type, 0, (int)EmulatorHost::ControllerType::SixButton));
	}
	if (!result)
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, ApplicationName, _host->GetErrorMessage().c_str(), _window);
		return false;
	}
	_host->SetRegion(_region);
	_host->SetBootROMMode((EmulatorHost::BootROMMode)_bootROMMode);
	std::string bootROMPath = _settings->Get("BootROM");
	if (!bootROMPath.empty() && !_host->SetBootROM(bootROMPath))
	{
		ShowMessage(_host->GetErrorMessage());
	}
	_debuggerPlatform.reset(new DebuggerPlatform(_window, _renderer));
	_debugger.reset(new Debugger(*_host, *_debuggerPlatform, _video->GetView()));
	_debugger->LoadSettings(*_settings);
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void Application::Shutdown()
{
	// This saves backup RAM, so do it first
	if (_host != nullptr)
	{
		SaveBreakpoints();
		_host->Shutdown();
	}
	if (_window != nullptr)
	{
		if (!_fullScreen && ((SDL_GetWindowFlags(_window) & SDL_WINDOW_MAXIMIZED) == 0))
		{
			int width;
			int height;
			SDL_GetWindowSize(_window, &width, &height);
			_settings->SetInt("WindowWidth", width);
			_settings->SetInt("WindowHeight", height);
		}
		_input.SaveSettings(*_settings);
		if (_debugger != nullptr)
		{
			_debugger->SaveSettings(*_settings);
			ImGui::SaveIniSettingsToDisk(_layoutPath.c_str());
		}
		_settings->SetInt("LimitSpeed", _limitSpeed);
		_settings->SetInt("ShowBorders", _showBorders);
		_settings->SetInt("WholeMultiples", _wholeMultiples);
		_settings->SetInt("Smooth", _smooth);
		_settings->SetInt("Volume", _volume);
		_settings->Set("Region", _region);
		_settings->SetInt("RunWhenOpened", _runWhenOpened);
		_settings->SetInt("LoadLayoutWithDebuggerState", _loadLayoutWithDebuggerState);
		_settings->SetInt("BootROMMode", _bootROMMode);
		for (size_t i = 0; i < MaximumRecentROMs; ++i)
		{
			_settings->Set("RecentROM" + std::to_string(i), (i < _recentROMs.size())? _recentROMs[i]: "");
		}
		if (!_settings->Save())
		{
			SDL_Log("Could not save the settings to %s", _dataDirectory.c_str());
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
int Application::Run(int argc, char** argv)
{
	const char* romPath = nullptr;
	bool verbose = false;
	for (int i = 1; i < argc; ++i)
	{
		std::string argument = argv[i];
		if (argument == "--fullscreen")
		{
			_fullScreen = true;
		}
		else if (argument == "--verbose")
		{
			verbose = true;
		}
		else if ((argument[0] == '-') || (romPath != nullptr))
		{
			fprintf(stderr, "usage: %s [--fullscreen] [--verbose] [rom]\n", argv[0]);
			return (argument == "--help")? 0: 2;
		}
		else
		{
			romPath = argv[i];
		}
	}

	// The core writes a lot of debugging information here
	if (!verbose)
	{
		std::wcout.setstate(std::ios_base::failbit);
	}

	bool started = Start();
	if (started)
	{
		SetFullScreen(_fullScreen);
		if (romPath != nullptr)
		{
			// The ROM is loaded using its full path, so that it still works from the list of recent files
			char* fullPath = realpath(romPath, nullptr);
			OpenROM((fullPath != nullptr)? fullPath: romPath);
			free(fullPath);
		}
		while (!_quit)
		{
			SDL_Event event;
			while (SDL_PollEvent(&event))
			{
				HandleEvent(event);
			}
			_input.UpdateControllers(*_host, !ImGui::GetIO().WantTextInput && !_debugger->UsesKeyboard());
			_host->SendButtonChanges();
			DrawFrame();
		}
	}
	Shutdown();
	return started? 0: 1;
}

//----------------------------------------------------------------------------------------------------------------------
// Events
//----------------------------------------------------------------------------------------------------------------------
// ImGui's own conversion, which its header doesn't declare
ImGuiKey ImGui_ImplSDL3_KeyEventToImGuiKey(SDL_Keycode keycode, SDL_Scancode scancode);

static ImGuiKeyChord GetKeyChord(const SDL_KeyboardEvent& key)
{
	ImGuiKeyChord result = ImGui_ImplSDL3_KeyEventToImGuiKey(key.key, key.scancode);
	result |= ((key.mod & SDL_KMOD_CTRL) != 0)? ImGuiMod_Ctrl: 0;
	result |= ((key.mod & SDL_KMOD_SHIFT) != 0)? ImGuiMod_Shift: 0;
	result |= ((key.mod & SDL_KMOD_ALT) != 0)? ImGuiMod_Alt: 0;
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
void Application::HandleEvent(const SDL_Event& event)
{
	if (_input.HandleEvent(event))
	{
		return;
	}
	ImGui_ImplSDL3_ProcessEvent(&event);
	if (event.type == SDL_EVENT_QUIT)
	{
		_quit = true;
	}
	else if (event.type == SDL_EVENT_DROP_FILE)
	{
		OpenROM(event.drop.data);
	}
	else if (event.type == _romChosenEvent)
	{
		std::unique_ptr<std::string> path((std::string*)event.user.data1);
		if (event.user.code == 0)
		{
			OpenROM(*path);
		}
		else
		{
			ShowMessage("Could not show the file window: " + *path);
		}
	}
	else if ((event.type == SDL_EVENT_KEY_DOWN) && _debugger->HandleKeyDown(GetKeyChord(event.key)))
	{
		// This was for a debugger window
	}
	else if ((event.type == SDL_EVENT_KEY_DOWN) && !event.key.repeat)
	{
		HandleKeyDown(event.key);
	}
	else if ((event.type == SDL_EVENT_KEY_UP) && (event.key.scancode == SDL_SCANCODE_TAB))
	{
		_fastForward = false;
		_host->SetThrottling(_limitSpeed);
	}
	else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
	{
		_input.StopChoosing();
		_fastForward = false;
		_host->SetThrottling(_limitSpeed);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Application::HandleKeyDown(const SDL_KeyboardEvent& key)
{
	bool control = ((key.mod & SDL_KMOD_CTRL) != 0);
	bool shift = ((key.mod & SDL_KMOD_SHIFT) != 0);
	if (control && (key.key >= SDLK_0) && (key.key <= SDLK_9))
	{
		_states.Select((int)(key.key - SDLK_0));
		return;
	}
	switch (key.key)
	{
	case SDLK_O:
		if (control)
		{
			ChooseROM();
		}
		break;
	case SDLK_Q:
		if (control)
		{
			_quit = true;
		}
		break;
	case SDLK_W:
		if (control)
		{
			_debugger->ChooseLayout(false);
		}
		break;
	case SDLK_F2:
		SetPaused(true);
		break;
	case SDLK_F3:
		if (shift)
		{
			RunFrame();
		}
		else
		{
			SetPaused(false);
		}
		break;
	case SDLK_F4:
		// Leave Alt+F4 to the desktop
		if ((key.mod & SDL_KMOD_ALT) == 0)
		{
			Reset(true);
		}
		break;
	case SDLK_F5:
		if (shift)
		{
			ChooseStateFile(true, control);
		}
		else
		{
			SaveState(control);
		}
		break;
	case SDLK_F6:
		_states.Select(_states.GetSelected() - 1);
		break;
	case SDLK_F7:
		_states.Select(_states.GetSelected() + 1);
		break;
	case SDLK_F8:
		if (shift)
		{
			ChooseStateFile(false, control);
		}
		else
		{
			LoadState(control);
		}
		break;
	case SDLK_F9:
		SetLimitSpeed(!_limitSpeed);
		ShowMessage(_limitSpeed? "The speed is limited": "The speed isn't limited");
		break;
	case SDLK_F11:
		SetFullScreen(!_fullScreen);
		break;
	case SDLK_F12:
		SaveScreenshot();
		break;
	case SDLK_ESCAPE:
		SetFullScreen(false);
		break;
	case SDLK_TAB:
		// Leave Alt+Tab to the desktop. Ctrl+Tab changes window.
		if (((key.mod & SDL_KMOD_ALT) == 0) && !control)
		{
			_fastForward = true;
			_host->SetThrottling(false);
		}
		break;
	default:
		break;
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Commands
//----------------------------------------------------------------------------------------------------------------------
void SDLCALL Application::ROMChosen(void* application, const char* const* files, int)
{
	// This may be called from another thread, so pass the result to the main one. There's nothing to do if it was cancelled.
	if ((files != nullptr) && (*files == nullptr))
	{
		return;
	}
	SDL_Event event = {};
	event.type = ((Application*)application)->_romChosenEvent;
	event.user.code = (files != nullptr)? 0: 1;
	event.user.data1 = new std::string((files != nullptr)? *files: SDL_GetError());
	SDL_PushEvent(&event);
}

//----------------------------------------------------------------------------------------------------------------------
// ROMs in archives have the path of the archive, then '|', then their name
static std::string GetFilePath(const std::string& romPath)
{
	return SDL_GetPathInfo(romPath.c_str(), nullptr)? romPath: romPath.substr(0, romPath.find('|'));
}

//----------------------------------------------------------------------------------------------------------------------
void Application::ChooseROM()
{
	static const SDL_DialogFileFilter filters[] = {{"Mega Drive ROMs", "bin;gen;md;zip"}, {"All files", "*"}};
	std::string directory;
	if (!_recentROMs.empty())
	{
		std::string path = GetFilePath(_recentROMs.front());
		directory = path.substr(0, path.find_last_of('/') + 1);
	}
	SDL_ShowOpenFileDialog(ROMChosen, this, _window, filters, SDL_arraysize(filters), directory.empty()? nullptr: directory.c_str(), false);
}

//----------------------------------------------------------------------------------------------------------------------
void Application::OpenROM(const std::string& path)
{
	// Find the ROM first if this is an archive
	if ((path.size() > 4) && (SDL_strcasecmp(path.c_str() + path.size() - 4, ".zip") == 0))
	{
		std::vector<std::string> romPaths;
		if (!_host->FindROMsInArchive(path, romPaths))
		{
			ShowMessage(_host->GetErrorMessage());
		}
		else if (romPaths.size() == 1)
		{
			OpenROM(romPaths.front());
		}
		else
		{
			_archiveROMs = romPaths;
		}
		return;
	}

	// Each ROM has its own breakpoints. Keep them if it's the same one, as they may have changed since they were saved.
	std::string previousName = _host->GetROMName();
	SaveBreakpoints();
	if (!_host->LoadROM(path))
	{
		ShowMessage(_host->GetErrorMessage());
		std::vector<std::string>::iterator entry = std::find(_recentROMs.begin(), _recentROMs.end(), path);
		if ((entry != _recentROMs.end()) && !SDL_GetPathInfo(GetFilePath(path).c_str(), nullptr))
		{
			_recentROMs.erase(entry);
		}

		// A ROM which was already running carries on, unless it has been replaced
		if (!_host->IsROMLoaded())
		{
			CloseROM();
		}
		return;
	}
	_recentROMs.erase(std::remove(_recentROMs.begin(), _recentROMs.end(), path), _recentROMs.end());
	_recentROMs.insert(_recentROMs.begin(), path);
	_recentROMs.resize(std::min(_recentROMs.size(), MaximumRecentROMs));
	SDL_SetWindowTitle(_window, (_host->GetROMName() + " - " + ApplicationName).c_str());
	if (_host->GetROMName() != previousName)
	{
		LoadBreakpoints();
	}
	if (_runWhenOpened)
	{
		_host->Run();
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Application::CloseROM()
{
	SaveBreakpoints();
	_host->UnloadROM();
	_video->Clear();
	SDL_SetWindowTitle(_window, ApplicationName);
}

//----------------------------------------------------------------------------------------------------------------------
void Application::RunFrame()
{
	_host->RunFrame();
}

//----------------------------------------------------------------------------------------------------------------------
void Application::SetPaused(bool state)
{
	if (!_host->IsROMLoaded())
	{
		return;
	}
	if (state)
	{
		_host->Stop();
	}
	else
	{
		_host->Run();
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Application::Reset(bool hard)
{
	if (!_host->IsROMLoaded())
	{
		return;
	}
	if (!hard)
	{
		_host->SoftReset();
	}
	else if (!_host->HardReset())
	{
		ShowMessage(_host->GetErrorMessage());
		if (!_host->IsROMLoaded())
		{
			CloseROM();
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
// The names of ROMs are unique enough, as states and backup RAM use them too
std::string Application::GetBreakpointsPath() const
{
	return _dataDirectory + "/Breakpoints/" + _host->GetROMName() + ".xml";
}

//----------------------------------------------------------------------------------------------------------------------
void Application::SaveBreakpoints()
{
	if (_host->IsROMLoaded() && !_host->SaveBreakpoints(GetBreakpointsPath()))
	{
		ShowMessage(_host->GetErrorMessage());
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Application::LoadBreakpoints()
{
	if (!_host->LoadBreakpoints(GetBreakpointsPath()))
	{
		ShowMessage(_host->GetErrorMessage());
		return;
	}

	// Otherwise it wouldn't be clear why the game stops
	size_t count = 0;
	std::vector<IProcessor*> processors = _host->GetProcessors();
	for (IProcessor* processor : processors)
	{
		count += processor->GetBreakpointList().Get().size() + processor->GetWatchpointList().Get().size();
	}
	if (count > 0)
	{
		ShowMessage("This ROM has " + std::to_string(count) + ((count == 1)? " breakpoint": " breakpoints"));
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Application::SaveState(bool debuggerState)
{
	if (!_host->IsROMLoaded())
	{
		return;
	}
	bool saved = _host->SaveState(debuggerState? _states.GetDebuggerStatePath(*_host): _states.GetStatePath(*_host), debuggerState);
	if (!saved)
	{
		ShowMessage(_host->GetErrorMessage());
	}
	else if (debuggerState && !_debugger->SaveLayout(_states.GetLayoutPath(*_host)))
	{
		ShowMessage("Could not save the layout");
	}
	else
	{
		ShowMessage((debuggerState? "Saved debugger state ": "Saved state ") + std::to_string(_states.GetSelected()));
	}
	_states.Select(_states.GetSelected());
}

//----------------------------------------------------------------------------------------------------------------------
void Application::LoadState(bool debuggerState)
{
	if (!_host->IsROMLoaded())
	{
		return;
	}
	std::string name = (debuggerState? "debugger state": "state");
	std::string slot = std::to_string(_states.GetSelected());
	std::string path = debuggerState? _states.GetDebuggerStatePath(*_host): _states.GetStatePath(*_host);
	if (!SDL_GetPathInfo(path.c_str(), nullptr))
	{
		ShowMessage("There's no " + name + " in slot " + slot);
		return;
	}
	if (!_host->LoadState(path, debuggerState))
	{
		ShowMessage(_host->GetErrorMessage());
		return;
	}
	if (debuggerState && _loadLayoutWithDebuggerState)
	{
		_debugger->LoadLayout(_states.GetLayoutPath(*_host));
	}
	ShowMessage("Loaded " + name + " " + slot);
}

//----------------------------------------------------------------------------------------------------------------------
void Application::ChooseStateFile(bool save, bool debuggerState)
{
	if (!_host->IsROMLoaded())
	{
		return;
	}
	static const std::vector<Debugger::FileFilter> filters = {{"States", "zip;exs;xml"}, {"All files", "*"}};
	_debugger->ChooseFile(save, filters, _states.GetDirectory() + "/", [this, save, debuggerState](const std::string& chosenPath)
	{
		if (!_host->IsROMLoaded())
		{
			return;
		}
		std::string path = save? Debugger::AddExtension(chosenPath, ".zip"): chosenPath;
		bool result = save? _host->SaveState(path, debuggerState): _host->LoadState(path, debuggerState);
		ShowMessage(result? ((save? "Saved ": "Loaded ") + path): _host->GetErrorMessage());
	});
}

//----------------------------------------------------------------------------------------------------------------------
void Application::SetLimitSpeed(bool state)
{
	_limitSpeed = state;
	_host->SetThrottling(_limitSpeed);
}

//----------------------------------------------------------------------------------------------------------------------
void Application::SetBootROM(const std::string& path)
{
	if (!_host->SetBootROM(path))
	{
		ShowMessage(_host->GetErrorMessage());
		return;
	}
	_settings->Set("BootROM", path);
}

//----------------------------------------------------------------------------------------------------------------------
void Application::LoadFolders()
{
	auto getPath = [&](const Folder& folder) { std::string path = _settings->Get(folder.setting); return path.empty()? (_dataDirectory + "/" + folder.defaultName): path; };
	_states.SetDirectory(getPath(StateFolder));
	_screenshotDirectory = getPath(ScreenshotFolder);
}

//----------------------------------------------------------------------------------------------------------------------
void Application::SaveScreenshot()
{
	if (!_host->IsROMLoaded())
	{
		return;
	}
	SDL_Time now;
	SDL_DateTime time;
	SDL_GetCurrentTime(&now);
	SDL_TimeToDateTime(now, &time, true);
	char name[64];
	snprintf(name, sizeof(name), " %04d-%02d-%02d %02d.%02d.%02d.%03d.png", time.year, time.month, time.day, time.hour, time.minute, time.second, time.nanosecond / 1000000);
	std::string path = _screenshotDirectory + "/" + _host->GetROMName() + name;
	bool saved = SDL_CreateDirectory(_screenshotDirectory.c_str()) && _video->SaveImage(path);
	ShowMessage(saved? ("Saved " + path): "Could not save the screenshot");
}

//----------------------------------------------------------------------------------------------------------------------
void Application::SetFullScreen(bool state)
{
	_fullScreen = state;
	SDL_SetWindowFullscreen(_window, state);
}

//----------------------------------------------------------------------------------------------------------------------
void Application::ShowMessage(const std::string& message)
{
	_message = message;
	_messageEndTime = SDL_GetTicks() + 3000;
}

//----------------------------------------------------------------------------------------------------------------------
// User interface
//----------------------------------------------------------------------------------------------------------------------
void Application::DrawFrame()
{
	// Get the latest picture, and measure the speed
	if (_host->IsROMLoaded())
	{
		std::string region = _host->GetActiveRegion();
		_speedFrameCount += _video->Update(_renderer, _host->GetVDP(), _host->IsRunning(), _showBorders, (region == "E") || (region == "JPAL"));
	}
	Uint64 time = SDL_GetTicks();
	if ((time - _speedStartTime) >= 1000)
	{
		_framesPerSecond = (_speedFrameCount * 1000.0) / (double)(time - _speedStartTime);
		_speedFrameCount = 0;
		_speedStartTime = time;
	}

	_debugger->ApplyLayout();
	ImGui_ImplSDLRenderer3_NewFrame();
	ImGui_ImplSDL3_NewFrame();
	ImGui::NewFrame();

	// Hide the menus when using the full screen, unless the mouse is near the top
	if (!_fullScreen || (ImGui::GetIO().MousePos.y < (ImGui::GetFrameHeight() * 1.5f)) || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
	{
		DrawMenus();
	}
	_debugger->DrawWindows();
	if (_showControls)
	{
		DrawControlsWindow();
	}
	else
	{
		_input.StopChoosing();
	}
	if (_showPreferences)
	{
		DrawPreferencesWindow();
	}
	if (_showAbout)
	{
		DrawAboutWindow();
	}
	DrawArchiveWindow();
	if (_host->IsROMLoaded())
	{
		_states.DrawSlots(*_host, _renderer);
	}
	DrawMessage();

	// Draw the picture in the space which the debugger windows leave
	ImVec2 uiScale = ImGui::GetIO().DisplayFramebufferScale;
	SDL_FRect area = {};
	const ImGuiDockNode* centre = ImGui::DockBuilderGetCentralNode(_debugger->GetDockSpaceID());
	if (centre != nullptr)
	{
		// The menus cover it when using the full screen
		float menuHeight = _fullScreen? (ImGui::GetMainViewport()->WorkPos.y - ImGui::GetMainViewport()->Pos.y): 0.0f;
		menuHeight = (centre->Pos.y <= ImGui::GetMainViewport()->WorkPos.y)? menuHeight: 0.0f;
		area = {centre->Pos.x * uiScale.x, (centre->Pos.y - menuHeight) * uiScale.y, centre->Size.x * uiScale.x, (centre->Size.y + menuHeight) * uiScale.y};
	}
	if (_host->IsROMLoaded())
	{
		_video->GetView().DrawOverlays(*ImGui::GetBackgroundDrawList(), _host->GetVDP());
	}
	ImGui::Render();
	SDL_SetRenderDrawColor(_renderer, 0, 0, 0, 255);
	SDL_RenderClear(_renderer);
	_video->Draw(_renderer, area, _wholeMultiples, _smooth, uiScale);
	SDL_SetRenderScale(_renderer, uiScale.x, uiScale.y);
	ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), _renderer);
	SDL_SetRenderScale(_renderer, 1.0f, 1.0f);
	SDL_RenderPresent(_renderer);

	// If the window isn't visible, nothing else limits how often this runs
	if ((SDL_GetWindowFlags(_window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED | SDL_WINDOW_HIDDEN)) != 0)
	{
		SDL_Delay(10);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Application::DrawMenus()
{
	if (!ImGui::BeginMainMenuBar())
	{
		return;
	}
	bool loaded = _host->IsROMLoaded();
	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("Open ROM...", "Ctrl+O"))
		{
			ChooseROM();
		}
		if (ImGui::BeginMenu("Open Recent", !_recentROMs.empty()))
		{
			std::string selectedPath;
			for (size_t i = 0; i < _recentROMs.size(); ++i)
			{
				const std::string& path = _recentROMs[i];
				ImGui::PushID((int)i);
				if (ImGui::MenuItem(path.substr(path.find_last_of("/|") + 1).c_str()))
				{
					selectedPath = path;
				}
				ImGui::PopID();
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Clear List"))
			{
				_recentROMs.clear();
			}
			if (!selectedPath.empty())
			{
				OpenROM(selectedPath);
			}
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem("Close ROM", nullptr, false, loaded))
		{
			CloseROM();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Save State", "F5", false, loaded))
		{
			SaveState(false);
		}
		if (ImGui::MenuItem("Load State", "F8", false, loaded))
		{
			LoadState(false);
		}
		if (ImGui::BeginMenu("State Slot", loaded))
		{
			_states.DrawMenu(*_host, _renderer);
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem("Save State to File...", "Shift+F5", false, loaded))
		{
			ChooseStateFile(true, false);
		}
		if (ImGui::MenuItem("Load State from File...", "Shift+F8", false, loaded))
		{
			ChooseStateFile(false, false);
		}
		if (ImGui::BeginMenu("Debugger State", loaded))
		{
			ImGui::TextDisabled("Breakpoints and the other settings of the debugger");
			ImGui::Separator();
			if (ImGui::MenuItem("Save", "Ctrl+F5"))
			{
				SaveState(true);
			}
			if (ImGui::MenuItem("Load", "Ctrl+F8"))
			{
				LoadState(true);
			}
			if (ImGui::MenuItem("Save to File...", "Ctrl+Shift+F5"))
			{
				ChooseStateFile(true, true);
			}
			if (ImGui::MenuItem("Load from File...", "Ctrl+Shift+F8"))
			{
				ChooseStateFile(false, true);
			}
			ImGui::EndMenu();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Save Screenshot", "F12", false, loaded))
		{
			SaveScreenshot();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Quit", "Ctrl+Q"))
		{
			_quit = true;
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("System"))
	{
		if (ImGui::MenuItem("Pause", "F2", false, loaded && _host->IsRunning()))
		{
			SetPaused(true);
		}
		if (ImGui::MenuItem("Run", "F3", false, loaded && !_host->IsRunning()))
		{
			SetPaused(false);
		}
		if (ImGui::MenuItem("Run One Frame", "Shift+F3", false, loaded))
		{
			RunFrame();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Press Reset Button", nullptr, false, loaded))
		{
			Reset(false);
		}
		if (ImGui::MenuItem("Turn Off and On", "F4", false, loaded))
		{
			Reset(true);
		}
		ImGui::Separator();
		if (ImGui::BeginMenu("Region"))
		{
			static const char* const regions[][2] = {{"", "Automatic"}, {"U", "North America"}, {"E", "Europe"}, {"J", "Japan"}, {"JPAL", "Japan, 50 Hz (never sold)"}};
			for (const char* const* region : regions)
			{
				if (ImGui::MenuItem(region[1], nullptr, _region == region[0]))
				{
					_region = region[0];
					_host->SetRegion(_region);
				}
			}
			ImGui::Separator();
			ImGui::TextDisabled("Some games only check this when they start");
			ImGui::EndMenu();
		}
		DrawBootROMMenu();
		if (ImGui::MenuItem("Limit Speed", "F9", _limitSpeed))
		{
			SetLimitSpeed(!_limitSpeed);
		}
		ImGui::SetItemTooltip("Hold Tab to go faster for a moment");
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("View"))
	{
		if (ImGui::MenuItem("Full Screen", "F11", _fullScreen))
		{
			SetFullScreen(!_fullScreen);
		}
		ImGui::Separator();
		ImGui::MenuItem("Show Borders", nullptr, &_showBorders);
		ImGui::MenuItem("Only Use Whole Multiples", nullptr, &_wholeMultiples);
		ImGui::MenuItem("Smooth", nullptr, &_smooth);
		ImGui::EndMenu();
	}
	_debugger->DrawMenu();
	if (ImGui::BeginMenu("Settings"))
	{
		ImGui::MenuItem("Controls...", nullptr, &_showControls);
		ImGui::MenuItem("Preferences...", nullptr, &_showPreferences);
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
		if (ImGui::SliderInt("Volume", &_volume, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp))
		{
			AudioOutput::SetVolume((float)_volume / 100.0f);
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Help"))
	{
		ImGui::MenuItem("About Exodus", nullptr, &_showAbout);
		ImGui::EndMenu();
	}

	// Show the speed on the right
	if (_host->IsROMLoaded())
	{
		char text[32] = "Paused";
		if (_host->IsRunning())
		{
			snprintf(text, sizeof(text), "%.0f fps", _framesPerSecond);
		}
		ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(text).x - (ImGui::GetStyle().ItemSpacing.x * 2));
		ImGui::TextDisabled("%s", text);
	}
	ImGui::EndMainMenuBar();
}

//----------------------------------------------------------------------------------------------------------------------
void Application::DrawControlsWindow()
{
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (!ImGui::Begin("Controls", &_showControls, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking))
	{
		ImGui::End();
		return;
	}
	if (ImGui::BeginTabBar("Ports"))
	{
		for (unsigned int port = 0; port < EmulatorHost::ControllerPortCount; ++port)
		{
			if (!ImGui::BeginTabItem(("Player " + std::to_string(port + 1)).c_str()))
			{
				continue;
			}
			std::string settingName = "Port" + std::to_string(port + 1) + ".Type";
			int type = _settings->GetInt(settingName, (int)EmulatorHost::ControllerType::SixButton);
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
			if (ImGui::Combo("Controller", &type, "None\0" "3 buttons\0" "6 buttons\0"))
			{
				_settings->SetInt(settingName, type);
				if (!_host->SetControllerType(port, (EmulatorHost::ControllerType)type))
				{
					ShowMessage(_host->GetErrorMessage());
				}
			}
			std::string gamepadName = _input.GetGamepadName(port);
			ImGui::TextDisabled("Gamepad: %s", gamepadName.empty()? "not connected": gamepadName.c_str());

			unsigned int buttonCount = (type == (int)EmulatorHost::ControllerType::None)? 0: ((type == (int)EmulatorHost::ControllerType::ThreeButton)? 8: 12);
			if ((buttonCount > 0) && ImGui::BeginTable("Buttons", 3, ImGuiTableFlags_BordersInnerV))
			{
				ImGui::TableSetupColumn("Button");
				ImGui::TableSetupColumn("Keyboard");
				ImGui::TableSetupColumn("Gamepad");
				ImGui::TableHeadersRow();
				for (unsigned int i = 0; i < buttonCount; ++i)
				{
					EmulatorHost::Button button = (EmulatorHost::Button)i;
					ImGui::PushID((int)i);
					ImGui::TableNextColumn();
					ImGui::AlignTextToFramePadding();
					ImGui::TextUnformatted(EmulatorHost::GetButtonName(button));
					for (Input::Source source : {Input::Source::Keyboard, Input::Source::Gamepad})
					{
						ImGui::TableNextColumn();
						ImGui::PushID((int)source);
						std::string label = _input.IsChoosing(port, button, source)? "Press...": _input.GetDescription(port, button, source);
						if (ImGui::Button((label + "###Choose").c_str(), ImVec2(ImGui::GetFontSize() * 9, 0)))
						{
							_input.StartChoosing(port, button, source);
						}
						ImGui::PopID();
					}
					ImGui::PopID();
				}
				ImGui::EndTable();
			}
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}
	ImGui::TextDisabled("Press Escape while choosing to remove a key or button");
	if (ImGui::Button("Use Defaults"))
	{
		_input.StopChoosing();
		_input.ResetToDefaults();
	}
	ImGui::End();
}

//----------------------------------------------------------------------------------------------------------------------
void Application::DrawBootROMMenu()
{
	if (!ImGui::BeginMenu("Boot ROM"))
	{
		return;
	}
	static const char* const modes[] = {"None", "On", "On, with the VDP lockout"};
	for (int i = 0; i < (int)SDL_arraysize(modes); ++i)
	{
		if (ImGui::MenuItem(modes[i], nullptr, _bootROMMode == i, (i == 0) || _host->HasBootROM()))
		{
			_bootROMMode = i;
			_host->SetBootROMMode((EmulatorHost::BootROMMode)i);
		}
	}
	ImGui::Separator();
	if (ImGui::MenuItem("Choose File..."))
	{
		static const std::vector<Debugger::FileFilter> filters = {{"Boot ROMs", "bin;gen;md"}, {"All files", "*"}};
		_debugger->ChooseFile(false, filters, _settings->Get("BootROM"), [this](const std::string& path) { SetBootROM(path); });
	}
	ImGui::TextDisabled("%s", _host->HasBootROM()? "This is used when the console is next turned on": "Later consoles have one. It isn't included.");
	ImGui::EndMenu();
}

//----------------------------------------------------------------------------------------------------------------------
// Choose which ROM to open from an archive
void Application::DrawArchiveWindow()
{
	static const char* const title = "Choose a ROM";
	if (_archiveROMs.empty())
	{
		return;
	}
	if (!ImGui::IsPopupOpen(title))
	{
		ImGui::OpenPopup(title);
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	bool open = true;
	std::string selectedPath;
	if (ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		float rows = (float)std::min(_archiveROMs.size(), (size_t)20) + 1;
		if (ImGui::BeginListBox("##ROMs", ImVec2(ImGui::GetFontSize() * 36, ImGui::GetTextLineHeightWithSpacing() * rows)))
		{
			for (const std::string& path : _archiveROMs)
			{
				if (ImGui::Selectable(path.substr(path.find('|', GetFilePath(path).size()) + 1).c_str()))
				{
					selectedPath = path;
				}
			}
			ImGui::EndListBox();
		}
		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			open = false;
		}
		ImGui::EndPopup();
	}
	if (!open || !selectedPath.empty())
	{
		_archiveROMs.clear();
	}
	if (!selectedPath.empty())
	{
		OpenROM(selectedPath);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Application::DrawPreferencesWindow()
{
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::Begin("Preferences", &_showPreferences, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking))
	{
		ImGui::Checkbox("Run a ROM when it's opened", &_runWhenOpened);
		bool backupRAMFiles = (_settings->GetInt("BackupRAMFiles", 1) != 0);
		if (ImGui::Checkbox("Keep backup RAM in files", &backupRAMFiles))
		{
			_settings->SetInt("BackupRAMFiles", backupRAMFiles);
			_host->SetBackupRAMFilesEnabled(backupRAMFiles);
		}
		ImGui::SetItemTooltip("This is how games save. Without this, they start again each time.");
		ImGui::Checkbox("Change the layout when loading a debugger state from a slot", &_loadLayoutWithDebuggerState);

		ImGui::SeparatorText("Folders");
		if (ImGui::BeginTable("Folders", 4, ImGuiTableFlags_SizingFixedFit))
		{
			for (const Folder& folder : {StateFolder, BackupRAMFolder, ScreenshotFolder, CaptureFolder})
			{
				ImGui::PushID(folder.setting);
				ImGui::TableNextColumn();
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(folder.name);
				ImGui::TableNextColumn();
				std::string path = _settings->Get(folder.setting);
				ImGui::TextUnformatted((path.empty()? (_dataDirectory + "/" + folder.defaultName): path).c_str());
				ImGui::TableNextColumn();
				if (ImGui::Button("Change..."))
				{
					_debugger->ChooseFolder(path, [this, folder](const std::string& chosenPath)
					{
						_settings->Set(folder.setting, chosenPath);
						LoadFolders();
					});
				}
				ImGui::TableNextColumn();
				ImGui::BeginDisabled(path.empty());
				if (ImGui::Button("Use Default"))
				{
					_settings->Set(folder.setting, "");
					LoadFolders();
				}
				ImGui::EndDisabled();
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		ImGui::TextDisabled("Backup RAM and recordings use a new folder after Exodus restarts. Existing files aren't moved.");
	}
	ImGui::End();
}

//----------------------------------------------------------------------------------------------------------------------
void Application::DrawAboutWindow()
{
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::Begin("About Exodus", &_showAbout, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking))
	{
		ImGui::Text("Exodus %s, using SDL %d.%d.%d and Dear ImGui %s", ApplicationVersion, SDL_VERSIONNUM_MAJOR(SDL_GetVersion()), SDL_VERSIONNUM_MINOR(SDL_GetVersion()), SDL_VERSIONNUM_MICRO(SDL_GetVersion()), ImGui::GetVersion());
		ImGui::TextUnformatted("Copyright 2006-2018 Exodus Open Source Project");
		ImGui::TextLinkOpenURL("https://www.exodusemulator.com");
		ImGui::SeparatorText("Loaded devices");
		if (ImGui::BeginTable("Devices", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit))
		{
			for (const IDevice* device : _debugger->GetDevices())
			{
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(UTF16ToUTF8(device->GetDeviceInstanceName()).c_str());
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", UTF16ToUTF8(device->GetDeviceClassName()).c_str());
			}
			ImGui::EndTable();
		}
	}
	ImGui::End();
}

//----------------------------------------------------------------------------------------------------------------------
void Application::DrawMessage()
{
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	std::string text;
	ImVec2 position;
	ImVec2 pivot;
	if (SDL_GetTicks() < _messageEndTime)
	{
		text = _message;
		position = ImVec2(viewport->WorkPos.x + ImGui::GetFontSize(), viewport->WorkPos.y + viewport->WorkSize.y - ImGui::GetFontSize());
		pivot = ImVec2(0.0f, 1.0f);
	}
	else if (!_host->IsROMLoaded())
	{
		text = "Open a ROM from the File menu, or drop one here";
		position = viewport->GetWorkCenter();
		pivot = ImVec2(0.5f, 0.5f);
	}
	else
	{
		return;
	}
	ImGui::SetNextWindowPos(position, ImGuiCond_Always, pivot);
	ImGui::SetNextWindowBgAlpha(0.75f);
	ImGui::Begin("Message", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
	ImGui::TextUnformatted(text.c_str());
	ImGui::End();
}

//----------------------------------------------------------------------------------------------------------------------
int main(int argc, char** argv)
{
	// Everything which needs to be saved has been by the time this returns. Don't run the destructors for static objects, as some
	// belong to plugins, and could still be in use by a thread.
	Application* application = new Application();
	int result = application->Run(argc, argv);
	SDL_Quit();
	fflush(nullptr);
	_exit(result);
}
