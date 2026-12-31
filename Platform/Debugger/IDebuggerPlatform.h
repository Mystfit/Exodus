// What the debugger windows need from the program which shows them. Everything else they do uses Dear ImGui.
#ifndef __IDEBUGGERPLATFORM_H__
#define __IDEBUGGERPLATFORM_H__
#include "imgui.h"
#include <functional>
#include <string>
#include <vector>

class IDebuggerPlatform
{
public:
	// The pattern is a list of extensions, separated by ';'
	struct FileFilter { const char* name; const char* pattern; };

	// Called with the path which was chosen, or not at all if nothing was
	typedef std::function<void(const std::string&)> FileCallback;

public:
	virtual ~IDebuggerPlatform() { }

	// Pictures which are drawn with ImGui, without blending pixels together when they're made larger. CreateTexture returns
	// ImTextureID_Invalid if it fails. UpdateTexture replaces the top left corner, using colours in the same format as ImGui.
	virtual ImTextureID CreateTexture(int width, int height) = 0;
	virtual void UpdateTexture(ImTextureID texture, int width, int height, const ImU32* pixels) = 0;
	virtual void DestroyTexture(ImTextureID texture) = 0;

	// Let the user choose a file or folder. These return straight away, and Update calls the function later.
	virtual void ChooseFile(bool save, const std::vector<FileFilter>& filters, const std::string& currentPath, const FileCallback& chosen) = 0;
	virtual void ChooseFolder(const std::string& currentPath, const FileCallback& chosen) = 0;

	// The debugger calls this once in each frame, after it has checked which devices are loaded
	virtual void Update() = 0;

	virtual void ShowError(const std::string& title, const std::string& message) = 0;
};

#endif
