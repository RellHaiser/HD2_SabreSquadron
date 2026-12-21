// (Port enhancement) What the SDL_GPU and OpenGL backends tell of their GPU, for reports of what went wrong.
//
// - The GPU's identity: the backend, the device's and its driver's names and version, SDL's version. One line,
//   written to log.txt when the device is made (IGraph's adapter block names only "LS3DF fixed-function renderer").
// - Breadcrumbs: the device's life (made, released, its targets made and released, a reset) and what failed
//   (a pipeline or target that cannot be made, a swapchain image not acquired, a submit refused), each formatted
//   as one line when it happens into a fixed ring of the last kGpuCrumbs. Nothing is recorded each frame: a plain
//   counter keeps the number of presents.
// - A failure is logged to log.txt with SDL's or the driver's own words, the first of each kind with the
//   breadcrumbs before it; the same kind again only counts. Nothing is called a lost device: SDL_GPU reports
//   none (Direct3D 12's device removal and Vulkan's lost device show only as calls that fail).
// - LS3DF_GpuReport (a named export the original DLL lacks, as LS3DF_SetWaterSurfaces): the identity, the presents
//   and the breadcrumbs as text, for HD2_Port.exe's crash report. It only copies text already made, so a crash
//   handler can call it.
#pragma once

#include "platform/win_types.h"

namespace ls3d::gfx {

constexpr int kGpuCrumbs = 32;          // the ring's lines
constexpr int kGpuCrumbLength = 160;    // a line's characters, its end included

// The GPU's identity (printf-style): kept for the report and written to log.txt.
void GpuIdentity(const char *format, ...);
// A breadcrumb (printf-style), stamped with the number of presents so far.
void GpuCrumb(const char *format, ...);
// A frame presented (its submit or swap succeeded).
void GpuPresented();
// Something failed: `what` (a fixed text naming the call), `error` the API's own words. The first failure of each
// `what` is a breadcrumb and goes to log.txt with the breadcrumbs before it; repeats are counted, and are breadcrumbs
// only at their 2nd, 4th, 8th ... time (the ring keeps the device's life when something fails every frame).
void GpuFailure(const char *what, const char *error);

// For the tests: everything forgotten.
void GpuReportReset();

}  // namespace ls3d::gfx

// The report as text in `buffer` (cut to `size` - 1 characters, always ended): the identity, the presents, then the
// breadcrumbs, oldest first. Returns the characters written. Safe in a crash handler (no allocation, no lock).
extern "C" LS3D_EXPORT int LS3DF_GpuReport(char *buffer, int size);
