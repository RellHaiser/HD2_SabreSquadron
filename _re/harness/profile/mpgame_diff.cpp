// The multiplayer game's set-up (game/mp_game_setup.cpp: the map list, the rotations, the rules, the browser's filter and
// lists, a map sent) against the original executable's (0x00616c50 .. 0x0061b140, 0x006267f0, 0x006269b0, 0x006acbd0,
// 0x006adad0 .. 0x006adf50, 0x007252b0 .. 0x00725970). The source is in part_mp_game_setup.cpp; the files are in memory,
// the XML reader, the chunks and the bit streams real on both sides.
//
// Each round: the menu's settings made from a map list, then operations in any order on each side (the same random numbers
// from the same start), everything logged after each: the list read again, MPSetings.sav and ServerList.bin read (made
// files: unknown chunks, short values, a header cut off at the end, a child longer than its parent) and written, the
// rotations changed, the servers counted, reset and looked for, maps sent and received. Then the port's fixes alone.
//
// Not given (the original crashes, never ends or reads what nothing has set):
// - the map list: a GAMESTYLE without a type, a % in a name, anything of a map before the first MAP, a sign in the old
//   items' text, blanks there before the first number, bytes over 0x7F, numbers over 32 bits;
// - the files: a first child's header cut off where its id matters, names that do not end, a string's chunk followed by a
//   cut-off header, a rotation's index, a version or a count short or out of range, a rotation set up over 4, chunks
//   smaller than their headers, a server's string over 0x32 bytes with its 0 (the original's skipping leaves or
//   overwrites too much).
// (Not "setup" in the program's name: Windows takes it for an installer and wants elevation.)
// build_mpgame_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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
#include "common/chunk.h"
#include "game/controls.h"
#include "game/game_texts.h"
#include "game/mp_game_setup.h"
#include "game/profile.h"
#include "game/xml_node.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#include "net/bitstream.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"

// The blocks of a map's size and of a server's not deleted yet (counted between two rounds, with nothing else kept; built
// with -static-libstdc++, whose strings then use these too).
struct S_Blocks {
    size_t size;
    int count;
    void *blocks[100000];
} g_maps = {sizeof(C_MpMap), 0, {}}, g_servers = {sizeof(S_ServerEntry), 0, {}};
void *operator new(size_t size)
{
    void *const p = std::malloc(size ? size : 1);
    for (S_Blocks *b : {&g_maps, &g_servers})
        if (size == b->size && b->count < 100000)
            b->blocks[b->count++] = p;
    return p;
}
void operator delete(void *p) noexcept
{
    for (S_Blocks *b : {&g_maps, &g_servers})
        for (int k = b->count; p && k-- > 0;)
            if (b->blocks[k] == p) {
                b->blocks[k] = b->blocks[--b->count];
                break;
            }
    std::free(p);
}
void operator delete(void *p, size_t) noexcept { operator delete(p); }

namespace H {

const char *const LIST = "mpmaplist.txt", *const LIST2 = "GameData\\mpmaplist.txt";
const char *const SETTINGS = "PlayersProfiles\\Some One\\MPSetings.sav", *const SERVERS = "PlayersProfiles\\ServerList.bin";

// ---- the original's objects ----
template <class T> int Size(const std::vector<T> &v) { return int(v.size()); }
template <class T> int Size(const S_OVec<T> &v) { return int(v.Size()); }
template <class T> const T *Data(const std::vector<T> &v) { return v.data(); }
template <class T> const T *Data(const S_OVec<T> &v) { return v.first; }
#pragma pack(push, 1)
struct S_OMap {                                         // C_MpMap
    uint8_t unknown00;
    C_str name, directory;
    uint8_t pad[3];
    int values[6];                                      // aircraftAxis .. description
    S_OVec<S_MpMapObjective> objectives;
    S_OVec<S_MpMapItem> items;
    C_str presets;
};
#pragma pack(pop)
static_assert(sizeof(S_OMap) == 0x48 && offsetof(S_OMap, presets) == 0x44, "the original's map");
static_assert(offsetof(C_MpMap, description) - offsetof(C_MpMap, aircraftAxis) == 0x14, "the map's numbers");
static_assert(sizeof(S_ServerFilter) >= 0x12 && offsetof(S_ServerFilter, unknown11) == 0x11, "the filter");

void *g_settings[2];
C_MpMenuSettings &PS() { return *static_cast<C_MpMenuSettings *>(g_settings[1]); }
C_MpGameSetup &PG() { return PS().m_setup; }
void *OG() { return static_cast<uint8_t *>(g_settings[0]) + 0x30; }
// A list of maps: the list's own (0x1C) or a rotation's (0x70).
const S_OVec<void *> &OGroup(int rotation, int type) { return Ref<S_OVec<void *>>(OG(), uint32_t((rotation < 0 ? 0x1C : 0x70 + rotation * 0x50) + type * 0x14)); }
std::vector<void *> Group(int rotation, int type)
{
    if (!g_side) {
        const S_OVec<void *> &v = OGroup(rotation, type);
        return std::vector<void *>(v.first, v.first + v.Size());
    }
    const auto &v = (rotation < 0 ? PG().maps : PG().rotations[rotation].types)[type].maps;
    return std::vector<void *>(v.begin(), v.end());
}
std::vector<S_ServerEntry *> Servers(int second)
{
    if (g_side)
        return second ? PS().m_servers2 : PS().m_servers;
    const auto &v = Ref<S_OVec<S_ServerEntry *>>(g_settings[0], second ? 0x18 : 8);
    return std::vector<S_ServerEntry *>(v.first, v.first + v.Size());
}
S_ServerFilter &Filter() { return g_side ? PS().m_filter : Ref<S_ServerFilter>(g_settings[0], 0x394); }
S_MpGameRules *Rules() { return g_side ? PG().rules : &Ref<S_MpGameRules>(OG(), 0x200); }
int &GameType() { return g_side ? PG().gameType : Ref<int>(OG(), 0x18); }
int &ListKind() { return g_side ? PS().m_listKind : Ref<int>(g_settings[0], 4); }

void Put(const std::string &s) { g_log.push_back(s); }
std::string N(int v) { return std::to_string(v) + " "; }
template <class M> void DumpMap(const M &m, const int *values)
{
    std::string s = "  map " + Quote(m.name) + " " + Quote(m.directory) + " " + Quote(m.presets) + " ";
    for (int k = 0; k < 6; ++k)
        s += N(values[k]);
    Put(s);
    for (int k = 0; k < Size(m.objectives); ++k)
        Put("   objective " + Hex(Raw(Data(m.objectives) + k, sizeof(S_MpMapObjective))));
    for (int k = 0; k < Size(m.items); ++k)
        Put("   item " + Hex(Raw(Data(m.items) + k, sizeof(S_MpMapItem))));
}
void DumpMap(const void *m)
{
    if (g_side)
        DumpMap(*static_cast<const C_MpMap *>(m), &static_cast<const C_MpMap *>(m)->aircraftAxis);
    else
        DumpMap(*static_cast<const S_OMap *>(m), static_cast<const S_OMap *>(m)->values);
}
int MapIndex(int type, const void *map)
{
    const std::vector<void *> maps = Group(-1, type);
    return int(std::find(maps.begin(), maps.end(), map) - maps.begin());
}
void Dump(bool maps)
{
    const C_str &name = g_side ? PG().serverName : Ref<C_str>(OG(), 1), &password = g_side ? PG().password : Ref<C_str>(OG(), 5);
    // (port, voiceCodec, internet, dedicated, gameType.)
    const std::string fields = g_side ? Pod(PG().port) + Pod(PG().voiceCodec) + Raw(&PG().internet, 1) + Raw(&PG().dedicated, 1) : Raw(&Ref<int>(OG(), 0xC), 10);
    Put("set-up " + Quote(name) + " " + Quote(password) + " loaded " + N(g_side ? PG().loaded : Ref<uint8_t>(OG(), 0)) + Hex(fields) + " type " +
        N(GameType()) + "rotation " + N(g_side ? PG().rotation : Ref<int>(OG(), 0x6C)) + N(g_side ? PG().unknown360 : Ref<int>(OG(), 0x360)));
    Put("rules " + Hex(Raw(Rules(), sizeof(S_MpGameRules) * 4)));
    Put("filter " + Hex(Raw(&Filter(), 0x12)));
    for (int r = -1; r < MP_ROTATIONS; ++r)
        for (int t = 0; t < MP_GAME_TYPES; ++t) {
            std::string s = "group " + N(r) + N(t) + ": ";
            for (const void *m : Group(r, t)) {
                s += N(MapIndex(t, m));
                if (maps && r < 0)
                    DumpMap(m);
            }
            Put(s);
        }
    Put("list kind " + N(ListKind()) + "counts " + N(g_side ? PS().m_serverCount : Ref<int>(g_settings[0], 0x28)) +
        N(g_side ? PS().m_playerCount : Ref<int>(g_settings[0], 0x2C)));
    for (int k = 0; k < 2; ++k)
        for (const S_ServerEntry *e : Servers(k))
            Put(" server " + N(k) + Hex(Raw(e, sizeof *e)));
}

// ---- the map list ----
std::string Attribute(const char *name, const std::string &value, double given = 0.85) { return P(given) ? std::string(" ") + name + "=\"" + value + "\"" : ""; }
std::string Number() { return P(0.8) ? std::to_string(I(-3, 300)) : P(0.6) ? std::to_string(I(-70000, 70000)) : Pick({"", "x", " 12", "7x", "+4", "0"}); }
std::string MapName() { return Pick({"Alps1", "ALPS1", "alps2", "Libya 3", "Norway", "Burma", "b"}); }
std::string AnyCase(std::string s)
{
    if (P(0.3))
        for (char &c : s)
            c = char(P(0.5) ? std::tolower(c) : std::toupper(c));
    return s;
}
std::string MapParts()
{
    std::string s;
    for (int n = I(0, 4); n > 0; --n) {
        const int kind = I(0, 19);
        if (kind < 7) {
            s += "<OBJECTIVE" + Attribute("allied_text", Number()) + Attribute("axis_text", Number()) + Attribute("value", Number()) +
                 Attribute("type", AnyCase(P(0.7) ? "VIP" : "NONE"), 0.5) + Attribute("vip_uniform_id", Number()) +
                 Attribute("side", AnyCase(Pick({"AXIS", "AXIS", "ALLIED", "BOTH", ""}))) + "/>";
        } else if (kind < 9) {
            s += "<AIRCRAFTATACK" + Attribute("allied", Number(), 0.7) + Attribute("axis", Number(), 0.7) + "/>";
        } else if (kind < 11) {
            s += "<BALANCED" + Attribute("allied", Number(), 0.97) + Attribute("axis", Number(), 0.97) + "/>";
        } else if (kind < 14) {
            s += "<ALLOWEDITEMS" + Attribute("version", P(0.9) ? "0.1" : Pick({"0.10000000149", "0.1000001", "0.10000002", "0.2", "1", "0.00000002"}), 1);
            s += ">";
            for (int k = I(1, 4); k > 0; --k)
                s += (P(0.95) ? "<ITEM" : "<ZONEGRAPH") + Attribute("item_id", Number()) + Attribute("item_num", Number()) + Attribute("ammo_num", Number()) + "/>";
            s += "</ALLOWEDITEMS>";
        } else if (kind < 17) {
            s += "<ALLOWEDITEMS" + Attribute("version", Pick({"0", "0.000000001", "-1", "x", "0.1", "0.5"}), 0.4) + ">";
            if (P(0.9)) {
                s += std::to_string(I(0, 400));
                for (int k = I(0, 5); k > 0; --k)
                    s += Pick({" ", "  ", "\t", "\r\n"}) + std::to_string(I(0, 400));
                s += P(0.7) ? "" : Pick({" ", "  ", ",5", " x 7", "a"});
            }
            s += "</ALLOWEDITEMS>";
        } else if (kind < 19) {
            s += P(0.1) ? "<ALLOWEDPRESETS/>" : "<ALLOWEDPRESETS>" + std::string(P(0.9) ? "sniper, support" : "x") + "</ALLOWEDPRESETS>";
        } else {
            s += P(0.7) ? "<ZONEGRAPH/>" : "<OTHER/>";
        }
    }
    return s;
}
std::string MapList()
{
    std::string s = P(0.97) ? "<MAP_LIST>" : P(0.5) ? "<MAP_LISTS>" : "<MAP_LIST><MAP name=\"a\" dir=\"b\"/>";
    const std::string close = s[9] == 'S' ? "</MAP_LISTS>" : "</MAP_LIST>";
    for (int n = P(0.1) ? 0 : I(2, 6); n > 0; --n) {
        s += "<GAMESTYLE" + Attribute("type", P(0.99) ? Pick({"deathmatch", "teamplay", "hd2multiplayer", "cooperative"}) : Pick({"Deathmatch", "ctf"}), 1);
        s += ">";
        // (A map first: what follows is added to the last one, whatever its game type.)
        for (int k = I(1, 4); k > 0; --k) {
            s += "<MAP" + Attribute("name", MapName(), 0.95) + Attribute("dir", P(0.9) ? "missions_" + std::to_string(I(0, 99)) : "", 0.95) +
                 Attribute("mode", AnyCase(P(0.8) ? "FRONTLINE" : "OTHER"), 0.5) + Attribute("desc", Number()) + ">" + MapParts() + "</MAP>";
        }
        s += "</GAMESTYLE>" + (P(0.2) ? MapParts() : "");
    }
    return s + (P(0.97) ? close : "");
}
void NewMapList()
{
    g_files.erase(LIST);
    g_files.erase(LIST2);
    if (P(0.6))
        g_files[LIST] = MapList();
    if (P(0.6))
        g_files[LIST2] = MapList();
}

// ---- the chunked files ----
// One header cut off at a file's end; a child that ends after its parent.
bool g_cut;
std::string Cut(bool last, bool allowed)
{
    if (!last || !allowed || g_cut || !P(0.3))
        return "";
    g_cut = true;
    return Hex("ab").substr(0, size_t(I(1, 4)));
}
std::string Bytes(int n)
{
    std::string s;
    while (int(s.size()) < n)
        s += char(U32());
    return s;
}
std::string Sized(int full) { return Bytes(P(0.8) ? full : P(0.5) ? I(0, full) : full + I(1, 9)); }
std::string Other(int id) { return Chunk(id, Bytes(I(0, 12))); }
std::string Ended(const std::string &s) { return s + std::string(1, '\0'); }
std::string LongText()
{
    return P(0.03) ? std::string(size_t(I(990, 998)), 'q') : Pick({"", "a server", "Some %s", "x"});
}
const int LISTS[] = {0x1A4, 0x1A6, 0x1A8, 0x1B2};
std::string RotationData(bool last)
{
    std::string s = Chunk(0x1B5, Pod(I(0, 4)) + (P(0.1) ? Bytes(3) : ""));
    for (int n = I(0, 6); n > 0; --n) {
        if (P(0.1)) {
            s += Other(Pick({0x1A5, 0x1A7, 0x1B1, 0x1B3, 0x1A3, 0x4D2}));
            continue;
        }
        const int type = I(0, 3);
        std::string maps;
        for (int k = I(0, 5); k > 0; --k) {
            maps += Chunk(P(0.9) ? 0x4D2 : I(0, 999), Ended(P(0.95) ? MapName() : "none") + (P(0.1) ? Bytes(P(0.2) ? I(980, 1010) : I(1, 5)) : ""));
            if (type < 2 && P(0.1))                     // (nothing in it: the last name read again)
                maps += Chunk(0x4D2, "");
        }
        s += Chunk(LISTS[type], maps + Cut(last && n == 1, type < 2 && !maps.empty()));
    }
    return s + Cut(last, true);
}
std::string SetupData(bool last)
{
    std::string s;
    bool text = true;
    for (int n = I(0, 9); n > 0; --n) {
        const int id = P(0.45) ? 0x1B6 : P(0.1) ? I(0x1A0, 0x1C0) : Pick({0x1AA, 0x1AB, 0x1AC, 0x1AD, 0x1AE, 0x1AF, 0x1B0, 0x1B4, 0x1B7, 0x1B8});
        text = id == 0x1AB || id == 0x1AC;
        switch (id) {
        case 0x1AA: s += Chunk(id, Sized(0x9C)); break;
        case 0x1AB:
        case 0x1AC: s += Chunk(id, Ended(LongText()) + (P(0.1) ? Bytes(3) : "")); break;
        case 0x1AD: s += Chunk(id, Sized(10)); break;
        case 0x1AE: s += Chunk(id, Sized(0xA8)); break;
        case 0x1AF: s += Chunk(id, Sized(4)); break;
        case 0x1B0: s += Chunk(id, Sized(0xCC)); break;
        case 0x1B4: s += Chunk(id, Sized(0x110)); break;
        case 0x1B6: s += Chunk(id, P(0.05) ? Other(0x1B4) : P(0.05) ? "" : RotationData(last && n == 1)); break;
        case 0x1B7: s += Chunk(id, Pod(I(0, 4)) + Pod(I(-1, 5)) + Sized(6)); break;
        case 0x1B8: s += Chunk(id, Sized(0x160)); break;
        case 0x1B5: s += Chunk(id, Pod(I(0, 4))); break;   // (after an empty 0x1B6 it is taken for its child)
        default: s += Other(id);
        }
    }
    return s + Cut(last, !text);
}
std::string FilterData(bool last)
{
    if (P(0.1))
        return P(0.5) ? Other(0x4B1) : "";
    std::string s = P(0.95) ? Chunk(0x514, Pod(P(0.95) ? 0x42 : 0x41)) : Other(0x515);
    for (int n = I(0, 4); n > 0; --n)
        switch (I(0, 3)) {
        case 0: s += Chunk(0x4B1, Sized(14)); break;
        case 1: s += Chunk(0x4B2, Sized(2)); break;
        case 2: s += Chunk(0x4B3, Sized(15)); break;
        default: s += Other(I(0x4AE, 0x4B6)); break;
        }
    return Chunk(0x4B0, s + Cut(last, true));
}
std::string SettingsFile()
{
    g_cut = P(0.5);
    std::string s;
    for (int n = I(0, 4); n > 0; --n)
        s += P(0.1) ? Other(Pick({0x44C, 0x44E, 0x4AF, 0x4B1})) : P(0.6) ? Chunk(0x44D, SetupData(n == 1)) : Chunk(0x4B0, FilterData(n == 1));
    return Chunk(P(0.9) ? 0x4E6 : I(0, 999), s + Cut(true, !s.empty()));
}
std::string ServerText() { return P(0.1) ? "" : P(0.1) ? std::string(size_t(I(0x2E, 0x31)), 's') : Pick({"a", "Server 1", " ??? "}); }
std::string ServerString()
{
    if (P(0.05))
        return Pod(uint16_t(0));
    const std::string s = Ended(ServerText());
    return Pod(uint16_t(s.size())) + s;
}
std::string ServerData(bool last)
{
    std::string s;
    for (int n = P(0.8) ? 1 : I(0, 3); n > 0; --n)
        s += P(0.1) ? Other(Pick({1999, 2001})) : Chunk(2000, ServerString() + ServerString() + Sized(24 + 3 + 4 + 1 + 8 + 1 + 4));
    return s + Cut(last, !s.empty());
}
std::string ServerListData(bool last)
{
    std::string s;
    bool count = true;
    for (int n = I(0, 6); n > 0; --n) {
        const int id = P(0.02) ? I(0x28A, 0x298) : P(0.6) ? 0x296 : Pick({0x28D, 0x294, 0x28F});
        count = id == 0x28D;
        s += Chunk(id, count ? Pod(I(0, 9)) : id == 0x296 ? ServerData(last && n == 1) : Bytes(I(0, 9)));
    }
    return s + Cut(last, !count);
}
// The last `id` chunk's size made to pass its parent's end (one at the file's end): an unknown chunk more in it, then
// one that a loop going on past the end would take.
void Overlong(std::string &s, int id)
{
    std::vector<size_t> at;
    const std::string mark = Pod(uint16_t(id));
    for (size_t k = s.find(mark, 6); k != std::string::npos && k + 6 <= s.size(); k = s.find(mark, k + 1))
        if (Ref<uint32_t>(s.data(), uint32_t(k) + 2) == s.size() - k)
            at.push_back(k);
    if (at.empty())
        return;
    const size_t k = at.back();
    const std::string more = Chunk(1999, Bytes(I(0, 9)));
    const uint32_t size = uint32_t(s.size() - k + more.size());
    std::memcpy(&s[k + 2], &size, 4);
    const std::string entry = Chunk(2000, ServerString() + ServerString() + Bytes(45)), server = Chunk(0x296, entry);
    s += more + (id == 2000 ? entry : id == 0x291 || id == 0x295 ? Chunk(0x291, server) : server);
}
std::string ServerFile()
{
    g_cut = P(0.5);
    std::string s;
    for (int n = I(0, 4); n > 0; --n)
        s += P(0.1) ? Other(Pick({0x290, 0x292, 0x294, 0x296})) : Chunk(P(0.5) ? 0x291 : 0x295, ServerListData(n == 1));
    s = Chunk(P(0.95) ? 0x28A : I(0, 999), s + Cut(true, !s.empty()));
    if (P(0.15) && !g_cut)
        Overlong(s, Pick({0x294, 0x296, 2000, 0x291, 0x295}));
    return P(0.03) ? s.substr(0, size_t(I(0, 5))) : s;
}

// ---- a map sent ----
std::string StreamText() { return P(0.01) ? std::string(size_t(I(0xFF0, 0x1010)), 't') : MapName(); }
void Receive(void *map)
{
    static uint32_t buffer[0x4000];
    std::memset(buffer, 0, sizeof buffer);
    C_BitStream w(buffer, sizeof buffer * 8);
    w.WriteBits(U32(), I(0, 31));
    const uint32_t start = w.BitPosition();
    w.WriteString(StreamText().c_str());
    w.WriteString(StreamText().c_str());
    for (int k = 0; k < 7; ++k)
        w.WriteBits(U32(), 8);
    w.WriteString(StreamText().c_str());
    const int objectives = P(0.05) ? I(100, 255) : I(0, 4), items = P(0.05) ? I(100, 255) : I(0, 4);
    w.WriteBits(uint32_t(objectives), 8);
    for (int k = 0; k < objectives * 74; ++k)
        w.WriteBits(U32(), 1);
    w.WriteBits(uint32_t(items), 8);
    for (int k = 0; k < items; ++k)
        w.WriteBits(U32(), 32);
    const uint32_t end = w.BitPosition();
    w.SetBitPosition(start);
    g_side ? static_cast<C_MpMap *>(map)->Read(&w) : OThis<void>(0x006adc40, map, &w);
    Log("read to %d", int(w.BitPosition() - end));
}
void Send(void *map)
{
    static uint32_t buffer[0x4000];
    std::memset(buffer, 0, sizeof buffer);
    // (Each side's own stream: WriteBits calls its virtual Reserve.)
    C_BitStream p(buffer, sizeof buffer * 8);
    void *stream = &p;
    uint8_t o[0x14] = {};
    if (!g_side)
        OThis<void *>(0x0073d290, stream = o, buffer, uint32_t(sizeof buffer * 8));
    g_side ? static_cast<C_MpMap *>(map)->Write(&p) : OThis<void>(0x006adad0, map, stream);
    const uint32_t bits = Ref<uint32_t>(stream, 8) * 32 + Ref<uint32_t>(stream, 0xC);
    Put("sent " + N(int(bits)) + Hex(Raw(buffer, (bits + 7) / 8)));
}

// ---- the operations ----
#define SETTING(R, at, call) (g_side ? PS().call : OThis<R>(at, g_settings[0]))
void Operation()
{
    const int op = I(0, 23);
    Log("op %d", op);
    switch (op) {
    case 0:
        if (P(0.6))
            return;
        NewMapList();
        P(0.5) ? SETTING(void, 0x0061a730, Reset()) : g_side ? PG().LoadMapList() : OThis<void>(0x006189f0, OG());
        Dump(true);
        return;
    case 1: case 2: case 3: case 4: case 5:
        P(0.95) ? void(g_files[SETTINGS] = SettingsFile()) : void(g_files.erase(SETTINGS));
        SETTING(void, 0x0061a750, Load());
        break;
    case 6:
        g_writeFails = P(0.1);
        SETTING(void, 0x0061a7c0, Save());
        g_writeFails = false;
        SnapFiles();
        if (P(0.5) && g_files.count(SETTINGS))          // (its own file read back)
            SETTING(void, 0x0061a750, Load());
        break;
    case 7: case 8: case 9: case 10:
        P(0.95) ? void(g_files[SERVERS] = ServerFile()) : void(g_files.erase(SERVERS));
        SETTING(void, 0x0061a0f0, LoadServerList());
        break;
    case 11:
        g_writeFails = P(0.1);
        SETTING(void, 0x00619d00, SaveServerList());
        g_writeFails = false;
        SnapFiles();
        if (P(0.5) && g_files.count(SERVERS))
            SETTING(void, 0x0061a0f0, LoadServerList());
        break;
    case 12: {
        const int index = P(0.5) ? 0 : I(-2, 6);
        g_side ? PG().SelectRotation(index) : OThis<void>(0x00619af0, OG(), index);
        break;
    }
    case 13: case 14: {
        const int index = I(-2, 6);
        g_side ? PG().AddMap(index) : OThis<void>(0x00619930, OG(), index, 0);
        break;
    }
    case 15: {
        const int index = I(-2, 6);
        g_side ? PG().RemoveMap(index) : OThis<void>(0x00619730, OG(), index, 0);
        break;
    }
    case 16: {
        const int type = GameType() >= 0 && GameType() < 3 ? GameType() : 3;
        const int rotation = g_side ? PG().rotation : Ref<int>(OG(), 0x6C), count = int(Group(rotation, type).size());
        if (count) {
            const int from = I(0, count - 1), to = I(0, count - 1);
            g_side ? PG().MoveMap(from, to) : OThis<void>(0x00619780, OG(), from, to);
        }
        break;
    }
    case 17: {
        const int type = I(-1, 5);
        g_side ? PG().SetGameType(type) : OThis<void>(0x00619720, OG(), type);
        const uint8_t *const group = g_side ? reinterpret_cast<uint8_t *>(&PG().GetCurrentGroup()) : OThis<uint8_t *>(0x00617d50, OG());
        const uint8_t *const maps = g_side ? reinterpret_cast<uint8_t *>(&PG().GetCurrentMaps()) : OThis<uint8_t *>(0x00617da0, OG());
        const uint8_t *const rules = g_side ? reinterpret_cast<uint8_t *>(&PG().GetCurrentRules()) : OThis<uint8_t *>(0x00617dc0, OG());
        const uint8_t *const rotations = g_side ? reinterpret_cast<uint8_t *>(PG().rotations) : static_cast<uint8_t *>(OG()) + 0x70;
        const uint8_t *const list = g_side ? reinterpret_cast<uint8_t *>(PG().maps) : static_cast<uint8_t *>(OG()) + 0x1C;
        const int size = g_side ? int(sizeof(S_MpMapGroup)) : 0x14;
        Log("current %d %d %d", int(group - rotations) / size, int(maps - list) / size, int(rules - reinterpret_cast<uint8_t *>(Rules())));
        break;
    }
    case 18: {
        const int type = I(-1, 5), list = type >= 0 && type < 3 ? type : 3;
        const C_str name(P(0.95) ? MapName().c_str() : "");
        const void *const map = g_side ? PG().FindMap(type, name) : OThis<void *>(0x00617cc0, OG(), type, &name);
        Log("found %d", map ? MapIndex(list, map) : -1);
        return;
    }
    case 19: {
        const int kind = I(-1, 4), list = I(-1, 4), second = I(0, 1);
        g_side ? PS().SetListKind(kind) : OThis<void>(0x0061b090, g_settings[0], kind);
        const void *const got = g_side ? static_cast<void *>(&PS().GetList(list)) : OThis<void *>(0x0061b100, g_settings[0], list);
        Log("list %d", got == (g_side ? static_cast<void *>(&PS().m_servers2) : static_cast<uint8_t *>(g_settings[0]) + 0x18));
        std::vector<S_ServerEntry *> from = Servers(second);
        from.push_back(nullptr);
        const S_ServerEntry *const server = from[U32() % from.size()];
        Log("in %d %d", g_side ? PS().IsInFirstList(server) : OThis<bool>(0x0061b000, g_settings[0], server),
            g_side ? PS().IsInSecondList(server) : OThis<bool>(0x0061afc0, g_settings[0], server));
        break;
    }
    case 20:
        P(0.5) ? SETTING(void, 0x0061b040, CountServers()) : P(0.7) ? SETTING(void, 0x00619ca0, ResetServers()) : SETTING(void, 0x0061b0b0, ClearServers());
        break;
    case 21: {
        // The fields changed, as the menu's screens do; the filter's own chunk through its functions.
        for (int k = I(0, 5); k > 0; --k) {
            const int at = I(0, 4 * 22 - 1);
            reinterpret_cast<int *>(Rules())[at] = I(-5, 99999);
            Ref<uint8_t>(&Filter(), uint32_t(I(0, 0x11))) = uint8_t(U32());
        }
        g_cut = P(0.5);
        g_files["filter"] = Chunk(1, FilterData(true));
        C_chunk read;
        uint16_t id = 0;
        read.Open("filter", false);
        read.Descend(id);
        const bool loaded = g_side ? Filter().Load(read) : OThis<bool>(0x00616f10, &Filter(), &read);
        Log("filter loaded %d depth %d", loaded, read.m_depth);
        read.Close();
        g_files.erase("filter");
        if (P(0.3))
            g_side ? Filter().Reset() : OThis<void>(0x00616c50, &Filter());
        break;
    }
    default: {
        const int type = I(0, 3);
        const std::vector<void *> maps = Group(-1, type);
        if (maps.empty())
            return;
        void *const map = maps[U32() % maps.size()];
        Send(map);
        if (P(0.4)) {
            Receive(map);
            DumpMap(map);
            Send(map);
        }
        return;
    }
    }
    Dump(false);
}
int g_kept;
void Round()
{
    g_case = "Settings";
    std::map<std::string, std::string> files;
    g_files.clear();
    for (int tries = 0; tries < 5 && g_files.empty(); ++tries)
        NewMapList();
    files = g_files;
    const int operations = I(1, 40);
    int kept = 0;
    const std::mt19937 start = g_rng;
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        g_rng = start;
        StartSide(side, files);
        if (side) {
            g_settings[1] = new C_MpMenuSettings;
        } else {                                        // (the constructor is inline in the menu's start)
            g_settings[0] = std::calloc(1, 0x3A8);
            Ref<uint32_t>(g_settings[0], 0) = 0x00813ac0;
            ListKind() = 1;
            OThis<void>(0x0061a730, g_settings[0]);
        }
        Dump(true);
        for (int k = 0; k < operations; ++k)
            Operation();
        kept = int(Servers(1).size());                  // (the second list's servers are not deleted)
        if (side)
            delete &PS();
        else
            OThis<void *>(0x00626990, g_settings[0], 1);
        logs[side].swap(g_log);
    }
    ShowLogs(logs[0], logs[1]);
    CompareLogs(logs[0], logs[1]);
    g_kept = kept;
}
void RoundAndBlocks()
{
    const auto clear = [] {
        g_files.clear();
        std::vector<std::string>().swap(g_log);
    };
    clear();
    const int maps = g_maps.count, servers = g_servers.count;
    Round();
    clear();
    CHECK(g_maps.count == maps && g_servers.count == servers + g_kept, "%d maps, %d servers left (%d kept)", g_maps.count - maps, g_servers.count - servers, g_kept);
}

// The port's fixes (the original reads or writes out of bounds, or reads what nothing has set).
void Fixes()
{
    g_case = "Fixes";
    const char *const before[] = {"<OBJECTIVE value=\"1\"/>", "<AIRCRAFTATACK allied=\"1\" axis=\"2\"/>", "<BALANCED allied=\"1\" axis=\"2\"/>",
                                  "<ALLOWEDITEMS>1 2</ALLOWEDITEMS>", "<ALLOWEDITEMS version=\"0.1\"><ITEM/></ALLOWEDITEMS>", "<ALLOWEDPRESETS>a</ALLOWEDPRESETS>"};
    for (const char *part : before) {
        StartSide(1, {{LIST, std::string("<MAP_LIST>") + (std::strstr(part, "<ITEM/>") ? "" : part) + "<GAMESTYLE type=\"teamplay\">" +
                                 (std::strstr(part, "<ITEM/>") ? "" : part) + "<MAP name=\"m\" dir=\"d\"/></GAMESTYLE></MAP_LIST>"}});
        C_MpGameSetup setup;
        setup.LoadMapList();
        CHECK(setup.maps[1].maps.size() == 1, "%s before a map: %u maps", part, unsigned(setup.maps[1].maps.size()));
        if (setup.maps[1].maps.size() != 1)
            continue;
        const C_MpMap &map = *setup.maps[1].maps[0];
        CHECK(map.objectives.empty() && map.items.empty() && map.presets.Size() == 0 && map.aircraftAxis == -1 && map.balancedAxis == -1, "%s on the next map", part);
    }
    for (const int version : {0, 1}) {
        StartSide(1, {{LIST, version ? "<MAP_LIST><GAMESTYLE/><MAP name=\"m\" dir=\"d\"/></MAP_LIST>" : "<MAP_LIST><ALLOWEDITEMS version=\"0.1\"><ITEM/></ALLOWEDITEMS></MAP_LIST>"}});
        C_MpGameSetup setup;
        setup.LoadMapList();
        CHECK(setup.loaded && setup.maps[0].maps.empty() && setup.maps[3].maps.empty(), "a list without a map, %d", version);
    }
    for (const int index : {-1, 5, 0x7FFFFFFF, 4}) {
        StartSide(1, {{LIST, "<MAP_LIST><GAMESTYLE type=\"deathmatch\"><MAP name=\"m\" dir=\"d\"/></GAMESTYLE></MAP_LIST>"},
                      {"a", Chunk(1, Chunk(0x1B6, Chunk(0x1B5, Pod(index)) + Chunk(0x1A4, Chunk(0x4D2, Ended("M")))) + Chunk(0x1AF, Pod(7)))}});
        C_MpGameSetup setup;
        setup.LoadMapList();
        C_chunk chunk;
        uint16_t id = 0;
        chunk.Open("a", false);
        chunk.Descend(id);
        setup.Load(chunk);
        int maps = 0;
        for (const S_MpRotation &r : setup.rotations)
            maps += int(r.types[0].maps.size());
        CHECK(setup.port == 7 && maps == (index == 4), "rotation %d: port %d, %d maps", index, setup.port, maps);
    }
}

C_str *__attribute__((thiscall)) O_GetName(void *, C_str *out)
{
    Log("GetName");
    return new (out) C_str("Some One");
}
C_str *__attribute__((thiscall)) O_GetText(void *, C_str *out, int id)
{
    Log("text %x", id);
    return new (out) C_str("H&D 2 SERVER");
}

}  // namespace H

S_NetPlayer *g_netPlayerTable;                          // (bitstream.cpp's)
int g_netPlayerCount;
C_str C_PlayerProfile::GetName() const
{
    H::Log("GetName");
    return C_str("Some One");
}
C_str C_GameTexts::Get(int id) const
{
    H::Log("text %x", id);
    return C_str("H&D 2 SERVER");
}

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("mpgame_diff", exitCode))
        return exitCode;
    SetUpProfileKit();
    RedirectOriginal(0x006ae7e0, reinterpret_cast<const void *>(O_GetName));
    RedirectOriginal(0x006e5380, reinterpret_cast<const void *>(O_GetText));
    const int rounds = Rounds();
    g_round = -1;
    Fixes();
    for (g_round = 0; g_round < rounds; ++g_round)
        RoundAndBlocks();
    std::printf("mpgame_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
