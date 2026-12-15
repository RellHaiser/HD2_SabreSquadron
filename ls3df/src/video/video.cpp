// The video device's choice of backend (video/video.h).
#include "video/video.h"

#include "core/enhance.h"
#include "video/backends.h"

namespace ls3d::video {

#if LS3D_PORTABLE
// (Only the portable backends, off Windows and in a 64-bit build: no Bink or DirectShow; FFmpeg always, null when it cannot be loaded.)
Device *g_pVideo = nullptr;
#endif

void ChooseDevice()
{
    static bool chosen;
    if (chosen)
        return;
    chosen = true;
#if LS3D_PORTABLE
    g_pVideo = FFmpegVideoDevice();
    EnhancementLog(g_pVideo ? "movies and videos through FFmpeg" : "the FFmpeg libraries not found: no movies");
#else
    if (!Enhancements().ffmpeg)
        return;
    if (Device *ffmpeg = FFmpegVideoDevice()) {
        g_pVideo = ffmpeg;
        EnhancementLog("LS3DF.ini FFmpeg: movies and videos through FFmpeg");
    } else {
        EnhancementLog("LS3DF.ini FFmpeg: the FFmpeg libraries (avcodec-61.dll ...) not found, videos through Bink "
                       "and DirectShow");
    }
#endif
}

}  // namespace ls3d::video
