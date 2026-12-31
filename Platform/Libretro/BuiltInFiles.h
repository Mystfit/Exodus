// A libretro core is one file, so this has the plugins and modules which other versions of Exodus load from their own folders
#ifndef __BUILTINFILES_H__
#define __BUILTINFILES_H__
#include "../Common/EmulatorHost.h"

struct BuiltInModule
{
	const char* name;
	const unsigned char* data;
	size_t size;
};

// The build creates these
extern const BuiltInModule BuiltInModules[];
extern const size_t BuiltInModuleCount;

bool FindBuiltInPlugin(const std::string& name, EmulatorHost::Plugin& plugin);

#endif
