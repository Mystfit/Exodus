// Builds small Mega Drive ROMs for the tests, from machine code
#ifndef __TESTROM_H__
#define __TESTROM_H__
#include <string.h>
#include <fstream>
#include <string>
#include <vector>

class ROMBuilder
{
public:
	void Word(unsigned int value) { _code.push_back((unsigned char)(value >> 8)); _code.push_back((unsigned char)value); }
	void Long(unsigned int value) { Word(value >> 16); Word(value & 0xFFFF); }
	void WriteByte(unsigned int address, unsigned int value) { Word(0x13FC); Word(value); Long(address); }           // move.b #value,address
	void CopyByte(unsigned int source, unsigned int target) { Word(0x13F9); Long(source); Long(target); }            // move.b source,target
	void Increment(unsigned int address) { Word(0x5239); Long(address); }                                            // addq.b #1,address
	void Wait(unsigned int count) { Word(0x303C); Word(count); Word(0x51C8); Word(0xFFFE); }                         // move.w #count,d0, then dbf d0
	void Jump(size_t position) { Word(0x4EF9); Long(0x200 + (unsigned int)position); }                               // jmp
	void Call(unsigned int address) { Word(0x4EB9); Long(address); }                                                 // jsr
	void Return() { Word(0x4E75); }                                                                                  // rts
	size_t GetPosition() const { return _code.size(); }

	// Code starts at 0x200. All interrupts and exceptions go to the same handler.
	void Save(const std::string& path, const char* region, unsigned int sramSize = 0, unsigned int handlerAddress = 0x200) const
	{
		std::vector<unsigned char> rom(0x20000, 0);
		auto setLong = [&](size_t address, unsigned int value) { for (size_t i = 0; i < 4; ++i) rom[address + i] = (unsigned char)(value >> (24 - (i * 8))); };
		setLong(0, 0xFFFE00);
		setLong(4, 0x200);
		for (size_t i = 8; i < 0x100; i += 4) setLong(i, handlerAddress);
		memset(&rom[0x100], ' ', 0x100);
		memcpy(&rom[0x100], "SEGA MEGA DRIVE ", 16);
		if (sramSize > 0)
		{
			memcpy(&rom[0x1B0], "RA\xF8\x20", 4);
			setLong(0x1B4, 0x200001);
			setLong(0x1B8, 0x200001 + ((sramSize - 1) * 2));
		}
		memcpy(&rom[0x1F0], region, strlen(region));
		memcpy(&rom[0x200], _code.data(), _code.size());
		std::ofstream(path, std::ios::binary).write((const char*)rom.data(), (std::streamsize)rom.size());
	}

private:
	std::vector<unsigned char> _code;
};

#endif
