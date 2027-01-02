namespace Z80 {

//----------------------------------------------------------------------------------------------------------------------
// Constructors
//----------------------------------------------------------------------------------------------------------------------
ExecuteTime::ExecuteTime()
:cycles(0), additionalTime(0), _machineCycleCount(0)
{ }

//----------------------------------------------------------------------------------------------------------------------
ExecuteTime::ExecuteTime(std::initializer_list<unsigned int> machineCycleLengths)
:cycles(0), additionalTime(0), _machineCycleCount(0)
{
	AddMachineCycles(machineCycleLengths);
}

//----------------------------------------------------------------------------------------------------------------------
// Machine cycle functions
//----------------------------------------------------------------------------------------------------------------------
unsigned int ExecuteTime::GetMachineCycleCount() const
{
	return _machineCycleCount;
}

//----------------------------------------------------------------------------------------------------------------------
unsigned int ExecuteTime::GetMachineCycleLength(unsigned int machineCycleNo) const
{
	return _machineCycleLengths[machineCycleNo];
}

//----------------------------------------------------------------------------------------------------------------------
void ExecuteTime::AddMachineCycle(unsigned int length)
{
	// Note that we never expect to exceed the maximum number of machine cycles. If it does
	// occur, we extend the last machine cycle, so that the total time is still correct.
	if (_machineCycleCount < MaxMachineCycleCount)
	{
		_machineCycleLengths[_machineCycleCount++] = 0;
	}
	_machineCycleLengths[_machineCycleCount - 1] += (unsigned char)length;
	cycles += length;
}

//----------------------------------------------------------------------------------------------------------------------
void ExecuteTime::AddMachineCycles(std::initializer_list<unsigned int> machineCycleLengths)
{
	for (unsigned int length : machineCycleLengths)
	{
		AddMachineCycle(length);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Addition operators
//----------------------------------------------------------------------------------------------------------------------
ExecuteTime ExecuteTime::operator+(const ExecuteTime& target) const
{
	ExecuteTime result(*this);
	result += target;
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
ExecuteTime& ExecuteTime::operator+=(const ExecuteTime& target)
{
	for (unsigned int i = 0; i < target._machineCycleCount; ++i)
	{
		AddMachineCycle(target._machineCycleLengths[i]);
	}
	additionalTime += target.additionalTime;
	return *this;
}

} // Close namespace Z80
