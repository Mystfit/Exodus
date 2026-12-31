#ifndef __PERFORMANCETIMER_H__
#define __PERFORMANCETIMER_H__
#include <chrono>

class PerformanceTimer
{
public:
	// Constructors
	inline PerformanceTimer();

	// Synchronization functions
	inline void Reset();
	inline void Sync(double targetExecutionTime, bool enableSync = true, bool outputTimerDebug = false, double executeAheadTolerance = 0.001);

private:
	typedef std::chrono::steady_clock Clock;

private:
	Clock::time_point _executionTimeStart;
	Clock::duration _executionTimeAhead;
};

#include "PerformanceTimer.inl"
#endif
