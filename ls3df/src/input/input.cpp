// The input device's choice of backend (input/input.h).
#include "input/input.h"

#include "input/backends.h"
#include "platform/windowing.h"

namespace ls3d::input {

#if LS3D_PORTABLE
// (Only the portable backends, off Windows and in a 64-bit build: no DirectInput; SDL3's device, which goes with SDL3's window.)
Device *g_pInput = nullptr;
#endif

void ChooseDevice()
{
    // SDL's keyboard and mouse belong to SDL's window: the SDL3 platform's device goes with it.
#if LS3D_PORTABLE
    g_pInput = Sdl3InputDevice();
#else
    const platform::Windowing *windowing = platform::CurrentWindowing();
    g_pInput = windowing && windowing != platform::Win32Windowing() ? Sdl3InputDevice() : DirectInputDevice();
#endif
}

}  // namespace ls3d::input
