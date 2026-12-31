// Checks the libretro core, by loading it in the same way as a frontend. This uses a ROM which it generates. It can also compare the
// pictures from other ROMs with the ones the plugins give:
//   exodus-libretro-test rom.bin...
#include "../../Common/EmulatorHost.h"
#include "../../Common/Picture.h"
#include "../../Libretro/libretro.h"
#include "TestROM.h"
#include <dlfcn.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

static unsigned int failureCount = 0;
#define CHECK(condition) do { if (!(condition)) { ++failureCount; printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); } } while (false)

// Where the ROM writes its results, from the start of RAM
static const unsigned int LoopCount = 0x00;
static const unsigned int StartCount = 0x02;
static const unsigned int Port1Buttons = 0x04;
static const unsigned int Port1StartAndA = 0x06;
static const unsigned int Port2Buttons = 0x08;
static const unsigned int LoadedSRAM = 0x0A;
static const unsigned int WrittenByFrontend = 0x0C;
static const unsigned int CopyOfWritten = 0x0E;
static const unsigned int RAMSize = 0x10000;
static const unsigned int SRAMSize = 0x2000;
static const unsigned int SRAMTestValue = 0x5A;

// A 440Hz square wave
static const unsigned int ToneRegister = 0x0FE;
static const double ToneFrequency = 53634165.0 / 15.0 / (32.0 * ToneRegister);

//----------------------------------------------------------------------------------------------------------------------
// Frontend
//----------------------------------------------------------------------------------------------------------------------
struct Frontend
{
	std::map<std::string, std::string> options;
	bool optionsChanged = false;
	std::map<unsigned int, unsigned int> buttons; // A bit for each button on each port
	std::vector<uint32_t> pixels;
	unsigned int width = 0, height = 0;
	unsigned int pictureCount = 0;
	std::vector<short> sound;
	retro_system_av_info timing = {};
	unsigned int timingChanges = 0;
	unsigned int errorCount = 0;
};
static Frontend frontend;

static void Log(retro_log_level level, const char* format, ...)
{
	frontend.errorCount += (level == RETRO_LOG_ERROR)? 1: 0;
	va_list arguments;
	va_start(arguments, format);
	vprintf(format, arguments);
	va_end(arguments);
}

static bool Environment(unsigned int command, void* data)
{
	switch (command)
	{
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return (*(retro_pixel_format*)data == RETRO_PIXEL_FORMAT_XRGB8888);
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((retro_log_callback*)data)->log = Log;
		return true;
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
		*(unsigned int*)data = 2;
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
		for (retro_core_option_v2_definition* option = ((retro_core_options_v2*)data)->definitions; option->key != nullptr; ++option)
		{
			frontend.options.insert({option->key, option->default_value});
		}
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE:{
		retro_variable* variable = (retro_variable*)data;
		std::map<std::string, std::string>::const_iterator option = frontend.options.find(variable->key);
		variable->value = (option != frontend.options.end())? option->second.c_str(): nullptr;
		return (variable->value != nullptr);}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool*)data = frontend.optionsChanged;
		frontend.optionsChanged = false;
		return true;
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
		frontend.timing = *(retro_system_av_info*)data;
		++frontend.timingChanges;
		return true;
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
		frontend.timing.geometry = *(retro_game_geometry*)data;
		return true;
	}
	return false;
}

static void ReceiveVideo(const void* data, unsigned int width, unsigned int height, size_t pitch)
{
	++frontend.pictureCount;
	frontend.width = width;
	frontend.height = height;
	frontend.pixels.resize((size_t)width * height);
	for (unsigned int y = 0; y < height; ++y)
	{
		memcpy(&frontend.pixels[(size_t)y * width], (const unsigned char*)data + (y * pitch), width * sizeof(uint32_t));
	}
	CHECK((width <= frontend.timing.geometry.max_width) && (height <= frontend.timing.geometry.max_height));
	CHECK((width == frontend.timing.geometry.base_width) && (height == frontend.timing.geometry.base_height));
}

// Takes some of the samples at a time, as a frontend can
static size_t ReceiveAudio(const int16_t* data, size_t frameCount)
{
	frameCount = std::min(frameCount, (size_t)512);
	frontend.sound.insert(frontend.sound.end(), data, data + (frameCount * 2));
	return frameCount;
}

static void PollInput() { }
static int16_t GetInputState(unsigned int port, unsigned int device, unsigned int, unsigned int id)
{
	return ((device == RETRO_DEVICE_JOYPAD) && ((frontend.buttons[port] & (1u << id)) != 0))? 1: 0;
}

//----------------------------------------------------------------------------------------------------------------------
// Core
//----------------------------------------------------------------------------------------------------------------------
struct Core
{
	Core(const std::string& path)
	{
		library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
		if (library == nullptr)
		{
			printf("%s\n", dlerror());
			_exit(1);
		}
		Get("retro_set_environment", setEnvironment);
		Get("retro_init", init);
		Get("retro_deinit", deinit);
		Get("retro_load_game", loadGame);
		Get("retro_unload_game", unloadGame);
		Get("retro_run", run);
		Get("retro_reset", reset);
		Get("retro_get_system_av_info", getTiming);
		Get("retro_set_controller_port_device", setController);
		Get("retro_serialize_size", getStateSize);
		Get("retro_serialize", saveState);
		Get("retro_unserialize", loadState);
		Get("retro_get_memory_data", getMemory);
		Get("retro_get_memory_size", getMemorySize);
		void (*setVideo)(retro_video_refresh_t);
		void (*setAudio)(retro_audio_sample_batch_t);
		void (*setPoll)(retro_input_poll_t);
		void (*setState)(retro_input_state_t);
		Get("retro_set_video_refresh", setVideo);
		Get("retro_set_audio_sample_batch", setAudio);
		Get("retro_set_input_poll", setPoll);
		Get("retro_set_input_state", setState);
		setEnvironment(Environment);
		setVideo(ReceiveVideo);
		setAudio(ReceiveAudio);
		setPoll(PollInput);
		setState(GetInputState);
		init();
	}
	~Core()
	{
		deinit();
		CHECK(dlclose(library) == 0);
	}
	template<class T> void Get(const char* name, T& function)
	{
		function = (T)dlsym(library, name);
		CHECK(function != nullptr);
	}

	bool Load(const std::string& path)
	{
		// The core shouldn't need to read the file, so change its name
		std::ifstream file(path, std::ios::binary);
		std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		std::string otherPath = "/missing folder/" + std::filesystem::path(path).filename().string();
		retro_game_info info = {otherPath.c_str(), data.data(), data.size(), nullptr};
		if (!loadGame(&info))
		{
			return false;
		}
		loaded = true;
		getTiming(&frontend.timing);
		return true;
	}
	void Run(unsigned int count)
	{
		if (!loaded)
		{
			printf("There's no game to run\n");
			fflush(stdout);
			_exit(1);
		}
		for (unsigned int i = 0; i < count; ++i) run();
	}
	unsigned int ReadRAM(unsigned int address)
	{
		// Each word is in the order this computer uses
		return ((const unsigned char*)getMemory(RETRO_MEMORY_SYSTEM_RAM))[address ^ 1];
	}

	void* library;
	bool loaded = false;
	void (*setEnvironment)(retro_environment_t);
	void (*init)();
	void (*deinit)();
	bool (*loadGame)(const retro_game_info*);
	void (*unloadGame)();
	void (*run)();
	void (*reset)();
	void (*getTiming)(retro_system_av_info*);
	void (*setController)(unsigned int, unsigned int);
	size_t (*getStateSize)();
	bool (*saveState)(void*, size_t);
	bool (*loadState)(const void*, size_t);
	void* (*getMemory)(unsigned int);
	size_t (*getMemorySize)(unsigned int);
};

//----------------------------------------------------------------------------------------------------------------------
// Helpers
//----------------------------------------------------------------------------------------------------------------------
static void WriteTestROM(const std::string& path)
{
	const unsigned int ram = 0xFF0000;
	ROMBuilder rom;
	auto copyWord = [&](unsigned int source, unsigned int target) { rom.Word(0x33F9); rom.Long(source); rom.Long(target); }; // move.w source,target
	auto writeControl = [&](unsigned int value) { rom.Word(0x33FC); rom.Word(value); rom.Long(0xC00004); };                 // move.w #value,(C00004)
	rom.Increment(ram + StartCount);
	rom.WriteByte(0xA10009, 0x40);
	rom.WriteByte(0xA1000B, 0x40);
	for (unsigned int value : {0x8004u, 0x8144u, 0x8C81u, 0x8700u}) writeControl(value);
	for (unsigned int value : {0x80 | (ToneRegister & 0xF), ToneRegister >> 4, 0x90u}) rom.WriteByte(0xC00011, value);

	// The background color changes partway through each frame
	size_t loop = rom.GetPosition();
	rom.Increment(ram + LoopCount);
	rom.Word(0x23FC); rom.Long(0xC0000000); rom.Long(0xC00004); // move.l #$C0000000,(C00004)
	copyWord(ram + LoopCount, 0xC00000);
	rom.WriteByte(0xA10003, 0x40);
	rom.WriteByte(0xA10005, 0x40);
	rom.Wait(8);
	rom.CopyByte(0xA10003, ram + Port1Buttons);
	rom.CopyByte(0xA10005, ram + Port2Buttons);
	rom.WriteByte(0xA10003, 0);
	rom.Wait(8);
	rom.CopyByte(0xA10003, ram + Port1StartAndA);
	rom.CopyByte(0x200001, ram + LoadedSRAM);
	rom.WriteByte(0x200003, SRAMTestValue);
	rom.CopyByte(ram + WrittenByFrontend, ram + CopyOfWritten);
	rom.Wait(2000);
	rom.Jump(loop);
	rom.Save(path, "JUE", SRAMSize);
}

static uint64_t GetChecksum(const unsigned char* data, size_t size)
{
	uint64_t checksum = 0xCBF29CE484222325ull;
	for (size_t i = 0; i < size; ++i) checksum = (checksum ^ data[i]) * 0x100000001B3ull;
	return checksum;
}

// This doesn't compare pictures, because states don't keep the exact position in a line, so a few pixels can be different afterwards
static std::vector<uint64_t> RunAndGetRAMChecksums(Core& core, unsigned int count)
{
	std::vector<uint64_t> checksums;
	for (unsigned int i = 0; i < count; ++i)
	{
		core.run();
		checksums.push_back(GetChecksum((const unsigned char*)core.getMemory(RETRO_MEMORY_SYSTEM_RAM), RAMSize));
	}
	return checksums;
}

static unsigned int GetThreadCount()
{
	return (unsigned int)std::distance(std::filesystem::directory_iterator("/proc/self/task"), std::filesystem::directory_iterator());
}

static double GetMemoryUse()
{
	size_t total = 0, resident = 0;
	std::ifstream("/proc/self/statm") >> total >> resident;
	return (double)(resident * (size_t)sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
}

//----------------------------------------------------------------------------------------------------------------------
// Tests
//----------------------------------------------------------------------------------------------------------------------
static void TestSound(Core& core)
{
	// Skip the start, while the core is collecting enough sound to begin
	core.Run(60);
	frontend.sound.clear();
	const unsigned int frameCount = 1500;
	double samplesPerFrame = frontend.timing.timing.sample_rate / frontend.timing.timing.fps;
	for (unsigned int i = 0; i < frameCount; ++i)
	{
		size_t previousSize = frontend.sound.size();
		core.run();
		double samples = (double)((frontend.sound.size() - previousSize) / 2);
		CHECK(fabs(samples - samplesPerFrame) < 1.0);
	}
	size_t sampleCount = frontend.sound.size() / 2;
	CHECK(fabs((double)sampleCount - (samplesPerFrame * frameCount)) < 2.0);

	// The tone should continue without any gaps, and at the right frequency
	std::pair<std::vector<short>::iterator, std::vector<short>::iterator> range = std::minmax_element(frontend.sound.begin(), frontend.sound.end());
	int middle = (*range.first + *range.second) / 2;
	CHECK((*range.second - *range.first) > 1000);
	double period = 48000.0 / ToneFrequency;
	size_t firstRise = 0, lastRise = 0, riseCount = 0, wrongCount = 0;
	for (size_t i = 1; i < sampleCount; ++i)
	{
		CHECK(frontend.sound[i * 2] == frontend.sound[(i * 2) + 1]);
		if ((frontend.sound[(i - 1) * 2] < middle) && (frontend.sound[i * 2] >= middle))
		{
			if (riseCount == 0) firstRise = i;
			else if (fabs((double)(i - lastRise) - period) > 2.5) ++wrongCount;
			lastRise = i;
			++riseCount;
		}
	}
	double frequency = (48000.0 * (double)(riseCount - 1)) / (double)(lastRise - firstRise);
	printf("tone: %.3f Hz instead of %.3f Hz, %u of %u waves have the wrong length\n", frequency, ToneFrequency, (unsigned int)wrongCount, (unsigned int)riseCount);
	CHECK(wrongCount == 0);
	CHECK(fabs((frequency / ToneFrequency) - 1.0) < 0.001);
}

static void TestInput(Core& core)
{
	// The buttons are active low
	auto check = [&](unsigned int port, unsigned int button, unsigned int address, unsigned int mask)
	{
		frontend.buttons[port] = 1u << button;
		core.Run(3);
		CHECK((~core.ReadRAM(address) & 0x3F) == mask);
		frontend.buttons[port] = 0;
		core.Run(3);
		CHECK((~core.ReadRAM(address) & 0x3F & mask) == 0);
	};
	const std::pair<unsigned int, unsigned int> buttons[] = {{RETRO_DEVICE_ID_JOYPAD_UP, 0x01}, {RETRO_DEVICE_ID_JOYPAD_DOWN, 0x02}, {RETRO_DEVICE_ID_JOYPAD_LEFT, 0x04}, {RETRO_DEVICE_ID_JOYPAD_RIGHT, 0x08}, {RETRO_DEVICE_ID_JOYPAD_B, 0x10}, {RETRO_DEVICE_ID_JOYPAD_A, 0x20}};
	for (unsigned int type : {RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 0), RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 1)})
	{
		core.setController(0, type);
		core.setController(1, type);
		core.Run(3);
		for (const std::pair<unsigned int, unsigned int>& button : buttons)
		{
			check(0, button.first, Port1Buttons, button.second);
			check(1, button.first, Port2Buttons, button.second);
		}
	}

	// These are read while TH is low, when left and right are always pressed
	frontend.buttons[0] = (1u << RETRO_DEVICE_ID_JOYPAD_START) | (1u << RETRO_DEVICE_ID_JOYPAD_Y);
	core.Run(3);
	CHECK((core.ReadRAM(Port1StartAndA) & 0x30) == 0);
	frontend.buttons[0] = 0;
	core.Run(3);
	CHECK((core.ReadRAM(Port1StartAndA) & 0x30) == 0x30);

	core.setController(1, RETRO_DEVICE_NONE);
	frontend.buttons[1] = 0xFFFF;
	core.Run(3);
	CHECK((~core.ReadRAM(Port2Buttons) & 0x3F) == 0);
	frontend.buttons[1] = 0;
	core.setController(1, RETRO_DEVICE_JOYPAD);
}

static void TestStates(Core& core, const std::string& romPath)
{
	std::vector<unsigned char> state(core.getStateSize());
	core.Run(5);
	CHECK(core.saveState(state.data(), state.size()));
	std::vector<unsigned char> ram((unsigned char*)core.getMemory(RETRO_MEMORY_SYSTEM_RAM), (unsigned char*)core.getMemory(RETRO_MEMORY_SYSTEM_RAM) + RAMSize);
	std::vector<uint64_t> checksums = RunAndGetRAMChecksums(core, 20);
	CHECK(checksums.front() != checksums.back());
	CHECK(core.loadState(state.data(), state.size()));
	CHECK(memcmp(core.getMemory(RETRO_MEMORY_SYSTEM_RAM), ram.data(), RAMSize) == 0);
	CHECK(RunAndGetRAMChecksums(core, 20) == checksums);

	// The core could have been closed since the state was saved
	core.unloadGame();
	CHECK(core.Load(romPath));
	CHECK(core.loadState(state.data(), state.size()));
	CHECK(RunAndGetRAMChecksums(core, 20) == checksums);

	// A state which can't be used
	unsigned int errorCount = frontend.errorCount;
	CHECK(!core.saveState(state.data(), 100));
	CHECK(!core.loadState(state.data(), 100));
	std::fill(state.begin(), state.end(), (unsigned char)0xFF);
	CHECK(!core.loadState(state.data(), state.size()));
	CHECK(frontend.errorCount == errorCount + 3);
	core.Run(5);
}

static void TestMemory(Core& core, const std::string& romPath)
{
	CHECK(core.getMemorySize(RETRO_MEMORY_SYSTEM_RAM) == RAMSize);
	CHECK(core.getMemorySize(RETRO_MEMORY_SAVE_RAM) == SRAMSize);
	((unsigned char*)core.getMemory(RETRO_MEMORY_SYSTEM_RAM))[WrittenByFrontend ^ 1] = 0xA7;
	core.Run(3);
	CHECK(core.ReadRAM(CopyOfWritten) == 0xA7);

	// The frontend keeps the backup RAM, and gives it to the core before the first frame
	unsigned char* sram = (unsigned char*)core.getMemory(RETRO_MEMORY_SAVE_RAM);
	CHECK((sram[0] == 0xFF) && (sram[1] == SRAMTestValue));
	std::vector<unsigned char> savedSRAM(sram, sram + SRAMSize);
	savedSRAM[0] = 0x37;
	core.unloadGame();
	CHECK(core.getMemorySize(RETRO_MEMORY_SAVE_RAM) == 0);
	CHECK(core.Load(romPath));
	memcpy(core.getMemory(RETRO_MEMORY_SAVE_RAM), savedSRAM.data(), SRAMSize);
	core.Run(5);
	CHECK(core.ReadRAM(LoadedSRAM) == 0x37);

	// Resetting keeps both
	unsigned int startCount = core.ReadRAM(StartCount);
	core.reset();
	core.Run(5);
	CHECK(core.ReadRAM(StartCount) == ((startCount + 1) & 0xFF));
	CHECK(core.ReadRAM(LoadedSRAM) == 0x37);
	unsigned int loopCount = core.ReadRAM(LoopCount);
	core.Run(5);
	CHECK(core.ReadRAM(LoopCount) != loopCount);
	CHECK(core.ReadRAM(StartCount) == ((startCount + 1) & 0xFF));
}

static void TestOptions(Core& core)
{
	double ntsc = frontend.timing.timing.fps;
	unsigned int width = frontend.width, height = frontend.height, ntscHeight = 0;
	CHECK((ntsc > 59.8) && (ntsc < 60.0));
	unsigned int timingChanges = frontend.timingChanges;
	frontend.options["exodus_borders"] = "enabled";
	frontend.optionsChanged = true;
	core.Run(3);
	CHECK((frontend.width > width) && (frontend.height > height) && (frontend.timingChanges == timingChanges));
	ntscHeight = frontend.height;
	frontend.options["exodus_region"] = "E";
	frontend.optionsChanged = true;
	core.Run(3);
	CHECK((frontend.timingChanges == timingChanges + 1) && (frontend.timing.timing.fps > 49.6) && (frontend.timing.timing.fps < 49.8));
	CHECK(frontend.height > ntscHeight);
	frontend.options["exodus_region"] = "auto";
	frontend.options["exodus_borders"] = "disabled";
	frontend.optionsChanged = true;
	core.Run(3);
	CHECK((frontend.width == width) && (frontend.height == height) && (frontend.timing.timing.fps == ntsc));
}

// Loads the ROM with the plugins too, and checks that every picture is the same
static void CompareWithPlugins(Core& core, EmulatorHost& host, const std::string& path)
{
	CHECK(core.Load(path));
	if (!host.LoadROM(path))
	{
		printf("%s\n", host.GetErrorMessage().c_str());
		++failureCount;
		return;
	}
	Picture picture;
	bool pal = (host.GetActiveRegion() == "E") || (host.GetActiveRegion() == "JPAL");
	unsigned int wrongCount = 0;
	const unsigned int frameCount = 200;
	double coreTime = 0;
	for (unsigned int i = 0; i < frameCount; ++i)
	{
		bool changed;
		std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();
		core.run();
		coreTime += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - startTime).count();
		CHECK(host.RunFrame());
		picture.Update(host.GetVDP(), false, false, pal, changed);
		if (i == 0)
		{
			// The console starts partway through this picture. The VDP doesn't draw all of it, so it has some of what was in memory before.
			continue;
		}
		bool same = ((unsigned int)picture.GetWidth() == frontend.width) && ((unsigned int)picture.GetHeight() == frontend.height);
		for (size_t j = 0; same && (j < frontend.pixels.size()); ++j)
		{
			const unsigned char* pixel = (const unsigned char*)&picture.GetPixels()[j];
			same = (frontend.pixels[j] == (((uint32_t)pixel[0] << 16) | ((uint32_t)pixel[1] << 8) | pixel[2]));
		}
		wrongCount += same? 0: 1;
	}
	printf("%s: %u of %u pictures are different, %.1f ms a frame\n", std::filesystem::path(path).filename().c_str(), wrongCount, frameCount - 1, coreTime / frameCount);
	CHECK(wrongCount == 0);
	core.unloadGame();
}

static void TestLoading(const std::string& corePath, const std::string& romPath)
{
	const unsigned int repeatCount = 20;
	unsigned int threadCount = GetThreadCount();
	double firstMemoryUse = 0;
	for (unsigned int i = 0; i < repeatCount; ++i)
	{
		{
			Core core(corePath);
			CHECK(core.Load(romPath));
			core.Run(10);
			core.unloadGame();
		}
		CHECK(GetThreadCount() == threadCount);
		if (i == 4) firstMemoryUse = GetMemoryUse();
	}
	double growth = GetMemoryUse() - firstMemoryUse;
	printf("memory: %.1f MB after loading 5 times, and %.1f MB more after 20\n", firstMemoryUse, growth);
	CHECK(growth < 20.0);
}

//----------------------------------------------------------------------------------------------------------------------
int main(int argc, char** argv)
{
	std::wcout.setstate(std::ios_base::failbit);
	std::filesystem::path programDirectory = std::filesystem::canonical("/proc/self/exe").parent_path();
	std::string corePath = programDirectory.string() + "/exodus_libretro.so";
	char directoryTemplate[] = "/tmp/exodus-test-XXXXXX";
	std::string directory = mkdtemp(directoryTemplate);
	std::string romPath = directory + "/libretro.bin";
	WriteTestROM(romPath);
	std::vector<std::string> paths(argv + 1, argv + argc);

	if (paths.empty())
	{
		TestLoading(corePath, romPath);
		Core core(corePath);
		std::string wrongPath = directory + "/wrong.bin";
		std::ofstream(wrongPath) << "This isn't a ROM";
		CHECK(!core.Load(wrongPath));
		CHECK(core.Load(romPath));
		core.Run(10);
		CHECK(frontend.pictureCount > 0);
		TestSound(core);
		TestInput(core);
		TestStates(core, romPath);
		TestMemory(core, romPath);
		TestOptions(core);
		core.unloadGame();
		paths.push_back(romPath);
	}

	{
		Core core(corePath);
		EmulatorHost::Configuration configuration;
		configuration.pluginDirectory = programDirectory.string() + "/plugins";
		configuration.moduleDirectory = programDirectory.string() + "/Modules";
		configuration.enableBackupRAMFiles = false;
		configuration.enableThrottling = false;
		EmulatorHost host(configuration);
		if (!host.Start())
		{
			printf("%s\n", host.GetErrorMessage().c_str());
			return 1;
		}
		for (unsigned int port = 0; port < EmulatorHost::ControllerPortCount; ++port) host.SetControllerType(port, EmulatorHost::ControllerType::SixButton);
		for (const std::string& path : paths) CompareWithPlugins(core, host, std::filesystem::absolute(path).string());
	}

	std::filesystem::remove_all(directory);
	printf((failureCount == 0)? "All libretro tests passed\n": "%u libretro checks failed\n", failureCount);
	return (failureCount == 0)? 0: 1;
}
