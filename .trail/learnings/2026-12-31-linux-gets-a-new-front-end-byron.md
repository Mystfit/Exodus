---
title: Linux gets a new front end on SDL3 and Dear ImGui instead of another set of Windows replacements
author: Byron
date: 2026-12-31
branch: linux-support
cost: { minutes: 309, tokens: 2773206 }
id: l-fbb20427
scope: repo
status: active
src: agent
touches:
  - Platform/Linux/CMakeLists.txt
  - System/DeviceContext.cpp
  - System/System.cpp
  - System/ExecutionManager.inl
  - ExodusSDK/Processor/Processor.cpp
  - ExodusSDK/DeviceInterface/Data.inl
  - Platform/Common/EmulatorHost.cpp
  - Platform/Linux/Tests/FrameTest.cpp
  - Platform/Linux/Plan.md
  - Platform/Linux/Readme.md
---

## Decided
- Build one cross-platform front end with SDL3 and Dear ImGui, because the Win32 layer written for macOS was large and Linux would need its own version of all of it. ImGui draws debugger windows inside one main window, which matters because Wayland doesn't let programs place separate windows.
- Keep the current Windows and macOS versions until the new one can replace them, so nothing regresses meanwhile.
- The host supplies the audio output, because only the host knows if it should drop audio (real time) or keep every sample (libretro, tests).
- In the code: `EXODUS_NO_WIN32` is the one switch, set in `Platform/Linux/CMakeLists.txt`. Audio goes through `Support Libraries/AudioStream/IAudioOutput.h`, and files through `Support Libraries/Stream/FileHandle.h`.
- Follow the sound card's clock by changing the playback speed by up to 0.5%, and use the full change once the queue is a quarter away from its target. With a gentler response, a card running 0.2% fast emptied the queue after about 25 seconds, because the console makes audio in 20ms bursts and those used up what was left.
- Treat a nearly empty queue as an underrun, instead of an empty one. SDL keeps a few samples for resampling once the speed isn't exactly 1, so the queue never reaches zero, and every burst clicked without being noticed.
- Keep everything that doesn't need SDL in a separate host class, because the libretro core needs the same loading, input and backup RAM code.
- In the code: `AudioOutput::PlaySamples` in `Platform/SDL/AudioOutput.cpp`, and `Platform/Common/EmulatorHost.cpp`.
- Fix these in the shared core instead of working around them in the Linux host, because pausing, saving and stepping on Windows and macOS run the same code.
- A worker thread checks both "is there a new timeslice" and "should I stop" every time before it waits, because a stop request sent while it had released its lock was missed, and stopping hung about once in 10,000 times.
- Keep the thread counters in the execution manager, not on the stack of the function which starts a timeslice, because workers read them after saying they've finished.
- The host remembers which processor stopped the system when it first notices, because the breakpoint may be deleted before the next step, and then the step ran several instructions.
- In the code: `DeviceContext::ExecuteWorkerThread...`, `ExecutionManager::ExecuteTimeslice`, `EmulatorHost::IsRunning` and `EmulatorHost::LeaveBreakpoints`.
- A frame ends at vsync, because the VDP already ends a timeslice there. The core only knows about timeslices, and the host knows what a frame is, so the core stays generic, as the project's design philosophy asks.
- Running by frame uses the same timeslice limit as running freely, because where a timeslice ends can change what the devices do. A longer limit, to fit a PAL frame into one timeslice, changed one to three pictures of each test ROM.
- In the code: `EmulatorHost::RunFrame` in `Platform/Common/EmulatorHost.cpp`, `System::ExecuteSystemTimeslice` and `MaximumTimeslice` in `System/System.cpp`, and `Platform/Linux/Tests/FrameTest.cpp`.
- Every menu, window and setting of the Windows version has an equivalent on Linux before libretro starts, because the owner wants the debugger for Mega Drive development. The owner asked for this order.
- Module management and choosing a startup system are left out, because only one console and two controllers ship, so there is nothing to choose between.
- Breakpoints are kept for each ROM, although Windows only keeps them in debugger states, because losing them at every restart hurts daily debugging.
- The boot ROM stays off until the user chooses a file, because the console otherwise runs empty memory and shows nothing.

In the code: `Platform/Common/EmulatorHost.cpp` (`SaveBreakpoints`, `ApplyBootROMMode`), `Platform/SDL/Main.cpp`, `Platform/SDL/StateSlots.cpp`, and the comparison table in `Platform/Linux/Plan.md`.
- The debugger windows don't use SDL, because a libretro core can show the same windows and the user wants debugging wherever Exodus runs. The SDL application stays the main debugger, because libretro has no windows for choosing files, no clipboard, and scales the text.
- The libretro core must hardly change the emulator's core, because the Exodus design philosophy says devices shouldn't know what uses them. The owner wants to discuss any larger change first.
- One library is made by renaming clashing names in the build and not with namespaces, because those would touch up to 170 files while the fix branches still wait for review.

In the code: `Platform/Debugger/IDebuggerPlatform.h`, `Platform/SDL/DebuggerPlatform.cpp`, `Platform/Common/Picture.cpp`, stage 5 of `Platform/Linux/Plan.md`.
- The core loads states from memory through the host, and only saving needed a new function in the system, because the owner wants the emulator's core to stay the same unless a change is discussed first.
- The console is turned on by loading a state with nothing in it, because the system otherwise replaces all memory when it first runs, which wiped the backup RAM a frontend had just loaded.
- The two sound chips are resampled separately, each following its own rate, because they round the size of each group of samples down by different amounts and would drift apart over a long game.
- The core promises only basic save states, because a few pixels are in different places after loading one, so rewind and netplay would go wrong.

In the code: `Platform/Libretro/Core.cpp`, `Platform/Libretro/AudioMixer.cpp`, `EmulatorHost::TurnOn` in `Platform/Common/EmulatorHost.cpp`, `System::SaveStateToStream` in `System/System.cpp`.
- Keep the fix for the drawing drifting out of step after a width change in its own commit and merge, because we don't know that the real console doesn't behave differently. The user asked for this. It can then be reverted without losing the fixes for memory errors.
- Move both halves of the VDP to the horizontal blanking point of the new width, because the old position doesn't exist in the narrower mode and each half handled that differently.

In the code: `_hcounter` in `AdvanceProcessorState` (`Devices/315-5313/S315-5313_General.cpp`), `_renderDigitalHCounterPos` in `AdvanceRenderProcess` (`Devices/315-5313/S315-5313_Rendering.cpp`) and `hcounterCurrent` in `AdvanceHVCounterSession` (`Devices/315-5313/S315-5313_Timing.cpp`) must change together. Reverting it also needs the old `Platform/Linux/Tests/FrameChecksums.txt`.
- The host has a mode where "running" is only a flag, and the frontend's call for each frame does the work. A core mustn't emulate between those calls, but the debugger windows expect Run and Stop to work as they do in the application. This kept every window unchanged, and needed nothing in the system or devices.
- OpenGL functions come from the frontend instead of being linked. RetroArch already loads SDL2 and its own OpenGL, and a second copy in the core called the wrong functions or closed a shared library when it was unloaded.
- The debugger option is only read when a game is loaded, because the frontend creates its OpenGL context then. RetroArch's "Restart" only presses reset.
- The game loses its controller buttons only while a key is held and a debugger window wants it. Blocking them whenever a window had the focus also stopped a gamepad from working.

In the code: `Configuration::runInFrames` in `Platform/Common/EmulatorHost.h`, `Platform/Libretro/OpenGLRenderer.cpp`, `CoreDebugger::UsesKeyboard` in `Platform/Libretro/CoreDebugger.cpp`, `Game::Run` in `Platform/Libretro/Core.cpp`.
- The picture is the size of the window instead of a fixed resolution. The user saw the debugger leave part of a 3:2 screen empty, and text which ignored the scale of the system. Libretro gives neither, so the size comes from the surface of the OpenGL context, and the scale from a short Wayland or X11 request.
- The core draws its own cursor only when the frontend hides the normal one, as the user saw two. Libretro doesn't say when that is. A key which the frontend normally keeps, but now sends, shows that Game Focus is on.

In the code: `Platform/Libretro/FrontendWindow.cpp`, `Platform/Libretro/Monitors.cpp`, `Platform/Libretro/GameFocus.cpp`, `CoreDebugger::UpdateCursor`.

## Tried and ruled out
- Libretro as the only front end: it has no way to show the debugger.
- Qt: a much larger dependency, and every view would still need rewriting.
- Wine: it runs the Windows version, so there still wouldn't be a Linux one.
- Measuring gaps with `SDL_AUDIO_DRIVER=disk`: it gave odd wave periods and a pitch of about 438 Hz for a 440 Hz tone, even for a plain program without the emulator. The core's own output was exact. Replacing the device with a thread that reads 1024 frames on an exact schedule showed the real problems, and let the card run fast or slow on purpose.
- Trusting a sanitizer report about a wild pointer in `Z80::LoadState` and `M68000::LoadState`: the address was meaningless. `Data::Resize` shifted by -1 for the 0 bit objects made by default constructors, so clang treated everything after it as unreachable and ran on into another check. Look for an earlier "shift exponent" message before believing the crash.
- Building with only the undefined behaviour sanitizer: `-Wl,-z,defs` rejects it in the plugins. Use it together with `-fsanitize=address -shared-libsan`.
- Leaving the device threads waiting between frames. It looked twice as fast before stopping was fixed, but only 9 to 22% faster afterwards, and it needed another state in the system and a new function in every device.
- Blaming thread restarts in general for sprites which went missing after stopping. A restarted DMA thread ran at once with the length of the previous timeslice, and render threads threw away queued timeslices when told to stop.
- Copying the YM2612 envelope picture from Windows: it was never available there, because its menu item is commented out in `Extensions/YM2612Menus/DebugMenuHandler.cpp`.
- Loading XML states with the existing loader: it could never work on any system, because `System::SaveState` names the memory files after the state and `System::LoadState` in `System/System.cpp` looked for them without that name. The loader was changed, as existing files already use the longer names.
- SDL3 inside a core: RetroArch loads SDL2, which has functions with the same names, so the core called the wrong library and crashed in `retro_load_game`. Loading it with `RTLD_DEEPBIND` avoided that, but only as an experiment.
- Drawing the windows without a graphics card: three windows took 18ms a frame at 1280x720, which is longer than a frame, so the core needs OpenGL.
- Relative paths for files in memory: the system adds the folder of the module which uses them, so a ROM couldn't be found.
- Comparing whole pictures after loading a state, or the very first picture: neither is repeatable, because of the VDP and not the core. Compare RAM, or skip the first picture.
- Only checking the table bounds: it stops the memory errors, but the drawing still moves about 100 pixels further out of step with each change from 320 to 256, because the two counters still disagree.
- Drawing the windows in software: 18ms of each 16.7ms frame for three windows, compared with 0.8ms using OpenGL.
- Declaring OpenGL as a required API in `exodus_libretro.info`: the core works without it, so a frontend could refuse to play games for no reason.
- Finding EGL functions with the frontend's `get_proc_address`: with GLX it returns something for EGL names too, and calling that gave a display which didn't exist. Use the library which is already loaded, and check that it has the current context.
- The scale from `wl_output`: it's rounded up, so 1.33 becomes 2. Divide the size of the mode by the logical size from `xdg_output` instead.

## Watch out
- `YM2612` and `SN76489` open their audio stream in the constructor, before the system interface is set. The host's output has to be connected in `BuildDevice`.
- `iswprint` in `Support Libraries/HierarchicalStorage/HierarchicalStorageTree.cpp` only accepts ASCII in the default locale, which silently breaks ROM paths containing other characters.
- Backup RAM is only written when a ROM is unloaded, so programs must call `EmulatorHost::Shutdown` before they exit.
- A stop during a frame can lose sprites from the rest of that frame, so the picture isn't reliable while stepping. That's stage 4 of `Platform/Linux/Plan.md`.
- Rolling back must restore the position in the trace along with its entries. Restoring only `_traceLog` in `Processor.cpp` left empty and repeated rows after each stop.
- The VDP's registers have values but no `GenericAccessDataInfo`, so windows made from descriptions show nothing for them.
- For column scrolling, the partial column on the left uses its own scroll value from VSRAM 0x4C and 0x4E. Checking the planes window against the VDP's own record for each pixel showed that; screenshots looked right without it.
- At vsync, the last pixels of the bottom border aren't drawn yet, because the line counter increases before the end of a line. Pictures of a single color hid this in the tests.
- The TMSS setting in `Sega Mega Drive 1600.xml` reports a boot ROM option as selected at the start, but it has no effect until the option is changed, so don't trust the reported value.
- `S315_5313::GetScreenshot` must read the plane being displayed. The drawing plane is only half finished, so states got pictures which mixed two frames.
- In scripted tests, move the pointer before clicking. A click without a move first selects a row in ImGui but doesn't focus its window, which looks like a bug in the shortcut keys.
- `IDebuggerPlatform::Update` must run after `Debugger::UpdateDevices`, because the functions for chosen files look up devices, and the old pointers aren't valid after a ROM changes.
- To compare two builds of the application, set `RunWhenOpened` to 0 and use Shift+F3. Pausing a running game stops in a different place each time.
- The VDP reads past the end of its tables when the width changes from 320 to 256, or on a reset. The address sanitizer reports it for any ROM which does that, so use `halt_on_error=0` to check the rest.
- `SetOutputRenderSyncMessages(true)` makes the VDP report when its two halves disagree. Use it after any change to the counters, because the test ROMs only change width once and don't show the drift.
- Testing RetroArch with SDL's offscreen driver isn't enough once a core asks for OpenGL. It ignores that setting and can choose KMS, which tries to change the mode of the real screen. Run it in a sandbox without `/dev/dri/card*`, with only the render device, and a virtual compositor.
- While Game Focus is on, RetroArch reads relative mouse movement, so a script which sends absolute positions appears to put the pointer in a corner.
- Mesa starts more shader compiler threads each time a context is created, up to a limit. They look like a leak in the core, but aren't.
- `kwin_wayland --virtual --scale` makes a larger screen with a scale of 1. Set the scale with `kscreen-doctor` afterwards. Hyprland needs to run inside another compositor in a sandbox, and version 0.57 uses Lua settings.
