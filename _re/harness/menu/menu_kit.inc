// What the menus' differential tests share (game/screen.cpp, menu_state.cpp and the menus against the original's), over
// interface/interface_kit.inc and profile/profile_kit.inc (side 0: the original's, 1: the port's):
// - the messages (LogMessage: the values a message has, the callbacks and objects by name), the posted ones (the
//   original's deque at 0x008ae590 read back and emptied, the port's g_controlMessages: control.cpp is linked);
// - the descriptions of menus, screens and controls, the original's layouts beside the port's, logged whole;
// - fake controls (each side's own class or block) whose virtual functions log, answering g_answers in turn.
#include "game/control.h"
#include "game/screen.h"

namespace H {

#define TC __attribute__((thiscall))

template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }
std::string HexWord(uint32_t v)
{
    char text[16];
    std::snprintf(text, sizeof text, "%x", unsigned(v));
    return text;
}

// ---- the words that are pointers: functions (the port's, the original's address, a name), a part's objects ----
struct S_FnName {
    uintptr_t port, orig;
    const char *name;
};
std::vector<S_FnName> g_fnNames;
template <class T> void NameFn(T port, uint32_t orig, const char *name)
{
    g_fnNames.push_back(S_FnName{reinterpret_cast<uintptr_t>(port), orig, name});
}
std::string Word(uintptr_t w)
{
    if (w == 0)
        return "0";
    if (!g_side)
        w = OriginalFunction(uint32_t(w));  // (the server passes its functions' thunks)
    for (const S_FnName &f : g_fnNames)
        if (w == (g_side ? f.port : f.orig))
            return f.name;
    const std::string n = Name(reinterpret_cast<const void *>(w));
    return n == "?" ? HexWord(uint32_t(w)) : n;
}

// ---- the messages ----
// The values a message does not have are left unset by the original's constructors: those of these codes are compared.
std::vector<uint32_t> g_value2Codes = {0x1000007, 0x1000015}, g_value3Codes = {0x1000007}, g_noValueCodes;   // (the last: no value; a control asked: no target)
bool HasCode(const std::vector<uint32_t> &codes, uint32_t id) { return std::find(codes.begin(), codes.end(), id & 0x3000FFF) != codes.end(); }
// (A part's text for a value2 that points to something: "" for the others.)
std::string (*g_value2Text)(const S_ControlMessage &m);
std::string MessageText(const S_ControlMessage &m, bool direct = false)
{
    std::string value2 = g_value2Text ? g_value2Text(m) : "";
    if (value2.empty())
        value2 = HasCode(g_value2Codes, m.id) ? Word(m.value2) : "-";
    return (direct && HasCode(g_noValueCodes, m.id) ? "-" : HexWord(m.target)) + " " + HexWord(m.id) + " " + (HasCode(g_noValueCodes, m.id) ? "-" : HexWord(m.value)) + " " + value2 + " " +
           (HasCode(g_value3Codes, m.id) ? Word(m.value3) : "-") + " " + Quote(m.text);
}
void LogMessage(const std::string &what, const S_ControlMessage &m) { g_log.push_back(what + " " + MessageText(m, what[0] == 'c')); }
struct S_ODeque {                                       // (MSVC 6's; blocks of 170 messages)
    uint32_t allocator;
    S_ControlMessage *first, *last, *next, **map;
    S_ControlMessage *lastFirst, *lastLast, *lastNext, **lastMap;
    S_ControlMessage **blocks;
    uint32_t mapSize, size;
};
std::vector<S_ControlMessage> DequeMessages(uint32_t at)
{
    std::vector<S_ControlMessage> out;
    const S_ODeque &d = *OriginalAt<S_ODeque *>(at);
    const S_ControlMessage *m = d.next, *last = d.last;
    S_ControlMessage **map = d.map;
    for (uint32_t k = 0; k < d.size; ++k, ++m) {
        if (m == last) {
            m = *++map;
            last = m + 4096 / 0x18;
        }
        out.push_back(*m);
    }
    return out;
}
// The messages posted since the last time, logged and taken off. (The original's blocks are left.)
void TakePosted()
{
    if (g_side) {
        for (const S_ControlMessage &m : g_controlMessages)
            LogMessage("posted", m);
        g_controlMessages.clear();
        return;
    }
    for (const S_ControlMessage &m : DequeMessages(0x008ae590))
        LogMessage("posted", m);
    *OriginalAt<S_ODeque *>(0x008ae590) = S_ODeque();
}

// ---- the descriptions ----
struct S_ODesc {                                        // S_ControlDesc
    uint32_t vtable;
    C_str name;
    uint32_t id;
    int type;
    S_OVec<S_ControlMessage> messages;
    S_OVec<C_str> strings;
    S_OVec<S_ODesc *> children;
};
struct S_OScreenDesc {                                  // S_ScreenDesc
    uint32_t vtable;
    S_OVec<S_ControlMessage> messages;
    S_OVec<C_str> strings;
    S_OVec<S_ODesc *> controls;
    uint32_t unknown34;
    C_str file, name;
    uint32_t id;
};
struct S_OMenuDesc {                                    // S_MenuDesc
    uint32_t vtable;
    S_OVec<S_OScreenDesc *> screens;
};
static_assert(sizeof(S_ODesc) == 0x40 && sizeof(S_OScreenDesc) == 0x44 && sizeof(S_OMenuDesc) == 0x14, "the original's descriptions");
// Either side's lists.
template <class T> size_t Size(const std::vector<T> &v) { return v.size(); }
template <class T> size_t Size(const S_OVec<T> &v) { return v.Size(); }
template <class T> const T *Data(const std::vector<T> &v) { return v.data(); }
template <class T> const T *Data(const S_OVec<T> &v) { return v.first; }
template <class D> void LogDescLists(const std::string &indent, const D &d)
{
    for (size_t k = 0; k < Size(d.messages); ++k)
        LogMessage(indent + " message", Data(d.messages)[k]);
    for (size_t k = 0; k < Size(d.strings); ++k)
        g_log.push_back(indent + " string " + Quote(Data(d.strings)[k]));
}
template <class D> void LogControlDesc(const D &d, const std::string &indent = " ")
{
    g_log.push_back(indent + "control " + Quote(d.name) + " " + HexWord(d.id) + " type " + std::to_string(d.type));
    LogDescLists(indent, d);
    for (size_t k = 0; k < Size(d.children); ++k)
        LogControlDesc(*Data(d.children)[k], indent + " ");
}
template <class D> void LogScreenDesc(const D &d)
{
    g_log.push_back("screen " + Quote(d.name) + " file " + Quote(d.file) + " " + HexWord(d.id));
    LogDescLists("", d);
    for (size_t k = 0; k < Size(d.controls); ++k)
        LogControlDesc(*Data(d.controls)[k]);
}
template <class D> void LogMenuDesc(const D &d)
{
    for (size_t k = 0; k < Size(d.screens); ++k)
        LogScreenDesc(*Data(d.screens)[k]);
}

// ---- the fake controls ----
// The answers' bytes, taken in turn by the fakes' functions that return something.
std::vector<uint8_t> g_answers;
size_t g_nextAnswer;
int Answer() { return g_answers.empty() ? 0 : g_answers[g_nextAnswer++ % g_answers.size()]; }
std::vector<uint32_t> g_valueAnswers;                   // (a part's values for a message answered, else the answer's byte)
void (*g_messageAnswered)(S_ControlMessage *m, int answer);   // (a part's further answers)
std::vector<const void *> g_fakes[2];                   // (their names: c0, c1 ...)
int FakeIndex(const void *p)
{
    for (size_t k = 0; k < g_fakes[g_side].size(); ++k)
        if (g_fakes[g_side][k] == p)
            return int(k);
    return -1;
}
int FakeInput(const void *c, const char *slot, int a, int b = 0)
{
    const int a3 = Answer(), answer = (a3 & 1) ? 1 : (a3 & 6) ? 7 : 0;   // (handled, not, refused)
    Log("c%d %s %x %x -> %d", FakeIndex(c), slot, a, b, answer);
    return answer;
}
void FakeVoid(const void *c, const char *slot, int a) { Log("c%d %s %x", FakeIndex(c), slot, a); }
bool FakeBool(const void *c, const char *slot, int a)
{
    const bool answer = Answer() & 1;
    Log("c%d %s %x -> %d", FakeIndex(c), slot, a, answer);
    return answer;
}
bool FakeMessage(const void *c, const char *slot, S_ControlMessage *m)
{
    const int answer = Answer();
    LogMessage("c" + std::to_string(FakeIndex(c)) + " " + slot + (answer & 1 ? " true" : " false"), *m);
    if (answer & 2)
        m->value = g_valueAnswers.empty() ? uint32_t(answer) : g_valueAnswers[size_t(answer >> 2) % g_valueAnswers.size()];
    if (g_messageAnswered)
        g_messageAnswered(m, answer);
    return answer & 1;
}
void FakeDelete(const void *c) { Log("c%d deleted", FakeIndex(c)); }

#define FAKE_INPUTS(X)                                                                                                       \
    X(OnEnter, 0x30) X(OnLeave, 0x34) X(OnClick, 0x38) X(OnInput02, 0x3C) X(OnInput05, 0x40) X(OnRelease, 0x44) X(OnPress, 0x48) \
    X(OnInput08, 0x50) X(OnInput09, 0x54) X(OnInput0A, 0x58) X(OnKeyClick, 0x5C) X(OnInput13, 0x60) X(OnInput0B, 0x64) X(BeginEdit, 0x68)
// (A control's or a screen's: BASE's other functions are its own.)
template <class BASE> class C_Fake : public BASE {
public:
    using BASE::BASE;
    ~C_Fake() override { FakeDelete(this); }
    void Refresh() override { FakeVoid(this, "Refresh", 0); }
    void Tick(int time) override { FakeVoid(this, "Tick", time); }
    bool Unknown20(int key) override { return FakeBool(this, "Unknown20", key & 0xFF); }
    bool OnChar(int c) override { return FakeBool(this, "OnChar", c); }
#define X(NAME, SLOT) int NAME(int id) override { return FakeInput(this, #NAME, id); }
    FAKE_INPUTS(X)
#undef X
    int OnWheel(int id, int amount) override { return FakeInput(this, "OnWheel", id, amount); }
    bool HandleMessage(S_ControlMessage *message) override { return FakeMessage(this, "HandleMessage", message); }
    bool HandleMessageCopy(const S_ControlMessage &message) override
    {
        S_ControlMessage copy = message;
        return FakeMessage(this, "HandleMessageCopy", &copy);
    }
};
void TC OF_Refresh(void *c) { FakeVoid(c, "Refresh", 0); }
void TC OF_Tick(void *c, int time) { FakeVoid(c, "Tick", time); }
bool TC OF_Key(void *c, int key) { return FakeBool(c, "Unknown20", key & 0xFF); }
bool TC OF_Char(void *c, int ch) { return FakeBool(c, "OnChar", ch); }
#define X(NAME, SLOT) int TC OF_##NAME(void *c, int id) { return FakeInput(c, #NAME, id); }
FAKE_INPUTS(X)
#undef X
int TC OF_Wheel(void *c, int id, int amount) { return FakeInput(c, "OnWheel", id, amount); }
bool TC OF_Message(void *c, S_ControlMessage *m) { return FakeMessage(c, "HandleMessage", m); }

bool TC OF_MessageCopy(void *c, const S_ControlMessage &m)
{
    S_ControlMessage copy = m;
    return FakeMessage(c, "HandleMessageCopy", &copy);
}
void *TC OF_Delete(void *c, unsigned flags)
{
    FakeDelete(c);
    if (flags & 1)
        std::free(c);
    return c;
}
// The original's table for a fake of `base`'s class (its other slots the class's own).
void FillFakeVt(void **vt, uint32_t base, int slots)
{
    std::memcpy(vt, OriginalAt<void *>(base), size_t(slots) * 4);
    const auto set = [vt](int slot, const void *f) { vt[slot / 4] = const_cast<void *>(f); };
    set(0x18, Fn(OF_Refresh));
    set(0x1C, Fn(OF_Tick));
    set(0x20, Fn(OF_Key));
    set(0x24, Fn(OF_Char));
#define X(NAME, SLOT) set(SLOT, Fn(OF_##NAME));
    FAKE_INPUTS(X)
#undef X
    set(0x4C, Fn(OF_Wheel));
    set(0x6C, Fn(OF_Message));
    set(0x74, Fn(OF_MessageCopy));
    set(0x80, Fn(OF_Delete));
}
// An original slot's function redirected (wherever it is called from).
void RedirectSlot(uint32_t vtable, int slot, const void *to) { RedirectOriginal(OriginalAt<uint32_t *>(vtable)[slot / 4], to); }

}  // namespace H
