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
// The time a cartridge refresh can be postponed comes from the circuit of the bus arbiter,
// which was traced from photos of the chip for the Nuked MD project:
// https://github.com/nukeykt/Nuked-MD
// It agrees with all four captures which include the M68000 bus. In one of them, a refresh was
// postponed for 13 clock cycles.
// The circuit also shows that a cartridge refresh is dropped if it's requested while the VDP
// controls the bus. None of the captures cover this, but a simulation of the circuit confirms it.
//##TODO## Perform hardware tests to determine how the timers behave while the VDP controls the
// bus. There are reports that refresh cycles occur more often during a DMA transfer. We currently
// let the timer for the work RAM continue as usual.
//##TODO## Perform hardware tests on different models of the system. All the captures this is
// based on were made on a single system.
class MDRefreshTimer
{
public:
	// Structures
	struct State
	{
		double cartridgeLastRefreshRequest = 0.0;
		double workRAMLastRefreshStart = 0.0;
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
	inline void NotifyCPUSpaceCycle(double accessTime);
	inline void NotifyVDPReleasedBus(double releaseTime);

private:
	// Timing functions
	inline double GetCartridgeDelayInClockCycles(bool cartridgeAccessed, double busCycleStart);
	inline double GetWorkRAMDelayInClockCycles(double busCycleStart);
	inline double GetClockCyclesSince(double startTime, double busCycleStart) const;

private:
	// Cartridge and expansion port region. A refresh is requested at a fixed interval, and is
	// performed with the next bus cycle to any location. If that bus cycle accesses the
	// cartridge, it's delayed. If there's no bus cycle until the latest refresh time, a refresh
	// is performed on its own, and only delays an access which begins before it's finished. A
	// request is dropped if the VDP controls the bus at the next clock cycle.
	static const unsigned int CartridgeRegionEnd = 0x7FFFFF;
	static const unsigned int CartridgeRefreshPeriod = 128;
	static const unsigned int CartridgeLatestRefreshTime = 16;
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
