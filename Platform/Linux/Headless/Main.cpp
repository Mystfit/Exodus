// Runs a Mega Drive ROM without a user interface, saves the last picture, and reports the speed. This is a test of the emulation
// core on Linux, and an example of the least a host needs to provide. See Platform/Linux/Readme.md.
#include "SystemInterface/SystemInterface.pkg"
#include "ExtensionInterface/ExtensionInterface.pkg"
#include "Stream/Stream.pkg"
#include "315-5313/IS315_5313.h"
#include "DeviceInfo.h"
#include "SystemInfo.h"
#include "DataConversion/DataConversion.pkg"
#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <string>
#include <mutex>
#include <thread>
#include <vector>

//----------------------------------------------------------------------------------------------------------------------
// Host interfaces
//----------------------------------------------------------------------------------------------------------------------
class HeadlessViewManager :public IViewManager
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

// Counts the audio it receives, and optionally saves it. Audio never limits the speed of emulation.
class HeadlessAudioOutput :public IAudioOutput
{
public:
	HeadlessAudioOutput(const std::wstring& path, unsigned int channelCount, unsigned int samplesPerSec)
	:_channelCount(channelCount)
	{
		if (path.empty()) return;
		_file.SetDataFormat(channelCount, 16, samplesPerSec);
		if (!_file.Open(path, Stream::WAVFile::OpenMode::WriteOnly, Stream::WAVFile::CreateMode::Create)) fprintf(stderr, "Could not create %s\n", UTF16ToUTF8(path).c_str());
	}

	virtual void PlaySamples(const short* samples, unsigned int frameCount)
	{
		totalFrameCount += frameCount;
		std::unique_lock<std::mutex> lock(_mutex);
		if (!_file.IsOpen()) return;
		for (unsigned int i = 0; i < (frameCount * _channelCount); ++i) _file.WriteData(samples[i]);
	}

	void CloseFile()
	{
		std::unique_lock<std::mutex> lock(_mutex);
		_file.Close();
	}

	static std::atomic<unsigned long long> totalFrameCount;

private:
	unsigned int _channelCount;
	std::mutex _mutex;
	Stream::WAVFile _file;
};
std::atomic<unsigned long long> HeadlessAudioOutput::totalFrameCount;

class HeadlessInterface :public IGUIExtensionInterface
{
public:
	typedef std::wstring String;
	virtual unsigned int GetIGUIExtensionInterfaceVersion() const { return ThisIGUIExtensionInterfaceVersion(); }
	virtual IViewManager& GetViewManager() const { return _viewManager; }
	virtual void* GetMainWindowHandle() const { return nullptr; }

	virtual bool CanModuleBeLoaded(const Marshal::In<String>&) const { return true; }
	virtual bool LoadModuleFromFile(const Marshal::In<String>&) { return false; }
	virtual void UnloadModule(unsigned int) { }
	virtual void UnloadAllModules() { }
	virtual bool LoadAssembly(const Marshal::In<String>&) { return false; }

	virtual bool GetGlobalPreference(const Marshal::In<String>&, IHierarchicalStorageNode&) const { return false; }
	virtual void SetGlobalPreference(const Marshal::In<String>&, const IHierarchicalStorageNode&) { }
	virtual void ClearGlobalPreference(const Marshal::In<String>&) { }
	virtual Marshal::Ret<String> GetGlobalPreferencePathModules() const { return String(L"."); }
	virtual Marshal::Ret<String> GetGlobalPreferencePathSavestates() const { return String(L"."); }
	virtual Marshal::Ret<String> GetGlobalPreferencePathPersistentState() const { return String(L"."); }
	virtual Marshal::Ret<String> GetGlobalPreferencePathWorkspaces() const { return String(L"."); }
	virtual Marshal::Ret<String> GetGlobalPreferencePathCaptures() const { return String(L"."); }
	virtual Marshal::Ret<String> GetGlobalPreferencePathAssemblies() const { return String(L"."); }
	virtual Marshal::Ret<String> GetGlobalPreferenceInitialSystem() const { return String(); }
	virtual Marshal::Ret<String> GetGlobalPreferenceInitialWorkspace() const { return String(); }
	virtual bool GetGlobalPreferenceEnableThrottling() const { return false; }
	virtual bool GetGlobalPreferenceRunWhenProgramModuleLoaded() const { return false; }
	virtual bool GetGlobalPreferenceEnablePersistentState() const { return false; }
	virtual bool GetGlobalPreferenceLoadWorkspaceWithDebugState() const { return false; }
	virtual bool GetGlobalPreferenceShowDebugConsole() const { return false; }

	virtual bool SelectExistingFile(const Marshal::In<String>&, const Marshal::In<String>&, const Marshal::In<String>&, const Marshal::In<String>&, bool, const Marshal::Out<String>&) const { return false; }
	virtual bool SelectNewFile(const Marshal::In<String>&, const Marshal::In<String>&, const Marshal::In<String>&, const Marshal::In<String>&, const Marshal::Out<String>&) const { return false; }
	virtual Marshal::Ret<std::vector<String>> PathSplitElements(const Marshal::In<String>& path) const { return std::vector<String>(1, path.Get()); }
	virtual Stream::IStream* OpenExistingFileForRead(const Marshal::In<String>& path) const
	{
		Stream::File* file = new Stream::File();
		if (file->Open(path, Stream::File::OpenMode::ReadOnly, Stream::File::CreateMode::Open)) return file;
		fprintf(stderr, "Could not open %s\n", UTF16ToUTF8(path.Get()).c_str());
		delete file;
		return nullptr;
	}
	virtual void DeleteFileStream(Stream::IStream* stream) const { delete stream; }

	virtual IAudioOutput* CreateAudioOutput(unsigned int channelCount, unsigned int samplesPerSec)
	{
		std::wstring path = audioPath.empty()? std::wstring(): (audioPath + L"." + std::to_wstring(audioOutputs.size() + 1) + L".wav");
		audioOutputs.push_back(new HeadlessAudioOutput(path, channelCount, samplesPerSec));
		return audioOutputs.back();
	}

	std::wstring audioPath;
	std::vector<HeadlessAudioOutput*> audioOutputs; // These belong to the devices, which are never deleted

private:
	mutable HeadlessViewManager _viewManager;
};

//----------------------------------------------------------------------------------------------------------------------
// Loading
//----------------------------------------------------------------------------------------------------------------------
static void* LoadPlugin(const char* name)
{
	char path[PATH_MAX] = {};
	if (readlink("/proc/self/exe", path, sizeof(path) - 1) < 0) return nullptr;
	std::string fileName(path);
	fileName = fileName.substr(0, fileName.find_last_of('/')) + "/plugins/" + name + ".so";
	void* plugin = dlopen(fileName.c_str(), RTLD_LAZY | RTLD_LOCAL);
	if (plugin == nullptr) fprintf(stderr, "%s\n", dlerror());
	return plugin;
}

static bool RegisterDevices(ISystemGUIInterface& system, const char* pluginName)
{
	void* plugin = LoadPlugin(pluginName);
	if (plugin == nullptr) return false;
	bool (*getDeviceEntry)(unsigned int, IDeviceInfo&) = (bool (*)(unsigned int, IDeviceInfo&))dlsym(plugin, "GetDeviceEntry");
	if (getDeviceEntry == nullptr) return false;
	DeviceInfo info;
	for (unsigned int i = 0; getDeviceEntry(i, info); ++i)
	{
		if (!system.RegisterDevice(info, (AssemblyHandle)plugin)) return false;
	}
	return true;
}

// Writes the same module definition as the simplest case in MegaDriveROMLoader::BuildROMFileModuleFromFile. Backup RAM isn't
// supported, and the console's region is always the default one.
static bool WriteROMModule(const std::string& romPath, const std::string& modulePath)
{
	char fullPath[PATH_MAX];
	FILE* rom = fopen(romPath.c_str(), "rb");
	if ((rom == nullptr) || (realpath(romPath.c_str(), fullPath) == nullptr))
	{
		perror(romPath.c_str());
		return false;
	}
	fseek(rom, 0, SEEK_END);
	long romSize = ftell(rom);
	fclose(rom);
	if ((romSize <= 0) || (romSize > 0x400000))
	{
		fprintf(stderr, "%s: the ROM must be between 1 byte and 4MB\n", romPath.c_str());
		return false;
	}
	long regionSize = 1;
	while (regionSize < romSize) regionSize <<= 1;

	std::string escapedPath;
	for (const char* i = fullPath; *i != '\0'; ++i)
	{
		if (*i == '&') escapedPath += "&amp;";
		else if (*i == '<') escapedPath += "&lt;";
		else escapedPath += *i;
	}
	FILE* module = fopen(modulePath.c_str(), "wb");
	if (module == nullptr) return false;
	// Exodus uses the byte order mark to recognize UTF-8
	fprintf(module,
		"\xEF\xBB\xBF<Module SystemClassName=\"SegaMegaDrive\" ModuleClassName=\"ROM\" ModuleInstanceName=\"ROM\" ProgramModule=\"1\">\n"
		"<System.ImportConnector ConnectorClassName=\"CartridgePort\" ConnectorInstanceName=\"Cartridge Port\" />\n"
		"<System.ImportBusInterface ConnectorInstanceName=\"Cartridge Port\" BusInterfaceName=\"BusInterface\" ImportName=\"BusInterface\" />\n"
		"<System.ImportSystemLine ConnectorInstanceName=\"Cartridge Port\" SystemLineName=\"CART\" ImportName=\"CART\" />\n"
		"<Device DeviceName=\"ROM16\" InstanceName=\"ROM\" BinaryDataPresent=\"1\" SeparateBinaryData=\"1\">%s</Device>\n"
		"<BusInterface.MapDevice BusInterfaceName=\"BusInterface\" DeviceInstanceName=\"ROM\" CELineConditions=\"FCCPUSpace=0, CE0=1\""
		" MemoryMapBase=\"0x000000\" MemoryMapSize=\"0x%lX\" AddressMask=\"0x%lX\" AddressDiscardLowerBitCount=\"1\" />\n"
		"<System.SetLineState SystemLineName=\"CART\" Value=\"1\" />\n"
		"</Module>\n", escapedPath.c_str(), regionSize, regionSize - 1);
	return (fclose(module) == 0);
}

static bool LoadMegaDrive(ISystemGUIInterface& system, const std::string& romPath)
{
	ISystemGUIInterface::ConnectorMappingList connections;
	if (!system.LoadModule(UTF8ToUTF16(EXODUS_MODULE_DIR "/Sega Mega Drive 1600.xml"), connections)) return false;
	std::list<unsigned int> connectorIDs = system.GetConnectorIDs();
	for (unsigned int connectorID : connectorIDs)
	{
		ConnectorInfo info;
		if (!system.GetConnectorInfo(connectorID, info) || (info.GetConnectorClassName().Get() != L"CartridgePort")) continue;
		ISystemGUIInterface::ConnectorMapping mapping;
		mapping.connectorID = connectorID;
		mapping.importingModuleConnectorInstanceName = L"Cartridge Port";
		connections.push_back(mapping);
	}

	std::string modulePath = "/tmp/exodus-headless-" + std::to_string(getpid()) + ".xml";
	bool result = WriteROMModule(romPath, modulePath) && system.LoadModule(UTF8ToUTF16(modulePath.c_str()), connections);
	unlink(modulePath.c_str());
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
// Output
//----------------------------------------------------------------------------------------------------------------------
static bool SavePicture(IS315_5313& vdp, const char* path)
{
	unsigned int plane = vdp.GetImageCompletedBufferPlaneNo();
	vdp.LockImageBufferData(plane);
	unsigned int startX, endX, startY, endY;
	vdp.GetImageBufferActiveScanPosY(plane, startY, endY);
	vdp.GetImageBufferActiveScanPosX(plane, startY, startX, endX);
	const unsigned char* pixels = vdp.GetImageBufferData(plane);
	FILE* file = fopen(path, "wb");
	if (file != nullptr)
	{
		fprintf(file, "P6 %u %u 255\n", endX - startX, endY - startY);
		for (unsigned int y = startY; y < endY; ++y)
		{
			for (unsigned int x = startX; x < endX; ++x) fwrite(pixels + (((y * IS315_5313::ImageBufferWidth) + x) * 4), 1, 3, file);
		}
	}
	vdp.UnlockImageBufferData(plane);
	if ((file == nullptr) || (fclose(file) != 0))
	{
		perror(path);
		return false;
	}
	return true;
}

static double GetSeconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Runs until the given number of further frames are complete, and returns the number which were. A step of 0 lets the system run
// freely on its own thread, so it usually goes slightly further. Otherwise, it advances by that many milliseconds at a time.
static unsigned int RunFrames(ISystemGUIInterface& system, IS315_5313& vdp, unsigned int frameCount, double step, double timeout)
{
	double endTime = GetSeconds() + timeout;
	unsigned int startToken = vdp.GetImageLastRenderedFrameToken();
	if (step <= 0) system.RunSystem();
	while (((vdp.GetImageLastRenderedFrameToken() - startToken) < frameCount) && (GetSeconds() < endTime))
	{
		if (step <= 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
		else system.ExecuteSystemStep(step * 1000000.0);
	}
	if (step <= 0) system.StopSystem();
	return vdp.GetImageLastRenderedFrameToken() - startToken;
}

//----------------------------------------------------------------------------------------------------------------------
static int Run(int argc, char** argv)
{
	unsigned int frameCount = 120;
	double step = 0;
	std::string audioPath;
	bool testState = false;
	bool verbose = false;
	std::vector<const char*> paths;
	for (int i = 1; i < argc; ++i)
	{
		std::string argument = argv[i];
		if ((argument == "--frames") && ((i + 1) < argc)) frameCount = (unsigned int)atoi(argv[++i]);
		else if ((argument == "--step") && ((i + 1) < argc)) step = atof(argv[++i]);
		else if ((argument == "--audio") && ((i + 1) < argc)) audioPath = argv[++i];
		else if (argument == "--state") testState = true;
		else if (argument == "--verbose") verbose = true;
		else paths.push_back(argv[i]);
	}
	if (paths.size() != 2)
	{
		fprintf(stderr, "usage: exodus-headless [--frames count] [--step milliseconds] [--audio path] [--state] [--verbose] rom.bin picture.ppm\n");
		return 2;
	}

	// Create the system, and connect a console and the ROM
	HeadlessInterface gui;
	gui.audioPath = UTF8ToUTF16(audioPath);
	void* systemPlugin = LoadPlugin("System");
	bool (*getSystemEntry)(unsigned int, ISystemInfo&) = (systemPlugin != nullptr)? (bool (*)(unsigned int, ISystemInfo&))dlsym(systemPlugin, "GetSystemEntry"): nullptr;
	SystemInfo systemInfo;
	if ((getSystemEntry == nullptr) || !getSystemEntry(0, systemInfo)) return 1;
	ISystemGUIInterface& system = *systemInfo.GetAllocator()(gui);
	system.SetThrottlingState(false);
	system.SetRunWhenProgramModuleLoadedState(false);
	system.SetEnablePersistentState(false);
	bool loaded = true;
	for (const char* pluginName : {"315-5313", "M68000", "MD1600IO", "Memory", "SN76489", "YM2612", "Z80"}) loaded = loaded && RegisterDevices(system, pluginName);
	loaded = loaded && LoadMegaDrive(system, paths[0]);
	if (verbose || !loaded)
	{
		std::vector<ISystemGUIInterface::SystemLogEntry> log = system.GetEventLog();
		for (const ISystemGUIInterface::SystemLogEntry& entry : log) fprintf(stderr, "%s\n", UTF16ToUTF8(entry.text).c_str());
	}
	IS315_5313* vdp = nullptr;
	std::list<IDevice*> devices = system.GetLoadedDevices();
	for (IDevice* device : devices) if (vdp == nullptr) vdp = dynamic_cast<IS315_5313*>(device);
	if (!loaded || (vdp == nullptr))
	{
		fprintf(stderr, "The system could not be loaded\n");
		return 1;
	}
	system.Initialize();

	// The first frames are slower, so they aren't included in the reported speed
	const unsigned int warmUpFrames = 20;
	unsigned int framesDone = RunFrames(system, *vdp, warmUpFrames, step, 60);
	double startTime = GetSeconds();
	unsigned int measuredFrames = (frameCount > framesDone)? RunFrames(system, *vdp, frameCount - framesDone, step, 60): 0;
	double elapsedTime = GetSeconds() - startTime;
	framesDone += measuredFrames;
	bool result = SavePicture(*vdp, paths[1]) && (framesDone >= frameCount);

	// Check that a saved state gives the same picture as carrying on would have
	if (testState)
	{
		std::string statePath = std::string(paths[1]) + ".state.zip";
		double times[3] = {GetSeconds()};
		bool saved = system.SaveState(UTF8ToUTF16(statePath.c_str()), ISystemGUIInterface::FileType::ZIP, false);
		times[1] = GetSeconds();
		RunFrames(system, *vdp, 30, (step > 0)? step: 5, 60);
		result = SavePicture(*vdp, (std::string(paths[1]) + ".continued.ppm").c_str()) && result;
		double loadStart = GetSeconds();
		bool restored = system.LoadState(UTF8ToUTF16(statePath.c_str()), ISystemGUIInterface::FileType::ZIP, false);
		times[2] = GetSeconds();
		RunFrames(system, *vdp, 30, (step > 0)? step: 5, 60);
		result = SavePicture(*vdp, (std::string(paths[1]) + ".restored.ppm").c_str()) && result && saved && restored;
		fprintf(stderr, "state: saved %s in %.0f ms, loaded %s in %.0f ms\n", saved? "ok": "FAILED", (times[1] - times[0]) * 1000, restored? "ok": "FAILED", (times[2] - loadStart) * 1000);
	}

	for (HeadlessAudioOutput* output : gui.audioOutputs) output->CloseFile();

	rusage usage;
	getrusage(RUSAGE_SELF, &usage);
	fprintf(stderr, "%u frames, %.1f fps, %llu audio samples, %ld MB of memory\n", framesDone, (elapsedTime > 0)? measuredFrames / elapsedTime: 0.0, HeadlessAudioOutput::totalFrameCount.load(), usage.ru_maxrss / 1024);
	return result? 0: 1;
}

//----------------------------------------------------------------------------------------------------------------------
int main(int argc, char** argv)
{
	// Some threads are never stopped, so don't run the destructors for static objects which they may be using. That could wait
	// forever.
	int result = Run(argc, argv);
	fflush(nullptr);
	_exit(result);
}
