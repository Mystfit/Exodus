#include <cmath>

//----------------------------------------------------------------------------------------------------------------------
// Clock functions
//----------------------------------------------------------------------------------------------------------------------
void MDRefreshTimer::SetClockRate(double clockRate)
{
	static const double nanosecondsPerSecond = 1000000000.0;
	_clockPeriod = (clockRate > 0.0)? nanosecondsPerSecond / clockRate: 0.0;
}

//----------------------------------------------------------------------------------------------------------------------
// State functions
//----------------------------------------------------------------------------------------------------------------------
const MDRefreshTimer::State& MDRefreshTimer::GetState() const
{
	return _state;
}

//----------------------------------------------------------------------------------------------------------------------
void MDRefreshTimer::SetState(const State& state)
{
	_state = state;
}

//----------------------------------------------------------------------------------------------------------------------
void MDRefreshTimer::AdvanceTimeOrigin(double nanoseconds)
{
	_state.cartridgeLastRefreshStart -= nanoseconds;
	_state.workRAMLastRefreshStart -= nanoseconds;
	_state.lastBusCycleEnd -= nanoseconds;
	_state.lastDelayedAccessTime -= nanoseconds;
}

//----------------------------------------------------------------------------------------------------------------------
// Access functions
//----------------------------------------------------------------------------------------------------------------------
double MDRefreshTimer::GetAccessDelay(unsigned int location, double accessTime)
{
	// If no clock has been connected, the timers aren't running.
	if (_clockPeriod <= 0.0)
	{
		return 0.0;
	}

	// Our current M68000 core reports the start time of an instruction as the access time for
	// each bus cycle within the instruction, and only adds the delays we've returned. If that's
	// the case for this access, the bus cycle begins when the last one has ended. Note that we
	// can't rely on the end of the last bus cycle between instructions, because the M68000
	// core performs an additional prefetch when a branch is taken, which doesn't occur on the
	// real processor. We would get further ahead of the actual time with each branch.
	bool accessIsWithinSameInstruction = (GetClockCyclesSince(_state.lastDelayedAccessTime, accessTime) <= 0.0);
	double busCycleStart = accessIsWithinSameInstruction? _state.lastBusCycleEnd: accessTime;

	double delayInClockCycles = 0.0;
	if (location <= CartridgeRegionEnd)
	{
		delayInClockCycles = GetCartridgeDelayInClockCycles(busCycleStart);
	}
	else if (location >= WorkRAMRegionStart)
	{
		delayInClockCycles = GetWorkRAMDelayInClockCycles(busCycleStart);
	}

	double delay = delayInClockCycles * _clockPeriod;
	_state.lastBusCycleEnd = busCycleStart + delay + (BusCycleLength * _clockPeriod);
	_state.lastDelayedAccessTime = accessTime + delay;
	return delay;
}

//----------------------------------------------------------------------------------------------------------------------
// Timing functions
//----------------------------------------------------------------------------------------------------------------------
double MDRefreshTimer::GetCartridgeDelayInClockCycles(double busCycleStart)
{
	double clockCyclesSinceRefreshStart = GetClockCyclesSince(_state.cartridgeLastRefreshStart, busCycleStart);
	if (clockCyclesSinceRefreshStart < CartridgeRefreshPeriod)
	{
		return 0.0;
	}

	// One or more refreshes have been performed since the last time the cartridge was accessed.
	// Only the last one can delay this bus cycle, and only if it began within the time of a
	// single bus cycle. If it began earlier, it was performed while the cartridge wasn't being
	// accessed.
	double completePeriods = std::floor(clockCyclesSinceRefreshStart / CartridgeRefreshPeriod);
	_state.cartridgeLastRefreshStart += completePeriods * CartridgeRefreshPeriod * _clockPeriod;
	clockCyclesSinceRefreshStart -= completePeriods * CartridgeRefreshPeriod;
	return (clockCyclesSinceRefreshStart < BusCycleLength)? CartridgeRefreshDelay: 0.0;
}

//----------------------------------------------------------------------------------------------------------------------
double MDRefreshTimer::GetWorkRAMDelayInClockCycles(double busCycleStart)
{
	// Process any refreshes which were performed since the last access, because the work RAM
	// wasn't accessed in time.
	double clockCyclesSinceRefreshStart = GetClockCyclesSince(_state.workRAMLastRefreshStart, busCycleStart);
	if (clockCyclesSinceRefreshStart >= WorkRAMLatestRefreshTime)
	{
		double completePeriods = std::floor(clockCyclesSinceRefreshStart / WorkRAMLatestRefreshTime);
		_state.workRAMLastRefreshStart += completePeriods * WorkRAMLatestRefreshTime * _clockPeriod;
		clockCyclesSinceRefreshStart -= completePeriods * WorkRAMLatestRefreshTime;
	}

	// If the next refresh is due, perform it before this bus cycle.
	if (clockCyclesSinceRefreshStart >= WorkRAMEarliestRefreshTime)
	{
		_state.workRAMLastRefreshStart = busCycleStart;
		return WorkRAMRefreshDelay;
	}

	// If a refresh is in progress, this bus cycle is delayed until it's finished.
	bool refreshInProgress = (clockCyclesSinceRefreshStart >= 0.0) && (clockCyclesSinceRefreshStart < WorkRAMRefreshDelay);
	return refreshInProgress? WorkRAMRefreshDelay - clockCyclesSinceRefreshStart: 0.0;
}

//----------------------------------------------------------------------------------------------------------------------
double MDRefreshTimer::GetClockCyclesSince(double startTime, double busCycleStart) const
{
	// Note that the result is rounded to a whole clock cycle. The bus is synchronous to the
	// clock, and rounding here ensures that an access which falls exactly on a limit isn't
	// affected by tiny floating point errors.
	return std::round((busCycleStart - startTime) / _clockPeriod);
}
