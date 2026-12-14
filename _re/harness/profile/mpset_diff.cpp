// The multiplayer session's settings (game/mp_settings.cpp) against the original executable's (0x006acc10 .. 0x006acd5f,
// 0x006ace20 .. 0x006adabf, the destructor 0x006b50c0). mp_settings.cpp is compiled into this file, the bit stream is real
// on both sides. The set-up's map list, a map's own writing and reading, the server entry's reset and the description's
// file (the C library's calls) are the test's, logged.
//
// Each round: a map list, then steps over every function, the fields poked between. After each step: the answer, the
// calls, every field, the maps with their objectives and items, the stream's bits, the net limits.
//
// Not given (the original crashes, divides by zero or reads past a table): the next map of none, the current map out of
// range, a description of another game type or domain or to a file not opened, maps or rules without a set-up.
// The voice codec's keyword: the original passes the table's entry itself to "%s" (a crash, or rubbish); its text is
// compared.
// build_mpset_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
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

// (What the port's source calls in the C library's place.)
namespace std {
FILE *TestFopen(const char *name, const char *mode);
int TestFprintf(FILE *file, const char *format, ...);
int TestFclose(FILE *file);
}  // namespace std

#define INTERFACE_FRAMES 1
#define protected public
#define private public
#include "game/mp_game_setup.h"
#include "game/profile.h"
#include "net/bitstream.h"
#define fopen TestFopen
#define fprintf TestFprintf
#define fclose TestFclose
#include "game/mp_settings.cpp"
#undef fopen
#undef fprintf
#undef fclose
#include "ls3d/igraph.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

namespace H {

#define TC __attribute__((thiscall))

struct S_OMap {                                         // (its strings at +0x01 and +0x05)
    uint8_t bytes[0x48];
    C_str &Name() { return Ref<C_str>(this, 1); }
    C_str &Directory() { return Ref<C_str>(this, 5); }
    int *Ints() { return &Ref<int>(this, 0x0C); }       // aircraftAxis .. description
    S_OVec<S_MpMapObjective> &Objectives() { return Ref<S_OVec<S_MpMapObjective>>(this, 0x24); }
    S_OVec<S_MpMapItem> &Items() { return Ref<S_OVec<S_MpMapItem>>(this, 0x34); }
    C_str &Presets() { return Ref<C_str>(this, 0x44); }
};
uint8_t *g_orig;                                        // 0x298 bytes
S_MultiplayerSettings *g_port;

// ---- the map list ----
struct S_MapDesc {
    std::string name, directory, presets;
    int unknown00, ints[6];
    std::vector<S_MpMapObjective> objectives;
    std::vector<S_MpMapItem> items;
};
struct S_World {
    bool loaded;
    std::vector<S_MapDesc> maps[4];
    int rules[4][22];
} g_w;
template <class T> void Fill(S_OVec<T> &v, const std::vector<T> &from)
{
    v.first = static_cast<T *>(std::calloc(from.size() + 1, sizeof(T)));
    v.last = v.end = std::copy(from.begin(), from.end(), v.first);
}
S_OMap *NewOMap(const S_MapDesc &d)
{
    S_OMap *m = static_cast<S_OMap *>(std::calloc(1, sizeof(S_OMap)));
    m->bytes[0] = uint8_t(d.unknown00);
    m->Name() = d.name.c_str();
    m->Directory() = d.directory.c_str();
    std::copy(d.ints, d.ints + 6, m->Ints());
    if (!d.objectives.empty())
        Fill(m->Objectives(), d.objectives);
    if (!d.items.empty())
        Fill(m->Items(), d.items);
    m->Presets() = d.presets.c_str();
    return m;
}
C_MpMap *NewMap(const S_MapDesc &d)
{
    C_MpMap *m = new C_MpMap(C_str(d.name.c_str()), C_str(d.directory.c_str()));
    m->unknown00 = uint8_t(d.unknown00);
    std::copy(d.ints, d.ints + 6, &m->aircraftAxis);
    m->objectives = d.objectives;
    m->items = d.items;
    m->presets = d.presets.c_str();
    return m;
}
void TC O_LoadMapList(uint8_t *setup)
{
    Log("LoadMapList");
    setup[0] = g_w.loaded;
    for (int t = 0; t < 4; ++t) {
        std::vector<S_OMap *> maps;
        for (const S_MapDesc &d : g_w.maps[t])
            maps.push_back(NewOMap(d));
        Fill(Ref<S_OVec<S_OMap *>>(setup, 0x1C + 0x14 * uint32_t(t)), maps);
    }
    std::memcpy(setup + 0x200, g_w.rules, sizeof g_w.rules);
}
void TC O_SetupEnd(void *) { Log("~MpGameSetup"); }
void TC O_EntryReset(uint8_t *entry) { Log("entry Reset at %d", int(entry - g_orig)); }

// ---- a map's own writing and reading ----
void WriteMap(const C_str &name, C_BitStream *stream)
{
    Log("map Write %s", name.c_str());
    stream->WriteBits(uint32_t(name.Size()), 8);
}
S_MapDesc ReadMap(C_BitStream *stream)
{
    const uint32_t n = stream->ReadBits(8);
    Log("map Read %u", n);
    return S_MapDesc{"read" + std::to_string(n), "dir", "", 1, {1, 2, 3, 4, 5, int(n)}, {}, {}};
}
void TC O_MapWrite(S_OMap *map, C_BitStream *stream) { WriteMap(map->Name(), stream); }
void TC O_MapRead(S_OMap *map, C_BitStream *stream)
{
    S_OMap *m = NewOMap(ReadMap(stream));
    Log("new map empty %d", !map->Objectives().first && !map->Items().first && map->Name().IsEmpty() && map->Directory().IsEmpty() && map->Presets().IsEmpty());
    *map = *m;
}

// ---- the description's file ----
std::string g_text;
FILE *Open(const char *name, const char *mode)
{
    Log("fopen %s %s", name, mode);
    g_text.clear();
    return reinterpret_cast<FILE *>(&g_text);
}
int Print(FILE *file, const char *format, va_list args)
{
    char text[1024];
    // (The original's table entry lies in the arguments.)
    if (!g_side && std::strstr(format, "voicechat"))
        std::snprintf(text, sizeof text, "voicechat %s\n", reinterpret_cast<const char *>(args));
    else
        std::vsnprintf(text, sizeof text, format, args);
    if (file != reinterpret_cast<FILE *>(&g_text))
        Log("another file");
    g_text += text;
    return 0;
}
int Close(FILE *file)
{
    g_log.push_back("fclose " + std::to_string(file == reinterpret_cast<FILE *>(&g_text)) + " " + g_text);
    return 0;
}
int __cdecl O_Fprintf(FILE *file, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    Print(file, format, args);
    va_end(args);
    return 0;
}

}  // namespace H

FILE *std::TestFopen(const char *name, const char *mode) { return H::Open(name, mode); }
int std::TestFprintf(FILE *file, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    H::Print(file, format, args);
    va_end(args);
    return 0;
}
int std::TestFclose(FILE *file) { return H::Close(file); }
// (The streams' player helpers, not called.)
asm(".comm _g_netPlayerCount, 4, 4");
asm(".comm _g_netPlayerTable, 4, 4");
S_MultiplayerSettings *g_settingsPointer;
S_MultiplayerSettings *&g_mpSettings = g_settingsPointer;
// (globals.cpp's.)
S_MultiplayerSettings::S_MultiplayerSettings() : setup(nullptr) { Reset(); }
S_MultiplayerSettings::~S_MultiplayerSettings() { Clear(); }
C_MpGameSetup::~C_MpGameSetup() { H::Log("~MpGameSetup"); }
void C_MpGameSetup::LoadMapList()
{
    H::Log("LoadMapList");
    loaded = H::g_w.loaded;
    for (int t = 0; t < 4; ++t)
        for (const H::S_MapDesc &d : H::g_w.maps[t])
            maps[t].maps.push_back(H::NewMap(d));
    std::memcpy(rules, H::g_w.rules, sizeof rules);
}
S_MpMapGroup &C_MpGameSetup::GetCurrentMaps() { return maps[gameType >= 0 && gameType < 3 ? gameType : 3]; }
S_MpGameRules &C_MpGameSetup::GetCurrentRules() { return rules[gameType >= 0 && gameType < 3 ? gameType : 3]; }
void S_ServerEntry::Reset() { H::Log("entry Reset at %d", int(reinterpret_cast<uint8_t *>(this) - reinterpret_cast<uint8_t *>(H::g_port))); }
void C_MpMap::Write(C_BitStream *stream) const { H::WriteMap(name, stream); }
void C_MpMap::Read(C_BitStream *stream)
{
    C_MpMap *m = H::NewMap(H::ReadMap(stream));
    H::Log("new map empty %d", objectives.empty() && items.empty() && name.IsEmpty() && directory.IsEmpty() && presets.IsEmpty());
    name = m->name;
    directory = m->directory;
    unknown00 = m->unknown00;
    std::copy(&m->aircraftAxis, &m->aircraftAxis + 6, &aircraftAxis);
    delete m;
}

namespace H {

const char *const NAMES[] = {"Alps1", "ALPS1", "Burma", "czech3", "", "norway"};
S_MapDesc RandomMap()
{
    S_MapDesc d{Pick(NAMES), "dir" + std::to_string(I(0, 9)), P(0.5) ? "Recon,Sniper" : "", I(0, 3), {}, {}, {}};
    for (int &v : d.ints)
        v = I(-1, 99);
    for (int n = I(0, 3); n > 0; --n)
        d.objectives.push_back({I(0, 99), I(0, 99), I(0, 99), I(-1, 1), I(-1, 1), I(-1, 99)});
    for (int n = I(0, 3); n > 0; --n)
        d.items.push_back({I(0, 99), I(-1, 99), I(-1, 99)});
    return d;
}

// ---- the fields ----
int &Field(int side, int at) { return Ref<int>(side ? static_cast<void *>(g_port) : g_orig, uint32_t(at)); }
size_t MapCount(int side) { return side ? g_port->maps.size() : Ref<S_OVec<S_OMap *>>(g_orig, 0x280).Size(); }
int &CurrentMap(int side) { return side ? g_port->currentMap : Ref<int>(g_orig, 0x290); }
void *Setup(int side) { return side ? static_cast<void *>(g_port->setup) : Ref<void *>(g_orig, 0x294); }
C_str &Text(int side, int at) { return Ref<C_str>(side ? static_cast<void *>(g_port) : g_orig, uint32_t(at)); }
int &Net(int side, int k)
{
    static int *const port[] = {&g_netMaxFreq, &g_netMaxPing, &g_netMaxInactivity};
    static const uint32_t at[] = {0x009820d8, 0x009820d4, 0x009820dc};
    return side ? *port[k] : *OriginalAt<int *>(at[k]);
}
void Snap(int side)
{
    static_assert(offsetof(S_MultiplayerSettings, unknown174) == 0x174 && offsetof(S_MultiplayerSettings, port) == 0x220 &&
                  offsetof(S_MultiplayerSettings, teamLives) == 0x27C, "the fields at the original's places");
    std::string s = "type " + std::to_string(Field(side, 4)) + " dedicated " + std::to_string(Field(side, 0x170) & 0xFF) + " " +
                    std::to_string(Field(side, 0x174)) + " " + std::to_string(Field(side, 0x178)) + " passwords " + Quote(Text(side, 0x218)) + " " +
                    Quote(Text(side, 0x21C)) + " values";
    for (int at = 0x220; at < 0x280; at += 4)
        s += " " + std::to_string(Field(side, at));
    s += " map " + std::to_string(CurrentMap(side)) + " setup " + std::to_string(Setup(side) != nullptr);
    if (Setup(side))
        s += " type " + std::to_string(side ? g_port->setup->gameType : Ref<int>(Setup(side), 0x18));
    for (int k = 0; k < 3; ++k)
        s += " net " + std::to_string(Net(side, k));
    g_log.push_back(s);
    g_log.push_back("name " + Hex(Raw(&Field(side, 8), 0x168)));
    for (size_t k = 0; k < MapCount(side); ++k) {
        if (side) {
            C_MpMap &m = *g_port->maps[k];
            s = "map " + std::to_string(m.unknown00) + " " + Quote(m.name) + Quote(m.directory) + Quote(m.presets) + Hex(Raw(&m.aircraftAxis, 24)) + " " +
                Hex(Raw(m.objectives.data(), m.objectives.size() * 0x18)) + " " + Hex(Raw(m.items.data(), m.items.size() * 12));
        } else {
            S_OMap &m = *Ref<S_OVec<S_OMap *>>(g_orig, 0x280).first[k];
            s = "map " + std::to_string(m.bytes[0]) + " " + Quote(m.Name()) + Quote(m.Directory()) + Quote(m.Presets()) + Hex(Raw(m.Ints(), 24)) + " " +
                Hex(Raw(m.Objectives().first, m.Objectives().Size() * 0x18)) + " " + Hex(Raw(m.Items().first, m.Items().Size() * 12));
        }
        g_log.push_back(s);
    }
}

// ---- the steps ----
enum { OP_RESET, OP_APPLY, OP_MAKE, OP_DELETE, OP_REMOVE, OP_ADD, OP_CLEAR, OP_WRITE_RULES, OP_READ_RULES, OP_WRITE_MAP, OP_READ_MAP, OP_DESCRIBE,
       OP_GET_MAP, OP_SELECT, OP_POKE, OP_COUNT };
const int WEIGHTS[OP_COUNT] = {2, 5, 4, 1, 7, 22, 1, 4, 4, 4, 2, 6, 3, 9, 10};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c;
    std::string name;
    uint32_t words[16];
    int values[24];
};
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    S_Op op{kind, I(0, 99), I(0, 99), I(0, 99), Pick(NAMES), {}, {}};
    for (uint32_t &w : op.words)
        w = U32();
    for (int &v : op.values)
        v = P(0.8) ? I(-1, 200) : int(U32());
    return op;
}

void Run(int side, const S_Op &op)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    S_MultiplayerSettings *ps = g_port;
    const char *name = op.name.c_str();
    const bool current = CurrentMap(side) >= 0 && size_t(CurrentMap(side)) < MapCount(side);
    uint32_t buffer[32] = {};
    C_BitStream stream(buffer, sizeof buffer * 8);
    switch (op.kind) {
    case OP_RESET:
        o ? OThis<void>(0x006ad600, g_orig) : ps->Reset();
        break;
    case OP_APPLY:
        if (Setup(side))
            o ? OThis<void>(0x006acc10, g_orig) : ps->ApplySetupRules();
        break;
    case OP_MAKE:
        o ? OThis<void>(0x006acc50, g_orig) : ps->MakeSetup();
        break;
    case OP_DELETE:
        o ? OThis<void>(0x006acd30, g_orig) : ps->DeleteSetup();
        break;
    case OP_REMOVE:
        Log("RemoveMap %s -> %d", name, o ? int(OThis<uint8_t>(0x006acd60, g_orig, name)) : int(ps->RemoveMap(name)));
        break;
    case OP_ADD: {
        if (!Setup(side))
            break;
        const C_str text(name);                         // (The original takes the string.)
        Log("AddMap %s -> %d", name, o ? int(OThis<uint8_t>(0x006ace20, g_orig, &text)) : int(ps->AddMap(name)));
        break;
    }
    case OP_CLEAR:
        o ? OThis<void>(0x006ad560, g_orig) : ps->Clear();
        break;
    case OP_WRITE_RULES:
        o ? OThis<void>(0x006ad990, g_orig, &stream) : ps->WriteRules(&stream);
        break;
    case OP_READ_RULES:
        std::memcpy(buffer, op.words, sizeof op.words);
        o ? OThis<void>(0x006ada30, g_orig, &stream) : ps->ReadRules(&stream);
        break;
    case OP_WRITE_MAP:
        if (current)
            o ? OThis<void>(0x006ad840, g_orig, &stream) : ps->WriteCurrentMap(&stream);
        break;
    case OP_READ_MAP:
        std::memcpy(buffer, op.words, sizeof op.words);
        o ? OThis<void>(0x006ad860, g_orig, &stream) : ps->ReadCurrentMap(&stream);
        break;
    case OP_DESCRIBE: {
        const int type = Field(side, 0x224), domain = Field(side, 0x174);
        if (type < 0 || type > 3 || domain < 0 || domain > 1)
            break;
        const char *file = op.a < 50 ? nullptr : "x.txt";
        o ? OThis<void>(0x006ad200, g_orig, file) : ps->WriteDescription(file);
        break;
    }
    case OP_GET_MAP: {
        if (!current)
            break;
        const void *map = o ? OThis<void *>(0x006ad830, g_orig) : ps->GetCurrentMap();
        int at = -1;
        for (size_t k = 0; k < MapCount(side); ++k)
            if (map == (o ? static_cast<void *>(Ref<S_OVec<S_OMap *>>(g_orig, 0x280).first[k]) : ps->maps[k]))
                at = int(k);
        Log("GetCurrentMap -> %d", at);
        break;
    }
    case OP_SELECT: {
        const char *which = op.a < 50 ? nullptr : name;
        if (!which && MapCount(side) == 0)
            break;
        Log("SelectMap %s -> %d", which ? which : "(next)", o ? int(OThis<uint8_t>(0x006ad780, g_orig, which)) : int(ps->SelectMap(which)));
        break;
    }
    case OP_POKE:
        if (op.a < 70) {
            Field(side, 0x224) = op.b < 90 ? op.b % 4 : op.b < 95 ? -1 : 4;
            Field(side, 0x174) = op.c < 90 ? op.c % 2 : op.c;
            Field(side, 0x178) = op.c % 10 - 1;
            Ref<uint8_t>(&Field(side, 0x170), 0) = op.a & 1;
            Field(side, 4) = op.a % 3;
            if (op.b & 1)
                CurrentMap(side) = int(MapCount(side) ? size_t(op.c) % MapCount(side) : 0);
        } else {
            for (int k = 0; k < 22; ++k)
                Field(side, 0x228 + 4 * k) = op.values[k];
            Field(side, 0x220) = op.values[22];
            for (int k = 0; k < 3; ++k)
                Net(side, k) = op.values[k + 3] * (k == 2 ? 100 : 1);
            Text(side, 0x218) = name;
            std::strcpy(reinterpret_cast<char *>(&Field(side, 8)), name);
        }
        break;
    default:
        break;
    }
    Log("bits %u valid %d %s", unsigned(stream.BitPosition()), stream.IsValid(), Hex(Raw(buffer, 64)).c_str());
}

void TestRound()
{
    S_World world{P(0.93), {}, {}};
    for (auto &maps : world.maps)
        for (int n = I(0, 5); n > 0; --n)
            maps.push_back(RandomMap());
    for (auto &rules : world.rules)
        for (int &v : rules)
            v = I(-1, 99);
    std::vector<S_Op> ops;
    for (int n = I(3, 40); n > 0; --n)
        ops.push_back(RandomOp());
    if (P(0.9))
        ops[0].kind = OP_MAKE;
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        g_w = world;
        for (int k = 0; k < 3; ++k)
            Net(side, k) = 0;
        if (side) {
            g_port = static_cast<S_MultiplayerSettings *>(std::calloc(1, sizeof(S_MultiplayerSettings)));
            new (g_port) S_MultiplayerSettings();
            g_mpSettings = g_port;
        } else {
            g_orig = static_cast<uint8_t *>(std::calloc(1, 0x298));
            OThis<void>(0x006ad600, g_orig);
            Ref<void *>(OriginalAt<uint8_t *>(0x008aea0c), 0x24) = g_orig;
        }
        Snap(side);
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
            Snap(side);
        }
        Log("-- deleted");
        if (side) {
            g_port->~S_MultiplayerSettings();
            std::free(g_port);
        } else {
            OThis<void>(0x006b50c0, g_orig);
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
        {0x006189f0, reinterpret_cast<const void *>(O_LoadMapList)}, {0x006267f0, reinterpret_cast<const void *>(O_SetupEnd)},
        {0x007252c0, reinterpret_cast<const void *>(O_EntryReset)},  {0x006adad0, reinterpret_cast<const void *>(O_MapWrite)},
        {0x006adc40, reinterpret_cast<const void *>(O_MapRead)},     {0x007e7092, reinterpret_cast<const void *>(Open)},
        {0x007e72d9, reinterpret_cast<const void *>(O_Fprintf)},     {0x007e6ecd, reinterpret_cast<const void *>(Close)},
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
    if (!StartKit("mpset_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Settings";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("mpset_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nmpset_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
