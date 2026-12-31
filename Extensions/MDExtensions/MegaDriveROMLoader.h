#ifndef __MEGADRIVEROMLOADER_H__
#define __MEGADRIVEROMLOADER_H__
#include "Extension/Extension.pkg"
#include "MegaDriveROMModule.h"

class MegaDriveROMLoader :public Extension
{
public:
	// Constructors
	MegaDriveROMLoader(const std::wstring& implementationName, const std::wstring& instanceName, unsigned int moduleID);
	~MegaDriveROMLoader();

	// ROM loading functions
	void LoadROMFile();
	void UnloadROMFile();

	// Window functions
	virtual bool RegisterSystemMenuHandler();
	virtual void AddSystemMenuItems(SystemMenu systemMenu, IMenuSegment& menuSegment);

private:
	// View and menu classes
	class FileOpenMenuHandler;
	friend class FileOpenMenuHandler;

private:
	// ROM loading functions
	void UnloadROMFileFromModulePath(const std::wstring& targetROMModulePath) const;

	// ROM module generation
	bool BuildROMFileModuleFromFile(const std::wstring& filePath, IHierarchicalStorageNode& node, std::wstring& romName);
	bool SaveOutputROMModule(IHierarchicalStorageTree& tree, const std::wstring& filePath);

	// ROM analysis functions
	bool LoadROMHeaderFromFile(const std::wstring& filePath, MegaDriveROMModule::Header& romHeader) const;

private:
	// Menu handling
	FileOpenMenuHandler* _menuHandler;

	// Loaded ROM info
	std::list<std::wstring> _currentlyLoadedROMModuleFilePaths;
};

#endif
