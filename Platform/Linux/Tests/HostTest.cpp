// Checks that ROMs, controllers, regions, resets, states and backup RAM work through EmulatorHost. The ROM is generated here. It
// records everything it reads in the work RAM of the console, so that this can check it.
#include "../../Common/EmulatorHost.h"
#include "Memory/IMemory.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

typedef EmulatorHost::Button Button;
typedef EmulatorHost::ControllerType ControllerType;

static unsigned int failureCount = 0;
#define CHECK(condition) do { if (!(condition)) { ++failureCount; printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); } } while (false)

//----------------------------------------------------------------------------------------------------------------------
// Test ROM
//----------------------------------------------------------------------------------------------------------------------
// The layout of the results in work RAM. The first two apply to each controller port, with the second port 16 bytes later.
enum Result
{
	Buttons = 0x00,      // CBRLDU, with 1 for released
	StartAndA = 0x01,    // SA in bits 5 and 4
	ExtraButtons = 0x02, // MXYZ. This has the same value as Buttons on a 3 button controller.
	LoadedSRAM = 0x20,   // The contents of backup RAM when the ROM started
	WrittenSRAM = 0x28,  // The contents after writing to it
	Version = 0x30,      // The console's version register. Bit 7 is set outside Japan, and bit 6 is set for PAL.
	StartCount = 0x31,   // Increased each time the ROM starts
	LoopCount = 0x32
};

// These are spread out, as saving would go wrong if any address lines weren't connected
static const unsigned int SRAMSize = 0x2000;
static const unsigned int SRAMTestOffsets[] = {0, 1, 0x1FF, 0x200, 0x400, 0x1000, SRAMSize - 1};
static const unsigned int SRAMTestCount = sizeof(SRAMTestOffsets) / sizeof(SRAMTestOffsets[0]);
static unsigned char GetSRAMTestValue(unsigned int index) { return (unsigned char)(0x11 * (index + 1)); }

class ROMBuilder
{
public:
	void Word(unsigned int value) { _code.push_back((unsigned char)(value >> 8)); _code.push_back((unsigned char)value); }
	void Long(unsigned int value) { Word(value >> 16); Word(value & 0xFFFF); }
	void WriteByte(unsigned int address, unsigned int value) { Word(0x13FC); Word(value); Long(address); }           // move.b #value,address
	void CopyByte(unsigned int source, unsigned int target) { Word(0x13F9); Long(source); Long(target); }            // move.b source,target
	void Increment(unsigned int address) { Word(0x5239); Long(address); }                                            // addq.b #1,address
	void Wait(unsigned int count) { Word(0x303C); Word(count); Word(0x51C8); Word(0xFFFE); }                         // move.w #count,d0, then dbf d0
	void Jump(size_t position) { Word(0x4EF9); Long(0x200 + (unsigned int)position); }                               // jmp
	size_t GetPosition() const { return _code.size(); }

	void Save(const std::string& path, const char* region) const
	{
		std::vector<unsigned char> rom(0x20000, 0);
		auto setLong = [&](size_t address, unsigned int value) { for (size_t i = 0; i < 4; ++i) rom[address + i] = (unsigned char)(value >> (24 - (i * 8))); };
		setLong(0, 0xFFFE00);
		for (size_t i = 4; i < 0x100; i += 4) setLong(i, 0x200);
		memset(&rom[0x100], ' ', 0x100);
		memcpy(&rom[0x100], "SEGA MEGA DRIVE ", 16);
		memcpy(&rom[0x1B0], "RA\xF8\x20", 4);
		setLong(0x1B4, 0x200001);
		setLong(0x1B8, 0x200001 + ((SRAMSize - 1) * 2));
		memcpy(&rom[0x1F0], region, strlen(region));
		memcpy(&rom[0x200], _code.data(), _code.size());
		std::ofstream(path, std::ios::binary).write((const char*)rom.data(), (std::streamsize)rom.size());
	}

private:
	std::vector<unsigned char> _code;
};

static void WriteTestROM(const std::string& path, const char* region)
{
	const unsigned int ram = 0xFF0000;
	ROMBuilder rom;
	rom.Increment(ram + StartCount);
	for (unsigned int i = 0; i < SRAMTestCount; ++i) rom.CopyByte(0x200001 + (SRAMTestOffsets[i] * 2), ram + LoadedSRAM + i);
	for (unsigned int i = 0; i < SRAMTestCount; ++i) rom.WriteByte(0x200001 + (SRAMTestOffsets[i] * 2), GetSRAMTestValue(i));
	for (unsigned int i = 0; i < SRAMTestCount; ++i) rom.CopyByte(0x200001 + (SRAMTestOffsets[i] * 2), ram + WrittenSRAM + i);
	rom.WriteByte(0xA10009, 0x40);
	rom.WriteByte(0xA1000B, 0x40);

	size_t loop = rom.GetPosition();
	for (unsigned int port = 0; port < 2; ++port)
	{
		// A 6 button controller gives the extra buttons after TH has changed enough times
		unsigned int data = 0xA10003 + (port * 2);
		unsigned int results = ram + (port * 0x10);
		auto setTH = [&](bool state) { rom.WriteByte(data, state? 0x40: 0); rom.Wait(8); };
		setTH(true);
		rom.CopyByte(data, results + Buttons);
		setTH(false);
		rom.CopyByte(data, results + StartAndA);
		setTH(true);
		setTH(false);
		setTH(true);
		setTH(false);
		setTH(true);
		rom.CopyByte(data, results + ExtraButtons);
	}
	rom.CopyByte(0xA10001, ram + Version);
	rom.Increment(ram + LoopCount);
	rom.Wait(4000);
	rom.Jump(loop);
	rom.Save(path, region);
}

//----------------------------------------------------------------------------------------------------------------------
// Helpers
//----------------------------------------------------------------------------------------------------------------------
static unsigned int ReadRAM(EmulatorHost& host, unsigned int address)
{
	std::list<IDevice*> devices = host.GetSystem().GetLoadedDevices();
	for (IDevice* device : devices)
	{
		if (device->GetDeviceInstanceName().Get() == L"RAM")
		{
			IMemory* memory = dynamic_cast<IMemory*>(device);
			unsigned int value = memory->ReadMemoryEntry(address / 2);
			return ((address & 1) == 0)? ((value >> 8) & 0xFF): (value & 0xFF);
		}
	}
	return 0;
}

static void RunFor(EmulatorHost& host, unsigned int frameCount)
{
	unsigned int startToken = host.GetVDP().GetImageLastRenderedFrameToken();
	std::chrono::steady_clock::time_point endTime = std::chrono::steady_clock::now() + std::chrono::seconds(20);
	host.Run();
	while (((host.GetVDP().GetImageLastRenderedFrameToken() - startToken) < frameCount) && (std::chrono::steady_clock::now() < endTime))
	{
		host.SendButtonChanges();
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	host.Stop();
	CHECK((host.GetVDP().GetImageLastRenderedFrameToken() - startToken) >= frameCount);
}

// Returns a bit for each button which is pressed, in the order of the enumeration
static unsigned int ReadButtons(EmulatorHost& host, unsigned int port, bool sixButtons)
{
	unsigned int buttons = ~ReadRAM(host, (port * 0x10) + Buttons);
	unsigned int startAndA = ~ReadRAM(host, (port * 0x10) + StartAndA);
	unsigned int extraButtons = ~ReadRAM(host, (port * 0x10) + ExtraButtons);
	unsigned int result = (buttons & 0x0F) | ((startAndA & 0x10) != 0? 0x10: 0) | ((buttons & 0x10) << 1) | ((buttons & 0x20) << 1) | ((startAndA & 0x20) << 2);
	if (sixButtons)
	{
		result |= ((extraButtons & 0x04) != 0? 0x100: 0) | ((extraButtons & 0x02) != 0? 0x200: 0) | ((extraButtons & 0x01) != 0? 0x400: 0) | ((extraButtons & 0x08) != 0? 0x800: 0);
	}
	return result;
}

static bool CheckSRAM(EmulatorHost& host, unsigned int address, bool written)
{
	for (unsigned int i = 0; i < SRAMTestCount; ++i)
	{
		if (ReadRAM(host, address + i) != (written? GetSRAMTestValue(i): 0xFFu)) return false;
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
int main()
{
	std::wcout.setstate(std::ios_base::failbit);
	std::filesystem::path programDirectory = std::filesystem::canonical("/proc/self/exe").parent_path();
	char directoryTemplate[] = "/tmp/exodus-test-XXXXXX";
	std::string directory = std::string(mkdtemp(directoryTemplate)) + "/caf\xC3\xA9";
	std::filesystem::create_directory(directory);
	std::string romPath = directory + "/test & \"rom\".bin";
	WriteTestROM(romPath, "JUE");

	EmulatorHost::Configuration configuration;
	configuration.pluginDirectory = programDirectory.string() + "/plugins";
	configuration.moduleDirectory = programDirectory.string() + "/Modules";
	configuration.dataDirectory = directory + "/data";
	configuration.enableThrottling = false;

	// Each host has to be separate, but the plugins stay loaded
	EmulatorHost* host = new EmulatorHost(configuration);
	bool started = host->Start() && host->SetControllerType(0, ControllerType::SixButton) && host->SetControllerType(1, ControllerType::ThreeButton) && host->LoadROM(romPath);
	if (!started)
	{
		printf("%s\n", host->GetErrorMessage().c_str());
		return 1;
	}
	RunFor(*host, 10);

	// Backup RAM
	CHECK(CheckSRAM(*host, LoadedSRAM, false));
	CHECK(CheckSRAM(*host, WrittenSRAM, true));

	// Each button by itself, on each controller, and then combinations
	for (unsigned int port = 0; port < 2; ++port)
	{
		bool sixButtons = (port == 0);
		for (unsigned int i = 0; i < (sixButtons? 12u: 8u); ++i)
		{
			host->SetButtonState(port, (Button)i, true);
			RunFor(*host, 4);
			CHECK(ReadButtons(*host, port, sixButtons) == (1u << i));
			CHECK(ReadButtons(*host, 1 - port, !sixButtons) == 0);
			host->SetButtonState(port, (Button)i, false);
		}
	}
	RunFor(*host, 4);
	CHECK(ReadButtons(*host, 0, true) == 0);
	CHECK(ReadButtons(*host, 1, false) == 0);

	// Save a state while a button is held, and release it before loading the state. It shouldn't become stuck.
	std::string statePath = directory + "/states/test.zip";
	host->SetButtonState(0, Button::A, true);
	RunFor(*host, 4);
	unsigned int loopCount = ReadRAM(*host, LoopCount);
	CHECK(host->SaveState(statePath));
	host->SetButtonState(0, Button::A, false);
	RunFor(*host, 10);
	CHECK(ReadRAM(*host, LoopCount) != loopCount);
	CHECK(host->LoadState(statePath));
	CHECK(ReadRAM(*host, LoopCount) == loopCount);
	CHECK(ReadButtons(*host, 0, true) == (1u << (unsigned int)Button::A));
	RunFor(*host, 4);
	CHECK(ReadButtons(*host, 0, true) == 0);
	CHECK(!host->LoadState(directory + "/missing.zip"));

	// Change the type of controller while a ROM is loaded
	CHECK(host->SetControllerType(1, ControllerType::SixButton));
	host->SetButtonState(1, Button::Mode, true);
	RunFor(*host, 4);
	CHECK(ReadButtons(*host, 1, true) == (1u << (unsigned int)Button::Mode));
	host->SetButtonState(1, Button::Mode, false);
	CHECK(host->SetControllerType(1, ControllerType::None));
	RunFor(*host, 4);
	CHECK(ReadButtons(*host, 1, true) == 0);

	// Resets. The reset button keeps the contents of work RAM. Backup RAM is always kept.
	unsigned int startCount = ReadRAM(*host, StartCount);
	host->SoftReset();
	RunFor(*host, 20);
	CHECK(ReadRAM(*host, StartCount) == ((startCount + 1) & 0xFF));
	CHECK(CheckSRAM(*host, LoadedSRAM, true));
	CHECK(host->HardReset());
	RunFor(*host, 10);
	CHECK(CheckSRAM(*host, LoadedSRAM, true));

	// Regions
	static const struct { const char* header; const char* region; const char* active; unsigned int version; } regions[] = {
		{"JUE", "", "U", 0x80}, {"J", "", "J", 0x00}, {"E", "", "E", 0xC0}, {"U", "", "U", 0x80}, {"J", "E", "E", 0xC0}, {"E", "", "E", 0xC0}, {"JUE", "", "U", 0x80}};
	for (const auto& test : regions)
	{
		std::string path = directory + "/region.bin";
		WriteTestROM(path, test.header);
		host->SetRegion(test.region);
		CHECK(host->LoadROM(path));
		CHECK(host->GetActiveRegion() == test.active);
		RunFor(*host, 4);
		CHECK((ReadRAM(*host, Version) & 0xC0) == test.version);
	}

	// Files which can't be loaded leave the current ROM running
	CHECK(!host->LoadROM(directory + "/missing.bin"));
	std::ofstream(directory + "/small.bin") << "small";
	CHECK(!host->LoadROM(directory + "/small.bin"));
	CHECK(!host->LoadROM(directory));
	CHECK(host->IsROMLoaded() && (host->GetROMName() == "region.bin"));
	RunFor(*host, 4);

	// Load and unload many times, and check that backup RAM comes back from its file after everything is closed
	for (unsigned int i = 0; i < 20; ++i)
	{
		CHECK(host->LoadROM(romPath));
		RunFor(*host, 2);
		host->UnloadROM();
		CHECK(!host->IsROMLoaded());
	}
	host->Shutdown();
	host = new EmulatorHost(configuration);
	CHECK(host->Start() && host->LoadROM(romPath));

	// A state which is loaded before the system first runs shouldn't be lost
	CHECK(host->SetControllerType(0, ControllerType::SixButton) && host->SetControllerType(1, ControllerType::ThreeButton));
	CHECK(host->LoadState(statePath));
	RunFor(*host, 1);
	unsigned int loops = (ReadRAM(*host, LoopCount) - loopCount) & 0xFF;
	CHECK((loops > 0) && (loops < 30));
	CHECK(host->LoadROM(romPath));
	RunFor(*host, 10);
	CHECK(CheckSRAM(*host, LoadedSRAM, true));
	host->Shutdown();

	std::filesystem::remove_all(directoryTemplate);
	printf((failureCount == 0)? "All host tests passed\n": "%u host tests failed\n", failureCount);
	fflush(nullptr);
	_exit((failureCount == 0)? 0: 1);
}
