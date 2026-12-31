// Mixes the sound of every device in the console into one stereo output, with a fixed number of samples for each frame
#ifndef __AUDIOMIXER_H__
#define __AUDIOMIXER_H__
#include "AudioStream/IAudioOutput.h"
#include <memory>
#include <mutex>
#include <vector>

class AudioMixer
{
public:
	// Creates the output for a device. This belongs to the device, and either of them can be deleted first. Every output uses the same
	// sample rate.
	IAudioOutput* CreateOutput(unsigned int channelCount);

	// Replaces the contents of samples with the next part of the sound, which has a left and right sample for each frame of audio
	void Mix(unsigned int frameCount, std::vector<short>& samples);

private:
	// The sound from one device which hasn't been used yet
	struct Source
	{
		std::mutex mutex;
		unsigned int channelCount = 0;
		std::vector<short> samples;
		double position = 0;
		double speedCorrection = 0;
		bool playing = false;
	};
	class Output;

private:
	static void MixSource(Source& source, unsigned int frameCount, std::vector<int>& mix);

private:
	std::vector<std::shared_ptr<Source>> _sources;
};

#endif
