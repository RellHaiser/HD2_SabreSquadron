// The controls' factory (game/control_factory.cpp: C_Control::CreateChild) against the original executable's (0x0065d470).
// control_factory.cpp is compiled into this file with the test's own classes (factory_include/game/controls.h: each says
// its name); the original makes its own objects, known by their vtables and sizes, whose Create, strings, messages and
// deletion are the test's (their tables patched). control.cpp is linked.
// Every type from -2 to 0x2A, 20 times each: the child's frame found or not, made on it or not; the answer, the class, the
// calls in order and the parent's children compared. HD2_FACTORY_DUMP: the words the original's constructors set.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <string>
#include <vector>

#define protected public
#define private public
#include "game/control_factory.cpp"
#include "ls3d/igraph.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
// (menu_kit.inc's, without the screens.)
namespace H {
#define TC __attribute__((thiscall))
template <class T> void *Fn(T f) { return reinterpret_cast<void *>(f); }

struct S_Class {
    const char *name;
    uint32_t vtable, size;
};
#define X(CLASS, VTABLE, SIZE) {#CLASS, VTABLE, SIZE},
const S_Class CLASSES[] = {FACTORY_CLASSES(X)};
#undef X

bool g_found, g_created;
void *g_child;                                          // the one made last
size_t g_newSize;
uint8_t g_fill;
I3D_frame *FindChild(I3D_frame *, const char *) { return g_found ? FrameAt(3) : nullptr; }
void *__cdecl O_NewFilled(size_t size)
{
    g_newSize = size;
    void *p = std::malloc(size + 16);
    std::memset(p, g_fill, size);
    return p;
}
const void *g_parent, *g_desc;
void LogNew(const char *name, const void *scene, uint32_t id, const void *parent)
{
    Log("new %s %s %x %d", name, Name(scene).c_str(), id, parent == g_parent);
}
void Dump(const void *c, size_t size)
{
    std::string text;
    for (size_t k = 0x6C; k < size; k += 4) {
        char word[40];
        std::snprintf(word, sizeof word, " %x:%08x", unsigned(k), unsigned(Ref<uint32_t>(c, uint32_t(k))));
        text += word;
    }
    std::printf("   %s\n", text.c_str());
}
bool TC OC_Create(void *c, I3D_frame *frame, I3D_frame *root, const void *desc)
{
    const char *name = "?";
    for (const S_Class &k : CLASSES)
        if (Ref<uint32_t>(c, 0) == k.vtable) {
            name = k.name;
            CHECK(g_newSize == k.size, "%s: %x bytes", name, unsigned(g_newSize));
        }
    LogNew(name, Ref<void *>(c, 0x68), Ref<uint32_t>(c, 0x60), Ref<void *>(c, 0x4C));
    if (std::getenv("HD2_FACTORY_DUMP") && g_round < 2) {
        std::printf("%s\n", name);
        Dump(c, g_newSize);
    }
    g_child = c;
    Log("Create %s %s %d -> %d", Name(frame).c_str(), Name(root).c_str(), desc == g_desc, g_created);
    return g_created;
}
void TC OC_Strings(void *c, const void *strings) { Log("SetStrings %d %d", c == g_child, strings == static_cast<const uint8_t *>(g_desc) + 0x20); }
bool TC OC_Messages(void *c, const void *messages)
{
    Log("HandleMessages %d %d", c == g_child, messages == static_cast<const uint8_t *>(g_desc) + 0x10);
    return true;
}
void *TC OC_Delete(void *c, unsigned flags)
{
    Log("deleted %d %u", c == g_child, flags);
    return c;
}
void Test(int type)
{
    std::vector<std::string> logs[2];
    g_found = P(0.9);
    g_created = P(0.7);
    const uint32_t id = U32();
    const int had = I(0, 3);
    for (int i = 0; i < FRAMES; ++i)
        RandomFrame(i);
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        g_child = nullptr;
        int answer;
        std::string children;
        if (side) {
            auto *parent = new C_Control(reinterpret_cast<I3D_scene *>(&g_scene), 1, nullptr);
            for (int k = 0; k < had; ++k)
                parent->m_children.push_back(reinterpret_cast<C_Control *>(&g_driver));
            g_parent = parent;
            S_ControlDesc d(type, "a name", id);
            g_desc = &d;
            answer = parent->CreateChild(FrameAt(1), FrameAt(2), &d);
            for (const C_Control *c : parent->m_children)
                children += c == g_child ? " child" : c == reinterpret_cast<C_Control *>(&g_driver) ? " old" : " ?";
        } else {
            static uint32_t parent[0x6C / 4], d[0x40 / 4];
            static const C_str name("a name");
            std::memset(parent, 0, sizeof parent);
            parent[0] = 0x00813dd0;
            parent[0x68 / 4] = reinterpret_cast<uintptr_t>(&g_scene);
            S_OVec<void *> &list = Ref<S_OVec<void *>>(parent, 4);
            if (had)
                list.first = static_cast<void **>(std::malloc(size_t(had) * 4));
            list.last = list.end = list.first + had;
            for (int k = 0; k < had; ++k)
                list.first[k] = &g_driver;
            std::memcpy(&d[1], &name, 4);
            d[2] = id;
            d[3] = uint32_t(type);
            g_parent = parent;
            g_desc = d;
            g_fill = g_round & 1 ? 0xCC : 0x55;
            answer = OThis<uint8_t>(0x0065d470, parent, FrameAt(1), FrameAt(2), static_cast<void *>(d));
            for (size_t k = 0; k < list.Size(); ++k)
                children += list.first[k] == g_child ? " child" : list.first[k] == &g_driver ? " old" : " ?";
        }
        Log("-> %d children%s", answer, children.c_str());
        logs[side].swap(g_log);
    }
    CompareLogs(logs[0], logs[1]);
}
void SetUp()
{
    SetUpProfileKit();
    g_findChild = FindChild;
    RedirectOriginal(0x007e566f, Fn(O_NewFilled));
    for (const S_Class &c : CLASSES) {
        void **vt = OriginalAt<void **>(c.vtable);
        vt[0x2C / 4] = Fn(OC_Create);
        vt[0x70 / 4] = Fn(OC_Messages);
        vt[0x78 / 4] = Fn(OC_Strings);
        vt[0x80 / 4] = Fn(OC_Delete);
    }
    // The text boxes inside some of them (constructed by their classes, tested elsewhere): the fonts not acquired.
    RedirectOriginal(0x0063df00, Fn(+[]() -> void * { return nullptr; }));
}
}  // namespace H

void *NewControl(const char *name, C_Control *c, I3D_scene *scene, uint32_t id, C_Control *parent)
{
    H::LogNew(name, scene, id, parent);
    return H::g_child = c;
}
bool CreateControl(C_Control *, I3D_frame *frame, I3D_frame *root, const S_ControlDesc *desc)
{
    H::Log("Create %s %s %d -> %d", H::Name(frame).c_str(), H::Name(root).c_str(), desc == H::g_desc, H::g_created);
    return H::g_created;
}
void StringsOfControl(C_Control *c, const std::vector<C_str> &strings)
{
    H::Log("SetStrings %d %d", c == H::g_child, &strings == &static_cast<const S_ControlDesc *>(H::g_desc)->strings);
}
bool MessagesOfControl(C_Control *c, const std::vector<S_ControlMessage> &messages)
{
    H::Log("HandleMessages %d %d", c == H::g_child, &messages == &static_cast<const S_ControlDesc *>(H::g_desc)->messages);
    return true;
}
void DeleteControl(C_Control *c) { H::Log("deleted %d 1", c == H::g_child); }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("factory_diff", exitCode))
        return exitCode;
    SetUp();
    Rounds();
    for (g_round = 0; g_round < 20; ++g_round)
        for (int type = -2; type <= 0x2A; ++type)
            Test(type);
    std::printf("factory_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
