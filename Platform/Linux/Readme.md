# Exodus on Linux

This plays games in a window, with sound, controllers, save states and backup RAM. It uses SDL3 and Dear ImGui. The debugger windows
from the Windows and macOS versions aren't here yet. [Plan.md](Plan.md) describes the remaining work.

## Building

You need clang, CMake, Ninja, SDL3, and the development files for expat, zlib, libjpeg, libpng and libtiff. CMake downloads Dear ImGui.

```bash
cmake -S Platform/Linux -B build-linux -G Ninja -DCMAKE_CXX_COMPILER=clang++
cmake --build build-linux
ctest --test-dir build-linux
```

| CMake option | Purpose |
| --- | --- |
| `-DEXODUS_BUILD_SDL=OFF` | Only build the programs without a window. SDL3 and Dear ImGui aren't needed. |
| `-DFETCHCONTENT_SOURCE_DIR_IMGUI=path` | Use a copy of Dear ImGui which has already been downloaded |

## Playing games

```bash
build-linux/exodus [--fullscreen] [--verbose] [game.bin]
```

ROMs can also be opened from the File menu, or dropped on the window. They must be plain binary files of up to 4MB. The program needs
the `plugins` and `Modules` folders which the build puts next to it.

| Key | Purpose |
| --- | --- |
| Ctrl+O, Ctrl+Q | Open a ROM, quit |
| F2, F3 | Pause, run |
| F4 | Turn the console off and on |
| F5, F8 | Save a state, load a state |
| F6, F7 | Change the state slot |
| F11, Escape | Full screen, leave full screen |
| F12 | Save a screenshot |
| Tab (hold) | Run as fast as possible |

Player 1 uses the arrow keys, with Z, X and C for A, B and C, Return for Start, A, S and D for X, Y and Z, and F for Mode. The first
gamepad is player 1, and the second is player 2. Everything can be changed in Settings > Controls.

Settings, states, screenshots and backup RAM are in `~/.local/share/Exodus`.

- Backup RAM is only written when a ROM is closed, restarted or replaced, or when you quit. If the program crashes or the computer
  loses power, anything a game saved since then is lost.
- Backup RAM and states are named after the ROM file, so two ROMs with the same file name share them.
- Some games are slow. See the plan.

## Running without a window

```bash
build-linux/exodus-headless --frames 240 game.bin picture.ppm
```

This runs as fast as it can, saves the last picture, and reports the speed.

| Option | Purpose |
| --- | --- |
| `--frames count` | The number of frames to run. The default is 120. |
| `--step milliseconds` | Advance with `ExecuteSystemStep` instead of running freely. **This currently gives wrong pictures.** See the plan. |
| `--audio path` | Save the sound from each device, as `path.1.wav`, `path.2.wav` and so on |
| `--state` | Also save a state, carry on for 30 frames, load the state, and run the same 30 frames again. The two pictures are saved as `.continued.ppm` and `.restored.ppm`. This always steps, so it's affected by the same problem. |
| `--verbose` | Show the system log |

When running freely it usually stops a few frames late, so don't use it to compare exact frames. It doesn't save backup RAM.

## How it works

| Location | Purpose |
| --- | --- |
| `CMakeLists.txt` | The build. It's separate from the one in the root, which is for macOS |
| `../Common/EmulatorHost` | Loads the plugins, console, controllers and ROM, and provides the interfaces the system expects from its user interface. It doesn't use SDL, so every program shares it. |
| `../SDL` | The application: window, sound, input, settings and menus |
| `Headless/Main.cpp` | The program without a window |
| `Tests/HostTest.cpp` | Checks controllers, regions, resets, states and backup RAM, using a ROM which it generates |

The build defines `EXODUS_NO_WIN32`. Shared code then uses standard C++ and POSIX instead of the Win32 API, and leaves out the
existing user interface. Nothing comes from the macOS port. The linker rejects unresolved symbols, so a new use of a Win32 function
stops the build.
