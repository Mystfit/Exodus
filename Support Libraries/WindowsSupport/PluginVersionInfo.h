#ifndef __PLUGINVERSIONINFO_H__
#define __PLUGINVERSIONINFO_H__
#include <string>
#ifndef EXODUS_NO_WIN32
#include "WindowFunctions.h"
#endif

// Retrieves the copyright and comments text for the plugin which contains the specified address. On Windows, this comes from
// the version information resource for the plugin.
inline void GetPluginVersionInfo(const void* addressInPlugin, std::wstring& copyrightText, std::wstring& commentsText)
{
#ifndef EXODUS_NO_WIN32
	HMODULE moduleHandle = NULL;
	BOOL getModuleHandleExReturn = GetModuleHandleEx(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)addressInPlugin, &moduleHandle);
	if (getModuleHandleExReturn != 0)
	{
		std::wstring modulePath = GetModuleFilePath(moduleHandle);
		GetModuleVersionInfoString(modulePath, VERSIONINFOPROPERTY_LEGALCOPYRIGHT, copyrightText);
		GetModuleVersionInfoString(modulePath, VERSIONINFOPROPERTY_COMMENTS, commentsText);
	}
#else
	// There are no resources in this case. All of the plugins included with Exodus have the same text.
	(void)addressInPlugin;
	copyrightText = L"\u00A9 2006-2018 Exodus Open Source Project";
	commentsText.clear();
#endif
}

#endif
