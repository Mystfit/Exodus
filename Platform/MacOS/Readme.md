# Exodus on macOS

## Building

You need Xcode (or its command line tools), and these packages from [Homebrew](https://brew.sh):

```bash
brew install cmake ninja jpeg-turbo libpng libtiff
```

Expat and zlib are included with macOS. The other third-party libraries used by the Visual Studio projects aren't needed.
Then, from the root of the repository:

```bash
cmake -S . -B build-macos -G Ninja
cmake --build build-macos
open build-macos/Exodus.app
```

To run the tests for the Win32 compatibility layer:

```bash
ctest --test-dir build-macos --output-on-failure
```

Release is the default. Add `-DCMAKE_BUILD_TYPE=Debug` for a debug build. Don't name the build directory `build`: the file
system usually ignores case, so it would be mixed with the existing `Build` directory.

The application is built for the architecture of your Mac, and uses the Homebrew libraries where they're installed. It runs
on the computer it was built on, but it isn't packaged for distribution to others.

## Using it

- Settings, modules, workspaces, save states and captures are kept in `~/Library/Application Support/Exodus`. This folder is
  filled with the default content the first time Exodus runs. Set the `EXODUS_HOME` environment variable to use another
  folder.
- Use **File > Open Mega Drive ROM** to load a ROM, and **File > Load Workspace** with `Mega Drive Debugger.xml` for the full
  set of debugger windows. Workspaces can be set to load on startup in **Settings > Platform Settings**.
- Command and Control both act as the Control key. In a disassembly window, Command+Click adds or removes a breakpoint.
- Click the image window to give it keyboard focus before using the keyboard as a controller. By default the arrow keys are
  the d-pad, Z/X/C are A/B/C, and V is Start.
- Option+Return switches the image window to full screen, and Escape switches back.
- The debugger uses F3 (run), F10 (step over) and F11 (step into). Depending on your keyboard settings you may need to hold
  Fn, and macOS uses F11 for "Show Desktop" unless that shortcut is turned off in System Settings.

## How it works

Exodus uses the Win32 API throughout: for windows, controls and drawing in every debugger view, and for threads, files,
plugins and audio elsewhere. Rather than changing all of that code, `Win32Compat` implements the parts of Win32 which Exodus
uses. The emulation core and all of the views are built from the same source as on Windows.

| Location | Purpose |
| --- | --- |
| `/CMakeLists.txt` | The build. Each device and extension is a plugin, as on Windows |
| `ExodusMain.cpp` | Prepares the data folder, then calls the normal `WinMain` |
| `tools/rc2cpp.py` | Converts the `.rc` files (dialogs, menus, icons) to C++ |
| `PluginExports.txt` | The symbols each plugin makes available |
| `Win32Compat/include` | Replacements for `windows.h` and related headers |
| `Win32Compat/src/Kernel.cpp` | Text conversion, files, modules, threads, timers |
| `Win32Compat/src/Gdi.cpp` | Drawing, using CoreGraphics and CoreText |
| `Win32Compat/src/User.cpp` | Windows, messages, input, menus, clipboard |
| `Win32Compat/src/ScrollBars.cpp`, `Controls.cpp`, `Dialogs.cpp` | Scroll bars, standard controls, dialogs |
| `Win32Compat/src/Media.cpp` | Audio output, WAV files, game controllers, OpenGL, file dialogs |
| `Win32Compat/src/Cocoa*.mm` | The only code which uses AppKit. `Platform.h` describes the functions it provides |
| `Win32Compat/tests` | Tests for the compatibility layer |

Some points to be aware of when changing it:

- `wchar_t` is 32 bits on macOS and 16 bits on Windows, but text always uses UTF-16, as the rest of Exodus expects. A character
  outside the basic multilingual plane is stored as a surrogate pair. Use the functions in `Text.h` to convert text.
- Each Win32 window has its own surface, and these are combined into one native window for each top-level window. All windows
  belong to the main thread. Calls from other threads are forwarded to it, as `SendMessage` does on Windows. Simple
  properties, such as the size of a window, can be read from any thread without waiting. `User.h` describes the rules for this.
- A window handle is a number which is never reused. The window object is freed once control returns to the main message loop.
- Surfaces use the scale of the sharpest connected display, and pixels are averaged when a window is on a display with a lower
  scale. Leaving that reduction to CoreGraphics makes text jagged, and makes it flicker during partial updates.
- Only the features Exodus uses are implemented. If new code needs another Win32 function, the build fails until it's added
  to `windows.h` and one of the source files above.

## Limitations

- OpenGL is deprecated by Apple, but still works. It's used for the image window and some of the VDP views.
- Game controllers are supported through Apple's GameController framework, but this hasn't been tested with a real one.
- `CreateFile` doesn't enforce sharing modes, and `TerminateThread` always fails.
- Worker threads can still be running when `WinMain` returns, so `ExodusMain.cpp` ends the process without running the
  destructors for static objects. Anything which needs to be saved must be saved before then.
