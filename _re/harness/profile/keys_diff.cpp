// The player's key bindings (game/key_bindings.cpp) against the original executable's (0x006a8470 .. 0x006ac4f8).
// key_bindings.cpp is compiled into this file; the chunks are real on both sides over data files in memory
// (profile_kit.inc). The controls' Bind, the texts, the language, the graph's key names and their conversion are the
// test's, logged.
//
// Each round: a layout or random bindings, then steps over every function (private ones too), the bindings and the mode
// poked between; files of every version, chunks unknown, missing or empty. After each step: the answer, the calls,
// every binding, the files written byte by byte.
//
// Not given (the original never ends, reads what it never set or overruns a buffer): a last record shorter than 0x1C
// bytes, a key name with '%' (the original's format), a replaced text over 2,047 chars. Where no chunk could be entered
// the original leaves the parent as well (the port's fix): the chunk's place is not compared then. A binding's 3 pad
// bytes are the original's stack garbage in its layouts: zeroed on both sides.
// build_keys_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED, HD2_INTERFACE_SHOW (a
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
#include "game/key_bindings.cpp"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "profile_kit.inc"

namespace H {

#define FC __attribute__((fastcall))
#define TC __attribute__((thiscall))

struct S_OBindings {
    S_OVec<S_KeyBinding> bindings;
    int mode;                                           // +0x10
};
static_assert(sizeof(S_OBindings) == 0x14, "the original's key bindings");
S_OBindings *g_orig;
C_KeyBindings *g_port;

std::string g_language;
bool g_emptyTexts;

// ---- what both sides call ----
void ControlsBind(int action, int device, int key, int unknown, int direction)
{
    Log("controls Bind %d %d %x %d %d", action, device, key, unknown, direction);
}
void TC O_ControlsBind(void *, int action, int device, int key, int unknown, int direction)
{
    ControlsBind(action, int16_t(device), uint16_t(key), unknown, direction);
}
C_str TextOf(int id)
{
    Log("text %x", id);
    return g_emptyTexts ? C_str() : C_str(("T" + std::to_string(id)).c_str());
}
C_str *TC O_TextsGet(void *, C_str *out, int id) { return new (out) C_str(TextOf(id)); }
bool IsLanguage(const char *language)
{
    Log("IsLanguage %s", language);
    return g_language == language;
}
bool TC O_IsLanguage(void *, const char *language) { return IsLanguage(language); }
const wchar_t *__stdcall G_GetKeyName(void *, int key)
{
    static const wchar_t *const names[] = {L"a", L"Q", L"", L"LEFT SHIFT", L"num ENTER", L"x1", L"\u00E9T\u00C9", L"7",
                                           L"A VERY LONG NAME OF A KEY 0123456789 AND MORE"};
    Log("graph GetKeyName %d", key);
    return names[key % 9];
}
void FC F_WideToAnsi(char *out, const wchar_t *text, int maxLength)
{
    Log("WideToAnsi %d", maxLength);
    int n = 0;
    for (; text[n] && n < maxLength; ++n)
        out[n] = char(text[n]);
    out[n] = '\0';
}

}  // namespace H

void C_Controls::Bind(int action, int16_t device, uint16_t key, int unknown, int direction)
{
    H::ControlsBind(action, device, key, unknown, direction);
}
C_str C_GameTexts::Get(int id) const { return H::TextOf(id); }
bool C_GameProfile::IsLanguage(const char *language) { return H::IsLanguage(language); }
void WideToAnsi(char *out, const wchar_t *text, int maxLength) { H::F_WideToAnsi(out, text, maxLength); }

namespace H {

int Device() { return P(0.9) ? I(0, 2) : Pick({3, -1, 0x10001}); }
int Key(int device)
{
    if (P(0.1))
        return Pick({0, 0x10100, 0x10001, 0xFFFF, 0x1C8});
    if (device == BINDING_DEVICE_MOUSE)
        return Pick({1, 2, 4, 8, 0x10, 0x100, 0x200, 0x300, 3});
    static const int NAMED[] = {0x0E, 0x1D, 0x29, 0x2A, 0x36, 0x37, 0x38, 0x39, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E,
                                0x4F, 0x50, 0x51, 0x52, 0x53, 0x9C, 0x9D, 0xB5, 0xB8};
    static const int RESERVED[] = {0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58, 1, 0xC5};
    return P(0.5) ? Pick(NAMED) : P(0.2) ? Pick(RESERVED) : I(0, 255);
}
S_KeyBinding RandomBinding()
{
    S_KeyBinding b;
    std::memset(static_cast<void *>(&b), 0, sizeof b);
    b.action = I(0, 63);
    b.device = int16_t(Device());
    b.key = uint16_t(Key(b.device));
    b.direction = P(0.6) ? 0 : I(1, 3);
    b.mode = P(0.9) ? I(1, 3) : Pick({0, 4});
    b.group = P(0.9) ? I(0, 2) : -1;
    b.textId = P(0.3) ? Pick({0xB28, 0xB20}) : I(0xAF1, 0xB38);
    b.changed = P(0.5);
    return b;
}
std::vector<S_KeyBinding> RandomBindings()
{
    std::vector<S_KeyBinding> v;
    for (int n = P(0.1) ? 0 : I(1, 14); n > 0; --n) {
        v.push_back(RandomBinding());
        // (The key of one before: conflicts.)
        if (v.size() > 1 && P(0.5)) {
            const S_KeyBinding &o = v[size_t(I(0, int(v.size()) - 2))];
            v.back().device = o.device;
            v.back().key = o.key;
            v.back().direction = o.direction;
        }
    }
    return v;
}

// ---- the files: the bindings in a parent chunk, others behind it ----
struct S_File {
    std::string bytes;
    bool entered;                                       // (the last chunk asked for could be entered)
};
S_File RandomFile()
{
    const int kind = I(0, 19);
    std::string s;
    if (kind == 0)
        return {Chunk(0x25A6, ""), false};
    if (kind == 1)
        return {Chunk(0x25A6, "abc"), false};
    const std::string version = Chunk(kind == 2 ? 0x22B7 : 0x22B8, kind == 3 ? std::string() : Pod(kind == 4 ? 0x41 : 0x42));
    if (kind == 3)
        return {Chunk(0x25A6, Chunk(0x22B8, Pod(Pick({0, 0x43})))), true};
    if (kind == 5 || kind == 6)
        return {Chunk(0x25A6, version + (kind == 5 ? "" : "xy")), false};
    for (const S_KeyBinding &b : RandomBindings()) {
        std::string raw = Raw(&b, sizeof b);
        raw[0x18] = char(Pick({0, 1, 7}));
        s += raw;
    }
    return {Chunk(0x25A6, version + Chunk(kind == 7 ? 0x22BA : 0x22B9, s) + (P(0.2) ? Chunk(5, "zz") : "")) + Chunk(0x25A5, "options"), true};
}

// ---- the snapshot ----
S_KeyBinding *First(int side) { return side ? g_port->m_bindings.data() : g_orig->bindings.first; }
size_t Count(int side) { return side ? g_port->m_bindings.size() : g_orig->bindings.Size(); }
void ZeroPads(int side)
{
    for (size_t k = 0; k < Count(side); ++k)
        std::memset(&Ref<uint8_t>(First(side) + k, 0x19), 0, 3);
}
void Snap(int side)
{
    ZeroPads(side);
    std::string s = "mode " + std::to_string(side ? g_port->m_mode : g_orig->mode) + " bindings " + std::to_string(Count(side));
    g_log.push_back(s);
    for (size_t k = 0; k < Count(side); ++k)
        g_log.push_back(std::to_string(k) + " " + Hex(Raw(First(side) + k, sizeof(S_KeyBinding))));
    SnapFiles();
}

// ---- the steps ----
enum {
    OP_RESERVED, OP_COUNT_OF, OP_GROUP, OP_FIND, OP_BIND, OP_UNBOUND, OP_SET_MODE, OP_APPLY_MODE, OP_APPLY_CHANGED, OP_SAVE, OP_LOAD,
    OP_DEFAULTS, OP_KEY_NAME, OP_NAME, OP_TAGS, OP_TAG, OP_POKE, OP_POKE_MODE, OP_COUNT
};
const int WEIGHTS[OP_COUNT] = {2, 1, 5, 5, 14, 5, 4, 3, 5, 4, 8, 3, 3, 16, 10, 4, 8, 4};
int g_opCounts[OP_COUNT];
struct S_Op {
    int kind, a, b, c, device, key, direction;
    std::string text;
    std::vector<S_KeyBinding> bindings;
};
std::string RandomText()
{
    std::string s = P(0.5) ? "" : P(0.1) ? std::string(size_t(I(1020, 1026)), 'p') : "Press ";
    for (int n = P(0.1) ? 0 : I(1, 2); n > 0; --n) {
        s += KEY_TAGS[I(0, 35)].tag;
        s += P(0.4) ? "" : " now";
    }
    return P(0.05) ? s + "<Nothing>" : s;
}
S_Op RandomOp()
{
    int all = 0;
    for (int w : WEIGHTS)
        all += w;
    int at = I(0, all - 1), kind = 0;
    while (at >= WEIGHTS[kind])
        at -= WEIGHTS[kind++];
    S_Op op{kind, I(0, 99), I(0, 99), I(0, 99), Device(), 0, P(0.6) ? 0 : I(1, 3), RandomText(), {}};
    op.key = Key(op.device);
    if (kind == OP_POKE)
        op.bindings = RandomBindings();
    return op;
}
#define B(x) int((x) & 0xFF)

void Run(int side, const S_Op &op, const S_File &file)
{
    const bool o = side == 0;
    g_opCounts[op.kind] += side;
    S_OBindings *os = g_orig;
    C_KeyBindings *ps = g_port;
    const int count = int(Count(side));
    const int index = op.c < 4 ? (op.c < 1 ? -1 : op.c < 2 ? INT32_MIN : op.c < 3 ? count : count + 5) : count ? (op.a * 100 + op.b) % count : 0;
    switch (op.kind) {
    case OP_RESERVED:
        for (int k = 0; k < 256; ++k)
            if (o ? B(OriginalAt<uint32_t(__stdcall *)(int)>(0x006a84e0)(k)) : int(C_KeyBindings::IsReservedKey(uint8_t(k))))
                Log("reserved %d", k);
        break;
    case OP_COUNT_OF:
        Log("GetCount -> %d", o ? OThis<int>(0x006a8510, os) : ps->GetCount());
        break;
    case OP_GROUP: {
        int position = 77, text = 78, group = 79;
        o ? OThis<void>(0x006a8540, os, index, &position) : ps->GetGroupPosition(index, &position);
        o ? OThis<void>(0x006a85b0, os, index, &text, &group) : ps->GetTextAndGroup(index, &text, &group);
        Log("group of %d -> %d, %x %d", index, position, text, group);
        break;
    }
    case OP_FIND: {
        const bool real = count && op.a < 60;
        const int action = real ? First(side)[op.b % count].action : op.b, mode = real && op.a < 50 ? First(side)[op.b % count].mode : op.a % 5;
        Log("Find %d %d -> %d", action, mode, o ? OThis<int>(0x006a8610, os, action, mode) : ps->Find(action, mode));
        break;
    }
    case OP_BIND: {
        int device = op.device, key = op.key, direction = op.direction;
        if (count && op.b < 50) {                       // (another's key)
            const S_KeyBinding &from = First(side)[op.b % count];
            device = from.device;
            key = from.key;
            direction = from.direction;
        }
        Log("Bind %d %d %x %d -> %d", index, device, key, direction,
            o ? B(OThis<uint32_t>(0x006a8670, os, index, device, key, direction)) : int(ps->Bind(index, device, key, direction)));
        break;
    }
    case OP_UNBOUND:
        Log("FindUnbound -> %d", o ? OThis<int>(0x006a8860, os) : ps->FindUnbound());
        break;
    case OP_SET_MODE:
        o ? OThis<void>(0x006a8940, os, op.a % 5) : ps->SetMode(op.a % 5);
        break;
    case OP_APPLY_MODE:
        o ? OThis<void>(0x006a88e0, os, op.a % 5) : ps->ApplyMode(op.a % 5);
        break;
    case OP_APPLY_CHANGED:
        o ? OThis<void>(0x006a8970, os) : ps->ApplyChanged();
        break;
    case OP_SAVE: {
        C_chunk chunk;
        if (op.a >= 10)
            chunk.Open("keys.sav", true);
        Log("Save -> %d", o ? B(OThis<uint32_t>(0x006a8a20, os, &chunk)) : int(ps->Save(chunk)));
        chunk.Close();
        break;
    }
    case OP_LOAD: {
        C_chunk chunk;
        const bool open = op.a >= 5;
        uint16_t id = 0;
        if (open)
            chunk.Open("keys.bin", false);
        chunk.Descend(id);
        const int ok = o ? B(OThis<uint32_t>(0x006a8bb0, os, &chunk)) : int(ps->Load(chunk));
        Log("Load -> %d", ok);
        if (file.entered && open)
            Log("depth %d at %d", chunk.m_depth, chunk.GetPosition());
        chunk.Close();
        break;
    }
    case OP_DEFAULTS:
        o ? OThis<void>(0x006a8e90, os, op.a % 3) : ps->SetDefaults(op.a % 3);
        break;
    case OP_KEY_NAME: {
        if (!OriginalHas(0x006ab7d0))                       // (the server names no keys)
            break;
        C_str name;
        o ? void(OFast<C_str *>(0x006ab7d0, &name, uint32_t(op.key & 0xFF))) : void(name = GetKeyName(uint8_t(op.key)));
        g_log.push_back("GetKeyName " + Quote(name));
        break;
    }
    case OP_NAME: {
        C_str name;
        o ? void(OThis<C_str *>(0x006ab840, os, &name, index)) : void(name = ps->GetBindingName(index));
        g_log.push_back("GetBindingName " + std::to_string(index) + " " + Quote(name));
        break;
    }
    case OP_TAGS: case OP_TAG: {
        if (op.kind == OP_TAG && !OriginalHas(0x006ac130))  // (not in the server)
            break;
        C_str out(op.b & 1 ? "before" : "");
        const char *text = op.text.c_str();
        const int ok = op.kind == OP_TAGS ? (o ? B(OThis<uint32_t>(0x006ac470, os, &out, text)) : int(ps->ReplaceTags(&out, text)))
                                          : (o ? B(OThis<uint32_t>(0x006ac130, os, &out, text, op.a % 36)) : int(ps->ReplaceTag(&out, text, op.a % 36)));
        g_log.push_back("ReplaceTags " + std::to_string(ok) + " " + Quote(out));
        break;
    }
    case OP_POKE:
        if (o) {
            // (Room exactly as wide as the bindings: the next layout grows it.)
            std::free(os->bindings.first);
            const size_t n = op.bindings.size();
            os->bindings.first = n ? static_cast<S_KeyBinding *>(std::malloc(n * sizeof(S_KeyBinding))) : nullptr;
            os->bindings.last = os->bindings.end = os->bindings.first + n;
            if (n)
                std::memcpy(static_cast<void *>(os->bindings.first), op.bindings.data(), n * sizeof(S_KeyBinding));
        } else
            ps->m_bindings = op.bindings;
        break;
    case OP_POKE_MODE:
        (o ? os->mode : ps->m_mode) = op.a < 80 ? 2 + op.b % 2 : op.b % 5;
        g_language = op.a < 25 ? "German" : op.a < 50 ? "Czech" : op.a < 75 ? "Spanish" : "english";
        g_emptyTexts = op.b < 10;
        break;
    default:
        break;
    }
}

void TestRound()
{
    const S_File file = RandomFile();
    const std::map<std::string, std::string> files = {{"keys.bin", file.bytes}};
    std::vector<S_Op> ops;
    for (int n = I(3, 25); n > 0; --n)
        ops.push_back(RandomOp());
    if (P(0.8))
        ops[0].kind = Pick({OP_DEFAULTS, OP_POKE, OP_POKE, OP_LOAD});
    if (ops[0].kind == OP_POKE)
        ops[0].bindings = RandomBindings();
    std::vector<std::string> logs[2];
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        g_language = "english";
        g_emptyTexts = false;
        if (side)
            g_port = new C_KeyBindings();
        else {
            g_orig = static_cast<S_OBindings *>(std::calloc(1, sizeof(S_OBindings)));
            OThis<void *>(0x006a8470, g_orig);
        }
        Snap(side);
        for (const S_Op &op : ops) {
            Log("-- %d", op.kind);
            Run(side, op, file);
            Snap(side);
        }
        if (side)
            delete g_port;
        else {
            OThis<void>(0x006a8490, g_orig);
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
        {0x006c7790, reinterpret_cast<const void *>(O_ControlsBind)},
        {0x006e5380, reinterpret_cast<const void *>(O_TextsGet)},
        {0x006b6a70, reinterpret_cast<const void *>(O_IsLanguage)},
        {0x006c90c0, reinterpret_cast<const void *>(F_WideToAnsi)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
    g_graphVt[0xD0 / 4] = reinterpret_cast<void *>(G_GetKeyName);
    g_log.clear();
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("keys_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Keys";
    for (g_round = 0; g_round < rounds; ++g_round)
        TestRound();
    std::printf("keys_diff: steps");
    for (int n : g_opCounts)
        std::printf(" %d", n);
    std::printf("\nkeys_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
