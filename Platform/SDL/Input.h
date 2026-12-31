// Turns the keyboard and gamepads into Mega Drive controllers
#ifndef __INPUT_H__
#define __INPUT_H__
#include "../Common/EmulatorHost.h"
#include "../Common/Settings.h"
#include <SDL3/SDL.h>
#include <string>
#include <vector>

class Input
{
public:
	// Enumerations
	enum class Source { Keyboard, Gamepad };

public:
	~Input();

	void LoadSettings(const Settings& settings);
	void SaveSettings(Settings& settings) const;
	void ResetToDefaults();

	// Returns true if the event was used to choose a key or button, in which case it shouldn't do anything else
	bool HandleEvent(const SDL_Event& event);
	void UpdateControllers(EmulatorHost& host, bool keyboardAvailable) const;

	// The first gamepad controls the first port, and so on. This returns an empty string if there isn't one.
	std::string GetGamepadName(unsigned int port) const;

	// Choosing which key or gamepad button to use. After calling StartChoosing, the next one which is pressed is used. Escape
	// removes the current one.
	void StartChoosing(unsigned int port, EmulatorHost::Button button, Source source);
	void StopChoosing();
	bool IsChoosing() const;
	bool IsChoosing(unsigned int port, EmulatorHost::Button button, Source source) const;
	std::string GetDescription(unsigned int port, EmulatorHost::Button button, Source source) const;

private:
	// Structures
	struct GamepadControl
	{
		SDL_GamepadButton button = SDL_GAMEPAD_BUTTON_INVALID;
		SDL_GamepadAxis axis = SDL_GAMEPAD_AXIS_INVALID;
		int axisDirection = 0;
	};
	struct Port
	{
		SDL_Scancode keys[(size_t)EmulatorHost::Button::Count] = {};
		GamepadControl gamepadControls[(size_t)EmulatorHost::Button::Count];
	};

private:
	static std::string GetSettingName(unsigned int port, unsigned int button, Source source);
	static std::string GamepadControlToString(const GamepadControl& control);
	static GamepadControl StringToGamepadControl(const std::string& string);

private:
	Port _ports[EmulatorHost::ControllerPortCount];
	std::vector<SDL_Gamepad*> _gamepads;
	bool _choosing = false;
	unsigned int _choosingPort = 0;
	unsigned int _choosingButton = 0;
	Source _choosingSource = Source::Keyboard;
};

#endif
