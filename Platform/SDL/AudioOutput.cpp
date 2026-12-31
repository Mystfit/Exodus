#include "AudioOutput.h"
#include <algorithm>
#include <vector>

// The amount of audio to keep waiting. The system generates audio in bursts of 20ms, so this can't be much shorter.
static const int TargetMilliseconds = 60;

// The most the speed of the audio can be changed by, to follow the difference between the clocks. This can't be heard.
static const double MaximumSpeedChange = 0.005;

std::atomic<float> AudioOutput::_volume(1.0f);

//----------------------------------------------------------------------------------------------------------------------
AudioOutput::AudioOutput(unsigned int channelCount, unsigned int samplesPerSec)
{
	SDL_AudioSpec format = {SDL_AUDIO_S16, (int)channelCount, (int)samplesPerSec};
	_bytesPerFrame = SDL_AUDIO_FRAMESIZE(format);
	_targetFrames = ((int)samplesPerSec * TargetMilliseconds) / 1000;
	_averageQueuedFrames = _targetFrames;

	// This fails if there isn't an audio device. In that case, there's no sound.
	_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, nullptr, nullptr);
	if (_stream == nullptr)
	{
		SDL_Log("Could not play audio: %s", SDL_GetError());
		return;
	}
	SDL_ResumeAudioStreamDevice(_stream);
}

//----------------------------------------------------------------------------------------------------------------------
AudioOutput::~AudioOutput()
{
	SDL_DestroyAudioStream(_stream);
}

//----------------------------------------------------------------------------------------------------------------------
void AudioOutput::SetVolume(float volume)
{
	_volume = volume;
}

//----------------------------------------------------------------------------------------------------------------------
void AudioOutput::PlaySamples(const short* samples, unsigned int frameCount)
{
	if (_stream == nullptr)
	{
		return;
	}
	int queuedFrames = SDL_GetAudioStreamQueued(_stream) / _bytesPerFrame;
	if (queuedFrames < (_targetFrames / 10))
	{
		// We've either just started, or the system isn't running fast enough. Wait a little before continuing, or there would be
		// another gap straight away. Note that SDL keeps a few samples when it changes the speed, so this never reaches 0.
		std::vector<unsigned char> silence((size_t)((_targetFrames - queuedFrames) * _bytesPerFrame), 0);
		SDL_PutAudioStreamData(_stream, silence.data(), (int)silence.size());
		_averageQueuedFrames = _targetFrames;
	}
	else if (queuedFrames > (_targetFrames * 3))
	{
		// The system is running faster than normal, so leave some of the audio out
		return;
	}

	// The clock which controls the system never matches the one in the audio device exactly. Without this, audio would slowly build
	// up or run out. The full change is used once the error reaches a quarter of the target, as the bursts would otherwise use up
	// what's left before the speed has changed enough.
	_averageQueuedFrames += (queuedFrames - _averageQueuedFrames) * 0.02;
	double error = (_averageQueuedFrames - _targetFrames) / _targetFrames;
	SDL_SetAudioStreamFrequencyRatio(_stream, (float)(1.0 + (std::clamp(error * 4.0, -1.0, 1.0) * MaximumSpeedChange)));
	SDL_SetAudioStreamGain(_stream, _volume);
	SDL_PutAudioStreamData(_stream, samples, (int)frameCount * _bytesPerFrame);
}
