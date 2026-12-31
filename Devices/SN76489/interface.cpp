#include "DeviceInterface/DeviceInterface.pkg"
#include "SN76489.h"

//----------------------------------------------------------------------------------------------------------------------
static IDevice* GetSN76489(const wchar_t* implementationName, const wchar_t* instanceName, unsigned int moduleID)
{
	return static_cast<IDevice*>(new SN76489(implementationName, instanceName, moduleID));
}

//----------------------------------------------------------------------------------------------------------------------
static void DeleteSN76489(IDevice* device)
{
	delete static_cast<SN76489*>(device);
}

#ifdef EX_DLLINTERFACE
//----------------------------------------------------------------------------------------------------------------------
extern "C" __declspec(dllexport) unsigned int GetInterfaceVersion()
{
	return EXODUS_INTERFACEVERSION;
}

//----------------------------------------------------------------------------------------------------------------------
extern "C" __declspec(dllexport) bool GetDeviceEntry(unsigned int entryNo, IDeviceInfo& entry)
{
	// Retrieve any required information from the version info table for our plugin
	std::wstring copyrightText;
	std::wstring commentsText;
	GetPluginVersionInfo((const void*)GetDeviceEntry, copyrightText, commentsText);

	switch (entryNo)
	{
	case 0:
		entry.SetDeviceSettings(GetSN76489, DeleteSN76489, L"Audio.SN76489", L"SN76489", 1, copyrightText, commentsText);
		return true;
	}
	return false;
}
#endif
