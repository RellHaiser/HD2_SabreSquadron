// Unit test of the GPU report (src/gfx/gpu_report.cpp, the port's breadcrumbs for log.txt and HD2_Port.exe's crash
// report): the identity line, the ring of breadcrumbs (the last kGpuCrumbs kept, oldest first, each with the presents
// before it), failures (the first of each kind logged, the others counted), and LS3DF_GpuReport's text cut to the
// caller's buffer and always ended.
//
// Usage: test_gpu_report.exe
//
// test-sources: src/gfx/gpu_report.cpp src/core/enhance.cpp src/core/debug.cpp
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/gfx/gpu_report.h"

using namespace ls3d::gfx;

namespace {

int g_failed;

void Check(bool ok, const char *what)
{
    std::printf("%s: %s\n", what, ok ? "ok" : "FAILED");
    if (!ok)
        ++g_failed;
}

std::string Report(int size = 1 << 16)
{
    std::string text(static_cast<size_t>(size), '\x7f');
    const int n = LS3DF_GpuReport(&text[0], size);
    Check(n >= 0 && n < size && text[static_cast<size_t>(n)] == 0, "the report ends inside the buffer");
    text.resize(static_cast<size_t>(n));
    return text;
}

}  // namespace

int main()
{
    GpuReportReset();
    std::string text = Report();
    Check(text.find("no SDL_GPU or OpenGL device made") != std::string::npos, "no device: said so");
    Check(text.find("Frames presented: 0\n") != std::string::npos, "no frames");

    GpuIdentity("SDL_GPU %s on %s", "vulkan", "Test GPU\r\nsecond line");
    GpuCrumb("device made");
    for (int i = 0; i < 3; ++i)
        GpuPresented();
    GpuCrumb("targets made: %dx%d", 1024, 768);
    text = Report();
    Check(text.find("GPU: SDL_GPU vulkan on Test GPU  second line\n") == 0, "identity first, line ends turned to spaces");
    Check(text.find("Frames presented: 3\n") != std::string::npos, "presents counted");
    Check(text.find("[0] device made\n[3] targets made: 1024x768\n") != std::string::npos,
          "breadcrumbs oldest first, stamped with the presents before them");

    // More than the ring holds: the last kGpuCrumbs, in order.
    for (int i = 0; i < kGpuCrumbs + 5; ++i)
        GpuCrumb("crumb %d", i);
    text = Report();
    Check(text.find("device made") == std::string::npos, "the oldest dropped");
    const size_t first = text.find("crumb 5\n"), last = text.find(std::string("crumb ") + std::to_string(kGpuCrumbs + 4) + "\n");
    Check(first != std::string::npos && last != std::string::npos && first < last, "the newest kept, oldest first");
    Check(text.find("crumb 4\n") == std::string::npos, "exactly kGpuCrumbs kept");

    // Failures: each a breadcrumb; a kind seen again only counted.
    GpuFailure("SDL_SubmitGPUCommandBuffer (the frame)", "device lost?");
    GpuFailure("SDL_SubmitGPUCommandBuffer (the frame)", "device lost?");
    GpuFailure("SDL_SubmitGPUCommandBuffer (the frame)", nullptr);
    GpuFailure("SDL_GL_SwapWindow", "");
    text = Report();
    Check(text.find("SDL_SubmitGPUCommandBuffer (the frame) failed 3 times\n") != std::string::npos, "repeats counted");
    Check(text.find("SDL_GL_SwapWindow failed 1 times") == std::string::npos, "a single failure not listed as repeated");
    Check(text.find("SDL_GL_SwapWindow failed: (no reason given)\n") != std::string::npos, "no reason: said so");

    // A failure every frame (a lost device): counted, the ring keeps what came before it.
    GpuReportReset();
    GpuCrumb("device made");
    GpuCrumb("targets made");
    for (int i = 0; i < 1000; ++i) {
        GpuFailure("SDL_WaitAndAcquireGPUSwapchainTexture", "lost");
        GpuPresented();
    }
    text = Report();
    Check(text.find("device made\n") != std::string::npos && text.find("targets made\n") != std::string::npos,
          "a failure every frame leaves the device's life in the ring");
    Check(text.find("SDL_WaitAndAcquireGPUSwapchainTexture failed 1000 times\n") != std::string::npos, "all counted");
    Check(text.find("failed (512 times): lost\n") != std::string::npos && text.find("failed (3 times)") == std::string::npos,
          "repeats are breadcrumbs only at powers of two");

    // A small buffer: cut, ended, nothing written past it.
    char small[40];
    std::memset(small, 'x', sizeof small);
    const int n = LS3DF_GpuReport(small, 32);
    Check(n == 31 && small[31] == 0 && small[32] == 'x', "cut to the buffer, ended, nothing past it");
    Check(LS3DF_GpuReport(nullptr, 10) == 0 && LS3DF_GpuReport(small, 0) == 0, "no buffer: nothing");

    std::printf("test_gpu_report: %d failed\n", g_failed);
    return g_failed ? 1 : 0;
}
