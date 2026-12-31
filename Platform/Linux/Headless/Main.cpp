// Runs a Mega Drive ROM without a user interface, saves the last picture, and reports the speed. This is a test of the emulation
// core on Linux, and an example of the least a host needs to provide. See Platform/Linux/Readme.md.
#include "../../Common/EmulatorHost.h"
#include "DataConversion/DataConversion.pkg"
#include "Stream/Stream.pkg"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

//----------------------------------------------------------------------------------------------------------------------
// Output
//----------------------------------------------------------------------------------------------------------------------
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

// Saves the last complete picture. After stopping at the end of a frame, that's the one which the VDP has just drawn.
static bool SavePicture(IS315_5313& vdp, const char* path, bool drawingPlane)
{
	unsigned int plane = drawingPlane? vdp.GetImageDrawingBufferPlaneNo(): vdp.GetImageCompletedBufferPlaneNo();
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
// freely on its own thread, so it usually goes slightly further. Otherwise, it advances by that many milliseconds at a time, or by
// one frame at a time if the step is negative.
static unsigned int RunFrames(EmulatorHost& host, unsigned int frameCount, double step, double timeout)
{
	ISystemGUIInterface& system = host.GetSystem();
	IS315_5313& vdp = host.GetVDP();
	double endTime = GetSeconds() + timeout;
	if (step < 0)
	{
		unsigned int framesDone = 0;
		while ((framesDone < frameCount) && (GetSeconds() < endTime) && host.RunFrame()) ++framesDone;
		return framesDone;
	}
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
		else if (argument == "--by-frame") step = -1;
		else if ((argument == "--audio") && ((i + 1) < argc)) audioPath = argv[++i];
		else if (argument == "--state") testState = true;
		else if (argument == "--verbose") verbose = true;
		else paths.push_back(argv[i]);
	}
	if (paths.size() != 2)
	{
		fprintf(stderr, "usage: exodus-headless [--frames count] [--step milliseconds | --by-frame] [--audio path] [--state] [--verbose] rom.bin picture.ppm\n");
		return 2;
	}

	// Load the console and the ROM. Everything the host writes goes in a temporary folder.
	char programPath[PATH_MAX] = {};
	char dataDirectory[] = "/tmp/exodus-headless-XXXXXX";
	if ((readlink("/proc/self/exe", programPath, sizeof(programPath) - 1) < 0) || (mkdtemp(dataDirectory) == nullptr))
	{
		perror("exodus-headless");
		return 1;
	}
	std::string programDirectory = std::filesystem::path(programPath).parent_path().string();
	std::vector<HeadlessAudioOutput*> audioOutputs; // These belong to the devices, which are never deleted
	EmulatorHost::Configuration configuration;
	configuration.pluginDirectory = programDirectory + "/plugins";
	configuration.moduleDirectory = programDirectory + "/Modules";
	configuration.dataDirectory = dataDirectory;
	configuration.enableBackupRAMFiles = false;
	configuration.enableThrottling = false;
	configuration.createAudioOutput = [&](unsigned int channelCount, unsigned int samplesPerSec)
	{
		std::string path = audioPath.empty()? std::string(): (audioPath + "." + std::to_string(audioOutputs.size() + 1) + ".wav");
		audioOutputs.push_back(new HeadlessAudioOutput(UTF8ToUTF16(path), channelCount, samplesPerSec));
		return audioOutputs.back();
	};
	EmulatorHost& host = *new EmulatorHost(configuration);
	bool loaded = host.Start() && host.LoadROM(std::filesystem::absolute(paths[0]).string());
	std::filesystem::remove_all(dataDirectory);
	if (verbose)
	{
		for (const std::string& message : host.GetLogMessages()) fprintf(stderr, "%s\n", message.c_str());
	}
	if (!loaded)
	{
		fprintf(stderr, "%s\n", host.GetErrorMessage().c_str());
		return 1;
	}
	ISystemGUIInterface& system = host.GetSystem();
	IS315_5313* vdp = &host.GetVDP();

	// The first frames are slower, so they aren't included in the reported speed
	const unsigned int warmUpFrames = 20;
	unsigned int framesDone = RunFrames(host, warmUpFrames, step, 60);
	double startTime = GetSeconds();
	unsigned int measuredFrames = (frameCount > framesDone)? RunFrames(host, frameCount - framesDone, step, 60): 0;
	double elapsedTime = GetSeconds() - startTime;
	framesDone += measuredFrames;
	bool result = SavePicture(*vdp, paths[1], step < 0) && (framesDone >= frameCount);

	// Check that a saved state gives the same picture as carrying on would have
	if (testState)
	{
		std::string statePath = std::string(paths[1]) + ".state.zip";
		double times[3] = {GetSeconds()};
		bool saved = system.SaveState(UTF8ToUTF16(statePath.c_str()), ISystemGUIInterface::FileType::ZIP, false);
		times[1] = GetSeconds();
		RunFrames(host, 30, (step != 0)? step: 5, 60);
		result = SavePicture(*vdp, (std::string(paths[1]) + ".continued.ppm").c_str(), step < 0) && result;
		double loadStart = GetSeconds();
		bool restored = system.LoadState(UTF8ToUTF16(statePath.c_str()), ISystemGUIInterface::FileType::ZIP, false);
		times[2] = GetSeconds();
		RunFrames(host, 30, (step != 0)? step: 5, 60);
		result = SavePicture(*vdp, (std::string(paths[1]) + ".restored.ppm").c_str(), step < 0) && result && saved && restored;
		fprintf(stderr, "state: saved %s in %.0f ms, loaded %s in %.0f ms\n", saved? "ok": "FAILED", (times[1] - times[0]) * 1000, restored? "ok": "FAILED", (times[2] - loadStart) * 1000);
	}

	for (HeadlessAudioOutput* output : audioOutputs) output->CloseFile();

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
