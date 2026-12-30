# Exodus on Linux

This is a starting point, not a finished port. It builds the emulation core and runs a ROM without a window. There's no user
interface and no sound. [Plan.md](Plan.md) describes the work to turn it into a proper Linux library and a libretro core.

## Building

You need clang, CMake, Ninja, and the development files for expat, zlib, libjpeg, libpng, libtiff and OpenGL. The OpenGL headers
are only needed because some shared headers include them.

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
| `--state` | Also save a state, carry on for 30 frames, load the state, and run the same 30 frames again. The two pictures are saved as `.continued.ppm` and `.restored.ppm`. This always steps, so it's affected by the same problem. |
| `--verbose` | Show the system log |

When running freely it usually stops a few frames late, so don't use it to compare exact frames. ROMs must be plain binary files
of up to 4MB. The console is always an NTSC one, and there are no controllers or backup RAM.

## How it works

| Location | Purpose |
| --- | --- |
| `CMakeLists.txt` | The build. It's separate from the one in the root, which is for macOS |
| `Headless/Main.cpp` | Provides the interfaces the system expects from its user interface, and loads the console and ROM |
| `Headless/SilentAudio.cpp` | An audio device which discards everything |
| `Compat/include` | Replaces a few headers from the macOS port |

`windows.h` and `Kernel.cpp` come from the macOS port's Win32 compatibility layer. The rest of that layer is for the user interface,
so it isn't built. The plugins still refer to it, and the linker is told to ignore that. If one of those functions is ever called,
the program stops with a "symbol lookup error".
