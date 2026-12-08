// The options screen (game/options_handler.cpp, 0x0061bf00 .. 0x00620e90) against the original executable's. The menu base and
// the frames are loggers (menu_fake.inc), so are the player's profile and the key bindings; the options themselves are each
// side's own; screen.cpp and control.cpp are linked.
//
// A round: the player's options, some bindings; the screen described (frames missing at times), then messages and the
// controls' callbacks, the options logged after every step.
//
// Not given: options and positions that are not numbers or over an int (the profile keeps 0 .. 100).
// build_options_handler_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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

#include "menu_screen.h"

#include "game/game.h"
#include "game/key_bindings.h"
#include "game/options_handler.h"
#include "game/profile.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 160
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"
#include "menu_kit.inc"
#include "menu_fake.inc"

class C_PlainMenu : public C_MenuState {
public:
    void OnMessage(S_ControlMessage *) override {}
    bool BuildScreens() override { return true; }
};

namespace H {

struct S_World {
    uint8_t options[0x3C];
    std::string name;
    std::vector<std::pair<int, int>> bindings;          // (text, group)
    std::vector<float> positions;
    int unbound, position, level, flags;
    bool game, cursor, fill;
    uint8_t screen;
} g_w;
alignas(16) uint8_t g_player[2][0x200], g_game[0x40], g_cursor[0x40];
uint32_t g_info[16];
C_PlayerProfile *PPlayer() { return reinterpret_cast<C_PlayerProfile *>(g_player[1]); }
void RollWorld()
{
    S_World &w = g_w;
    for (int k = 0; k < 5; ++k) {
        const float v = P(0.2) ? Pick({0.0f, 100.0f, 50.0f}) : F(0, 101);
        std::memcpy(w.options + k * 4, &v, 4);
    }
    std::memset(w.options + 0x14, 0, 4);
    const int level = I(0, 3);
    std::memcpy(w.options + 0x18, &level, 4);
    for (int k = 0x1C; k < 0x3C; ++k)
        w.options[k] = uint8_t(I(0, 1));
    w.name = Pick({"", "Player", "x"});
    w.bindings.clear();
    for (int k = I(0, 20); k-- > 0;)
        w.bindings.emplace_back(I(1, 5000), I(0, 5));
    w.positions.clear();
    for (int k = 0; k < 16; ++k)
        w.positions.push_back(P(0.4) ? Pick({0.0f, 1.0f, 0.99f, 100.0f, 0.5f}) : F(0, 100));
    w.unbound = P(0.5) ? -1 : I(0, 20);
    w.position = I(-1, 4);
    w.flags = P(0.5) ? 2 : Pick({0, 1, 4, 0xFD});
    w.game = P(0.5);
    w.cursor = P(0.5);
    w.fill = P(0.7);
    w.screen = uint8_t(I(0, 63));
}
void StartWorld()
{
    std::memcpy(g_player[g_side] + 0x38, g_w.options, sizeof g_w.options);
    Ref<C_str>(g_player[g_side], 0) = C_str(g_w.name.c_str());
    g_info[0x2C / 4] = uint32_t(g_w.flags);
    if (g_side)
        PPlayer()->m_keyBindings.m_bindings.resize(g_w.bindings.size());
}
void *O_Return(void *p, const char *what)
{
    Log("player %s", what);
    return p;
}
const void *__stdcall G_Info(void *)
{
    Log("GetInfo");
    return g_info;
}
#define PLAYER_CALLS(X) \
    X(SaveOptions, 0x006b2c70) X(ApplyHardwareOption, 0x006b3660) X(ApplyGamma, 0x006b3530) X(ApplyVolume, 0x006b35c0) \
    X(ApplyMusicVolume, 0x006b35f0) X(ApplyMouse, 0x006b3610) X(ApplyVoiceValue, 0x006b3640) X(ApplyChanged, 0x006a8970)
#define X(NAME, AT) bool TC OP_##NAME(void *) { return O_Return(g_player, #NAME) != nullptr; }
PLAYER_CALLS(X)
#undef X
void TC O_Layout(void *, int layout) { Log("SetKeyLayout %d", layout); }
// (The original asks a copy of the bindings.)
void *TC O_CopyBindings(void *copy, const void *) { return copy; }
void TC O_EndBindings(void *) {}
int TC O_Count(void *) { return int(g_w.bindings.size()); }
int TC O_Unbound(void *)
{
    Log("FindUnbound");
    return g_w.unbound;
}
void TC O_GroupPosition(void *, int index, int *position)
{
    Log("GetGroupPosition %d", index);
    *position = g_w.position;
}
void TC O_TextAndGroup(void *, int index, int *text, int *group)
{
    Log("GetTextAndGroup %d", index);
    const bool found = index >= 0 && index < O_Count(nullptr);
    *text = found ? g_w.bindings[size_t(index)].first : 7;
    *group = found ? g_w.bindings[size_t(index)].second : 2;
}
bool TC O_Enabled(void *options, int option)
{
    Log("IsEnabled %d", option);
    return Ref<uint8_t>(options, 0x1C + uint32_t(Ref<int>(options, 0x18) * 7 + option)) != 0;
}
void TC O_Switch(void *, int option, int on) { Log("SetSwitch %d %d", option, (on & 0xFF) != 0); }
void *O_Game() { return g_w.game ? g_game : nullptr; }

void *g_handler;
std::string PartName(const void *p)
{
    return !p ? "" : p == g_menu ? "menu" : p == g_handler ? "handler" : p == g_cursor ? "cursor" : "";
}
// A slider's position, in value2.
void SliderAnswer(S_ControlMessage *m, int answer)
{
    if ((m->id & CONTROL_MSG_MASK) != 0x1000022)
        return;
    uint32_t bits;
    std::memcpy(&bits, &g_w.positions[size_t(answer & 15)], 4);
    m->value2 = bits;
}
void Snap()
{
    g_log.push_back("options " + Hex(Raw(g_player[g_side] + 0x38, 0x3C)));
    const auto *p = static_cast<const C_OptionsHandler *>(g_handler);
    g_side ? Log("handler %s fill %d screen %d", Name(p->m_cursor).c_str(), p->m_fillOnOpen, p->m_screen)
           : Log("handler %s fill %d screen %d", Name(Ref<void *>(g_handler, 0)).c_str(), Ref<bool>(g_handler, 8), Ref<uint8_t>(g_handler, 9));
    SnapMenu();
}

struct S_Step {
    int op, a;
    uint32_t id, control, value;
    bool listFound;
};
void Test(std::vector<std::string> *logs)
{
    RollWorld();
    RollMenu(0, P(0.4) ? Pick({3, 10, 30}) : 0, 0);
    std::vector<uint32_t> shown;
    for (int k = I(0, 2); k-- > 0;)
        shown.push_back((P(0.6) ? g_w.screen : uint32_t(I(0, 63))) << 26 | (P(0.2) ? 0x100000u : 0u));
    const bool build = P(0.4);
    std::vector<S_Step> steps;
    for (int k = I(1, 8); k-- > 0;) {
        S_Step s;
        s.op = I(0, 11);
        s.a = I(0, 9);
        const uint32_t ids[] = {MENU_MSG_ESCAPE, 0x200006F, 0x2000071, 0x2000071, 0x20000C4, 0x20000C7, MENU_MSG_QUIT};
        s.id = Pick(ids) | (P(0.3) ? 0x4001000u : 0u);
        s.control = Pick({0x604000u, 0x706000u, 0x707000u, 0x806000u, 0xB06000u, 0x804000u, 0xA02000u, 0xA03000u, 0x909000u, 0x90A000u, 0x100000u});
        // (A check box's is 0 or 1 in its low byte: kept as it is by the original.)
        s.value = s.op == 5 || s.op == 6 ? Pick({0u, 1u, 2u, 3u, 4u, 0x100u, 0xFFFFFFFFu}) : Pick({0u, 1u, 0x100u, 0x101u});
        s.listFound = P(0.8);
        steps.push_back(s);
    }
    for (int side = 0; side < 2; ++side) {
        StartMenu<C_PlainMenu>(side, 0x1B0, 0);
        StartWorld();
        static uint8_t oHandler[0x20];
        C_OptionsHandler *p = side ? new C_OptionsHandler(PortMenu()) : nullptr;
        g_handler = side ? static_cast<void *>(p) : oHandler;
        if (side) {
            p->m_cursor = g_w.cursor ? reinterpret_cast<C_Cursor *>(g_cursor) : nullptr;
            p->m_fillOnOpen = g_w.fill;
            p->m_screen = g_w.screen;
        } else {
            Ref<void *>(oHandler, 0) = g_w.cursor ? g_cursor : nullptr;
            Ref<void *>(oHandler, 4) = g_menu;
            Ref<bool>(oHandler, 8) = g_w.fill;
            Ref<uint8_t>(oHandler, 9) = g_w.screen;
        }
        std::vector<void *> screens;
        for (uint32_t id : shown)
            screens.push_back(NewScreenWith(id, {}));
        ShowScreens(screens);
        if (build) {
            const uint32_t id = uint32_t(g_w.screen ^ 1) << 26;
            if (side) {
                S_ScreenDesc desc("OPTIONS", "options", id);
                Log("BuildScreen %d", p->BuildScreen(&desc, FrameAt(0)));
                LogScreenDesc(desc);
            } else {
                auto *desc = static_cast<S_OScreenDesc *>(std::calloc(1, 0x44));
                OThis<void *>(0x00626000, desc, "OPTIONS", "options", id);
                Log("BuildScreen %d", OThis<bool>(0x0061cfc0, oHandler, desc, FrameAt(0)));
                LogScreenDesc(*desc);
                OThis<void *>(0x00626170, desc, 1u);
            }
            Snap();
        }
        const uint32_t base = uint32_t(side ? p->m_screen : Ref<uint8_t>(oHandler, 9)) << 26;
        for (const S_Step &s : steps) {
            g_valueAnswers.clear();
            if (s.listFound)
                g_found[side][base | 0x903000] = NewControl(base | 0x903000);
            else
                g_found[side].clear();
            void *c = s.a ? NewControl((s.a == 9 ? base ^ 0x4000000 : base) | s.control) : nullptr;
            const auto call = [&](const char *what, ControlCallback port, uint32_t orig, void *control) {
                Log("%s %d", what, side ? port(p, nullptr, static_cast<C_Control *>(control), 0x4002000, s.value)
                                        : OThis<bool>(orig, oHandler, nullptr, control, 0x4002000u, s.value));
            };
            if (s.op < 3) {
                S_ControlMessage m;
                m.id = s.id;
                Log("HandleMessage %d", side ? p->HandleMessage(&m) : OThis<bool>(0x0061bf00, oHandler, &m));
            } else if (s.op < 5) {
                call("OnSlider", &C_OptionsHandler::OnSlider, 0x00620300, c);
            } else if (s.op < 7) {
                call("OnDetail", &C_OptionsHandler::OnDetail, 0x0061fd00, s.a ? NewControl(base | 0x600000 | uint32_t(s.a < 3 ? 5 : s.id % 11 + 3) << 12) : nullptr);
            } else if (s.op == 7) {
                call("OnCheck", &C_OptionsHandler::OnCheck, 0x006204a0, c);
            } else if (s.op == 8) {
                call("OnVoiceChat", &C_OptionsHandler::OnVoiceChat, 0x00620780, c);
            } else if (s.op == 9) {
                g_valueAnswers = {0, 1, 2, 3, 4, 5, uint32_t(-1), uint32_t(-2)};
                call("OnKeyGroup", &C_OptionsHandler::OnKeyGroup, 0x006209c0, NewControl(base | 0x902000));
            } else if (s.op == 10) {
                g_valueAnswers = {0x904000, 0x905000, 0x906000, 0x908000, 0, 0x8FF9FF};
                s.a & 1 ? call("OnKeyChanged", &C_OptionsHandler::OnKeyChanged, 0x006209b0, c) : call("OnKeyLayout", &C_OptionsHandler::OnKeyLayout, 0x0061fcb0, c);
            } else {
                call("OnShown", &C_OptionsHandler::OnShown, 0x00620530, c);
            }
            Snap();
        }
        g_valueAnswers.clear();
        if (side)
            delete p;
        else
            OThis<void>(0x0061cfa0, oHandler);
        SnapFrames();
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    SetUpProfileKit();
    SetUpBoxes();
    SetUpMenus();
    g_partName = PartName;
    g_messageAnswered = SliderAnswer;
    g_value2Codes.push_back(0x100003D);
    NameFn(&C_OptionsHandler::OnShown, 0x00620530, "OnShown");
    NameFn(&C_OptionsHandler::OnSlider, 0x00620300, "OnSlider");
    NameFn(&C_OptionsHandler::OnDetail, 0x0061fd00, "OnDetail");
    NameFn(&C_OptionsHandler::OnCheck, 0x006204a0, "OnCheck");
    NameFn(&C_OptionsHandler::OnVoiceChat, 0x00620780, "OnVoiceChat");
    NameFn(&C_OptionsHandler::OnKeyGroup, 0x006209c0, "OnKeyGroup");
    NameFn(&C_OptionsHandler::OnKeyChanged, 0x006209b0, "OnKeyChanged");
    NameFn(&C_OptionsHandler::OnKeyLayout, 0x0061fcb0, "OnKeyLayout");
    g_graphVt[1] = const_cast<void *>(Fn(G_Info));
    g_gameProfile.m_player = PPlayer();
    *OriginalAt<void **>(0x008aea2c) = g_player[0];
    const S_Redirect redirects[] = {
#define X(NAME, AT) {AT, Fn(OP_##NAME)},
        PLAYER_CALLS(X)
#undef X
        {0x006b3520, Fn(O_Layout)},  {0x00620e00, Fn(O_CopyBindings)}, {0x006a8490, Fn(O_EndBindings)}, {0x006a8510, Fn(O_Count)},
        {0x006a8860, Fn(O_Unbound)}, {0x006a8540, Fn(O_GroupPosition)}, {0x006a85b0, Fn(O_TextAndGroup)}, {0x006b3700, Fn(O_Enabled)},
        {0x006b36a0, Fn(O_Switch)},  {0x006987d0, Fn(O_Game)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

// ---- the port's side ----
C_str C_PlayerProfile::GetName() const { return m_name; }
bool C_PlayerProfile::SaveOptions() { return H::OP_SaveOptions(this); }
void C_PlayerProfile::ApplyHardwareOption() { H::OP_ApplyHardwareOption(this); }
void C_PlayerProfile::ApplyGamma() { H::OP_ApplyGamma(this); }
void C_PlayerProfile::ApplyVolume() { H::OP_ApplyVolume(this); }
void C_PlayerProfile::ApplyMusicVolume() { H::OP_ApplyMusicVolume(this); }
void C_PlayerProfile::ApplyMouse() { H::OP_ApplyMouse(this); }
void C_PlayerProfile::ApplyVoiceValue() { H::OP_ApplyVoiceValue(this); }
void C_PlayerProfile::SetKeyLayout(int layout) { H::O_Layout(this, layout); }
void C_KeyBindings::ApplyChanged() { H::OP_ApplyChanged(this); }
int C_KeyBindings::FindUnbound() const { return H::O_Unbound(nullptr); }
void C_KeyBindings::GetGroupPosition(int index, int *position) const { H::O_GroupPosition(nullptr, index, position); }
void C_KeyBindings::GetTextAndGroup(int index, int *text, int *group) const { H::O_TextAndGroup(nullptr, index, text, group); }
C_PlayerOptions *C_GameProfile::GetDetailSettings() { return H::PPlayer()->GetOptions(); }
bool C_PlayerOptions::IsEnabled(int option) const { return H::O_Enabled(const_cast<C_PlayerOptions *>(this), option); }
void C_PlayerOptions::SetSwitch(int option, bool on) { H::O_Switch(this, option, on); }
C_game *GetGame() { return static_cast<C_game *>(H::O_Game()); }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("options_handler_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Options";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("options_handler_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
