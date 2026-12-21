// (Port enhancement) The GPU's identity, breadcrumbs and failures: see gpu_report.h.
#include "gfx/gpu_report.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "core/enhance.h"

namespace ls3d::gfx {

namespace {

// Everything is text made when it happens, in fixed storage: LS3DF_GpuReport only copies it.
char g_identity[2 * kGpuCrumbLength];
char g_crumbs[kGpuCrumbs][kGpuCrumbLength];
std::atomic<uint32_t> g_nextCrumb{0};       // the next line written (counts on past the ring's size)
std::atomic<uint32_t> g_presents{0};

// The failures logged with their breadcrumbs, and how many came after each.
constexpr int kFailureKinds = 16;
struct S_failure {
    const char *what;
    uint32_t count;
};
S_failure g_failures[kFailureKinds];

void Format(char *line, size_t size, const char *format, va_list args)
{
    std::vsnprintf(line, size, format, args);
    for (char *c = line; *c; ++c)
        if (*c == '\r' || *c == '\n')
            *c = ' ';
}

void Crumb(const char *format, va_list args)
{
    char text[kGpuCrumbLength];
    Format(text, sizeof text, format, args);
    char *line = g_crumbs[g_nextCrumb.fetch_add(1) % kGpuCrumbs];
    std::snprintf(line, kGpuCrumbLength, "[%u] %s", g_presents.load(), text);
}

// Appends `text` to `buffer` at `used`, keeping room for the end.
void Append(char *buffer, int size, int &used, const char *text)
{
    for (; *text && used < size - 1; ++text)
        buffer[used++] = *text;
    buffer[used] = 0;
}

void AppendNumber(char *buffer, int size, int &used, uint32_t n)
{
    char digits[12];
    int i = sizeof digits - 1;
    digits[i] = 0;
    do {
        digits[--i] = static_cast<char>('0' + n % 10);
        n /= 10;
    } while (n && i > 0);
    Append(buffer, size, used, digits + i);
}

}  // namespace

void GpuIdentity(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    Format(g_identity, sizeof g_identity, format, args);
    va_end(args);
    EnhancementLog("GPU: %s", g_identity);
}

void GpuCrumb(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    Crumb(format, args);
    va_end(args);
}

void GpuPresented()
{
    g_presents.fetch_add(1, std::memory_order_relaxed);
}

void GpuFailure(const char *what, const char *error)
{
    GpuCrumb("%s failed: %s", what, error && *error ? error : "(no reason given)");
    static std::mutex lock;     // (the failure table and the report below: a backend's calls on two threads)
    const std::lock_guard<std::mutex> held(lock);
    S_failure *slot = nullptr;
    for (S_failure &f : g_failures) {
        if (f.what == what || (f.what && std::strcmp(f.what, what) == 0)) {
            ++f.count;
            return;
        }
        if (!f.what && !slot)
            slot = &f;
    }
    if (!slot)
        return;                 // (a table full of kinds: no more logged)
    *slot = {what, 1};
    // The first of its kind: log.txt has it with what led to it.
    static char report[kGpuCrumbs * kGpuCrumbLength + 512];
    LS3DF_GpuReport(report, sizeof report);
    EnhancementLog("GPU: %s failed (%s); the GPU's last events (later ones of this kind are only counted):",
                   what, error && *error ? error : "no reason given");
    for (char *line = report; *line;) {
        char *end = std::strchr(line, '\n');
        if (end)
            *end = 0;
        EnhancementLog("    %s", line);
        if (!end)
            break;
        line = end + 1;
    }
}

void GpuReportReset()
{
    g_identity[0] = 0;
    for (auto &line : g_crumbs)
        line[0] = 0;
    g_nextCrumb = 0;
    g_presents = 0;
    for (S_failure &f : g_failures)
        f = {};
}

}  // namespace ls3d::gfx

extern "C" LS3D_EXPORT int LS3DF_GpuReport(char *buffer, int size)
{
    using namespace ls3d::gfx;
    if (!buffer || size <= 0)
        return 0;
    int used = 0;
    buffer[0] = 0;
    Append(buffer, size, used, "GPU: ");
    Append(buffer, size, used, g_identity[0] ? g_identity : "(no SDL_GPU or OpenGL device made)");
    Append(buffer, size, used, "\nFrames presented: ");
    AppendNumber(buffer, size, used, g_presents.load());
    Append(buffer, size, used, "\n");
    for (const S_failure &f : g_failures) {
        if (f.what && f.count > 1) {
            Append(buffer, size, used, f.what);
            Append(buffer, size, used, " failed ");
            AppendNumber(buffer, size, used, f.count);
            Append(buffer, size, used, " times\n");
        }
    }
    const uint32_t next = g_nextCrumb.load();
    const uint32_t first = next > kGpuCrumbs ? next - kGpuCrumbs : 0;
    for (uint32_t i = first; i < next; ++i) {
        Append(buffer, size, used, g_crumbs[i % kGpuCrumbs]);
        Append(buffer, size, used, "\n");
    }
    return used;
}
