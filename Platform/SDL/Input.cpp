#include "Input.h"
#include <algorithm>

static const unsigned int ButtonCount = (unsigned int)EmulatorHost::Button::Count;
static const int AxisThreshold = 16000;

// These are in the order of EmulatorHost::Button. The keyboard only controls the first port by default. Apart from Start, these are
// the keys which the existing versions of Exodus use.
static const SDL_Scancode DefaultKeys[ButtonCount] = {SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C,
	SDL_SCANCODE_RETURN, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D, SDL_SCANCODE_F};
static const SDL_GamepadButton DefaultGamepadButtons[ButtonCount] = {SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
	SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_NORTH,
	SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_BACK};

//----------------------------------------------------------------------------------------------------------------------
Input::~Input()
{
	for (SDL_Gamepad* gamepad : _gamepads)
	{
		SDL_CloseGamepad(gamepad);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Settings
//----------------------------------------------------------------------------------------------------------------------
void Input::ResetToDefaults()
{
	for (unsigned int port = 0; port < EmulatorHost::ControllerPortCount; ++port)
	{
		for (unsigned int i = 0; i < ButtonCount; ++i)
		{
			_ports[port].keys[i] = (port == 0)? DefaultKeys[i]: SDL_SCANCODE_UNKNOWN;
			_ports[port].gamepadControls[i] = GamepadControl();
			_ports[port].gamepadControls[i].button = DefaultGamepadButtons[i];
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
std::string Input::GetSettingName(unsigned int port, unsigned int button, Source source)
{
	return "Port" + std::to_string(port + 1) + ((source == Source::Keyboard)? ".Key.": ".Gamepad.") + EmulatorHost::GetButtonName((EmulatorHost::Button)button);
}

//----------------------------------------------------------------------------------------------------------------------
std::string Input::GamepadControlToString(const GamepadControl& control)
{
	if (control.button != SDL_GAMEPAD_BUTTON_INVALID)
	{
		return SDL_GetGamepadStringForButton(control.button);
	}
	if (control.axis != SDL_GAMEPAD_AXIS_INVALID)
	{
		return std::string((control.axisDirection > 0)? "+": "-") + SDL_GetGamepadStringForAxis(control.axis);
	}
	return "none";
}

//----------------------------------------------------------------------------------------------------------------------
Input::GamepadControl Input::StringToGamepadControl(const std::string& string)
{
	GamepadControl control;
	if (!string.empty() && ((string[0] == '+') || (string[0] == '-')))
	{
		control.axis = SDL_GetGamepadAxisFromString(string.c_str() + 1);
		control.axisDirection = (string[0] == '+')? 1: -1;
	}
	else
	{
		control.button = SDL_GetGamepadButtonFromString(string.c_str());
	}
	return control;
}

//----------------------------------------------------------------------------------------------------------------------
void Input::LoadSettings(const Settings& settings)
{
	ResetToDefaults();
	for (unsigned int port = 0; port < EmulatorHost::ControllerPortCount; ++port)
	{
		for (unsigned int i = 0; i < ButtonCount; ++i)
		{
			std::string key = settings.Get(GetSettingName(port, i, Source::Keyboard));
			if (!key.empty())
			{
				_ports[port].keys[i] = SDL_GetScancodeFromName(key.c_str());
			}
			std::string control = settings.Get(GetSettingName(port, i, Source::Gamepad));
			if (!control.empty())
			{
				_ports[port].gamepadControls[i] = StringToGamepadControl(control);
			}
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Input::SaveSettings(Settings& settings) const
{
	for (unsigned int port = 0; port < EmulatorHost::ControllerPortCount; ++port)
	{
		for (unsigned int i = 0; i < ButtonCount; ++i)
		{
			SDL_Scancode key = _ports[port].keys[i];
			settings.Set(GetSettingName(port, i, Source::Keyboard), (key == SDL_SCANCODE_UNKNOWN)? "none": SDL_GetScancodeName(key));
			settings.Set(GetSettingName(port, i, Source::Gamepad), GamepadControlToString(_ports[port].gamepadControls[i]));
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Events
//----------------------------------------------------------------------------------------------------------------------
bool Input::HandleEvent(const SDL_Event& event)
{
	// Keep the list of gamepads up to date. SDL also sends an event for each gamepad which was already connected when it started.
	if (event.type == SDL_EVENT_GAMEPAD_ADDED)
	{
		SDL_Gamepad* gamepad = SDL_OpenGamepad(event.gdevice.which);
		if (gamepad != nullptr)
		{
			_gamepads.push_back(gamepad);
		}
		return false;
	}
	if (event.type == SDL_EVENT_GAMEPAD_REMOVED)
	{
		SDL_Gamepad* gamepad = SDL_GetGamepadFromID(event.gdevice.which);
		std::vector<SDL_Gamepad*>::iterator entry = std::find(_gamepads.begin(), _gamepads.end(), gamepad);
		if (entry != _gamepads.end())
		{
			_gamepads.erase(entry);
			SDL_CloseGamepad(gamepad);
		}
		return false;
	}

	if (!_choosing)
	{
		return false;
	}
	if (event.type == SDL_EVENT_KEY_DOWN)
	{
		bool remove = (event.key.scancode == SDL_SCANCODE_ESCAPE);
		if (_choosingSource == Source::Keyboard)
		{
			_ports[_choosingPort].keys[_choosingButton] = remove? SDL_SCANCODE_UNKNOWN: event.key.scancode;
			_choosing = false;
		}
		else if (remove)
		{
			_ports[_choosingPort].gamepadControls[_choosingButton] = GamepadControl();
			_choosing = false;
		}
		return true;
	}
	GamepadControl control;
	if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
	{
		control.button = (SDL_GamepadButton)event.gbutton.button;
	}
	else if ((event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) && ((event.gaxis.value > AxisThreshold) || (event.gaxis.value < -AxisThreshold)))
	{
		control.axis = (SDL_GamepadAxis)event.gaxis.axis;
		control.axisDirection = (event.gaxis.value > 0)? 1: -1;
	}
	else
	{
		return false;
	}
	if (_choosingSource == Source::Gamepad)
	{
		_ports[_choosingPort].gamepadControls[_choosingButton] = control;
		_choosing = false;
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void Input::UpdateControllers(EmulatorHost& host, bool keyboardAvailable) const
{
	const bool* keyboard = SDL_GetKeyboardState(nullptr);
	for (unsigned int port = 0; port < EmulatorHost::ControllerPortCount; ++port)
	{
		SDL_Gamepad* gamepad = (port < _gamepads.size())? _gamepads[port]: nullptr;
		bool pressed[ButtonCount] = {};
		for (unsigned int i = 0; i < ButtonCount; ++i)
		{
			SDL_Scancode key = _ports[port].keys[i];
			const GamepadControl& control = _ports[port].gamepadControls[i];
			pressed[i] = !_choosing && keyboardAvailable && (key != SDL_SCANCODE_UNKNOWN) && keyboard[key];
			if ((gamepad == nullptr) || _choosing)
			{
				continue;
			}
			if (control.button != SDL_GAMEPAD_BUTTON_INVALID)
			{
				pressed[i] |= SDL_GetGamepadButton(gamepad, control.button);
			}
			else if (control.axis != SDL_GAMEPAD_AXIS_INVALID)
			{
				pressed[i] |= ((SDL_GetGamepadAxis(gamepad, control.axis) * control.axisDirection) > AxisThreshold);
			}
		}

		// The left stick always works as a direction pad too
		if ((gamepad != nullptr) && !_choosing)
		{
			int x = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX);
			int y = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY);
			pressed[(size_t)EmulatorHost::Button::Left] |= (x < -AxisThreshold);
			pressed[(size_t)EmulatorHost::Button::Right] |= (x > AxisThreshold);
			pressed[(size_t)EmulatorHost::Button::Up] |= (y < -AxisThreshold);
			pressed[(size_t)EmulatorHost::Button::Down] |= (y > AxisThreshold);
		}

		// It isn't possible to press opposite directions on a real controller, and some games go wrong if it happens
		for (unsigned int i = 0; i < 4; i += 2)
		{
			if (pressed[i] && pressed[i + 1])
			{
				pressed[i] = false;
				pressed[i + 1] = false;
			}
		}
		for (unsigned int i = 0; i < ButtonCount; ++i)
		{
			host.SetButtonState(port, (EmulatorHost::Button)i, pressed[i]);
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
std::string Input::GetGamepadName(unsigned int port) const
{
	const char* name = (port < _gamepads.size())? SDL_GetGamepadName(_gamepads[port]): nullptr;
	return (name != nullptr)? name: "";
}

//----------------------------------------------------------------------------------------------------------------------
// Choosing keys and buttons
//----------------------------------------------------------------------------------------------------------------------
void Input::StartChoosing(unsigned int port, EmulatorHost::Button button, Source source)
{
	_choosing = true;
	_choosingPort = port;
	_choosingButton = (unsigned int)button;
	_choosingSource = source;
}

//----------------------------------------------------------------------------------------------------------------------
void Input::StopChoosing()
{
	_choosing = false;
}

//----------------------------------------------------------------------------------------------------------------------
bool Input::IsChoosing() const
{
	return _choosing;
}

//----------------------------------------------------------------------------------------------------------------------
bool Input::IsChoosing(unsigned int port, EmulatorHost::Button button, Source source) const
{
	return _choosing && (_choosingPort == port) && (_choosingButton == (unsigned int)button) && (_choosingSource == source);
}

//----------------------------------------------------------------------------------------------------------------------
std::string Input::GetDescription(unsigned int port, EmulatorHost::Button button, Source source) const
{
	if (source == Source::Keyboard)
	{
		SDL_Scancode key = _ports[port].keys[(size_t)button];
		return (key == SDL_SCANCODE_UNKNOWN)? "-": SDL_GetScancodeName(key);
	}
	const GamepadControl& control = _ports[port].gamepadControls[(size_t)button];
	if (control.button != SDL_GAMEPAD_BUTTON_INVALID)
	{
		// The labels on the main buttons depend on the type of gamepad, so describe where they are
		static const struct { SDL_GamepadButton button; const char* name; } names[] = {
			{SDL_GAMEPAD_BUTTON_SOUTH, "Bottom button"}, {SDL_GAMEPAD_BUTTON_EAST, "Right button"}, {SDL_GAMEPAD_BUTTON_WEST, "Left button"}, {SDL_GAMEPAD_BUTTON_NORTH, "Top button"},
			{SDL_GAMEPAD_BUTTON_BACK, "Back"}, {SDL_GAMEPAD_BUTTON_GUIDE, "Guide"}, {SDL_GAMEPAD_BUTTON_START, "Start"},
			{SDL_GAMEPAD_BUTTON_LEFT_STICK, "Left stick"}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, "Right stick"},
			{SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "Left shoulder"}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "Right shoulder"},
			{SDL_GAMEPAD_BUTTON_DPAD_UP, "D-pad up"}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "D-pad down"}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "D-pad left"}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "D-pad right"}};
		for (const auto& entry : names)
		{
			if (entry.button == control.button)
			{
				return entry.name;
			}
		}
	}
	else if (control.axis != SDL_GAMEPAD_AXIS_INVALID)
	{
		bool positive = (control.axisDirection > 0);
		switch (control.axis)
		{
		case SDL_GAMEPAD_AXIS_LEFTX:
			return positive? "Left stick right": "Left stick left";
		case SDL_GAMEPAD_AXIS_LEFTY:
			return positive? "Left stick down": "Left stick up";
		case SDL_GAMEPAD_AXIS_RIGHTX:
			return positive? "Right stick right": "Right stick left";
		case SDL_GAMEPAD_AXIS_RIGHTY:
			return positive? "Right stick down": "Right stick up";
		case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
			return "Left trigger";
		case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
			return "Right trigger";
		default:
			break;
		}
	}
	std::string name = GamepadControlToString(control);
	return (name == "none")? "-": name;
}
