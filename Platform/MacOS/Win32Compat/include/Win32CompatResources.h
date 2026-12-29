/*
Resource tables for the Win32 compatibility layer. These structures are populated by source files which are generated
from Windows resource scripts by Platform/MacOS/tools/rc2cpp.py. Each module registers its own table when it's loaded.
*/
#ifndef __WIN32COMPAT_RESOURCES_H__
#define __WIN32COMPAT_RESOURCES_H__
#include "windows.h"

struct Win32DialogItemResource
{
	const wchar_t* className;
	const wchar_t* text;
	int id;
	DWORD style;
	DWORD exStyle;
	short x, y, width, height;
};

struct Win32DialogResource
{
	int id;
	const wchar_t* caption;
	DWORD style;
	DWORD exStyle;
	short x, y, width, height;
	int fontPointSize;
	const wchar_t* fontName;
	const Win32DialogItemResource* items;
	unsigned int itemCount;
};

struct Win32DataResource
{
	int id;
	const unsigned char* data;
	unsigned int size;
};

// Menus are stored as a flat list of entries in order, with the depth of each entry defining the structure.
struct Win32MenuItemResource
{
	int depth;
	const wchar_t* text; // Null for a separator
	UINT id;
	bool isPopup;
	UINT state;
};

struct Win32MenuResource
{
	int id;
	const Win32MenuItemResource* items;
	unsigned int itemCount;
};

struct Win32AcceleratorResource
{
	int tableID;
	UINT virtualKey;
	UINT command;
	bool shift, control, alt;
};

struct Win32VersionStringResource
{
	const wchar_t* name;
	const wchar_t* value;
};

struct Win32ResourceTable
{
	const Win32DialogResource* dialogs; unsigned int dialogCount;
	const Win32DataResource* icons; unsigned int iconCount;
	const Win32MenuResource* menus; unsigned int menuCount;
	const Win32AcceleratorResource* accelerators; unsigned int acceleratorCount;
	const Win32VersionStringResource* versionStrings; unsigned int versionStringCount;
};

WIN32COMPAT_API void Win32CompatRegisterResources(const void* moduleBaseAddress, const Win32ResourceTable* table);

#endif
