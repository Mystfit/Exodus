// Shows the debugger windows inside the libretro core, with the picture from the console in the space they leave. The debugger replaces
// the picture which the frontend would normally get from the console, and uses its mouse and keyboard.
#ifndef __COREDEBUGGER_H__
#define __COREDEBUGGER_H__
#include "libretro.h"
#include "FileWindow.h"
#include "FrontendWindow.h"
#include "GameFocus.h"
#include "OpenGLRenderer.h"
#include "../Common/EmulatorHost.h"
#include "../Common/Picture.h"
#include "../Common/Settings.h"
#include "../Debugger/Debugger.h"
#include <chrono>
#include <memory>
#include <string>
#include <vector>

class CoreDebugger :private IDebuggerPlatform
{
public:
	enum class Cursor
	{
		Automatic, // Only while the frontend hides the normal one
		Shown,
		Hidden
	};
	struct Options
	{
		int width = 0; // 0 for the same size as the window
		int height = 0;
		float scale = 0; // 0 for the same scale as the system
		Cursor cursor = Cursor::Automatic;
	};

	// The largest picture, which the frontend has to know from the start
	static constexpr int MaximumSize = 4096;

public:
	// The directory for files which the user saves, inside the one for everything that belongs to the debugger
	static std::string GetFilesDirectory(const std::string& directory) { return directory.empty()? "": (directory + "/Files"); }

	// If the directory is empty, nothing is kept
	CoreDebugger(EmulatorHost& host, const Picture& picture, const std::string& directory);
	~CoreDebugger();
	void SetOptions(const Options& options) { _options = options; }

	// The frontend's OpenGL context. StartContext returns false if it can't be used.
	bool StartContext(const retro_hw_render_callback& frontend);
	void StopContext();
	bool IsReady() const { return _renderer.IsReady(); }

	// The size of the whole picture which the frontend shows. UpdateSize returns true if it changed. Call it before drawing.
	bool UpdateSize();
	unsigned int GetWidth() const { return (unsigned int)_width; }
	unsigned int GetHeight() const { return (unsigned int)_height; }

	// Input. Keys can arrive at any time, and are used in the next frame. The frontend also uses the keyboard as a controller, so the
	// game shouldn't get any buttons while UsesKeyboard is true. That's when a key is held down, and it's for a window.
	void AddKey(bool down, unsigned int key, uint32_t character, uint16_t modifiers);
	void UpdateInput(retro_input_state_t getInputState);
	bool UsesKeyboard() const;

	// Draws everything into the frontend's picture. This is where the windows change or step the console. Don't call it unless the
	// renderer is ready.
	void Draw(bool pictureChanged);

	// Each ROM has its own breakpoints
	void LoadBreakpoints();
	void SaveBreakpoints();

private:
	struct KeyEvent { bool down; unsigned int key; uint32_t character; uint16_t modifiers; };

private:
	// IDebuggerPlatform functions
	virtual ImTextureID CreateTexture(int width, int height);
	virtual void UpdateTexture(ImTextureID texture, int width, int height, const ImU32* pixels);
	virtual void DestroyTexture(ImTextureID texture);
	virtual void ChooseFile(bool save, const std::vector<FileFilter>& filters, const std::string& currentPath, const FileCallback& chosen);
	virtual void ChooseFolder(const std::string& currentPath, const FileCallback& chosen);
	virtual void Update();
	virtual void ShowError(const std::string& title, const std::string& message);

private:
	void UpdateScale();
	void UpdateCursor();
	void HandleKeyDown(ImGuiKeyChord keyChord);
	void RunOneFrame();
	void DrawMenus();
	void DrawError();
	void UpdatePictureTexture(const ImVec2& size);
	void DrawPicture();
	std::string GetBreakpointsPath() const;

private:
	EmulatorHost& _host;
	const Picture& _picture;
	Options _options;
	FrontendWindow _window;
	GameFocus _gameFocus;
	int _width;
	int _height;
	float _scale = 1.0f;
	ImGuiStyle _normalStyle; // With a scale of 1
	std::string _directory;
	std::string _layoutPath;
	Settings _settings;
	OpenGLRenderer _renderer;
	PictureView _view;
	FileWindow _fileWindow;
	std::unique_ptr<Debugger> _debugger;
	std::vector<KeyEvent> _keyEvents;
	std::vector<std::string> _errors;
	std::chrono::steady_clock::time_point _lastDrawTime;

	ImTextureID _pictureTexture = ImTextureID_Invalid;
	std::vector<ImU32> _picturePixels;
	int _pictureWidth = 0;
	int _pictureHeight = 0;
	bool _pictureChanged = true;
};

#endif
