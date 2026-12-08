// The loading screen (game/loader_screen.cpp) against the original executable's (0x006c97b0 .. 0x006caad0).
// loader_screen.cpp is compiled into this file; the text boxes (text_box_fake.inc), the engine's frames, the driver and
// the graph are loggers.
//
// Each round: a screen's size, a mission or none with its objectives, the game's kind, the frames the scene has; then any
// sequence of players added, starts, progress and ends, each side's object compared after every step.
//
// Not given: a '%' in a name (the original uses it as a format; a "Fix:"), a scene that is not made (it goes on with null).
// build_loader_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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
#include "game/loader_screen.cpp"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"

namespace H {

#define TC __attribute__((thiscall))
template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }

// ---- a round's world ----
constexpr int SCENE = 20, CAMERA = 21, LIGHT = 22, SECTOR = 23, BAR = 24;   // (the arena's; the texts' visuals 0 .. 14)
bool g_hasText[C_LoaderScreen::TEXT_COUNT], g_hasBar, g_openFails, g_cooperative;
int g_screenX, g_screenY, g_renderState;
std::vector<int> g_keys;
size_t g_nextKey;
alignas(16) uint8_t g_settingsBlock[sizeof(S_MultiplayerSettings)];   // (both sides': the fields read are at the same places)
void SetDedicated(bool on) { g_settingsBlock[0x170] = on; }

int __stdcall G_ScrnX(void *)
{
    Log("ScrnX");
    return g_screenX;
}
int __stdcall G_ScrnY(void *)
{
    Log("ScrnY");
    return g_screenY;
}
int __stdcall G_Key(void *)
{
    const int key = g_nextKey < g_keys.size() ? g_keys[g_nextKey++] : KEY_SPACE;
    Log("GetAsciiKey -> %x", key);
    return key;
}
int __stdcall G_GetRenderState(void *, int state)
{
    Log("GetRenderState %d", state);
    return g_renderState;
}
void __stdcall G_SetRenderState(void *, int state, int value) { Log("SetRenderState %d %d", state, value); }
bool __stdcall G_BeginScene(void *)
{
    Log("BeginScene");
    return true;
}
void __stdcall G_EndScene(void *) { Log("EndScene"); }
bool __stdcall G_Flip(void *)
{
    Log("Flip");
    return true;
}
void __stdcall G_Clear(void *, uint32_t color, float z, uint32_t flags) { Log("Clear %x %s %x", color, FloatText(z).c_str(), flags); }
void __stdcall G_Messages(void *) { Log("ProcessWinMessages"); }
void __stdcall G_Keyboard(void *) { Log("ReadKeyboard"); }

// ---- the engine's frames: the scene, the camera, the light, the sector ----
void *g_vts[4][96];
HRESULT __stdcall S_Open(void *f, const char *name, uint32_t flags, void *a, void *b)
{
    Log("%s Open %s %x %d %d -> %d", Name(f).c_str(), name, flags, a != nullptr, b != nullptr, !g_openFails);
    return g_openFails ? E_FAIL : S_OK;
}
void __stdcall S_Viewport(void *f, int left, int top, int right, int bottom)
{
    Log("%s SetViewport %d %d %d %d", Name(f).c_str(), left, top, right, bottom);
}
void __stdcall S_Camera(void *f, void *camera) { Log("%s SetActiveCamera %s", Name(f).c_str(), Name(camera).c_str()); }
void __stdcall S_Render(void *f, uint32_t flags) { Log("%s Render %x", Name(f).c_str(), flags); }
void *__stdcall S_Find(void *f, const char *name, uint32_t mask)
{
    I3D_frame *found = nullptr;
    for (int k = 0; k < C_LoaderScreen::TEXT_COUNT; ++k)
        if (g_hasText[k] && std::strcmp(name, LOADER_TEXTS[k].visual) == 0)
            found = FrameAt(k);
    if (g_hasBar && std::strcmp(name, "loadbar") == 0)
        found = FrameAt(BAR);
    Log("%s FindFrame %s %x -> %s", Name(f).c_str(), name, mask, Name(found).c_str());
    return found;
}
void __stdcall C_Range(void *f, float a, float b) { Log("%s SetRange %s %s", Name(f).c_str(), FloatText(a).c_str(), FloatText(b).c_str()); }
void __stdcall C_Scale(void *f, float a) { Log("%s SetOrthoScale %s", Name(f).c_str(), FloatText(a).c_str()); }
void __stdcall C_Ortho(void *f, bool on) { Log("%s SetOrthogonal %d", Name(f).c_str(), on); }
void __stdcall L_Name(void *f, const char *name) { Log("%s SetName %s", Name(f).c_str(), name); }
void __stdcall L_Type(void *f, int type) { Log("%s SetLightType %d", Name(f).c_str(), type); }
void __stdcall L_Color(void *f, const S_vector &c) { Log("%s SetAmbientColor %s", Name(f).c_str(), VecText(c).c_str()); }
void __stdcall L_Power(void *f, float p) { Log("%s SetAmbientPower %s", Name(f).c_str(), FloatText(p).c_str()); }
void __stdcall L_Mode(void *f, uint32_t mode) { Log("%s SetMode %x", Name(f).c_str(), mode); }
void __stdcall S_Light(void *f, void *light) { Log("%s AddLight %s", Name(f).c_str(), Name(light).c_str()); }
void *__stdcall D_CreateFrame(void *, int type)
{
    I3D_frame *f = type == FRAME_SCENE ? FrameAt(SCENE) : type == FRAME_CAMERA ? FrameAt(CAMERA) : type == FRAME_LIGHT ? FrameAt(LIGHT) : nullptr;
    Log("CreateFrame %d -> %s", type, Name(f).c_str());
    return f;
}

// ---- the game around it ----
void Effects(int time) { Log("effects Update %d", time); }
void TC FakeEffects(void *, int time) { Effects(time); }
void *g_effectsVt[64], *g_effects = g_effectsVt;
void *O_Effects() { return &g_effects; }
std::string AText(int id) { return "text " + std::to_string(id); }
C_str *TC O_GetText(void *, C_str *out, int id) { return new (out) C_str(AText(id).c_str()); }
bool TC O_Cooperative(void *) { return g_cooperative; }
int __stdcall O_TypeText(int type) { return 5000 + type; }
void TC O_Print(void *, int percent) { Log("PrintLoadProgress %d", percent); }

// ---- the mission ----
struct S_OObjective {
    uint8_t unknown00[0x1C];
    int alliedText, axisText;
    uint8_t unknown24[0x10];
};
alignas(16) uint8_t g_oMission[0x90];
alignas(16) uint8_t g_pMissionBlock[0x100];
C_MpMissionDef *PMission() { return reinterpret_cast<C_MpMissionDef *>(g_pMissionBlock); }
struct S_Mission {
    int texts[2], briefing;
    std::string map;
    std::vector<std::pair<int, int>> objectives;
};
std::vector<S_OObjective> g_oObjectives;
std::vector<S_OObjective *> g_oObjectiveList;
std::vector<std::vector<uint8_t>> g_pObjectives;
C_str g_mapName;
void MakeMission(const S_Mission &m)
{
    g_mapName = m.map.c_str();
    g_oObjectives.assign(m.objectives.size(), S_OObjective{});
    g_oObjectiveList.clear();
    g_pObjectives.assign(m.objectives.size(), std::vector<uint8_t>(sizeof(S_MpObjective)));
    C_MpMissionDef *p = PMission();
    p->m_objectives.clear();
    for (size_t k = 0; k < m.objectives.size(); ++k) {
        g_oObjectives[k].alliedText = m.objectives[k].first;
        g_oObjectives[k].axisText = m.objectives[k].second;
        g_oObjectiveList.push_back(&g_oObjectives[k]);
        auto *po = reinterpret_cast<S_MpObjective *>(g_pObjectives[k].data());
        po->alliedText = m.objectives[k].first;
        po->axisText = m.objectives[k].second;
        p->m_objectives.push_back(po);
    }
    S_OObjective **first = g_oObjectiveList.data();
    Ref<S_OVec<S_OObjective *>>(g_oMission, 0x30) = S_OVec<S_OObjective *>{0, first, first + g_oObjectiveList.size(), first + g_oObjectiveList.size()};
    for (int k = 0; k < 2; ++k)
        Ref<int>(g_oMission, uint32_t(0x40 + k * 4)) = p->m_texts[k] = m.texts[k];
    Ref<int>(g_oMission, 0x64) = p->m_briefingText = m.briefing;
    Ref<C_str>(g_oMission, 0x6C) = g_mapName;
    p->m_mapName = g_mapName;
}

// ---- the screen ----
alignas(16) uint8_t g_oScreen[0x74];
alignas(C_LoaderScreen) uint8_t g_pScreenBlock[sizeof(C_LoaderScreen)];
C_LoaderScreen *PScreen() { return reinterpret_cast<C_LoaderScreen *>(g_pScreenBlock); }
// (The fields but the players are at the original's places.)
void Snap()
{
    const void *s = g_side ? g_pScreenBlock : g_oScreen;
    const auto *p = static_cast<const C_LoaderScreen *>(s);
    std::string line = "screen " + FloatText(p->m_progress) + " " + std::to_string(p->m_shown) + std::to_string(p->m_waitForKey) +
                       std::to_string(p->m_twoParts) + " " + Name(p->m_scene) + " " + Name(p->m_light) + " " + Name(p->m_camera) + " " + Name(p->m_loadBar) + " texts";
    for (const C_TextBox *box : p->m_texts)
        line += " " + std::to_string(BoxIndex(box));
    g_log.push_back(line);
    for (int k = 0; k < 2; ++k) {
        const S_OVec<C_str> &o = Ref<S_OVec<C_str>>(g_oScreen, uint32_t(0x54 + k * 0x10));
        line = "players";
        for (size_t n = 0; n < (g_side ? p->m_players[k].size() : o.Size()); ++n)
            line += " " + Quote(g_side ? p->m_players[k][n] : o.first[n]);
        g_log.push_back(line);
    }
    g_log.push_back("camera " + Hex(Raw(g_arena.frames[CAMERA] + 0xB0, 12)) + " " + Hex(Raw(g_arena.frames[CAMERA] + 0xE0, 4)) + " bar " +
                    Hex(Raw(g_arena.frames[BAR] + 0xC0, 0x1C)) + " " + Hex(Raw(g_arena.frames[BAR] + 0xE0, 4)));
}

struct S_Step {
    int kind, stage, team;
    float fraction;
    bool null, show, wait, two, mission, dedicated;
    std::string name;
    std::vector<int> keys;
};
void Test(std::vector<std::string> (&logs)[2])
{
    static const char *const names[] = {"Alps1", "africa 2", "", "MP_map"};
    static const char *const players[] = {"Rifleman", "", "-", "A long name of a player"};
    g_screenX = Pick({640, 1024, 1600});
    g_screenY = Pick({480, 768, 1200});
    for (bool &t : g_hasText)
        t = P(0.8);
    g_hasBar = P(0.9);
    g_openFails = P(0.1);
    g_cooperative = P(0.4);
    g_renderState = I(0, 3);
    for (int k = 0; k < INTERFACE_FRAMES; ++k)
        RandomFrame(k);
    if (P(0.7))
        FrameAt(CAMERA)->m_frameFlags &= ~uint32_t(FRMFLAGS_POS_LOCKED);
    for (int k = 0; k < 4; ++k)
        Ref<int>(FrameAt(SCENE), uint32_t(0x244 + k * 4)) = P(0.2) ? I(1, 9) : k < 2 ? 0 : k == 2 ? g_screenX : g_screenY;
    Ref<void *>(FrameAt(SCENE), 0x1F8) = FrameAt(SECTOR);
    for (int k = 0; k < 4; ++k)
        *reinterpret_cast<void ***>(FrameAt(SCENE + k)) = g_vts[k];
    g_arenaStart = g_arena;
    for (uint32_t &s : g_driverState)
        s = uint32_t(I(0, 2));
    S_Mission m = {{P(0.8) ? I(0, 9999) : -1, P(0.8) ? I(0, 9999) : -1}, P(0.8) ? I(0, 9999) : -1, Pick(names), {}};
    for (int n = P(0.3) ? 0 : I(1, 5); n > 0; --n)
        m.objectives.emplace_back(I(0, 9999), I(0, 9999));
    const int gameType = P(0.4) ? 0 : I(1, 6);
    const bool settings = P(0.95) || g_hasText[8] || g_hasText[9] || g_hasText[10];
    std::vector<S_Step> steps;
    for (int n = I(2, 14); n > 0; --n) {
        S_Step s = {};
        s.kind = P(0.35) ? 2 : I(0, 5);
        s.stage = I(0, LOADER_STAGE_COUNT - 1);
        s.team = I(-1, 2);
        s.fraction = P(0.3) ? Pick({0.0f, 1.0f, 0.5f}) : F(0, 1.1f);
        s.null = P(0.1);
        s.show = P(0.85);
        s.wait = P(0.5);
        s.two = P(0.5);
        s.mission = P(0.8);
        s.dedicated = settings && P(0.1);
        s.name = s.kind == 0 ? Pick(players) : Pick(names);
        for (int k = I(0, 4); k > 0; --k)
            s.keys.push_back(I(0, 0x40));
        steps.push_back(s);
    }
    const bool destroyed = P(0.2);
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        ResetBoxes();
        g_arena = g_arenaStart;
        MakeMission(m);
        Ref<int>(g_settingsBlock, 0x224) = gameType;
        g_mpSettings = settings ? reinterpret_cast<S_MultiplayerSettings *>(g_settingsBlock) : nullptr;
        *OriginalAt<void **>(0x008aea30) = settings ? g_settingsBlock : nullptr;
        if (side) {
            new (PScreen()) C_LoaderScreen();
        } else {
            std::memset(g_oScreen, 0xCC, sizeof g_oScreen);
            OFast<void>(0x006c97f0, static_cast<void *>(g_oScreen));
        }
        Snap();
        void *const o = g_oScreen;
        C_LoaderScreen *const p = PScreen();
        for (const S_Step &s : steps) {
            g_keys = s.keys;
            g_nextKey = 0;
            SetDedicated(s.dedicated);
            Log("step %d", s.kind);
            const char *name = s.null ? nullptr : s.name.c_str();
            const C_MissionDef *pm = s.mission ? PMission() : nullptr;
            void *om = s.mission ? g_oMission : nullptr;
            switch (s.kind) {
            case 0: side ? p->AddPlayer(name, s.team) : OThis<void>(0x006ca920, o, name, s.team); break;
            case 1:
                side ? p->Start(s.name.c_str(), s.show, s.wait, s.two, pm)
                     : OThis<void>(0x006c9990, o, s.name.c_str(), int(s.show), int(s.wait), int(s.two), om);
                break;
            case 2: side ? p->SetProgress(s.stage, s.fraction) : OThis<void>(0x006c9920, o, s.stage, s.fraction); break;
            case 3: side ? p->Finish() : OFast<void>(0x006c9910, o); break;
            case 4: side ? p->FinishLoading() : OFast<void>(0x006c9900, o); break;
            default: side ? p->Draw() : OFast<void>(0x006ca7c0, o);
            }
            Snap();
        }
        SetDedicated(false);
        if (destroyed) {
            side ? p->~C_LoaderScreen() : OFast<void>(0x006c9840, o);
        } else {
            side ? p->Close() : OFast<void>(0x006ca620, o);
            Snap();
        }
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    static_assert(offsetof(S_MultiplayerSettings, dedicated) == 0x170 && offsetof(S_MultiplayerSettings, gameType) == 0x224, "the original's settings");
    SetUpProfileKit();
    SetUpBoxes();
    new (&PMission()->m_objectives) std::vector<S_MissionObjective *>();
    struct S_Slot {
        int slot;
        const void *to;
    };
    const S_Slot graph[] = {{0x14, Fn(G_Messages)}, {0x18, Fn(G_ScrnX)}, {0x1C, Fn(G_ScrnY)}, {0x64, Fn(G_Clear)}, {0x68, Fn(G_BeginScene)},
                            {0x6C, Fn(G_EndScene)}, {0x70, Fn(G_Flip)}, {0x74, Fn(G_SetRenderState)}, {0x78, Fn(G_GetRenderState)},
                            {0x9C, Fn(G_Keyboard)}, {0xA0, Fn(G_Key)}};
    const std::vector<S_Slot> frames[4] = {
        {{0x78, Fn(S_Render)}, {0x7C, Fn(S_Find)}, {0x90, Fn(S_Camera)}, {0xF4, Fn(S_Open)}, {0x148, Fn(S_Viewport)}},
        {{0x7C, Fn(C_Range)}, {0x84, Fn(C_Scale)}, {0x88, Fn(C_Ortho)}},
        {{0x34, Fn(L_Name)}, {0x74, Fn(L_Type)}, {0x84, Fn(L_Color)}, {0x90, Fn(L_Power)}, {0x94, Fn(L_Mode)}},
        {{0x74, Fn(S_Light)}}};
    for (const S_Slot &s : graph)
        g_graphVt[s.slot / 4] = const_cast<void *>(s.to);
    for (int k = 0; k < 4; ++k) {
        for (void *&slot : g_vts[k])
            slot = const_cast<void *>(Fn(F_Other));
        std::copy(g_frameVt, g_frameVt + 0x74 / 4, g_vts[k]);
        for (const S_Slot &s : frames[k])
            g_vts[k][s.slot / 4] = const_cast<void *>(s.to);
    }
    g_driverVt[0x54 / 4] = const_cast<void *>(Fn(D_CreateFrame));
    for (void *&slot : g_effectsVt)
        slot = const_cast<void *>(Fn(FakeEffects));
    RedirectOriginal(0x00486510, Fn(O_Effects));
    RedirectOriginal(0x006e5380, Fn(O_GetText));
    RedirectOriginal(0x006b69d0, Fn(O_Cooperative));
    RedirectOriginal(0x006acb80, Fn(O_TypeText));
    RedirectOriginal(0x00731af0, Fn(O_Print));
}

}  // namespace H

S_MultiplayerSettings *g_settingsPointer;
S_MultiplayerSettings *&g_mpSettings = g_settingsPointer;

S_MpObjective *C_MpMissionDef::GetMpObjective(int index) const { return static_cast<S_MpObjective *>(m_objectives[size_t(index)]); }
bool C_GameProfile::IsCooperativeGame() const { return H::g_cooperative; }
C_str C_GameTexts::Get(int id) const { return C_str(H::AText(id).c_str()); }
int GetGameTypeTextId(int type) { return 5000 + type; }
C_GEffectsModule *GetGEffects() { return reinterpret_cast<C_GEffectsModule *>(&H::g_effects); }
void C_NetGame::PrintLoadProgress(int percent) { H::O_Print(this, percent); }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("loader_diff", exitCode))
        return exitCode;
    SetUp();
    g_case = "Loader";
    const int rounds = Rounds();
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("loader_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
