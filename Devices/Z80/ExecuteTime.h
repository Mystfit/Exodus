#ifndef __Z80_EXECUTETIME_H__
#define __Z80_EXECUTETIME_H__
#include <initializer_list>
namespace Z80 {

// The time it takes to execute an instruction. The clock cycles are divided into machine
// cycles, in which the processor either accesses the bus once, or performs an internal
// operation. The bus can be released at the end of each machine cycle.
class ExecuteTime
{
public:
	// Constructors
	inline ExecuteTime();
	inline ExecuteTime(std::initializer_list<unsigned int> machineCycleLengths);

	// Machine cycle functions
	inline unsigned int GetMachineCycleCount() const;
	inline unsigned int GetMachineCycleLength(unsigned int machineCycleNo) const;
	inline void AddMachineCycle(unsigned int length);
	inline void AddMachineCycles(std::initializer_list<unsigned int> machineCycleLengths);

	// Addition operators
	inline ExecuteTime operator+(const ExecuteTime& target) const;
	inline ExecuteTime& operator+=(const ExecuteTime& target);

public:
	// Data members
	unsigned int cycles;
	double additionalTime;

private:
	// The largest number of machine cycles in an instruction, including any prefix bytes
	static const unsigned int MaxMachineCycleCount = 6;

private:
	// Machine cycles
	unsigned char _machineCycleLengths[MaxMachineCycleCount];
	unsigned int _machineCycleCount;
};

} // Close namespace Z80
#include "ExecuteTime.inl"
#endif
