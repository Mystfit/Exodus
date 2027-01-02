---
title: "The libretro core doesn't guess what the frontend is doing with the mouse cursor or Game Focus"
author: Byron
date: 2027-01-01
branch: linux-support
cost: { minutes: 888, tokens: 4404796 }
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
- The main thread of two devices which share an execution thread also accepts "the helper thread has rejoined" as an answer when a timeslice starts, because the helper handles a pending request to rejoin before anything else and never begins the timeslice.
- The VDP update points are calculated from the current line only, with nothing remembered between steps, because a step never goes past the end of a line and remembered distances could go stale.
- A change to VDP timing is checked by calculating the old and new result for each step in one run, because Titan Overdrive 2 gives different pictures, sound and states each time it runs, even with the same build.

In the code: `System/DeviceContext.cpp` (`ExecuteWorkerThreadStepMultipleDeviceSharedDependencies`, `ExecuteWorkerThreadStepSharedExecutionThreadSpinoff`), `Devices/315-5313/S315-5313_General.cpp` (`AdvanceProcessorState`).
- After waiting for the helper thread to rejoin, the main thread checks again which processor is behind, because the request to rejoin is cleared before the other processor has caught up.
- The flags for the helper thread are atomic instead of volatile, because their order has to hold on ARM processors as well.
- The bus arbiter remembers when the 68000 took its bus back, because an access by the 68000 itself can apply that change before the waiting Z80 sees it.

In the code: `System/DeviceContext.cpp` (`ExecuteWorkerThreadStepMultipleDeviceSharedDependencies`), `System/DeviceContext.h`, `Devices/MD1600IO/MDBusArbiter.cpp` (`ReadZ80ToM68000`, `WriteZ80ToM68000`, `ApplyLineStateChange`).
- The main thread checks that both processors reached the end of the timeslice after it waited for the helper thread, because the helper thread can hand its processor back unfinished.
- A device which uses transient execution, such as the VDP, reports its own progress, because it can still be working when `ExecuteTimeslice` returns. If the system set the progress instead, the 68000 wouldn't wait for a DMA.

In the code: `System/DeviceContext.cpp` (`SharedExecutionThreadDevicesReachedEndOfTimeslice`, `ExecuteWorkerThreadTimeslice`), `Devices/315-5313/S315-5313_General.cpp` (`ExecuteTimeslice`).
- The bus arbiter owns the refresh timers and delays the 68000 with a DTACK line, because that's where the real console does it and the author's notes ask for line-based waits. The generic 68000 knows nothing about refresh.
- Accesses are only spaced 4 clocks apart within one instruction, because the 68000 reports the same start time for all of them. At the next instruction, the timer uses the reported time again.
- The refresh rules come from a logic analyzer recording of a real console, because BlastEm's "2 cycles in every 128" only covers the cartridge.

In the code: `Devices/MD1600IO/MDRefreshTimer.inl` (`GetAccessDelay`), `Devices/MD1600IO/MDBusArbiter.cpp` (`CalculateCELineStateMemory`), `Devices/M68000/M68000.cpp` (`PerformReadBusCycle`), and the DTACK, FC and VCLK mappings in `Data/Modules/Sega Mega Drive 1600.xml`.
- Judge palette timing by where the dots land, not by how many there are. The game writes three colours per line and the VDP has only two hidden moments to accept them at the end of a line, so the third always lands in the left border.
- Keep the memory refresh delays and the three 68000 timing fixes, although this scene had fewer dots without them. They follow measurements from a real console and the 68000 manual, and the old timing only looked better because its errors partly cancelled out.
- Wait for real time after every timeslice, because one timeslice is one video frame (16.7ms). Waiting after 20ms meant two frames at once, which looked like 30 frames per second at the correct speed.

In the code: `S315_5313::GetPixelClockTicksUntilNextAccessSlot` in `Devices/315-5313/S315-5313_Timing.cpp` has the slots. In H40, 0x140 and 0x142 appear at pixels 307 and 309 of the picture with borders, 0x1CE and 0x002 are hidden, and 0x012 is pixel 5. The speed limit is in `System::ExecuteThread` in `System/System.cpp`.
- Look for the cause of palette dots by logging the handler's steps and sweeping its own delay in a private copy of the ROM, because this separates jitter from a constant offset without changing the emulator. The handler's original delay should be the clean one.
- Dots at the left edge mean the writes are late, and only happen when the Z80 bus poll needs a second try. Dots at the right edge mean they're early, and grow towards the last lines because the loop runs slightly too fast.

In the code: `Devices/Z80/Z80.cpp` (`ApplyLineStateChange` grants BUSREQ at the end of an instruction), `Devices/MD1600IO/MDRefreshTimer.inl` (`GetCartridgeDelayInClockCycles`, the `BusCycleLength` limit).
- Each Z80 instruction lists its machine cycles instead of a total time, because the bus is released at the end of a machine cycle and the total can't tell where that is.
- The Z80 posts its bus grant as soon as it gets the request, if that falls in an instruction it has already run. Waiting for its next step is too late, because the 68000 may have polled by then.
- The arbiter looks up only the Z80 grant line at the exact time of a 68000 access. The other lines stay at the start of the instruction, because the VDP drives them from another thread and the result would depend on thread timing.
- A cartridge refresh is requested every 128 clocks, waits up to 16 for the next access to any address, and delays it by 2 only if it's to the cartridge. This comes from the traced circuit of the bus arbiter, and is the only rule which fits all four console recordings.
- A cartridge refresh request is dropped while the VDP controls the bus, because the traced circuit and a simulation of it both do this. No console recording covers it.
- The end of a DMA is taken from the bus grant of the 68000, because it's set by the thread of the 68000 before its next access. The VDP releases its request from another thread, so the order could differ between runs.
- The rare stray dots at the waterline in Sonic 3 stay, because a simulation of the real chips draws them nearly as often in a test ROM. Removing them would take us further from the hardware.
- The lower half of the PC is written before the interrupt acknowledge cycle, because Motorola's manual shows it in figure 5-11. This brings the handler start closer to the simulation, even though it doesn't remove any dots.

## Tried and ruled out
- Comparing held keys with key events to find out if Game Focus is on. RetroArch always sends the event for releasing a key, so the first version stayed on after Game Focus was turned off. A second version worked with Scroll Lock, but not with another key or with "Auto Enable Game Focus".
- Treating a window the size of a monitor in its first 60 frames as the frontend's full screen. A window manager can do the same.
- Showing if shortcuts are active in the menu, because it needs the same guess.
- Blaming lost precision when times are written as text for the "matching line state change" messages. Saving exact binary values gave the same messages.
- Saving the transient execution and device dependency flags. Restoring them made no difference, in the same process or a new one.
- Blaming the backup copies which devices use for a rollback, because they differ after loading. They're replaced by the commit at the start of every run, so they don't matter.
- Our MOVEM timing fix and our VDP screen width fix as the cause of the water dots: undoing either one leaves the same diagonal.
- Adding BlastEm's approximate refresh delay (2 cycles in every 128) as the whole fix: the dots stop drifting, but stay visible in one column near the right edge, so something else is early too.
- Comparing checksums of separate runs of Titan Overdrive 2: the old build differs from itself, because rollbacks depend on the timing of the threads.
- Comparing complete saved states without excluding anything: the creation time and `Group0Vector` differ in each run.
- Blaming the VDP change for a higher number of rollbacks: with both calculations in one build, so at the same speed, the numbers were about equal.
- DMA as the cause of most rollbacks: the larger cause has nothing to do with DMA, and a ROM which uses DMA all the time has none.
- Testing only the first 5000 frames of Titan Overdrive 2: the second cause is in one scene around frame 5900.
- A rollback as the cause of the "invalid rollback timeslice" hang: it also happened in a run without any earlier rollback.
- Suspending being switched off too early as the cause of late DMA releases: a log showed that it stayed on.
- Letting every access start when the previous one ended, also between instructions: the 68000 fetches an extra word after a taken branch, so the timer ran ahead of real time, by more than 100 ms after a few frames. Pictures still looked plausible, so only printing the timer values showed it.
- Taking interrupts one instruction later, to explain the stray dots in Sonic 3: it changed almost nothing.
- Raising the water by changing the game's memory, to test the dots. Everything moves, and the background hides many of them, so it made the fixes look better than they are. Use a state saved while standing at the water.
- Blaming the debugger windows for the low frame rate. They take about 0.3ms per frame, and it was the same without them.
- Fixing only one of the two: with only the faster bus release, the dots at the right edge get worse. With only the longer refresh limit, the ones at the left edge do.
- Changing only the Z80: the dots stayed, because the arbiter ignored a grant between the start of the 68000 instruction and its bus access.
- Keeping the old instruction totals: bytes with a CB or ED prefix were 4 clocks short, so machine cycles couldn't add up.
- Limits of 4 and 6 clocks: one recording has a refresh which waited 13. A limit of 6 removed the dots in Sonic 3 as well, so a clean picture doesn't prove a rule.
- A longer limit where only cartridge accesses count: it delays accesses which weren't delayed on the console, because another access had already taken the refresh.
- Dropping the request when the VDP releases its bus request line: the 68000 could make its next access before the arbiter is told.
- Wrong instruction times as the cause: none of the instructions in the waiting loop or the handler differ from the simulation.
- Testing with the save state as it is: the game is paused in it, so the interrupted code hardly varies and no dots appeared. Unpause it and move around.

## Watch out
- RetroArch keeps F2, F3 and its other keys unless Game Focus is on, so Shift+F3 shows its FPS counter instead of running one frame. That isn't a bug in the core.
- Test loading in a new process too. In the same process everything looked exact, because the static MOVEM tables had already been filled in. They had the time of the first MOVEM that ran.
- To find something like this, compare the saved states first, then the memory of the devices, then a log of each instruction. The log showed the one instruction which took 48 cycles instead of 32.
- Sound can differ for a moment after loading, because samples are already waiting in the output. The sound chips' own state is the same.
- Don't dismiss a leak because it's in old code. A leak report for the stream writer was ignored at first, but Rewind ran it 60 times a second.
- Loading a state still leaks about 460 bytes, because moved map values aren't destroyed.

In the code: `BufferSizeIncrement` in `Support Libraries/HierarchicalStorage/HierarchicalStorageNode.h` and `HierarchicalStorageAttribute.h`; `WriteBinaryInvertedByteOrder` in `Support Libraries/Stream/Stream.inl`; `System::LoadStateFromStream` and `LoadModuleRelationshipsNode` in `System/System.cpp`; `M68000::ExecuteStep` in `Devices/M68000/M68000.cpp`.
- To make the deadlock happen almost every time, sleep for a few microseconds after the helper thread wakes from `_sharedExecuteThreadSpinoffStateChangeRequested`.
- Give each test run a time limit, because a deadlocked run never ends and blocks the runs after it.
- `SetSystemRollback` names both devices and both times, but it writes them to `std::wcout`, which shows nothing once `printf` has been used. Use `fprintf(stderr)` to see them.
- The same rollback distance each time, such as 3252ns, means a fixed cause and not the timing of the threads.
- Sonic 3 isn't always the same between two runs of the older builds either, so repeat a comparison of states before blaming a change.
- A short delay in the suspected gap shows quickly if a theory about threads is right, but it has to be in the right thread. The first attempt delayed the main thread and showed nothing.
- Frame 15860 of Titan Overdrive 2 differs between some runs, so a single different picture there doesn't point to a new change.
- Comparing pictures after loading a state isn't enough to test saved timers, because games wait for the vertical blank and hide the difference. Compare the whole machine state, and check that the test fails when the timers aren't restored.
- Counting dots by comparing neighbouring pixels misses the ones on a detailed background, such as just inside the left edge. Count them in the renderer of the VDP, where it handles a write to CRAM during a pixel.
- The libretro core doesn't read states saved by the application, because its own have a header in front.
- The console recording behind the refresh rules never leaves the bus idle, so it fits any limit from 3.5 to 6 clocks. It can't prove which one is right.
- The music player of Titan Overdrive 2 depends on exact Z80 timing, so the frame where a scene appears is a good test. BlastEm's libretro core runs in the same test program and gives the reference times. Compare times only, never copy its code.
- A test which saves during normal play never catches the Z80 in the middle of an instruction. Use a ROM which takes the bus all the time.

In the code: `CompleteStep` and `AcknowledgeBusRequestDuringLastStep` in `Devices/Z80/Z80.cpp`; `ExecuteTime` in `Devices/Z80/ExecuteTime.h`; `GetZ80BusGrantLineStateAtTime` in `Devices/MD1600IO/MDBusArbiter.cpp`.
- The recording made for refresh can't show the limit, because its code never leaves the bus idle. The ones for interrupts, Z80 arbitration and direct color DMA can.
- Nuked MD is GPL. Use it to understand the hardware, and never copy its code.

In the code: `GetCartridgeDelayInClockCycles` and `CartridgeLatestRefreshTime` in `Devices/MD1600IO/MDRefreshTimer.inl` and `MDRefreshTimer.h`.
- Nuked MD isn't a console. It and our rule come from the same circuit, so a match only shows that we read the circuit correctly.

In the code: `UpdateM68KBusOwner` in `Devices/MD1600IO/MDBusArbiter.cpp` and `NotifyVDPReleasedBus` in `MDRefreshTimer.inl`.
- Our logs have a read 3 clocks into its bus cycle, a write at 4 and an interrupt acknowledge at 0. Comparing them directly with AS in Nuked MD suggested a 3 clock error which doesn't exist.
- A pixel in our palette write log is the H counter minus 16.

In the code: `WriteStackFramePCLowerWord` and `CompleteStackFrame` in `Devices/M68000/M68000.cpp`.
