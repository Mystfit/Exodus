---
title: "The libretro core doesn't guess what the frontend is doing with the mouse cursor or Game Focus"
author: Byron
date: 2027-01-01
branch: linux-support
cost: { minutes: 189, tokens: 864742 }
id: l-0a9b4530
scope: repo
status: active
src: agent
touches:
  - Platform/Libretro/CoreDebugger.cpp
  - Platform/Libretro/Core.cpp
  - Platform/Libretro/FrontendWindow.cpp
  - System/DeviceContext.h
  - System/DeviceContext.inl
  - System/System.cpp
  - Devices/M68000/MOVEM.h
  - Platform/Libretro/CoreDebugger.h
  - Platform/Libretro/FrontendWindow.h
  - Support Libraries/HierarchicalStorage/HierarchicalStorageAttribute.cpp
---

## Decided
- The debugger in the libretro core always draws its own mouse cursor, and an option hides it. The user rejected working out the frontend's state from indirect signs, because it's fragile and can't be relied on. This replaces the earlier decision to draw a cursor only when the frontend hides the normal one.
- Shown is the default because two cursors are only untidy, but without one the mouse can't be used. Both are visible in a window without Game Focus.
- The System menu always has the same text about shortcuts needing Game Focus, because libretro has no way to ask if it's on.
- The size of the window and the scale of the system are still read from EGL, GLX, Wayland and X11, because those are real values and the options can replace them.

In the code: `exodus_debugger_cursor` in `Platform/Libretro/Core.cpp`, `CoreDebugger::UpdateSize` in `Platform/Libretro/CoreDebugger.cpp`, `Platform/Libretro/FrontendWindow.cpp`.
- Save how far each device ran past the end of its timeslice, because without it every device lost a different amount of time after loading and pictures changed. Nothing else about the devices had to be added.
- Keep the application's save files as they are and use a binary format only for states in memory, because XML in a ZIP was too slow for rewind but it's what Exodus on Windows reads. The binary format keeps the names of values, so it doesn't depend on the version of a device more than XML does.
- Only release and assert lines when loading a partial state. A complete state already has both ends of each line, and releasing them sent changes which never happened.
- Fix the MOVEM timing in its own branch, because the owner agreed after seeing Motorola's table, and it changes the timing of games on every platform.

In the code: `RestoreRemainingTime` in `System/DeviceContext.inl`, `RestoreStateTree` in `System/System.cpp`, `StorageMode::Binary` in `Support Libraries/HierarchicalStorage/HierarchicalStorageTree.cpp`, `GetExecuteTime` in `Devices/M68000/MOVEM.h`.
- Reserve little memory for each entry in a storage tree, because Rewind saves a state in every frame and there are only about 3ms to spare. The 1KB reserved for every value made saving slower after each rewind, and it never recovered.
- Only log failures when loading a state from memory, because Rewind loads one per frame and would push everything else out of the event log.
- Leave the stray dots at the water line in Sonic 3 alone for now. They're in the original Windows version too, and fixing them changes CPU timing for every game, so the design needs to be discussed first.

## Tried and ruled out
- Comparing held keys with key events to find out if Game Focus is on. RetroArch always sends the event for releasing a key, so the first version stayed on after Game Focus was turned off. A second version worked with Scroll Lock, but not with another key or with "Auto Enable Game Focus".
- Treating a window the size of a monitor in its first 60 frames as the frontend's full screen. A window manager can do the same.
- Showing if shortcuts are active in the menu, because it needs the same guess.
- Blaming lost precision when times are written as text for the "matching line state change" messages. Saving exact binary values gave the same messages.
- Saving the transient execution and device dependency flags. Restoring them made no difference, in the same process or a new one.
- Blaming the backup copies which devices use for a rollback, because they differ after loading. They're replaced by the commit at the start of every run, so they don't matter.
- Our MOVEM timing fix and our VDP screen width fix as the cause of the water dots: undoing either one leaves the same diagonal.
- Adding BlastEm's approximate refresh delay (2 cycles in every 128) as the whole fix: the dots stop drifting, but stay visible in one column near the right edge, so something else is early too.

## Watch out
- RetroArch keeps F2, F3 and its other keys unless Game Focus is on, so Shift+F3 shows its FPS counter instead of running one frame. That isn't a bug in the core.
- Test loading in a new process too. In the same process everything looked exact, because the static MOVEM tables had already been filled in. They had the time of the first MOVEM that ran.
- To find something like this, compare the saved states first, then the memory of the devices, then a log of each instruction. The log showed the one instruction which took 48 cycles instead of 32.
- Sound can differ for a moment after loading, because samples are already waiting in the output. The sound chips' own state is the same.
- Don't dismiss a leak because it's in old code. A leak report for the stream writer was ignored at first, but Rewind ran it 60 times a second.
- Loading a state still leaks about 460 bytes, because moved map values aren't destroyed.

In the code: `BufferSizeIncrement` in `Support Libraries/HierarchicalStorage/HierarchicalStorageNode.h` and `HierarchicalStorageAttribute.h`; `WriteBinaryInvertedByteOrder` in `Support Libraries/Stream/Stream.inl`; `System::LoadStateFromStream` and `LoadModuleRelationshipsNode` in `System/System.cpp`; `M68000::ExecuteStep` in `Devices/M68000/M68000.cpp`.
