// Runs a Mega Drive for a program which has its own user interface. This loads the plugins, the console, controllers and ROMs,
// and provides everything the system expects from its host. It doesn't depend on SDL, or any other user interface library.
//
// Unless stated otherwise, call everything from one thread. All paths are UTF-8.
#ifndef __EMULATORHOST_H__
#define __EMULATORHOST_H__
#include "SystemInterface/SystemInterface.pkg"
#include "ExtensionInterface/ExtensionInterface.pkg"
#include "Processor/Processor.pkg"
#include "315-5313/IS315_5313.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

class EmulatorHost :public IGUIExtensionInterface
{
public:
	// Constants
	static const unsigned int ControllerPortCount = 2;

	// Enumerations
	enum class ControllerType { None, ThreeButton, SixButton };
	enum class BootROMMode { None, WithoutLockout, WithLockout };
	enum class Button { Up, Down, Left, Right, A, B, C, Start, X, Y, Z, Mode, Count };

	// Structures
	struct Plugin
	{
		unsigned int (*getInterfaceVersion)() = nullptr;
		bool (*getDeviceEntry)(unsigned int entryNo, IDeviceInfo& entry) = nullptr;
		bool (*getSystemEntry)(unsigned int entryNo, ISystemInfo& entry) = nullptr;
		void* handle = nullptr;
	};
	struct Configuration
	{
		std::string pluginDirectory;
		std::function<bool(const std::string& name, Plugin& plugin)> findPlugin; // For plugins which are part of the program, instead of the directory
		std::string moduleDirectory; // Contains the definitions of the console and controllers
		std::string dataDirectory;   // Generated files are stored here, and the other files if they don't have a directory
		std::string backupRAMDirectory;
		std::string captureDirectory; // The default for recordings and traces
		bool enableBackupRAMFiles = true;
		bool enableThrottling = true;
		bool runInFrames = false; // See the execution functions
		std::function<IAudioOutput*(unsigned int channelCount, unsigned int samplesPerSec)> createAudioOutput;
	};

public:
	// Constructors
	EmulatorHost(const Configuration& configuration);
	~EmulatorHost();

	// Provides a file which isn't on the disk. Opening this path, or a file inside it if it's an archive, uses the data.
	void AddFile(const std::string& path, std::vector<unsigned char> data);

	// Setup. If any of these fail, GetErrorMessage describes the problem. Shutdown saves backup RAM, so always call it.
	bool Start();
	void Shutdown();
	const std::string& GetErrorMessage() const;

	// ROM functions. Loading a ROM replaces the current one, and leaves the system stopped. The path of a file in a ZIP archive is the
	// path of the archive, then '|', then its name in the archive. FindROMsInArchive gives the paths of everything which has the
	// extension of a ROM, and returns false if there aren't any.
	bool LoadROM(const std::string& path);
	bool FindROMsInArchive(const std::string& archivePath, std::vector<std::string>& romPaths) const;
	void UnloadROM();

	// After loading a ROM, the console isn't turned on until it first runs, which replaces the contents of its memory. This turns it on
	// without running anything, so that its memory can be changed first.
	bool TurnOn();
	bool IsROMLoaded() const;
	const std::string& GetROMName() const;

	// Region functions. The region is one of "U", "E", "J" or "JPAL". If it's empty, it's selected using the header of the ROM.
	// This takes effect immediately.
	void SetRegion(const std::string& region);
	std::string GetActiveRegion() const;

	// Boot ROM functions. Later consoles start with a program which checks the cartridge. With the lockout, they also don't let a game
	// use the VDP until it has written "SEGA" to the TMSS register. The mode has no effect until a ROM is loaded or the console is
	// turned off and on, and it's always None if there's no boot ROM.
	bool SetBootROM(const std::string& path);
	bool HasBootROM() const;
	void SetBootROMMode(BootROMMode mode);

	// Execution functions. These normally run the system in its own thread. If the program sets runInFrames, nothing runs by itself.
	// IsRunning then only means that the system should be, so call RunFrame regularly while it's true. Breakpoints and the debugging
	// functions change it in the same way as they start and stop the system otherwise.
	void Run();
	void Stop();
	bool IsRunning() const;
	void SoftReset();
	bool HardReset();
	void SetThrottling(bool state);
	void SetBackupRAMFilesEnabled(bool state);

	// Runs until the console has finished its next picture, then returns with the system stopped. This sends any button changes
	// first, and doesn't limit the speed. The picture is in the VDP's drawing plane until the system runs again, and the audio
	// outputs have received all of the sound up to this point. The last few pixels of the bottom border are drawn after this, but the
	// emulation is exactly the same as when running freely. This returns false if there's no ROM, or a breakpoint or watchpoint
	// stopped the system first. Calling this again then runs the rest of the frame. With runInFrames, this also works while paused, and
	// stays paused.
	bool RunFrame();

	// Debugging functions. The system also stops by itself when it reaches a breakpoint or watchpoint, so check IsRunning. Each of
	// these stops the system first if it's running. StepInto returns with the system stopped. The others leave it running if they
	// haven't finished yet, and it stops when they have.
	void StepInto(IProcessor& processor);
	void StepOver(IProcessor& processor);
	void StepOut(IProcessor& processor);
	void RunTo(IProcessor& processor, unsigned int address);
	std::vector<IProcessor*> GetProcessors() const;

	// State functions. A state is compressed unless its name ends with ".xml". A debugger state has the settings of the debugger
	// instead of the state of the console, including breakpoints, so loading one replaces those.
	bool SaveState(const std::string& path, bool debuggerState = false);
	bool LoadState(const std::string& path, bool debuggerState = false);

	// The state of the console in memory. This is much faster than a file, and doesn't have a picture. Compressed states can also be loaded.
	bool SaveState(std::vector<unsigned char>& data);
	bool LoadState(const void* data, size_t size);

	// Saves only the breakpoints and watchpoints. If there aren't any, this deletes the file instead. Loading replaces the current
	// ones, and if the file doesn't exist or can't be read, there won't be any.
	bool SaveBreakpoints(const std::string& path) const;
	bool LoadBreakpoints(const std::string& path);

	// Controller functions. Call SendButtonChanges regularly while the system is running. Changes which are made while it's
	// stopped are sent when it runs again.
	bool SetControllerType(unsigned int port, ControllerType type);
	void SetButtonState(unsigned int port, Button button, bool pressed);
	void SendButtonChanges();
	static const char* GetButtonName(Button button);

	// Access to the emulated system
	ISystemGUIInterface& GetSystem() const;
	IS315_5313& GetVDP() const;
	std::vector<std::string> GetLogMessages() const;
	bool ReadFile(const std::string& path, std::vector<unsigned char>& data) const;

public:
	// IGUIExtensionInterface functions
	virtual unsigned int GetIGUIExtensionInterfaceVersion() const;
	virtual IViewManager& GetViewManager() const;
	virtual void* GetMainWindowHandle() const;
	virtual bool CanModuleBeLoaded(const Marshal::In<std::wstring>& filePath) const;
	virtual bool LoadModuleFromFile(const Marshal::In<std::wstring>& filePath);
	virtual void UnloadModule(unsigned int moduleID);
	virtual void UnloadAllModules();
	virtual bool LoadAssembly(const Marshal::In<std::wstring>& filePath);
	virtual bool GetGlobalPreference(const Marshal::In<std::wstring>& name, IHierarchicalStorageNode& node) const;
	virtual void SetGlobalPreference(const Marshal::In<std::wstring>& name, const IHierarchicalStorageNode& node);
	virtual void ClearGlobalPreference(const Marshal::In<std::wstring>& name);
	virtual Marshal::Ret<std::wstring> GetGlobalPreferencePathModules() const;
	virtual Marshal::Ret<std::wstring> GetGlobalPreferencePathSavestates() const;
	virtual Marshal::Ret<std::wstring> GetGlobalPreferencePathPersistentState() const;
	virtual Marshal::Ret<std::wstring> GetGlobalPreferencePathWorkspaces() const;
	virtual Marshal::Ret<std::wstring> GetGlobalPreferencePathCaptures() const;
	virtual Marshal::Ret<std::wstring> GetGlobalPreferencePathAssemblies() const;
	virtual Marshal::Ret<std::wstring> GetGlobalPreferenceInitialSystem() const;
	virtual Marshal::Ret<std::wstring> GetGlobalPreferenceInitialWorkspace() const;
	virtual bool GetGlobalPreferenceEnableThrottling() const;
	virtual bool GetGlobalPreferenceRunWhenProgramModuleLoaded() const;
	virtual bool GetGlobalPreferenceEnablePersistentState() const;
	virtual bool GetGlobalPreferenceLoadWorkspaceWithDebugState() const;
	virtual bool GetGlobalPreferenceShowDebugConsole() const;
	virtual bool SelectExistingFile(const Marshal::In<std::wstring>& selectionTypeString, const Marshal::In<std::wstring>& defaultExtension, const Marshal::In<std::wstring>& initialFilePath, const Marshal::In<std::wstring>& initialDirectory, bool scanIntoArchives, const Marshal::Out<std::wstring>& selectedFilePath) const;
	virtual bool SelectNewFile(const Marshal::In<std::wstring>& selectionTypeString, const Marshal::In<std::wstring>& defaultExtension, const Marshal::In<std::wstring>& initialFilePath, const Marshal::In<std::wstring>& initialDirectory, const Marshal::Out<std::wstring>& selectedFilePath) const;
	virtual Marshal::Ret<std::vector<std::wstring>> PathSplitElements(const Marshal::In<std::wstring>& path) const;
	virtual Stream::IStream* OpenExistingFileForRead(const Marshal::In<std::wstring>& path) const;
	virtual void DeleteFileStream(Stream::IStream* stream) const;
	virtual IAudioOutput* CreateAudioOutput(unsigned int channelCount, unsigned int samplesPerSec);

private:
	// Structures
	struct ControllerPort
	{
		ControllerType type = ControllerType::None;
		unsigned int moduleID = 0;
		bool pressed[(size_t)Button::Count] = {};
		bool sent[(size_t)Button::Count] = {};
	};

private:
	bool Fail(const std::string& message) const;
	bool LoadPlugin(const std::string& name, Plugin& plugin) const;
	bool LoadDevicePlugin(const std::string& name);
	bool LoadModule(const std::string& path, const std::wstring& portName, unsigned int& moduleID);
	bool GetConsoleSetting(const std::wstring& name, unsigned int& settingID, ModuleSettingInfo& info) const;
	void ApplyBootROMMode();
	bool SelectConsoleSettingOption(const std::wstring& name, const std::wstring& optionName);
	void PrepareToRun(IProcessor* steppingProcessor);
	void StartSystem(IProcessor* steppingProcessor = nullptr);
	void QueueButtonChanges();
	std::vector<IProcessor*> FindStoppedProcessors() const;
	std::vector<IProcessor*> GetStoppedProcessors() const;
	void LeaveBreakpoints(const IProcessor* ignoredProcessor = nullptr);

private:
	Configuration _configuration;
	mutable std::string _errorMessage;
	std::map<std::wstring, std::vector<unsigned char>> _files;
	ISystemGUIInterface* _system = nullptr;
	void (*_deleteSystem)(ISystemGUIInterface* system) = nullptr;
	IS315_5313* _vdp = nullptr;
	unsigned int _consoleModuleID = 0;
	unsigned int _romModuleID = 0;
	std::string _romPath;
	std::string _romName;
	std::string _region;
	std::string _romRegion;
	BootROMMode _bootROMMode = BootROMMode::None;
	bool _bootROMLoaded = false;
	ControllerPort _ports[ControllerPortCount];
	bool _resendButtons = true;
	bool _finishedFrame = false;
	bool _runningInFrames = false;
	mutable bool _stopRequested = true;
	mutable std::vector<IProcessor*> _stoppedProcessors;
	IProcessor* _steppingProcessor = nullptr;
	std::map<IProcessor*, unsigned int> _watchpointHitCounts;
};

#endif
