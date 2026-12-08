// The menus' mouse cursor (game/cursor.cpp) against the original executable's (0x0066a2f0 .. 0x0066ad63). cursor.cpp is
// compiled into this file; the graph (the mouse, the textures, the drawing), the scene and the frame are the test's on
// both sides, logged.
//
// Each round: a screen, the cursor's last place (or none), the scene's "CURZOR" and the texture there or not, then steps:
// Acquire, Release, Update (the mouse moved, its wheel, its buttons), Draw, Pick, the queries, SetDelay, SetClicksOff.
// After each step: the answer, every call with its arguments (the quad drawn bit by bit), the cursor's fields, its place.
//
// Not given: a screen without a size (a division by zero), a cursor used after its last Release.
// build_cursor_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
// round's logs), HD2_INTERFACE_ECHO, HD2_INTERFACE_FIRST_CHANCE.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#define protected public
#define private public
#include "game/cursor.cpp"
#include "common/c_str.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"

namespace H {

#define TC __attribute__((thiscall))

struct S_World {
    int width, height;
    bool frame;
    HRESULT texture;
    float x, y;
    int mouseX, mouseY;
} g_w;
struct S_Mouse {
    int dx, dy, wheel;
    uint32_t buttons;
} g_mouse;
I3D_frame *g_hit;
void *g_sceneVt2[80];                                   // (the kit's is too short for IntersectFrame's slot)
S_Fake g_texture;
void *g_textureVt[16];

uint32_t __stdcall T_Release(void *) { Log("texture Release"); return 0; }
void __stdcall T_Other(void *) { Log("texture other slot"); }
int __stdcall G_ScrnX(void *) { Log("ScrnX"); return g_w.width; }
int __stdcall G_ScrnY(void *) { Log("ScrnY"); return g_w.height; }
HRESULT __stdcall G_LoadTexture(void *, const char *name, const char *alpha, uint32_t mode, void **out)
{
    Log("LoadTexture %s %d %x -> %lx", name, alpha == nullptr, mode, g_w.texture);
    *out = &g_texture;
    return g_w.texture;
}
void __stdcall G_SetTexture(void *, void *texture, int stage) { Log("SetTexture %d %d", texture == &g_texture, stage); }
bool __stdcall G_BeginScene(void *) { Log("BeginScene"); return true; }
void __stdcall G_EndScene(void *) { Log("EndScene"); }
void __stdcall G_SetViewport(void *, const S_IGraphViewport &v) { g_log.push_back("SetViewport " + Hex(Raw(&v, 0x18))); }
void __stdcall G_Draw(void *, int kind, int count, const void *vertices, int transformed)
{
    Log("DrawPrimitives %d %d %d", kind, count, transformed);
    g_log.push_back(Hex(Raw(vertices, 0x80)));
}
int __stdcall G_DeltaX(void *) { Log("GetMouseDeltaX"); return g_mouse.dx; }
int __stdcall G_DeltaY(void *) { Log("GetMouseDeltaY"); return g_mouse.dy; }
int __stdcall G_Wheel(void *) { Log("GetMouseWheel"); return g_mouse.wheel; }
int __stdcall G_SetMouse(void *, int x, int y) { Log("SetMousePos %d %d", x, y); return 0; }
int __stdcall G_MouseX(void *) { Log("GetMouseX"); return g_w.mouseX; }
int __stdcall G_MouseY(void *) { Log("GetMouseY"); return g_w.mouseY; }
uint32_t __stdcall G_Buttons(void *) { Log("GetMouseButtons"); return g_mouse.buttons; }
void *__stdcall S_Intersect(void *scene, const S_vector &from, const S_vector &dir, void *frame, void *info, uint32_t flags, int a, int b, int c)
{
    Log("%s IntersectFrame %s, %s %s %d %x %d %d %d -> %s", Name(scene).c_str(), VecText(from).c_str(), VecText(dir).c_str(), Name(frame).c_str(),
        info != nullptr, flags, a, b, c, Name(g_hit).c_str());
    return g_hit;
}
I3D_frame *FindFrame(const char *) { return g_w.frame ? FrameAt(0) : nullptr; }

// ---- the steps ----
enum { OP_ACQUIRE, OP_RELEASE, OP_UPDATE, OP_DRAW, OP_PICK, OP_QUERY, OP_DELAY, OP_CLICKS, OP_COUNT };
const int WEIGHTS[OP_COUNT] = {3, 3, 40, 4, 25, 12, 2, 2};
int g_opCounts[OP_COUNT], g_clicks, g_doubles;
struct S_Op {
    int kind, a, time;
    S_Mouse mouse;
};
uint32_t g_lastButtons;
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    S_Mouse m{};
    if (P(0.4)) {
        m.dx = P(0.1) ? I(-3000, 3000) : I(-40, 40);
        m.dy = P(0.1) ? I(-3000, 3000) : P(0.2) ? 0 : I(-40, 40);
    }
    if (P(0.1))
        m.wheel = I(-3, 3) * 120;
    if (P(0.5))
        g_lastButtons = P(0.5) ? 0 : uint32_t(P(0.9) ? I(0, 3) : I(0, 31));
    m.buttons = g_lastButtons;
    return S_Op{kind, I(0, 99), P(0.1) ? Pick({0, 399, 400, 401, 500}) : I(0, 220), m};
}

void Run(int side, const S_Op &op, int &refs)
{
    const bool o = side == 0;
    void *&slot = o ? *OriginalAt<void **>(0x008ae558) : reinterpret_cast<void *&>(g_cursor);
    void *const c = slot;
    C_Cursor *const p = static_cast<C_Cursor *>(c);
    if (op.kind != OP_ACQUIRE && !c)
        return;
    g_opCounts[op.kind] += side;
    switch (op.kind) {
    case OP_ACQUIRE: {
        void *const got = o ? OFast<void *>(0x0066a9e0, static_cast<void *>(&g_scene)) : C_Cursor::Acquire(reinterpret_cast<I3D_scene *>(&g_scene));
        Log("Acquire -> %d", got == nullptr ? 0 : got == slot ? 1 : 2);
        refs += got != nullptr;
        break;
    }
    case OP_RELEASE:
        o ? OFast<void>(0x0066aa80, c) : p->Release();
        --refs;
        break;
    case OP_UPDATE:
        g_mouse = op.mouse;
        Log("Update -> %d", o ? int(OThis<uint8_t>(0x0066a520, c, op.time)) : int(p->Update(op.time)));
        if (slot && side) {
            g_clicks += p->IsClicked();
            g_doubles += p->IsDoubleClicked();
        }
        break;
    case OP_DRAW:
        o ? OFast<void>(0x0066ab70, c) : p->Draw();
        break;
    case OP_PICK:
        // (The same control mostly: the clicks.)
        g_hit = op.a < 15 ? nullptr : FrameAt(op.a < 80 ? 1 : 2 + op.a % 3);
        Log("Pick -> %x", o ? OThis<uint32_t>(0x0066aac0, c, &g_scene, FrameAt(5))
                            : p->Pick(reinterpret_cast<I3D_scene *>(&g_scene), FrameAt(5)));
        break;
    case OP_QUERY: {
        const uint32_t b = op.a < 40 ? 0 : uint32_t(op.a & 31);
        Log("buttons %x: %d %d %d %d", b, o ? int(OThis<uint8_t>(0x0066a3a0, c, b)) : int(p->IsButtonDown(b)),
            o ? int(OThis<uint8_t>(0x0066a380, c, b)) : int(p->WasButtonDown(b)), o ? int(OThis<uint8_t>(0x0066a3c0, c, b)) : int(p->IsPressed(b)),
            o ? int(OThis<uint8_t>(0x0066a3f0, c, b)) : int(p->IsReleased(b)));
        S_vector v(7, 7, 7), m(7, 7, 7);
        o ? OThis<void>(0x0066a420, c, &v) : p->GetPosition(&v);
        o ? OThis<void>(0x0066a450, c, &m) : p->GetMove(&m);
        float s[3] = {7, 7, 7};
        float *const x = op.a & 1 ? &s[0] : nullptr, *const y = op.a & 2 ? &s[1] : nullptr, *const down = op.a & 4 ? &s[2] : nullptr;
        o ? OThis<void>(0x0066a480, c, x, y, down) : p->GetScreenPosition(x, y, down);
        Log("place %s, %s, %x %x %x", VecText(v).c_str(), VecText(m).c_str(), Bits(s[0]), Bits(s[1]), Bits(s[2]));
        Log("moved %d wheel %d %s", o ? int(OFast<uint8_t>(0x0066a2f0, c)) : int(p->HasMoved()),
            o ? int(OFast<uint8_t>(0x0066a330, c)) : int(p->HasWheel()), FloatText(o ? OFast<float>(0x0066a320, c) : p->GetWheel()).c_str());
        // (Read inline by the original's callers: their places checked.)
        if (!o)
            CHECK(p->GetStillTime() == Ref<int>(c, 0x40) && p->GetHoveredId() == Ref<uint32_t>(c, 0x34) &&
                      p->IsClicked() == Ref<bool>(c, 0x49) && p->IsDoubleClicked() == Ref<bool>(c, 0x4A), "the inline getters");
        break;
    }
    case OP_DELAY: {
        const int delay = op.a < 50 ? 200 : op.a - 60;
        o ? OThis<void>(0x0066ab50, c, delay) : p->SetDelay(delay);
        break;
    }
    case OP_CLICKS:
        o ? OThis<void>(0x0066ab60, c, (op.a & 1) != 0) : p->SetClicksOff(op.a & 1);
        break;
    default:
        break;
    }
}

void Snap(int side, int refs)
{
    const void *const c = side ? g_cursor : *OriginalAt<void **>(0x008ae558);
    const float x = side ? g_cursorX : *OriginalAt<float *>(0x00840668), y = side ? g_cursorY : *OriginalAt<float *>(0x0084066c);
    Log("at %s %s", FloatText(x).c_str(), FloatText(y).c_str());
    CHECK((c != nullptr) == (refs != 0), "side %d: the cursor there with %d references", side, refs);
    if (!c)
        return;
    // (+0x20 the texture, compared as there or not; +0x4B padding.)
    g_log.push_back("cursor " + Hex(Raw(static_cast<const uint8_t *>(c) + 4, 0x1C)) + (Ref<void *>(c, 0x20) == &g_texture ? " texture " : " none ") +
                    Hex(Raw(static_cast<const uint8_t *>(c) + 0x24, 0x27)) + " " + Hex(Raw(static_cast<const uint8_t *>(c) + 0x4C, 8)));
}

void TestRound()
{
    g_w.width = P(0.5) ? Pick({640, 800, 1024, 1280, 1920}) : I(1, 4000);
    g_w.height = P(0.5) ? Pick({480, 600, 768, 1024, 1080}) : I(1, 3000);
    g_w.frame = P(0.95);
    g_w.texture = P(0.95) ? Pick({0L, 1L}) : Pick({-1L, long(0x80004005)});
    g_w.x = P(0.3) ? -1.0f : P(0.5) ? F(0, float(g_w.width)) : float(I(0, g_w.width));
    g_w.y = P(0.3) ? -1.0f : P(0.5) ? F(0, float(g_w.height)) : float(I(0, g_w.height));
    g_w.mouseX = I(0, g_w.width);
    g_w.mouseY = I(0, g_w.height);
    for (int i = 0; i < FRAMES; ++i) {
        RandomFrame(i);
        Ref<uint32_t>(g_arena.frames[i], 0xEC) = i == 4 ? 0 : 0x4100000u + uint32_t(i);
    }
    g_lastButtons = 0;
    const S_Mouse start{I(-40, 40), I(-40, 40), I(-1, 1) * 120, 0};
    std::vector<S_Op> ops;
    ops.push_back(S_Op{OP_ACQUIRE, 0, 0, {}});
    for (int n = I(5, 60); n > 0; --n)
        ops.push_back(RandomOp());
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        g_mouse = start;
        int refs = 0;
        if (side) {
            g_cursorX = g_w.x;
            g_cursorY = g_w.y;
            std::memset(g_cursorQuad, 0, sizeof g_cursorQuad);
        } else {
            *OriginalAt<float *>(0x00840668) = g_w.x;
            *OriginalAt<float *>(0x0084066c) = g_w.y;
            std::fill_n(OriginalAt<volatile uint8_t *>(0x008ae4d8), 0x80, uint8_t(0));
        }
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op, refs);
            Snap(side, refs);
        }
        while (refs > 0) {
            Run(side, S_Op{OP_RELEASE, 0, 0, {}}, refs);
            Snap(side, refs);
        }
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
    ShowLogs(logs[0], logs[1]);
}

void SetUp()
{
    static_assert(sizeof(C_Cursor) == 0x54 && sizeof(S_IGraphViewport) == 0x18, "the original's layouts");
    // The variables' first values.
    CHECK(g_cursorX == *OriginalAt<float *>(0x00840668) && g_cursorY == *OriginalAt<float *>(0x0084066c), "the cursor's first place");
    SetUpProfileKit();
    g_findFrame = FindFrame;
    g_texture.vt = g_textureVt;
    for (void *&s : g_textureVt)
        s = reinterpret_cast<void *>(T_Other);
    g_textureVt[0] = reinterpret_cast<void *>(T_Release);
    std::copy(std::begin(g_sceneVt), std::end(g_sceneVt), g_sceneVt2);
    std::fill(std::begin(g_sceneVt2) + 64, std::end(g_sceneVt2), reinterpret_cast<void *>(SC_Other));
    g_scene.vt = g_sceneVt2;
    g_sceneVt2[0x104 / 4] = reinterpret_cast<void *>(S_Intersect);
    const struct {
        int at;
        void *to;
    } slots[] = {{0x18, reinterpret_cast<void *>(G_ScrnX)},       {0x1C, reinterpret_cast<void *>(G_ScrnY)},
                 {0x3C, reinterpret_cast<void *>(G_LoadTexture)}, {0x44, reinterpret_cast<void *>(G_SetTexture)},
                 {0x68, reinterpret_cast<void *>(G_BeginScene)},  {0x6C, reinterpret_cast<void *>(G_EndScene)},
                 {0x7C, reinterpret_cast<void *>(G_SetViewport)}, {0x88, reinterpret_cast<void *>(G_Draw)},
                 {0xEC, reinterpret_cast<void *>(G_DeltaX)},      {0xF0, reinterpret_cast<void *>(G_DeltaY)},
                 {0xF4, reinterpret_cast<void *>(G_Wheel)},       {0xF8, reinterpret_cast<void *>(G_SetMouse)},
                 {0xFC, reinterpret_cast<void *>(G_MouseX)},      {0x100, reinterpret_cast<void *>(G_MouseY)},
                 {0x104, reinterpret_cast<void *>(G_Buttons)}};
    for (const auto &s : slots)
        g_graphVt[s.at / 4] = s.to;
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("cursor_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Cursor";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("cursor_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf(", clicks %d, double %d\ncursor_diff: %d checks, %d failures\n", g_clicks, g_doubles, checks, failures);
    return failures != 0;
}
