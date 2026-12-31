// Checks that EmulatorHost::RunFrame runs exactly one frame. By itself, this uses a ROM which it generates. It can also compare
// 100 consecutive frames of other ROMs with the checksums in a file:
//   exodus-frame-test [--update] checksums.txt rom.bin...
// This also checks that running freely gives the same pictures.
#include "../../Common/EmulatorHost.h"
#include "TestROM.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

static const unsigned int ComparedFrames = 100;
static unsigned int failureCount = 0;
#define CHECK(condition) do { if (!(condition)) { ++failureCount; printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); } } while (false)

// Counts the samples from each device
class CountingAudioOutput :public IAudioOutput
{
public:
	virtual void PlaySamples(const short* samples, unsigned int frameCount) { sampleCount += frameCount; }
	std::atomic<unsigned long long> sampleCount{0};
};

//----------------------------------------------------------------------------------------------------------------------
// Helpers
//----------------------------------------------------------------------------------------------------------------------
// Includes the borders, as changes to the background color show there too. RunFrame returns before the end of the last border line is
// drawn, so this uses the previous picture, which is complete.
static uint64_t GetPictureChecksum(IS315_5313& vdp)
{
	uint64_t checksum = 0xCBF29CE484222325ull;
	auto add = [&](unsigned int value) { checksum = (checksum ^ value) * 0x100000001B3ull; };
	unsigned int plane = vdp.GetImageCompletedBufferPlaneNo();
	vdp.LockImageBufferData(plane);
	const unsigned char* pixels = vdp.GetImageBufferData(plane);
	for (unsigned int y = 0; y < vdp.GetImageBufferLineCount(plane); ++y)
	{
		unsigned int width = vdp.GetImageBufferLineWidth(plane, y);
		add(width);
		for (unsigned int x = 0; x < width; ++x)
		{
			const unsigned char* pixel = pixels + (((y * IS315_5313::ImageBufferWidth) + x) * 4);
			add(pixel[0] | ((unsigned int)pixel[1] << 8) | ((unsigned int)pixel[2] << 16));
		}
	}
	vdp.UnlockImageBufferData(plane);
	return checksum;
}

// Returns the red level if the whole picture is one color, or -1
static int GetPictureLevel(IS315_5313& vdp)
{
	unsigned int plane = vdp.GetImageDrawingBufferPlaneNo();
	unsigned int startX, endX, startY, endY;
	vdp.LockImageBufferData(plane);
	vdp.GetImageBufferActiveScanPosY(plane, startY, endY);
	const unsigned char* pixels = vdp.GetImageBufferData(plane);
	int level = -1;
	bool same = (endY > startY);
	for (unsigned int y = startY; y < endY; ++y)
	{
		vdp.GetImageBufferActiveScanPosX(plane, y, startX, endX);
		for (unsigned int x = startX; x < endX; ++x)
		{
			int red = pixels[((y * IS315_5313::ImageBufferWidth) + x) * 4];
			level = (level < 0)? red: level;
			same = same && (red == level);
		}
	}
	vdp.UnlockImageBufferData(plane);
	return same? level: -1;
}

// Changes the background color during each vertical blank, going through the 8 levels of red
static void WriteTestROM(const std::string& path, const char* region, unsigned int mode2 = 0x24, unsigned int mode4 = 0x81)
{
	ROMBuilder rom;
	auto writeControl = [&](unsigned int value) { rom.Word(0x33FC); rom.Word(value); rom.Long(0xC00004); }; // move.w #value,(C00004)
	rom.Jump(0x40);
	while (rom.GetPosition() < 0x20) rom.Word(0x4E71);

	// Interrupt handler, at 0x220
	rom.Word(0x5441);                                                              // addq.w #2,d1
	rom.Word(0x0241); rom.Word(0x000E);                                            // andi.w #$E,d1
	rom.Word(0x23FC); rom.Long(0xC0000000); rom.Long(0xC00004);                    // move.l #$C0000000,(C00004)
	rom.Word(0x33C1); rom.Long(0xC00000);                                          // move.w d1,(C00000)
	rom.Word(0x4E73);                                                              // rte
	while (rom.GetPosition() < 0x40) rom.Word(0x4E71);

	rom.Word(0x7200);                                                              // moveq #0,d1
	writeControl(0x8004);
	writeControl(0x8104); // Mode 5, which the later registers need. The display stays off, so everything is the background color.
	writeControl(0x8F02);
	writeControl(0x8C00 | mode4);
	writeControl(0x8700);
	writeControl(0x8100 | mode2);                                                  // Vertical interrupts on
	rom.Word(0x46FC); rom.Word(0x2000);                                            // move.w #$2000,sr
	rom.Jump(rom.GetPosition());
	rom.Save(path, region, 0, 0x220);
}

//----------------------------------------------------------------------------------------------------------------------
static bool Start(EmulatorHost& host, const std::string& path)
{
	if (!host.LoadROM(path))
	{
		printf("%s\n", host.GetErrorMessage().c_str());
		++failureCount;
		return false;
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
static void TestGeneratedROM(EmulatorHost& host, const std::string& directory, const char* region, double framesPerSecond, std::vector<CountingAudioOutput*>& audioOutputs)
{
	std::string path = directory + "/frame.bin";
	std::string statePath = directory + "/frame.zip";
	WriteTestROM(path, region);
	CHECK(!host.RunFrame());
	if (!Start(host, path)) return;
	IS315_5313& vdp = host.GetVDP();
	for (unsigned int i = 0; i < 10; ++i) CHECK(host.RunFrame());

	// Each picture should be the next color. If a frame was skipped, repeated or only partly drawn, it won't be.
	std::vector<int> levels;
	for (unsigned int i = 0; i < 8; ++i)
	{
		CHECK(host.RunFrame() && !host.IsRunning());
		levels.push_back(GetPictureLevel(vdp));
	}
	for (unsigned int i = 0; i < 8; ++i)
	{
		CHECK(levels[i] >= 0);
		for (unsigned int j = 0; j < i; ++j) CHECK(levels[i] != levels[j]);
	}
	unsigned int frame = 0;
	auto runFrames = [&](unsigned int count)
	{
		unsigned int wrongCount = 0;
		for (unsigned int i = 0; i < count; ++i, ++frame) wrongCount += (host.RunFrame() && (GetPictureLevel(vdp) == levels[frame % 8]))? 0: 1;
		CHECK(wrongCount == 0);
	};

	// No sound should be lost or late. Each device makes its samples in groups, so a few can be left over.
	std::vector<unsigned long long> sampleCounts;
	for (CountingAudioOutput* output : audioOutputs) sampleCounts.push_back(output->sampleCount);
	const unsigned int audioFrames = 400;
	runFrames(audioFrames);
	CHECK(!audioOutputs.empty());
	for (size_t i = 0; i < audioOutputs.size(); ++i)
	{
		double expected = (audioFrames * 48000.0) / framesPerSecond;
		double count = (double)(audioOutputs[i]->sampleCount - sampleCounts[i]);
		if ((count < (expected - 1500)) || (count > (expected + 1500)))
		{
			printf("%s: output %u made %.0f samples in %u frames instead of %.0f\n", region, (unsigned int)i, count, audioFrames, expected);
			++failureCount;
		}
	}

	// Everything which needs the threads to stop should work between frames, and shouldn't lose any
	host.GetSystem().StopSystem();
	runFrames(8);
	CHECK(host.SaveState(statePath));
	runFrames(5);
	CHECK(host.LoadState(statePath));
	frame -= 5;
	runFrames(8);
	std::vector<IProcessor*> processors = host.GetProcessors();
	for (IProcessor* processor : processors) host.StepInto(*processor);
	runFrames(8);

	// Stopping partway through a frame, and then running the rest of it
	host.GetSystem().ExecuteSystemStep(5000000.0);
	runFrames(8);

	// Running freely in between. It can stop anywhere, so find which color it reached.
	host.Run();
	usleep(50000);
	host.Stop();
	CHECK(host.RunFrame());
	frame = 0;
	while ((frame < 8) && (levels[frame] != GetPictureLevel(vdp))) ++frame;
	CHECK(frame < 8);
	++frame;
	runFrames(8);

	// A breakpoint should stop it in the interrupt handler, once in each frame
	IProcessor* processor = nullptr;
	for (IProcessor* entry : processors)
	{
		if (entry->GetDevice()->GetDeviceInstanceName().Get() == L"Main 68000") processor = entry;
	}
	CHECK(processor != nullptr);
	if (processor != nullptr)
	{
		IBreakpoint* breakpoint = processor->CreateBreakpoint();
		processor->LockBreakpoint(breakpoint);
		breakpoint->SetEnabled(true);
		breakpoint->SetBreakEvent(true);
		breakpoint->SetLocationConditionData1(0x220);
		processor->UnlockBreakpoint(breakpoint);
		for (unsigned int i = 0; i < 4; ++i)
		{
			CHECK(!host.RunFrame());
			CHECK(processor->GetCurrentPC() == 0x220);
			CHECK(host.RunFrame() && (GetPictureLevel(vdp) == levels[frame % 8]));
			++frame;
		}
		processor->DeleteBreakpoint(breakpoint);
		runFrames(8);
	}

	CHECK(host.HardReset());
	CHECK(host.RunFrame());
	host.UnloadROM();
	CHECK(!host.RunFrame());
}

//----------------------------------------------------------------------------------------------------------------------
// The VDP's modes change where a frame ends. The 240 line mode on an NTSC console never outputs a real vsync.
static void TestModes(EmulatorHost& host, const std::string& directory)
{
	static const struct { const char* name; unsigned int mode2; unsigned int mode4; } modes[] = {
		{"224 lines", 0x24, 0x81}, {"240 lines", 0x2C, 0x81}, {"interlaced", 0x24, 0x83}, {"interlaced at double resolution", 0x24, 0x87}, {"240 lines interlaced", 0x2C, 0x87}, {"256 pixels", 0x24, 0x00}};
	std::string path = directory + "/mode.bin";
	for (const char* region : {"U", "E"})
	{
		for (const auto& mode : modes)
		{
			WriteTestROM(path, region, mode.mode2, mode.mode4);
			if (!Start(host, path)) continue;
			for (unsigned int i = 0; i < 4; ++i) host.RunFrame();
			std::vector<int> levels;
			unsigned int wrongCount = 0;
			for (unsigned int i = 0; i < 24; ++i)
			{
				wrongCount += host.RunFrame()? 0: 1;
				levels.push_back(GetPictureLevel(host.GetVDP()));
				bool repeated = (i > 0) && (levels[i] == levels[i - 1]);
				wrongCount += ((levels[i] < 0) || repeated || ((i >= 8) && (levels[i] != levels[i - 8])))? 1: 0;
			}
			if (wrongCount > 0)
			{
				printf("%s, %s: %u frames were wrong\n", region, mode.name, wrongCount);
				++failureCount;
			}
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
static void TestButtons(EmulatorHost& host, const std::string& directory)
{
	// Copy the buttons to the background color. They should have an effect in the frame after the change.
	ROMBuilder rom;
	auto writeControl = [&](unsigned int value) { rom.Word(0x33FC); rom.Word(value); rom.Long(0xC00004); };
	rom.WriteByte(0xA10009, 0x40);
	rom.WriteByte(0xA10003, 0x40);
	writeControl(0x8004);
	writeControl(0x8104); // Mode 5, which the later registers need. The display stays off, so everything is the background color.
	writeControl(0x8F02);
	writeControl(0x8C81);
	writeControl(0x8700);
	size_t loop = rom.GetPosition();
	rom.Word(0x1239); rom.Long(0xA10003);                       // move.b (A10003),d1
	rom.Word(0x0241); rom.Word(0x000E);                         // andi.w #$E,d1, for down, left and right
	rom.Word(0x23FC); rom.Long(0xC0000000); rom.Long(0xC00004); // move.l #$C0000000,(C00004)
	rom.Word(0x33C1); rom.Long(0xC00000);                       // move.w d1,(C00000)
	rom.Jump(loop);
	std::string path = directory + "/buttons.bin";
	rom.Save(path, "JUE");
	CHECK(host.SetControllerType(0, EmulatorHost::ControllerType::ThreeButton));
	host.SetButtonState(0, EmulatorHost::Button::Down, true);
	if (!Start(host, path)) return;
	for (unsigned int i = 0; i < 5; ++i) CHECK(host.RunFrame());
	int pressedLevel = GetPictureLevel(host.GetVDP());
	host.SetButtonState(0, EmulatorHost::Button::Down, false);
	CHECK(host.RunFrame());
	int releasedLevel = GetPictureLevel(host.GetVDP());
	CHECK((pressedLevel >= 0) && (releasedLevel > pressedLevel));
	for (unsigned int i = 0; i < 10; ++i)
	{
		host.SetButtonState(0, EmulatorHost::Button::Down, (i % 2) == 0);
		CHECK(host.RunFrame() && (GetPictureLevel(host.GetVDP()) == (((i % 2) == 0)? pressedLevel: releasedLevel)));
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Running by frame should give exactly the same emulation as running freely, which works out the length of each timeslice by itself.
// The first pictures can include parts which have never been drawn, so they aren't compared.
static void CompareWithRunningFreely(EmulatorHost& host, const std::string& path)
{
	const unsigned int firstPicture = 4;
	const unsigned int pictureCount = 150;
	IS315_5313& vdp = host.GetVDP();
	for (const char* region : {"U", "E"})
	{
		host.SetRegion(region);
		if (!Start(host, path)) continue;
		unsigned int startToken = vdp.GetImageLastRenderedFrameToken();
		std::map<unsigned int, uint64_t> checksums;
		for (unsigned int i = 0; i < pictureCount; ++i)
		{
			CHECK(host.RunFrame());
			checksums[vdp.GetImageLastRenderedFrameToken() - startToken] = GetPictureChecksum(vdp);
		}

		// Some pictures can be missed if this program doesn't get to run in time, but most shouldn't be
		if (!Start(host, path)) continue;
		startToken = vdp.GetImageLastRenderedFrameToken();
		unsigned int comparedCount = 0;
		unsigned int differentCount = 0;
		unsigned int lastPicture = 0;
		host.SetThrottling(true);
		host.Run();
		while (host.IsRunning() && (lastPicture < (pictureCount - 1)))
		{
			unsigned int picture = vdp.GetImageLastRenderedFrameToken() - startToken;
			if (picture != lastPicture)
			{
				uint64_t checksum = GetPictureChecksum(vdp);
				if ((picture >= firstPicture) && (checksums.count(picture) != 0) && ((vdp.GetImageLastRenderedFrameToken() - startToken) == picture))
				{
					++comparedCount;
					differentCount += (checksum != checksums[picture])? 1: 0;
				}
				lastPicture = picture;
			}
			usleep(300);
		}
		host.Stop();
		host.SetThrottling(false);
		if ((differentCount > 0) || (comparedCount < (pictureCount / 2)))
		{
			printf("%s, %s: %u of %u pictures were different from running freely\n", std::filesystem::path(path).stem().string().c_str(), region, differentCount, comparedCount);
			++failureCount;
		}
	}
	host.SetRegion("");
}

//----------------------------------------------------------------------------------------------------------------------
// Each line of the file has the name of a ROM, a range of frames, and the checksum of the picture in all of them
static void CompareROMs(EmulatorHost& host, const std::string& checksumPath, const std::vector<std::string>& paths, bool update)
{
	std::map<std::string, std::vector<std::string>> expected;
	std::ifstream input(checksumPath);
	std::string line;
	while (!update && std::getline(input, line))
	{
		std::istringstream stream(line);
		std::string name, checksum;
		unsigned int first, last;
		if (stream >> name >> first >> last >> checksum) expected[name].resize(last + 1, checksum);
	}

	std::ofstream output;
	if (update) output.open(checksumPath);
	for (const std::string& path : paths)
	{
		std::string name = std::filesystem::path(path).stem().string();
		if (!Start(host, std::filesystem::absolute(path).string())) continue;
		std::vector<std::string> checksums(1);
		for (unsigned int i = 0; i < 3; ++i) CHECK(host.RunFrame()); // Drawn before every buffer has been used
		for (unsigned int i = 1; i <= ComparedFrames; ++i)
		{
			CHECK(host.RunFrame());
			char checksum[17];
			snprintf(checksum, sizeof(checksum), "%016llx", (unsigned long long)GetPictureChecksum(host.GetVDP()));
			checksums.push_back(checksum);
		}
		if (update)
		{
			for (unsigned int first = 1, i = 1; i <= ComparedFrames; ++i)
			{
				if ((i == ComparedFrames) || (checksums[i + 1] != checksums[i]))
				{
					output << name << ' ' << first << ' ' << i << ' ' << checksums[i] << '\n';
					first = i + 1;
				}
			}
			continue;
		}
		const std::vector<std::string>& expectedChecksums = expected[name];
		unsigned int differentCount = 0;
		for (unsigned int i = 1; i <= ComparedFrames; ++i) differentCount += ((i >= expectedChecksums.size()) || (checksums[i] != expectedChecksums[i]))? 1: 0;
		if (differentCount > 0)
		{
			printf("%s: %u of %u frames were different\n", name.c_str(), differentCount, ComparedFrames);
			++failureCount;
		}
		CompareWithRunningFreely(host, std::filesystem::absolute(path).string());
	}
}

//----------------------------------------------------------------------------------------------------------------------
int main(int argc, char** argv)
{
	std::wcout.setstate(std::ios_base::failbit);
	bool update = (argc > 1) && (strcmp(argv[1], "--update") == 0);
	std::vector<std::string> paths(argv + (update? 2: 1), argv + argc);

	std::filesystem::path programDirectory = std::filesystem::canonical("/proc/self/exe").parent_path();
	char directoryTemplate[] = "/tmp/exodus-test-XXXXXX";
	std::string directory = mkdtemp(directoryTemplate);
	std::vector<CountingAudioOutput*> audioOutputs; // These belong to the devices, which are never deleted
	EmulatorHost::Configuration configuration;
	configuration.pluginDirectory = programDirectory.string() + "/plugins";
	configuration.moduleDirectory = programDirectory.string() + "/Modules";
	configuration.dataDirectory = directory + "/data";
	configuration.enableBackupRAMFiles = false;
	configuration.enableThrottling = false;
	configuration.createAudioOutput = [&](unsigned int channelCount, unsigned int samplesPerSec) { audioOutputs.push_back(new CountingAudioOutput()); return audioOutputs.back(); };
	EmulatorHost* host = new EmulatorHost(configuration);
	if (!host->Start())
	{
		printf("%s\n", host->GetErrorMessage().c_str());
		return 1;
	}
	if (paths.empty())
	{
		TestGeneratedROM(*host, directory, "JUE", 59.92, audioOutputs);
		TestGeneratedROM(*host, directory, "E", 49.70, audioOutputs);
		TestModes(*host, directory);
		CompareWithRunningFreely(*host, directory + "/mode.bin");
		TestButtons(*host, directory);
	}
	else
	{
		CompareROMs(*host, paths[0], std::vector<std::string>(paths.begin() + 1, paths.end()), update);
	}
	host->Shutdown();

	std::filesystem::remove_all(directoryTemplate);
	printf((failureCount == 0)? "All frame tests passed\n": "%u frame tests failed\n", failureCount);
	fflush(nullptr);
	_exit((failureCount == 0)? 0: 1);
}
