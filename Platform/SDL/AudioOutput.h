// Plays the audio from one device. SDL mixes the devices together.
#ifndef __AUDIOOUTPUT_H__
#define __AUDIOOUTPUT_H__
#include "AudioStream/IAudioOutput.h"
#include <SDL3/SDL.h>
#include <atomic>

class AudioOutput :public IAudioOutput
{
public:
	AudioOutput(unsigned int channelCount, unsigned int samplesPerSec);
	virtual ~AudioOutput();
	virtual void PlaySamples(const short* samples, unsigned int frameCount);

	// The volume applies to all devices. It's from 0 to 1.
	static void SetVolume(float volume);

private:
	static std::atomic<float> _volume;
	SDL_AudioStream* _stream;
	int _bytesPerFrame;
	int _targetFrames;
	double _averageQueuedFrames;
};

#endif
