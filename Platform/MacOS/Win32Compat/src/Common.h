// Internal helpers shared between the source files in the Win32 compatibility layer
#ifndef __WIN32COMPAT_COMMON_H__
#define __WIN32COMPAT_COMMON_H__
#include "windows.h"
#include "Win32CompatResources.h"
#include "Text.h"

const Win32ResourceTable* FindModuleResources(HMODULE module);

#endif
