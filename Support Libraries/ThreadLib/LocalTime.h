#ifndef __LOCALTIME_H__
#define __LOCALTIME_H__
#include <chrono>
#include <ctime>

// Returns the current date and time in the local timezone. This only relies on the standard library, and it doesn't need the
// ThreadLib library to be linked.
inline std::tm GetCurrentLocalTime(unsigned int* milliseconds = nullptr)
{
	std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
	std::time_t nowInSeconds = std::chrono::system_clock::to_time_t(now);
	if (milliseconds != nullptr)
	{
		*milliseconds = (unsigned int)(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
	}
	std::tm localTime = {};
#ifdef _WIN32
	localtime_s(&localTime, &nowInSeconds);
#else
	localtime_r(&nowInSeconds, &localTime);
#endif
	return localTime;
}

#endif
