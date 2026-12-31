// Provides textures and windows for choosing files to the debugger, using SDL
#ifndef __DEBUGGERPLATFORM_H__
#define __DEBUGGERPLATFORM_H__
#include "../Debugger/IDebuggerPlatform.h"
#include <SDL3/SDL.h>
#include <memory>
#include <mutex>

class DebuggerPlatform :public IDebuggerPlatform
{
public:
	DebuggerPlatform(SDL_Window* window, SDL_Renderer* renderer);

	virtual ImTextureID CreateTexture(int width, int height);
	virtual void UpdateTexture(ImTextureID texture, int width, int height, const ImU32* pixels);
	virtual void DestroyTexture(ImTextureID texture);
	virtual void ChooseFile(bool save, const std::vector<FileFilter>& filters, const std::string& currentPath, const FileCallback& chosen);
	virtual void ChooseFolder(const std::string& currentPath, const FileCallback& chosen);
	virtual void Update();
	virtual void ShowError(const std::string& title, const std::string& message);

private:
	struct FileRequest
	{
		DebuggerPlatform* platform;
		std::vector<SDL_DialogFileFilter> filters;
		FileCallback chosen;
		std::string path;
		std::string errorMessage;
	};

private:
	static void SDLCALL FileChosen(void* request, const char* const* files, int filter);

private:
	SDL_Window* _window;
	SDL_Renderer* _renderer;
	std::mutex _fileMutex;
	std::vector<std::unique_ptr<FileRequest>> _chosenFiles;
};

#endif
