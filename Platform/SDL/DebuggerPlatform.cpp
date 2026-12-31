#include "DebuggerPlatform.h"

//----------------------------------------------------------------------------------------------------------------------
DebuggerPlatform::DebuggerPlatform(SDL_Window* window, SDL_Renderer* renderer)
:_window(window), _renderer(renderer)
{ }

//----------------------------------------------------------------------------------------------------------------------
// Textures
//----------------------------------------------------------------------------------------------------------------------
static SDL_Texture* GetTexture(ImTextureID texture)
{
	return (SDL_Texture*)(intptr_t)texture;
}

//----------------------------------------------------------------------------------------------------------------------
ImTextureID DebuggerPlatform::CreateTexture(int width, int height)
{
	SDL_Texture* texture = SDL_CreateTexture(_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, width, height);
	if (texture == nullptr)
	{
		return ImTextureID_Invalid;
	}
	SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
	return (ImTextureID)(intptr_t)texture;
}

//----------------------------------------------------------------------------------------------------------------------
void DebuggerPlatform::UpdateTexture(ImTextureID texture, int width, int height, const ImU32* pixels)
{
	SDL_Rect area = {0, 0, width, height};
	SDL_UpdateTexture(GetTexture(texture), &area, pixels, width * (int)sizeof(ImU32));
}

//----------------------------------------------------------------------------------------------------------------------
void DebuggerPlatform::DestroyTexture(ImTextureID texture)
{
	SDL_DestroyTexture(GetTexture(texture));
}

//----------------------------------------------------------------------------------------------------------------------
// Files
//----------------------------------------------------------------------------------------------------------------------
void SDLCALL DebuggerPlatform::FileChosen(void* requestPointer, const char* const* files, int)
{
	// This may be called from another thread
	std::unique_ptr<FileRequest> request((FileRequest*)requestPointer);
	if ((files == nullptr) || (*files != nullptr))
	{
		request->path = (files != nullptr)? *files: "";
		request->errorMessage = (files != nullptr)? "": SDL_GetError();
		DebuggerPlatform* platform = request->platform;
		std::unique_lock<std::mutex> lock(platform->_fileMutex);
		platform->_chosenFiles.push_back(std::move(request));
	}
}

//----------------------------------------------------------------------------------------------------------------------
void DebuggerPlatform::ChooseFile(bool save, const std::vector<FileFilter>& filters, const std::string& currentPath, const FileCallback& chosen)
{
	FileRequest* request = new FileRequest();
	request->platform = this;
	request->chosen = chosen;
	for (const FileFilter& filter : filters)
	{
		request->filters.push_back({filter.name, filter.pattern});
	}
	const char* path = currentPath.empty()? nullptr: currentPath.c_str();
	if (save)
	{
		SDL_ShowSaveFileDialog(FileChosen, request, _window, request->filters.data(), (int)request->filters.size(), path);
	}
	else
	{
		SDL_ShowOpenFileDialog(FileChosen, request, _window, request->filters.data(), (int)request->filters.size(), path, false);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void DebuggerPlatform::ChooseFolder(const std::string& currentPath, const FileCallback& chosen)
{
	FileRequest* request = new FileRequest();
	request->platform = this;
	request->chosen = chosen;
	SDL_ShowOpenFolderDialog(FileChosen, request, _window, currentPath.empty()? nullptr: currentPath.c_str(), false);
}

//----------------------------------------------------------------------------------------------------------------------
void DebuggerPlatform::Update()
{
	std::vector<std::unique_ptr<FileRequest>> chosenFiles;
	{
		std::unique_lock<std::mutex> lock(_fileMutex);
		chosenFiles.swap(_chosenFiles);
	}
	for (const std::unique_ptr<FileRequest>& request : chosenFiles)
	{
		if (!request->path.empty())
		{
			request->chosen(request->path);
		}
		else
		{
			ShowError("Could not show the file window", request->errorMessage);
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
void DebuggerPlatform::ShowError(const std::string& title, const std::string& message)
{
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), message.c_str(), _window);
}
