// A small libretro frontend for the tests, which loads the core in the same way as a real one
#ifndef __LIBRETROFRONTEND_H__
#define __LIBRETROFRONTEND_H__
#include "../../Libretro/libretro.h"
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

static unsigned int failureCount = 0;
#define CHECK(condition) do { if (!(condition)) { ++failureCount; printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); } } while (false)

//----------------------------------------------------------------------------------------------------------------------
// Frontend
//----------------------------------------------------------------------------------------------------------------------
struct Frontend
{
	std::map<std::string, std::string> options;
	bool optionsChanged = false;
	std::map<unsigned int, unsigned int> buttons; // A bit for each button on each port
	std::vector<uint32_t> pixels;
	unsigned int width = 0, height = 0;
	unsigned int pictureCount = 0;
	std::vector<short> sound;
	retro_system_av_info timing = {};
	unsigned int timingChanges = 0;
	unsigned int errorCount = 0;

	// For commands which are only needed by some tests. Returns true if it handled the command.
	bool (*extraEnvironment)(unsigned int command, void* data) = nullptr;
	void (*receiveHardwareVideo)(unsigned int width, unsigned int height) = nullptr;
	int16_t (*getExtraInput)(unsigned int device, unsigned int id) = nullptr;
};
static Frontend frontend;

static void Log(retro_log_level level, const char* format, ...)
{
	frontend.errorCount += (level == RETRO_LOG_ERROR)? 1: 0;
	va_list arguments;
	va_start(arguments, format);
	vprintf(format, arguments);
	va_end(arguments);
}

static bool Environment(unsigned int command, void* data)
{
	switch (command)
	{
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return (*(retro_pixel_format*)data == RETRO_PIXEL_FORMAT_XRGB8888);
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((retro_log_callback*)data)->log = Log;
		return true;
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
		*(unsigned int*)data = 2;
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
		for (retro_core_option_v2_definition* option = ((retro_core_options_v2*)data)->definitions; option->key != nullptr; ++option)
		{
			frontend.options.insert({option->key, option->default_value});
		}
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE:{
		retro_variable* variable = (retro_variable*)data;
		std::map<std::string, std::string>::const_iterator option = frontend.options.find(variable->key);
		variable->value = (option != frontend.options.end())? option->second.c_str(): nullptr;
		return (variable->value != nullptr);}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool*)data = frontend.optionsChanged;
		frontend.optionsChanged = false;
		return true;
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
		frontend.timing = *(retro_system_av_info*)data;
		++frontend.timingChanges;
		return true;
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
		frontend.timing.geometry = *(retro_game_geometry*)data;
		return true;
	}
	return (frontend.extraEnvironment != nullptr) && frontend.extraEnvironment(command, data);
}

static void ReceiveVideo(const void* data, unsigned int width, unsigned int height, size_t pitch)
{
	++frontend.pictureCount;
	frontend.width = width;
	frontend.height = height;
	if (data == RETRO_HW_FRAME_BUFFER_VALID)
	{
		CHECK(frontend.receiveHardwareVideo != nullptr);
		frontend.receiveHardwareVideo(width, height);
		return;
	}
	if (data == nullptr)
	{
		// This repeats the last picture
		return;
	}
	frontend.pixels.resize((size_t)width * height);
	for (unsigned int y = 0; y < height; ++y)
	{
		memcpy(&frontend.pixels[(size_t)y * width], (const unsigned char*)data + (y * pitch), width * sizeof(uint32_t));
	}
	CHECK((width <= frontend.timing.geometry.max_width) && (height <= frontend.timing.geometry.max_height));
	CHECK((width == frontend.timing.geometry.base_width) && (height == frontend.timing.geometry.base_height));
}

// Takes some of the samples at a time, as a frontend can
static size_t ReceiveAudio(const int16_t* data, size_t frameCount)
{
	frameCount = std::min(frameCount, (size_t)512);
	frontend.sound.insert(frontend.sound.end(), data, data + (frameCount * 2));
	return frameCount;
}

static void PollInput() { }
static int16_t GetInputState(unsigned int port, unsigned int device, unsigned int, unsigned int id)
{
	if ((device != RETRO_DEVICE_JOYPAD) && (frontend.getExtraInput != nullptr))
	{
		return frontend.getExtraInput(device, id);
	}
	return ((device == RETRO_DEVICE_JOYPAD) && ((frontend.buttons[port] & (1u << id)) != 0))? 1: 0;
}

//----------------------------------------------------------------------------------------------------------------------
// Core
//----------------------------------------------------------------------------------------------------------------------
struct Core
{
	Core(const std::string& path)
	{
		library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
		if (library == nullptr)
		{
			printf("%s\n", dlerror());
			_exit(1);
		}
		Get("retro_set_environment", setEnvironment);
		Get("retro_init", init);
		Get("retro_deinit", deinit);
		Get("retro_load_game", loadGame);
		Get("retro_unload_game", unloadGame);
		Get("retro_run", run);
		Get("retro_reset", reset);
		Get("retro_get_system_av_info", getTiming);
		Get("retro_set_controller_port_device", setController);
		Get("retro_serialize_size", getStateSize);
		Get("retro_serialize", saveState);
		Get("retro_unserialize", loadState);
		Get("retro_get_memory_data", getMemory);
		Get("retro_get_memory_size", getMemorySize);
		void (*setVideo)(retro_video_refresh_t);
		void (*setAudio)(retro_audio_sample_batch_t);
		void (*setPoll)(retro_input_poll_t);
		void (*setState)(retro_input_state_t);
		Get("retro_set_video_refresh", setVideo);
		Get("retro_set_audio_sample_batch", setAudio);
		Get("retro_set_input_poll", setPoll);
		Get("retro_set_input_state", setState);
		setEnvironment(Environment);
		setVideo(ReceiveVideo);
		setAudio(ReceiveAudio);
		setPoll(PollInput);
		setState(GetInputState);
		init();
	}
	~Core()
	{
		deinit();
		CHECK(dlclose(library) == 0);
	}
	template<class T> void Get(const char* name, T& function)
	{
		function = (T)dlsym(library, name);
		CHECK(function != nullptr);
	}

	bool Load(const std::string& path)
	{
		// The core shouldn't need to read the file, so change its name
		std::ifstream file(path, std::ios::binary);
		std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		std::string otherPath = "/missing folder/" + std::filesystem::path(path).filename().string();
		retro_game_info info = {otherPath.c_str(), data.data(), data.size(), nullptr};
		if (!loadGame(&info))
		{
			return false;
		}
		loaded = true;
		getTiming(&frontend.timing);
		return true;
	}
	void Run(unsigned int count)
	{
		if (!loaded)
		{
			printf("There's no game to run\n");
			fflush(stdout);
			_exit(1);
		}
		for (unsigned int i = 0; i < count; ++i) run();
	}
	unsigned int ReadRAM(unsigned int address)
	{
		// Each word is in the order this computer uses
		return ((const unsigned char*)getMemory(RETRO_MEMORY_SYSTEM_RAM))[address ^ 1];
	}

	void* library;
	bool loaded = false;
	void (*setEnvironment)(retro_environment_t);
	void (*init)();
	void (*deinit)();
	bool (*loadGame)(const retro_game_info*);
	void (*unloadGame)();
	void (*run)();
	void (*reset)();
	void (*getTiming)(retro_system_av_info*);
	void (*setController)(unsigned int, unsigned int);
	size_t (*getStateSize)();
	bool (*saveState)(void*, size_t);
	bool (*loadState)(const void*, size_t);
	void* (*getMemory)(unsigned int);
	size_t (*getMemorySize)(unsigned int);
};

#endif
