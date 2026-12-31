#include "AudioMixer.h"
#include <algorithm>
#include <math.h>
#include <stddef.h>

// Each device makes its sound in groups of up to 1/60 of a second, which don't start at the same time as a frame. Keeping about this
// many samples waiting means there's always enough for the next frame.
static const double TargetFrames = 1500;

// If there's more than this waiting, some of it is left out
static const double MaximumFrames = TargetFrames * 4;

// Devices round down the number of samples in each group, so they make up to 0.2% less sound than they should, and the amount is
// different for each one. These control how quickly the speed is changed to make up for that. They're slow enough that the groups
// don't change the speed by an amount which can be heard.
static const double SpeedChangePerFrame = 4.2e-6;
static const double SpeedCorrectionPerFrame = 3.5e-9;
static const double MaximumSpeedChange = 0.005;

// Calculating a sample uses one before its position, and two after
static const size_t FramesBefore = 1;
static const size_t FramesAfter = 2;

//----------------------------------------------------------------------------------------------------------------------
// Output for a device
//----------------------------------------------------------------------------------------------------------------------
class AudioMixer::Output :public IAudioOutput
{
public:
	Output(const std::shared_ptr<Source>& source) :_source(source) { }
	virtual void PlaySamples(const short* samples, unsigned int frameCount)
	{
		std::lock_guard<std::mutex> lock(_source->mutex);
		_source->samples.insert(_source->samples.end(), samples, samples + ((size_t)frameCount * _source->channelCount));
	}

private:
	std::shared_ptr<Source> _source;
};

//----------------------------------------------------------------------------------------------------------------------
IAudioOutput* AudioMixer::CreateOutput(unsigned int channelCount)
{
	std::shared_ptr<Source> source = std::make_shared<Source>();
	source->channelCount = channelCount;
	source->position = (double)FramesBefore;
	_sources.push_back(source);
	return new Output(source);
}

//----------------------------------------------------------------------------------------------------------------------
// Mixing functions
//----------------------------------------------------------------------------------------------------------------------
void AudioMixer::Mix(unsigned int frameCount, std::vector<short>& samples)
{
	std::vector<int> mix((size_t)frameCount * 2, 0);
	for (const std::shared_ptr<Source>& source : _sources)
	{
		MixSource(*source, frameCount, mix);
	}
	samples.resize(mix.size());
	std::transform(mix.begin(), mix.end(), samples.begin(), [](int value) { return (short)std::clamp(value, -32768, 32767); });
}

//----------------------------------------------------------------------------------------------------------------------
void AudioMixer::MixSource(Source& source, unsigned int frameCount, std::vector<int>& mix)
{
	std::lock_guard<std::mutex> lock(source.mutex);
	double sourceFrameCount = (double)(source.samples.size() / source.channelCount);
	double waitingFrames = sourceFrameCount - source.position;
	if (waitingFrames > MaximumFrames)
	{
		source.position += waitingFrames - TargetFrames;
		waitingFrames = TargetFrames;
	}
	if (!source.playing && (waitingFrames < TargetFrames))
	{
		return;
	}

	// Work out how much of the sound to use for this frame. If there isn't enough, wait until there is again.
	double error = waitingFrames - TargetFrames;
	source.speedCorrection = std::clamp(source.speedCorrection + (error * SpeedCorrectionPerFrame), -MaximumSpeedChange, MaximumSpeedChange);
	double speed = 1.0 + std::clamp((error * SpeedChangePerFrame) + source.speedCorrection, -MaximumSpeedChange, MaximumSpeedChange);
	source.playing = (waitingFrames >= ((speed * frameCount) + FramesAfter));
	if (!source.playing)
	{
		return;
	}

	// Draw a smooth curve through the samples around each position, using Catmull-Rom interpolation
	for (unsigned int i = 0; i < frameCount; ++i)
	{
		size_t frame = (size_t)source.position;
		float t = (float)(source.position - (double)frame);
		for (unsigned int channel = 0; channel < 2; ++channel)
		{
			const short* sample = &source.samples[(frame * source.channelCount) + std::min(channel, source.channelCount - 1)];
			ptrdiff_t next = source.channelCount;
			float a = sample[-next], b = sample[0], c = sample[next], d = sample[next * 2];
			float value = b + (0.5f * t * ((c - a) + (t * (((2.0f * a) - (5.0f * b) + (4.0f * c) - d) + (t * ((3.0f * (b - c)) + d - a))))));
			mix[(i * 2) + channel] += (int)lrintf(value);
		}
		source.position += speed;
	}

	// Remove everything before the next position
	size_t usedFrames = (size_t)source.position - FramesBefore;
	source.samples.erase(source.samples.begin(), source.samples.begin() + (ptrdiff_t)(usedFrames * source.channelCount));
	source.position -= (double)usedFrames;
}
