#include "OpenGLRenderer.h"
#include "backends/imgui_impl_opengl3.h"
#include <string.h>

// From the OpenGL specification. These are the only ones which are needed here, as ImGui does the rest.
static const unsigned int GLFramebuffer = 0x8D40;
static const unsigned int GLScissorTest = 0x0C11;
static const unsigned int GLColorBufferBit = 0x4000;

// Part of ImGui's OpenGL backend, which its header doesn't declare. This uses the given function to find the OpenGL functions, as only
// the frontend knows how its context was created.
extern "C" int imgl3wInit2(retro_proc_address_t (*getFunction)(const char* name));

//----------------------------------------------------------------------------------------------------------------------
// Context
//----------------------------------------------------------------------------------------------------------------------
template<class T> static bool GetFunction(const retro_hw_render_callback& frontend, const char* name, T& function)
{
	function = (T)frontend.get_proc_address(name);
	return (function != nullptr);
}

//----------------------------------------------------------------------------------------------------------------------
bool OpenGLRenderer::StartContext(const retro_hw_render_callback& frontend)
{
	Close();
	_frontend = frontend;
	bool result = GetFunction(frontend, "glBindFramebuffer", _functions.bindFramebuffer) && GetFunction(frontend, "glDisable", _functions.disable)
		&& GetFunction(frontend, "glClearColor", _functions.clearColor) && GetFunction(frontend, "glClear", _functions.clear);

	// A core context doesn't have to support the version which ImGui uses by default
	_ready = result && (imgl3wInit2(frontend.get_proc_address) == 0) && ImGui_ImplOpenGL3_Init((frontend.context_type == RETRO_HW_CONTEXT_OPENGL_CORE)? "#version 150": nullptr);
	return _ready;
}

//----------------------------------------------------------------------------------------------------------------------
void OpenGLRenderer::StopContext()
{
	if (!_ready)
	{
		return;
	}

	// As the pixels are still there, ImGui changes the status of each texture so that it's created again next time
	for (std::pair<const ImTextureID, Texture>& texture : _textures)
	{
		ImTextureData& data = *texture.second.data;
		if (data.TexID != ImTextureID_Invalid)
		{
			data.UnusedFrames = 1;
			data.SetStatus(ImTextureStatus_WantDestroy);
			ImGui_ImplOpenGL3_UpdateTexture(&data);
		}
	}
	ImGui_ImplOpenGL3_Shutdown();
	_ready = false;
}

//----------------------------------------------------------------------------------------------------------------------
void OpenGLRenderer::Close()
{
	if (_ready)
	{
		ForgetContext();
	}
}

//----------------------------------------------------------------------------------------------------------------------
// The context has gone, and everything in it. The names of its objects could now belong to the frontend, so don't delete them.
void OpenGLRenderer::ForgetContext()
{
	auto forget = [](ImTextureData& data)
	{
		data.SetTexID(ImTextureID_Invalid);
		data.SetStatus((data.Pixels != nullptr)? ImTextureStatus_WantCreate: ImTextureStatus_Destroyed);
	};
	for (std::pair<const ImTextureID, Texture>& texture : _textures)
	{
		forget(*texture.second.data);
	}
	for (ImTextureData* data : ImGui::GetPlatformIO().Textures)
	{
		forget(*data);
	}
	ImGui::GetPlatformIO().ClearRendererHandlers();
	ImGui::GetIO().BackendRendererUserData = nullptr;
	ImGui::GetIO().BackendRendererName = nullptr;
	_ready = false;
}

//----------------------------------------------------------------------------------------------------------------------
// Textures
//----------------------------------------------------------------------------------------------------------------------
ImTextureID OpenGLRenderer::CreateTexture(int width, int height, bool smooth)
{
	Texture& texture = _textures[++_lastTexture];
	texture.data.reset(new ImTextureData());
	texture.data->Create(ImTextureFormat_RGBA32, width, height);
	texture.data->SetStatus(ImTextureStatus_WantCreate);
	texture.smooth = smooth;
	texture.destroyed = false;
	return _lastTexture;
}

//----------------------------------------------------------------------------------------------------------------------
void OpenGLRenderer::UpdateTexture(ImTextureID texture, int width, int height, const ImU32* pixels)
{
	ImTextureData& data = *_textures.at(texture).data;
	for (int y = 0; y < height; ++y)
	{
		memcpy(data.GetPixelsAt(0, y), pixels + ((size_t)y * (size_t)width), (size_t)width * sizeof(ImU32));
	}
	if (data.Status != ImTextureStatus_WantCreate)
	{
		ImTextureRect area = {0, 0, (unsigned short)width, (unsigned short)height};
		data.Updates.push_back(area);
		data.SetStatus(ImTextureStatus_WantUpdates);
	}
}

//----------------------------------------------------------------------------------------------------------------------
void OpenGLRenderer::DestroyTexture(ImTextureID texture)
{
	_textures.at(texture).destroyed = true;
}

//----------------------------------------------------------------------------------------------------------------------
void OpenGLRenderer::UploadTextures()
{
	for (std::map<ImTextureID, Texture>::iterator i = _textures.begin(); i != _textures.end(); )
	{
		ImTextureData& data = *i->second.data;
		if (i->second.destroyed)
		{
			if (data.TexID != ImTextureID_Invalid)
			{
				data.UnusedFrames = 1;
				data.SetStatus(ImTextureStatus_WantDestroy);
				ImGui_ImplOpenGL3_UpdateTexture(&data);
			}
			i = _textures.erase(i);
			continue;
		}
		if (data.Status != ImTextureStatus_OK)
		{
			ImGui_ImplOpenGL3_UpdateTexture(&data);
			data.Updates.resize(0);
		}
		++i;
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Replaces our names for textures with the real ones, and turns off blending for the ones which aren't smooth
void OpenGLRenderer::UseTextures(ImDrawList& drawList) const
{
	ImVector<ImDrawCmd> commands;
	auto addCallback = [&](ImDrawCallback callback)
	{
		ImDrawCmd command;
		command.UserCallback = callback;
		commands.push_back(command);
	};
	for (ImDrawCmd& command : drawList.CmdBuffer)
	{
		// Textures which belong to ImGui have data
		if ((command.UserCallback != nullptr) || (command.TexRef._TexData != nullptr))
		{
			commands.push_back(command);
			continue;
		}
		std::map<ImTextureID, Texture>::const_iterator texture = _textures.find(command.TexRef._TexID);
		if (texture == _textures.end())
		{
			continue;
		}
		command.TexRef = texture->second.data->GetTexRef();
		if (texture->second.smooth)
		{
			commands.push_back(command);
			continue;
		}
		addCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest);
		commands.push_back(command);
		addCallback(ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear);
	}
	drawList.CmdBuffer.swap(commands);
}

//----------------------------------------------------------------------------------------------------------------------
// Drawing
//----------------------------------------------------------------------------------------------------------------------
void OpenGLRenderer::NewFrame()
{
	ImGui_ImplOpenGL3_NewFrame();
}

//----------------------------------------------------------------------------------------------------------------------
void OpenGLRenderer::Draw(ImDrawData& drawData)
{
	UploadTextures();
	for (ImDrawList* drawList : drawData.CmdLists)
	{
		UseTextures(*drawList);
	}
	_functions.bindFramebuffer(GLFramebuffer, (unsigned int)_frontend.get_current_framebuffer());
	_functions.disable(GLScissorTest);
	_functions.clearColor(0, 0, 0, 1);
	_functions.clear(GLColorBufferBit);
	ImGui_ImplOpenGL3_RenderDrawData(&drawData);
}
