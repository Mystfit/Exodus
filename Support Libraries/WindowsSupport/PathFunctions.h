#ifndef __PATHFUNCTIONS_H__
#define __PATHFUNCTIONS_H__
#include <string>
#include <vector>
#include <list>
#ifndef EXODUS_NO_WIN32
#include "WindowFunctions.h"
#endif

// Path handling functions
//##TODO## Fix the PathGetDirectory and PathGetFileName functions to handle prefixes
// correctly
std::wstring PathGetFileName(const std::wstring& path);
std::wstring PathGetFileExtension(const std::wstring& path);
std::wstring PathGetDirectory(const std::wstring& path);
bool PathIsRelativePath(const std::wstring& path);
std::wstring PathCombinePaths(const std::wstring& pathHead, const std::wstring& pathTail);
std::vector<std::wstring> SplitPathIntoComponents(const std::wstring& path);
std::wstring BuildPathFromComponents(const std::vector<std::wstring>& pathComponents);
bool PathStartsWithBasePath(const std::wstring& basePath, const std::wstring& path);
std::wstring PathRemoveBasePath(const std::wstring& basePath, const std::wstring& path);
bool PathBuildRelativePathToTarget(const std::wstring& sourcePath, const std::wstring& targetPath, bool targetIsFile, std::wstring& relativePath);
std::wstring PathGetCurrentWorkingDirectory();
void PathSetCurrentWorkingDirectory(const std::wstring& path);
#ifdef EXODUS_NO_WIN32
// Converts a path to the encoding used by the operating system. Both kinds of slash are accepted as path separators.
std::string PathGetNativePath(const std::wstring& path);
#endif

// File and directory handling functions
struct FileSelectionType
{
	std::wstring typeName;
	std::list<std::wstring> extensionFilters;
};
std::list<FileSelectionType> ParseSelectionTypeString(const std::wstring& selectionTypeString);
#ifndef EXODUS_NO_WIN32
bool SelectExistingFile(HWND parentWindow, const std::wstring& selectionTypeString, const std::wstring& defaultExtension, const std::wstring& initialFilePath, const std::wstring& initialDirectory, std::wstring& selectedFilePath);
bool SelectExistingFile(HWND parentWindow, const std::list<FileSelectionType>& selectionTypes, const std::wstring& defaultExtension, const std::wstring& initialFilePath, const std::wstring& initialDirectory, std::wstring& selectedFilePath);
bool SelectExistingDirectory(HWND parentWindow, const std::wstring& initialDirectory, std::wstring& selectedDirectoryPath);
bool SelectNewFile(HWND parentWindow, const std::wstring& selectionTypeString, const std::wstring& defaultExtension, const std::wstring& initialFilePath, const std::wstring& initialDirectory, std::wstring& selectedFilePath);
bool SelectNewFile(HWND parentWindow, const std::list<FileSelectionType>& selectionTypes, const std::wstring& defaultExtension, const std::wstring& initialFilePath, const std::wstring& initialDirectory, std::wstring& selectedFilePath);
#endif
bool CreateDirectory(const std::wstring& path, bool createIntermediateDirectories);

#endif
