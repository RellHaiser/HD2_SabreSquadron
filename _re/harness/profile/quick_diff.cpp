// The dialogue subtitles (game/quick_messages.cpp) against the original executable's (0x0048eb70 .. 0x0049015f).
// quick_messages.cpp is compiled into this file; the chunks are real on both sides over data files in memory
// (profile_kit.inc). The text box, the graph, the font manager and the text directory are the test's, logged.
//
// Each round: the two dialogue files (missing, of another version, with bad, unknown and cut-off chunks), then steps over
// every function, the dialogues' lines, the screen and the profile's options poked between. After each step: the answer,
// the calls (the box's rectangle bit by bit), the fields, the dialogues, the files written byte by byte.
//
// Not given (the original crashes, never ends or reads what it never set): a saved "ready" without a box, a text without
// its terminator, a first version or an id too short to be read, a chunk past its parent's end.
// build_quick_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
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

#define INTERFACE_FRAMES 1
#define protected public
#define private public
#include "game/quick_messages.cpp"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

namespace H {

#define TC __attribute__((thiscall))

struct S_OLine {
    int time;
    C_str text;
};
struct S_ODialog {
    int line, id;
    S_OVec<S_OLine> lines;
};
struct S_OMessages {
    uint8_t layer, ready, showing, pad3;
    void *box;                                          // +0x04
    uint8_t style, pad9[3];
    int current, timeLeft;                              // +0x0C
    C_str text;                                         // +0x14
    S_OVec<S_ODialog *> dialogs;                        // +0x18
};
static_assert(sizeof(S_OMessages) == 0x28 && sizeof(S_ODialog) == 0x18, "the original's messages");
S_OMessages *g_orig;
C_QuickMessages *g_port;
C_PlayerProfile *g_player;                              // (the port's; the original's bytes)
uint8_t g_playerBytes[0x100];

struct S_World {
    int width, height, state;
    bool unicode, subtitles;
} g_w;

// ---- the calls ----
int ScrnX()
{
    Log("ScrnX");
    return g_w.width;
}
int ScrnY()
{
    Log("ScrnY");
    return g_w.height;
}
int __stdcall G_ScrnX(void *) { return ScrnX(); }
int __stdcall G_ScrnY(void *) { return ScrnY(); }
int __stdcall G_GetRenderState(void *, int state)
{
    Log("GetRenderState %d", state);
    return g_w.state;
}
void __stdcall G_SetRenderState(void *, int state, int value) { Log("SetRenderState %d %d", state, value); }
void *__cdecl F_AcquireFontManager()
{
    Log("AcquireFontManager");
    return &g_w;
}
// (A box's making and end.)
void BoxRect(const float *rect)
{
    std::string s = "box SetRect";
    for (int k = 0; k < 7; ++k)
        s += " " + FloatText(rect[k]);
    g_log.push_back(s);
}
void BoxText(const C_str &text, int style, int index) { g_log.push_back("box SetText " + Quote(text) + " " + std::to_string(style & 0xFF) + " " + std::to_string(index)); }
void TC O_BoxDelete(void *box, int flags)
{
    Log("box deleted");
    if (flags & 1)
        std::free(box);
}
void TC O_BoxRender(void *) { Log("box Render"); }
void TC O_BoxClear(void *) { Log("box Clear"); }
void TC O_BoxRect(void *, const float *rect) { BoxRect(rect); }
bool TC O_BoxText(void *, const C_str *text, int style, int index)
{
    BoxText(*text, style, index);
    return true;
}
C_str *TC O_TextDirectory(void *, C_str *out)
{
    Log("GetTextDirectory");
    return new (out) C_str("Text\\x\\");
}

}  // namespace H

C_TextBox::C_TextBox()
{
    H::ScrnX();
    H::ScrnY();
    H::F_AcquireFontManager();
}
C_TextBox::~C_TextBox() { H::Log("box deleted"); }
void C_TextBox::UpdateScrollRange() {}
bool C_TextBox::ScrollTo(int) { return true; }
void C_TextBox::Render() { H::Log("box Render"); }
void C_TextBox::Clear() { H::Log("box Clear"); }
void C_TextBox::SetRect(const float *rect) { H::BoxRect(rect); }
bool C_TextBox::SetText(const C_str &text, uint8_t style, int index)
{
    H::BoxText(text, style, index);
    return true;
}
S_TextLine::~S_TextLine() = default;
C_str C_GameProfile::GetTextDirectory()
{
    H::Log("GetTextDirectory");
    return C_str("Text\\x\\");
}

namespace H {

const int IDS[] = {1, 2, 3, 77, 90000000, 90000001, 89999999, -1};
const char *const TEXTS[] = {"", "Hi", "NOSUB", "One NOSUB more", "nosub", "Hello there, all of you", "seven c", "12345678"};
std::string Junk(int n)
{
    std::string s;
    for (; n > 0; --n)
        s += char(I(0, 9));
    return s;
}
std::string TextBytes()
{
    std::string s = P(0.05) ? std::string(size_t(I(900, 998)), 'w') : std::string(Pick(TEXTS));
    s += char(0);
    if (P(0.1))
        s += Junk(P(0.3) ? 1200 : I(1, 9));             // (past the text's end)
    return s;
}
std::string Dialog()
{
    std::string s = Chunk(P(0.96) ? 0x9C7 : 0x9C8, Pod(Pick(IDS)) + (P(0.05) ? Junk(3) : ""));
    if (P(0.97))
        s += Chunk(P(0.97) ? 0x9C8 : 0x9C7, TextBytes());
    if (P(0.1))
        s += Chunk(5, Junk(4));
    return s;
}
std::string DialogFile()
{
    const bool bad = P(0.35);
    const bool versioned = !bad || P(0.8);
    std::string s;
    if (versioned)
        s = Chunk(0x9C5, Pod(bad && P(0.2) ? I(0, 2) : 1));
    for (int n = I(0, 6); n > 0; --n) {
        if (bad && P(0.1))
            s += Chunk(0x9C5, versioned && P(0.5) ? Junk(I(0, 3)) : Pod(1));
        else if (bad && P(0.07))
            s += Chunk(0x9C6, Junk(I(0, 3)));            // (no whole chunk in it)
        else if (bad && P(0.07))
            // (Another chunk: what is in it is read as this one's.)
            return Chunk(0x9C4, s + Chunk(Pick({1, 0x9C7, 0x9C4}), P(0.7) ? Chunk(0x9C5, Pod(1)) + Chunk(0x9C6, Chunk(0x9C7, Pod(Pick(IDS))) + Chunk(0x9C8, TextBytes())) : ""));
        else
            s += Chunk(0x9C6, bad ? Dialog() : Chunk(0x9C7, Pod(Pick(IDS))) + Chunk(0x9C8, TextBytes()));
    }
    if (bad && P(0.15))
        s += Junk(I(1, 5));
    return Chunk(bad && P(0.05) ? 0x9C3 : 0x9C4, s);
}
std::string SaveFile()
{
    std::string s;
    for (int n = I(0, 3); n > 0; --n) {
        const std::string save = Pod(char(1)) + Pod(char(I(0, 1))) + Pod(char(I(0, 5))) + Pod(I(-1, 3)) + Pod(I(-5, 5000));
        s += Chunk(P(0.85) ? 0x1D22 : 0x1D21, P(0.8) ? save : save.substr(0, size_t(I(0, 10))));
    }
    if (P(0.2))
        s += Junk(I(1, 5));
    return Chunk(7, s);
}

void SetWorld(int side, const S_World &w)
{
    g_w = w;
    if (side) {
        g_gameProfile.m_unicodeFont = w.unicode;
        g_gameProfile.m_player = g_player;
        g_player->m_options.subtitles = w.subtitles;
    } else {
        uint8_t *profile = OriginalAt<uint8_t *>(0x008aea0c);
        profile[0x30] = w.unicode;
        Ref<void *>(profile, 0x20) = g_playerBytes;
        g_playerBytes[0x72] = w.subtitles;
    }
}
S_World RandomWorld()
{
    static const int SIZES[][2] = {{640, 480}, {800, 600}, {1024, 768}, {1280, 1024}, {1600, 1200}, {1366, 768}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
    const int k = I(0, 8);
    const bool any = P(0.3);
    return S_World{any ? I(1, 5000) : SIZES[k][0], any ? I(1, 5000) : SIZES[k][1], I(0, 9), P(0.3), P(0.8)};
}

// ---- the snapshot ----
size_t DialogCount(int side) { return side ? g_port->m_dialogs.size() : g_orig->dialogs.Size(); }
void Snap(int side)
{
    const S_OMessages *o = g_orig;
    const C_QuickMessages *p = g_port;
    Log("messages %d ready %d showing %d box %d style %d current %d left %d", side ? p->m_layer : o->layer, side ? p->m_ready : o->ready,
        side ? p->m_showing : o->showing, (side ? static_cast<void *>(p->m_box) : o->box) != nullptr, side ? p->m_style : o->style,
        side ? p->m_current : o->current, side ? p->m_timeLeft : o->timeLeft);
    g_log.push_back("text " + Quote(side ? p->m_text : o->text));
    for (size_t k = 0; k < DialogCount(side); ++k) {
        std::string s = "dialog ";
        if (side) {
            const S_QuickDialog &d = *p->m_dialogs[k];
            s += std::to_string(d.id) + " line " + std::to_string(d.line);
            for (const S_QuickDialog::S_Line &l : d.lines)
                s += " " + std::to_string(l.time) + " " + Quote(l.text);
        } else {
            const S_ODialog &d = *o->dialogs.first[k];
            s += std::to_string(d.id) + " line " + std::to_string(d.line);
            for (size_t j = 0; j < d.lines.Size(); ++j)
                s += " " + std::to_string(d.lines.first[j].time) + " " + Quote(d.lines.first[j].text);
        }
        g_log.push_back(s);
    }
    SnapFiles();
}

// ---- the steps ----
enum { OP_INIT, OP_DONE, OP_RESET, OP_SHOW, OP_SUBTITLE, OP_DUBBING, OP_UPDATE, OP_RENDER, OP_SAVE, OP_LOAD, OP_TEXT, OP_WORLD, OP_LINES, OP_COUNT };
const int WEIGHTS[OP_COUNT] = {1, 1, 3, 8, 12, 14, 18, 8, 3, 3, 6, 5, 8};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b;
    std::vector<std::pair<int, const char *>> lines;
    S_World world;
};
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    S_Op op{kind, I(0, 99), 0, {}, RandomWorld()};
    op.b = kind == OP_UPDATE ? (P(0.4) ? I(0, 60) : Pick({0, 500, 1000, 1499, 1500, 1501, 5000})) : kind == OP_DUBBING
               ? (P(0.2) ? -1 : P(0.1) ? int(U32()) : P(0.4) ? Pick({0, 1249, 1250, 1251, 1252}) : I(0, 20000))
               : I(0, 99);
    if (kind == OP_LINES)
        for (int n = I(0, 3); n > 0; --n)
            op.lines.push_back({Pick({0, 1, 200, 999, 1000, 1001, 1500, 1501, 4000}), Pick(TEXTS)});
    return op;
}

void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    S_OMessages *os = g_orig;
    C_QuickMessages *ps = g_port;
    const int id = IDS[op.a % 8];
    switch (op.kind) {
    case OP_INIT:
        o ? OThis<void>(0x0048eb70, os, "mission") : ps->Init("mission");
        break;
    case OP_DONE:
        o ? OThis<void>(0x0048ef40, os) : ps->Done();
        break;
    case OP_RESET:
        o ? OThis<void>(0x0048f400, os) : ps->Reset();
        break;
    case OP_SHOW:
        o ? OThis<void>(0x0048ee50, os, op.a % 3 != 0) : ps->ShowSubtitles(op.a % 3 != 0);
        break;
    case OP_SUBTITLE:
        o ? OThis<void>(0x0048f080, os, id) : ps->SetSubtitle(id);
        break;
    case OP_DUBBING:
        o ? OThis<void>(0x0048f180, os, id, op.b) : ps->ShowDubbing(id, op.b);
        break;
    case OP_UPDATE:
        o ? OThis<void>(0x0048f2d0, os, op.b) : ps->Update(op.b);
        break;
    case OP_RENDER:
        if (OriginalHas(0x0048f390))                        // (the server draws none)
            o ? OThis<void>(0x0048f390, os) : ps->Render();
        break;
    case OP_SAVE: {
        C_chunk chunk;
        if (op.a >= 8)
            chunk.Open("saved.sav", true);
        Log("SaveGame -> %d", o ? int(OThis<uint8_t>(0x0048fc50, os, &chunk)) : int(ps->SaveGame(chunk)));
        chunk.Close();
        break;
    }
    case OP_LOAD: {
        if ((o ? os->box : static_cast<void *>(ps->m_box)) == nullptr)
            break;
        C_chunk chunk;
        uint16_t chunkId = 0;
        if (op.a >= 5)
            chunk.Open("load.bin", false);
        chunk.Descend(chunkId);
        Log("LoadGame -> %d", o ? int(OThis<uint8_t>(0x0048fdd0, os, &chunk)) : int(ps->LoadGame(chunk)));
        Log("depth %d at %d", chunk.m_depth, chunk.GetPosition());
        chunk.Close();
        break;
    }
    case OP_TEXT: {
        const char *const text = o ? OThis<const char *>(0x004900e0, os, id) : ps->GetText(id);
        g_log.push_back("GetText " + std::to_string(id) + " -> " + (text ? text : "(null)"));
        break;
    }
    case OP_WORLD:
        SetWorld(side, op.world);
        break;
    case OP_LINES: {
        // A dialogue's lines replaced (the files give one each).
        const size_t n = DialogCount(side);
        if (n == 0)
            break;
        const size_t k = size_t(op.a) % n;
        if (o) {
            S_ODialog &d = *os->dialogs.first[k];
            d.lines.first = static_cast<S_OLine *>(std::calloc(op.lines.size() + 1, sizeof(S_OLine)));
            d.lines.last = d.lines.end = d.lines.first + op.lines.size();
            for (size_t j = 0; j < op.lines.size(); ++j)
                new (&d.lines.first[j]) S_OLine{op.lines[j].first, C_str(op.lines[j].second)};
        } else {
            S_QuickDialog &d = *ps->m_dialogs[k];
            d.lines.clear();
            for (const auto &l : op.lines)
                d.lines.push_back({l.first, C_str(l.second)});
        }
        break;
    }
    default:
        break;
    }
}

void TestRound()
{
    std::map<std::string, std::string> files = {{"load.bin", SaveFile()}};
    if (P(0.97))
        files["Text\\x\\Dialogs.bin"] = DialogFile();
    if (P(0.97))
        files["Text\\x\\Dialogs_DD.bin"] = DialogFile();
    const S_World world = RandomWorld();
    std::vector<S_Op> ops;
    for (int n = I(3, 40); n > 0; --n)
        ops.push_back(RandomOp());
    if (P(0.95))
        ops[0].kind = OP_INIT;
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        SetWorld(side, world);
        if (side) {
            g_port = new C_QuickMessages();
        } else {
            g_orig = static_cast<S_OMessages *>(std::calloc(1, sizeof(S_OMessages)));
            g_orig->current = g_orig->timeLeft = -1;
        }
        Snap(side);
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
            Snap(side);
        }
        // (The destructor; inline in the original's game.)
        Log("-- deleted");
        if (side) {
            delete g_port;
        } else {
            OThis<void>(0x0048ef40, g_orig);
            std::free(g_orig);
        }
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
    ShowLogs(logs[0], logs[1]);
}

void SetUp()
{
    SetUpProfileKit();
    const S_Redirect redirects[] = {
        {0x0048ecd0, reinterpret_cast<const void *>(O_BoxDelete)},     {0x00648200, reinterpret_cast<const void *>(O_BoxRender)},
        {0x00644c80, reinterpret_cast<const void *>(O_BoxClear)},      {0x00644ea0, reinterpret_cast<const void *>(O_BoxRect)},
        {0x006446e0, reinterpret_cast<const void *>(O_BoxText)},       {0x0048fbc0, reinterpret_cast<const void *>(O_TextDirectory)},
        {0x0063df00, reinterpret_cast<const void *>(F_AcquireFontManager)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    g_graphVt[0x18 / 4] = reinterpret_cast<void *>(G_ScrnX);
    g_graphVt[0x1C / 4] = reinterpret_cast<void *>(G_ScrnY);
    g_graphVt[0x74 / 4] = reinterpret_cast<void *>(G_SetRenderState);
    g_graphVt[0x78 / 4] = reinterpret_cast<void *>(G_GetRenderState);
    g_player = static_cast<C_PlayerProfile *>(std::calloc(1, sizeof(C_PlayerProfile)));
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("quick_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Quick";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("quick_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nquick_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
