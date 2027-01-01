// Checks the debugger in the libretro core, using an OpenGL context without a window. This uses the mouse and keyboard as a user would,
// and a ROM which it generates. It can also save the pictures:
//   exodus-libretro-debugger-test [directory]
#include "../../Common/Settings.h"
#include "LibretroFrontend.h"
#include "TestROM.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <iostream>

// CTest counts this as skipped, for computers without OpenGL
static const int SkippedResult = 77;

// The size of the picture when there's no window
static const unsigned int Width = 1280;
static const unsigned int Height = 720;

// The largest picture in these tests
static const unsigned int MaximumWidth = 2000;
static const unsigned int MaximumHeight = 1500;

// Where the ROM counts how many times it reaches each instruction, from the start of RAM
static const unsigned int FirstCount = 0x00;
static const unsigned int SecondCount = 0x01;
static const unsigned int RoutineCount = 0x02;
static const unsigned int RoutineLength = 20;
static const unsigned int Buttons = 0x04;
static const unsigned int UnusedRAM = 0x10;
static const unsigned int UnusedRAMSize = 0x1000;

// Where the windows are
static const int WindowX = 40, WindowY = 60, WindowWidth = 600, WindowHeight = 400;
static const int MemoryX = 660, MemoryY = 60, MemoryWidth = 580, MemoryHeight = 260;

//----------------------------------------------------------------------------------------------------------------------
// OpenGL
//----------------------------------------------------------------------------------------------------------------------
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface window = EGL_NO_SURFACE;
static GLuint framebuffer = 0;
static retro_hw_render_callback openGL = {};
static retro_keyboard_callback keyboard = {};
static std::string saveDirectory;

static uintptr_t GetFramebuffer() { return framebuffer; }
static retro_proc_address_t GetFunction(const char* name) { return (retro_proc_address_t)eglGetProcAddress(name); }

static bool StartDisplay()
{
	PFNEGLGETPLATFORMDISPLAYEXTPROC getPlatformDisplay = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
	display = (getPlatformDisplay != nullptr)? getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr): EGL_NO_DISPLAY;
	return (display != EGL_NO_DISPLAY) && eglInitialize(display, nullptr, nullptr) && eglBindAPI(EGL_OPENGL_API);
}

static bool StartContext()
{
	const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION, (EGLint)openGL.version_major, EGL_CONTEXT_MINOR_VERSION, (EGLint)openGL.version_minor, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
	context = eglCreateContext(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attributes);
	if ((context == EGL_NO_CONTEXT) || !eglMakeCurrent(display, window, window, context))
	{
		return false;
	}
	GLuint renderbuffer;
	((PFNGLGENFRAMEBUFFERSPROC)GetFunction("glGenFramebuffers"))(1, &framebuffer);
	((PFNGLBINDFRAMEBUFFERPROC)GetFunction("glBindFramebuffer"))(GL_FRAMEBUFFER, framebuffer);
	((PFNGLGENRENDERBUFFERSPROC)GetFunction("glGenRenderbuffers"))(1, &renderbuffer);
	((PFNGLBINDRENDERBUFFERPROC)GetFunction("glBindRenderbuffer"))(GL_RENDERBUFFER, renderbuffer);
	((PFNGLRENDERBUFFERSTORAGEPROC)GetFunction("glRenderbufferStorage"))(GL_RENDERBUFFER, GL_RGBA8, MaximumWidth, MaximumHeight);
	((PFNGLFRAMEBUFFERRENDERBUFFERPROC)GetFunction("glFramebufferRenderbuffer"))(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderbuffer);
	openGL.context_reset();
	return true;
}

static void StopContext(bool lost)
{
	if (!lost)
	{
		openGL.context_destroy();
	}
	eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroyContext(display, context);
}

// Nobody can see this window, but it has a size. Without a width, there's no window.
static void SetWindowSize(int width, int height)
{
	EGLSurface previous = window;
	window = EGL_NO_SURFACE;
	if (width > 0)
	{
		const EGLint configAttributes[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_NONE};
		const EGLint attributes[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
		EGLConfig config = nullptr;
		EGLint count = 0;
		CHECK(eglChooseConfig(display, configAttributes, &config, 1, &count) && (count == 1));
		window = eglCreatePbufferSurface(display, config, attributes);
		CHECK(window != EGL_NO_SURFACE);
	}
	CHECK(eglMakeCurrent(display, window, window, context));
	if (previous != EGL_NO_SURFACE)
	{
		eglDestroySurface(display, previous);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Frontend
//----------------------------------------------------------------------------------------------------------------------
static std::map<std::pair<unsigned int, unsigned int>, int> extraInput;
static std::string frontendDirectory;
static bool supportOpenGL = true;
static unsigned int messageCount = 0;

static bool DebuggerEnvironment(unsigned int command, void* data)
{
	switch (command)
	{
	case RETRO_ENVIRONMENT_SET_HW_RENDER:
		if (!supportOpenGL)
		{
			return false;
		}
		((retro_hw_render_callback*)data)->get_current_framebuffer = GetFramebuffer;
		((retro_hw_render_callback*)data)->get_proc_address = GetFunction;
		openGL = *(retro_hw_render_callback*)data;
		return true;
	case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
		keyboard = *(retro_keyboard_callback*)data;
		return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char**)data = frontendDirectory.c_str();
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE:
		printf("message: %s\n", ((const retro_message*)data)->msg);
		++messageCount;
		return true;
	}
	return false;
}

static void ReceiveHardwareVideo(unsigned int width, unsigned int height)
{
	CHECK((width == frontend.timing.geometry.base_width) && (height == frontend.timing.geometry.base_height));
	CHECK((width <= MaximumWidth) && (height <= MaximumHeight));
	CHECK(glGetError() == GL_NO_ERROR);

	// The first line is at the bottom
	frontend.pixels.resize((size_t)width * height);
	glReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_BGRA, GL_UNSIGNED_BYTE, frontend.pixels.data());
	for (unsigned int y = 0; y < height / 2; ++y)
	{
		std::swap_ranges(frontend.pixels.begin() + (ptrdiff_t)(y * width), frontend.pixels.begin() + (ptrdiff_t)((y + 1) * width), frontend.pixels.begin() + (ptrdiff_t)((height - 1 - y) * width));
	}
	for (uint32_t& pixel : frontend.pixels) pixel &= 0xFFFFFF;
}

static int16_t GetExtraInput(unsigned int device, unsigned int id)
{
	return (int16_t)extraInput[{device, id}];
}

static void MoveMouse(int x, int y)
{
	extraInput[{RETRO_DEVICE_POINTER, RETRO_DEVICE_ID_POINTER_X}] = ((x * 2 * 0x7FFF) / (int)frontend.timing.geometry.base_width) - 0x7FFF;
	extraInput[{RETRO_DEVICE_POINTER, RETRO_DEVICE_ID_POINTER_Y}] = ((y * 2 * 0x7FFF) / (int)frontend.timing.geometry.base_height) - 0x7FFF;
}

static void Click(Core& core, int x, int y)
{
	MoveMouse(x, y);
	core.Run(2);
	extraInput[{RETRO_DEVICE_MOUSE, RETRO_DEVICE_ID_MOUSE_LEFT}] = 1;
	core.Run(2);
	extraInput[{RETRO_DEVICE_MOUSE, RETRO_DEVICE_ID_MOUSE_LEFT}] = 0;
	core.Run(2);
}

// Selects the next instruction, which has a green background
static void ClickCurrentInstruction(Core& core)
{
	const int x = WindowX + WindowWidth - 60;
	for (int y = WindowY; y < WindowY + WindowHeight; ++y)
	{
		uint32_t pixel = frontend.pixels[((size_t)y * Width) + (size_t)x];
		unsigned int red = pixel >> 16, green = (pixel >> 8) & 0xFF, blue = pixel & 0xFF;
		if ((green > red + 40) && (green > blue + 40))
		{
			Click(core, x, y + 5);
			return;
		}
	}
	CHECK(!"There's no current instruction");
}

static void PressKey(Core& core, unsigned int key, uint16_t modifiers = 0)
{
	uint32_t character = ((key >= ' ') && (key < RETROK_DELETE))? key: 0;
	keyboard.callback(true, key, character, modifiers);
	core.run();
	keyboard.callback(false, key, 0, modifiers);
	core.run();
}

static void SavePicture(const char* name)
{
	if (saveDirectory.empty())
	{
		return;
	}
	std::ofstream file(saveDirectory + "/" + name + ".ppm", std::ios::binary);
	file << "P6\n" << frontend.width << " " << frontend.height << "\n255\n";
	for (uint32_t pixel : frontend.pixels)
	{
		const char color[] = {(char)(pixel >> 16), (char)(pixel >> 8), (char)pixel};
		file.write(color, sizeof(color));
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Helpers
//----------------------------------------------------------------------------------------------------------------------
static void WriteTestROM(const std::string& path)
{
	const unsigned int ram = 0xFF0000;
	ROMBuilder rom;
	auto writeControl = [&](unsigned int value) { rom.Word(0x33FC); rom.Word(value); rom.Long(0xC00004); }; // move.w #value,(C00004)
	rom.WriteByte(0xA10009, 0x40);
	rom.WriteByte(0xA10003, 0x40);
	for (unsigned int value : {0x8004u, 0x8104u, 0x8C81u, 0x8700u}) writeControl(value);
	rom.Word(0x23FC); rom.Long(0xC0000000); rom.Long(0xC00004);
	rom.Word(0x33FC); rom.Word(0x000E); rom.Long(0xC00000); // A red background
	size_t start = rom.GetPosition();
	size_t routine = start + 6;
	rom.Jump(routine + (RoutineLength * 6) + 2);
	for (unsigned int i = 0; i < RoutineLength; ++i) rom.Increment(ram + RoutineCount);
	rom.Return();

	size_t loop = rom.GetPosition();
	rom.Increment(ram + FirstCount);
	rom.Increment(ram + SecondCount);
	rom.Call(0x200 + (unsigned int)routine);
	rom.CopyByte(0xA10003, ram + Buttons);
	rom.Jump(loop);
	rom.Save(path, "JUE");
}

static void WriteSettings()
{
	std::string directory = frontendDirectory + "/Exodus Debugger";
	std::filesystem::create_directories(directory);
	Settings settings(directory + "/Settings.xml");
	settings.Set("DebuggerWindow0", "Main 68000 - Disassembly");
	settings.Set("DebuggerWindow1", "Memory - RAM");
	settings.Set("DebuggerWindow2", "VDP - Palette");
	CHECK(settings.Save());
	std::ofstream(directory + "/Layout.ini") << "[Window][Main 68000 - Disassembly]\nPos=" << WindowX << "," << WindowY << "\nSize=" << WindowWidth << "," << WindowHeight
		<< "\nCollapsed=0\n\n[Window][Memory - RAM]\nPos=" << MemoryX << "," << MemoryY << "\nSize=" << MemoryWidth << "," << MemoryHeight << "\nCollapsed=0\n\n"
		<< "[Window][VDP - Palette]\nPos=" << MemoryX << ",340\nSize=" << MemoryWidth << ",200\nCollapsed=0\n\n";
}

// Each count is only one byte
static unsigned int GetCount(Core& core, unsigned int address, unsigned int previous = 0)
{
	return (core.ReadRAM(address) - previous) & 0xFF;
}

static bool IsRunning(Core& core)
{
	// The loop runs many times in a frame, and the count could return to the same value
	bool running = false;
	for (unsigned int i = 0; i < 4; ++i)
	{
		unsigned int count = GetCount(core, FirstCount);
		core.run();
		running |= (GetCount(core, FirstCount) != count);
	}
	return running;
}

// A part of the picture from the console which no window covers
static bool IsPictureRed()
{
	uint32_t pixel = frontend.pixels[((size_t)600 * Width) + (Width / 2)];
	return ((pixel >> 16) > 0xC0) && ((pixel & 0xFFFF) == 0);
}

static void LoadCore(Core& core, const std::string& romPath)
{
	CHECK(core.Load(romPath));
	CHECK((frontend.timing.geometry.base_width == Width) && (frontend.timing.geometry.max_height >= Height));
	CHECK(StartContext());
	MoveMouse(1, (int)Height - 1);
}

//----------------------------------------------------------------------------------------------------------------------
// Tests
//----------------------------------------------------------------------------------------------------------------------
static void TestRunning(Core& core)
{
	core.Run(10);
	CHECK(IsPictureRed() && IsRunning(core));
	SavePicture("1-running");

	PressKey(core, RETROK_F2);
	CHECK(!IsRunning(core));
	frontend.sound.clear();
	core.Run(60);
	CHECK(frontend.sound.size() > 40000);
	CHECK(std::all_of(frontend.sound.end() - 2000, frontend.sound.end(), [](short sample) { return sample == 0; }));

	// This only has an effect on the loop if the frame ran
	unsigned int changes = 0;
	for (unsigned int i = 0; i < 4; ++i)
	{
		unsigned int count = GetCount(core, FirstCount);
		PressKey(core, RETROK_F3, RETROKMOD_SHIFT);
		changes += (GetCount(core, FirstCount) != count)? 1: 0;
		CHECK(!IsRunning(core));
	}
	CHECK(changes >= 3);
	PressKey(core, RETROK_F3);
	CHECK(IsRunning(core));
}

static void TestStepping(Core& core)
{
	// The keys for stepping are for the processor of the window which has the focus
	PressKey(core, RETROK_F2);
	Click(core, WindowX + (WindowWidth / 2), WindowY + 8);
	unsigned int first = GetCount(core, FirstCount);
	unsigned int attempts = 0;
	for (; (GetCount(core, FirstCount, first) == 0) && (attempts < RoutineLength + 10); ++attempts) PressKey(core, RETROK_F11);
	CHECK(GetCount(core, FirstCount, first) == 1);

	// It's now at the second instruction of the loop
	unsigned int second = GetCount(core, SecondCount);
	unsigned int routine = GetCount(core, RoutineCount);
	PressKey(core, RETROK_F11);
	CHECK((GetCount(core, SecondCount, second) == 1) && (GetCount(core, RoutineCount, routine) == 0));
	PressKey(core, RETROK_F10);
	core.Run(2);
	CHECK((GetCount(core, RoutineCount, routine) == RoutineLength) && (GetCount(core, FirstCount, first) == 1) && !IsRunning(core));
	SavePicture("2-stepping");

	// Go to the call again, then into the routine and out of it
	for (unsigned int i = 0; i < 4; ++i) PressKey(core, RETROK_F11);
	CHECK((GetCount(core, FirstCount, first) == 2) && (GetCount(core, SecondCount, second) == 2));
	PressKey(core, RETROK_F11);
	PressKey(core, RETROK_F11);
	CHECK(GetCount(core, RoutineCount, routine) == RoutineLength + 1);
	PressKey(core, RETROK_F11, RETROKMOD_SHIFT);
	core.Run(2);
	CHECK((GetCount(core, RoutineCount, routine) == RoutineLength * 2) && (GetCount(core, FirstCount, first) == 2) && !IsRunning(core));
}

static void TestBreakpoints(Core& core, const std::string& romPath)
{
	// Add one where it stopped, which is once each time around the loop
	ClickCurrentInstruction(core);
	PressKey(core, RETROK_F9);
	unsigned int first = GetCount(core, FirstCount);
	for (unsigned int i = 1; i <= 5; ++i)
	{
		PressKey(core, RETROK_F3);
		core.Run(2);
		CHECK((GetCount(core, FirstCount, first) == i) && !IsRunning(core));
	}
	SavePicture("3-breakpoint");

	// States can be used while it's stopped
	std::vector<unsigned char> state(core.getStateSize());
	CHECK(core.saveState(state.data(), state.size()));
	PressKey(core, RETROK_F3);
	CHECK(core.loadState(state.data(), state.size()) && (GetCount(core, FirstCount, first) == 5));
	PressKey(core, RETROK_F3);
	CHECK((GetCount(core, FirstCount, first) == 6) && !IsRunning(core));

	// It's kept for the next time
	StopContext(false);
	core.unloadGame();
	CHECK(!std::filesystem::is_empty(frontendDirectory + "/Exodus Debugger/Breakpoints"));
	LoadCore(core, romPath);
	core.Run(5);
	CHECK((GetCount(core, FirstCount) == 1) && !IsRunning(core));
	ClickCurrentInstruction(core);
	PressKey(core, RETROK_F9);
	PressKey(core, RETROK_F3);
	CHECK(IsRunning(core));
}

static void TestMemory(Core& core)
{
	auto pressUp = [&]() { frontend.buttons[0] = 1u << RETRO_DEVICE_ID_JOYPAD_UP; core.Run(4); bool pressed = ((core.ReadRAM(Buttons) & 1) == 0); frontend.buttons[0] = 0; core.Run(4); return pressed; };
	CHECK(pressUp());

	// Enter a value where the mouse is. The keyboard controls the game too, so that stops while a key is held.
	Click(core, MemoryX + 200, MemoryY + 150);
	extraInput[{RETRO_DEVICE_KEYBOARD, RETROK_UP}] = 1;
	CHECK(!pressUp());
	extraInput[{RETRO_DEVICE_KEYBOARD, RETROK_UP}] = 0;
	CHECK(pressUp());
	PressKey(core, RETROK_5);
	PressKey(core, RETROK_a);
	unsigned int changedCount = 0;
	for (unsigned int i = UnusedRAM; i < UnusedRAMSize; ++i) changedCount += (core.ReadRAM(i) == 0x5A)? 1: 0;
	CHECK(changedCount == 1);
	SavePicture("4-memory");
	Click(core, WindowX + (WindowWidth / 2), WindowY + 8);
	CHECK(pressUp());
}

static void TestContext(Core& core)
{
	// Everything is drawn in the same way after the context is replaced, whether or not there was a warning
	PressKey(core, RETROK_F2);
	core.Run(30);
	std::vector<uint32_t> pixels = frontend.pixels;
	CHECK(IsPictureRed());
	for (bool lost : {false, true, false})
	{
		StopContext(lost);
		core.Run(2);
		CHECK(StartContext());
		core.Run(2);
		CHECK(frontend.pixels == pixels);
	}
	PressKey(core, RETROK_F3);
}

static void TestFileWindow(Core& core)
{
	// Save some memory to a file, by using the menu of the memory window. Each window takes a few frames to open.
	std::string path = frontendDirectory + "/Exodus Debugger/Files/ab.bin";
	extraInput[{RETRO_DEVICE_MOUSE, RETRO_DEVICE_ID_MOUSE_RIGHT}] = 1;
	MoveMouse(MemoryX + 200, MemoryY + 150);
	core.Run(3);
	extraInput[{RETRO_DEVICE_MOUSE, RETRO_DEVICE_ID_MOUSE_RIGHT}] = 0;
	core.Run(3);
	SavePicture("5-menu");
	Click(core, MemoryX + 300, MemoryY + 260); // Save Everything to File
	core.Run(20);
	PressKey(core, RETROK_a);
	PressKey(core, RETROK_b);
	PressKey(core, RETROK_RETURN);
	core.Run(20);
	std::error_code error;
	CHECK(std::filesystem::file_size(path, error) == 0x10000);

	// Escape closes the file window again
	PressKey(core, RETROK_w, RETROKMOD_CTRL);
	core.Run(20);
	SavePicture("6-file");
	PressKey(core, RETROK_ESCAPE);
	core.Run(20);
	CHECK(IsPictureRed() && IsRunning(core));
}

// Moves the mouse to a part of the picture which is all red, and checks if a cursor is there
static bool IsCursorVisible(Core& core)
{
	const unsigned int x = frontend.width / 2;
	const unsigned int y = (frontend.height * 7) / 8;
	MoveMouse((int)x, (int)y);
	core.Run(2);
	for (unsigned int i = 0; i < 8; ++i)
	{
		uint32_t pixel = frontend.pixels[((size_t)(y + i) * frontend.width) + x + 1];
		if ((pixel & 0xFFFF) != 0)
		{
			return true;
		}
	}
	return false;
}

static unsigned int GetMenuHeight()
{
	// The menu bar is grey, and the picture is black or red
	unsigned int height = 0;
	while (((frontend.pixels[((size_t)height * frontend.width) + (frontend.width / 2)] & 0xFF) != 0) && (height < frontend.height)) ++height;
	return height;
}

static void SetOption(const char* name, const char* value)
{
	frontend.options[name] = value;
	frontend.optionsChanged = true;
}

static void TestWindow(Core& core)
{
	// There's nothing to say that the cursor is hidden without a window, so there always is one
	core.Run(2);
	CHECK((frontend.width == Width) && (frontend.height == Height) && IsCursorVisible(core));
	unsigned int menuHeight = GetMenuHeight();
	CHECK(menuHeight > 10);

	// The picture is always the same size as the window, and its shape doesn't have to match a television
	for (std::pair<int, int> size : {std::pair<int, int>(1504, 1000), std::pair<int, int>(700, 1200), std::pair<int, int>(1999, 1333)})
	{
		SetWindowSize(size.first, size.second);
		core.Run(2);
		CHECK(((int)frontend.width == size.first) && ((int)frontend.height == size.second));
		CHECK((GetMenuHeight() == menuHeight) && !IsCursorVisible(core));
	}
	SavePicture("7-window");

	// Options take effect without loading the game again
	SetOption("exodus_debugger_scale", "200%");
	core.Run(3);
	CHECK((GetMenuHeight() > menuHeight + 10) && (frontend.width == 1999));
	SavePicture("8-scale");
	SetOption("exodus_debugger_scale", "auto");
	core.Run(3);
	CHECK(GetMenuHeight() == menuHeight);
	SetOption("exodus_debugger_resolution", "1920x1080");
	core.Run(2);
	CHECK((frontend.width == 1920) && (frontend.height == 1080));
	SetOption("exodus_debugger_resolution", "auto");
	core.Run(2);
	SetOption("exodus_debugger_cursor", "shown");
	CHECK(IsCursorVisible(core));
	SetOption("exodus_debugger_cursor", "hidden");
	CHECK(!IsCursorVisible(core));
	SetOption("exodus_debugger_cursor", "auto");
	CHECK(!IsCursorVisible(core));
}

// With Game Focus, the frontend sends every key. Otherwise, it only sends the ones it doesn't use.
static void ChangeKey(Core& core, unsigned int key, bool down, bool sent)
{
	extraInput[{RETRO_DEVICE_KEYBOARD, key}] = down? 1: 0;
	if (sent)
	{
		keyboard.callback(down, key, 0, 0);
	}
	core.Run(5);
}

static void TestGameFocus(Core& core)
{
	auto press = [&](unsigned int key, bool downSent, bool upSent) { ChangeKey(core, key, true, downSent); ChangeKey(core, key, false, upSent); };
	for (unsigned int i = 0; i < 3; ++i)
	{
		// The frontend turns it on after the key is pressed, and off in the same way
		press(RETROK_SCROLLOCK, false, true);
		CHECK(IsCursorVisible(core));
		press(RETROK_F7, true, true);
		CHECK(IsCursorVisible(core));
		press(RETROK_SCROLLOCK, true, false);
		CHECK(!IsCursorVisible(core));
		press(RETROK_F7, false, false);
		press(RETROK_x, true, true);
		CHECK(!IsCursorVisible(core));
	}

	// Another window can get the release of a key
	press(RETROK_SCROLLOCK, false, true);
	press(RETROK_LALT, true, false);
	CHECK(IsCursorVisible(core));
	press(RETROK_SCROLLOCK, true, false);
	CHECK(!IsCursorVisible(core));

	// This works with any key, and when it's very short
	extraInput[{RETRO_DEVICE_KEYBOARD, RETROK_F7}] = 1;
	core.run();
	extraInput[{RETRO_DEVICE_KEYBOARD, RETROK_F7}] = 0;
	keyboard.callback(false, RETROK_F7, 0, 0);
	core.Run(5);
	CHECK(IsCursorVisible(core));
	press(RETROK_F7, true, false);
	CHECK(!IsCursorVisible(core));
	SetWindowSize(0, 0);
	core.Run(2);
	CHECK((frontend.width == Width) && IsCursorVisible(core));
}

//----------------------------------------------------------------------------------------------------------------------
int main(int argc, char** argv)
{
	std::wcout.setstate(std::ios_base::failbit);
	saveDirectory = (argc > 1)? argv[1]: "";
	if (!StartDisplay())
	{
		printf("This needs OpenGL\n");
		return SkippedResult;
	}
	std::filesystem::path programDirectory = std::filesystem::canonical("/proc/self/exe").parent_path();
	std::string corePath = programDirectory.string() + "/exodus_libretro.so";
	char directoryTemplate[] = "/tmp/exodus-test-XXXXXX";
	frontendDirectory = mkdtemp(directoryTemplate);
	std::string romPath = frontendDirectory + "/debugger.bin";
	WriteTestROM(romPath);
	WriteSettings();
	frontend.extraEnvironment = DebuggerEnvironment;
	frontend.receiveHardwareVideo = ReceiveHardwareVideo;
	frontend.getExtraInput = GetExtraInput;
	frontend.options["exodus_debugger"] = "enabled";

	// The results shouldn't depend on the screen of this computer
	unsetenv("WAYLAND_DISPLAY");
	unsetenv("DISPLAY");
	{
		Core core(corePath);
		LoadCore(core, romPath);
		TestRunning(core);
		TestStepping(core);
		TestBreakpoints(core, romPath);
		TestMemory(core);
		TestContext(core);
		TestFileWindow(core);
		TestWindow(core);
		TestGameFocus(core);

		// The frontend can close the game before its context
		core.unloadGame();
		StopContext(false);

		// The game still works without OpenGL
		supportOpenGL = false;
		CHECK(core.Load(romPath) && (messageCount == 1));
		core.Run(5);
		CHECK((frontend.width == 320) && IsRunning(core));
		core.unloadGame();
	}
	CHECK(frontend.errorCount == 0);
	eglTerminate(display);
	std::filesystem::remove_all(frontendDirectory);
	printf((failureCount == 0)? "All libretro debugger tests passed\n": "%u libretro debugger checks failed\n", failureCount);
	return (failureCount == 0)? 0: 1;
}
