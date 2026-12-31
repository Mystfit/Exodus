//----------------------------------------------------------------------------------------------------------------------
// Structures
//----------------------------------------------------------------------------------------------------------------------
struct AudioStream::AudioBuffer
{
	AudioBuffer(unsigned int asampleCount)
	:buffer(asampleCount), playBuffer(false), bufferSentToAudioDevice(false)
	{ }

	std::vector<short> buffer;
#ifndef EXODUS_NO_WIN32
	WAVEHDR header;
#endif
	bool playBuffer;
	bool bufferSentToAudioDevice;
};
