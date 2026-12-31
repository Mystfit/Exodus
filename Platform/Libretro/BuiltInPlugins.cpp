#include "BuiltInFiles.h"

// Every plugin has functions with the same names. The build gives each one a prefix, so that they can be in one library.
#define DECLARE_PLUGIN(prefix) \
	extern "C" unsigned int prefix##_GetInterfaceVersion(); \
	extern "C" bool prefix##_GetDeviceEntry(unsigned int entryNo, IDeviceInfo& entry);
DECLARE_PLUGIN(Plugin_315_5313)
DECLARE_PLUGIN(Plugin_M68000)
DECLARE_PLUGIN(Plugin_MD1600IO)
DECLARE_PLUGIN(Plugin_Memory)
DECLARE_PLUGIN(Plugin_SN76489)
DECLARE_PLUGIN(Plugin_YM2612)
DECLARE_PLUGIN(Plugin_Z80)
extern "C" unsigned int Plugin_System_GetInterfaceVersion();
extern "C" bool Plugin_System_GetSystemEntry(unsigned int entryNo, ISystemInfo& entry);

//----------------------------------------------------------------------------------------------------------------------
bool FindBuiltInPlugin(const std::string& name, EmulatorHost::Plugin& plugin)
{
	static const std::map<std::string, EmulatorHost::Plugin> plugins =
	{
		{"System", {Plugin_System_GetInterfaceVersion, nullptr, Plugin_System_GetSystemEntry}},
		{"315-5313", {Plugin_315_5313_GetInterfaceVersion, Plugin_315_5313_GetDeviceEntry}},
		{"M68000", {Plugin_M68000_GetInterfaceVersion, Plugin_M68000_GetDeviceEntry}},
		{"MD1600IO", {Plugin_MD1600IO_GetInterfaceVersion, Plugin_MD1600IO_GetDeviceEntry}},
		{"Memory", {Plugin_Memory_GetInterfaceVersion, Plugin_Memory_GetDeviceEntry}},
		{"SN76489", {Plugin_SN76489_GetInterfaceVersion, Plugin_SN76489_GetDeviceEntry}},
		{"YM2612", {Plugin_YM2612_GetInterfaceVersion, Plugin_YM2612_GetDeviceEntry}},
		{"Z80", {Plugin_Z80_GetInterfaceVersion, Plugin_Z80_GetDeviceEntry}}
	};
	std::map<std::string, EmulatorHost::Plugin>::const_iterator entry = plugins.find(name);
	if (entry == plugins.end())
	{
		return false;
	}
	plugin = entry->second;
	return true;
}
