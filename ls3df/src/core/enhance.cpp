// Port enhancements: settings.ini, or LS3DF.ini before it (core/enhance.h).
#include "core/enhance.h"

#include "platform/module.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "core/debug.h"

namespace ls3d {

namespace {

// The file read (its name, for the log).
char g_file[32] = "LS3DF.ini";

// The port's settings file (platform::SettingsPath: settings.ini, or LS3DF.ini next to the module this code is linked
// into, the DLL or a test's executable, until the game has taken it in).
S_enhancements ReadIni()
{
    S_enhancements o = {};
    char path[1024];
    if (!platform::SettingsPath(reinterpret_cast<const void *>(&ReadIni), "LS3DF.ini", path, sizeof path) ||
        !platform::FileExists(path))
        return o;
    const char *name = std::strrchr(path, platform::kPathSeparator);
    std::snprintf(g_file, sizeof g_file, "%s", name ? name + 1 : path);
    auto get = [&](const char *key) { return platform::IniInt("Graphics", key, 0, path); };
    const int aniso = get("AnisotropicFiltering");
    o.anisotropy = aniso < 2 ? 0 : aniso > 16 ? 16 : aniso;
    o.trilinear = get("TrilinearFiltering") != 0;
    o.mipmaps = get("ImprovedMipmaps") != 0;
    o.colorKeyMipmaps = get("ColorKeyMipmaps") != 0;
    o.trueColorTextures = get("TrueColorTextures") != 0;
    o.trueColorLightmaps = get("TrueColorLightmaps") != 0;
    const int nearPortal = get("NearPortalDistance");
    o.nearPortalDistance = nearPortal <= 0 ? 0.0f : (nearPortal > 1000 ? 1000 : nearPortal) * 0.01f;
    o.openal = platform::IniInt("Sound", "OpenAL", 0, path) != 0;
    o.ffmpeg = platform::IniInt("Video", "FFmpeg", 0, path) != 0;
    o.sdl3 = platform::IniInt("Platform", "SDL3", 0, path) != 0;
    o.captureFrames = platform::IniInt("Render", "CaptureFrames", 0, path) != 0;
    o.sdlGpu = platform::IniInt("Render", "SDLGPU", 0, path) != 0;
    o.openGl = platform::IniInt("Render", "OpenGL", 0, path) != 0;
    o.openGlStreaming = platform::IniInt("Render", "OpenGLStreaming", 0, path) != 0;
    platform::IniString("Render", "SDLGPUDriver", "", o.sdlGpuDriver, sizeof o.sdlGpuDriver, path);
    o.sdlGpuDebug = platform::IniInt("Render", "SDLGPUDebug", 0, path) != 0;
    o.sdlGpuStats = platform::IniInt("Render", "SDLGPUStats", 0, path) != 0;
    platform::IniString("Render", "PresentMode", "", o.presentMode, sizeof o.presentMode, path);
    o.lowLatency = platform::IniInt("Render", "LowLatency", 0, path) != 0;
    o.minimizeOnFocusLoss = platform::IniInt("Render", "MinimizeOnFocusLoss", 1, path) != 0;
    o.stretch = platform::IniInt("Render", "Stretch", 0, path) != 0;
    o.pillarbox = platform::IniInt("Render", "Pillarbox", 0, path) != 0;
    o.msaa = platform::IniInt("Render", "MSAA", 0, path);
    o.alphaToCoverage = platform::IniInt("Render", "AlphaToCoverage", 0, path) != 0;
    o.occlusion = platform::IniInt("Render", "AmbientOcclusion", 0, path) != 0;
    o.occlusionStrength = platform::IniInt("Render", "AmbientOcclusionStrength", 75, path);
    o.occlusionRadius = platform::IniInt("Render", "AmbientOcclusionRadius", 60, path);
    o.bicubicLightmaps = platform::IniInt("Render", "BicubicLightmaps", 0, path) != 0;
    o.softParticles = platform::IniInt("Render", "SoftParticles", 0, path) != 0;
    o.softParticlesDistance = platform::IniInt("Render", "SoftParticlesDistance", 100, path);
    o.perPixelLighting = platform::IniInt("Render", "PerPixelLighting", 0, path) != 0;
    o.sunShadows = platform::IniInt("Render", "SunShadows", 0, path) != 0;
    o.detailedShadows = platform::IniInt("Render", "DetailedShadows", 0, path) != 0;
    o.waterReflections = platform::IniInt("Render", "WaterReflections", 0, path) != 0;
    o.waterReflectionStrength = platform::IniInt("Render", "WaterReflectionStrength", 80, path);
    o.waterShoreline = platform::IniInt("Render", "WaterShoreline", 0, path) != 0;
    o.waterShorelineDistance = platform::IniInt("Render", "WaterShorelineDistance", 60, path);
    o.waterMotion = platform::IniInt("Render", "WaterMotion", 0, path) != 0;
    o.waterGlint = platform::IniInt("Render", "WaterGlint", 0, path) != 0;
    o.waterFrameBlend = platform::IniInt("Render", "WaterFrameBlend", 0, path) != 0;
    o.lodFades = platform::IniInt("Render", "LodFades", 0, path) != 0;
    o.lodFadeTime = platform::IniInt("Render", "LodFadeTime", 500, path);
    // (Out of range: the nearest that is in it; 0 or missing: off.)
    o.renderScale = platform::IniInt("Render", "RenderScale", 100, path);
    o.renderScale = o.renderScale <= 0 ? 100 : o.renderScale < 50 ? 50 : o.renderScale > 200 ? 200 : o.renderScale;
    o.sharpening = platform::IniInt("Render", "Sharpening", 0, path);
    o.sharpening = o.sharpening < 0 ? 0 : o.sharpening > 100 ? 100 : o.sharpening;
    o.bloom = platform::IniInt("Render", "Bloom", 0, path) != 0;
    o.bloomStrength = platform::IniInt("Render", "BloomStrength", 25, path);
    o.bloomStrength = o.bloomStrength < 0 ? 0 : o.bloomStrength > 100 ? 100 : o.bloomStrength;
    o.bloomThreshold = platform::IniInt("Render", "BloomThreshold", 60, path);
    o.bloomThreshold = o.bloomThreshold < 0 ? 0 : o.bloomThreshold > 95 ? 95 : o.bloomThreshold;
    o.toneCurve = platform::IniInt("Render", "ToneCurve", 0, path) != 0;
    o.toneCurveStrength = platform::IniInt("Render", "ToneCurveStrength", 50, path);
    o.toneCurveStrength = o.toneCurveStrength < 0 ? 0 : o.toneCurveStrength > 100 ? 100 : o.toneCurveStrength;
    return o;
}

S_enhancements &Options()
{
    static S_enhancements options = ReadIni();
    return options;
}

}  // namespace

const S_enhancements &Enhancements() { return Options(); }

const char *EnhancementsFile()
{
    Options();
    return g_file;
}

void SetEnhancements(const S_enhancements &options) { Options() = options; }

void EnhancementLog(const char *format, ...)
{
    char buf[1000];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buf, sizeof buf, format, args);
    va_end(args);
    const bool disabled = g_logDisabled;
    g_logDisabled = false;
    dbgPrintf("%s", buf);
    g_logDisabled = disabled;
}

}  // namespace ls3d
