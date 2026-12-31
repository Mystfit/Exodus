---
title: Linux gets a new front end on SDL3 and Dear ImGui instead of another set of Windows replacements
author: Byron
date: 2026-12-31
branch: linux-support
cost: { minutes: 31, tokens: 548006 }
id: l-fbb20427
scope: repo
status: active
src: agent
touches:
  - Platform/Linux/CMakeLists.txt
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

## Tried and ruled out
- Libretro as the only front end: it has no way to show the debugger.
- Qt: a much larger dependency, and every view would still need rewriting.
- Wine: it runs the Windows version, so there still wouldn't be a Linux one.
- Measuring gaps with `SDL_AUDIO_DRIVER=disk`: it gave odd wave periods and a pitch of about 438 Hz for a 440 Hz tone, even for a plain program without the emulator. The core's own output was exact. Replacing the device with a thread that reads 1024 frames on an exact schedule showed the real problems, and let the card run fast or slow on purpose.

## Watch out
- `YM2612` and `SN76489` open their audio stream in the constructor, before the system interface is set. The host's output has to be connected in `BuildDevice`.
- `iswprint` in `Support Libraries/HierarchicalStorage/HierarchicalStorageTree.cpp` only accepts ASCII in the default locale, which silently breaks ROM paths containing other characters.
- Backup RAM is only written when a ROM is unloaded, so programs must call `EmulatorHost::Shutdown` before they exit.
