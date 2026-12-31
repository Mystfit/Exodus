#ifndef __IAUDIOOUTPUT_H__
#define __IAUDIOOUTPUT_H__

// Receives the audio from a device. This is implemented by the program which hosts the system, so that it can decide how audio
// is played. Each device which generates audio has its own output. Samples are always 16-bit signed integers.
class IAudioOutput
{
public:
	// Constructors
	virtual ~IAudioOutput() { }

	// Playback functions. The data contains one sample for each channel, for each frame. This is called from the thread which
	// generates the audio, and it receives everything the device generates in the order it should be played. It should return
	// without waiting for the audio to be played. If the system is running faster or slower than normal, it's up to the output
	// to drop audio, or to fill any gaps.
	virtual void PlaySamples(const short* samples, unsigned int frameCount) = 0;
};

#endif
