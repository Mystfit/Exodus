# Exodus on Linux

This plays games in a window, with sound, controllers, save states and backup RAM, and has windows for debugging them. It uses SDL3 and
Dear ImGui. [Plan.md](Plan.md) describes the remaining work.

## Building

You need clang, CMake, Ninja, SDL3, and the development files for expat, zlib, libjpeg, libpng and libtiff. CMake downloads Dear ImGui.

```bash
cmake -S Platform/Linux -B build-linux -G Ninja -DCMAKE_CXX_COMPILER=clang++
cmake --build build-linux
ctest --test-dir build-linux
```

| CMake option | Purpose |
| --- | --- |
| `-DEXODUS_BUILD_SDL=OFF` | Don't build the application. SDL3 isn't needed. |
| `-DEXODUS_BUILD_LIBRETRO=OFF` | Don't build the libretro core, which compiles the plugins a second time |
| `-DFETCHCONTENT_SOURCE_DIR_IMGUI=path` | Use a copy of Dear ImGui which has already been downloaded |

## Playing games

```bash
build-linux/exodus [--fullscreen] [--verbose] [game.bin]
```

ROMs can also be opened from the File menu, or dropped on the window. They must be plain binary files of up to 4MB, on their own or in a
ZIP file. The program needs the `plugins` and `Modules` folders which the build puts next to it.

| Key | Purpose |
| --- | --- |
| Ctrl+O, Ctrl+Q | Open a ROM, quit |
| F2, F3, Shift+F3 | Pause, run, run one frame |
| F4 | Turn the console off and on |
| F5, F8 | Save a state, load a state |
| F6, F7, Ctrl+0 to Ctrl+9 | Change the state slot |
| Shift+F5, Shift+F8 | Save a state to a file, load one from a file |
| F9 | Turn the speed limit off or on |
| F11, Escape | Full screen, leave full screen |
| F12 | Save a screenshot |
| Tab (hold) | Run as fast as possible |

Player 1 uses the arrow keys, with Z, X and C for A, B and C, Return for Start, A, S and D for X, Y and Z, and F for Mode. The first
gamepad is player 1, and the second is player 2. Everything can be changed in Settings > Controls.

Settings, states, screenshots, recordings, breakpoints and backup RAM are in `~/.local/share/Exodus`. Settings > Preferences can move most
of them.

Later consoles start with a boot ROM, which shows Sega's licence screen. It isn't included, and games don't need it. If you have a copy,
choose it in System > Boot ROM.

- Backup RAM is only written when a ROM is closed, restarted or replaced, or when you quit. If the program crashes or the computer
  loses power, anything a game saved since then is lost.
- Backup RAM, states and breakpoints are named after the ROM file, so two ROMs with the same file name share them.
- States can be saved as ZIP or XML files. Exodus on Windows uses the same format, but that hasn't been tested.
- Some games are slow. See the plan.

## Debugging games

Open windows from the Debug menu. Debug > Use Standard Layout arranges the most useful ones around the picture. They can be moved, joined
together as tabs, or docked at the sides, and they're in the same places next time.

| Part | Windows |
| --- | --- |
| 68000 and Z80 | Disassembly, breakpoints, watchpoints, call stack, trace and registers |
| 68000 | Exceptions, and active disassembly, which records what a game runs and writes source code from it |
| Memory | An editor for each memory, and for everything each processor can see |
| VDP | Palette, patterns, planes, sprites, registers, port monitor, layers, and what each pixel of the picture came from |
| YM2612 and PSG | Registers, channels, and recording each channel to a WAV file |
| System | Device control, which turns off, steps or resets each processor, and the event log |

While the disassembly has the focus, these keys work, and the game doesn't receive any keys:

| Key | Purpose |
| --- | --- |
| F9 | Add or remove a breakpoint on the selected line. Clicking the margin does the same. |
| F10, Ctrl+F10 | Step over, run to the selected line |
| F11, Shift+F11 | Step into, step out |

These work in every window:

| Key | Purpose |
| --- | --- |
| F2, F3, Shift+F3 | Pause, run, run one frame. F5 saves a state, so it doesn't continue as it does in some debuggers. |
| Ctrl+F5, Ctrl+F8 | Save or load a debugger state, which also contains the breakpoints and the other settings of the debugger |
| Ctrl+Shift+F5, Ctrl+Shift+F8 | Save or load a debugger state in a file |
| Ctrl+W | Load a window layout. Debug > Save Layout saves one. |
| Ctrl+Tab | Change window |

- Each ROM keeps its breakpoints and watchpoints. They're saved when it's closed, or when you quit.
- Right click in a memory window to save the memory to a file, or load a file into it.
- Values can be changed while a game is running, but it may write over them straight away.
- A watchpoint only checks the address where an access starts. A long write to FF0064 doesn't count as an access to FF0066.

## Playing games in RetroArch

The build also makes a libretro core, for playing games in RetroArch or another libretro frontend.

```bash
retroarch -L build-linux/exodus_libretro.so game.bin
```

To add it to RetroArch's menus, copy `exodus_libretro.so` to its core folder, and `exodus_libretro.info` to its core info folder. The core is one
file, and doesn't need the `plugins` and `Modules` folders.

| RetroPad | Mega Drive |
| --- | --- |
| Y, B, A | A, B, C |
| L, X, R | X, Y, Z |
| Select | Mode |

- The region and borders are in Core Options. The 3 button controller is in Controls, for games which don't work with 6 buttons.
- RetroArch keeps the backup RAM and states, so they're separate from the application's.
- States resume exactly where they were saved.
- Run-ahead and netplay aren't supported. Rewind works, but needs a fast computer, because it saves a state in every frame. If games become slow,
  check that it isn't on.

### Debugging in RetroArch

The core has the same debugger windows as the application. Turn on **Debugger** in Core Options, then close the game and load it again. "Restart"
isn't enough. This needs OpenGL 3.2. If the frontend doesn't have it, the core shows a message and runs without the debugger.

- Open windows from the **Debug** menu, with the mouse.
- The keys are the same as in the application, but RetroArch uses most of them itself. Turn on its **Game Focus** to send them to the
  debugger, with Scroll Lock unless you've changed it. Turn it off again to use RetroArch's keys.
- While you type in a debugger window, the game doesn't get those keys as controller buttons.
- The debugger fills the window, and its text has the same scale as the system. If either is wrong, change **Debugger Resolution** or **Debugger
  Scale** in Core Options. RetroArch's aspect ratio has to be "Core Provided", or it stretches the picture or leaves space around it.
- The debugger draws its own mouse cursor, because RetroArch hides the normal one in full screen and with Game Focus. In a window without Game
  Focus you'll see both. Set **Debugger Mouse Cursor** to hidden if you mostly use it that way.
- The console can be paused from RetroArch or from the debugger. Use the debugger's, as the windows can't be used while RetroArch is paused.
- The windows, breakpoints and files you save are in `Exodus Debugger`, in RetroArch's folder for saved games. To choose a file somewhere else, type
  its full path.
- Copying text only works between the debugger's own windows, because a core can't use the clipboard.
- There's no "Turn Off and On". Use "Press Reset Button", or close the game and load it again.

The application is better for debugging for a long time. It has normal windows for choosing files, the clipboard, and all of its keys.

## Running without a window

```bash
build-linux/exodus-headless --frames 240 game.bin picture.ppm
```

This runs as fast as it can, saves the last picture, and reports the speed.

| Option | Purpose |
| --- | --- |
| `--frames count` | The number of frames to run. The default is 120. |
| `--by-frame` | Run one frame at a time instead of running freely. This stops after exactly the right number of frames, so use it to compare pictures. |
| `--step milliseconds` | Advance with `ExecuteSystemStep` instead of running freely |
| `--audio path` | Save the sound from each device, as `path.1.wav`, `path.2.wav` and so on |
| `--state` | Also save a state, carry on for 30 frames, load the state, and run the same 30 frames again. The two pictures are saved as `.continued.ppm` and `.restored.ppm`. Use this with `--by-frame`. Otherwise, it advances 5ms at a time for this part. |
| `--verbose` | Show the system log |

When running freely it usually stops a few frames late. It doesn't save backup RAM.

## How it works

| Location | Purpose |
| --- | --- |
| `CMakeLists.txt` | The build. It's separate from the one in the root, which is for macOS |
| `../Common/EmulatorHost` | Loads the plugins, console, controllers and ROM, and provides the interfaces the system expects from its user interface. It doesn't use SDL, so every program shares it. |
| `../Common/Picture`, `../Common/Settings` | Copy the picture from the VDP, and keep settings in a file |
| `../Debugger` | The debugger windows. `Debugger` manages them, and they're in the files ending in `Window` or `Windows`. They don't use SDL: what they need from the program is in `IDebuggerPlatform`. |
| `../SDL` | The application: window, sound, input and menus |
| `../Libretro` | The libretro core. `Core` has the functions a frontend calls. `CoreDebugger` shows the debugger, using `OpenGLRenderer` to draw it and `FileWindow` to choose files. `FrontendWindow` and `Monitors` find the size and scale of the window. |
| `Headless/Main.cpp` | The program without a window |
| `Tests/HostTest.cpp` | Checks controllers, regions, resets, states, backup RAM, ZIP files and the boot ROM, using ROMs which it generates |
| `Tests/DebuggerTest.cpp` | Checks stepping, breakpoints, watchpoints, debugger states, the trace and the timing of `MOVEM`. With `--frames`, it runs one frame at a time, as the libretro core does. |
| `Tests/FrameTest.cpp` | Checks running one frame at a time. `exodus-frame-test Tests/FrameChecksums.txt rom.bin...` compares 100 frames of the test ROMs, and checks that running freely gives the same pictures. |
| `Tests/LibretroTest.cpp` | Checks the libretro core. `exodus-libretro-test rom.bin...` compares its pictures with the ones from the plugins. |
| `Tests/LibretroDebuggerTest.cpp` | Checks the debugger in the libretro core, with OpenGL but no window. `exodus-libretro-debugger-test directory` also saves pictures of it. |

The build defines `EXODUS_NO_WIN32`. Shared code then uses standard C++ and POSIX instead of the Win32 API, and leaves out the
existing user interface. Nothing comes from the macOS port. The linker rejects unresolved symbols, so a new use of a Win32 function
stops the build.
