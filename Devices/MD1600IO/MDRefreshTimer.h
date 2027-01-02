#ifndef __MDREFRESHTIMER_H__
#define __MDREFRESHTIMER_H__

// This class determines when an access to the M68000 bus is delayed, because the memory on
// the bus is being refreshed. The cartridge and the work RAM each have a separate timer, and
// both are driven by VCLK.
//
// The behaviour of the timers is based on logic analyzer captures from a real system, which
// were made by Mask of Destiny, and are described in the following posts:
// https://gendev.spritesmind.net/forum/viewtopic.php?p=28829
// https://gendev.spritesmind.net/forum/viewtopic.php?p=34306
// The delay for an access which occurs during a refresh that has already started isn't covered
// by these captures. It's based on separate measurements by Eke, which are described here:
// https://gendev.spritesmind.net/forum/viewtopic.php?t=1411
//##TODO## Perform hardware tests to determine how the timers behave while the VDP owns the
// bus. There are reports that refresh cycles occur more often during a DMA transfer. We
// currently let the timers continue as usual.
//##TODO## Perform hardware tests on different models of the system. All the captures this is
// based on were made on a single system.
class MDRefreshTimer
{
public:
	// Structures
	struct State
	{
		double cartridgeLastRefreshStart = 0.0;
		double workRAMLastRefreshStart = 0.0;
		double lastBusCycleEnd = 0.0;
		double lastDelayedAccessTime = 0.0;
	};

public:
	// Clock functions
	inline void SetClockRate(double clockRate);

	// State functions
	inline const State& GetState() const;
	inline void SetState(const State& state);
	inline void AdvanceTimeOrigin(double nanoseconds);

	// Access functions
	inline double GetAccessDelay(unsigned int location, double accessTime);

private:
	// Timing functions
	inline double GetCartridgeDelayInClockCycles(double busCycleStart);
	inline double GetWorkRAMDelayInClockCycles(double busCycleStart);
	inline double GetClockCyclesSince(double startTime, double busCycleStart) const;

private:
	// The number of clock cycles in a bus cycle which isn't delayed
	static const unsigned int BusCycleLength = 4;

	// Cartridge and expansion port region. A refresh is performed at a fixed interval. If a bus
	// cycle begins at the same time, it's delayed.
	static const unsigned int CartridgeRegionEnd = 0x7FFFFF;
	static const unsigned int CartridgeRefreshPeriod = 128;
	static const unsigned int CartridgeRefreshDelay = 2;

	// Work RAM region. The interval starts again with each refresh. If the work RAM is accessed
	// after the earliest refresh time, a refresh is performed first, and the access is delayed.
	// If it isn't accessed until the latest refresh time, a refresh is performed without
	// delaying anything.
	static const unsigned int WorkRAMRegionStart = 0xE00000;
	static const unsigned int WorkRAMEarliestRefreshTime = 116;
	static const unsigned int WorkRAMLatestRefreshTime = 133;
	static const unsigned int WorkRAMRefreshDelay = 3;

private:
	double _clockPeriod = 0.0;
	State _state;
};

#include "MDRefreshTimer.inl"
#endif
