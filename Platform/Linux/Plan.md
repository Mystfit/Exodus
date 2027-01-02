# Plan: Exodus on Linux

This is a handover for whoever continues this work. It was written on 2026-12-31, on the `linux-support` branch, which starts from
`macos-port`. The goal and order were changed the same day, after the owner asked for a full Linux version. Read
[Readme.md](Readme.md) first. Update the status table and the handover section as you go.

## Goal

1. **A complete Linux version of Exodus**, with video, sound, controllers and the debugger. It uses SDL3 and Dear ImGui instead of
   another set of replacements for Windows functions.
2. **A core with no user interface code** which that version, a libretro core and the test program can all share. The debugger windows are shared
   too, but separately.
3. **A libretro core**, for playing games in RetroArch and similar programs, with the debugger as an option.
4. Later, the same SDL3 version on macOS and Windows, once it has everything the current ones do.

The Windows and macOS versions must keep working. Nothing here should change how they behave.

## Status

| Stage | Work | Status |
| --- | --- | --- |
| 0 | Prove that the core runs on Linux | Done |
| 1 | Core without Win32 | Done |
| 2 | Playable SDL3 program | Written and tested with scripts. Needs playing with a real window, speakers and gamepad. |
| 3 | Debugger windows | Done, including everything else the Windows version offers. Needs using on a real project. |
| 4 | Run exactly one frame | Done |
| 5 | Libretro core | Done. Needs playing with real games in RetroArch. |
| 6 | Save states in memory | Not started |
| 7 | Speed, memory and accuracy | Not started |
| 8 | Move macOS and Windows to the SDL3 version | Not started. Ask the owner first. |

## Why SDL3 and Dear ImGui

| Option | Decision |
| --- | --- |
| SDL3 and Dear ImGui | **Chosen.** SDL3 covers windows, input, controllers and sound on all three systems. ImGui draws the debugger windows inside one main window, so it doesn't depend on placing separate windows, which Wayland doesn't allow. Both have permissive licences. |
| Replace the Win32 calls again | Rejected. The macOS layer took a lot of code, and Linux would need its own version of all of it. |
| Only libretro | Rejected as the main version. A core can show the debugger, but without windows for choosing files, a clipboard, or its own keys, and the text is scaled with the picture. It's still planned as a second one. |
| Qt | Rejected. It could work, but it's a much larger dependency, and every view would still need rewriting. |
| Wine | Rejected. That runs the Windows version, and doesn't give us a Linux one. |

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
160 sprites, and direct color DMA. The stray dots from palette changes during active display appear too.

**Test ROMs.** The owner has them in `test-roms/`, which isn't committed. Ask if it's missing.

| ROM | Correct picture |
| --- | --- |
| `1-baseline.bin` | 60 colours, no stray pixels, the same in every frame |
| `2-palette-per-line.bin` | 512 colours, with a few columns of stray dots which move between frames |
| `3-shadow-highlight.bin` | 164 colours, the same in every frame |
| `4-direct-color-dma.bin` | 496 colours, the same in every frame |
| `5-sprite-reuse.bin` | 160 squares in two groups of five rows, the same in every frame |

## Stage 1: core without Win32

`EXODUS_NO_WIN32` is the switch. When it's defined, nothing includes `windows.h`, and the core uses standard C++ and POSIX. When it
isn't, as on Windows and macOS, files, audio and the user interface use the same functions as before. Locks, timers and timestamps
now use standard C++ everywhere.

- [x] Threads, locks, timers and dates (`ThreadLib`), files (`Stream/FileHandle.h`), WAV files, and paths (`WindowsSupport`).
- [x] `IAudioOutput`: a host can receive the samples from each device, by implementing `CreateAudioOutput` in `IGUIExtensionInterface`.
      If it doesn't, Windows and macOS use `waveOut` as before, and Linux is silent.
- [x] Loading modules no longer depends on the locale when `EXODUS_NO_WIN32` is defined.
- [x] The linker rejects unresolved symbols, and nothing comes from `Platform/MacOS`.

The rest of the original plan for this stage was to link everything into one library, load games from memory, and remove the image libraries,
because the libretro core seemed to need that. Stage 5 explains why it doesn't.

**Checked:** four test ROMs (1, 3, 4 and 5) give the same pictures as before, at three different lengths. The original Linux build, which used the
macOS compatibility layer, still builds from the changed source and gives the same pictures too. A generated ROM plays 440 Hz on each
sound chip, and the right frequency arrives through `IAudioOutput`.

## Stage 2: playable SDL3 program

`Platform/Common/EmulatorHost` does everything which doesn't depend on SDL, so the libretro core can use it too. `Platform/SDL` is the
application.

- [x] Video: the last complete frame from the VDP, with the correct aspect ratio for NTSC and PAL, and optional borders.
- [x] Sound: one SDL audio stream for each device, which SDL mixes.
- [x] Keyboard and gamepads, which can be changed, for 3 and 6 button controllers. Each controller button has its own key code in
      `ISystemDeviceInterface::KeyCode`, and the application decides which real keys press it.
- [x] Load ROMs from a file dialog, the command line, and by dropping a file on the window. Detect the region, or choose one.
- [x] Save states, settings, screenshots, and backup RAM.
- [ ] Play games for 30 minutes on Wayland and X11, with sound and a gamepad.

Saving backup RAM while a game is running was considered, and left for later as a separate feature, because the original doesn't do it
either. Backup RAM is written when the ROM is unloaded, and players can save states.

**Done when:** games can be played for 30 minutes on Wayland and X11, with sound and a controller.

**Checked**, using SDL's offscreen video and simulated input: keys and a virtual gamepad reach the game, including keys pressed while
paused. Backup RAM survives quitting. PAL ROMs run at 50 fps. Tones have no gaps or clicks for 45 seconds, even when the audio device
runs 0.3% faster or slower than it should. The test ROMs give the same pictures as before. `Tests/HostTest.cpp` covers the rest.

**Problems in the shared code which this found and fixed.** These affect Windows and macOS too, so each group has its own branch from
`master`, which can become a pull request. `linux-support` merges them.

`fix-backup-ram`:

- Only the first 512 bytes of backup RAM were connected, so games which use more overwrote their own saves. Existing save files still
  load, but ones from those games were already damaged.
- The initial contents of RAM were ignored, so new backup RAM contained 0 instead of FF.

`fix-save-states`:

- A state couldn't be loaded if the name of the ROM contained `&` or `<`.
- A state which was loaded before the system first ran was lost.

`fix-disconnected-controllers`:

- Removing a controller left its last buttons connected.

## Stage 3: debugger windows

The aim is Mega Drive development. Two shared interfaces provide most of what the windows need:

- `GenericAccess` describes registers as pages of named values. The VDP registers have values but no descriptions.
- `IProcessor` gives disassembly, breakpoints, watchpoints, the call stack and trace.

- [x] Processors: disassembly, registers, breakpoints, watchpoints, call stack, trace, exceptions, active disassembly, stepping.
- [x] Memory viewer and editor.
- [x] VDP: palettes, patterns, planes, sprites, registers, port monitor, and pixel information.
- [x] YM2612 and SN76489.
- [ ] Use it to debug a real project, in a real window.
- [x] Event log: filter it by level, clear it, and save it.
- [x] Keep breakpoints and watchpoints after closing, for each ROM. The original only keeps them in debugger states.
- [ ] Remove `HWND` from the shared interfaces, or leave `IUIManager` and `ViewBase` to the old versions. They're the only shared
      interfaces which contain one, and they're excluded when `EXODUS_NO_WIN32` is defined.

**Done when:** everything in the existing debugger can be done in the new one.

**Checked:** `Tests/DebuggerTest.cpp` covers stepping, breakpoints, watchpoints and the trace. Scripts used the windows with SDL's
offscreen video. All of them open together at 60 fps, including while changing ROM and loading states. The area which the planes window
shows as on screen matches the VDP's own record for every pixel, in each scrolling mode without interlacing. Both tests and the
application run with the address and undefined behaviour sanitizers. They still report two harmless faults in the original code: memory
from `new[]` released with `delete` in `BusInterface::AddItemToThinVector`, and a reference to a missing parent in
`HierarchicalStorageNode::GetParent`.

**Problems in the shared code which this found and fixed**, each group in its own branch from `master` as in stage 2.

`fix-stopping-and-stepping`:

- Stopping hung about once in 10,000 times, because a thread missed the request. This affected pausing, saving and stepping.
- Stepping one device never finished if another one was at a breakpoint.
- A worker thread could read counters which no longer existed, after the end of a timeslice.

`fix-breakpoint-counters-and-trace`:

- Turning on "break on counter" before setting a counter crashed with a division by zero.
- After each stop, the trace had missing, empty or repeated entries. Loading a debugger state could write past the end of it.

`fix-uninitialized-values`:

- The VDP could read outside its sprite memory just after starting, and crash.
- After loading a state, writes which it contained could be treated as unfinished, and lost in a rollback.
- Mapping a device to a bus read an unset value, because the constructor cleared the wrong one.
- `Data` used shifts which aren't defined for 0 or 32 bits. Compilers may remove the code after them.

`fix-state-files`:

- States saved as XML could never be loaded, because loading looked for the memory files under a different name.
- The picture in a state mixed two frames, because it came from the one being drawn.

### Compared with the Windows version

Every menu, window and setting of the Windows version was compared with this one, from its source code and resource files. The Windows
version wasn't run. Everything has an equivalent here, apart from these:

| Windows version | Here |
| --- | --- |
| Load, unload and manage modules, and choose the system which loads at the start | Not included. There's only one console to load, and the application always loads it with two controllers. This would matter if Exodus emulated another system. |
| Folders for modules and assemblies | Not included. They're next to the program. |
| YM2612 envelope picture | Not available there either. Its menu item is commented out. The values are in the YM2612 debugger window. |
| VDP settings for the picture | View menu. The ones which only affect how the old window draws aren't needed. |
| Debug console | `--verbose` |
| Dashboards, and windows outside the main one | Windows dock inside the main window, and layouts can be saved. Separate windows aren't possible, because the SDL renderer for ImGui doesn't support them, and Wayland doesn't let a program place them. |

ZIP files must use normal compression. The ZIP library can't read files which are stored without it, on any system.

## Stage 4: run exactly one frame

`EmulatorHost::RunFrame` runs until the VDP finishes a picture. It uses `System::ExecuteSystemTimeslice`, which runs one timeslice and
stops. The core doesn't know what a frame is. The host does, because the VDP ends a timeslice at vsync and reports that it's there.

- [x] Running by frame gives exactly the same emulation as running freely. Both use the same timeslices, because where one ends isn't
      completely invisible to the devices. An earlier version used longer ones, and one to three pictures of each ROM changed on PAL.
- [x] A frame ends where vsync starts, as that's already the end of a timeslice. `_lastRenderedFrameToken` increases a few lines later,
      so waiting for that would need another timeslice, or show every picture one frame late.
- [x] Stopping during a frame lost sprites, for two reasons. Both are fixed, and `ExecuteSystemStep` now gives the right pictures of
      `5-sprite-reuse.bin` with steps of 1, 5, 16 and 20ms. The fixes are separate, as this is shared code.
  - If the VDP stopped during a DMA, its new DMA thread started before there was a timeslice, and used the length of the previous one.
    The VDP was then up to a whole step ahead of its renderer, permanently.
  - A render thread which was told to stop threw away the timeslices it hadn't drawn yet. The YM2612 and SN76489 did this too.
- [x] `Tests/FrameTest.cpp` checks this with ROMs it generates, on NTSC and PAL: no frame is skipped, repeated or partly drawn, no sound is
      lost, and button changes apply to the next frame. It covers each screen mode, and saving, loading, stepping and breakpoints
      between frames.
- [x] It can also compare 100 consecutive frames of the test ROMs with `Tests/FrameChecksums.txt`, and with running freely. The ROMs aren't
      in the repository.
- [x] The application has System > Run One Frame, with Shift+F3.

**Not kept: leaving the threads waiting between frames.** The plan was to do this for speed. Once stopping no longer lost work, it was only
9 to 22% faster. It needed another state in `System` which every operation had to handle, and a new function in every device, so the simpler
version is better. If speed becomes a problem in stage 5, measure this again.

**Known limits:**

- When `RunFrame` returns, the last pixels of the bottom border haven't been drawn, because the VDP moves to the next line before the end of
  the current one. The picture inside the borders is always complete.
- With `ExecuteSystemStep`, some pictures of `4-direct-color-dma.bin` differ from running freely, because steps end in the middle of its DMA.
  The exact reason isn't known. `RunFrame` isn't affected.

## Stage 5: libretro core

The core of the emulator should hardly change for this. Devices shouldn't know what uses them, so nothing about libretro or frames belongs in
`System` or `Devices`. **Ask the owner before any other change to them.**

What an experiment showed on 2027-01-01, with a prototype which wasn't kept:

- **One library works without changing the source.** The M68000 and Z80 plugins both define `ExecuteTime`, `EffectiveAddress`, `NEG` and `NOP`,
  and every plugin exports `GetDeviceEntry` and `GetInterfaceVersion`. Renaming those with compiler definitions for each plugin was enough. ROMs 1, 3, 4
  and 5 gave the same pictures. Namespaces would be cleaner, but would touch up to 170 files.
- **Files can come from memory.** The system opens ROMs and modules with `IGUIExtensionInterface::OpenExistingFileForRead`, which the host
  implements.
- **It can be loaded again.** After `EmulatorHost::Shutdown`, every thread stopped, and six cycles didn't use more memory. Exiting normally didn't
  hang in ten attempts, although it had before.
- **The debugger works in a core.** The existing windows were drawn into libretro's picture, and used through its mouse and keyboard. RetroArch
  loaded it, ran 300 frames and unloaded it.
- **A core can't use SDL.** RetroArch loads SDL2, which has functions with the same names as SDL3. The prototype called the wrong ones and
  crashed until it was isolated.

### Step 1: separate the debugger windows from SDL

- [x] `Platform/Debugger` has the windows. They use `IDebuggerPlatform` for textures, choosing files and showing errors, and ImGui for
      everything else. `Platform/SDL/DebuggerPlatform` implements it for the application.
- [x] `Platform/Common/Picture` copies the picture from the VDP, for any program to draw.

**Checked:** the application draws exactly the same pixels as before, with 41 debugger windows open, after running 40 frames, setting a breakpoint,
stepping, and choosing a pixel of the picture.

### Step 2: a core for playing games

- [x] `Platform/Libretro` has the core. Everything is in `exodus_libretro.so`, including the plugins and modules, and only the libretro functions
      are visible outside it. `libretro.h` is from libretro-common, which has a permissive licence.
- [x] `retro_run` runs one frame with `RunFrame`, and sends its picture. If the width changes partway through a frame, every line is stretched to
      1280 pixels, as in the application. Interlaced fields are shown one at a time. Borders are an option.
- [x] `AudioMixer` mixes the two chips, and sends the right number of samples for each frame. The chips make sound in groups which don't match
      the frames, and round the size of each group down. That makes them up to 0.2% slow, by different amounts, so the mixer corrects each one.
- [x] 3 and 6 button controllers, the region and its speed, work RAM and backup RAM. The frontend keeps the backup RAM.
- [x] Normal save states, in memory. `System::SaveStateToStream` is the only change to the system.
- [x] `exodus-libretro-test` loads the core in the same way as a frontend.
- [ ] Try it in RetroArch with real games, a controller and a screen.
- [ ] Check work RAM with cheats or achievements. Each word is in the order the computer uses, which other cores are thought to do too.
- [ ] The core needs expat, zlib, libpng, libjpeg and libtiff to be installed. Some versions of RetroArch may not have them, and the last two aren't
      needed for playing games.
- [ ] A boot ROM, from the frontend's system folder.
- [ ] Ask the owner before submitting anything to the libretro project.

**Checked:** the pictures are the same as with the plugins, for 199 frames of all five test ROMs. A tone played for 30 minutes of game time
without a gap. Loading and unloading the core 20 times stopped every thread, and used 2MB more memory. Hidden, RetroArch 1.22.2 ran it, saved and
loaded a state, reset it, saved the backup RAM and unloaded it. The address sanitizer only finds the first problem below. A frame takes 6 to 7ms, or
11ms with direct color DMA.

**Found while testing this, and fixed** in `fix-vdp-width-change`:

- When the width changed from 320 to 256, or the console was reset while it was 320, the VDP read past the end of `InternalOperationsH32` and
  `VramOperationsH32InactiveLine`. The change happens in horizontal blanking at position 358, but the 256 pixel table only has 342 entries.
- The VDP never cleared its picture buffers. It doesn't draw all of the very first picture, so one line could show what was in memory before.
- Each change from 320 to 256 left the drawing about 100 pixels out of step with the rest of the VDP. This is **a separate commit, because it hasn't
  been compared with a real console**. It makes both parts continue from the same position, but we don't know which position the real VDP continues from.
  It also changes the timing of the change from 256 to 320, which most games do when they start. To undo it, revert its merge and the commit after that,
  which updates `Tests/FrameChecksums.txt`.

**Found, and not changed**:

- The console uses a clock of 53.634165MHz for NTSC. The real one is 53.693175MHz, so games run 0.11% slow. This is for stage 7.
- [ ] Test on a real console what happens to the line when the width changes, and which position the VDP continues from.

### Step 3: the debugger in that core

This is an option, which is off by default. The SDL3 application stays the main debugger, because it has windows for choosing files, sharp text, and
its own keys.

- [x] `OpenGLRenderer` draws with OpenGL, which the core asks for with `RETRO_ENVIRONMENT_SET_HW_RENDER`. It uses ImGui's own OpenGL code. The
      frontend gives the address of each function, so the core isn't linked with OpenGL. The frontend can replace the context at any time, such as
      when it changes to full screen, and all of the textures are then created again.
- [x] `CoreDebugger` shows the windows and implements `IDebuggerPlatform`. `FileWindow` chooses files, in a fixed folder or with a full path.
- [x] `EmulatorHost` has `runInFrames`. "Running" then only means that `retro_run` should run the next frame. Breakpoints and steps which take
      longer than a frame continue in the next one, and the windows are still drawn while the console is stopped. Neither the system nor the
      devices changed.
- [x] The menu and Readme.md explain that RetroArch's Game Focus is needed for the keys.
- [x] The option for the debugger is only read when a game is loaded, because RetroArch has to create the context then.
- [x] The picture is always the same size as the window, and the text follows the scale of the system. Libretro gives neither. The size comes from
      EGL or GLX, and the scale from Wayland or X11. Other systems use 1280x720 and a scale of 1, unless the user changes the options.
- [x] The debugger draws its own mouse cursor, unless an option hides it. Libretro doesn't say when the frontend hides the normal one. Working it
      out from the size of the window and the keys which arrive was fragile, so the core doesn't guess. In a window without Game Focus, both
      cursors are visible by default.
- [ ] Windows keep their size in pixels when the scale changes, so a layout from another scale can look cramped. The application does this too.
- [ ] With several monitors which have different scales, a window which doesn't cover one uses the scale of the first.
- [ ] Use it in RetroArch with a real game, mouse and screen, and with a frontend or computer which doesn't have OpenGL.

**Checked:** `exodus-libretro-debugger-test` uses the windows with a mouse and keyboard, and OpenGL without a window. It steps, uses breakpoints,
changes memory, saves a file, and replaces the context with and without a warning. `exodus-debugger-test --frames` runs every check of the
application's debugger one frame at a time. Both passed 15 times in a row, and with the address sanitizer and ImGui's own checks. RetroArch 1.22.2, in a
hidden session, showed the windows, stepped, and changed to full screen and back. In a hidden Hyprland session with a scale of 1.33, using Wayland and
X11, it filled the window in a window, with Game Focus, and in both RetroArch's and Hyprland's full screen. With the option off, the pictures are the same as before, and the
core doesn't ask for OpenGL. Three open windows add 0.8ms to each frame, compared with 18ms for the prototype, which didn't use the graphics card.

## Stage 6: save states in memory

States were XML in a ZIP file, and the libretro core used the same. For Sonic 3, each took 12ms to save and 13ms to load, and a few pixels could
move after loading.

- [x] **Save the missing time.** Each device runs slightly past the end of a timeslice, and that wasn't saved, so loading moved the processors
      and the VDP apart. Older states still load, as inexactly as before.
- [x] **Add a binary format**, as another `StorageMode` of the storage tree. `System` can save and load it in memory, and only the libretro core uses
      it. It has the same names and values as the XML. It takes 4 to 5ms to save and 3ms to load. The core still loads its older states.
- [x] **Don't release the lines when loading a complete state.** That sent devices changes which never happened, and caused the messages "Failed
      to find matching line state change in RevokeSetLineState". They weren't about precision, as this plan used to say.
- [x] **Fix the timing of `MOVEM`**, which stopped some states from being exact after the core restarted. Its tables depend on the number of
      registers but were `static`, so every `MOVEM` took as long as the first one. The times are in table 8-10 of the M68000 User's Manual, and
      `DebuggerTest` checks some of them. This changes the timing of games on every platform.

Run-ahead would need two frames in the time of one, so it has to wait for stage 7.

**Done when:** each test ROM gives the same 60 frames after loading a state as it did the first time, including in a new process.

## Stage 7: speed, memory and accuracy

- [x] Profile direct color DMA, without changing anything. Running one frame at a time, as both front ends do now, it gets about 75 fps. The
      30 fps above was from running freely, which still gives about 38 fps. Times for one frame, on battery power:

      | | Threads start | Processors run | Wait for drawing | Total |
      | --- | --- | --- | --- | --- |
      | `1-baseline.bin` | 0.2ms | 2.3ms | 4.4ms | 7.2ms |
      | `4-direct-color-dma.bin` | 0.2ms | 8.6ms | 4.6ms | 13.6ms |
      | Sonic 3 | 0.2ms | 4.7ms | 4.6ms | 9.9ms |

      - **Drawing never overlaps with the processors.** A frame is one timeslice, and the VDP's render thread only gets its work when the
        timeslice ends. This costs every game about 4.5ms.
      - **DMA is slow for each word.** `S315_5313::AdvanceProcessorState` takes 44% of the DMA thread. For every word, it works out the
        distance to each event (vblank, hblank, interrupts) again, although they rarely change.
      - **Two threads compete for the palette.** When drawing overlaps with DMA, each write to CRAM takes a lock and allocates a list entry in
        `RandomTimeAccessBuffer`, and the render thread locks and frees it. DMA then takes 25ms instead of 9ms. That's why running freely
        is slower. A spinning lock and a faster allocator bring it to about 16ms.
      - The debugger adds 0.1ms in a window and 1.6ms in full screen at 2256x1504, before opening any windows. Rewind adds 3ms.
- [x] Use link-time optimization for the Linux build. It makes frames 5 to 10% faster, with the same pictures and sound.
- [x] Simplify how `AdvanceProcessorState` finds the next event. A step never goes past the end of a line, so it only considers vint on the line
      where it occurs, and nothing has to be remembered between steps. Direct color DMA is about 5% faster, and every step is the same.
- [x] **Fix a deadlock in the shared execution thread.** When the Z80 waits for the 68000, the 68000 is moved to a second thread and asked to
      rejoin later. If that request was still pending when a timeslice started, both threads waited for each other. Titan Overdrive 2 froze in
      about half of the runs. All platforms have the same code.
- [ ] Overlap the drawing with the processors, by splitting a frame into several timeslices without stopping the threads. In a quick test with
      1ms timeslices, Sonic 3 went from 103 to 160 fps, but it needs care:
      - Palette changes moved by a few pixels in some pictures, because the processors take turns differently. Find out which is right.
      - Direct color DMA drops to 40 fps until the competition for the palette is fixed.
      - Sonic 3 once reached the "invalid rollback timeslice" error in `ExecuteSystemStepInternal`. Find the cause first.
      - It changes `System` and the timed buffers, so discuss the design with the owner first.
- [x] **Direct color DMA isn't steady.** The picture moved up to 8 pixels sideways between frames, because the 68000 made all the bus accesses
      of an instruction at the time it started. It's steady now that each access has its own time.
- [x] **Delay the 68000 when memory is refreshed.** The bus arbiter has a timer for the cartridge and one for work RAM, and delays the 68000
      with its DTACK line. The rules match four recordings from a real console. The 68000 is 2.1% slower in Sonic 3, and
      measurements on a console were 1.5 to 3.7%. Still unknown: how work RAM refresh
      behaves during DMA, and how all of this is on other models of the console.
      The emulator is about 5% slower. This changes the timing of every game on all platforms.
- [x] **Fix three errors in the timing of the 68000.** The delays were lost when it read extension words and exception vectors. `TST` didn't
      count the time to read its operand. Acknowledging an interrupt takes 9 to 18 clocks, because it waits for the E clock, instead of 4. A
      line interrupt on the last line now leaves about 62 clocks before the frame interrupt, instead of 70. Suspect this first if the bottom of
      a game's picture is wrong.
- [x] **Limit the speed after every frame.** The system only waited after every second frame, so a 60Hz screen often showed 30 different
      pictures per second. It uses about 9% more processor time, because `PerformanceTimer` never sleeps if less than 15ms remain.
- [x] **Give each bus access of the 68000 its own time.** This needed a real prefetch queue of two words, so the extra word after a taken
      branch is gone as well. 99.2% of the accesses in the SingleStepTests data are at exactly the same time. The rest are in `CHK`, `DIVS`
      and `DIVU`.
- [x] **Sample the interrupt level before the end of an instruction.** A test ROM for this now gives the result of a real console.
- [x] **Fix the times of Z80 instructions.** The ones with a `CB` or `ED` prefix were 4 clocks too short, `DAA` took no time, and `RES` was wrong.
      All documented instructions except `IN` and `OUT` now have the length in the SingleStepTests data.
- [x] **Release the Z80 bus at the end of a machine cycle** instead of an instruction. The music player of Titan Overdrive 2 relies on this. Its
      scenes now appear within 3 frames of BlastEm, and were up to 159 frames early. The emulator is about 3% slower.
- [x] **Stray dots in the picture at the water line in Sonic 3.** Its handler (`HInt3` in the public disassembly) writes three colors per line. At
      the end of a line, the VDP accepts them at pixels 307 and 309, then twice where they're hidden, then at pixel 5 of the next line, then
      at pixel 21, counting from the left border. One column in the left border is therefore correct. Dots at 307 and 309 mean that the
      writes are too early, and dots at 21 mean that they're too late. In a state saved at the first water of Angel Island, each frame has:

      | Version | Dots at 307 and 309 | Dots at 21 |
      | --- | --- | --- |
      | Before the refresh delays | 4.4 | |
      | With the refresh delays | 19.4 | |
      | With the three timing fixes | 12.5 | |
      | With the bus access times and the interrupt sampling | 0.5 | 1.0 |
      | With the Z80 bus release | 3.1 | 0 |
      | With the corrected cartridge refresh | 0 | 0 |

      The last cause was the refresh of the cartridge. It's requested every 128 clocks, and performed with the next access to any address. That
      access is delayed by 2 clocks if it's to the cartridge. Without an access, the refresh waits for up to 16 clocks. We used 4, which was a guess.
      The rule comes from the circuit of the bus arbiter, as traced for Nuked MD. Three more recordings from the same page confirm it, up to 13 clocks.
- [x] **Drop a cartridge refresh which is requested during a DMA.** This comes from the traced circuit, and a simulation of it with Nuked MD. No
      recording from a console shows it. It affects the first access after a DMA by 2 clocks at most.
- [ ] In the same simulation, work RAM is refreshed after 131 clocks without an access and takes 5, instead of our 133 and 3. We don't know why yet,
      and the one recording which could show it fits both.
- [ ] Loading a save state reads `LastTimesliceLength` as a `bool` instead of a time, in `MDBusArbiter.cpp` and `A10000.cpp`.
- [x] **Write the exception stack frame in the right order.** The lower half of the PC is written before the interrupt is acknowledged, as shown
      in figure 5-11 of Motorola's manual.
- [x] **Rare stray dots in Sonic 3.** About 1% of the palette changes at the water line still have a dot at the right while playing. The table
      above was measured while the game was paused, where it's 1.8% of the frames since the change to the stack frame. We don't plan to remove
      them, because Nuked MD draws them as well. In a test ROM which makes them likely, 53% of its palette changes have one. We had 66%, and 58%
      with the change to the stack frame. Our interrupt handlers still start about 1 clock earlier. A recording of Sonic 3 from a console would
      settle it.
- [ ] Correct the instruction times which differ from both Motorola's manual and Nuked MD: `EOR` to memory (4 clocks too short), `CHK` (6 too
      short), `TRAP` (4 too long), a divide by zero (140 too long) and `MOVE from SR`. `Scc`, `MOVE from SR` and `MOVEM` from memory are missing
      a read.
- [ ] `DIVU` and `DIVS` always take 140 and 168 clocks. The manual gives 140 and 158 as the maximum. Nuked MD takes 118 to 136 and 132 to 156 in
      our tests, and 10 and 16 if the result doesn't fit. Find a good source first.
- [ ] The libretro test failed once in about 80 runs, for an unknown reason. Keep its output if it happens again.
- [ ] The Z80 doesn't implement `IN`, `OUT` and several undocumented instructions. Delays from the memory are counted in the last machine cycle of
      an instruction, which is wrong for ones like `LDI`. While it's halted, it responds after 1 clock instead of 4.
- [ ] A Z80 write to the 68000 bus during a DMA can still cause a rollback. Titan Overdrive 2 had 20 to 40 with only the new instruction times, and
      none with all of the Z80 changes.
- [ ] `Scc` and `MOVE from SR` don't read their target before they write to it, and `MOVEM` from memory doesn't read one word too many. Only the
      time is added.
- [ ] Some instructions take the wrong total time, compared with the SingleStepTests data: `EOR` to memory, `TRAP`, `MOVE from SR`, `CHK`, `DIVS`,
      `DIVU`, and sometimes `BCHG`, `BCLR` and `BSET`. Some shifts and rotates, `CHK`, `DIVS`, `DIVU` and `MOVE from SR` also give different results.
      That data was generated by an emulator, so check the differences against the manual.
- [ ] Loading a state leaks about 460 bytes. `MarshalSupport` doesn't destroy the values of a `std::map` after moving them, in
      `System::LoadModuleRelationshipsNode`. It only matters for Rewind, where it's about 28KB per second while rewinding.
- [ ] Memory: the VDP keeps detailed information about every pixel in three buffers of 512x512, for the debugger. Allow this to be turned off.
- [ ] ROMs over 4MB need bank switching, which isn't supported. Titan Overdrive 2 is 8MB, and ran from start to finish with a quick test version
      of the Super Street Fighter 2 mapper: a 4MB window, and bank registers at `0xA130F3` to `0xA130FF`.
- [x] **Fix the causes of most rollbacks.** Titan Overdrive 2 had hundreds in each run, and now has 2 or 3. The Z80 executed one instruction too
      early after the 68000 rejoined its thread, and it asked for the bus slightly too early after a DMA.
- [x] **Fix the hang with the "invalid rollback timeslice" error.** If the Z80 reached the end of a timeslice while the 68000 was rejoining its
      thread, the timeslice ended before the 68000 had finished it. The 68000 then started the next one at a negative time.
- [x] **Fix the last rollbacks.** The system could overwrite the progress of the VDP with the end of the timeslice while a DMA was running, so the
      68000 didn't wait for the DMA. The VDP now reports its own progress. Titan Overdrive 2 runs without any rollbacks.
- [ ] Titan Overdrive 2 is now almost the same each time it runs. The picture of frame 15,860 differs in some runs, and one run in ten drifted from
      about frame 15,780. Rollbacks aren't the cause.
- [ ] Some scenes of Titan Overdrive 2 are wrong, such as the arcade, the plasma twisters and the logo. They use undocumented features of the VDP.
      The author of jgenesis describes what each one needs: https://jsgroth.dev/blog/posts/titan-overdrive-2-part-1/ and part 2.
- [ ] The VDP never stops at the trigger point of the external interrupt, because `updatePointEXIntActive` in `AdvanceProcessorState` is never set.
      It's used by light guns. The original version does the same.
- [ ] Find out how many games work. In 2015, the author said that many stopped at a black screen.

**Done when:** all five test ROMs run at full speed, and known problems are listed in the readme.

## Stage 8: macOS and Windows

Both keep their current versions until the SDL3 one can replace them. Then `Platform/MacOS/Win32Compat` can be removed. Each needs
testing on a real machine, so agree the timing with the owner first.

## Rules

- Keep commits small and separate, as on `macos-port`. Fixes which help every platform go in their own branches from
  `master`, so they can become pull requests. Merge those here instead of copying the commits.
- Files from the original project use CRLF line endings. Keep them. New files in `Platform` use LF.
- Exodus is under the MIT licence. BlastEm is GPL, and Genesis Plus GX and PicoDrive are non-commercial. Compare results with them, but
  **don't copy their code**, including their libretro code.
- Don't commit commercial ROMs, Sega's boot ROM, or ROMs without a licence.
- Don't push, open pull requests, or contact other projects without asking the owner.

## Questions for the owner

- Should the general fixes be offered to the original project?

## Handover

- **Last worked on:** stage 6, which is complete.
- **Next:** play and debug real games in RetroArch, and debug a project with the real window. Then stage 7.
- **Not checked:** that Windows and macOS still build. Stages 1 to 6 changed shared code, so build both before merging. On Linux, the shared
  and user interface source passes a syntax check against the macOS headers, apart from five files which failed before too. Nothing has
  been compiled with Visual Studio.
- Plugins need rebuilding, because `ISystemDeviceInterface`, `ISystemExtensionInterface`, `ISystemGUIInterface` and `IS315_5313` have new functions, and `Processor` has new members.
