#ifndef __AUDIOSTREAM_H__
#define __AUDIOSTREAM_H__
#include "WindowsSupport/WindowsSupport.pkg"
#include "IAudioOutput.h"
#include <list>
#include <memory>
#include <vector>

class AudioStream
{
public:
	// Structures
	struct AudioBuffer;

	// Constructors
	AudioStream();
	~AudioStream();

	// Audio stream binding
	bool Open(unsigned int channelCount, unsigned int bitsPerSample, unsigned int samplesPerSec, unsigned int maxPendingSamples = 0, unsigned int minPlayingSamples = 0);
	void Close();

	// Sends all audio to the specified output from now on, instead of the default audio device for the system. The output is
	// deleted when the stream is closed. If a null pointer is supplied, this has no effect. When EXODUS_NO_WIN32 is defined
	// there is no default audio device, so nothing is played unless an output is provided.
	void SetOutput(IAudioOutput* output);

	// Buffer management functions
	AudioBuffer* CreateAudioBuffer(unsigned int sampleCount, unsigned int channelCount);
	void DeleteAudioBuffer(AudioBuffer* buffer);
	void PlayBuffer(AudioBuffer* buffer);

	// Sample rate conversion
	static void ConvertSampleRate(const std::vector<short>& sourceData, unsigned int sourceSampleCount, unsigned int channelCount, std::vector<short>& targetData, unsigned int targetSampleCount);

#ifndef EXODUS_NO_WIN32
private:
	// Constants
	static const unsigned int EventIndexShutdown = 0;
	static const unsigned int EventIndexPlayBuffer = 1;
	static const unsigned int EventIndexBufferDone = 2;

private:
	// Worker thread functions
	static DWORD WINAPI WorkerThread(LPVOID lpParameter);
	static void CALLBACK WaveOutCallback(HWAVEOUT hwo, UINT uMsg, DWORD_PTR dwInstance, DWORD dwParam1, DWORD dwParam2);

	// Buffer management functions
	void AddPendingBuffers(HWAVEOUT deviceHandle);
	bool AddPendingBuffer(HWAVEOUT deviceHandle, AudioBuffer* entry);
	void ClearCompletedBuffers(HWAVEOUT deviceHandle);
#endif

private:
	// Output which has been provided by the host, if any
	std::unique_ptr<IAudioOutput> _output;

	// Audio format settings
	unsigned int _channelCount;
#ifndef EXODUS_NO_WIN32
	unsigned int _bitsPerSample;
	unsigned int _samplesPerSec;
	unsigned int _maxPendingSamples;

	// Worker thread event information
	HANDLE _eventHandles[3];
	HANDLE _startupCompleteEventHandle;
	HANDLE _shutdownCompleteEventHandle;
	volatile bool _workerThreadRunning;

	// Audio buffer data
	CRITICAL_SECTION _waveMutex;
	unsigned int _minPlayingSamples;
	volatile unsigned int _currentPlayingSamples;
	std::list<AudioBuffer*> _pendingBuffers;
	std::list<AudioBuffer*> _playingBuffers;
	volatile unsigned int _completedBufferSlots;
#endif
};

#include "AudioStream.inl"
#endif
