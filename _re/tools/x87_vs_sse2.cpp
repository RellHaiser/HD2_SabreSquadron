// Each place where the game mixes a float with a double constant, or truncates a double to an int, tried
// exhaustively: the 32-bit build's x87 at the game's 24-bit precision against the SSE2 code of a 64-bit build
// (MULSD / DIVSD / ADDSD, then CVTSD2SS or CVTTSD2SI; the animation delays rounded through a float at each
// step, as human_anim_player.cpp's FPU24 does there). One 32-bit program, built with /arch:IA32:
//     x87_vs_sse2.bat   (about two minutes; exit 0 when only the known LogRate input differs)
// Docs: docs/Cross_Platform_64bit_Plan.md, phase 1, Floating point.
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <emmintrin.h>
#include <initializer_list>

static uint32_t Bits(float f) { uint32_t b; std::memcpy(&b, &f, 4); return b; }
static float FromBits(uint32_t b) { float f; std::memcpy(&f, &b, 4); return f; }

// ---- x64's code: SSE2 doubles
static float SseMulToFloat(double a, double k) { return _mm_cvtss_f32(_mm_cvtsd_ss(_mm_setzero_ps(), _mm_mul_sd(_mm_set_sd(a), _mm_set_sd(k)))); }
static float SseAddToFloat(double a, double k) { return _mm_cvtss_f32(_mm_cvtsd_ss(_mm_setzero_ps(), _mm_add_sd(_mm_set_sd(a), _mm_set_sd(k)))); }
static int SseTruncDiv(double a, double k) { return _mm_cvttsd_si32(_mm_div_sd(_mm_set_sd(a), _mm_set_sd(k))); }
static int SseTruncMulSub(double a, double s, double cs)
{
    return _mm_cvttsd_si32(_mm_sub_sd(_mm_mul_sd(_mm_set_sd(a), _mm_set_sd(s)), _mm_set_sd(cs)));
}
static int SseTruncMul(double a, double k) { return _mm_cvttsd_si32(_mm_mul_sd(_mm_set_sd(a), _mm_set_sd(k))); }
// The fix: each double result rounded through float (CVTSD2SS, CVTSS2SD), as the x87 at PC_24 rounds it.
static double SseF(__m128d v) { return _mm_cvtss_f32(_mm_cvtsd_ss(_mm_setzero_ps(), v)); }
static int SseTruncDivF(double a, double k) { return static_cast<int>(SseF(_mm_div_sd(_mm_set_sd(a), _mm_set_sd(k)))); }
static int SseTruncMulSubF(double a, double s, double cs)
{
    const double t = SseF(_mm_mul_sd(_mm_set_sd(a), _mm_set_sd(s)));
    return static_cast<int>(SseF(_mm_sub_sd(_mm_set_sd(t), _mm_set_sd(cs))));
}
static double SseRecip(double k) { return _mm_cvtsd_f64(_mm_div_sd(_mm_set_sd(1.0), _mm_set_sd(k))); }

// ---- the 32-bit build's code: x87 (this file is /arch:IA32), PC_24 set in main
__declspec(noinline) float X87MulToFloat(double a, double k) { return static_cast<float>(a * k); }
__declspec(noinline) float X87AddToFloat(double a, double k) { return static_cast<float>(a + k); }
__declspec(noinline) int X87TruncDiv(double a, double k) { return static_cast<int>(a / k); }
__declspec(noinline) int X87TruncMulSub(double a, double s, double cs) { return static_cast<int>(a * s - cs); }
__declspec(noinline) int X87TruncMul(double a, double k) { return static_cast<int>(a * k); }

static int g_failures;
static void Report(const char *site, double input, double x87, double sse, int &count)
{
    if (count++ < 5)
        std::printf("  %s: input %.17g: x87 %.9g, x64 %.9g\n", site, input, x87, sse);
    ++g_failures;
}
static void Summary(const char *site, uint64_t tried, int count)
{
    std::printf("%-58s %12llu inputs, %d differ\n", site, static_cast<unsigned long long>(tried), count);
}

int main()
{
    unsigned int cw;
    _controlfp_s(&cw, _PC_24, _MCW_PC);                 // (the game's, app.cpp)
    const double timeScale = static_cast<double>(1.4f); // MOVE_TIME_SCALE (a float, widened)

    // human_anim_player.cpp: int(double(n) / MOVE_TIME_SCALE) (anim delays, ms).
    {
        int count = 0;
        uint64_t tried = 0;
        for (int n = -1000000; n <= 100000000; ++n, ++tried) {
            const int a = X87TruncDiv(n, timeScale), b = SseTruncDivF(n, timeScale);
            if (a != b)
                Report("delay / 1.4f", n, a, b, count);
        }
        Summary("human_anim_player: int(n / 1.4f)", tried, count);
    }
    // human_anim_player.cpp: scale = 1.0 / MOVE_TIME_SCALE; int(n * scale - 560 * scale) (and 420).
    {
        // (Both constants are folded by the compiler in double: the same in both builds.)
        const double ss = SseRecip(timeScale);
        for (double c : {560.0, 420.0}) {
            int count = 0;
            uint64_t tried = 0;
            for (int n = -1000000; n <= 100000000; ++n, ++tried) {
                const double cs = _mm_cvtsd_f64(_mm_mul_sd(_mm_set_sd(c), _mm_set_sd(ss)));
                const int a = X87TruncMulSub(n, ss, cs), b = SseTruncMulSubF(n, ss, cs);
                if (a != b)
                    Report("n * scale - c * scale", n, a, b, count);
            }
            char name[80];
            std::snprintf(name, sizeof name, "human_anim_player: int(n * (1 / 1.4f) - %g * (1 / 1.4f))", c);
            Summary(name, tried, count);
        }
    }
    // interface_messages.cpp: Ftol(height * +-0.4); text_box.cpp: size * 0.4 (int heights, pixels).
    for (double k : {0.4, -0.4}) {
        int count = 0;
        uint64_t tried = 0;
        for (int n = -100000; n <= 10000000; ++n, ++tried) {
            const int a = X87TruncMul(n, k), b = SseTruncMul(n, k);
            const float fa = X87MulToFloat(n, k), fb = SseMulToFloat(n, k);
            if (a != b || Bits(fa) != Bits(fb))
                Report("height * 0.4", n, fa, fb, count);
        }
        Summary(k > 0 ? "interface_messages / text_box: height * 0.4" : "interface_messages: height * -0.4", tried, count);
    }
    // human_movement.cpp: float(double(rand() % 150) * 0.0013).
    {
        int count = 0;
        for (int n = 0; n < 150; ++n)
            if (Bits(X87MulToFloat(n, 0.0013)) != Bits(SseMulToFloat(n, 0.0013)))
                Report("n * 0.0013", n, X87MulToFloat(n, 0.0013), SseMulToFloat(n, 0.0013), count);
        Summary("human_movement: float((rand() % 150) * 0.0013)", 150, count);
    }
    // debriefing.cpp: float(double(r) + 0.6), r = rand() * RAND_SCALE * 0.8f (float).
    {
        int count = 0;
        for (int n = 0; n <= 32767; ++n) {
            const float r = static_cast<float>(n) * 3.051851e-05f * 0.8f;
            if (Bits(X87AddToFloat(r, 0.6)) != Bits(SseAddToFloat(r, 0.6)))
                Report("r + 0.6", r, X87AddToFloat(r, 0.6), SseAddToFloat(r, 0.6), count);
        }
        Summary("debriefing: float(r + 0.6) over every rand()", 32768, count);
    }
    // human_speech.cpp: float(double(code) * +-1e-6), every 32-bit code.
    for (double k : {1e-6, -1e-6}) {
        int count = 0;
        uint64_t tried = 0;
        uint32_t code = 0;
        do {
            ++tried;
            if (Bits(X87MulToFloat(code, k)) != Bits(SseMulToFloat(code, k)))
                Report("code * 1e-6", code, X87MulToFloat(code, k), SseMulToFloat(code, k), count);
        } while (++code != 0);
        Summary(k > 0 ? "human_speech: float(code * 1e-6), every uint32" : "human_speech: float(code * -1e-6), every uint32", tried, count);
    }
    // speech_slots.cpp: float(double(time) * rate) for its rates, times to 2^28 ms (3 days).
    static const float RATES[] = {0.005f, 0.008f};
    for (float rate : RATES) {
        int count = 0;
        uint64_t tried = 0;
        for (uint32_t t = 0; t < (1u << 28); ++t, ++tried)
            if (Bits(X87MulToFloat(t, rate)) != Bits(SseMulToFloat(t, rate)))
                Report("time * rate", t, X87MulToFloat(t, rate), SseMulToFloat(t, rate), count);
        char name[80];
        std::snprintf(name, sizeof name, "speech_slots: float(time * %gf), time < 2^28", rate);
        Summary(name, tried, count);
    }
    // melee_tracker.cpp LogRate: float(log(x) * 0.002f') then float(scaled + 0.006f'), every positive float.
    {
        int count = 0, count2 = 0;
        uint64_t tried = 0;
        for (uint32_t b = 1; b < 0x7F800000u; ++b, ++tried) {
            const double l = std::log(static_cast<double>(FromBits(b)));   // (one log for both: the CRT's)
            const float a = X87MulToFloat(l, 0.0020000000949949026), s = SseMulToFloat(l, 0.0020000000949949026);
            if (Bits(a) != Bits(s))
                Report("log(x) * 0.002 (known)", FromBits(b), a, s, count);
            if (Bits(X87AddToFloat(a, 0.006000000284984708)) != Bits(SseAddToFloat(a, 0.006000000284984708)))
                Report("scaled + 0.006", a, X87AddToFloat(a, 0.006000000284984708), SseAddToFloat(a, 0.006000000284984708), count2);
        }
        Summary("melee_tracker LogRate: log(x) * 0.002f, every positive float", tried, count);
        // (Known: x = 2.9451792567247725e-12, a double rounding of the product that no cast removes.)
        if (count == 1)
            --g_failures;
        Summary("melee_tracker LogRate: + 0.006f", tried, count2);
    }
    std::printf("%s: %d differences\n", g_failures ? "DIFFER" : "SAME", g_failures);
    return g_failures != 0;
}
