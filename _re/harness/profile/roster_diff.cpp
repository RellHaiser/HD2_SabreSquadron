// The soldier roster (game/profile_roster.cpp) against the original executable's (0x0069f9b0 .. 0x006a219b, its destructor
// 0x006b65f0). profile_roster.cpp is compiled into this file; the chunks are real on both sides over data files in memory
// (profile_kit.inc). The texts, the player's directory and the graph's textures are the test's.
//
// Each round: a roster file (soldiers with every chunk the loader knows, the old formats, unknown chunks, chunks too
// short, the file cut behind the last), a usernames.sav (good, missing, or wrong in each of the ways the loader tests),
// the unicode font on or off; then steps over every function. After each: the answer, the calls, the soldiers' fields,
// the rank names, the files written byte by byte.
//
// Not given (the original reads what it never set, overruns a buffer or never ends): a name without its terminator, names
// of over 255 chars together, an old full name of 128 or more, an old stats record or a number too short, a chunk past
// its parent's end, a cut file behind a name.
// build_roster_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
// round's logs), HD2_INTERFACE_ECHO, HD2_INTERFACE_FIRST_CHANCE.
#include <windows.h>

#include <algorithm>
#include <climits>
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
#include "game/profile_roster.cpp"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

namespace H {

constexpr uint32_t O_GAME_PROFILE = 0x008aea0c, O_RANK_NAMES = 0x008ae960, O_ROSTER_TEXTS = 0x008ae900;

// ---- the original's records ----
struct S_OSoldier {
    C_str names[8];                                     // first, last, nick, full, short, custom, face file, texture
    void *faceImage;                                    // +0x20
    int unknown24;
    S_OVec<int> unknown28;
    int unknown38, unknown3C, unknown40, unknown44;
    float stats[9];                                     // +0x48
    int unknown6C;
    uint8_t dead, pad[3];
};
static_assert(sizeof(S_OSoldier) == 0x74, "the original's soldier");
struct S_OStore {
    S_OVec<S_OSoldier *> profiles;
};
S_OStore *g_orig;
C_HumanStore *g_port;

// ---- what the roster calls ----
C_str TextOf(int id)
{
    Log("text %x", id);
    return id % 5 == 0 ? C_str() : C_str(("T" + std::to_string(id)).c_str());
}
C_str Directory()
{
    Log("profile directory");
    return C_str("PlayersProfiles\\Tester\\");
}
C_str *__attribute__((thiscall)) O_TextsGet(void *, C_str *out, int id) { return new (out) C_str(TextOf(id)); }
C_str *__attribute__((thiscall)) O_GetProfileDirectory(void *self, C_str *out)
{
    if (self != OriginalAt<void *>(O_GAME_PROFILE))
        Log("GetProfileDirectory of another");
    return new (out) C_str(Directory());
}

// The images: each side's counted alike.
struct S_Image {
    void **vt;
    int number, refs;
};
void *g_imageVt[16];
std::vector<S_Image *> g_images;
uint32_t __stdcall IM_Release(S_Image *image)
{
    Log("image %d Release", image->number);
    return uint32_t(--image->refs);
}
void __stdcall IM_Other(S_Image *) { Log("image other slot"); }
HRESULT __stdcall G_LoadTexture(void *, const char *file, const char *alpha, uint32_t mode, void **out)
{
    const size_t n = std::strlen(file);
    S_Image *image = new S_Image{g_imageVt, int(g_images.size()), 1};
    g_images.push_back(image);
    *out = image;                                       // (also where it fails: the roster clears it)
    const HRESULT result = n % 4 == 1 ? -1 : n % 4 == 2 ? 1 : 0;
    Log("LoadTexture %s %s %u -> %ld image %d", file, alpha, mode, result, image->number);
    return result;
}
std::string ImageText(const void *p) { return p ? "image " + std::to_string(static_cast<const S_Image *>(p)->number) : "none"; }

}  // namespace H

C_str C_GameTexts::Get(int id) const { return H::TextOf(id); }
C_str C_GameProfile::GetProfileDirectory() { return H::Directory(); }
bool IsLegalUtf8Range(const uint8_t *begin, const uint8_t *end)
{
    return (H::OFast<uint32_t>(0x0064d3d0, begin, end) & 0xFF) != 0;   // (text_box.cpp's: the original's on both sides)
}

namespace H {

void SetUnicode(bool on)
{
    OriginalAt<uint8_t *>(O_GAME_PROFILE)[0x30] = on;
    g_gameProfile.m_unicodeFont = on;
}

// ---- the snapshot ----
std::string Soldier(int side, int index)
{
    const S_OSoldier *o = side ? nullptr : g_orig->profiles.first[index];
    const S_SoldierProfile *p = side ? g_port->m_profiles[size_t(index)] : nullptr;
    if (!o && !p)
        return "null";
    std::string s = "soldier " + std::to_string(index);
    const C_str *const names[8] = {p ? &p->firstName : &o->names[0], p ? &p->lastName : &o->names[1], p ? &p->nickname : &o->names[2],
                                   p ? &p->fullName : &o->names[3], p ? &p->shortName : &o->names[4], p ? &p->customName : &o->names[5],
                                   p ? &p->faceFile : &o->names[6], p ? &p->faceTexture : &o->names[7]};
    for (const C_str *n : names)
        s += " " + Quote(*n);
    s += " " + ImageText(p ? static_cast<const void *>(p->faceImage) : o->faceImage);
    for (int v : {p ? p->unknown24 : o->unknown24, p ? p->unknown38 : o->unknown38, p ? p->unknown3C : o->unknown3C,
                  p ? p->unknown40 : o->unknown40, p ? p->unknown44 : o->unknown44, p ? p->unknown6C : o->unknown6C,
                  p ? int(p->dead) : int(o->dead)})
        s += " " + std::to_string(v);
    s += " stats";
    for (int k = 0; k < 9; ++k)
        s += " " + FloatText(p ? p->stats[k] : o->stats[k]);
    s += " list";
    const size_t n = p ? p->unknown28.size() : o->unknown28.Size();
    for (size_t k = 0; k < n; ++k)
        s += " " + std::to_string(p ? p->unknown28[k] : o->unknown28.first[k]);
    return s;
}
int Count(int side) { return side ? g_port->GetCount() : int(g_orig->profiles.Size()); }
void Snap(int side)
{
    for (int k = 0; k < Count(side); ++k)
        g_log.push_back(Soldier(side, k));
    const S_RankName *ranks = side ? g_rankNames : OriginalAt<S_RankName *>(O_RANK_NAMES);
    std::string s = "ranks";
    for (int k = 0; k < 8; ++k)
        s += " " + std::to_string(ranks[k].textId) + "/" + std::to_string(ranks[k].textId2) + Quote(ranks[k].name) + Quote(ranks[k].name2);
    g_log.push_back(s);
    SnapFiles();
}

// ---- the files ----
const char *const NAMES[] = {"", "", "John", "Gary", "O'Brien", "Bristol", "S\xC3\xAD" "mon", "S\xEDmon", "\xED", "\xED\xED" "a", "M\xFCller",
                             "a\xE9\xED", "\x7F\x80", "\x7F", "\xC3", "x", "Two Names", "(odd)", "100%s", "\xE3\x81\x82\xE3\x81\x84",
                             "A rather long name that still fits in the buffers of the game, eighty chars"};
const char *const FULL_NAMES[] = {"", "John", "John Smith", "John (Jack) Smith", "John(Jack)Smith", "John (Jack)", "(Jack) Smith", "(Jack)",
                                  "John (Jack", "John Jack) Smith", "John)Smith", ")(", ") (", "( )", "a (b c) d e", "John  Smith", " ",
                                  "John (J)  Smith", "a(b", "(", ")", "x) y"};
const char *const FACES[] = {"", "x_f_001.bmp", "X_F_012.BMP", "faces\\X_f_7.tga", "x_f_", "x_fc_a.bmp", "y.bmp", "x_f_x_f_2", "ax_f_3b"};
std::string NameText() { return Pick(NAMES); }
std::string Z(const std::string &s) { return s + std::string(1, '\0') + (P(0.05) ? "behind" + std::string(1, '\0') : std::string()); }
float Stat() { return P(0.3) ? Pick({0.0f, 100.0f, 99.5f, 800.0f, 97.0f, 50.0f, 33.333332f}) : P(0.5) ? float(I(0, 110)) : F(-20, 130); }

std::string Ints(int n)
{
    std::string s;
    for (int k = 0; k < n; ++k)
        s += Pod(P(0.1) ? int(U32()) : I(0, 120));
    return s;
}
// A soldier chunk of one kind; `text`: it ends with a text (or a number the original would read unset when cut).
std::string SoldierChunk(int kind)
{
    switch (kind) {
    case 0: return Chunk(0x2396, Z(NameText()));
    case 1: return Chunk(0x23A0, Z(NameText()));
    case 2: return Chunk(0x23AA, Z(NameText()));
    case 3: return Chunk(0x238C, Z(Pick(FULL_NAMES)));
    case 4: return Chunk(0x23F0, Z(Pick(FACES)));
    case 5: return Chunk(0x24B8, Ints(18 + (P(0.1) ? 2 : 0)));
    case 6: return Chunk(0x2648, Ints(19 + (P(0.1) ? 2 : 0)));
    case 7: return Chunk(0x26DE, Ints(1));
    case 8: return Chunk(0x26F3, Ints(1));
    case 9: return Chunk(0x26F4, Ints(1));
    case 10: return Chunk(0x26F5, Ints(P(0.1) ? 2 : 1));
    case 11: return Chunk(0x26FC, Ints(1));
    case 12: {
        std::string s = Pod(I(-1, 5));
        for (int k = 0; k < 9; ++k)
            s += Pod(Stat());
        return Chunk(0x26AD, P(0.1) ? s.substr(0, size_t(I(0, 39))) : s);
    }
    case 13: return Chunk(0x26AC, Ints(P(0.15) ? I(0, 9) : 10));
    default: return Chunk(0x2580, P(0.12) ? Ints(1) : Ints(1) + Pod(uint32_t(P(0.5))));
    }
}
std::string RosterFile(bool *cut)
{
    std::string soldiers;
    const int count = P(0.08) ? 0 : I(1, 5);
    *cut = false;
    for (int k = 0; k < count; ++k) {
        std::string s;
        const bool whole = P(0.4);
        if (whole)
            for (int kind : {0, 1, 2, 4, 7, 8, 9, 10, 12, 11, 11, 14})
                s += SoldierChunk(kind);
        else
            for (int n = I(0, 9); n > 0; --n)
                s += SoldierChunk(I(0, 14));
        // (An unknown chunk is entered and not left: only as the soldier's last.)
        if (P(0.1)) {
            std::string inner;
            for (int n = I(0, 3); n > 0; --n)
                inner += SoldierChunk(I(0, 14));
            s += Chunk(Pick({0x26AE, 0x2649, 0x26F6, 0x1, 0x2397, 0x23AB, 0x2581, 0x26FD, 0x23F1, 0x26DD}), inner);
        } else if (k == count - 1 && P(0.2)) {
            // The file ends in the next chunk's header: the last id stays.
            s += SoldierChunk(Pick({12, 13, 14, 5, 6})) + std::string(size_t(I(1, 5)), 'x');
            *cut = true;
        }
        soldiers += Chunk(P(0.9) ? 9000 : I(0, 0xFFFF), s);
    }
    return Chunk(I(0, 0xFFFF), soldiers);
}
std::string UserNames()
{
    std::string s;
    for (int n = I(0, 4); n > 0; --n)
        s += Chunk(P(0.08) ? Pick({5, 6, 0xFFFF, 0x29A}) : I(0, 3), Chunk(P(0.94) ? 0x23B4 : 0x23B5, Z(NameText())));
    return Chunk(P(0.93) ? 0x29A : 0x29B, s) + (P(0.1) ? "tail" : "");
}

// ---- the steps ----
enum {
    OP_LOAD_GAME, OP_LOAD, OP_RELOAD, OP_CLEAR, OP_ADD, OP_SAVE_GAME, OP_LOAD_NAMES, OP_SAVE_NAMES, OP_CUSTOM, OP_UPDATE_NAMES, OP_FACE,
    OP_FIX, OP_IMAGE, OP_LIST, OP_GET, OP_STATS, OP_POKE, OP_UNICODE, OP_SOLDIER_LOAD, OP_COUNT
};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c;
    float f;
    std::string text;
};
S_Op RandomOp()
{
    static const int WEIGHTS[OP_COUNT] = {5, 5, 3, 2, 8, 12, 7, 10, 12, 4, 6, 5, 4, 8, 5, 14, 12, 3, 5};
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    S_Op op{kind, P(0.1) ? Pick({-1, 5, 6, 100, INT_MIN, INT_MAX}) : I(0, 4), I(0, 15), int(U32()), Stat(), NameText()};
    if (kind == OP_FACE || (kind == OP_POKE && op.b == 6))
        op.text = Pick(FACES);
    return op;
}
void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    const int count = Count(side);
    const bool known = op.a >= 0 && op.a < count;
    S_OSoldier *os = o && known ? g_orig->profiles.first[op.a] : nullptr;
    S_SoldierProfile *ps = !o && known ? g_port->m_profiles[size_t(op.a)] : nullptr;
    g_opCounts[op.kind] += side;
    const C_str text(op.text.c_str());
    switch (op.kind) {
    case OP_LOAD_GAME: {
        C_chunk chunk;
        uint16_t id = 0;
        if (op.b != 0) {
            chunk.Open(op.b == 1 ? "empty.bin" : "roster.bin", false);
            chunk.Descend(id);
        }
        const bool ok = o ? (OThis<uint32_t>(0x006a1e10, g_orig, &chunk) & 0xFF) != 0 : g_port->LoadGame(chunk);
        Log("LoadGame -> %d depth %d at %d", ok, chunk.m_depth, chunk.GetPosition());
        chunk.Close();
        break;
    }
    case OP_LOAD: {
        const C_str file(op.b < 2 ? "missing.def" : op.b < 4 ? "empty.bin" : "roster.bin");
        // (The C_str by value: the original's callee destroys it.)
        uint32_t ok;
        if (o) {
            alignas(4) uint32_t copy;
            new (&copy) C_str(file);
            ok = OThis<uint32_t>(0x006a1bb0, g_orig, copy) & 0xFF;
        } else
            ok = g_port->Load(file);
        Log("Load -> %d", int(ok));
        break;
    }
    case OP_RELOAD:
        Log("Reload -> %d", o ? int(OThis<uint32_t>(0x006a1b70, g_orig) & 0xFF) : int(g_port->Reload()));
        break;
    case OP_CLEAR:
        o ? OThis<void>(0x0069fc00, g_orig) : g_port->Clear();
        break;
    case OP_ADD:
        Log("Add -> %d", o ? OThis<int>(0x006a2050, g_orig) : g_port->Add());
        break;
    case OP_SAVE_GAME: {
        C_chunk chunk;
        if (op.b != 0)
            chunk.Open("saved.bin", true);
        const bool death = op.c & 1;
        const bool ok = o ? (OThis<uint32_t>(0x006a1a50, g_orig, &chunk, int(death)) & 0xFF) != 0 : g_port->SaveGame(chunk, death);
        Log("SaveGame %d -> %d depth %d", death, ok, chunk.m_depth);
        chunk.Close();
        break;
    }
    case OP_LOAD_NAMES:
        Log("LoadCustomNames -> %d", o ? int(OThis<uint32_t>(0x006a1200, g_orig) & 0xFF) : int(g_port->LoadCustomNames()));
        break;
    case OP_SAVE_NAMES:
        g_writeFails = op.b == 0;
        Log("SaveCustomNames -> %d", o ? int(OThis<uint32_t>(0x006a1680, g_orig) & 0xFF) : int(g_port->SaveCustomNames()));
        g_writeFails = false;
        break;
    case OP_CUSTOM:
        if (known)
            o ? OThis<void>(0x006a0d70, os, &text) : ps->SetCustomName(text);
        break;
    case OP_UPDATE_NAMES:
        if (known)
            o ? OThis<void>(0x006a00b0, os) : ps->UpdateNames();
        break;
    case OP_FACE:
        if (known) {
            (o ? os->names[6] : ps->faceFile) = text;
            o ? OThis<void>(0x006a01c0, os) : ps->UpdateFaceTexture();
        }
        break;
    case OP_FIX:
        if (known)
            o ? OThis<void>(0x006a10e0, os) : ps->FixNameEncoding();
        break;
    case OP_IMAGE:
        if (known)
            Log("LoadFaceImage -> %d", o ? int(OThis<uint32_t>(0x006a1170, os) & 0xFF) : int(ps->LoadFaceImage()));
        break;
    case OP_LIST:
        if (known) {
            const size_t n = o ? os->unknown28.Size() : ps->unknown28.size();
            const int value = n && op.b < 11 ? (o ? os->unknown28.first[size_t(op.b) % n] : ps->unknown28[size_t(op.b) % n]) : op.c % 4;
            Log("HasUnknown28 %d -> %d", value, o ? int(OThis<uint32_t>(0x006a11c0, os, value) & 0xFF) : int(ps->HasUnknown28(value)));
        }
        break;
    case OP_GET: {
        const void *p = o ? OThis<void *>(0x006a1f50, g_orig, op.a) : op.b & 1 ? g_port->Get(op.a) : GetSoldierProfile(op.a);
        Log("Get %d -> %d", op.a, p ? (known && p == (o ? static_cast<void *>(os) : ps) ? 1 : 2) : 0);
        break;
    }
    case OP_STATS: {
        int stats[STAT_COUNT];
        for (int k = 0; k < STAT_COUNT; ++k)
            stats[k] = 1000 + k;
        const int level = op.b - 3;
        o ? OThis<void>(0x006a1f80, g_orig, stats, op.a, level) : g_port->GetStats(stats, op.a, level);
        std::string s = "GetStats " + std::to_string(op.a) + " level " + std::to_string(level);
        for (int v : stats)
            s += " " + std::to_string(v);
        g_log.push_back(s);
        break;
    }
    case OP_POKE:
        if (!known)
            break;
        if (op.b < 7) {
            C_str *const names[7] = {o ? &os->names[0] : &ps->firstName, o ? &os->names[1] : &ps->lastName, o ? &os->names[2] : &ps->nickname,
                                     o ? &os->names[3] : &ps->fullName, o ? &os->names[4] : &ps->shortName, o ? &os->names[5] : &ps->customName,
                                     o ? &os->names[6] : &ps->faceFile};
            *names[op.b] = text;
        } else
            for (int k = 0; k < 9; ++k)
                (o ? os->stats : ps->stats)[(op.b + k) % 9] = op.f * (k & 1 ? 1.0f : 0.5f + float(k) * 0.07f);
        break;
    case OP_SOLDIER_LOAD:
        // (A soldier read over: his list starts again.)
        if (known) {
            C_chunk chunk;
            uint16_t id;
            chunk.Open("soldier.bin", false);
            chunk.Descend(id);
            Log("soldier LoadGame -> %d", o ? int(OThis<uint32_t>(0x006a0370, os, &chunk) & 0xFF) : int(ps->LoadGame(chunk)));
            Log("depth %d at %d", chunk.m_depth, chunk.GetPosition());
            chunk.Close();
        }
        break;
    case OP_UNICODE:
        SetUnicode(op.c & 1);
        break;
    default:
        break;
    }
}

void TestRound()
{
    std::map<std::string, std::string> files;
    bool cut;
    files["roster.bin"] = RosterFile(&cut);
    files["soldier.bin"] = Chunk(9000, SoldierChunk(11) + SoldierChunk(I(0, 14)));
    files["empty.bin"] = P(0.5) ? std::string() : Chunk(1, "");
    if (P(0.85))
        files["tables\\HumanStore.def"] = RosterFile(&cut);
    if (P(0.85))
        files["PlayersProfiles\\Tester\\usernames.sav"] = P(0.04) ? std::string("xy") : UserNames();
    const bool unicode = P(0.5);
    std::vector<S_Op> ops{S_Op{Pick({OP_LOAD_GAME, OP_LOAD, OP_RELOAD, OP_ADD}), 0, 9, 0, 0.0f, ""}};
    for (int n = I(2, 25); n > 0; --n)
        ops.push_back(RandomOp());
    std::vector<std::string> logs[2];
    const std::mt19937 rng = g_rng;
    for (int side = 0; side < 2; ++side) {
        g_rng = rng;
        StartSide(side, files);
        SetUnicode(unicode);
        for (S_Image *image : g_images)
            delete image;
        g_images.clear();
        S_RankName *ranks = side ? g_rankNames : OriginalAt<S_RankName *>(O_RANK_NAMES);
        for (int k = 0; k < 8; ++k)
            ranks[k].name = ranks[k].name2 = C_str("old");
        if (side) {
            g_port = new C_HumanStore();
            g_gameProfile.m_humanStore = g_port;
        } else
            g_orig = static_cast<S_OStore *>(std::calloc(1, sizeof(S_OStore)));
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
            Snap(side);
        }
        Log("-- destroy");
        if (side)
            delete g_port;
        else {
            OThis<void>(0x006b65f0, g_orig);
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
    RedirectOriginal(0x006e5380, reinterpret_cast<const void *>(O_TextsGet));
    RedirectOriginal(0x006b7420, reinterpret_cast<const void *>(O_GetProfileDirectory));
    for (void *&slot : g_imageVt)
        slot = reinterpret_cast<void *>(IM_Other);
    g_imageVt[0] = reinterpret_cast<void *>(IM_Release);
    g_graphVt[0x3C / 4] = reinterpret_cast<void *>(G_LoadTexture);
    // The tables the original's static initialisers make.
    OriginalAt<void (*)()>(0x0069f9b0)();
    OriginalAt<void (*)()>(0x0069fb00)();
    CHECK(std::memcmp(OriginalAt<int *>(O_ROSTER_TEXTS), g_rosterTexts, sizeof g_rosterTexts) == 0, "the medals' texts");
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("roster_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Roster";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("roster_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nroster_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
