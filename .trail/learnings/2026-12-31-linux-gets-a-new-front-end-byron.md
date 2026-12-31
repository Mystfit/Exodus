---
title: Linux gets a new front end on SDL3 and Dear ImGui instead of another set of Windows replacements
author: Byron
date: 2026-12-31
branch: linux-support
cost: { minutes: 30, tokens: 542549 }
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
## Tried and ruled out
- Libretro as the only front end: it has no way to show the debugger.
- Qt: a much larger dependency, and every view would still need rewriting.
- Wine: it runs the Windows version, so there still wouldn't be a Linux one.
## Watch out
- `YM2612` and `SN76489` open their audio stream in the constructor, before the system interface is set. The host's output has to be connected in `BuildDevice`.
- `iswprint` in `Support Libraries/HierarchicalStorage/HierarchicalStorageTree.cpp` only accepts ASCII in the default locale, which silently breaks ROM paths containing other characters.
