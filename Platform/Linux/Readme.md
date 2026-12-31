# Exodus on Linux

This is a starting point, not a finished port. It builds the emulation core and runs a ROM without a window. There's no user
interface yet. [Plan.md](Plan.md) describes the work to turn it into a complete version, using SDL3 and Dear ImGui.

## Building

You need clang, CMake, Ninja, and the development files for expat, zlib, libjpeg, libpng and libtiff.

```bash
cmake -S Platform/Linux -B build-linux -G Ninja -DCMAKE_CXX_COMPILER=clang++
cmake --build build-linux
```

## Running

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

When running freely it usually stops a few frames late, so don't use it to compare exact frames. ROMs must be plain binary files
of up to 4MB. The console is always an NTSC one, and there are no controllers or backup RAM.

## How it works

| Location | Purpose |
| --- | --- |
| `CMakeLists.txt` | The build. It's separate from the one in the root, which is for macOS |
| `Headless/Main.cpp` | Provides the interfaces the system expects from its user interface, and loads the console and ROM |

The build defines `EXODUS_NO_WIN32`. Shared code then uses standard C++ and POSIX instead of the Win32 API, and leaves out the
existing user interface. Nothing comes from the macOS port. The linker rejects unresolved symbols, so a new use of a Win32 function
stops the build.

A host receives sound by implementing `CreateAudioOutput`, from `IGUIExtensionInterface`. `Headless/Main.cpp` has an example.
