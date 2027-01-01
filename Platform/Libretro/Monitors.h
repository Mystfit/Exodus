// Finds the size and scale of each monitor. The core can't use SDL for this, as RetroArch has an older version of it, and can't link with
// the libraries for Wayland or X11 because a computer may only have one of them.
#ifndef __MONITORS_H__
#define __MONITORS_H__
#include "FrontendWindow.h"
#include <vector>

// If the frontend's window uses X11, give its display. Otherwise, the window uses Wayland if that's available. The sizes are in the
// pixels which that window uses. This returns nothing if there's no way to find out.
std::vector<FrontendWindow::Monitor> FindMonitors(void* x11Display);

#endif
