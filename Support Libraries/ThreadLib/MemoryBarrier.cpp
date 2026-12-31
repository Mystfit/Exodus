#include "MemoryBarrier.h"
#include <atomic>
//#include <intrin.h>

//----------------------------------------------------------------------------------------------------------------------
void SafeMemoryBarrierRead()
{
//	_ReadBarrier();
	std::atomic_thread_fence(std::memory_order_seq_cst);
}

//----------------------------------------------------------------------------------------------------------------------
void SafeMemoryBarrierWrite()
{
//	_WriteBarrier();
	std::atomic_thread_fence(std::memory_order_seq_cst);
}

//----------------------------------------------------------------------------------------------------------------------
void SafeMemoryBarrierReadWrite()
{
//	_ReadWriteBarrier();
	std::atomic_thread_fence(std::memory_order_seq_cst);
}
