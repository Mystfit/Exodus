#include "EmulatorHost.h"
#include "../../Extensions/MDExtensions/MegaDriveROMModule.h"
#include "../../Exodus/DeviceInfo.h"
#include "../../Exodus/SystemInfo.h"
#include "DataConversion/DataConversion.pkg"
#include "HierarchicalStorage/HierarchicalStorage.pkg"
#include "Stream/Stream.pkg"
#include "WindowsSupport/WindowsSupport.pkg"
#include "ZIP/ZIP.pkg"
#include <dlfcn.h>
#include <algorithm>
#include <memory>
#include <set>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wctype.h>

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
static const wchar_t* const BootROMName = L"Boot ROM";
static const wchar_t* const BootROMSettingName = L"TMSS";
static const wchar_t* const BootROMOptionNames[] = {L"None", L"Boot ROM without VDP Lockout", L"Boot ROM with VDP Lockout"};
static const wchar_t* const ROMExtensions[] = {L"bin", L"gen", L"md"};
static const wchar_t ArchivePathSeparator = L'|';
static const unsigned int MaximumROMSize = 0x400000;

// States which don't use a file are given to the system with this name
static const char* const MemoryStatePath = "/Memory/State";

// Every ZIP archive starts with this
static const unsigned char ArchiveSignature[4] = {'P', 'K', 3, 4};

// This only exists so that RunFrame always returns, in nanoseconds. The longest possible frame is 512 lines, or about 33ms, with the
// 240 line mode on an NTSC console.
static const double MaximumRunFrameTime = 100000000.0;

//----------------------------------------------------------------------------------------------------------------------
// Constructors
//----------------------------------------------------------------------------------------------------------------------
EmulatorHost::EmulatorHost(const Configuration& configuration)
:_configuration(configuration)
{ }

//----------------------------------------------------------------------------------------------------------------------
EmulatorHost::~EmulatorHost()
{
	Shutdown();
	if (_system != nullptr)
	{
		_deleteSystem(_system);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Setup
//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::AddFile(const std::string& path, std::vector<unsigned char> data)
{
	_files[UTF8ToUTF16(path)] = std::move(data);
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::Fail(const std::string& message) const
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
bool EmulatorHost::LoadPlugin(const std::string& name, Plugin& plugin) const
{
	if (_configuration.findPlugin)
	{
		if (!_configuration.findPlugin(name, plugin))
		{
			return Fail("There's no plugin called " + name);
		}
	}
	else
	{
		// Plugins contain unrelated types with the same names, so their symbols must be kept separate
		plugin.handle = dlopen((_configuration.pluginDirectory + "/" + name + ".so").c_str(), RTLD_LAZY | RTLD_LOCAL);
		if (plugin.handle == nullptr)
		{
			return Fail(dlerror());
		}
		plugin.getInterfaceVersion = (unsigned int (*)())dlsym(plugin.handle, "GetInterfaceVersion");
		plugin.getDeviceEntry = (bool (*)(unsigned int, IDeviceInfo&))dlsym(plugin.handle, "GetDeviceEntry");
		plugin.getSystemEntry = (bool (*)(unsigned int, ISystemInfo&))dlsym(plugin.handle, "GetSystemEntry");
	}
	if ((plugin.getInterfaceVersion == nullptr) || (plugin.getInterfaceVersion() != EXODUS_INTERFACEVERSION))
	{
		if (plugin.handle != nullptr)
		{
			dlclose(plugin.handle);
		}
		return Fail("The plugin " + name + " is from a different version of Exodus");
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::LoadDevicePlugin(const std::string& name)
{
	Plugin plugin;
	if (!LoadPlugin(name, plugin))
	{
		return false;
	}
	DeviceInfo info;
	for (unsigned int i = 0; (plugin.getDeviceEntry != nullptr) && plugin.getDeviceEntry(i, info); ++i)
	{
		if (!_system->RegisterDevice(info, (AssemblyHandle)plugin.handle))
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
	std::wstring backupRAMDirectory = GetGlobalPreferencePathPersistentState();
	if (_configuration.enableBackupRAMFiles && !CreateDirectory(backupRAMDirectory, true))
	{
		return Fail("Could not create the folder " + UTF16ToUTF8(backupRAMDirectory));
	}

	// Create the system
	Plugin systemPlugin;
	if (!LoadPlugin("System", systemPlugin))
	{
		return false;
	}
	SystemInfo systemInfo;
	if ((systemPlugin.getSystemEntry == nullptr) || !systemPlugin.getSystemEntry(0, systemInfo))
	{
		return Fail("The System plugin doesn't contain a system");
	}
	_system = systemInfo.GetAllocator()(*this);
	_deleteSystem = systemInfo.GetDestructor();
	_system->SetThrottlingState(_configuration.enableThrottling);

	// RunFrame needs this. SendButtonChanges doesn't send anything while the system is stopped, so a paused game still ignores input.
	_system->SetAcceptInputWhenStoppedState(true);
	_system->SetRunWhenProgramModuleLoadedState(false);
	_system->SetEnablePersistentState(_configuration.enableBackupRAMFiles);
	if (!_configuration.captureDirectory.empty() || !_configuration.dataDirectory.empty())
	{
		std::wstring captureDirectory = GetGlobalPreferencePathCaptures();
		CreateDirectory(captureDirectory, true);
		_system->SetCapturePath(captureDirectory);
	}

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
	ApplyBootROMMode();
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
	std::vector<std::wstring> pathElements = PathSplitElements(pathUTF16);
	std::wstring name = PathGetFileName(pathElements.back());
	MegaDriveROMModule::Header header;
	{
		std::unique_ptr<Stream::IStream> file(OpenExistingFileForRead(pathUTF16));
		if (file == nullptr)
		{
			return Fail("Could not open " + path);
		}
		if (file->Size() > MaximumROMSize)
		{
			return Fail(UTF16ToUTF8(name) + " is larger than 4MB, which isn't supported");
		}
		if (!MegaDriveROMModule::ReadHeader(*file, header))
		{
			return Fail(UTF16ToUTF8(name) + " isn't a Mega Drive ROM");
		}
	}

	// Create a module definition for the ROM
	HierarchicalStorageTree tree;
	MegaDriveROMModule::Build(pathUTF16, name, header, tree.GetRootNode());
	std::string modulePath = _configuration.dataDirectory + "/AutoGenerated/" + UTF16ToUTF8(name) + ".xml";
	Stream::Buffer module(Stream::IStream::TextEncoding::UTF8, 0);
	module.InsertByteOrderMark();
	if (!tree.SaveTree(module))
	{
		return Fail("Could not create the module for " + UTF16ToUTF8(name));
	}
	AddFile(modulePath, std::vector<unsigned char>(module.GetRawBuffer(), module.GetRawBuffer() + module.Size()));

	// Load the module. A ROM only selects a region if it needs a specific one, so return to the default first.
	UnloadROM();
	SelectConsoleSettingOption(L"Region", L"U");
	if (!LoadModule(modulePath, CartridgePortName, _romModuleID))
	{
		return false;
	}
	_romPath = path;
	_romName = UTF16ToUTF8(name);
	_romRegion = GetActiveRegion();
	SetRegion(_region);
	ApplyBootROMMode();

	_system->Initialize();
	_stoppedProcessors.clear();
	_resendButtons = true;
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::FindROMsInArchive(const std::string& archivePath, std::vector<std::string>& romPaths) const
{
	Stream::File file;
	ZIPArchive archive;
	if (!file.Open(UTF8ToUTF16(archivePath), Stream::File::OpenMode::ReadOnly, Stream::File::CreateMode::Open) || !archive.LoadFromStream(file))
	{
		return Fail("Could not read " + archivePath);
	}
	for (unsigned int i = 0; i < archive.GetFileEntryCount(); ++i)
	{
		std::wstring name = archive.GetFileEntry(i)->GetFileName();
		std::wstring extension = PathGetFileExtension(name);
		std::transform(extension.begin(), extension.end(), extension.begin(), towlower);
		if (std::find(std::begin(ROMExtensions), std::end(ROMExtensions), extension) != std::end(ROMExtensions))
		{
			romPaths.push_back(archivePath + UTF16ToUTF8(ArchivePathSeparator + name));
		}
	}
	return !romPaths.empty() || Fail("There are no Mega Drive ROMs in " + archivePath);
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::UnloadROM()
{
	if (_romModuleID != 0)
	{
		_runningInFrames = false;
		_system->StopSystem();
		_system->UnloadModule(_romModuleID);
		_romModuleID = 0;
		_romName.clear();
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::TurnOn()
{
	// The system does this before it loads a state, so load one with nothing in it
	HierarchicalStorageTree tree;
	tree.GetRootNode().SetName(L"State");
	Stream::Buffer state(Stream::IStream::TextEncoding::UTF8, 0);
	state.InsertByteOrderMark();
	bool result = tree.SaveTree(state);
	AddFile(MemoryStatePath, std::vector<unsigned char>(state.GetRawBuffer(), state.GetRawBuffer() + state.Size()));
	result = result && _system->LoadState(UTF8ToUTF16(MemoryStatePath), ISystemGUIInterface::FileType::XML, false);
	_files.erase(UTF8ToUTF16(MemoryStatePath));
	return result || Fail("Could not turn the console on");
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
// Boot ROM functions
//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::SetBootROM(const std::string& path)
{
	std::wstring pathUTF16 = UTF8ToUTF16(path);
	std::list<unsigned int> romIDs = _system->GetEmbeddedROMIDs();
	for (unsigned int romID : romIDs)
	{
		EmbeddedROMInfo info;
		if (!_system->GetEmbeddedROMInfo(romID, info) || (info.GetName().Get() != BootROMName))
		{
			continue;
		}

		// The system doesn't report whether it could read the file
		{
			Stream::File file;
			if (!file.Open(pathUTF16, Stream::File::OpenMode::ReadOnly, Stream::File::CreateMode::Open))
			{
				return Fail("Could not open " + path);
			}
			unsigned int maximumSize = info.GetROMRegionSize() * (info.GetROMEntryBitCount() / 8);
			if ((file.Size() == 0) || (file.Size() > maximumSize))
			{
				return Fail(path + " isn't a boot ROM. They're " + std::to_string(maximumSize / 1024) + "KB or smaller.");
			}
		}
		_bootROMLoaded = _system->SetEmbeddedROMPath(romID, pathUTF16);
		return _bootROMLoaded || Fail("Could not load " + path);
	}
	return Fail("This console doesn't have a boot ROM");
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::HasBootROM() const
{
	return _bootROMLoaded;
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::SetBootROMMode(BootROMMode mode)
{
	_bootROMMode = mode;
}

//----------------------------------------------------------------------------------------------------------------------
// The console uses its boot ROM by default, even if it's empty, and then nothing would run
void EmulatorHost::ApplyBootROMMode()
{
	SelectConsoleSettingOption(BootROMSettingName, BootROMOptionNames[(size_t)(_bootROMLoaded? _bootROMMode: BootROMMode::None)]);
}

//----------------------------------------------------------------------------------------------------------------------
// Execution functions
//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::Run()
{
	if (!IsRunning())
	{
		LeaveBreakpoints();
		StartSystem();
	}
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::Stop()
{
	// If the system has already stopped by itself, remember that, as it needs to move past whatever stopped it
	if (IsRunning())
	{
		_stopRequested = true;
		_runningInFrames = false;
		_system->StopSystem();
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::IsRunning() const
{
	if (_runningInFrames || _system->SystemRunning())
	{
		return true;
	}

	// If it stopped by itself, find out why now, as the breakpoint could be deleted before it runs again
	if (!_stopRequested)
	{
		_stoppedProcessors = FindStoppedProcessors();
		_stopRequested = true;
	}
	return false;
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
void EmulatorHost::SetBackupRAMFilesEnabled(bool state)
{
	_configuration.enableBackupRAMFiles = state;
	_system->SetEnablePersistentState(state && CreateDirectory(GetGlobalPreferencePathPersistentState(), true));
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::RunFrame()
{
	if (!IsROMLoaded())
	{
		return false;
	}

	// If this continues from Run or a step, that has already moved past any breakpoints
	if (_runningInFrames)
	{
		PrepareToRun(_steppingProcessor);
	}
	else
	{
		// If the last frame finished, nothing has stopped at a breakpoint. One could still be about to reach a breakpoint, so don't go
		// past it.
		Stop();
		if (!_finishedFrame)
		{
			LeaveBreakpoints();
		}
		PrepareToRun(nullptr);
	}
	_finishedFrame = false;
	QueueButtonChanges();

	// The VDP ends a timeslice at vsync, so this takes one or two of them. The system can already be there when this starts, so check
	// that this is a new picture.
	bool startedAtEnd = _vdp->GetImageDrawingBufferAtVSync();
	unsigned int startToken = _vdp->GetImageLastRenderedFrameToken();
	double totalTime = 0;
	while (totalTime < MaximumRunFrameTime)
	{
		double executedTime = 0;
		if (!_system->ExecuteSystemTimeslice(executedTime))
		{
			_stoppedProcessors = FindStoppedProcessors();
			_runningInFrames = false;
			return false;
		}
		totalTime += executedTime;
		if (_vdp->GetImageDrawingBufferAtVSync() && (!startedAtEnd || (_vdp->GetImageLastRenderedFrameToken() != startToken)))
		{
			_finishedFrame = true;
			return true;
		}
	}
	return false;
}

//----------------------------------------------------------------------------------------------------------------------
// Debugging functions
//----------------------------------------------------------------------------------------------------------------------
std::vector<IProcessor*> EmulatorHost::GetProcessors() const
{
	std::vector<IProcessor*> processors;
	std::list<IDevice*> devices = _system->GetLoadedDevices();
	for (IDevice* device : devices)
	{
		IProcessor* processor = dynamic_cast<IProcessor*>(device);
		if (processor != nullptr)
		{
			processors.push_back(processor);
		}
	}
	return processors;
}

//----------------------------------------------------------------------------------------------------------------------
static bool IsAtBreakpoint(IProcessor& processor)
{
	unsigned int address = processor.GetCurrentPC();
	std::list<IBreakpoint*> breakpoints = processor.GetBreakpointList();
	for (IBreakpoint* breakpoint : breakpoints)
	{
		if (breakpoint->GetEnabled() && breakpoint->GetBreakEvent() && breakpoint->PassesLocationCondition(address))
		{
			return true;
		}
	}
	return false;
}

//----------------------------------------------------------------------------------------------------------------------
static unsigned int GetWatchpointHitCount(IProcessor& processor)
{
	unsigned int hitCount = 0;
	std::list<IWatchpoint*> watchpoints = processor.GetWatchpointList();
	for (IWatchpoint* watchpoint : watchpoints)
	{
		hitCount += (watchpoint->GetEnabled() && watchpoint->GetBreakEvent())? watchpoint->GetHitCounter(): 0;
	}
	return hitCount;
}

//----------------------------------------------------------------------------------------------------------------------
// Finds the processors which would stop the system in the same place if it ran again
std::vector<IProcessor*> EmulatorHost::FindStoppedProcessors() const
{
	std::vector<IProcessor*> processors = GetProcessors();
	std::vector<IProcessor*> stoppedProcessors;
	for (IProcessor* processor : processors)
	{
		std::map<IProcessor*, unsigned int>::const_iterator hitCount = _watchpointHitCounts.find(processor);
		bool atWatchpoint = (hitCount != _watchpointHitCounts.end()) && (hitCount->second != GetWatchpointHitCount(*processor));
		if (IsAtBreakpoint(*processor) || atWatchpoint || (processor == _steppingProcessor))
		{
			stoppedProcessors.push_back(processor);
		}
	}

	// Other things can stop the system too, like exceptions, and there's no way to find out which processor it was
	return stoppedProcessors.empty()? processors: stoppedProcessors;
}

//----------------------------------------------------------------------------------------------------------------------
std::vector<IProcessor*> EmulatorHost::GetStoppedProcessors() const
{
	// Include any which have had a breakpoint added where they are since then
	std::vector<IProcessor*> processors = GetProcessors();
	std::vector<IProcessor*> stoppedProcessors;
	for (IProcessor* processor : processors)
	{
		if (IsAtBreakpoint(*processor) || (std::find(_stoppedProcessors.begin(), _stoppedProcessors.end(), processor) != _stoppedProcessors.end()))
		{
			stoppedProcessors.push_back(processor);
		}
	}
	return stoppedProcessors;
}

//----------------------------------------------------------------------------------------------------------------------
// Breakpoints stop the system before the instruction runs, and watchpoints before the one which used the memory. Executing that
// instruction by itself ignores them.
void EmulatorHost::LeaveBreakpoints(const IProcessor* ignoredProcessor)
{
	std::vector<IProcessor*> processors = GetStoppedProcessors();
	for (IProcessor* processor : processors)
	{
		if (processor != ignoredProcessor)
		{
			processor->GetDevice()->GetDeviceContext()->ExecuteDeviceStep();
		}
	}
	_stoppedProcessors.clear();
	_finishedFrame = false;
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::PrepareToRun(IProcessor* steppingProcessor)
{
	_steppingProcessor = steppingProcessor;
	_stoppedProcessors.clear();
	_watchpointHitCounts.clear();
	std::vector<IProcessor*> processors = GetProcessors();
	for (IProcessor* processor : processors)
	{
		_watchpointHitCounts[processor] = GetWatchpointHitCount(*processor);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::StartSystem(IProcessor* steppingProcessor)
{
	PrepareToRun(steppingProcessor);
	_finishedFrame = false;
	_resendButtons = true;
	if (_configuration.runInFrames)
	{
		_runningInFrames = true;
		return;
	}
	_stopRequested = false;
	_system->RunSystem();
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::StepInto(IProcessor& processor)
{
	Stop();
	LeaveBreakpoints(&processor);
	processor.GetDevice()->GetDeviceContext()->ExecuteDeviceStep();
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::StepOver(IProcessor& processor)
{
	Stop();
	OpcodeInfo opcodeInfo;
	processor.GetOpcodeInfo(processor.GetCurrentPC(), opcodeInfo);
	size_t callDepth = processor.GetCallStack().Get().size();
	StepInto(processor);

	// If that went into a subroutine or an interrupt, or back to the start of a loop, run until it finishes
	if (processor.GetCallStack().Get().size() > callDepth)
	{
		processor.BreakOnStepOutCurrentOpcode();
		StartSystem(&processor);
	}
	else if (opcodeInfo.GetIsValidOpcode() && opcodeInfo.GetOpcodeIsCountedLoop() && (processor.GetCurrentPC() != opcodeInfo.GetOpcodeCountedLoopEndLocation()))
	{
		processor.BreakOnTargetOpcodeTransient(opcodeInfo.GetOpcodeCountedLoopEndLocation());
		StartSystem(&processor);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::StepOut(IProcessor& processor)
{
	// The current instruction may be the one which returns, so start checking before leaving it
	Stop();
	std::vector<IProcessor*> stoppedProcessors = GetStoppedProcessors();
	LeaveBreakpoints(&processor);
	processor.BreakOnStepOutCurrentOpcode();
	if (std::find(stoppedProcessors.begin(), stoppedProcessors.end(), &processor) != stoppedProcessors.end())
	{
		processor.GetDevice()->GetDeviceContext()->ExecuteDeviceStep();
	}
	StartSystem(&processor);
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::RunTo(IProcessor& processor, unsigned int address)
{
	Stop();
	LeaveBreakpoints();
	if (processor.GetCurrentPC() == address)
	{
		StepInto(processor);
	}
	processor.BreakOnTargetOpcodeTransient(address);
	StartSystem(&processor);
}

//----------------------------------------------------------------------------------------------------------------------
// State functions
//----------------------------------------------------------------------------------------------------------------------
static ISystemGUIInterface::FileType GetStateFileType(const std::wstring& path)
{
	return (PathGetFileExtension(path) == L"xml")? ISystemGUIInterface::FileType::XML: ISystemGUIInterface::FileType::ZIP;
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::SaveState(const std::string& path, bool debuggerState)
{
	std::wstring pathUTF16 = UTF8ToUTF16(path);
	bool result = CreateDirectory(PathGetDirectory(pathUTF16), true) && _system->SaveState(pathUTF16, GetStateFileType(pathUTF16), debuggerState);
	_resendButtons = true;
	return result || Fail("Could not save the state to " + path);
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::LoadState(const std::string& path, bool debuggerState)
{
	// Loading the wrong type would report success without changing anything
	std::wstring pathUTF16 = UTF8ToUTF16(path);
	ISystemGUIInterface::FileType fileType = GetStateFileType(pathUTF16);
	ISystemGUIInterface::StateInfo info = _system->GetStateInfo(pathUTF16, fileType);
	if (info.valid && (info.debuggerState != debuggerState))
	{
		return Fail(path + (debuggerState? " isn't a debugger state": " is a debugger state"));
	}

	// The state includes which buttons were pressed, so replace them with the current ones
	bool result = _system->LoadState(pathUTF16, fileType, debuggerState);
	_resendButtons = true;
	if (result && !debuggerState && !IsRunning())
	{
		_stoppedProcessors.clear();
	}
	return result || Fail("Could not load the state from " + path);
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::SaveState(std::vector<unsigned char>& data)
{
	Stream::Buffer buffer(0);
	bool result = _system->SaveStateToStream(buffer, false);
	_resendButtons = true;
	data.assign(buffer.GetRawBuffer(), buffer.GetRawBuffer() + buffer.Size());
	return result || Fail("Could not save the state");
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::LoadState(const void* data, size_t size)
{
	// The libretro core used to save compressed states
	if ((size >= sizeof(ArchiveSignature)) && (memcmp(data, ArchiveSignature, sizeof(ArchiveSignature)) == 0))
	{
		AddFile(MemoryStatePath, std::vector<unsigned char>((const unsigned char*)data, (const unsigned char*)data + size));
		bool result = LoadState(MemoryStatePath);
		_files.erase(UTF8ToUTF16(MemoryStatePath));
		return result;
	}

	Stream::Buffer buffer((Stream::IStream::SizeType)size);
	if (size > 0) memcpy(buffer.GetRawBuffer(), data, size);
	bool result = _system->LoadStateFromStream(buffer, false);
	_resendButtons = true;
	if (result && !IsRunning())
	{
		_stoppedProcessors.clear();
	}
	return result || Fail("Could not load the state");
}

//----------------------------------------------------------------------------------------------------------------------
// Breakpoint files
//----------------------------------------------------------------------------------------------------------------------
// A processor's part of a debugger state contains these. It only changes the settings which are present, so with everything else
// removed, loading it leaves the other settings alone.
static const wchar_t* const BreakpointListNames[] = {L"BreakpointList", L"WatchpointList"};

bool EmulatorHost::SaveBreakpoints(const std::string& path) const
{
	HierarchicalStorageTree tree;
	tree.GetRootNode().SetName(L"Breakpoints");
	bool empty = true;
	std::vector<IProcessor*> processors = GetProcessors();
	for (IProcessor* processor : processors)
	{
		IHierarchicalStorageNode& node = tree.GetRootNode().CreateChild(L"Processor");
		node.CreateAttribute(L"Name", processor->GetDevice()->GetDeviceInstanceName().Get());
		processor->GetDevice()->SaveDebuggerState(node);
		std::list<IHierarchicalStorageNode*> children = node.GetChildList();
		for (IHierarchicalStorageNode* child : children)
		{
			if (std::find(std::begin(BreakpointListNames), std::end(BreakpointListNames), child->GetName().Get()) == std::end(BreakpointListNames))
			{
				node.DeleteChild(*child);
			}
			else
			{
				empty &= child->GetChildList().Get().empty();
			}
		}
	}
	if (empty)
	{
		return (unlink(path.c_str()) == 0) || (errno == ENOENT) || Fail("Could not delete " + path);
	}

	// Replace the file in one step, so that a failure doesn't lose the previous one
	std::wstring temporaryPath = UTF8ToUTF16(path + ".new");
	{
		Stream::File file(Stream::IStream::TextEncoding::UTF8);
		if (!CreateDirectory(PathGetDirectory(temporaryPath), true) || !file.Open(temporaryPath, Stream::File::OpenMode::WriteOnly, Stream::File::CreateMode::Create))
		{
			return Fail("Could not create " + path);
		}
		file.InsertByteOrderMark();
		if (!tree.SaveTree(file))
		{
			return Fail("Could not write to " + path);
		}
	}
	return (rename((path + ".new").c_str(), path.c_str()) == 0) || Fail("Could not write to " + path);
}

//----------------------------------------------------------------------------------------------------------------------
bool EmulatorHost::LoadBreakpoints(const std::string& path)
{
	HierarchicalStorageTree tree;
	bool result = true;
	if (access(path.c_str(), F_OK) == 0)
	{
		Stream::File file(Stream::IStream::TextEncoding::UTF8);
		result = file.Open(UTF8ToUTF16(path), Stream::File::OpenMode::ReadOnly, Stream::File::CreateMode::Open);
		if (result)
		{
			file.ProcessByteOrderMark();
			result = tree.LoadTree(file);
		}
	}

	// The processors use these while they're running. The current ones are for another ROM, so remove them even if this failed.
	bool running = IsRunning();
	Stop();
	std::list<IHierarchicalStorageNode*> nodes;
	if (result)
	{
		nodes = tree.GetRootNode().GetChildList();
	}
	std::vector<IProcessor*> processors = GetProcessors();
	for (IProcessor* processor : processors)
	{
		std::list<IBreakpoint*> breakpoints = processor->GetBreakpointList();
		for (IBreakpoint* breakpoint : breakpoints)
		{
			processor->DeleteBreakpoint(breakpoint);
		}
		std::list<IWatchpoint*> watchpoints = processor->GetWatchpointList();
		for (IWatchpoint* watchpoint : watchpoints)
		{
			processor->DeleteWatchpoint(watchpoint);
		}
		for (IHierarchicalStorageNode* node : nodes)
		{
			std::wstring name;
			if (node->ExtractAttribute(L"Name", name) && (name == processor->GetDevice()->GetDeviceInstanceName().Get()))
			{
				processor->GetDevice()->LoadDebuggerState(*node);
			}
		}
	}
	if (running)
	{
		Run();
	}
	return result || Fail("Could not read the breakpoints from " + path);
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
	if (running && !_configuration.runInFrames)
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
	if (IsRunning())
	{
		QueueButtonChanges();
	}
}

//----------------------------------------------------------------------------------------------------------------------
void EmulatorHost::QueueButtonChanges()
{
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
// Returns the contents of a file, which can be in an archive
bool EmulatorHost::ReadFile(const std::string& path, std::vector<unsigned char>& data) const
{
	std::unique_ptr<Stream::IStream> file(OpenExistingFileForRead(UTF8ToUTF16(path)));
	if (file == nullptr)
	{
		return false;
	}
	data.resize((size_t)file->Size());
	return data.empty() || file->ReadData(data.data(), (Stream::IStream::SizeType)data.size());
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
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathPersistentState() const { return UTF8ToUTF16(_configuration.backupRAMDirectory.empty()? (_configuration.dataDirectory + "/PersistentState"): _configuration.backupRAMDirectory); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathWorkspaces() const { return UTF8ToUTF16(_configuration.dataDirectory); }
Marshal::Ret<std::wstring> EmulatorHost::GetGlobalPreferencePathCaptures() const { return UTF8ToUTF16(_configuration.captureDirectory.empty()? (_configuration.dataDirectory + "/Captures"): _configuration.captureDirectory); }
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
	// The separator can also be part of a file name here, so the whole path is used if it exists
	std::wstring remainingPath = path;
	std::vector<std::wstring> elements;
	size_t separator;
	while (((separator = remainingPath.find(ArchivePathSeparator)) != std::wstring::npos) && (_files.count(remainingPath) == 0) && (access(UTF16ToUTF8(remainingPath).c_str(), F_OK) != 0))
	{
		elements.push_back(remainingPath.substr(0, separator));
		remainingPath.erase(0, separator + 1);
	}
	elements.push_back(remainingPath);
	return elements;
}

//----------------------------------------------------------------------------------------------------------------------
Stream::IStream* EmulatorHost::OpenExistingFileForRead(const Marshal::In<std::wstring>& path) const
{
	std::vector<std::wstring> pathElements = PathSplitElements(path);
	std::unique_ptr<Stream::IStream> stream;
	std::map<std::wstring, std::vector<unsigned char>>::const_iterator memoryFile = _files.find(pathElements.front());
	if (memoryFile != _files.end())
	{
		stream.reset(new Stream::Buffer(0));
		if (!memoryFile->second.empty() && !stream->WriteData(memoryFile->second.data(), (Stream::IStream::SizeType)memoryFile->second.size()))
		{
			return nullptr;
		}
		stream->SetStreamPos(0);
	}
	else
	{
		std::unique_ptr<Stream::File> file(new Stream::File());
		if (!file->Open(pathElements.front(), Stream::File::OpenMode::ReadOnly, Stream::File::CreateMode::Open))
		{
			return nullptr;
		}
		stream = std::move(file);
	}

	// Each of the other elements is the name of a file inside the previous one
	for (size_t i = 1; i < pathElements.size(); ++i)
	{
		ZIPArchive archive;
		ZIPFileEntry* entry = archive.LoadFromStream(*stream)? archive.GetFileEntry(pathElements[i]): nullptr;
		std::unique_ptr<Stream::Buffer> buffer(new Stream::Buffer(0));
		if ((entry == nullptr) || !entry->Decompress(*buffer))
		{
			return nullptr;
		}
		buffer->SetStreamPos(0);
		stream = std::move(buffer);
	}
	return stream.release();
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
