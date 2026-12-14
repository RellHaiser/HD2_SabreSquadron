// The profile's smaller objects (game/profile_misc.cpp: the item stocks, game.cfg, the HUD option, the debriefing, the
// movies, the diary) against the original executable's (0x006a5a80 .. 0x006a83c0). profile_misc.cpp is compiled into this
// file; the chunks are real on both sides over data files in memory (profile_kit.inc). game.cfg's reader and writer
// (C_ConfigFile) are the test's, logged.
//
// Each round: the six objects, files of their chunks (old, unknown, short ones; cut off in a chunk's header), then steps
// over every function, the fields poked between. After each: the answer, the calls, the objects, the chunk's place, the
// files written byte by byte.
//
// Not given (the original reads what it never set or overruns a buffer): a first type or text too short to be read, a
// value of game.cfg over 99 chars, a chunk past its parent's end, fewer than ten movies. Nor a movie's flag over 1 (a bool in
// the port, the byte itself in the original).
// build_misc_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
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
#include "game/profile_misc.cpp"
#include "ls3d/igraph.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

namespace H {

#define FC __attribute__((fastcall))
#define TC __attribute__((thiscall))

struct S_ODiary {
    uint8_t locked, pad[3];
    S_OVec<int> texts, current;
};
// The original's six objects.
struct S_OAll {
    S_OVec<int *> stock;
    C_str config[3];
    uint8_t hud, pad[3];
    S_OVec<int *> debriefing;
    S_OVec<C_MovieList::S_Movie> movies;
    S_ODiary diary;
};
static_assert(sizeof(S_ODiary) == 0x24 && sizeof(C_GameConfig) == 0xC, "the original's objects");
struct S_PAll {
    C_ItemStock stock;
    C_GameConfig config;
    S_HudOption hud;
    C_Debriefing debriefing;
    C_MovieList movies;
    C_Diary diary;
};
S_OAll *g_orig;
S_PAll *g_port;

// ---- game.cfg ----
std::map<std::string, std::string> g_config;
bool g_configLoads;
bool ConfigLoad(const char *what, const C_str &file)
{
    Log("config %s %s", what, file.c_str());
    return g_configLoads;
}
bool TC O_ConfigLoad(void *, uint32_t rep)
{
    const bool ok = ConfigLoad("Load", reinterpret_cast<C_str &>(rep));
    reinterpret_cast<C_str &>(rep).~C_str();
    return ok;
}
bool TC O_ConfigSave(void *, uint32_t rep)
{
    const bool ok = ConfigLoad("Save", reinterpret_cast<C_str &>(rep));
    reinterpret_cast<C_str &>(rep).~C_str();
    return ok;
}
bool FC F_ConfigSetString(void *, const char *key, const char *value)
{
    Log("config SetString %s '%s'", key, value);
    return true;
}
bool FC F_ConfigGetString(void *, const char *key, char *value)
{
    Log("config GetString %s '%s'", key, value);
    if (!g_config.count(key))
        return false;
    std::strcpy(value, g_config[key].c_str());
    return true;
}
const char *__cdecl F_GetGameDirectory() { return "X:\\Game"; }

}  // namespace H

bool C_ConfigFile::Load(C_str file) { return H::ConfigLoad("Load", file); }
bool C_ConfigFile::Save(C_str file) { return H::ConfigLoad("Save", file); }
bool C_ConfigFile::SetString(const char *key, const char *value) { return H::F_ConfigSetString(this, key, value); }
bool C_ConfigFile::GetString(const char *key, char *value, int) { return H::F_ConfigGetString(this, key, value); }
const char *GetGameDirectory() { return H::F_GetGameDirectory(); }

namespace H {

const char *const CODES[] = {"", "Secret", "SECRET", "secre", "Tester", "x y=z"};
const char *const MOVIES_ASKED[] = {"Intro.bik", "introarctic.BIK", "D_Outro.bik", "none.bik", "Outro2.bik", "D_InFrance1.bik", "IntroCzech.avi", ""};

// ---- the files: two parent chunks, the objects' chunks inside ----
std::string Flags(int n)
{
    std::string s;
    for (int k = 0; k < n; ++k)
        s += char(I(0, 1));
    return s;
}
// Bytes too few for a chunk's header, behind the last chunk.
std::string Cut() { return P(0.2) ? Flags(I(1, 5)) : std::string(); }
std::string StockBytes()
{
    std::string s;
    bool first = true;
    for (int n = I(0, 5); n > 0; --n) {
        const bool other = P(0.07);
        s += Chunk(other ? 0x4D3 : 0x4D2, !first && P(0.1) ? Flags(I(0, 3)) : Pod(P(0.9) ? I(0, 12) : Pick({-1, 60})));
        if (P(0.93))
            s += Pod(P(0.8) ? I(-3, 20) : 0);
        else if (n == 1)
            return s;
        else
            s += Pod(5);
        first = false;
    }
    return s + Cut();
}
std::string DiaryBytes()
{
    std::string s;
    bool read[4] = {};
    for (int n = I(0, 5); n > 0; --n) {
        const int kind = I(0, 4);
        std::string texts;
        for (int k = I(0, 4); k > 0; --k) {
            const bool text = kind == 0 || kind == 1 || P(0.85);
            const bool isShort = text && kind != 1 && kind < 4 && read[kind] && P(0.1);
            texts += Chunk(text ? (kind < 2 && P(0.3) ? I(0, 2) : 0x71) : 0x72, isShort ? Flags(I(0, 3)) : Pod(I(1, 9999)));
            if (text && kind < 4)
                read[kind] = true;
        }
        // (A cut list ends the file; its last text is read again.)
        if (n == 1 && kind < 4 && kind != 1 && read[kind] && P(0.4))
            return s + Chunk(kind == 0 ? 0 : kind == 2 ? 0x6F : 0x70, texts + Flags(I(1, 5)));
        s += Chunk(kind == 0 ? 0 : kind == 1 ? 2 : kind == 2 ? 0x6F : kind == 3 ? 0x70 : Pick({1, 3, 0x71, 0xFFFF}), texts);
    }
    return s + Cut();
}
std::string MovieBytes()
{
    std::string s;
    for (int n = I(0, 4); n > 0; --n) {
        const int id = P(0.85) ? Pick({0x1EC8, 0x1EC9}) : 0x1ECA;
        s += Chunk(id, Flags(id == 0x1EC8 ? (P(0.8) ? 10 : I(0, 12)) : P(0.6) ? 7 : I(0, 20)));
    }
    return s + Cut();
}
std::string HudBytes()
{
    if (P(0.2))
        return Flags(I(0, 5));
    return Chunk(P(0.8) ? 0x1642 : 0x1643, P(0.8) ? Flags(1) : Flags(I(0, 3)));
}
std::string Parents(const std::string &s)
{
    return Chunk(1, Chunk(2, s));
}

// ---- the snapshot ----
std::string PointedInts(const S_OVec<int *> &v)
{
    std::string s;
    for (size_t k = 0; k < v.Size(); ++k)
        s += " " + std::to_string(*v.first[k]);
    return s;
}
template <class V> std::string Ints(const V &v, size_t n)
{
    std::string s;
    for (size_t k = 0; k < n; ++k)
        s += " " + std::to_string(v[k]);
    return s;
}
void Snap(int side)
{
    const S_OAll *o = g_orig;
    const S_PAll *p = g_port;
    g_log.push_back("stock" + (side ? Ints(p->stock.m_counts, p->stock.m_counts.size()) : PointedInts(o->stock)));
    const C_str *config = side ? &p->config.m_cdKey : o->config;
    g_log.push_back("config " + Quote(config[0]) + Quote(config[1]) + Quote(config[2]) + " hud " +
                    std::to_string(side ? Ref<uint8_t>(&p->hud, 0) : o->hud));
    g_log.push_back("debriefing" + (side ? Ints(p->debriefing.m_texts, p->debriefing.m_texts.size()) : PointedInts(o->debriefing)));
    std::string s = "movies";
    for (size_t k = 0; k < (side ? p->movies.m_movies.size() : o->movies.Size()); ++k) {
        const C_MovieList::S_Movie &m = side ? p->movies.m_movies[k] : o->movies.first[k];
        s += " " + std::to_string(Ref<uint8_t>(&m.seen, 0)) + "/" + std::to_string(m.textId) + "/" + m.file;
    }
    g_log.push_back(s);
    g_log.push_back("diary " + std::to_string(side ? Ref<uint8_t>(&p->diary.locked, 0) : o->diary.locked) + " texts" +
                    (side ? Ints(p->diary.m_texts, p->diary.m_texts.size()) : Ints(o->diary.texts.first, o->diary.texts.Size())) + " current" +
                    (side ? Ints(p->diary.m_current, p->diary.m_current.size()) : Ints(o->diary.current.first, o->diary.current.Size())));
    SnapFiles();
}

// ---- the steps ----
enum {
    OP_STOCK_SET, OP_STOCK_ADD, OP_STOCK_TAKE, OP_STOCK_GET, OP_STOCK_RESET, OP_CONFIG_NEW, OP_CONFIG_SAVE, OP_LOCK, OP_UNLOCK, OP_CD_KEY,
    OP_LAST_PROFILE, OP_HUD, OP_DEBRIEF_ADD, OP_DEBRIEF_CLEAR, OP_MOVIES_RESET, OP_MOVIES_SEEN, OP_MOVIES_GET, OP_DIARY_ADD, OP_DIARY_CLEAR,
    OP_DIARY_CLEAR_CURRENT, OP_DIARY_COMMIT, OP_SAVE, OP_LOAD, OP_COUNT
};
const int WEIGHTS[OP_COUNT] = {4, 6, 6, 5, 1, 3, 1, 3, 4, 2, 2, 2, 4, 1, 1, 4, 5, 8, 1, 2, 3, 12, 25};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c;
    std::string code;
    const char *movie;
};
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    return S_Op{kind, I(0, 99), I(0, 99), P(0.9) ? I(-5, 20) : Pick({0, INT32_MAX, INT32_MIN}), Pick(CODES), Pick(MOVIES_ASKED)};
}
#define B(x) int((x) & 0xFF)
// A string given by value: the callee frees it.
uint32_t Give(const std::string &text)
{
    uint32_t rep;
    new (&rep) C_str(text.c_str());
    return rep;
}

void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    S_OAll *os = g_orig;
    S_PAll *ps = g_port;
    const int type = op.b < 5 ? -1 : op.b < 8 ? INT32_MIN : op.b < 12 ? 40 : op.b % 14;
    const char *code = op.code.c_str();
    switch (op.kind) {
    case OP_STOCK_SET:
        o ? OThis<void>(0x006a5cf0, &os->stock, type, op.c) : ps->stock.Set(type, op.c);
        break;
    case OP_STOCK_ADD:
        o ? OThis<void>(0x006a5d70, &os->stock, type, op.c) : ps->stock.Add(type, op.c);
        break;
    case OP_STOCK_TAKE:
        Log("Take %d %d -> %d", type, op.c, o ? OThis<int>(0x006a5df0, &os->stock, type, op.c) : ps->stock.Take(type, op.c));
        break;
    case OP_STOCK_GET: {
        const int at = op.a < 30 ? int(o ? os->stock.Size() : ps->stock.m_counts.size()) - op.a % 2 : type;
        Log("Get %d -> %d", at, o ? OThis<int>(0x006a5f00, &os->stock, at) : ps->stock.Get(at));
        break;
    }
    case OP_STOCK_RESET:
        o ? OThis<void>(0x006a5fa0, &os->stock) : ps->stock.Reset();
        break;
    case OP_CONFIG_NEW:
        if (o) {
            OThis<void>(0x006b67d0, os->config);
            std::memset(static_cast<void *>(os->config), 0, sizeof os->config);
            OThis<void *>(0x006a6370, os->config);
        } else {
            ps->config.~C_GameConfig();
            new (&ps->config) C_GameConfig();
        }
        break;
    case OP_CONFIG_SAVE:
        Log("Save -> %d", o ? B(OThis<uint32_t>(0x006a6250, os->config)) : int(ps->config.Save()));
        break;
    case OP_LOCK:
        Log("SetParentLock -> %d", o ? B(OThis<uint32_t>(0x006a65f0, os->config, Give(op.code))) : int(ps->config.SetParentLock(code)));
        break;
    case OP_UNLOCK:
        Log("ClearParentLock -> %d", o ? B(OThis<uint32_t>(0x006a6670, os->config, Give(op.code))) : int(ps->config.ClearParentLock(code)));
        Log("IsParentLockSet -> %d", o ? B(OThis<uint32_t>(0x006a6780, os->config)) : int(ps->config.IsParentLockSet()));
        break;
    case OP_CD_KEY:
        Log("SetCdKey -> %d", o ? B(OThis<uint32_t>(0x006a67b0, os->config, Give(op.code))) : int(ps->config.SetCdKey(code)));
        break;
    case OP_LAST_PROFILE:
        o ? OThis<void>(0x006a6840, os->config, Give(op.code)) : ps->config.SetLastProfile(code);
        break;
    case OP_HUD:
        (o ? os->hud : Ref<uint8_t>(&ps->hud, 0)) = op.b & 1;
        break;
    case OP_DEBRIEF_ADD:
        o ? OThis<void>(0x006a6c10, &os->debriefing, op.b) : ps->debriefing.AddText(op.b);
        break;
    case OP_DEBRIEF_CLEAR:
        o ? OThis<void>(0x006a6bb0, &os->debriefing) : ps->debriefing.Clear();
        break;
    case OP_MOVIES_RESET:
        o ? OThis<void>(0x006a6de0, &os->movies) : ps->movies.Reset();
        break;
    case OP_MOVIES_SEEN:
        Log("SetSeen %s -> %d", op.movie,
            o ? B(OThis<uint32_t>(0x006a70e0, &os->movies, op.movie, int(op.b & 1))) : int(ps->movies.SetSeen(op.movie, op.b & 1)));
        break;
    case OP_MOVIES_GET: {
        const int index = op.c < 0 ? op.c : op.b % 20;
        int text = 77;
        C_str file("before");
        const int ok = o ? B(OThis<uint32_t>(0x006a7600, &os->movies, index, &text, &file)) : int(ps->movies.Get(index, &text, &file));
        Log("Get %d -> %d %d %s", index, ok, text, file.c_str());
        Log("IsSeen -> %d", o ? B(OThis<uint32_t>(0x006a7660, &os->movies, index)) : int(ps->movies.IsSeen(index)));
        break;
    }
    case OP_DIARY_ADD:
        if (op.a < 20)
            (o ? os->diary.locked : Ref<uint8_t>(&ps->diary, 0)) = op.a < 5;
        o ? OThis<void>(0x006a7ad0, &os->diary, op.b) : ps->diary.AddText(op.b);
        break;
    case OP_DIARY_CLEAR:
        o ? OThis<void>(0x006a7a90, &os->diary) : ps->diary.Clear();
        break;
    case OP_DIARY_CLEAR_CURRENT:
        o ? OThis<void>(0x006a8390, &os->diary) : ps->diary.ClearCurrent();
        break;
    case OP_DIARY_COMMIT:
        o ? OThis<void>(0x006a7c80, &os->diary) : ps->diary.CommitCurrent();
        break;
    case OP_SAVE: {
        C_chunk chunk;
        if (op.a >= 8)
            chunk.Open("saved.sav", true);
        chunk.Begin(9);
        int ok = 1;
        switch (op.b % 4) {
        case 0: ok = o ? B(OThis<uint32_t>(0x006a5a80, &os->stock, &chunk)) : int(ps->stock.SaveGame(chunk)); break;
        case 1: ok = o ? B(OThis<uint32_t>(0x006a68c0, &os->hud, &chunk)) : int(ps->hud.SaveGame(chunk)); break;
        case 2: o ? OThis<void>(0x006a7150, &os->movies, &chunk) : ps->movies.Save(chunk); break;
        default: ok = o ? B(OThis<uint32_t>(0x006a7ce0, &os->diary, &chunk)) : int(ps->diary.SaveGame(chunk)); break;
        }
        Log("Save %d -> %d", op.b % 4, ok);
        chunk.Close();
        break;
    }
    case OP_LOAD: {
        static const char *const names[] = {"stock.bin", "hud.bin", "movies.bin", "diary.bin"};
        C_chunk chunk;
        uint16_t id = 0;
        if (op.a >= 5)
            chunk.Open(names[op.b % 4], false);
        chunk.Descend(id);
        chunk.Descend(id);
        int ok = 1;
        switch (op.b % 4) {
        case 0: ok = o ? B(OThis<uint32_t>(0x006a5b60, &os->stock, &chunk)) : int(ps->stock.LoadGame(chunk)); break;
        case 1: ok = o ? B(OThis<uint32_t>(0x006a69c0, &os->hud, &chunk)) : int(ps->hud.LoadGame(chunk)); break;
        case 2: o ? OThis<void>(0x006a7370, &os->movies, &chunk) : ps->movies.Load(chunk); break;
        default: ok = o ? B(OThis<uint32_t>(0x006a7f30, &os->diary, &chunk)) : int(ps->diary.LoadGame(chunk)); break;
        }
        Log("Load %d -> %d depth %d at %d", op.b % 4, ok, chunk.m_depth, chunk.GetPosition());
        chunk.Close();
        break;
    }
    default:
        break;
    }
}

void TestRound()
{
    const std::map<std::string, std::string> files = {{"stock.bin", Parents(StockBytes())}, {"hud.bin", Parents(HudBytes())},
                                                      {"movies.bin", Parents(MovieBytes())}, {"diary.bin", Parents(DiaryBytes())}};
    g_configLoads = P(0.8);
    g_config.clear();
    for (const char *key : {"LASTPROFIL", "PARENTLOC", "NETCDKEY"})
        if (P(0.8))
            g_config[key] = P(0.1) ? std::string(99, 'k') : std::string(Pick(CODES));
    std::vector<S_Op> ops;
    for (int n = I(3, 25); n > 0; --n)
        ops.push_back(RandomOp());
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        if (side)
            g_port = new S_PAll();
        else {
            g_orig = static_cast<S_OAll *>(std::calloc(1, sizeof(S_OAll)));
            OThis<void *>(0x006a5f30, &g_orig->stock);
            OThis<void *>(0x006a6370, g_orig->config);
            OThis<void *>(0x006b62b0, &g_orig->debriefing);
            OThis<void *>(0x006b6130, &g_orig->movies);
            OThis<void *>(0x006b6040, &g_orig->diary);
        }
        Snap(side);
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
            Snap(side);
        }
        if (side)
            delete g_port;
        else {
            OThis<void>(0x006a5f50, &g_orig->stock);
            OThis<void>(0x006b67d0, g_orig->config);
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
        {0x006e9600, reinterpret_cast<const void *>(O_ConfigLoad)},       {0x006e9880, reinterpret_cast<const void *>(O_ConfigSave)},
        {0x006e9a60, reinterpret_cast<const void *>(F_ConfigSetString)},  {0x006e9e40, reinterpret_cast<const void *>(F_ConfigGetString)},
        {0x006e92a0, reinterpret_cast<const void *>(F_GetGameDirectory)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("misc_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Misc";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("misc_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nmisc_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
