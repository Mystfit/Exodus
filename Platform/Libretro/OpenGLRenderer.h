// Draws the debugger windows with OpenGL, into the picture which belongs to the frontend. The OpenGL context can be replaced at any
// time, for example when the frontend goes to full screen, so this keeps a copy of every texture.
#ifndef __OPENGLRENDERER_H__
#define __OPENGLRENDERER_H__
#include "libretro.h"
#include "imgui.h"
#include <map>
#include <memory>

class OpenGLRenderer
{
public:
	// The frontend calls functions when the context is ready, and before it goes away. If it lost the context, it only calls the first.
	bool StartContext(const retro_hw_render_callback& frontend);
	void StopContext();

	// Call this before deleting the ImGui context. It doesn't use OpenGL, as the context may not be there any more.
	void Close();
	bool IsReady() const { return _ready; }

	// Textures don't need the context. Smooth ones blend pixels together when they're made larger.
	ImTextureID CreateTexture(int width, int height, bool smooth);
	void UpdateTexture(ImTextureID texture, int width, int height, const ImU32* pixels);
	void DestroyTexture(ImTextureID texture);

	void NewFrame();
	void Draw(ImDrawData& drawData);

private:
	struct Texture
	{
		std::unique_ptr<ImTextureData> data;
		bool smooth;
		bool destroyed;
	};
	struct Functions
	{
		void (*bindFramebuffer)(unsigned int target, unsigned int framebuffer);
		void (*disable)(unsigned int capability);
		void (*clearColor)(float red, float green, float blue, float alpha);
		void (*clear)(unsigned int mask);
	};

private:
	void ForgetContext();
	void UploadTextures();
	void UseTextures(ImDrawList& drawList) const;

private:
	retro_hw_render_callback _frontend = {};
	Functions _functions = {};
	bool _ready = false;
	std::map<ImTextureID, Texture> _textures;
	ImTextureID _lastTexture = ImTextureID_Invalid;
};

#endif
