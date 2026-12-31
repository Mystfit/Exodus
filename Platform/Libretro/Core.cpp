// Runs Exodus inside a libretro frontend, such as RetroArch. The frontend shows the picture, plays the sound, reads the controllers
// and keeps the save files. It calls these functions from one thread, and only one game can be loaded at a time.
#include "libretro.h"
#include "AudioMixer.h"
#include "BuiltInFiles.h"
#include "MemoryCopy.h"
#include "../Common/EmulatorHost.h"
#include "../Common/Picture.h"
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Each device creates its sound at this rate
static const double SampleRate = 48000.0;

// The frequency of the main clock in the console, and how many of its cycles make a frame
static const double MasterClockNTSC = 53634165.0;
static const double MasterClockPAL = 53203400.0;
static const double ClocksPerLine = 3420.0;
static const double LinesPerFrameNTSC = 262.0;
static const double LinesPerFramePAL = 313.0;

// The picture is this wide if the game changes the width partway through a frame. It's also more than the width with borders.
static const unsigned int MaximumPictureWidth = 1280;

// Frontends need the size of a state to stay the same, but Exodus compresses its states. This leaves plenty
// of space for one where nothing can be compressed.
static const size_t StateSize = 1024 * 1024;
static const char StateSignature[8] = {'E', 'X', 'O', 'D', 'U', 'S', '0', '1'};
struct StateHeader
{
	char signature[sizeof(StateSignature)];
	uint32_t dataSize;
};

// Files which are only in memory use these folders. A relative path would be relative to the module which uses it.
static const char* const ModuleDirectory = "/BuiltIn/Modules";
static const char* const GameDirectory = "/BuiltIn/Games";

static const unsigned int ThreeButtonController = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 0);
static const unsigned int SixButtonController = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 1);

static const char* const RegionOption = "exodus_region";
static const char* const BordersOption = "exodus_borders";
static const char* const EnabledValue = "enabled";
static const char* const DisabledValue = "disabled";

// The buttons on the controller are in the same places as on a Mega Drive controller
struct ButtonMapping { unsigned int libretroButton; EmulatorHost::Button button; const char* name; };
static const ButtonMapping ButtonMappings[] =
{
	{RETRO_DEVICE_ID_JOYPAD_UP, EmulatorHost::Button::Up, "Up"},
	{RETRO_DEVICE_ID_JOYPAD_DOWN, EmulatorHost::Button::Down, "Down"},
	{RETRO_DEVICE_ID_JOYPAD_LEFT, EmulatorHost::Button::Left, "Left"},
	{RETRO_DEVICE_ID_JOYPAD_RIGHT, EmulatorHost::Button::Right, "Right"},
	{RETRO_DEVICE_ID_JOYPAD_Y, EmulatorHost::Button::A, "A"},
	{RETRO_DEVICE_ID_JOYPAD_B, EmulatorHost::Button::B, "B"},
	{RETRO_DEVICE_ID_JOYPAD_A, EmulatorHost::Button::C, "C"},
	{RETRO_DEVICE_ID_JOYPAD_START, EmulatorHost::Button::Start, "Start"},
	{RETRO_DEVICE_ID_JOYPAD_L, EmulatorHost::Button::X, "X"},
	{RETRO_DEVICE_ID_JOYPAD_X, EmulatorHost::Button::Y, "Y"},
	{RETRO_DEVICE_ID_JOYPAD_R, EmulatorHost::Button::Z, "Z"},
	{RETRO_DEVICE_ID_JOYPAD_SELECT, EmulatorHost::Button::Mode, "Mode"}
};

static retro_environment_t environment = nullptr;
static retro_video_refresh_t sendVideo = nullptr;
static retro_audio_sample_batch_t sendAudio = nullptr;
static retro_input_poll_t pollInput = nullptr;
static retro_input_state_t getInputState = nullptr;
static EmulatorHost::ControllerType controllerTypes[EmulatorHost::ControllerPortCount] = {EmulatorHost::ControllerType::SixButton, EmulatorHost::ControllerType::SixButton};

//----------------------------------------------------------------------------------------------------------------------
// Frontend functions
//----------------------------------------------------------------------------------------------------------------------
static void Log(retro_log_level level, const std::string& message)
{
	retro_log_callback log = {};
	if (environment(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log) && (log.log != nullptr))
	{
		log.log(level, "[Exodus] %s\n", message.c_str());
	}
}

//----------------------------------------------------------------------------------------------------------------------
static std::string GetOption(const char* key)
{
	retro_variable variable = {key, nullptr};
	return (environment(RETRO_ENVIRONMENT_GET_VARIABLE, &variable) && (variable.value != nullptr))? variable.value: "";
}

//----------------------------------------------------------------------------------------------------------------------
static void DescribeOptions()
{
	static retro_core_option_v2_definition definitions[] =
	{
		{RegionOption, "Region", nullptr, "The console to use. Automatic uses the header of the game.", nullptr, nullptr,
			{{"auto", "Automatic"}, {"U", "North America"}, {"E", "Europe"}, {"J", "Japan"}, {"JPAL", "Japan, 50 Hz (never sold)"}, {nullptr, nullptr}}, "auto"},
		{BordersOption, "Show Borders", nullptr, "Show the area around the picture, which televisions partly hide.", nullptr, nullptr,
			{{DisabledValue, nullptr}, {EnabledValue, nullptr}, {nullptr, nullptr}}, DisabledValue},
		{}
	};
	unsigned int version = 0;
	if (environment(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &version) && (version >= 2))
	{
		retro_core_options_v2 options = {nullptr, definitions};
		environment(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &options);
		return;
	}

	// Older frontends use the first value as the default
	static const retro_variable variables[] = {{RegionOption, "Region; auto|U|E|J|JPAL"}, {BordersOption, "Show Borders; disabled|enabled"}, {}};
	environment(RETRO_ENVIRONMENT_SET_VARIABLES, (void*)variables);
}

//----------------------------------------------------------------------------------------------------------------------
static void DescribeControllers()
{
	static const retro_controller_description types[] = {{"6 Button Controller", SixButtonController}, {"3 Button Controller", ThreeButtonController}, {"None", RETRO_DEVICE_NONE}};
	static const retro_controller_info ports[] = {{types, (unsigned int)std::size(types)}, {types, (unsigned int)std::size(types)}, {}};
	static_assert(std::size(ports) == EmulatorHost::ControllerPortCount + 1, "There should be an entry for each port");
	environment(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*)ports);
}

//----------------------------------------------------------------------------------------------------------------------
static void DescribeButtons()
{
	std::vector<retro_input_descriptor> descriptors;
	for (unsigned int port = 0; port < EmulatorHost::ControllerPortCount; ++port)
	{
		for (const ButtonMapping& mapping : ButtonMappings)
		{
			descriptors.push_back({port, RETRO_DEVICE_JOYPAD, 0, mapping.libretroButton, mapping.name});
		}
	}
	descriptors.push_back({});
	environment(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, descriptors.data());
}

//----------------------------------------------------------------------------------------------------------------------
// A loaded game
//----------------------------------------------------------------------------------------------------------------------
class Game
{
public:
	Game();
	~Game();
	bool Load(const retro_game_info& info);
	void Run();
	void Reset();
	bool SetControllerType(unsigned int port, EmulatorHost::ControllerType type);
	bool SaveState(void* data, size_t size);
	bool LoadState(const void* data, size_t size);
	void GetTiming(retro_system_av_info& info) const;
	bool IsPAL() const { return _pal; }
	MemoryCopy& GetRAM() { return _ram; }
	MemoryCopy& GetBackupRAM() { return _backupRAM; }

private:
	void ApplyOptions();
	void SendButtons();
	void SendPicture();
	void SendSound();
	double GetFramesPerSecond() const;
	retro_game_geometry GetGeometry() const;
	IMemory* FindMemory(const wchar_t* deviceName) const;

private:
	AudioMixer _audioMixer;
	std::unique_ptr<EmulatorHost> _host;
	Picture _picture;
	MemoryCopy _ram;
	MemoryCopy _backupRAM;
	std::vector<uint32_t> _pixels;
	std::vector<short> _samples;
	double _unsentSamples = 0;
	int _sentWidth = 0;
	int _sentHeight = 0;
	double _sentAspectRatio = 0;
	bool _showBorders = false;
	bool _pal = false;
	std::ios_base::iostate _previousOutputState;
};
static std::unique_ptr<Game> game;

//----------------------------------------------------------------------------------------------------------------------
Game::Game()
{
	// The system writes messages for debugging Exodus itself to the console, which belongs to the frontend
	_previousOutputState = std::wcout.rdstate();
	std::wcout.setstate(std::ios_base::failbit);

	EmulatorHost::Configuration configuration;
	configuration.findPlugin = FindBuiltInPlugin;
	configuration.moduleDirectory = ModuleDirectory;
	configuration.enableBackupRAMFiles = false; // The frontend does this
	configuration.enableThrottling = false;
	configuration.createAudioOutput = [this](unsigned int channelCount, unsigned int) { return _audioMixer.CreateOutput(channelCount); };
	_host.reset(new EmulatorHost(configuration));
	for (size_t i = 0; i < BuiltInModuleCount; ++i)
	{
		const BuiltInModule& module = BuiltInModules[i];
		_host->AddFile(std::string(ModuleDirectory) + "/" + module.name, std::vector<unsigned char>(module.data, module.data + module.size));
	}
}

//----------------------------------------------------------------------------------------------------------------------
Game::~Game()
{
	_host.reset();
	std::wcout.clear(_previousOutputState);
}

//----------------------------------------------------------------------------------------------------------------------
bool Game::Load(const retro_game_info& info)
{
	// The frontend normally gives us the contents of the game, and its path is only used for the name
	std::string path = (info.path != nullptr)? info.path: "";
	if (info.data != nullptr)
	{
		std::string name = path.substr(path.find_last_of('/') + 1);
		path = std::string(GameDirectory) + "/" + (name.empty()? "Game.bin": name);
		_host->AddFile(path, std::vector<unsigned char>((const unsigned char*)info.data, (const unsigned char*)info.data + info.size));
	}

	bool result = _host->Start();
	for (unsigned int port = 0; result && (port < EmulatorHost::ControllerPortCount); ++port)
	{
		result = _host->SetControllerType(port, controllerTypes[port]);
	}
	if (!result || !_host->LoadROM(path))
	{
		Log(RETRO_LOG_ERROR, _host->GetErrorMessage());
		return false;
	}
	ApplyOptions();

	// The frontend changes the backup RAM before the first frame
	if (!_host->TurnOn())
	{
		Log(RETRO_LOG_ERROR, _host->GetErrorMessage());
		return false;
	}
	_ram.SetMemory(FindMemory(L"RAM"));
	_backupRAM.SetMemory(FindMemory(L"SRAM"));
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void Game::ApplyOptions()
{
	std::string region = GetOption(RegionOption);
	_host->SetRegion((region == "auto")? "": region);
	region = _host->GetActiveRegion();
	_pal = (region == "E") || (region == "JPAL");
	_showBorders = (GetOption(BordersOption) == EnabledValue);
}

//----------------------------------------------------------------------------------------------------------------------
IMemory* Game::FindMemory(const wchar_t* deviceName) const
{
	std::list<IDevice*> devices = _host->GetSystem().GetLoadedDevices();
	for (IDevice* device : devices)
	{
		if (device->GetDeviceInstanceName().Get() == deviceName)
		{
			return dynamic_cast<IMemory*>(device);
		}
	}
	return nullptr;
}

//----------------------------------------------------------------------------------------------------------------------
// Execution functions
//----------------------------------------------------------------------------------------------------------------------
void Game::Run()
{
	bool optionsChanged = false;
	if (environment(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &optionsChanged) && optionsChanged)
	{
		bool previousPAL = _pal;
		ApplyOptions();
		if (_pal != previousPAL)
		{
			retro_system_av_info info;
			GetTiming(info);
			environment(RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO, &info);
		}
	}

	SendButtons();
	_ram.WriteChanges();
	_backupRAM.WriteChanges();
	_host->RunFrame();
	_ram.Read();
	_backupRAM.Read();
	SendPicture();
	SendSound();
}

//----------------------------------------------------------------------------------------------------------------------
void Game::Reset()
{
	_host->SoftReset();
}

//----------------------------------------------------------------------------------------------------------------------
bool Game::SetControllerType(unsigned int port, EmulatorHost::ControllerType type)
{
	return _host->SetControllerType(port, type);
}

//----------------------------------------------------------------------------------------------------------------------
void Game::SendButtons()
{
	pollInput();
	for (unsigned int port = 0; port < EmulatorHost::ControllerPortCount; ++port)
	{
		for (const ButtonMapping& mapping : ButtonMappings)
		{
			_host->SetButtonState(port, mapping.button, getInputState(port, RETRO_DEVICE_JOYPAD, 0, mapping.libretroButton) != 0);
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
void Game::SendPicture()
{
	bool changed;
	_picture.Update(_host->GetVDP(), false, _showBorders, _pal, changed);
	if (_picture.IsEmpty())
	{
		// The console hasn't drawn anything yet, but the frontend still needs a picture
		retro_game_geometry geometry = GetGeometry();
		_pixels.assign((size_t)geometry.base_width * geometry.base_height, 0);
		sendVideo(_pixels.data(), geometry.base_width, geometry.base_height, geometry.base_width * sizeof(uint32_t));
		return;
	}

	int width = _picture.GetWidth();
	int height = _picture.GetHeight();
	if (changed)
	{
		// Change the order of the colors to the one libretro uses
		const unsigned char* source = (const unsigned char*)_picture.GetPixels();
		_pixels.resize((size_t)width * (size_t)height);
		for (uint32_t& pixel : _pixels)
		{
			pixel = ((uint32_t)source[0] << 16) | ((uint32_t)source[1] << 8) | source[2];
			source += sizeof(uint32_t);
		}
	}
	if ((width != _sentWidth) || (height != _sentHeight) || (_picture.GetAspectRatio() != _sentAspectRatio))
	{
		_sentWidth = width;
		_sentHeight = height;
		_sentAspectRatio = _picture.GetAspectRatio();
		retro_game_geometry geometry = GetGeometry();
		environment(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry);
	}
	sendVideo(_pixels.data(), (unsigned int)width, (unsigned int)height, (size_t)width * sizeof(uint32_t));
}

//----------------------------------------------------------------------------------------------------------------------
void Game::SendSound()
{
	// There isn't a whole number of samples in each frame
	_unsentSamples += SampleRate / GetFramesPerSecond();
	unsigned int frameCount = (unsigned int)_unsentSamples;
	_unsentSamples -= frameCount;
	_audioMixer.Mix(frameCount, _samples);
	for (size_t sent = 0; sent < frameCount; )
	{
		size_t count = sendAudio(&_samples[sent * 2], frameCount - sent);
		if (count == 0)
		{
			break;
		}
		sent += count;
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Picture and timing information
//----------------------------------------------------------------------------------------------------------------------
double Game::GetFramesPerSecond() const
{
	return _pal? (MasterClockPAL / (ClocksPerLine * LinesPerFramePAL)): (MasterClockNTSC / (ClocksPerLine * LinesPerFrameNTSC));
}

//----------------------------------------------------------------------------------------------------------------------
retro_game_geometry Game::GetGeometry() const
{
	retro_game_geometry geometry = {};
	geometry.base_width = (_sentWidth > 0)? (unsigned int)_sentWidth: 320;
	geometry.base_height = (_sentHeight > 0)? (unsigned int)_sentHeight: 224;
	geometry.max_width = MaximumPictureWidth;
	geometry.max_height = IS315_5313::ImageBufferHeight;
	geometry.aspect_ratio = (_sentAspectRatio > 0)? (float)_sentAspectRatio: (4.0f / 3.0f);
	return geometry;
}

//----------------------------------------------------------------------------------------------------------------------
void Game::GetTiming(retro_system_av_info& info) const
{
	info.geometry = GetGeometry();
	info.timing.fps = GetFramesPerSecond();
	info.timing.sample_rate = SampleRate;
}

//----------------------------------------------------------------------------------------------------------------------
// State functions
//----------------------------------------------------------------------------------------------------------------------
bool Game::SaveState(void* data, size_t size)
{
	// The frontend could have changed the memory since the last frame
	_ram.WriteChanges();
	_backupRAM.WriteChanges();
	std::vector<unsigned char> state;
	if (!_host->SaveState(state))
	{
		Log(RETRO_LOG_ERROR, _host->GetErrorMessage());
		return false;
	}
	StateHeader header;
	if (size < (sizeof(header) + state.size()))
	{
		Log(RETRO_LOG_ERROR, "The state is too large, at " + std::to_string(state.size()) + " bytes");
		return false;
	}
	memcpy(header.signature, StateSignature, sizeof(StateSignature));
	header.dataSize = (uint32_t)state.size();
	memset(data, 0, size);
	memcpy(data, &header, sizeof(header));
	memcpy((unsigned char*)data + sizeof(header), state.data(), state.size());
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool Game::LoadState(const void* data, size_t size)
{
	StateHeader header;
	if (size >= sizeof(header))
	{
		memcpy(&header, data, sizeof(header));
	}
	if ((size < sizeof(header)) || (memcmp(header.signature, StateSignature, sizeof(StateSignature)) != 0) || (header.dataSize > (size - sizeof(header))))
	{
		Log(RETRO_LOG_ERROR, "This isn't a state from Exodus");
		return false;
	}
	bool result = _host->LoadState((const unsigned char*)data + sizeof(header), header.dataSize);
	if (!result)
	{
		Log(RETRO_LOG_ERROR, _host->GetErrorMessage());
	}
	_ram.Read();
	_backupRAM.Read();
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
// Libretro functions
//----------------------------------------------------------------------------------------------------------------------
RETRO_API unsigned retro_api_version() { return RETRO_API_VERSION; }
RETRO_API void retro_set_video_refresh(retro_video_refresh_t callback) { sendVideo = callback; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t) { }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t callback) { sendAudio = callback; }
RETRO_API void retro_set_input_poll(retro_input_poll_t callback) { pollInput = callback; }
RETRO_API void retro_set_input_state(retro_input_state_t callback) { getInputState = callback; }
RETRO_API void retro_init() { }
RETRO_API void retro_deinit() { game.reset(); }

//----------------------------------------------------------------------------------------------------------------------
RETRO_API void retro_set_environment(retro_environment_t callback)
{
	environment = callback;
	DescribeOptions();
	DescribeControllers();
}

//----------------------------------------------------------------------------------------------------------------------
RETRO_API void retro_get_system_info(retro_system_info* info)
{
	*info = {};
	info->library_name = "Exodus";
	info->library_version = EXODUS_LIBRETRO_VERSION;
	info->valid_extensions = "bin|gen|md";
}

//----------------------------------------------------------------------------------------------------------------------
RETRO_API bool retro_load_game(const retro_game_info* info)
{
	retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
	if ((info == nullptr) || !environment(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format))
	{
		Log(RETRO_LOG_ERROR, "This needs a game, and a frontend which supports 32-bit color");
		return false;
	}
	DescribeButtons();
	game.reset();
	game.reset(new Game());
	if (!game->Load(*info))
	{
		game.reset();
		return false;
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
RETRO_API void retro_unload_game() { game.reset(); }
RETRO_API bool retro_load_game_special(unsigned, const retro_game_info*, size_t) { return false; }
RETRO_API void retro_run() { game->Run(); }
RETRO_API void retro_reset() { game->Reset(); }
RETRO_API void retro_get_system_av_info(retro_system_av_info* info) { game->GetTiming(*info); }
RETRO_API unsigned retro_get_region() { return ((game != nullptr) && game->IsPAL())? RETRO_REGION_PAL: RETRO_REGION_NTSC; }

//----------------------------------------------------------------------------------------------------------------------
RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device)
{
	if (port >= EmulatorHost::ControllerPortCount)
	{
		return;
	}
	controllerTypes[port] = (device == RETRO_DEVICE_NONE)? EmulatorHost::ControllerType::None: ((device == ThreeButtonController)? EmulatorHost::ControllerType::ThreeButton: EmulatorHost::ControllerType::SixButton);
	if ((game != nullptr) && !game->SetControllerType(port, controllerTypes[port]))
	{
		Log(RETRO_LOG_ERROR, "Could not change the controller");
	}
}

//----------------------------------------------------------------------------------------------------------------------
RETRO_API size_t retro_serialize_size() { return StateSize; }
RETRO_API bool retro_serialize(void* data, size_t size) { return (game != nullptr) && game->SaveState(data, size); }
RETRO_API bool retro_unserialize(const void* data, size_t size) { return (game != nullptr) && game->LoadState(data, size); }

//----------------------------------------------------------------------------------------------------------------------
static MemoryCopy* GetMemoryCopy(unsigned int id)
{
	if (game != nullptr)
	{
		switch (id & RETRO_MEMORY_MASK)
		{
		case RETRO_MEMORY_SYSTEM_RAM:
			return &game->GetRAM();
		case RETRO_MEMORY_SAVE_RAM:
			return &game->GetBackupRAM();
		}
	}
	return nullptr;
}
RETRO_API void* retro_get_memory_data(unsigned id) { return (GetMemoryCopy(id) != nullptr)? GetMemoryCopy(id)->GetData(): nullptr; }
RETRO_API size_t retro_get_memory_size(unsigned id) { return (GetMemoryCopy(id) != nullptr)? GetMemoryCopy(id)->GetSize(): 0; }

//----------------------------------------------------------------------------------------------------------------------
// Cheats aren't supported
RETRO_API void retro_cheat_reset() { }
RETRO_API void retro_cheat_set(unsigned, bool, const char*) { }
