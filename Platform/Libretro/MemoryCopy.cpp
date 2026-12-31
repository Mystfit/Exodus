#include "MemoryCopy.h"
#include <string.h>

//----------------------------------------------------------------------------------------------------------------------
void MemoryCopy::SetMemory(IMemory* memory)
{
	// The Mega Drive doesn't have any 32-bit memory
	if ((memory != nullptr) && (memory->GetMemoryEntrySizeInBytes() > sizeof(unsigned short)))
	{
		memory = nullptr;
	}
	_memory = memory;
	_entrySize = (memory != nullptr)? memory->GetMemoryEntrySizeInBytes(): 1;
	_entryCount = (memory != nullptr)? memory->GetMemoryEntryCount(): 0;
	_data.assign((size_t)_entrySize * _entryCount, 0);
	Read();
}

//----------------------------------------------------------------------------------------------------------------------
void MemoryCopy::Read()
{
	// Entries of more than one byte are stored in the order this computer uses, and not the order the console uses
	for (unsigned int i = 0; i < _entryCount; ++i)
	{
		unsigned int value = _memory->ReadMemoryEntry(i);
		if (_entrySize == sizeof(unsigned short))
		{
			unsigned short entry = (unsigned short)value;
			memcpy(&_data[(size_t)i * _entrySize], &entry, sizeof(entry));
		}
		else
		{
			_data[i] = (unsigned char)value;
		}
	}
	_previousData = _data;
}

//----------------------------------------------------------------------------------------------------------------------
void MemoryCopy::WriteChanges()
{
	if (_data == _previousData)
	{
		return;
	}
	for (unsigned int i = 0; i < _entryCount; ++i)
	{
		unsigned int value = GetEntry(_data, i);
		if (value != GetEntry(_previousData, i))
		{
			_memory->WriteMemoryEntry(i, value);
		}
	}
	_previousData = _data;
}

//----------------------------------------------------------------------------------------------------------------------
unsigned int MemoryCopy::GetEntry(const std::vector<unsigned char>& data, unsigned int entryNo) const
{
	if (_entrySize == sizeof(unsigned short))
	{
		unsigned short entry;
		memcpy(&entry, &data[(size_t)entryNo * _entrySize], sizeof(entry));
		return entry;
	}
	return data[entryNo];
}
