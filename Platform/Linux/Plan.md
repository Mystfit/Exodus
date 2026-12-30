# Plan: Linux library and libretro core

This is a handover for whoever continues this work. It was written on 2026-12-31, on the `linux-support` branch, which starts from
`macos-port`. Read [Readme.md](Readme.md) first. Update the status table and the handover section as you go.

## Goal

1. **A core library for Linux** which has no user interface code, runs one frame at a time, and gives correct, repeatable results.
2. **A libretro core** built on that library.
3. Later, access to the debugger features (breakpoints, registers, memory, VDP views) from other programs. Libretro has no
   standard way to offer these, so they belong in the library.

The Windows and macOS versions must keep working. Nothing here should change how they behave.

## Status

| Stage | Work | Status |
| --- | --- | --- |
| 0 | Prove that the core runs on Linux | Done |
| 1 | Core library without Win32 | Not started |
| 2 | Run exactly one frame | Not started. The cause of the current problem is known. |
| 3 | Libretro core | Not started |
| 4 | Save states in memory | Not started |
| 5 | Speed, memory and accuracy | Not started |
| 6 | Debugger interface | Not started. Agree the scope with the owner first. |

Stage 2 doesn't depend on stage 1, and is the best place to start: the tests for every other stage need exact frames.

## What is known

Measured on a Ryzen 5 7640U with the test program from this branch, unless stated otherwise.

**Speed.** Running freely, 600 frames, three runs each:

| ROM | Exodus | BlastEm |
| --- | --- | --- |
| Sonic sample from SGDK | 176-205 fps | 555-567 fps |
| titan256c (many palette changes) | 201-204 fps | 550-559 fps |
| Benchmark sample from SGDK | 205-206 fps | 506-645 fps |
| Direct color DMA test | **29-32 fps** | 560-565 fps |

It uses nearly 3 processor cores and about 510MB of memory. With one core it still ran a game at 98 fps (measured once).

**Accuracy.** All five test ROMs show the right effects: 512 colours from palette changes on every line, 164 with shadow/highlight,
160 sprites, and direct color DMA. The stray dots from palette changes during active display appear too. One result is wrong; see stage 5.

**Test ROMs.** The owner has them in `test-roms/`, which isn't committed. Ask if it's missing.

| ROM | Correct picture |
| --- | --- |
| `1-baseline.bin` | 60 colours, no stray pixels, the same in every frame |
| `2-palette-per-line.bin` | 512 colours, with a few columns of stray dots which move between frames |
| `3-shadow-highlight.bin` | 164 colours, the same in every frame |
| `4-direct-color-dma.bin` | 496 colours, the same in every frame |
| `5-sprite-reuse.bin` | 160 squares in two groups of five rows, the same in every frame |

## Stage 1: core library without Win32

- [ ] Remove Win32 from the core. In `Devices` and `System`, only these files mention it: each plugin's `interface.cpp` (version
      information), `S315_5313.h`, `System.h`, `DeviceContext.h`, `DeviceContext.inl` and `ExecutionManager.h`. Most of the need comes
      from `Support Libraries/WindowsSupport`, which mixes path functions with window functions. Split it.
- [ ] Replace the borrowed `Kernel.cpp` and `AppleShims.h` with standard C++ for threads, files and events.
- [ ] Put an interface in front of `AudioStream`, so that a host can receive the samples. It's used in `YM2612.cpp` and `SN76489.cpp`.
- [ ] Link the system and devices into one library. Things to watch for:
  - `ExecuteTime`, `EffectiveAddress`, `NEG` and `NOP` are defined by both the M68000 and Z80 plugins. Linking them together would
    silently mix them up. Put each device in its own namespace.
  - Every plugin exports `GetDeviceEntry` and `GetInterfaceVersion`. `Exodus/main.cpp` has code for static linking, but it's out of
    date and refers to functions which no longer exist.
- [ ] Embed `Sega Mega Drive 1600.xml` and the controller modules, and load ROMs from memory. `WriteROMModule` in `Main.cpp` writes a
      temporary file at the moment.
- [ ] Stop depending on the locale. `HierarchicalStorageTree::LoadData` uses `iswprint`, which removes every non-ASCII character unless
      the program has set a UTF-8 locale, so a ROM in a folder called "é" isn't found. The test program calls `setlocale`, but a
      library can't change that for its host.
- [ ] Remove `--unresolved-symbols=ignore-all` from the build.

**Done when:** the library links with no unresolved symbols and without OpenGL, image libraries or anything from
`Platform/MacOS`, and the five test ROMs give the same pictures as before.

## Stage 2: run exactly one frame

**The problem.** `System::ExecuteSystemStep` starts every device thread, advances, then stops them all again. Stopping during a frame
loses sprites from the rest of that frame. With `5-sprite-reuse.bin`, 7 of 10 frames were wrong with 5ms steps. Running freely, all 10
were right.

**The fix, tried in a throwaway copy.** Start the threads on the first call and leave them running between calls. All 40 pictures
were then right, with steps of 1, 5, 16 and 20ms. Speed also went from about 80 to about 190 fps, and three runs of 120 frames were identical.
It isn't on this branch, because it needs a proper design: the experiment never stopped the threads.

- [ ] Add a function to `System` which runs until the VDP finishes a frame, leaving the threads paused but alive. A new frame is
      counted where `_lastRenderedFrameToken` is increased, in `S315-5313_Rendering.cpp`.
- [ ] Before returning, wait for the render threads of the VDP, YM2612 and SN76489. They can be up to four timeslices behind. Read the
      `##FIX##` comments in `RenderThread` first: the counter meant for this isn't reliable.
- [ ] Stop the threads for save states, reset, loading a ROM, and shutting down.
- [ ] Find out why stopping loses sprites, and fix that too. The Windows debugger uses the same function to step, so it may be affected.
      Check there before assuming so.
- [ ] Add a test which compares 100 consecutive frames of each test ROM with stored pictures.

**Done when:** that test passes 20 times in a row, and no frame needs more than one call.

## Stage 3: libretro core

- [ ] Use `libretro.h` from libretro-common, which has a permissive licence.
- [ ] `retro_run`: read input, run one frame, send the picture and that frame's audio. Video is XRGB8888. The width can change
      between 256 and 320 during a frame, and interlaced frames and borders need a decision.
- [ ] Audio: the YM2612 (stereo) and SN76489 (mono) each create their own 48kHz stream. Mix them into one, and send the right
      number of samples for each frame.
- [ ] Input: 3 and 6 button controllers, using the existing modules.
- [ ] Region, from the ROM header with an option to override it. PAL needs `retro_get_system_av_info` to report 50 fps.
- [ ] Work RAM and backup RAM through `retro_get_memory_data`. The ROM loader extension shows how backup RAM is mapped.
- [ ] `retro_unload_game` and `retro_deinit` must stop every thread. The core may be loaded again in the same process, so static objects
      must be safe to reuse. At the moment, exiting normally can hang, because a static object is destroyed while a thread is still
      using it. The test program avoids that with `_exit`, which a library can't do.
- [ ] Build files and an `.info` file. Ask the owner before submitting anything to the libretro project.

**Done when:** games run in RetroArch for 30 minutes with no audio dropouts, and a ROM can be loaded and unloaded 20 times without a
crash or growing memory use.

## Stage 4: save states in memory

States are saved as XML in a ZIP file: 17KB, 25-65ms to save and 10-30ms to load. That's too slow for rewind or run-ahead, which need
several each frame.

- [ ] Fix the messages after loading: "Failed to find matching line state change in RevokeSetLineState". They come from comparing a saved
      `AccessTime` with a recalculated one for exact equality. One possible cause is that the time loses precision when it's written as text.
- [ ] Add a binary format with a fixed maximum size, for `retro_serialize`. Keep the existing format for the application.
- [ ] Make loading exact. With the stage 2 experiment, four of the five test cases resumed with identical pictures (ROMs 1, 3 and 5, and a
      game). ROM 2 didn't: its stray dots moved, so timing isn't restored exactly.

**Done when:** each test ROM gives the same 60 frames after loading a state as it did the first time.

## Stage 5: speed, memory and accuracy

- [ ] **Direct color DMA is too slow**, at about 30 fps. It needs 60. Profile it before changing anything.
- [ ] **Direct color DMA isn't steady.** The picture moves 6 pixels sideways on every other frame. It's steady in BlastEm, and that's how
      it's described on real consoles. The likely cause is that the processors are timed for each instruction, not each bus cycle, which
      the author has described as a limitation. Confirm that before planning a fix, because the fix would be a large project.
- [ ] Memory: the VDP keeps detailed information about every pixel in three buffers of 512x512, for the debugger. Allow this to be turned off.
- [ ] ROMs over 4MB need bank switching, which isn't supported.
- [ ] Find out how many games work. In 2015, the author said that many stopped at a black screen.

**Done when:** all five test ROMs run at full speed, and known problems are listed in the readme.

## Stage 6: debugger interface

The owner wants to use Exodus's debugger from another program. Devices already expose their state through `GenericAccess`, and the
views are separate extensions, so this should be possible without the existing windows. Agree the scope first. It will probably include:
pause, step, breakpoints and watchpoints, registers, memory, and VDP palettes, tiles, planes and sprites.

## Rules

- Keep commits small and separate, as on `macos-port`. Fixes which help every platform go in their own commits.
- Files from the original project use CRLF line endings. Keep them. New files in `Platform` use LF.
- Exodus is under the MIT licence. BlastEm is GPL, and Genesis Plus GX and PicoDrive are non-commercial. Compare results with them, but
  **don't copy their code**, including their libretro code.
- Don't commit commercial ROMs, Sega's boot ROM, or ROMs without a licence.
- Don't push, open pull requests, or contact other projects without asking the owner.

## Questions for the owner

- Should Linux also get the full user interface? It would need a replacement for the parts of the macOS port which use Cocoa. This plan
  assumes not.
- Should the general fixes be offered to the original project?

## Handover

- **Last worked on:** stage 0.
- **Next:** stage 2, then stage 1.
- **Not checked:** that Windows and macOS still build with this branch. The changes outside `Platform/Linux` are small: `<cmath>` in two files, and
  the thread name function in `Threading.cpp`.
