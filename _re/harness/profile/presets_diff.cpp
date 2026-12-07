// The equipment menus' loadout presets and the missions' items (game/loadout_presets.cpp) against the original
// executable's (0x0067a3c0, 0x0067a3d0, 0x0067d450 .. 0x0067e850). loadout_presets.cpp is compiled into this file; the
// data files are in memory (profile_kit.inc). The profile's directory and the campaign's counts are the test's, logged.
//
// Each round: presets.def, the profile's user_presets.def and miss_itm.def (missing, of every version, cut off anywhere
// past the first header), then steps over every function. After each step: the answer, the calls, every preset's bytes,
// every record, the files written byte by byte.
//
// Not given (the original crashes, divides by zero, reads what it never set or past an array): a count of user
// presets under 24 that is not a multiple of four, a header cut off, more than 120 records or ten slots, a negative
// mission, a counted entry past the belt or backpack.
// build_presets_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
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
#include "game/loadout_presets.cpp"
#include "ls3d/igraph.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

namespace H {

#define TC __attribute__((thiscall))

struct S_OPresets {
    S_OVec<uint8_t *> presets, userPresets;
};
static_assert(sizeof(S_OPresets) == 0x20, "the original's presets");
struct S_ORecord {
    int kind, slots[30];
    S_OVec<std::pair<int, int>> required;               // +0x7C
};
static_assert(sizeof(S_ORecord) == 0x8C, "the original's mission items");
struct S_OItems {
    int first[50];
    S_ORecord *records[120];                            // +0xC8
    int campaign;                                       // +0x2A8
};
static_assert(sizeof(S_OItems) == 0x2AC, "the original's missions' items");
S_OPresets *g_orig;
C_LoadoutPresets *g_port;
S_OItems *g_origItems;
C_MissionItems *g_portItems;
C_Campaign *g_campaignRaw;                              // (the port's; the original's bytes)
uint8_t g_campaignBytes[0x200];

struct S_World {
    int current, operations, missions;
} g_w;

int CountOperations(int campaign)
{
    Log("CountOperations %d", campaign);
    return g_w.operations;
}
int CountMissions(int campaign, int operation)
{
    Log("CountOperationMissions %d %d", campaign, operation);
    return (g_w.missions + operation * 3) % 6;
}
int TC O_CountOperations(void *, int campaign) { return CountOperations(campaign); }
int TC O_CountMissions(void *, int campaign, int operation) { return CountMissions(campaign, operation); }
C_str *TC O_ProfileDirectory(void *, C_str *out)
{
    Log("GetProfileDirectory");
    return new (out) C_str("P\\x\\");
}
DWORD __stdcall O_CurrentDirectory(DWORD, char *buffer)
{
    buffer[0] = 0;
    return 0;
}

}  // namespace H

int C_Campaign::CountOperations(int campaign) { return H::CountOperations(campaign); }
int C_Campaign::CountOperationMissions(int campaign, int operation) { return H::CountMissions(campaign, operation); }
C_str C_GameProfile::GetProfileDirectory()
{
    H::Log("GetProfileDirectory");
    return C_str("P\\x\\");
}

namespace H {

const uint32_t FLAGS[] = {0, 2, 4, 0x10, 0x12, 0x22, 0x42, 0x80};

S_LoadoutPreset RandomPreset()
{
    S_LoadoutPreset p;
    std::memset(static_cast<void *>(&p), 0, sizeof p);
    std::snprintf(p.name, sizeof p.name, "preset %d", I(0, 999));
    int *const places[] = {&p.head, &p.hands, &p.longGun, &p.uniform, &p.backpack};
    for (int *place : places)
        *place = I(-1, 6);
    p.beltCount = P(0.1) ? I(-1, 0) : I(0, 14);
    for (S_PresetItem &item : p.belt)
        item.typeId = I(-1, 12), item.count = I(0, 9);
    p.backpackCount = P(0.1) ? I(-1, 0) : I(0, 32);
    for (S_PresetItem &item : p.backpackItems)
        item.typeId = I(-1, 40), item.count = I(0, 9);
    p.flags = P(0.5) ? Pick({0x12u, 0x22u, 0x42u, 4u}) : U32() & 0xFF;
    p.textId = I(-1, 9000);
    p.unknown1b4 = I(0, 99);
    return p;
}
// (Cut off: from the 8 bytes of the header on.)
std::string MaybeCut(std::string s)
{
    if (P(0.15))
        s.resize(size_t(I(8, int(s.size()))));
    return s;
}
std::string PresetBytes(const S_LoadoutPreset &p, int version) { return Raw(&p, version == 0 ? 0x1B0 : version == 1 ? 0x1B4 : 0x1B8); }
std::string PresetFile(bool user)
{
    const int version = I(0, 3);
    const int count = P(0.05) ? -I(0, 5) : user ? (P(0.5) ? I(24, 30) : 4 * I(1, 6)) : I(0, 12);
    std::string s = Pod(version) + Pod(count);
    for (int k = 0; k < count; ++k)
        s += PresetBytes(RandomPreset(), version);
    return MaybeCut(s);
}
std::string ItemsFile()
{
    const int version = I(0, 2), count = P(0.05) ? 120 : P(0.1) ? -1 : I(0, 70);
    std::string s = Pod(version) + Pod(I(0, 3)) + std::string(version == 1 ? 0x3C : 200, char(1)) + Pod(count);
    const size_t header = s.size();
    for (int k = 0; k < count; ++k) {
        const int present = P(0.4) ? 0 : I(1, 2);
        s += Pod(present);
        if (!present)
            continue;
        const int slots = P(0.5) ? 10 : I(0, 10), pairs = P(0.05) ? -1 : I(0, 4);
        s += Pod(I(0, 9)) + Pod(slots);
        for (int j = 0; j < slots * 3; ++j)
            s += Pod(I(-1, 99));
        s += Pod(pairs);
        for (int j = 0; j < pairs; ++j)
            s += Pod(I(-1, 12)) + Pod(I(0, 9));
    }
    if (P(0.2))
        s.resize(size_t(I(P(0.1) ? 8 : int(header), int(s.size()))));
    // (Never cut off within a -1: its first bytes are a count past the records or of millions of pairs.)
    while (s.size() % 4 && s.back() == char(0xFF))
        s.pop_back();
    return s;
}

void SetWorld(int side, const S_World &w)
{
    g_w = w;
    if (side) {
        g_gameProfile.m_campaign = g_campaignRaw;
        g_campaignRaw->m_current = w.current;
    } else {
        Ref<void *>(OriginalAt<uint8_t *>(0x008aea0c), 4) = g_campaignBytes;
        Ref<int>(g_campaignBytes, 0xE8) = w.current;
    }
}
S_World RandomWorld() { return S_World{I(0, 1), P(0.1) ? 0 : I(0, 12), I(0, 5)}; }

// ---- the snapshot ----
size_t Count(int side, bool user)
{
    return side ? (user ? g_port->m_userPresets : g_port->m_presets).size() : (user ? g_orig->userPresets : g_orig->presets).Size();
}
uint8_t *PresetAt(int side, bool user, size_t k)
{
    return side ? reinterpret_cast<uint8_t *>((user ? g_port->m_userPresets : g_port->m_presets)[k])
                : (user ? g_orig->userPresets : g_orig->presets).first[k];
}
void Snap(int side)
{
    for (int user = 0; user < 2; ++user)
        for (size_t k = 0; k < Count(side, user); ++k)
            g_log.push_back((user ? "user " : "preset ") + std::to_string(k) + " " + Hex(Raw(PresetAt(side, user, k), 0x1B8)));
    const S_OItems *o = g_origItems;
    const C_MissionItems *p = g_portItems;
    std::string s = "campaign " + std::to_string(side ? p->m_campaign : o->campaign) + " first";
    for (int k = 0; k < 50; ++k)
        s += " " + std::to_string(side ? p->m_first[k] : o->first[k]);
    g_log.push_back(s);
    for (int k = 0; k < 120; ++k) {
        const void *record = side ? static_cast<const void *>(p->m_records[k]) : o->records[k];
        if (!record)
            continue;
        s = "record " + std::to_string(k) + " " + Hex(Raw(record, 0x7C)) + " required";
        const size_t n = side ? p->m_records[k]->required.size() : o->records[k]->required.Size();
        for (size_t j = 0; j < n; ++j) {
            const std::pair<int, int> &r = side ? p->m_records[k]->required[j] : o->records[k]->required.first[j];
            s += " " + std::to_string(r.first) + "/" + std::to_string(r.second);
        }
        g_log.push_back(s);
    }
    SnapFiles();
}

// ---- the steps ----
enum { OP_CLEAR_PLACES, OP_COUNT_ITEMS, OP_CLEAR, OP_ADD, OP_LOAD, OP_SAVE, OP_CREATE, OP_GET, OP_RELEASE, OP_SETUP, OP_LOAD_ITEMS, OP_REQUIRED,
       OP_RECORD, OP_WORLD, OP_FILES, OP_COUNT };
const int WEIGHTS[OP_COUNT] = {4, 10, 2, 3, 5, 5, 2, 12, 1, 4, 4, 8, 6, 3, 2};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c;
    S_World world;
    std::string items;                                  // (OP_FILES: another miss_itm.def)
};
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    return S_Op{kind, I(0, 9999), I(0, 99), I(0, 99), RandomWorld(), kind == OP_FILES ? ItemsFile() : std::string()};
}

// (A saved list that began with presets added one by one can have a count the original's Load crashes on.)
bool LoadableUserFile()
{
    const auto file = g_files.find("P\\x\\user_presets.def");
    if (file == g_files.end() || file->second.size() < 8)
        return true;
    int count;
    std::memcpy(&count, file->second.data() + 4, 4);
    return count <= 0 || count >= 24 || count % 4 == 0;
}

void Run(int side, const S_Op &op)
{
    const bool o = side == 0, user = op.c & 1;
    g_opCounts[op.kind] += side;
    S_OPresets *os = g_orig;
    C_LoadoutPresets *ps = g_port;
    const size_t n = Count(side, user);
    uint8_t *const preset = n ? PresetAt(side, user, size_t(op.a) % n) : nullptr;
    S_LoadoutPreset *const portPreset = reinterpret_cast<S_LoadoutPreset *>(preset);
    switch (op.kind) {
    case OP_CLEAR_PLACES:
        if (preset)
            o ? OThis<void>(0x0067a3d0, preset) : portPreset->ClearPlaces();
        else {
            S_PresetItem item;
            item.typeId = item.count = 5;
            o ? OThis<void>(0x0067a3c0, &item) : item.Reset();
            Log("item %d %d", item.typeId, item.count);
        }
        break;
    case OP_COUNT_ITEMS:
        if (preset)
            Log("CountItems %d -> %d", op.b % 14 - 1, o ? OThis<int>(0x0067d450, preset, op.b % 14 - 1) : portPreset->CountItems(op.b % 14 - 1));
        break;
    case OP_CLEAR:
        o ? OThis<void>(0x0067d4d0, os) : ps->Clear();
        break;
    case OP_ADD:
        if (o)
            OThis<void>(user ? 0x0067d770 : 0x0067d580, os);
        else
            Log("added %d", (user ? ps->AddUserPreset() : ps->AddPreset()) == (user ? ps->m_userPresets : ps->m_presets).back());
        if (o)
            Log("added 1");
        break;
    case OP_LOAD:
        if (!LoadableUserFile())
            break;
        Log("Load -> %d", o ? OThis<uint8_t>(0x0067d960, os) : int(ps->Load()));
        break;
    case OP_SAVE:
        Log("SaveUser -> %d", o ? OThis<uint8_t>(0x0067dc30, os) : int(ps->SaveUser()));
        break;
    case OP_CREATE:
        o ? OThis<void>(0x0067def0, os) : ps->CreateUserPresets();
        break;
    case OP_GET: {
        const uint32_t flags = FLAGS[op.a % 8];
        const int index = op.b % 10 - 1;
        const void *found = o ? OThis<void *>(user ? 0x0067de90 : 0x0067de40, os, index, flags) : user ? ps->GetUserPreset(index, flags) : ps->GetPreset(index, flags);
        int at = -1;
        for (size_t k = 0; k < n; ++k)
            if (PresetAt(side, user, k) == found)
                at = int(k);
        Log("GetPreset %d %d %x -> %d %d", user, index, flags, at, found != nullptr);
        break;
    }
    case OP_RELEASE:
        o ? OThis<void>(0x0067e490, g_origItems) : g_portItems->Release();
        break;
    case OP_SETUP:
        o ? OThis<void>(0x0067e500, g_origItems) : g_portItems->Setup();
        break;
    case OP_LOAD_ITEMS:
        Log("Load -> %d", o ? OThis<uint8_t>(0x0067e650, g_origItems) : int(g_portItems->Load()));
        break;
    case OP_REQUIRED: {
        void *record = nullptr;
        for (int k = op.a % 120; k < 120 && !record; ++k)
            record = o ? static_cast<void *>(g_origItems->records[k]) : g_portItems->m_records[k];
        if (record)
            Log("GetRequiredCount -> %d", o ? OThis<int>(0x0067e410, record, op.b % 14 - 1) : static_cast<S_MissionItems *>(record)->GetRequiredCount(op.b % 14 - 1));
        break;
    }
    case OP_RECORD: {
        const int mission = op.b < 40 ? op.b : op.b < 60 ? 75 + op.b : op.b < 80 ? 45 + op.b : op.b + 100;
        const void *record = o ? OThis<void *>(0x0067e620, g_origItems, mission) : g_portItems->GetMissionRecord(mission);
        int at = -1;
        for (int k = 0; k < 120; ++k)
            if (record && record == (o ? static_cast<void *>(g_origItems->records[k]) : g_portItems->m_records[k]))
                at = k;
        Log("GetMissionRecord %d -> %d %d", mission, at, record != nullptr);
        break;
    }
    case OP_WORLD:
        SetWorld(side, op.world);
        break;
    case OP_FILES:
        g_writeFails = op.a & 1;
        if (op.b >= 40)
            g_files["GameData\\miss_itm.def"] = op.items;
        if (op.b < 30)
            g_files.erase("P\\x\\user_presets.def");
        break;
    default:
        break;
    }
}

void TestRound()
{
    std::map<std::string, std::string> files;
    if (P(0.95))
        files["GameData\\presets.def"] = PresetFile(false);
    if (P(0.8))
        files["P\\x\\user_presets.def"] = PresetFile(true);
    if (P(0.95))
        files["GameData\\miss_itm.def"] = ItemsFile();
    const S_World world = RandomWorld();
    const bool destructor = P(0.5);
    std::vector<S_Op> ops;
    for (int n = I(3, 20); n > 0; --n)
        ops.push_back(RandomOp());
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        g_writeFails = false;
        SetWorld(side, world);
        if (side) {
            g_port = new C_LoadoutPresets();
            g_portItems = new C_MissionItems();
        } else {
            g_orig = static_cast<S_OPresets *>(std::calloc(1, sizeof(S_OPresets)));
            g_origItems = static_cast<S_OItems *>(std::calloc(1, sizeof(S_OItems)));
            OThis<void *>(0x0067e460, g_origItems);
        }
        Snap(side);
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op);
            Snap(side);
        }
        if (side) {
            if (!destructor)
                g_portItems->Release();
            delete g_port;
            delete g_portItems;
        } else {
            OThis<void>(0x0067f400, g_orig);
            OThis<void>(0x0067e490, g_origItems);
            std::free(g_orig);
            std::free(g_origItems);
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
        {0x006b9320, reinterpret_cast<const void *>(O_CountOperations)},
        {0x006b93c0, reinterpret_cast<const void *>(O_CountMissions)},
        {0x006b7420, reinterpret_cast<const void *>(O_ProfileDirectory)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    // (SaveUser's GetCurrentDirectoryA, its answer not used.)
    *OriginalAt<void **>(0x0080f1a0) = reinterpret_cast<void *>(O_CurrentDirectory);
    g_campaignRaw = static_cast<C_Campaign *>(std::calloc(1, sizeof(C_Campaign)));
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("presets_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Presets";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("presets_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\npresets_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
