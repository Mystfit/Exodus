// These replace the functions which start and add to an audio queue, so that failures can be simulated.
#include "Common.h"
#include "Test.h"
#include <AudioToolbox/AudioToolbox.h>
#include <dlfcn.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

static int enqueueFailures = 0;
static int startFailures = 0;
static std::atomic<int> completedBuffers(0);

extern "C" OSStatus AudioQueueEnqueueBuffer(AudioQueueRef queue, AudioQueueBufferRef buffer, UInt32 packetCount, const AudioStreamPacketDescription* packets)
{
	if (enqueueFailures > 0) { --enqueueFailures; return kAudioQueueErr_InvalidDevice; }
	static auto original = (decltype(&AudioQueueEnqueueBuffer))dlsym(RTLD_NEXT, "AudioQueueEnqueueBuffer");
	return original(queue, buffer, packetCount, packets);
}

extern "C" OSStatus AudioQueueStart(AudioQueueRef queue, const AudioTimeStamp* startTime)
{
	if (startFailures > 0) { --startFailures; return kAudioQueueErr_CannotStart; }
	static auto original = (decltype(&AudioQueueStart))dlsym(RTLD_NEXT, "AudioQueueStart");
	return original(queue, startTime);
}

static void CALLBACK WaveCallback(HWAVEOUT, UINT message, DWORD_PTR, DWORD, DWORD) { if (message == WOM_DONE) ++completedBuffers; }

namespace {
struct Output
{
	Output()
	{
		completedBuffers = 0;
		WAVEFORMATEX format = {};
		format.wFormatTag = WAVE_FORMAT_PCM;
		format.nChannels = 2;
		format.nSamplesPerSec = 48000;
		format.wBitsPerSample = 16;
		format.nBlockAlign = 4;
		format.nAvgBytesPerSec = 48000 * 4;
		opened = (waveOutOpen(&device, WAVE_MAPPER, &format, (DWORD_PTR)WaveCallback, 0, CALLBACK_FUNCTION) == MMSYSERR_NOERROR);
	}
	~Output() { waveOutReset(device); waveOutClose(device); }
	MMRESULT Write(WAVEHDR& header)
	{
		header = {};
		header.lpData = (LPSTR)silence.data();
		header.dwBufferLength = (DWORD)silence.size();
		waveOutPrepareHeader(device, &header, sizeof(header));
		return waveOutWrite(device, &header, sizeof(header));
	}
	bool WaitForBuffers(int count)
	{
		for (int i = 0; (i < 500) && (completedBuffers < count); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
		return (completedBuffers == count);
	}
	HWAVEOUT device = nullptr;
	bool opened;
	std::vector<char> silence = std::vector<char>(4800 * 4);
};
}

static void CheckPlayback(Output& output)
{
	WAVEHDR headers[2];
	for (WAVEHDR& header : headers) CHECK(output.Write(header) == MMSYSERR_NOERROR);
	CHECK(output.WaitForBuffers(2));
	for (WAVEHDR& header : headers) CHECK((header.dwFlags & (WHDR_DONE | WHDR_INQUEUE)) == WHDR_DONE);
}

TEST(BuffersArePlayed)
{
	Output output;
	CHECK(output.opened);
	CheckPlayback(output);
}

TEST(PlaybackRecoversAfterEnqueueFails)
{
	Output output;
	WAVEHDR header;
	enqueueFailures = 1;
	CHECK(output.Write(header) != MMSYSERR_NOERROR);
	CHECK((header.dwFlags & WHDR_INQUEUE) == 0);
	CheckPlayback(output);
}

TEST(PlaybackRecoversAfterStartFails)
{
	Output output;
	startFailures = 20;
	for (int i = 0; i < 20; ++i)
	{
		WAVEHDR header;
		CHECK(output.Write(header) != MMSYSERR_NOERROR);
		CHECK((header.dwFlags & WHDR_INQUEUE) == 0);
	}
	CHECK(completedBuffers == 0);
	CheckPlayback(output);
}
