---
title: "The libretro core doesn't guess what the frontend is doing with the mouse cursor or Game Focus"
author: Byron
date: 2027-01-01
branch: linux-support
cost: { minutes: 7, tokens: 37331 }
id: l-0a9b4530
scope: repo
status: active
src: agent
touches:
  - Platform/Libretro/CoreDebugger.cpp
  - Platform/Libretro/Core.cpp
  - Platform/Libretro/FrontendWindow.cpp
---

## Decided
- The debugger in the libretro core always draws its own mouse cursor, and an option hides it. The user rejected working out the frontend's state from indirect signs, because it's fragile and can't be relied on. This replaces the earlier decision to draw a cursor only when the frontend hides the normal one.
- Shown is the default because two cursors are only untidy, but without one the mouse can't be used. Both are visible in a window without Game Focus.
- The System menu always has the same text about shortcuts needing Game Focus, because libretro has no way to ask if it's on.
- The size of the window and the scale of the system are still read from EGL, GLX, Wayland and X11, because those are real values and the options can replace them.

In the code: `exodus_debugger_cursor` in `Platform/Libretro/Core.cpp`, `CoreDebugger::UpdateSize` in `Platform/Libretro/CoreDebugger.cpp`, `Platform/Libretro/FrontendWindow.cpp`.

## Tried and ruled out
- Comparing held keys with key events to find out if Game Focus is on. RetroArch always sends the event for releasing a key, so the first version stayed on after Game Focus was turned off. A second version worked with Scroll Lock, but not with another key or with "Auto Enable Game Focus".
- Treating a window the size of a monitor in its first 60 frames as the frontend's full screen. A window manager can do the same.
- Showing if shortcuts are active in the menu, because it needs the same guess.

## Watch out
- RetroArch keeps F2, F3 and its other keys unless Game Focus is on, so Shift+F3 shows its FPS counter instead of running one frame. That isn't a bug in the core.
