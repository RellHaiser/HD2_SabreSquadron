// The video device's choice of backend (video/video.h).
#include "video/video.h"

#include "core/enhance.h"
#include "video/backends.h"

namespace ls3d::video {

#if LS3D_PORTABLE
namespace {

// No movies and no videos: every one fails to open (IShow reports it as the original did a missing codec). The
// device until ChooseDevice picks FFmpeg (IShow's constructor already asks for the video's size), and after it
// when FFmpeg cannot be loaded.
class NullDevice final : public Device {
public:
    void UseSound(audio::System *) override {}
    Movie *OpenMovie(const char *) override { return nullptr; }
    void CloseMovie(Movie *) override {}
    S_movieInfo Info(Movie *) override { return S_movieInfo{1, 1, 0, 0, 1, 1}; }
    void Pause(Movie *, bool) override {}
    void Goto(Movie *, uint32_t) override {}
    bool Wait(Movie *) override { return false; }
    void DecodeFrame(Movie *) override {}
    void NextFrame(Movie *) override {}
    void CopyFrame(Movie *, void *, int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) override {}
    void SetVolume(Movie *, int32_t) override {}
    void UseGraphSound(audio::System *) override {}
    Graph *CreateGraph() override { return nullptr; }
    void ReleaseGraph(Graph *) override {}
    HRESULT RenderFile(Graph *, const char *) override { return E_FAIL; }
    HRESULT RenderToSink(Graph *, const char *, FrameSink *sink) override
    {
        delete sink;                    // (the graph owns the sink: there is none)
        return E_FAIL;
    }
    void Run(Graph *) override {}
    void Stop(Graph *) override {}
    void Pause(Graph *) override {}
    void SetPosition(Graph *, int64_t) override {}
    int64_t GetPosition(Graph *) override { return 0; }
    void SetVolume(Graph *, long) override {}
    bool NextEvent(Graph *, long *) override { return false; }
    bool VideoSize(Graph *, int *, int *) override { return false; }
};

NullDevice s_nullDevice;

}  // namespace

// (Only the portable backends, off Windows and in a 64-bit build: no Bink or DirectShow; FFmpeg always, none when
// it cannot be loaded.)
Device *g_pVideo = &s_nullDevice;
#endif

void ChooseDevice()
{
    static bool chosen;
    if (chosen)
        return;
    chosen = true;
#if LS3D_PORTABLE
    if (Device *ffmpeg = FFmpegVideoDevice())
        g_pVideo = ffmpeg;
    EnhancementLog(g_pVideo != &s_nullDevice ? "movies and videos through FFmpeg"
                                             : "the FFmpeg libraries not found: no movies");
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
