#include "CoreDebugger.h"
#include "imgui_internal.h"
#include <algorithm>
#include <filesystem>
#include <cmath>
#include <float.h>
#include <string.h>

// Repeating each pixel of the picture a few times before it's made larger keeps it sharp, while the edges are still blended
static const int MaximumPixelRepeat = 4;

// The frontend gives the position of the mouse in this range, from one side of the picture to the other
static const float PointerRange = 0x7FFF;

// The size of the picture when there's no way to find the size of the window
static const int DefaultWidth = 1280;
static const int DefaultHeight = 720;

// The longest time between frames which the windows are told about, in seconds
static const float MaximumFrameTime = 0.25f;

//----------------------------------------------------------------------------------------------------------------------
// Setup
//----------------------------------------------------------------------------------------------------------------------
CoreDebugger::CoreDebugger(EmulatorHost& host, const Picture& picture, const std::string& directory)
:_host(host), _picture(picture), _width(DefaultWidth), _height(DefaultHeight), _directory(directory), _layoutPath(directory + "/Layout.ini"), _settings(directory + "/Settings.xml"), _view(picture), _fileWindow(GetFilesDirectory(directory)), _lastDrawTime(std::chrono::steady_clock::now())
{
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	if (!_directory.empty())
	{
		std::error_code error;
		std::filesystem::create_directories(_directory, error);
		_settings.Load();
		io.IniFilename = _layoutPath.c_str();
	}
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	io.DisplaySize = ImVec2((float)_width, (float)_height);
	io.Fonts->AddFontDefaultVector();
	_normalStyle = ImGui::GetStyle();

	_debugger.reset(new Debugger(_host, *this, _view));
	_debugger->LoadSettings(_settings);
}

//----------------------------------------------------------------------------------------------------------------------
CoreDebugger::~CoreDebugger()
{
	if (!_directory.empty())
	{
		_debugger->SaveSettings(_settings);
		_settings.Save();
	}
	_debugger.reset();
	_renderer.Close();
	ImGui::DestroyContext();
}

//----------------------------------------------------------------------------------------------------------------------
std::string CoreDebugger::GetBreakpointsPath() const
{
	return _directory + "/Breakpoints/" + _host.GetROMName() + ".xml";
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::LoadBreakpoints()
{
	if (!_directory.empty() && !_host.LoadBreakpoints(GetBreakpointsPath()))
	{
		ShowError("Could not load the breakpoints", _host.GetErrorMessage());
	}
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::SaveBreakpoints()
{
	if (!_directory.empty() && !_host.SaveBreakpoints(GetBreakpointsPath()))
	{
		ShowError("Could not save the breakpoints", _host.GetErrorMessage());
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Display
//----------------------------------------------------------------------------------------------------------------------
bool CoreDebugger::StartContext(const retro_hw_render_callback& frontend)
{
	_window.StartContext();
	return _renderer.StartContext(frontend);
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::StopContext()
{
	_window.StopContext();
	_renderer.StopContext();
}

//----------------------------------------------------------------------------------------------------------------------
bool CoreDebugger::UpdateSize()
{
	_window.Update();
	int width = _options.width;
	int height = _options.height;
	if ((width <= 0) || (height <= 0))
	{
		width = _window.GetWidth();
		height = _window.GetHeight();
	}
	if ((width <= 0) || (height <= 0))
	{
		width = DefaultWidth;
		height = DefaultHeight;
	}

	// The frontend makes the picture fill the window, so keep the shape of a window which is too large
	int longestSide = std::max(width, height);
	if (longestSide > MaximumSize)
	{
		width = std::max((width * MaximumSize) / longestSide, 1);
		height = std::max((height * MaximumSize) / longestSide, 1);
	}
	bool changed = (width != _width) || (height != _height);
	_width = width;
	_height = height;
	ImGui::GetIO().DisplaySize = ImVec2((float)width, (float)height);
	UpdateScale();
	UpdateCursor();
	return changed;
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::UpdateScale()
{
	float scale = _options.scale;
	if (scale <= 0)
	{
		// The frontend also changes the size of the picture if it isn't the same as the window
		scale = _window.GetScale();
		if (_window.GetHeight() > 0)
		{
			scale *= (float)_height / (float)_window.GetHeight();
		}
	}
	if (scale != _scale)
	{
		_scale = scale;
		ImGuiStyle style = _normalStyle;
		style.ScaleAllSizes(scale);
		style.FontScaleDpi = scale;
		ImGui::GetStyle() = style;
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Two cursors are confusing, but without any the mouse can't be used. So draw one if there's no way to know.
void CoreDebugger::UpdateCursor()
{
	bool windowKnown = (_window.GetWidth() > 0);
	bool hiddenByFrontend = !windowKnown || _window.IsFullScreen() || _gameFocus.IsOn();
	ImGui::GetIO().MouseDrawCursor = (_options.cursor == Cursor::Shown) || ((_options.cursor == Cursor::Automatic) && hiddenByFrontend);
}

//----------------------------------------------------------------------------------------------------------------------
// Input
//----------------------------------------------------------------------------------------------------------------------
static ImGuiKey GetKey(unsigned int key)
{
	// Each of these is in the same order in both lists
	struct KeyRange { unsigned int first; unsigned int last; ImGuiKey key; };
	static const KeyRange ranges[] =
	{
		{RETROK_0, RETROK_9, ImGuiKey_0},
		{RETROK_a, RETROK_z, ImGuiKey_A},
		{RETROK_KP0, RETROK_KP9, ImGuiKey_Keypad0},
		{RETROK_F1, RETROK_F15, ImGuiKey_F1}
	};
	struct KeyMapping { unsigned int retroKey; ImGuiKey key; };
	static const KeyMapping mappings[] =
	{
		{RETROK_BACKSPACE, ImGuiKey_Backspace},
		{RETROK_TAB, ImGuiKey_Tab},
		{RETROK_RETURN, ImGuiKey_Enter},
		{RETROK_PAUSE, ImGuiKey_Pause},
		{RETROK_ESCAPE, ImGuiKey_Escape},
		{RETROK_SPACE, ImGuiKey_Space},
		{RETROK_QUOTE, ImGuiKey_Apostrophe},
		{RETROK_COMMA, ImGuiKey_Comma},
		{RETROK_MINUS, ImGuiKey_Minus},
		{RETROK_PERIOD, ImGuiKey_Period},
		{RETROK_SLASH, ImGuiKey_Slash},
		{RETROK_SEMICOLON, ImGuiKey_Semicolon},
		{RETROK_EQUALS, ImGuiKey_Equal},
		{RETROK_LEFTBRACKET, ImGuiKey_LeftBracket},
		{RETROK_BACKSLASH, ImGuiKey_Backslash},
		{RETROK_RIGHTBRACKET, ImGuiKey_RightBracket},
		{RETROK_BACKQUOTE, ImGuiKey_GraveAccent},
		{RETROK_DELETE, ImGuiKey_Delete},
		{RETROK_KP_PERIOD, ImGuiKey_KeypadDecimal},
		{RETROK_KP_DIVIDE, ImGuiKey_KeypadDivide},
		{RETROK_KP_MULTIPLY, ImGuiKey_KeypadMultiply},
		{RETROK_KP_MINUS, ImGuiKey_KeypadSubtract},
		{RETROK_KP_PLUS, ImGuiKey_KeypadAdd},
		{RETROK_KP_ENTER, ImGuiKey_KeypadEnter},
		{RETROK_KP_EQUALS, ImGuiKey_KeypadEqual},
		{RETROK_UP, ImGuiKey_UpArrow},
		{RETROK_DOWN, ImGuiKey_DownArrow},
		{RETROK_RIGHT, ImGuiKey_RightArrow},
		{RETROK_LEFT, ImGuiKey_LeftArrow},
		{RETROK_INSERT, ImGuiKey_Insert},
		{RETROK_HOME, ImGuiKey_Home},
		{RETROK_END, ImGuiKey_End},
		{RETROK_PAGEUP, ImGuiKey_PageUp},
		{RETROK_PAGEDOWN, ImGuiKey_PageDown},
		{RETROK_NUMLOCK, ImGuiKey_NumLock},
		{RETROK_CAPSLOCK, ImGuiKey_CapsLock},
		{RETROK_SCROLLOCK, ImGuiKey_ScrollLock},
		{RETROK_RSHIFT, ImGuiKey_RightShift},
		{RETROK_LSHIFT, ImGuiKey_LeftShift},
		{RETROK_RCTRL, ImGuiKey_RightCtrl},
		{RETROK_LCTRL, ImGuiKey_LeftCtrl},
		{RETROK_RALT, ImGuiKey_RightAlt},
		{RETROK_LALT, ImGuiKey_LeftAlt},
		{RETROK_RSUPER, ImGuiKey_RightSuper},
		{RETROK_LSUPER, ImGuiKey_LeftSuper},
		{RETROK_PRINT, ImGuiKey_PrintScreen},
		{RETROK_MENU, ImGuiKey_Menu},
		{RETROK_OEM_102, ImGuiKey_Oem102}
	};
	for (const KeyRange& range : ranges)
	{
		if ((key >= range.first) && (key <= range.last))
		{
			return (ImGuiKey)(range.key + (int)(key - range.first));
		}
	}
	for (const KeyMapping& mapping : mappings)
	{
		if (mapping.retroKey == key)
		{
			return mapping.key;
		}
	}
	return ImGuiKey_None;
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::AddKey(bool down, unsigned int key, uint32_t character, uint16_t modifiers)
{
	_gameFocus.AddKey(down, key);
	_keyEvents.push_back({down, key, character, modifiers});
}

//----------------------------------------------------------------------------------------------------------------------
bool CoreDebugger::UsesKeyboard() const
{
	return _gameFocus.IsKeyHeld() && (ImGui::GetIO().WantTextInput || _debugger->UsesKeyboard());
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::UpdateInput(retro_input_state_t getInputState)
{
	// Mouse. Only the pointer has its position in the picture.
	ImGuiIO& io = ImGui::GetIO();
	auto getMouse = [&](unsigned int id) { return getInputState(0, RETRO_DEVICE_MOUSE, 0, id) != 0; };
	auto getPosition = [&](unsigned int id, unsigned int size) { return ((((float)getInputState(0, RETRO_DEVICE_POINTER, 0, id) / PointerRange) + 1.0f) / 2.0f) * (float)size; };
	io.AddMousePosEvent(getPosition(RETRO_DEVICE_ID_POINTER_X, GetWidth()), getPosition(RETRO_DEVICE_ID_POINTER_Y, GetHeight()));
	io.AddMouseButtonEvent(ImGuiMouseButton_Left, getMouse(RETRO_DEVICE_ID_MOUSE_LEFT) || (getInputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) != 0));
	io.AddMouseButtonEvent(ImGuiMouseButton_Right, getMouse(RETRO_DEVICE_ID_MOUSE_RIGHT));
	io.AddMouseButtonEvent(ImGuiMouseButton_Middle, getMouse(RETRO_DEVICE_ID_MOUSE_MIDDLE));
	float wheelY = (getMouse(RETRO_DEVICE_ID_MOUSE_WHEELUP)? 1.0f: 0.0f) - (getMouse(RETRO_DEVICE_ID_MOUSE_WHEELDOWN)? 1.0f: 0.0f);
	float wheelX = (getMouse(RETRO_DEVICE_ID_MOUSE_HORIZ_WHEELUP)? 1.0f: 0.0f) - (getMouse(RETRO_DEVICE_ID_MOUSE_HORIZ_WHEELDOWN)? 1.0f: 0.0f);
	if ((wheelX != 0) || (wheelY != 0))
	{
		io.AddMouseWheelEvent(wheelX, wheelY);
	}

	// Keyboard. Ask which keys are held, as the event for releasing one could be missing.
	_gameFocus.Update(getInputState);
	std::vector<KeyEvent> keyEvents;
	keyEvents.swap(_keyEvents);
	for (const KeyEvent& event : keyEvents)
	{
		bool control = ((event.modifiers & RETROKMOD_CTRL) != 0);
		bool shift = ((event.modifiers & RETROKMOD_SHIFT) != 0);
		bool alt = ((event.modifiers & RETROKMOD_ALT) != 0);
		io.AddKeyEvent(ImGuiMod_Ctrl, control);
		io.AddKeyEvent(ImGuiMod_Shift, shift);
		io.AddKeyEvent(ImGuiMod_Alt, alt);
		ImGuiKey key = GetKey(event.key);
		if (key != ImGuiKey_None)
		{
			io.AddKeyEvent(key, event.down);
			if (event.down)
			{
				HandleKeyDown(key | (control? ImGuiMod_Ctrl: 0) | (shift? ImGuiMod_Shift: 0) | (alt? ImGuiMod_Alt: 0));
			}
		}

		// Some frontends give a character for shortcuts and for keys like Backspace too
		if (event.down && (control == alt) && (event.character >= ' ') && (event.character != RETROK_DELETE))
		{
			io.AddInputCharacter(event.character);
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::HandleKeyDown(ImGuiKeyChord keyChord)
{
	if (_debugger->HandleKeyDown(keyChord))
	{
		return;
	}
	switch (keyChord)
	{
	case ImGuiKey_F2:
		_host.Stop();
		break;
	case ImGuiKey_F3:
		_host.Run();
		break;
	case ImGuiKey_F3 | ImGuiMod_Shift:
		RunOneFrame();
		break;
	case ImGuiKey_W | ImGuiMod_Ctrl:
		_debugger->ChooseLayout(false);
		break;
	default:
		break;
	}
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::RunOneFrame()
{
	_host.Stop();
	_host.RunFrame();
}

//----------------------------------------------------------------------------------------------------------------------
// Drawing
//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::Draw(bool pictureChanged)
{
	_pictureChanged |= pictureChanged;
	std::chrono::steady_clock::time_point time = std::chrono::steady_clock::now();
	ImGui::GetIO().DeltaTime = std::clamp(std::chrono::duration<float>(time - _lastDrawTime).count(), FLT_MIN, MaximumFrameTime);
	_lastDrawTime = time;

	_debugger->ApplyLayout();
	_renderer.NewFrame();
	ImGui::NewFrame();
	DrawMenus();
	_debugger->DrawWindows();
	DrawPicture();
	ImGui::Render();
	_renderer.Draw(*ImGui::GetDrawData());
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::DrawMenus()
{
	if (!ImGui::BeginMainMenuBar())
	{
		return;
	}
	bool running = _host.IsRunning();
	if (ImGui::BeginMenu("System"))
	{
		if (ImGui::MenuItem("Pause", "F2", false, running))
		{
			_host.Stop();
		}
		if (ImGui::MenuItem("Run", "F3", false, !running))
		{
			_host.Run();
		}
		if (ImGui::MenuItem("Run One Frame", "Shift+F3"))
		{
			RunOneFrame();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Press Reset Button"))
		{
			_host.SoftReset();
		}
		ImGui::Separator();
		ImGui::TextDisabled("The keys only work here while RetroArch's Game Focus is on");
		ImGui::EndMenu();
	}
	_debugger->DrawMenu();
	if (!running)
	{
		static const char* const text = "Paused";
		ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(text).x - (ImGui::GetStyle().ItemSpacing.x * 2));
		ImGui::TextDisabled("%s", text);
	}
	ImGui::EndMainMenuBar();
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::UpdatePictureTexture(const ImVec2& size)
{
	int width = _picture.GetWidth();
	int height = _picture.GetHeight();
	int repeatX = std::clamp((int)std::ceil(size.x / (float)width), 1, MaximumPixelRepeat);
	int repeatY = std::clamp((int)std::ceil(size.y / (float)height), 1, MaximumPixelRepeat);
	int textureWidth = width * repeatX;
	int textureHeight = height * repeatY;
	if ((_pictureTexture == ImTextureID_Invalid) || (textureWidth != _pictureWidth) || (textureHeight != _pictureHeight))
	{
		if (_pictureTexture != ImTextureID_Invalid)
		{
			_renderer.DestroyTexture(_pictureTexture);
		}
		_pictureTexture = _renderer.CreateTexture(textureWidth, textureHeight, true);
		_pictureWidth = textureWidth;
		_pictureHeight = textureHeight;
	}
	else if (!_pictureChanged)
	{
		return;
	}
	_pictureChanged = false;

	_picturePixels.resize((size_t)textureWidth * (size_t)textureHeight);
	for (int y = 0; y < height; ++y)
	{
		const unsigned int* source = _picture.GetPixels() + ((size_t)y * (size_t)width);
		ImU32* line = &_picturePixels[(size_t)y * (size_t)repeatY * (size_t)textureWidth];
		for (int x = 0; x < width; ++x)
		{
			std::fill_n(line + (x * repeatX), repeatX, (ImU32)source[x] | IM_COL32_A_MASK);
		}
		for (int i = 1; i < repeatY; ++i)
		{
			memcpy(line + ((size_t)i * (size_t)textureWidth), line, (size_t)textureWidth * sizeof(ImU32));
		}
	}
	_renderer.UpdateTexture(_pictureTexture, textureWidth, textureHeight, _picturePixels.data());
}

//----------------------------------------------------------------------------------------------------------------------
// Draws the picture in the space which the windows leave
void CoreDebugger::DrawPicture()
{
	const ImGuiDockNode* centre = ImGui::DockBuilderGetCentralNode(_debugger->GetDockSpaceID());
	if (_picture.IsEmpty() || (centre == nullptr) || (centre->Size.x < 1) || (centre->Size.y < 1))
	{
		return;
	}
	float aspectRatio = (float)_picture.GetAspectRatio();
	float height = std::min(centre->Size.y, centre->Size.x / aspectRatio);
	ImVec2 size(std::round(height * aspectRatio), std::round(height));
	ImVec2 position(std::floor(centre->Pos.x + ((centre->Size.x - size.x) / 2)), std::floor(centre->Pos.y + ((centre->Size.y - size.y) / 2)));
	UpdatePictureTexture(size);
	_view.SetArea(position, size);
	ImDrawList& drawList = *ImGui::GetBackgroundDrawList();
	drawList.AddImage(_pictureTexture, position, ImVec2(position.x + size.x, position.y + size.y));
	_view.DrawOverlays(drawList, _host.GetVDP());
}

//----------------------------------------------------------------------------------------------------------------------
// IDebuggerPlatform functions
//----------------------------------------------------------------------------------------------------------------------
ImTextureID CoreDebugger::CreateTexture(int width, int height)
{
	return _renderer.CreateTexture(width, height, false);
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::UpdateTexture(ImTextureID texture, int width, int height, const ImU32* pixels)
{
	_renderer.UpdateTexture(texture, width, height, pixels);
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::DestroyTexture(ImTextureID texture)
{
	_renderer.DestroyTexture(texture);
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::ChooseFile(bool save, const std::vector<FileFilter>& filters, const std::string& currentPath, const FileCallback& chosen)
{
	_fileWindow.Open(save, filters, currentPath, chosen);
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::ChooseFolder(const std::string&, const FileCallback&)
{
	// None of the debugger windows use this, only the preferences of the application
	ShowError("Could not choose a folder", "The folder is always " + GetFilesDirectory(_directory));
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::Update()
{
	_fileWindow.Draw();
	DrawError();
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::ShowError(const std::string& title, const std::string& message)
{
	_errors.push_back(title + "\n" + message);
}

//----------------------------------------------------------------------------------------------------------------------
void CoreDebugger::DrawError()
{
	static const char* const title = "Error";
	if (_errors.empty())
	{
		return;
	}
	if (!ImGui::IsPopupOpen(title))
	{
		ImGui::OpenPopup(title);
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		ImGui::TextUnformatted(_errors.front().c_str());
		if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			_errors.erase(_errors.begin());
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}
