#include "FrontendWindow.h"
#include "Monitors.h"
#include <dlfcn.h>
#include <stdlib.h>

// From the EGL and GLX specifications
static const int EGLHeight = 0x3056;
static const int EGLWidth = 0x3057;
static const int EGLDraw = 0x3059;
static const int GLXWidth = 0x801D;
static const int GLXHeight = 0x801E;

// A window manager can take a moment to make a new window full screen
static const unsigned int StartFrameCount = 60;

// The size of a monitor can be rounded when it has a scale
static const int SizeTolerance = 2;

//----------------------------------------------------------------------------------------------------------------------
template<class T> static bool GetFunction(void* library, const char* name, T& function)
{
	function = (library != nullptr)? (T)dlsym(library, name): nullptr;
	return (function != nullptr);
}

//----------------------------------------------------------------------------------------------------------------------
void FrontendWindow::StartContext()
{
	StopContext();

	// The frontend's function for finding OpenGL functions isn't enough, because GLX can return something for the name of an EGL function,
	// and the other way around. So use the library itself, if the frontend has loaded it, and check that it has the current context.
	void* library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_NOLOAD);
	bool useEGL = GetFunction(library, "eglGetCurrentContext", _functions.getEGLContext) && GetFunction(library, "eglGetCurrentDisplay", _functions.getEGLDisplay)
		&& GetFunction(library, "eglGetCurrentSurface", _functions.getEGLSurface) && GetFunction(library, "eglQuerySurface", _functions.queryEGLSurface) && (_functions.getEGLContext() != nullptr);
	library = useEGL? nullptr: dlopen("libGL.so.1", RTLD_NOW | RTLD_NOLOAD);
	bool useGLX = GetFunction(library, "glXGetCurrentContext", _functions.getGLXContext) && GetFunction(library, "glXGetCurrentDisplay", _functions.getGLXDisplay)
		&& GetFunction(library, "glXGetCurrentDrawable", _functions.getGLXDrawable) && GetFunction(library, "glXQueryDrawable", _functions.queryGLXDrawable) && (_functions.getGLXContext() != nullptr);
	_library = useEGL? Library::EGL: (useGLX? Library::GLX: Library::None);
	_startFramesLeft = StartFrameCount;
}

//----------------------------------------------------------------------------------------------------------------------
void FrontendWindow::StopContext()
{
	_library = Library::None;
	_width = 0;
	_height = 0;
	_fullScreen = false;
}

//----------------------------------------------------------------------------------------------------------------------
void FrontendWindow::Update()
{
	int previousWidth = _width;
	int previousHeight = _height;
	UpdateSize();
	if ((_width != previousWidth) || (_height != previousHeight))
	{
		// This is also how a window finds out that it moved to another monitor, or that the scale changed
		_monitors = FindMonitors((_library == Library::GLX)? _functions.getGLXDisplay(): nullptr);
	}
	bool covered = (FindCoveredMonitor() != nullptr);
	if (_startFramesLeft > 0)
	{
		--_startFramesLeft;
		_fullScreen = covered;
	}
	_fullScreen &= covered;
}

//----------------------------------------------------------------------------------------------------------------------
void FrontendWindow::UpdateSize()
{
	int width = 0;
	int height = 0;
	if (_library == Library::EGL)
	{
		void* display = _functions.getEGLDisplay();
		void* surface = _functions.getEGLSurface(EGLDraw);
		if ((surface != nullptr) && (!_functions.queryEGLSurface(display, surface, EGLWidth, &width) || !_functions.queryEGLSurface(display, surface, EGLHeight, &height)))
		{
			width = 0;
		}
	}
	else if (_library == Library::GLX)
	{
		void* display = _functions.getGLXDisplay();
		unsigned long drawable = _functions.getGLXDrawable();
		if ((display != nullptr) && (drawable != 0))
		{
			unsigned int value = 0;
			_functions.queryGLXDrawable(display, drawable, GLXWidth, &value);
			width = (int)value;
			value = 0;
			_functions.queryGLXDrawable(display, drawable, GLXHeight, &value);
			height = (int)value;
		}
	}
	bool known = (width > 0) && (height > 0);
	_width = known? width: 0;
	_height = known? height: 0;
}

//----------------------------------------------------------------------------------------------------------------------
const FrontendWindow::Monitor* FrontendWindow::FindCoveredMonitor() const
{
	for (const Monitor& monitor : _monitors)
	{
		if ((abs(monitor.width - _width) <= SizeTolerance) && (abs(monitor.height - _height) <= SizeTolerance))
		{
			return &monitor;
		}
	}
	return nullptr;
}

//----------------------------------------------------------------------------------------------------------------------
float FrontendWindow::GetScale() const
{
	const Monitor* monitor = FindCoveredMonitor();
	if (monitor != nullptr)
	{
		return monitor->scale;
	}
	return _monitors.empty()? 1.0f: _monitors.front().scale;
}
