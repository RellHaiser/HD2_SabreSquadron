// (Port enhancement) The display's sizes for the game's Options menu, which has no Direct3D of its own to ask.
//
// LS3DF_DisplayModes (a named export the original DLL lacks, as LS3DF_GpuReport): the sizes the render device lists for
// its display, each once (the device lists one per format and refresh rate), the desktop's first, then the others from
// the largest. SDL_GPU and OpenGL list their primary display's full-screen modes (they keep the desktop's mode in full
// screen and scale the picture into it); Direct3D 8 its adapter's. Asked before IGraph::Init (the game's first start,
// for the size to start at), the device is chosen and opened first, as Init would (no window is needed); 0 if it cannot be.
#pragma once

#include "platform/win_types.h"

// Up to `count` sizes into `sizes` as width, height pairs (2 * `count` ints). Returns the pairs written.
extern "C" LS3D_EXPORT int LS3DF_DisplayModes(int *sizes, int count);
// The same for the display of adapter number `adapter` (LS3DF.ini / settings.ini [Display] Adapter; a missing one: the
// primary display). LS3DF_DisplayModes = adapter 0.
extern "C" LS3D_EXPORT int LS3DF_DisplayModesOf(int adapter, int *sizes, int count);
// The displays (the adapter numbers' order): their count, and up to `count` names into `names`, `nameSize` chars each
// (empty: not known). 0 if the device cannot be opened.
extern "C" LS3D_EXPORT int LS3DF_Displays(char *names, int nameSize, int count);
