//##DEBUG##
#include <iostream>
#include <iomanip>
#include <thread>

//----------------------------------------------------------------------------------------------------------------------
// Constructors
//----------------------------------------------------------------------------------------------------------------------
PerformanceTimer::PerformanceTimer()
{
	Reset();
}

//----------------------------------------------------------------------------------------------------------------------
// Synchronization functions
//----------------------------------------------------------------------------------------------------------------------
void PerformanceTimer::Reset()
{
	_executionTimeAhead = Clock::duration::zero();
	_executionTimeStart = Clock::now();
}

//----------------------------------------------------------------------------------------------------------------------
void PerformanceTimer::Sync(double targetExecutionTime, bool enableSync, bool outputTimerDebug, double executeAheadTolerance)
{
	typedef std::chrono::duration<double, std::nano> Nanoseconds;

	// Obtain the current time. The clock is guaranteed to never go backwards.
	Clock::time_point executionTimeEnd = Clock::now();

	// Record the captured current time as the real end time for this execution block. We
	// only do this so we can report on it later.
	Clock::time_point executionTimeRealEnd = executionTimeEnd;

	// Calculate how long we would have expected the target execution time to take in ticks
	Clock::duration executionTimeInTicks = std::chrono::duration_cast<Clock::duration>(Nanoseconds(targetExecutionTime));

	// If synchronization is enabled, block until we reach the correct time.
	if (enableSync)
	{
		// Calculate the actual time we want to advance to. As part of this calculation, we
		// incorporate a tolerance, allowing the system to actually execute a bit too fast.
		// We then reclaim extra time on the next synchronization point. We do this as our
		// synchronization block is not perfect, and while we may stop exactly at the
		// target time, it's far more likely that we will slightly overshoot it each time.
		// Adding this tolerance factor allows us to float near the target, just a bit
		// before or after, which will over time average out to the correct execution time.
		Clock::duration executeAheadToleranceInTicks = std::chrono::duration_cast<Clock::duration>(executionTimeInTicks * executeAheadTolerance);
		Clock::duration targetExecutionSpanInTicks = executionTimeInTicks - executeAheadToleranceInTicks;
		targetExecutionSpanInTicks += _executionTimeAhead;

		// If we're significantly ahead of the target time, yield this thread until we get
		// closer to the target time. Note that according to research, it appears that all
		// versions of Windows based on the Windows NT line actually have a minimum
		// resolution 10 milliseconds for the sleep timer. To account for this, we only
		// allow this thread to sleep if there is at least 15 milliseconds of free time,
		// and we subtract 15 milliseconds from the sleep time, to ensure we don't delay
		// too long.
		static const double sleepErrorAdjustmentInNanoseconds = 15000000.0;
		double executionTimeInNanoseconds = Nanoseconds(executionTimeEnd - _executionTimeStart).count();
		double remainingTimeInNanoseconds = targetExecutionTime - executionTimeInNanoseconds;
		if (remainingTimeInNanoseconds >= sleepErrorAdjustmentInNanoseconds)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds((long long)((remainingTimeInNanoseconds - sleepErrorAdjustmentInNanoseconds) / 1000000.0)));
		}

		// Spin around sampling the current time until we reach the target time
		do
		{
			executionTimeEnd = Clock::now();
		}
		while ((executionTimeEnd - _executionTimeStart) < targetExecutionSpanInTicks);

		// If we stopped slightly before the target time, record the number of ticks which
		// we are ahead of where we should be.
		Clock::duration actualExecutionSpanInTicks = executionTimeEnd - _executionTimeStart;
		_executionTimeAhead = (actualExecutionSpanInTicks >= executionTimeInTicks)? Clock::duration::zero(): executionTimeInTicks - actualExecutionSpanInTicks;
	}

	//##DEBUG##
	if (outputTimerDebug)
	{
		double targetTicks = (double)executionTimeInTicks.count();
		double actualTicks = (double)(executionTimeEnd - _executionTimeStart).count();
		double realTicks = (double)(executionTimeRealEnd - _executionTimeStart).count();
		std::wcout << std::setprecision(16) << targetExecutionTime << '\t' << targetTicks << '\t' << actualTicks << '\t' << realTicks << '\t' << std::setprecision(4) << (targetTicks / actualTicks) * 100.0 << '\t' << std::setprecision(4) << (targetTicks / realTicks) * 100.0 << '\t' << _executionTimeAhead.count() << '\n';
	}

	// Save the end time for this synchronization point as the start time for the next
	// synchronization point
	_executionTimeStart = executionTimeEnd;
}
