// A copy of some of the console's memory, for the frontend to read and change. Devices don't give direct access to their memory.
#ifndef __MEMORYCOPY_H__
#define __MEMORYCOPY_H__
#include "Memory/IMemory.h"
#include <vector>

class MemoryCopy
{
public:
	// The address of the copy stays the same until this is called again. The memory can be null, if the console doesn't have it.
	void SetMemory(IMemory* memory);

	// Update the copy after the console has run, and send any changes which were made to it before the console runs again
	void Read();
	void WriteChanges();

	void* GetData() { return _data.empty()? nullptr: _data.data(); }
	size_t GetSize() const { return _data.size(); }

private:
	unsigned int GetEntry(const std::vector<unsigned char>& data, unsigned int entryNo) const;

private:
	IMemory* _memory = nullptr;
	unsigned int _entrySize = 1;
	unsigned int _entryCount = 0;
	std::vector<unsigned char> _data;
	std::vector<unsigned char> _previousData;
};

#endif
