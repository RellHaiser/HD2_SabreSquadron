// The render device's choice (gfx/gfx.h): the Direct3D 8 backend, or the SDL_GPU one ([Render]
// SDLGPU) or the OpenGL 3.3 one ([Render] OpenGL), behind the frame recorder when LS3DF.ini asks for it ([Render] CaptureFrames).
#include "gfx/gfx.h"

#include "core/enhance.h"
#include "gfx/opengl/opengl_device.h"
#include "gfx/sdlgpu/sdlgpu_device.h"
#include "gfx/trace/recorder.h"

namespace ls3d::gfx {

#if LS3D_PORTABLE
// (Only the portable backends, off Windows and in a 64-bit build: no Direct3D 8; OpenGL 3.3 unless LS3DF.ini asks for SDL_GPU.)
Device *g_pGfx = OpenGlDevice();
#endif

void ChooseDevice()
{
    static bool chosen;
    if (chosen)
        return;
    chosen = true;
    if (Enhancements().sdlGpu) {
        Device *sdlGpu = SdlGpuDevice();
        if (sdlGpu->Open()) {
            g_pGfx = sdlGpu;
            EnhancementLog("LS3DF.ini SDLGPU: drawing through SDL_GPU");
        } else {
            EnhancementLog("LS3DF.ini SDLGPU: SDL3.dll (3.2 or later) not found, drawing with Direct3D 8");
        }
    }
    if ((Enhancements().openGl || LS3D_PORTABLE) && g_pGfx != SdlGpuDevice()) {
        Device *openGl = OpenGlDevice();
        if (openGl->Open()) {
            g_pGfx = openGl;
            EnhancementLog("LS3DF.ini OpenGL: drawing through OpenGL 3.3");
        } else {
            EnhancementLog("LS3DF.ini OpenGL: SDL3.dll (3.2 or later) not found, drawing with Direct3D 8");
        }
    }
    if (Enhancements().lowLatency)
        EnhancementLog(g_pGfx == SdlGpuDevice() || g_pGfx == OpenGlDevice()
                           ? "LS3DF.ini LowLatency: one frame in flight, each present waited for before the next frame's input"
                           : "LS3DF.ini LowLatency: for SDL_GPU and OpenGL only, Direct3D 8 presents as before");
    if (Enhancements().captureFrames) {
        g_pGfx = FrameRecorder(g_pGfx);
        EnhancementLog("LS3DF.ini CaptureFrames: Ctrl+Shift+F11 saves the next frame to LS3DF_frames\\");
    }
}

}  // namespace ls3d::gfx
