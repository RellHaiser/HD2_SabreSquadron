// Port enhancements: options the original engine does not have, read from LS3DF.ini next to the
// DLL. Each one is off when the file or its key is missing; the engine then works as the original
// (the compare_* tests run that way).
//
//   [Graphics]
//   AnisotropicFiltering=16    ; 2 - 16: anisotropic texture filtering (capped by the device); 0: off
//   TrilinearFiltering=1       ; mip levels always blended (driver state 2 raised to linear)
//   ImprovedMipmaps=1          ; gamma-correct, alpha-weighted mip maps; colour-keyed textures keep
//                              ; their alpha-tested coverage at every level
//   TrueColorTextures=1        ; textures from image files in A8R8G8B8 (not 16-bit or DXT)
//   TrueColorLightmaps=1       ; lightmap atlases in 32-bit whatever driver state 0x22 says
//   NearPortalDistance=100     ; centimetres: a camera this close to a portal of its sector that is
//                              ; behind it still draws the sector beyond (a gun's camera just
//                              ; outside a bunker's embrasure sees the gun's sight); 0: off
//
//   [Sound]
//   OpenAL=1                   ; sound through OpenAL Soft (soft_oal.dll next to the DLL) instead of
//                              ; DirectSound (audio/openal); DirectSound when the library is missing
//
//   [Video]
//   FFmpeg=1                   ; movies and videos decoded by FFmpeg (avcodec-61.dll ... next to the
//                              ; DLL) instead of Bink and DirectShow (video/ffmpeg); the movies' sound
//                              ; through the sound device; Bink and DirectShow when it is missing
//
//   [Platform]
//   SDL3=1                     ; the window, its keyboard and mouse and the clock through SDL3
//                              ; (SDL3.dll next to the DLL; platform/sdl3, input/sdl3) instead of
//                              ; Win32 and DirectInput; Win32 and DirectInput when it is missing
//
//   [Render]
//   CaptureFrames=1            ; Ctrl+Shift+F11 saves the next frame's drawing to LS3DF_frames\ next
//                              ; to the DLL, for the render tests to replay (gfx/trace)
//   SDLGPU=1                   ; drawing through SDL_GPU (SDL3.dll next to the DLL; gfx/sdlgpu)
//                              ; instead of Direct3D 8; Direct3D 8 when SDL3 is missing
//   SDLGPUDriver=vulkan        ; SDL_GPU's API: direct3d12 or vulkan (empty: SDL's choice)
//   PresentMode=vsync          ; how SDL_GPU and OpenGL show frames: vsync, mailbox or immediate
//                              ; (empty: what the game asks for)
//   LowLatency=1               ; SDL_GPU and OpenGL: one frame in flight, and after each present a wait until the next
//                              ; frame can be shown without queueing, so the game reads its input as late as it can;
//                              ; HD2_Port.exe also draws each frame after the update that used its input
//   MinimizeOnFocusLoss=0      ; SDL_GPU and OpenGL full screen: the window stays on the display when another program
//                              ; takes the focus (it only stops being on top); 1 or missing: minimised, as Direct3D 8 is
//   Stretch=1                  ; SDL_GPU and OpenGL full screen: the picture stretched over the whole display; missing:
//                              ; kept at its shape, with bars at the sides or at the top and bottom
//   Pillarbox=1                ; SDL_GPU and OpenGL: the game draws at 4:3, as tall as the size it asks for, and the
//                              ; picture is shown at its shape with bars at the sides, in a window or full screen
//                              ; (Stretch ignored); a size no wider than 4:3 is kept
//   MSAA=4                     ; SDL_GPU and OpenGL: that many samples a pixel (2, 4 or 8), at least
//   AlphaToCoverage=1          ; SDL_GPU and OpenGL with MSAA: alpha-tested 3D edges smoothed too
//   AmbientOcclusion=1         ; SDL_GPU and OpenGL: darkening where the 3D scene's surfaces meet
//   AmbientOcclusionStrength=75   ; how dark, in percent (default 75)
//   AmbientOcclusionRadius=60  ; how far it reaches, in centimetres (default 60)
//   BicubicLightmaps=1         ; SDL_GPU and OpenGL: lightmaps through a cubic filter, which hides
//                              ; their texels (the atlas gives each patch a border for it)
//   SoftParticles=1            ; SDL_GPU and OpenGL: smoke, dust and fire fade where they meet the ground
//                              ; or a wall instead of showing a hard line there
//   SoftParticlesDistance=100  ; the most a particle fades over, in centimetres (default 100)
//   PerPixelLighting=1         ; SDL_GPU and OpenGL: what Direct3D lights per vertex (characters,
//                              ; vehicles, weapons) lit for each pixel instead, by the same rules
//   SunShadows=1               ; SDL_GPU and OpenGL: the shadows characters and vehicles cast in the sun
//                              ; drawn from a GPU shadow map instead of projected by the CPU: sharper, and
//                              ; only on what is behind the caster (the same shadows, darkness and fade)
//   DetailedShadows=1          ; with SunShadows: the shadows cast from the soldiers' and vehicles' own models (as
//                              ; they are drawn: every part, the bodies bending) instead of the shadow files' simpler
//                              ; shapes; what the alpha test cuts out of a surface casts none, glass and lights neither
//   WaterReflections=1         ; SDL_GPU and OpenGL: rivers, lakes and the sea reflect the scene around them,
//                              ; more as they are seen at a lower angle (Fresnel), rippled by their texture
//   WaterReflectionStrength=80 ; how much they reflect at the most, in percent (default 80)
//   WaterShoreline=1           ; SDL_GPU and OpenGL: see-through water fades out where it is shallow
//                              ; instead of showing a hard line at the shore
//   WaterShorelineDistance=60  ; the depth it fades over, in centimetres along the view (default 60)
//   WaterMotion=1              ; SDL_GPU and OpenGL: still water (the sea of the Arctic and Normandy missions,
//                              ; a plain mesh) moves: its texture drifts and sways, and so do the ripples of
//                              ; its reflection (with the port's game, which tells which meshes are water)
//   WaterGlint=1               ; SDL_GPU and OpenGL: the sun glints on still water's waves (with WaterMotion
//                              ; they move); none in the shadows the sun casts
//   WaterFrameBlend=1          ; SDL_GPU and OpenGL: animated water (rivers, Normandy's surf) fades from each
//                              ; frame of its animation into the next instead of jumping between them
//   LodFades=1                 ; SDL_GPU and OpenGL: a model switching to another level of detail with the
//                              ; distance cross-fades through a fine screen pattern instead of popping
//   LodFadeTime=500            ; how long the cross-fade takes, in milliseconds (default 500)
//   RenderScale=150            ; SDL_GPU and OpenGL: the 3D scene drawn at that percentage of the back buffer's size
//                              ; (50 - 200; 100 or missing: as it is), then scaled to it before the HUD: above 100 a
//                              ; smoother picture (supersampling), below a faster one; the HUD stays sharp
//   Sharpening=30              ; SDL_GPU and OpenGL: the 3D scene sharpened, in percent (0 - 100; missing: none), by a
//                              ; contrast-adaptive filter (no halos); most useful with RenderScale below 100
//   Bloom=1                    ; SDL_GPU and OpenGL: a soft glow around the 3D scene's brightest parts (not the HUD)
//   BloomStrength=25           ; how strong it is, in percent (0 - 100; missing: 25)
//   BloomThreshold=60          ; how bright a part must be to glow at all, in percent (0 - 95; missing: 60)
//   ToneCurve=1                ; SDL_GPU and OpenGL: a little more contrast in the 3D scene's middle and bright tones;
//                              ; dark ones are left nearly as they were (not the HUD)
//   ToneCurveStrength=50       ; how much of it, in percent (0 - 100; missing: 50)
//   OpenGL=1                   ; drawing through OpenGL 3.3 (SDL3.dll next to the DLL; gfx/opengl)
//                              ; instead of Direct3D 8; Direct3D 8 when SDL3 is missing
//   OpenGLStreaming=1          ; OpenGL: each frame's vertices, indices and uniforms written into fixed buffers
//                              ; made once (a ring of three, fenced) instead of new buffer storage every frame,
//                              ; which the driver at times takes tens of ms to give (docs: GPU_TIMING.md)
//   SDLGPUDebug=1              ; the API's validation (the Vulkan SDK's layers, Direct3D 12's debug
//                              ; layer, OpenGL's debug output), and what is asked of it in
//                              ; LS3DF_render.log
//   SDLGPUStats=1              ; what the frames cost, every 5 seconds, in LS3DF_render.log
//
//   [Diagnostics]              ; (read by src/diag/events.h, in the DLL and in HD2_Port.exe, not here)
//   Events=1                   ; timestamped frame-stage markers: LS3DF_events.csv / HD2_events.csv
//   EventBuffer=65536          ; events kept in each file
#pragma once

namespace ls3d {

struct S_enhancements {
    int anisotropy;                         // AnisotropicFiltering (0: off, else 2 - 16)
    bool trilinear;                         // TrilinearFiltering
    bool mipmaps;                           // ImprovedMipmaps
    bool colorKeyMipmaps;                   // ColorKeyMipmaps (with ImprovedMipmaps)
    bool trueColorTextures;                 // TrueColorTextures
    bool trueColorLightmaps;                // TrueColorLightmaps
    float nearPortalDistance;               // NearPortalDistance, in metres (0: off)
    bool openal;                            // [Sound] OpenAL
    bool ffmpeg;                            // [Video] FFmpeg
    bool sdl3;                              // [Platform] SDL3
    bool captureFrames;                     // [Render] CaptureFrames
    bool sdlGpu;                            // [Render] SDLGPU
    bool openGl;                            // [Render] OpenGL
    bool openGlStreaming;                   // [Render] OpenGLStreaming
    char sdlGpuDriver[16];                  // [Render] SDLGPUDriver ("": SDL's choice)
    bool sdlGpuDebug;                       // [Render] SDLGPUDebug
    bool sdlGpuStats;                       // [Render] SDLGPUStats
    char presentMode[16];                   // [Render] PresentMode ("": what the game asks for)
    bool lowLatency;                        // [Render] LowLatency
    bool minimizeOnFocusLoss;               // [Render] MinimizeOnFocusLoss (missing: true)
    bool stretch;                           // [Render] Stretch
    bool pillarbox;                         // [Render] Pillarbox
    int msaa;                               // [Render] MSAA (0: what the game asks for)
    bool alphaToCoverage;                   // [Render] AlphaToCoverage
    bool occlusion;                         // [Render] AmbientOcclusion
    int occlusionStrength;                  // [Render] AmbientOcclusionStrength (percent)
    int occlusionRadius;                    // [Render] AmbientOcclusionRadius (centimetres)
    bool bicubicLightmaps;                  // [Render] BicubicLightmaps
    bool softParticles;                     // [Render] SoftParticles
    int softParticlesDistance;              // [Render] SoftParticlesDistance (centimetres)
    bool perPixelLighting;                  // [Render] PerPixelLighting
    bool sunShadows;                        // [Render] SunShadows
    bool detailedShadows;                   // [Render] DetailedShadows
    bool waterReflections;                  // [Render] WaterReflections
    int waterReflectionStrength;            // [Render] WaterReflectionStrength (percent)
    bool waterShoreline;                    // [Render] WaterShoreline
    int waterShorelineDistance;             // [Render] WaterShorelineDistance (centimetres)
    bool waterMotion;                       // [Render] WaterMotion
    bool waterGlint;                        // [Render] WaterGlint
    bool waterFrameBlend;                   // [Render] WaterFrameBlend
    bool lodFades;                          // [Render] LodFades
    int lodFadeTime;                        // [Render] LodFadeTime (milliseconds)
    int renderScale;                        // [Render] RenderScale (percent, 50 - 200; 100: off)
    int sharpening;                         // [Render] Sharpening (percent, 0 - 100; 0: off)
    bool bloom;                             // [Render] Bloom
    int bloomStrength;                      // [Render] BloomStrength (percent, 0 - 100)
    int bloomThreshold;                     // [Render] BloomThreshold (percent, 0 - 95)
    bool toneCurve;                         // [Render] ToneCurve
    int toneCurveStrength;                  // [Render] ToneCurveStrength (percent, 0 - 100)
};

// The options (the port's settings file, platform::SettingsPath: settings.ini, or LS3DF.ini before it, is read on the
// first call).
const S_enhancements &Enhancements();
// The name of the file they were read from (for the log).
const char *EnhancementsFile();
// Replaces the options (tests, or an application that embeds the engine).
void SetEnhancements(const S_enhancements &options);
// A line in the engine log, written even after the driver turned the log off: the options'
// messages (what they changed) reach the log whether or not the game runs verbose.
void EnhancementLog(const char *format, ...);

}  // namespace ls3d
