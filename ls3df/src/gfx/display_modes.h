// (Port enhancement) The display's sizes for the game's Options menu, which has no Direct3D of its own to ask.
//
// LS3DF_DisplayModes (a named export the original DLL lacks, as LS3DF_GpuReport): the sizes the render device lists for
// its display, each once (the device lists one per format and refresh rate), the desktop's first, then the others from
// the largest. SDL_GPU and OpenGL list their primary display's full-screen modes (they keep the desktop's mode in full
// screen and scale the picture into it); Direct3D 8 its adapter's. Nothing before the device has a display (no window
// yet): 0.
#pragma once

#include "platform/win_types.h"

// Up to `count` sizes into `sizes` as width, height pairs (2 * `count` ints). Returns the pairs written.
extern "C" LS3D_EXPORT int LS3DF_DisplayModes(int *sizes, int count);
