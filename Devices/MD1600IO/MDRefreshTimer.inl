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
	_state.cartridgeLastRefreshRequest -= nanoseconds;
	_state.workRAMLastRefreshStart -= nanoseconds;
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

	double delayInClockCycles = GetCartridgeDelayInClockCycles((location <= CartridgeRegionEnd), accessTime);
	if (location >= WorkRAMRegionStart)
	{
		delayInClockCycles = GetWorkRAMDelayInClockCycles(accessTime);
	}

	return delayInClockCycles * _clockPeriod;
}

//----------------------------------------------------------------------------------------------------------------------
void MDRefreshTimer::NotifyCPUSpaceCycle(double accessTime)
{
	// A CPU space cycle doesn't access any memory, so it's never delayed, but the cartridge can
	// still be refreshed while it's performed.
	if (_clockPeriod > 0.0)
	{
		GetCartridgeDelayInClockCycles(false, accessTime);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void MDRefreshTimer::NotifyVDPReleasedBus(double releaseTime)
{
	// Drop any cartridge refresh which was requested while the VDP controlled the bus, so that it
	// doesn't delay the next access. A request made in the last clock cycle before the release
	// isn't dropped.
	if (_clockPeriod > 0.0)
	{
		GetCartridgeDelayInClockCycles(false, releaseTime - _clockPeriod);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Timing functions
//----------------------------------------------------------------------------------------------------------------------
double MDRefreshTimer::GetCartridgeDelayInClockCycles(bool cartridgeAccessed, double busCycleStart)
{
	// If no refresh has been requested since the last bus cycle, there's nothing to do.
	double clockCyclesSinceRequest = GetClockCyclesSince(_state.cartridgeLastRefreshRequest, busCycleStart);
	if (clockCyclesSinceRequest < CartridgeRefreshPeriod)
	{
		return 0.0;
	}

	// One or more refreshes have been requested since the last bus cycle. Only the last one can
	// still be waiting, or in progress.
	double completePeriods = std::floor(clockCyclesSinceRequest / CartridgeRefreshPeriod);
	_state.cartridgeLastRefreshRequest += completePeriods * CartridgeRefreshPeriod * _clockPeriod;
	clockCyclesSinceRequest -= completePeriods * CartridgeRefreshPeriod;

	// If this bus cycle doesn't access the cartridge, the refresh doesn't delay it.
	if (!cartridgeAccessed)
	{
		return 0.0;
	}

	// If the refresh is still waiting, perform it at the start of this bus cycle.
	if (clockCyclesSinceRequest < CartridgeLatestRefreshTime)
	{
		return CartridgeRefreshDelay;
	}

	// If a refresh is in progress, this bus cycle is delayed until it's finished.
	double clockCyclesSinceRefreshStart = clockCyclesSinceRequest - CartridgeLatestRefreshTime;
	return (clockCyclesSinceRefreshStart < CartridgeRefreshDelay)? CartridgeRefreshDelay - clockCyclesSinceRefreshStart: 0.0;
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
