// Finds out about the frontend's window, which libretro doesn't describe. The size comes from EGL or GLX, as the window is what the
// OpenGL context draws to. The scale and the size of each monitor come from Wayland or X11. Each part is optional, because other
// frontends and systems may not have any of these.
#ifndef __FRONTENDWINDOW_H__
#define __FRONTENDWINDOW_H__
#include <vector>

class FrontendWindow
{
public:
	struct Monitor
	{
		int width = 0; // In pixels
		int height = 0;
		float scale = 1.0f;
	};

public:
	// These are for the frontend's OpenGL context
	void StartContext();
	void StopContext();

	// Call this once a frame, while the frontend's context is active
	void Update();

	// These are 0 if the size isn't known
	int GetWidth() const { return _width; }
	int GetHeight() const { return _height; }

	// How much larger than normal the user has chosen to make everything, or 1 if it isn't known. With several monitors which have different
	// scales, this is only right for the first one, or when the window covers one.
	float GetScale() const;

	// True if the frontend itself went to full screen. A window manager can also make the window this large later, but the frontend then
	// doesn't know that it's full screen.
	bool IsFullScreen() const { return _fullScreen; }

private:
	enum class Library
	{
		None,
		EGL,
		GLX
	};
	struct Functions
	{
		void* (*getEGLContext)();
		void* (*getEGLDisplay)();
		void* (*getEGLSurface)(int type);
		unsigned int (*queryEGLSurface)(void* display, void* surface, int attribute, int* value);
		void* (*getGLXContext)();
		void* (*getGLXDisplay)();
		unsigned long (*getGLXDrawable)();
		void (*queryGLXDrawable)(void* display, unsigned long drawable, int attribute, unsigned int* value);
	};

private:
	void UpdateSize();
	const Monitor* FindCoveredMonitor() const;

private:
	Library _library = Library::None;
	Functions _functions = {};
	std::vector<Monitor> _monitors;
	int _width = 0;
	int _height = 0;
	bool _fullScreen = false;
	unsigned int _startFramesLeft = 0;
};

#endif
