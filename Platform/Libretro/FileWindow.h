// Lets the user choose a file, as libretro doesn't have a window for that. It shows the files in one folder, and the user can enter the
// full path of a file somewhere else.
#ifndef __FILEWINDOW_H__
#define __FILEWINDOW_H__
#include "../Debugger/IDebuggerPlatform.h"
#include <string>
#include <vector>

class FileWindow
{
public:
	// The directory is created when a file is saved in it
	FileWindow(const std::string& directory);
	void Open(bool save, const std::vector<IDebuggerPlatform::FileFilter>& filters, const std::string& currentPath, const IDebuggerPlatform::FileCallback& chosen);

	// Call this in each frame, outside of any other window. It calls the function if a file was chosen.
	void Draw();

private:
	static const size_t MaximumPathLength = 1024;

private:
	std::string GetPath() const;
	void FindFiles();

private:
	std::string _directory;
	bool _openRequested = false;
	bool _save = false;
	std::vector<std::string> _extensions;
	IDebuggerPlatform::FileCallback _chosen;
	std::vector<std::string> _names;
	char _name[MaximumPathLength] = {};
};

#endif
