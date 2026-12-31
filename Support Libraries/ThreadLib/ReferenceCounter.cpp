#include "ReferenceCounter.h"

//----------------------------------------------------------------------------------------------------------------------
long ReferenceCounterIncrement(ReferenceCounterType& referenceCounter)
{
	return ++referenceCounter;
}

//----------------------------------------------------------------------------------------------------------------------
long ReferenceCounterDecrement(ReferenceCounterType& referenceCounter)
{
	return --referenceCounter;
}
