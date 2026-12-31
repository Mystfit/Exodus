#include "Debugger.h"
#include "DataConversion/DataConversion.pkg"
#include "imgui_internal.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string.h>

// Layouts are in the format which ImGui uses, with a section for the names of the open windows. ImGui ignores that.
static const char* const LayoutSection = "[Exodus][Windows]";
static const char* const LayoutOpenWindow = "Open=";

//----------------------------------------------------------------------------------------------------------------------
// Windows
//----------------------------------------------------------------------------------------------------------------------
DebuggerWindow::DebuggerWindow(Debugger& debugger, const std::string& menuName, const std::string& name, float width, float height)
:_debugger(debugger), _menuName(menuName), _title(menuName + " - " + name), _defaultSize(width, height)
{ }

//----------------------------------------------------------------------------------------------------------------------
DebuggerWindow::~DebuggerWindow()
{ }

//----------------------------------------------------------------------------------------------------------------------
void DebuggerWindow::Show()
{
	isOpen = true;
	_showRequested = true;
}

//----------------------------------------------------------------------------------------------------------------------
void DebuggerWindow::DrawWindow()
{
	isFocused = false;
	if (isOpen)
	{
		_wasOpen = true;
		if (_showRequested)
		{
			ImGui::SetNextWindowFocus();
			_showRequested = false;
		}

		// Sizes are given in characters. Windows which haven't been moved yet start next to each other.
		float fontSize = ImGui::GetFontSize();
		ImGui::SetNextWindowSize(ImVec2(_defaultSize.x * fontSize * 0.55f, _defaultSize.y * ImGui::GetTextLineHeightWithSpacing()), ImGuiCond_FirstUseEver);
		if (ImGui::Begin(_title.c_str(), &isOpen, ImGuiWindowFlags_NoFocusOnAppearing))
		{
			isFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
			Draw();
		}
		ImGui::End();
	}
	if (!isOpen && _wasOpen)
	{
		_wasOpen = false;
		Closed();
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool DebuggerWindow::HandleKeyDown(const SDL_KeyboardEvent&)
{
	return false;
}

//----------------------------------------------------------------------------------------------------------------------
// Setup
//----------------------------------------------------------------------------------------------------------------------
Debugger::Debugger(EmulatorHost& host, SDL_Window* window, SDL_Renderer* renderer, VideoOutput& video)
:_host(host), _window(window), _renderer(renderer), _video(video)
{
	UpdateDevices();
	AddVideoWindows(*this);
	AddSoundWindows(*this);
	AddSystemWindows(*this);
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::LoadSettings(const Settings& settings)
{
	std::vector<std::string> titles;
	for (int i = 0; ; ++i)
	{
		std::string title = settings.Get("DebuggerWindow" + std::to_string(i));
		if (title.empty())
		{
			break;
		}
		titles.push_back(title);
	}
	OpenWindows(titles);
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::OpenWindows(const std::vector<std::string>& titles)
{
	_openTitles = titles;
	for (const std::unique_ptr<DebuggerWindow>& window : _windows)
	{
		window->isOpen = (std::find(titles.begin(), titles.end(), window->GetTitle()) != titles.end());
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::SaveSettings(Settings& settings) const
{
	int count = 0;
	for (const std::unique_ptr<DebuggerWindow>& window : _windows)
	{
		if (window->isOpen)
		{
			settings.Set("DebuggerWindow" + std::to_string(count++), window->GetTitle());
		}
	}
	while (!settings.Get("DebuggerWindow" + std::to_string(count)).empty())
	{
		settings.Set("DebuggerWindow" + std::to_string(count++), "");
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool Debugger::SaveLayout(const std::string& path) const
{
	std::ofstream file(path, std::ios::binary);
	file << LayoutSection << "\n";
	for (const std::unique_ptr<DebuggerWindow>& window : _windows)
	{
		if (window->isOpen)
		{
			file << LayoutOpenWindow << window->GetTitle() << "\n";
		}
	}
	file << "\n" << ImGui::SaveIniSettingsToMemory();
	file.close();
	return file.good();
}

//----------------------------------------------------------------------------------------------------------------------
bool Debugger::LoadLayout(const std::string& path)
{
	std::ifstream file(path, std::ios::binary);
	std::stringstream contents;
	contents << file.rdbuf();
	if (!file || (contents.str().find(LayoutSection) == std::string::npos))
	{
		return false;
	}
	_loadedLayout = contents.str();
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
// Call this between frames, as it replaces everything ImGui knows about where windows are
void Debugger::ApplyLayout()
{
	if (_loadedLayout.empty())
	{
		return;
	}
	std::vector<std::string> titles;
	std::istringstream lines(_loadedLayout);
	std::string line;
	bool inSection = false;
	while (std::getline(lines, line))
	{
		if (line.compare(0, 1, "[") == 0)
		{
			inSection = (line == LayoutSection);
		}
		else if (inSection && (line.compare(0, strlen(LayoutOpenWindow), LayoutOpenWindow) == 0))
		{
			titles.push_back(line.substr(strlen(LayoutOpenWindow)));
		}
	}
	OpenWindows(titles);
	ImGui::LoadIniSettingsFromMemory(_loadedLayout.data(), _loadedLayout.size());
	_loadedLayout.clear();
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::AddWindow(DebuggerWindow* window)
{
	// This may be for a device which wasn't loaded when the settings were
	window->isOpen = (std::find(_openTitles.begin(), _openTitles.end(), window->GetTitle()) != _openTitles.end());
	_windows.emplace_back(window);
}

//----------------------------------------------------------------------------------------------------------------------
// Devices
//----------------------------------------------------------------------------------------------------------------------
void Debugger::UpdateDevices()
{
	std::list<IDevice*> devices = _host.GetSystem().GetLoadedDevices();
	if (std::equal(devices.begin(), devices.end(), _devices.begin(), _devices.end()))
	{
		return;
	}
	_devices.assign(devices.begin(), devices.end());

	// Add windows for anything which hasn't been seen before. They stay in the menu if it goes away, as the next ROM probably has
	// the same thing.
	for (IDevice* device : _devices)
	{
		std::string name = UTF16ToUTF8(device->GetDeviceInstanceName());
		if (!_knownDeviceNames.insert(name).second)
		{
			continue;
		}
		IProcessor* processor = dynamic_cast<IProcessor*>(device);
		IGenericAccess* genericAccess = dynamic_cast<IGenericAccess*>(device);
		if (processor != nullptr)
		{
			AddProcessorWindows(*this, *processor, name);
			AddProcessorMemoryWindow(*this, name);
		}
		if (genericAccess != nullptr)
		{
			AddPageWindows(*this, *genericAccess, name);
		}
		if (dynamic_cast<IMemory*>(device) != nullptr)
		{
			AddMemoryWindow(*this, name);
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
IDevice* Debugger::GetDevice(const std::string& name) const
{
	std::wstring nameUTF16 = UTF8ToUTF16(name);
	for (IDevice* device : _devices)
	{
		if (device->GetDeviceInstanceName().Get() == nameUTF16)
		{
			return device;
		}
	}
	return nullptr;
}

//----------------------------------------------------------------------------------------------------------------------
DebuggerWindow* Debugger::FindWindow(const std::string& title) const
{
	for (const std::unique_ptr<DebuggerWindow>& window : _windows)
	{
		if (window->GetTitle() == title)
		{
			return window.get();
		}
	}
	return nullptr;
}

//----------------------------------------------------------------------------------------------------------------------
// User interface
//----------------------------------------------------------------------------------------------------------------------
void Debugger::DrawMenu()
{
	if (!ImGui::BeginMenu("Debug"))
	{
		return;
	}

	// Group the windows by the part of the console they belong to, in the order they were added
	std::vector<std::string> menuNames;
	for (const std::unique_ptr<DebuggerWindow>& window : _windows)
	{
		if (std::find(menuNames.begin(), menuNames.end(), window->GetMenuName()) == menuNames.end())
		{
			menuNames.push_back(window->GetMenuName());
		}
	}
	for (const std::string& menuName : menuNames)
	{
		if (ImGui::BeginMenu(menuName.c_str()))
		{
			for (const std::unique_ptr<DebuggerWindow>& window : _windows)
			{
				if ((window->GetMenuName() == menuName) && ImGui::MenuItem(window->GetName(), nullptr, window->isOpen))
				{
					if (window->isOpen)
					{
						window->isOpen = false;
					}
					else
					{
						window->Show();
					}
				}
			}
			ImGui::EndMenu();
		}
	}
	ImGui::Separator();
	if (ImGui::MenuItem("Use Standard Layout"))
	{
		_standardLayoutRequested = true;
	}
	if (ImGui::MenuItem("Load Layout...", "Ctrl+W"))
	{
		ChooseLayout(false);
	}
	if (ImGui::MenuItem("Save Layout..."))
	{
		ChooseLayout(true);
	}
	if (ImGui::MenuItem("Close All"))
	{
		for (const std::unique_ptr<DebuggerWindow>& window : _windows)
		{
			window->isOpen = false;
		}
	}
	ImGui::EndMenu();
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::ChooseLayout(bool save)
{
	ChooseFile(save, {{"Layouts", "ini"}}, "", [this, save](const std::string& chosenPath)
	{
		std::string path = save? AddExtension(chosenPath, ".ini"): chosenPath;
		if (!(save? SaveLayout(path): LoadLayout(path)))
		{
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, save? "Could not save the layout": "This isn't a layout", path.c_str(), _window);
		}
	});
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::DrawWindows()
{
	UpdateDevices();

	// Use any files which have been chosen since the last frame
	std::vector<std::unique_ptr<FileRequest>> chosenFiles;
	{
		std::unique_lock<std::mutex> lock(_fileMutex);
		chosenFiles.swap(_chosenFiles);
	}
	for (const std::unique_ptr<FileRequest>& request : chosenFiles)
	{
		if (!request->path.empty())
		{
			request->chosen(request->path);
		}
		else
		{
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Could not show the file window", request->errorMessage.c_str(), _window);
		}
	}

	// The picture is drawn in the middle, wherever there are no windows
	_dockSpaceID = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
	if (_standardLayoutRequested)
	{
		ShowStandardLayout();
		_standardLayoutRequested = false;
	}
	for (size_t i = 0; i < _windows.size(); ++i)
	{
		_windows[i]->DrawWindow();
	}
	if (!_frontTitles.empty() && (--_frontTitlesDelay < 0))
	{
		ImGui::SetWindowFocus(_frontTitles.front().c_str());
		_frontTitles.erase(_frontTitles.begin());
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::ShowStandardLayout()
{
	for (const std::unique_ptr<DebuggerWindow>& window : _windows)
	{
		window->isOpen = false;
	}
	ImGui::DockBuilderRemoveNode(_dockSpaceID);
	ImGui::DockBuilderAddNode(_dockSpaceID, ImGuiDockNodeFlags_DockSpace | ImGuiDockNodeFlags_PassthruCentralNode);
	ImGui::DockBuilderSetNodeSize(_dockSpaceID, ImGui::GetMainViewport()->WorkSize);
	ImGuiID centre = _dockSpaceID;
	ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.42f, nullptr, &centre);
	ImGuiID bottomLeft = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.4f, nullptr, &left);
	ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.45f, nullptr, &centre);

	// The first in each place is the one in front
	const std::vector<std::pair<ImGuiID, std::vector<std::string>>> places = {
		{left, {"Main 68000 - Disassembly", "Z80 - Disassembly"}},
		{bottomLeft, {"Main 68000 - Registers", "Main 68000 - Breakpoints", "Main 68000 - Watchpoints", "Main 68000 - Call Stack", "Z80 - Registers"}},
		{bottom, {"Memory - RAM", "VDP - Palette", "VDP - Patterns", "VDP - Planes", "VDP - Sprites", "VDP - Registers"}}};
	for (const auto& place : places)
	{
		for (const std::string& title : place.second)
		{
			DebuggerWindow* window = FindWindow(title);
			if (window != nullptr)
			{
				window->isOpen = true;
				ImGui::DockBuilderDockWindow(title.c_str(), place.first);
			}
		}
	}
	ImGui::DockBuilderFinish(_dockSpaceID);

	// Showing the first window in each place again puts it in front. That has to wait until the tabs exist, and the last one is where
	// the keyboard is used.
	for (std::vector<std::pair<ImGuiID, std::vector<std::string>>>::const_reverse_iterator i = places.rbegin(); i != places.rend(); ++i)
	{
		_frontTitles.push_back(i->second.front());
	}
	_frontTitlesDelay = 2;
}

//----------------------------------------------------------------------------------------------------------------------
bool Debugger::HandleKeyDown(const SDL_KeyboardEvent& key)
{
	for (const std::unique_ptr<DebuggerWindow>& window : _windows)
	{
		if (window->isFocused && window->HandleKeyDown(key))
		{
			return true;
		}
	}
	return false;
}

//----------------------------------------------------------------------------------------------------------------------
bool Debugger::UsesKeyboard() const
{
	return std::any_of(_windows.begin(), _windows.end(), [](const std::unique_ptr<DebuggerWindow>& window) { return window->isFocused && window->UsesKeyboard(); });
}

//----------------------------------------------------------------------------------------------------------------------
// Functions for windows
//----------------------------------------------------------------------------------------------------------------------
static void ShowAddress(DebuggerWindow* window, unsigned int address)
{
	AddressWindow* addressWindow = dynamic_cast<AddressWindow*>(window);
	if (addressWindow != nullptr)
	{
		addressWindow->Show();
		addressWindow->ShowAddress(address);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::ShowDisassembly(const std::string& processorName, unsigned int address)
{
	::ShowAddress(FindWindow(processorName + " - Disassembly"), address);
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::ShowProcessorMemory(const std::string& processorName, unsigned int address)
{
	::ShowAddress(FindWindow("Memory - Everything the " + processorName + " can see"), address);
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::ShowVideoMemory(unsigned int address)
{
	::ShowAddress(FindWindow("Memory - VDP - VRAM"), address);
}

//----------------------------------------------------------------------------------------------------------------------
void SDLCALL Debugger::FileChosen(void* requestPointer, const char* const* files, int)
{
	// This may be called from another thread
	std::unique_ptr<FileRequest> request((FileRequest*)requestPointer);
	if ((files == nullptr) || (*files != nullptr))
	{
		request->path = (files != nullptr)? *files: "";
		request->errorMessage = (files != nullptr)? "": SDL_GetError();
		Debugger* debugger = request->debugger;
		std::unique_lock<std::mutex> lock(debugger->_fileMutex);
		debugger->_chosenFiles.push_back(std::move(request));
	}
}

//----------------------------------------------------------------------------------------------------------------------
std::string Debugger::AddExtension(const std::string& path, const char* extension)
{
	return (path.find('.', path.find_last_of('/') + 1) == std::string::npos)? (path + extension): path;
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::ChooseFolder(const std::string& currentPath, const std::function<void(const std::string&)>& chosen)
{
	FileRequest* request = new FileRequest();
	request->debugger = this;
	request->chosen = chosen;
	SDL_ShowOpenFolderDialog(FileChosen, request, _window, currentPath.empty()? nullptr: currentPath.c_str(), false);
}

//----------------------------------------------------------------------------------------------------------------------
void Debugger::ChooseFile(bool save, const std::vector<FileFilter>& filters, const std::string& currentPath, const std::function<void(const std::string&)>& chosen)
{
	FileRequest* request = new FileRequest();
	request->debugger = this;
	request->chosen = chosen;
	for (const FileFilter& filter : filters)
	{
		request->filters.push_back({filter.name, filter.pattern});
	}
	const char* path = currentPath.empty()? nullptr: currentPath.c_str();
	if (save)
	{
		SDL_ShowSaveFileDialog(FileChosen, request, _window, request->filters.data(), (int)request->filters.size(), path);
	}
	else
	{
		SDL_ShowOpenFileDialog(FileChosen, request, _window, request->filters.data(), (int)request->filters.size(), path, false);
	}
}
