#ifndef __MEGADRIVEROMMODULE_H__
#define __MEGADRIVEROMMODULE_H__
#include "HierarchicalStorageInterface/HierarchicalStorageInterface.pkg"
#include "StreamInterface/StreamInterface.pkg"
#include "DataConversion/DataConversion.pkg"
#include "DeviceInterface/DeviceInterface.pkg"
#include <string>
#include <vector>

// Builds the module definition for a ROM file, which connects it to the cartridge port. This uses the ROM header to select the
// region, and to add backup RAM. It doesn't depend on a user interface, so it's shared by each version of the application.
class MegaDriveROMModule
{
public:
	// Structures
	struct Header;

public:
	// Module generation
	static inline bool ReadHeader(Stream::IStream& dataStream, Header& romHeader);
	static inline void Build(const std::wstring& filePath, const std::wstring& moduleName, const Header& romHeader, IHierarchicalStorageNode& node);

private:
	// ROM analysis functions
	static inline bool AutoDetectRegionCode(const Header& romHeader, std::wstring& regionCode);
	static inline bool AutoDetectBackupRAMSupport(const Header& romHeader, unsigned int& sramStartLocation, unsigned int& sramByteSize, bool& linkedToEvenAddress, bool& linkedToOddAddress, bool& sram16Bit, std::vector<unsigned char>& initialRAMData);
	static inline bool StringStartsWith(const std::string& targetString, const std::string& compareString);
};

#include "MegaDriveROMModule.inl"
#endif
