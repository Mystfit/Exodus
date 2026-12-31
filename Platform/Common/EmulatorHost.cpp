#include "EmulatorHost.h"
#include "../../Extensions/MDExtensions/MegaDriveROMModule.h"
#include "../../Exodus/DeviceInfo.h"
#include "../../Exodus/SystemInfo.h"
#include "DataConversion/DataConversion.pkg"
#include "HierarchicalStorage/HierarchicalStorage.pkg"
#include "Stream/Stream.pkg"
#include "WindowsSupport/WindowsSupport.pkg"
#include <dlfcn.h>
#include <algorithm>
#include <set>

// Views belong to the existing user interface, so any requests to open one are ignored
class NullViewManager :public IViewManager
{
public:
	virtual unsigned int GetIViewManagerVersion() const { return ThisIViewManagerVersion(); }
	virtual bool OpenView(IViewPresenter&, bool) { return true; }
	virtual bool OpenView(IViewPresenter&, IHierarchicalStorageNode&, bool) { return true; }
	virtual void CloseView(IViewPresenter&, bool) { }
	virtual void ShowView(IViewPresenter&) { }
	virtual void HideView(IViewPresenter&) { }
	virtual void ActivateView(IViewPresenter&) { }
	virtual bool WaitUntilViewOpened(IViewPresenter&) { return true; }
	virtual void WaitUntilViewClosed(IViewPresenter&) { }
};

static const char* const ButtonNames[(size_t)EmulatorHost::Button::Count] = {"Up", "Down", "Left", "Right", "A", "B", "C", "Start", "X", "Y", "Z", "Mode"};
static const wchar_t* const CartridgePortName = L"Cartridge Port";
static const unsigned int MaximumROMSize = 0x400000;

//----------------------------------------------------------------------------------------------------------------------
// Constructors
//----------------------------------------------------------------------------------------------------------------------
EmulatorHost::EmulatorHost(const Configuration& configuration)
:_configuration(configuration)
{ }

//----------------------------------------------------------------------------------------------------------------------
// Setup
//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::Fail(const std::string& message)
{
	_errorMessage = message;
	return false;
}

//----------------------------------------------------------------------------------------------------------------------
const std::string& EmulatorHost::GetErrorMessage() const
{
	return _errorMessage;
}

//----------------------------------------------------------------------------------------------------------------------
void* EmulatorHost::LoadPlugin(const std::string& name) const
{
	// Plugins contain unrelated types with the same names, so their symbols must be kept separate
	void* plugin = dlopen((_configuration.pluginDirectory + "/" + name + ".so").c_str(), RTLD_LAZY | RTLD_LOCAL);
	if (plugin == nullptr)
	{
		_errorMessage = dlerror();
		return nullptr;
	}
	unsigned int (*getInterfaceVersion)() = (unsigned int (*)())dlsym(plugin, "GetInterfaceVersion");
	if ((getInterfaceVersion == nullptr) || (getInterfaceVersion() != EXODUS_INTERFACEVERSION))
	{
		_errorMessage = "The plugin " + name + " is from a different version of Exodus";
		dlclose(plugin);
		return nullptr;
	}
	return plugin;
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::LoadDevicePlugin(const std::string& name)
{
	void* plugin = LoadPlugin(name);
	if (plugin == nullptr)
	{
		return false;
	}
	bool (*getDeviceEntry)(unsigned int, IDeviceInfo&) = (bool (*)(unsigned int, IDeviceInfo&))dlsym(plugin, "GetDeviceEntry");
	DeviceInfo info;
	for (unsigned int i = 0; (getDeviceEntry != nullptr) && getDeviceEntry(i, info); ++i)
	{
		if (!_system->RegisterDevice(info, (AssemblyHandle)plugin))
		{
			return Fail("A device in the plugin " + name + " could not be registered");
		}
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::Start()
{
	// Create the folder for backup RAM, as the system doesn't
	if (_configuration.enableBackupRAMFiles && !CreateDirectory(GetGlobalPreferencePathPersistentState(), true))
	{
		return Fail("Could not create a folder in " + _configuration.dataDirectory);
	}

	// Create the system
	void* systemPlugin = LoadPlugin("System");
	if (systemPlugin == nullptr)
	{
		return false;
	}
	bool (*getSystemEntry)(unsigned int, ISystemInfo&) = (bool (*)(unsigned int, ISystemInfo&))dlsym(systemPlugin, "GetSystemEntry");
	SystemInfo systemInfo;
	if ((getSystemEntry == nullptr) || !getSystemEntry(0, systemInfo))
	{
		return Fail("The System plugin doesn't contain a system");
	}
	_system = systemInfo.GetAllocator()(*this);
	_system->SetThrottlingState(_configuration.enableThrottling);
	_system->SetRunWhenProgramModuleLoadedState(false);
	_system->SetEnablePersistentState(_configuration.enableBackupRAMFiles);

	// Load each device, and connect them to form the console
	for (const char* name : {"315-5313", "M68000", "MD1600IO", "Memory", "SN76489", "YM2612", "Z80"})
	{
		if (!LoadDevicePlugin(name))
		{
			return false;
		}
	}
	if (!LoadModule(_configuration.moduleDirectory + "/Sega Mega Drive 1600.xml", L"", _consoleModuleID))
	{
		return false;
	}
	std::list<IDevice*> devices = _system->GetLoadedDevices();
	for (IDevice* device : devices)
	{
		if (_vdp == nullptr)
		{
			_vdp = dynamic_cast<IS315_5313*>(device);
		}
	}
	return (_vdp != nullptr) || Fail("The console doesn't have a VDP");
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::Shutdown()
{
	if (_system == nullptr)
	{
		return;
	}
	_system->StopSystem();
	_vdp = nullptr;
	_consoleModuleID = 0;
	_romModuleID = 0;
	_romName.clear();
	for (ControllerPort& port : _ports)
	{
		port = ControllerPort();
	}
	_system->UnloadAllModules();
}

//----------------------------------------------------------------------------------------------------------------------
// Module functions
//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::LoadModule(const std::string& path, const std::wstring& portName, unsigned int& moduleID)
{
	// Connect the module to the specified port, if there is one
	std::wstring pathUTF16 = UTF8ToUTF16(path);
	ISystemGUIInterface::ConnectorMappingList connections;
	if (!portName.empty())
	{
		std::wstring systemClassName;
		ISystemGUIInterface::ConnectorImportList imports;
		ISystemGUIInterface::ConnectorExportList exports;
		if (!_system->ReadModuleConnectorInfo(pathUTF16, systemClassName, imports, exports) || (imports.size() != 1))
		{
			return Fail("Could not read " + path);
		}
		std::list<unsigned int> connectorIDs = _system->GetConnectorIDs();
		for (unsigned int connectorID : connectorIDs)
		{
			ConnectorInfo info;
			if (_system->GetConnectorInfo(connectorID, info) && !info.GetIsConnectorUsed() && (info.GetExportingModuleConnectorInstanceName().Get() == portName))
			{
				ISystemGUIInterface::ConnectorMapping mapping;
				mapping.connectorID = connectorID;
				mapping.importingModuleConnectorInstanceName = imports.front().instanceName;
				connections.push_back(mapping);
			}
		}
		if (connections.empty())
		{
			return Fail(UTF16ToUTF8(portName) + " is already in use");
		}
	}

	// Load the module, and find out which ID it was given
	std::list<unsigned int> previousModuleIDs = _system->GetLoadedModuleIDs();
	if (!_system->LoadModule(pathUTF16, connections))
	{
		std::vector<std::string> log = GetLogMessages();
		return Fail("Could not load " + path + (log.empty()? "": (". " + log.back())));
	}
	std::set<unsigned int> previousModuleIDSet(previousModuleIDs.begin(), previousModuleIDs.end());
	std::list<unsigned int> moduleIDs = _system->GetLoadedModuleIDs();
	for (unsigned int id : moduleIDs)
	{
		if (previousModuleIDSet.count(id) == 0)
		{
			moduleID = id;
		}
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::GetConsoleSetting(const std::wstring& name, unsigned int& settingID, ModuleSettingInfo& info) const
{
	std::list<unsigned int> settingIDs = _system->GetModuleSettingIDs(_consoleModuleID);
	for (unsigned int id : settingIDs)
	{
		if (_system->GetModuleSettingInfo(_consoleModuleID, id, info) && (info.GetName().Get() == name))
		{
			settingID = id;
			return true;
		}
	}
	return false;
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::SelectConsoleSettingOption(const std::wstring& name, const std::wstring& optionName)
{
	unsigned int settingID;
	ModuleSettingInfo info;
	if (GetConsoleSetting(name, settingID, info))
	{
		for (unsigned int i = 0; i < info.GetOptionCount(); ++i)
		{
			ModuleSettingOptionInfo option;
			if (_system->GetModuleSettingOptionInfo(_consoleModuleID, settingID, i, option) && (option.GetName().Get() == optionName))
			{
				return _system->SetModuleSettingActiveOptionIndex(_consoleModuleID, settingID, i);
			}
		}
	}
	return false;
}

//----------------------------------------------------------------------------------------------------------------------
// ROM functions
//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::LoadROM(const std::string& path)
{
	// Check the ROM before replacing the current one
	std::wstring pathUTF16 = UTF8ToUTF16(path);
	std::wstring name = PathGetFileName(pathUTF16);
	MegaDriveROMModule::Header header;
	{
		Stream::File file;
		if (!file.Open(pathUTF16, Stream::File::OpenMode::ReadOnly, Stream::File::CreateMode::Open))
		{
			return Fail("Could not open " + path);
		}
		if (file.Size() > MaximumROMSize)
		{
			return Fail(UTF16ToUTF8(name) + " is larger than 4MB, which isn't supported");
		}
		if (!MegaDriveROMModule::ReadHeader(file, header))
		{
			return Fail(UTF16ToUTF8(name) + " isn't a Mega Drive ROM");
		}
	}

	// Write a module definition for the ROM
	HierarchicalStorageTree tree;
	MegaDriveROMModule::Build(pathUTF16, name, header, tree.GetRootNode());
	std::wstring moduleDirectory = UTF8ToUTF16(_configuration.dataDirectory + "/AutoGenerated");
	std::wstring modulePath = PathCombinePaths(moduleDirectory, name + L".xml");
	{
		Stream::File file(Stream::IStream::TextEncoding::UTF8);
		if (!CreateDirectory(moduleDirectory, true) || !file.Open(modulePath, Stream::File::OpenMode::WriteOnly, Stream::File::CreateMode::Create))
		{
			return Fail("Could not create " + UTF16ToUTF8(modulePath));
		}
		file.InsertByteOrderMark();
		if (!tree.SaveTree(file))
		{
			return Fail("Could not write to " + UTF16ToUTF8(modulePath));
		}
	}

	// Load the module. A ROM only selects a region if it needs a specific one, so return to the default first.
	UnloadROM();
	SelectConsoleSettingOption(L"Region", L"U");
	if (!LoadModule(UTF16ToUTF8(modulePath), CartridgePortName, _romModuleID))
	{
		return false;
	}
	_romPath = path;
	_romName = UTF16ToUTF8(name);
	_romRegion = GetActiveRegion();
	SetRegion(_region);

	_system->Initialize();
	_resendButtons = true;
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::UnloadROM()
{
	if (_romModuleID != 0)
	{
		_system->StopSystem();
		_system->UnloadModule(_romModuleID);
		_romModuleID = 0;
		_romName.clear();
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::IsROMLoaded() const
{
	return (_romModuleID != 0);
}

//----------------------------------------------------------------------------------------------------------------------
const std::string& EmulatorHost::GetROMName() const
{
	return _romName;
}

//----------------------------------------------------------------------------------------------------------------------
// Region functions
//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::SetRegion(const std::string& region)
{
	_region = region;
	if (IsROMLoaded())
	{
		SelectConsoleSettingOption(L"Region", UTF8ToUTF16(region.empty()? _romRegion: region));
		_resendButtons = true;
	}
}

//----------------------------------------------------------------------------------------------------------------------
std::string EmulatorHost::GetActiveRegion() const
{
	unsigned int settingID;
	unsigned int optionIndex;
	ModuleSettingInfo info;
	ModuleSettingOptionInfo option;
	if (!GetConsoleSetting(L"Region", settingID, info) || !_system->GetModuleSettingActiveOptionIndex(_consoleModuleID, settingID, optionIndex)
	|| !_system->GetModuleSettingOptionInfo(_consoleModuleID, settingID, optionIndex, option))
	{
		return "";
	}
	return UTF16ToUTF8(option.GetName());
}

//----------------------------------------------------------------------------------------------------------------------
// Execution functions
//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::Run()
{
	_system->RunSystem();
	_resendButtons = true;
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::Stop()
{
	_system->StopSystem();
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::IsRunning() const
{
	return _system->SystemRunning();
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::SoftReset()
{
	unsigned int settingID;
	ModuleSettingInfo info;
	if (GetConsoleSetting(L"Soft Reset", settingID, info))
	{
		_system->SetModuleSettingActiveOptionIndex(_consoleModuleID, settingID, info.GetToggleSettingOnOptionIndex());
		_resendButtons = true;
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::HardReset()
{
	// Initializing the system would also replace the backup RAM with the contents of its file, which is only updated when a ROM is
	// unloaded. Load the ROM again instead, so that anything the game has saved is kept.
	if (IsROMLoaded())
	{
		bool running = IsRunning();
		if (!LoadROM(std::string(_romPath)))
		{
			return false;
		}
		if (running)
		{
			Run();
		}
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::SetThrottling(bool state)
{
	_system->SetThrottlingState(state);
}

//----------------------------------------------------------------------------------------------------------------------
// State functions
//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::SaveState(const std::string& path)
{
	std::wstring pathUTF16 = UTF8ToUTF16(path);
	bool result = CreateDirectory(PathGetDirectory(pathUTF16), true) && _system->SaveState(pathUTF16, ISystemGUIInterface::FileType::ZIP, false);
	_resendButtons = true;
	return result || Fail("Could not save the state to " + path);
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::LoadState(const std::string& path)
{
	// The state includes which buttons were pressed, so replace them with the current ones
	bool result = _system->LoadState(UTF8ToUTF16(path), ISystemGUIInterface::FileType::ZIP, false);
	_resendButtons = true;
	return result || Fail("Could not load the state from " + path);
}

//----------------------------------------------------------------------------------------------------------------------
// Controller functions
//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::SetControllerType(unsigned int portNo, ControllerType type)
{
	ControllerPort& port = _ports[portNo];
	if (port.type == type)
	{
		return true;
	}
	bool running = IsRunning();
	_system->StopSystem();
	if (port.moduleID != 0)
	{
		_system->UnloadModule(port.moduleID);
		port.moduleID = 0;
	}
	port.type = ControllerType::None;

	bool result = true;
	if (type != ControllerType::None)
	{
		std::string fileName = (type == ControllerType::ThreeButton)? "Sega Mega Drive 3 Button Controller.xml": "Sega Mega Drive 6 Button Controller.xml";
		result = LoadModule(_configuration.moduleDirectory + "/" + fileName, L"Control Port " + std::to_wstring(portNo + 1), port.moduleID);
	}
	if (result && (type != ControllerType::None))
	{
		port.type = type;

		// Connect each button to its own joystick button, so that every button on every controller is separate. The host decides
		// which keys and joysticks to use.
		std::list<IDevice*> devices = _system->GetInputDeviceList();
		for (IDevice* device : devices)
		{
			if (device->GetDeviceModuleID() != port.moduleID)
			{
				continue;
			}
			for (unsigned int i = 0; i < (unsigned int)Button::Count; ++i)
			{
				ISystemDeviceInterface::KeyCode systemKeyCode;
				unsigned int deviceKeyCode = device->GetKeyCodeID(UTF8ToUTF16(ButtonNames[i]));
				if ((deviceKeyCode != 0) && _system->TranslateJoystickButton(portNo, i, systemKeyCode))
				{
					_system->SetDeviceKeyCodeMapping(device, deviceKeyCode, systemKeyCode);
				}
			}
		}
	}
	if (running)
	{
		_system->RunSystem();
	}
	_resendButtons = true;
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::SetButtonState(unsigned int port, Button button, bool pressed)
{
	_ports[port].pressed[(size_t)button] = pressed;
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::SendButtonChanges()
{
	// The system ignores input while it's stopped
	if (!IsRunning())
	{
		return;
	}
	for (unsigned int portNo = 0; portNo < ControllerPortCount; ++portNo)
	{
		ControllerPort& port = _ports[portNo];
		for (unsigned int i = 0; i < (unsigned int)Button::Count; ++i)
		{
			ISystemDeviceInterface::KeyCode keyCode;
			if ((!_resendButtons && (port.pressed[i] == port.sent[i])) || !_system->TranslateJoystickButton(portNo, i, keyCode))
			{
				continue;
			}
			port.sent[i] = port.pressed[i];
			if (port.pressed[i])
			{
				_system->HandleInputKeyDown(keyCode);
			}
			else
			{
				_system->HandleInputKeyUp(keyCode);
			}
		}
	}
	_resendButtons = false;
}

//----------------------------------------------------------------------------------------------------------------------
const char* EmulatorHost::GetButtonName(Button button)
{
	return ButtonNames[(size_t)button];
}

//----------------------------------------------------------------------------------------------------------------------
// Access to the emulated system
//----------------------------------------------------------------------------------------------------------------------
ISystemGUIInterface& EmulatorHost::GetSystem() const
{
	return *_system;
}

//----------------------------------------------------------------------------------------------------------------------
IS315_5313& EmulatorHost::GetVDP() const
{
	return *_vdp;
}

//----------------------------------------------------------------------------------------------------------------------
std::vector<std::string> EmulatorHost::GetLogMessages() const
{
	std::vector<std::string> messages;
	if (_system != nullptr)
	{
		std::vector<ISystemGUIInterface::SystemLogEntry> log = _system->GetEventLog();
		for (const ISystemGUIInterface::SystemLogEntry& entry : log)
		{
			messages.push_back(UTF16ToUTF8(entry.text));
		}

		// The system gives these with the newest first
		std::reverse(messages.begin(), messages.end());
	}
	return messages;
}

//----------------------------------------------------------------------------------------------------------------------
// IGUIExtensionInterface functions
//----------------------------------------------------------------------------------------------------------------------
unsigned int EmulatorHost::GetIGUIExtensionInterfaceVersion() const { return ThisIGUIExtensionInterfaceVersion(); }
void* EmulatorHost::GetMainWindowHandle() const { return nullptr; }
IViewManager& EmulatorHost::GetViewManager() const
{
	static NullViewManager viewManager;
	return viewManager;
}

// Only extensions use these, and none are loaded
bool EmulatorHost::CanModuleBeLoaded(const Marshal::In<std::wstring>&) const { return false; }
bool EmulatorHost::LoadModuleFromFile(const Marshal::In<std::wstring>&) { return false; }
void EmulatorHost::UnloadModule(unsigned int) { }
void EmulatorHost::UnloadAllModules() { }
bool EmulatorHost::LoadAssembly(const Marshal::In<std::wstring>&) { return false; }
bool EmulatorHost::GetGlobalPreference(const Marshal::In<std::wstring>&, IHierarchicalStorageNode&) const { return false; }
void EmulatorHost::SetGlobalPreference(const Marshal::In<std::wstring>&, const IHierarchicalStorageNode&) { }
void EmulatorHost::ClearGlobalPreference(const Marshal::In<std::wstring>&) { }
bool EmulatorHost::SelectExistingFile(const Marshal::In<std::wstring>&, const Marshal::In<std::wstring>&, const Marshal::In<std::wstring>&, const Marshal::In<std::wstring>&, bool, const Marshal::Out<std::wstring>&) const { return false; }
bool EmulatorHost::SelectNewFile(const Marshal::In<std::wstring>&, const Marshal::In<std::wstring>&, const Marshal::In<std::wstring>&, const Marshal::In<std::wstring>&, const Marshal::Out<std::wstring>&) const { return false; }

Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathModules() const { return UTF8ToUTF16(_configuration.moduleDirectory); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathSavestates() const { return UTF8ToUTF16(_configuration.dataDirectory + "/States"); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathPersistentState() const { return UTF8ToUTF16(_configuration.dataDirectory + "/PersistentState"); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathWorkspaces() const { return UTF8ToUTF16(_configuration.dataDirectory); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathCaptures() const { return UTF8ToUTF16(_configuration.dataDirectory + "/Captures"); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathAssemblies() const { return UTF8ToUTF16(_configuration.pluginDirectory); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferenceInitialSystem() const { return std::wstring(); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferenceInitialWorkspace() const { return std::wstring(); }
bool EmulatorHost::GetGlobalPreferenceEnableThrottling() const { return _configuration.enableThrottling; }
bool EmulatorHost::GetGlobalPreferenceRunWhenProgramModuleLoaded() const { return false; }
bool EmulatorHost::GetGlobalPreferenceEnablePersistentState() const { return _configuration.enableBackupRAMFiles; }
bool EmulatorHost::GetGlobalPreferenceLoadWorkspaceWithDebugState() const { return false; }
bool EmulatorHost::GetGlobalPreferenceShowDebugConsole() const { return false; }

//----------------------------------------------------------------------------------------------------------------------
Marshal::Ret<std::vector<std::wstring>> EmulatorHost::PathSplitElements(const Marshal::In<std::wstring>& path) const
{
	return std::vector<std::wstring>(1, path.Get());
}

//----------------------------------------------------------------------------------------------------------------------
Stream::IStream* EmulatorHost::OpenExistingFileForRead(const Marshal::In<std::wstring>& path) const
{
	Stream::File* file = new Stream::File();
	if (!file->Open(path, Stream::File::OpenMode::ReadOnly, Stream::File::CreateMode::Open))
	{
		delete file;
		return nullptr;
	}
	return file;
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::DeleteFileStream(Stream::IStream* stream) const
{
	delete stream;
}

//----------------------------------------------------------------------------------------------------------------------
IAudioOutput* EmulatorHost::CreateAudioOutput(unsigned int channelCount, unsigned int samplesPerSec)
{
	return _configuration.createAudioOutput? _configuration.createAudioOutput(channelCount, samplesPerSec): nullptr;
}
