// The equipment panel (game/equipment_panel.cpp, 0x0066f160 .. 0x00672a30) against the original executable's. The frames,
// the menu's soldier, the item types and the stocks are loggers (menu_fake.inc, equip_kit.inc); the mission squad's
// functions are each side's own (profile_squad.cpp linked), so are the descriptions and the posted messages.
//
// A round: item types, a squad, the panel (described by BuildDescription, or its ids drawn), then its functions in any
// order; after each the panel's words, the squad and the messages posted.
//
// Not given (the original crashes): a negative soldier index, PutItem without a soldier, highlights missing in ShowAllowed,
// items of unknown types worn; an unknown type or no backpack taken off with the menu's soldier there (a count of -1: no
// end). Not compared: the count of the "none" MoveItem answers for one place (the original's DX).
// build_panel_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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

#include "game/controls.h"
#include "game/equipment_menu.h"
#include "game/equipment_panel.h"
#include "game/pending.h"

#include "original_exe.h"

#define INTERFACE_FRAMES 160
#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"
#include "menu_kit.inc"
#include "menu_fake.inc"
#include "equip_kit.inc"

namespace H {

// ---- the menu whose slots the items' callbacks call ----
bool Notified(const char *slot, const void *argument, const void *control, uint32_t notification, uint32_t value)
{
    Log("%s %s c%d %x %x", slot, argument ? "argument" : "null", FakeIndex(control), unsigned(notification), unsigned(value));
    return Answer() & 1;
}
#define NOTIFIES(X) X(OnItemNotify13, 0x5C) X(OnItemNotify60, 0x60) X(OnItemNotify0A, 0x64) X(OnItemNotify08, 0x68) X(OnItemNotify09, 0x6C) X(OnItemHover, 0x70)
class C_PanelMenu : public C_EquipmentMenuBase {
public:
    void OnMessage(S_ControlMessage *) override {}
    bool BuildScreens() override { return true; }
#define X(NAME, SLOT) \
    bool NAME(void *a, C_Control *c, uint32_t n, uint32_t v) override { return Notified(#NAME, a, c, n, v); }
    NOTIFIES(X)
#undef X
};
#define X(NAME, SLOT) \
    bool TC O_##NAME(void *, void *a, void *c, uint32_t n, uint32_t v) { return Notified(#NAME, a, c, n, v); }
NOTIFIES(X)
#undef X
void *g_menuVt[40];

void *g_panel;
std::string PartName(const void *p)
{
    if (p && p == g_menu)
        return "menu";
    if (p && p == g_panel)
        return "panel";
    for (int k = 0; k < TYPES; ++k)
        if (p == &g_images[k])
            return "image" + std::to_string(k);
    return "";
}
void Snap()
{
    std::string line = "panel soldier " + std::to_string(Ref<void *>(g_panel, 4) != nullptr);
    for (uint32_t at = 8; at < 0xA4; at += 4) {
        const uint32_t w = Ref<uint32_t>(g_panel, at);
        line += " " + (at == 0x68 ? std::to_string(SquadIndex(reinterpret_cast<const void *>(w)))
                                : at != 8 && w == reinterpret_cast<uintptr_t>(g_menu) ? HexWord(w)   // (a control id that is also the menu's address)
                                                                                      : Word(w));
    }
    g_log.push_back(line);
    SnapSquad();
    TakePosted();
}
int g_screenX, g_screenY;
int __stdcall G_ScrnX(void *) { return g_screenX; }
int __stdcall G_ScrnY(void *) { return g_screenY; }
void __stdcall V_UpdateBound(void *f)
{
    Log("%s UpdateWBoundProc", Name(f).c_str());
    Ref<uint32_t>(f, 0x1D0) |= 0x40000;
}
C_str *TC O_GetText(void *, C_str *out, int id) { return new (out) C_str(id == 0xAB4 ? "Weight" : "?"); }

struct S_Step {
    int op, a, soldier;
    uint32_t slot, control, control2;
    S_SoldierItem item;
    bool force, worn, stock;
};
// A control's id: the panel's with a kind and a child.
uint32_t RollControl(uint32_t base)
{
    return base | uint32_t(P(0.95) ? I(0, 11) : 0x18) << 12 | uint32_t(P(0.4) ? 0 : I(0, 6)) << 4 | (P(0.1) ? 1u : 0u);
}
void Test(std::vector<std::string> *logs)
{
    RollMenu(0, P(0.4) ? Pick({10, 30, 60}) : 0, 0);
    RollEquipment();
    g_screenX = Pick({640, 800, 1024, 1280, 1920});
    g_screenY = g_screenX * 3 / 4;
    const bool describe = P(0.4), menu = P(0.8), soldier = P(0.6), highlights = P(0.5);
    const uint32_t base = 0x4000000u * uint32_t(I(1, 5)) | 0x100000u * uint32_t(I(1, 3)), overweight = P(0.5) ? base | 0xD000 : 0;
    const int first = I(0, 3), beltScroll = I(0, 5), contentsScroll = I(0, 5);
    float bound[8];
    for (int k = 0; k < 4; ++k) {
        bound[k] = F(0, 0.5f) * (k == 1 ? -1.5f : 1);
        bound[k + 4] = bound[k] + F(0, 0.5f);
    }
    const bool boundValid = P(0.5);
    std::vector<S_Step> steps;
    for (int k = I(2, 12); k-- > 0;) {
        S_Step s;
        s.op = I(0, 26);
        s.a = I(0, 9);
        s.soldier = I(0, 4);
        s.slot = 1u << I(0, 6);
        s.control = RollControl(base);
        s.control2 = P(0.15) ? base | 0x6000 : RollControl(base);
        s.item = RollItem(P(0.9) ? I(0, TYPES - 1) : -1);
        if (P(0.05))
            s.item.typeId = Pick({int16_t(100), int16_t(500), int16_t(-3)});
        s.force = P(0.5);
        s.worn = P(0.7);
        s.stock = P(0.9);
        steps.push_back(s);
    }
    for (int side = 0; side < 2; ++side) {
        StartMenu<C_PanelMenu>(side, 0x200, 0);
        StartEquipment();
        if (!side)
            Ref<void *>(g_menu, 0) = g_menuVt;
        static uint8_t oPanel[0xA4];
        std::memset(oPanel, 0, sizeof oPanel);
        static_assert(sizeof(C_EquipmentPanel) == 0xA4, "the original's panel");
        C_EquipmentPanel *p = side ? new C_EquipmentPanel() : nullptr;
        g_panel = side ? static_cast<void *>(p) : oPanel;
        if (!side) {
            Ref<uint32_t>(oPanel, 0) = 0x008157cc;
            Ref<int>(oPanel, 0x64) = -1;
        }
        Ref<void *>(g_panel, 8) = menu ? g_menu : nullptr;
        void *const o = oPanel;
        const auto build = [&] {
            if (side) {
                S_ScreenDesc desc("PLAYER", "player", base & 0xFC000000);
                p->BuildDescription(&desc, FrameAt(0));
                LogScreenDesc(desc);
            } else {
                auto *desc = static_cast<S_OScreenDesc *>(std::calloc(1, 0x44));
                OThis<void *>(0x00626000, desc, "PLAYER", "player", base & 0xFC000000);
                OThis<void>(0x0066f200, o, desc, FrameAt(0));
                LogScreenDesc(*desc);
                OThis<void *>(0x00626170, desc, 1u);
            }
        };
        if (describe) {
            build();
        } else {
            // (The ids as the description leaves them.)
            const std::pair<uint32_t, uint32_t> ids[] = {{0x0C, 0xC000}, {0x14, 0x7010}, {0x18, 0x9010}, {0x44, 0x7020}, {0x48, 0x7030}, {0x4C, 0x9020}, {0x50, 0x9030},
                                                         {0x58, 0xB000}, {0x5C, 0x7040}, {0x60, 0x9040}, {0x6C, 0x1000}, {0x70, 0x2000}, {0x74, 0x3000}, {0x78, 0x4000},
                                                         {0x7C, 0x5000}, {0x80, 0x6000}};
            for (const auto &id : ids)
                Ref<uint32_t>(g_panel, id.first) = base | id.second;
            Ref<uint32_t>(g_panel, 0x10) = overweight;
            for (uint32_t k = 0; k < 4; ++k) {
                Ref<uint32_t>(g_panel, 0x84 + k * 4) = base | 0x8000 | (k + 1) << 4;
                Ref<uint32_t>(g_panel, 0x94 + k * 4) = base | 0xA000 | (k + 1) << 4;
            }
            if (highlights)
                for (uint32_t k = 0; k < 8; ++k)
                    Ref<void *>(g_panel, 0x24 + k * 4) = FrameAt(120 + int(k));
        }
        if (first < SquadSize()) {
            Ref<void *>(g_panel, 0x68) = SquadAt(first);
            Ref<int>(g_panel, 0x64) = first;
            Ref<int>(g_panel, 0x1C) = beltScroll;
            Ref<int>(g_panel, 0x20) = contentsScroll;
        }
        I3D_frame *const area = FrameAt(1);
        std::memcpy(g_arena.frames[1] + 0x170, bound, sizeof bound);
        Ref<uint32_t>(area, 0x1D0) = boundValid ? 0x40000 : 0;
        const auto make = [&] { side ? p->CreateSoldier(reinterpret_cast<I3D_visual *>(area)) : OThis<void>(0x00670c00, o, area); };
        if (soldier)
            make();
        Snap();
        for (const S_Step &s : steps) {
            Log("step %d", s.op);
            const void *man = Ref<void *>(g_panel, 0x68);
            S_SoldierItem item = s.item, left;
            // (Often an item the place has.)
            const auto worn = [&](uint32_t slot) {
                static const int places[] = {0, 1, 4, 2, 3};
                if (!man || !s.worn)
                    return;
                for (int bit = 0; bit < 5; ++bit)
                    if (slot == 1u << bit)
                        item.typeId = SquadItems(man, places[bit])->typeId;
                const int list = slot == 0x40;
                if (slot >= 0x20 && ListSize(man, list) > 0)
                    item.typeId = Listed(man, list, s.a % ListSize(man, list)).typeId;
            };
            const bool known = TypeIndex(item.typeId) >= 0;
            auto *const stock = s.stock ? g_stocks[2] : nullptr;
            switch (s.op) {
            case 0:
            case 1:
                side ? p->SelectSoldier(s.soldier) : OThis<void>(0x00671010, o, s.soldier);
                break;
            case 2:
                Log("SlotOfControl %x", unsigned(side ? p->SlotOfControl(s.control) : OriginalAt<uint32_t(__stdcall *)(uint32_t)>(0x00671290)(s.control)));
                break;
            case 3:
                Log("CountItems %d", side ? p->CountItems(s.control, item) : OThis<int>(0x00671260, o, s.control, &item));
                break;
            case 4:
                worn(s.slot);
                if (TypeIndex(item.typeId) < 0 && Ref<void *>(g_panel, 4))
                    break;
                Log("RemoveItem %d", side ? p->RemoveItem(s.slot, item) : OThis<int>(0x00671360, o, s.slot, &item));
                break;
            case 5:
            case 6:
                worn(C_EquipmentPanel::SlotOfControl(s.control));
                if (TypeIndex(item.typeId) < 0 && Ref<void *>(g_panel, 4))
                    break;
                Log("RemoveItemAt %d", side ? p->RemoveItemAt(s.control, item) : OThis<int>(0x006713c0, o, s.control, &item));
                break;
            case 7:
            case 8:
                if (!man || !known)
                    break;
                if (side)
                    left = p->PutItem(s.slot, item);
                else
                    OThis<void *>(0x00671410, o, &left, s.slot, &item);
                break;
            case 9:
            case 10:
                if (side)
                    left = p->PutItemChecked(s.slot, item, s.force);
                else
                    OThis<void *>(0x00671500, o, &left, s.slot, &item, int(s.force));
                break;
            case 11:
                if (side)
                    left = p->PutItemAt(s.control, item);
                else
                    OThis<void *>(0x006716c0, o, &left, s.control, &item);
                break;
            case 12:
            case 13:
            case 14:
                if (side)
                    left = p->DropItem(item, s.force);
                else
                    OThis<void *>(0x006716f0, o, &left, &item, int(s.force));
                break;
            case 15:
            case 16:
            case 17:
                worn(C_EquipmentPanel::SlotOfControl(s.control));
                if (TypeIndex(item.typeId) < 0 && Ref<void *>(g_panel, 4))
                    break;
                if (side)
                    left = p->MoveItem(item, s.control, s.control2);
                else
                    OThis<void *>(0x006719a0, o, &left, &item, s.control, s.control2);
                if (C_EquipmentPanel::SlotOfControl(s.control) == C_EquipmentPanel::SlotOfControl(s.control2))
                    left.present = 0;
                break;
            case 18:
            case 19: {
                static const uint32_t arrows[] = {0x7020, 0x7030, 0x9020, 0x9030, 0x7010};
                void *c = s.a ? NewControl(base | arrows[s.a % 5]) : nullptr;
                for (int k = 0; k < 1 + s.soldier; ++k)
                    Log("OnScroll %d", side ? p->OnScroll(p, nullptr, static_cast<C_Control *>(c), 0, 0) : OThis<bool>(0x00671ac0, o, nullptr, c, 0, 0));
                break;
            }
            case 20:
                side ? p->ShowItem(s.control, item) : OriginalAt<void(__stdcall *)(uint32_t, void *)>(0x00671f60)(s.control, &item);
                break;
            case 21:
                if (s.a < 5 && man && SquadItems(man, 2)->typeId < 0 && Ref<void *>(g_panel, 4))
                    break;
                if (s.a < 5)
                    side ? p->ReturnBackpack(reinterpret_cast<C_ItemStock *>(stock)) : OThis<void>(0x00672720, o, stock);
                else
                    side ? p->ReturnItems(reinterpret_cast<C_ItemStock *>(stock)) : OThis<void>(0x006727f0, o, stock);
                break;
            case 22:
                Log("HasLargeWeapon %d", side ? p->HasLargeWeapon() : OThis<bool>(0x0066f1a0, o));
                Log("IsLargeWeapon %d", side ? p->IsLargeWeapon(item.typeId) : OriginalAt<bool(__stdcall *)(int)>(0x0066f160)(item.typeId));
                break;
            case 23: {
                bool all = true;
                for (uint32_t k = 0; k < 8; ++k)
                    all = all && Ref<void *>(g_panel, 0x24 + k * 4);
                for (int k = 0; all && k < 2; ++k)
                    side ? p->ShowAllowed(item, k == 0 && s.force) : OThis<void>(0x006728a0, o, &item, int(k == 0 && s.force));
                break;
            }
            case 24:
                if (s.a < 3)
                    side ? p->TickSoldier(s.a * 50) : OThis<void>(0x00670be0, o, s.a * 50);
                else if (s.a < 5) {
                    if (0x00670bf0 >= kAbsentLimit)     // (the server has no RenderSoldier: nothing rendered)
                        side ? p->RenderSoldier() : OThis<void>(0x00670bf0, o);
                }
                else if (s.a < 8)
                    side ? p->DeleteSoldier() : OThis<void>(0x00670e40, o);
                else if (!Ref<void *>(g_panel, 4))
                    make();
                if (s.a == 9)
                    side ? p->CreateSoldier(nullptr) : OThis<void>(0x00670c00, o, static_cast<void *>(nullptr));
                break;
            case 25:
                side ? p->UpdateFace() : OThis<void>(0x00670e90, o);
                side ? p->DressSoldier() : OThis<void>(0x00670f20, o);
                if (Ref<void *>(g_panel, 4))
                    side ? p->AddToSoldier(s.slot, item) : OThis<void>(0x00670ee0, o, s.slot, &item);
                break;
            default: {
                // The callbacks' thunks; the load; the description.
                static const struct {
                    ControlCallback port;
                    uint32_t orig;
                } calls[] = {{&C_EquipmentMenuBase::CallItemNotify13, 0x00672fb0}, {&C_EquipmentMenuBase::CallItemNotify0A, 0x00672fc0},
                             {&C_EquipmentMenuBase::CallItemNotify08, 0x00672fd0}, {&C_EquipmentMenuBase::CallItemNotify09, 0x00672fe0},
                             {&C_EquipmentMenuBase::CallItemHover, 0x00672ff0},    {&C_EquipmentMenuBase::CallItemNotify60, 0x00677870}};
                void *c = NewControl(s.control);
                void *const argument = s.force ? g_stocks : nullptr;
                if (s.a < 6)
                    Log("callback %d", side ? calls[s.a].port(PortMenu(), argument, static_cast<C_Control *>(c), 0x4002000, s.slot)
                                            : OThis<bool>(calls[s.a].orig, g_menu, argument, c, 0x4002000u, s.slot));
                else if (s.a < 8)
                    side ? p->UpdateLoad() : OThis<void>(0x00672a30, o);
                else if (!describe)
                    build();
            }
            }
            g_log.push_back("item" + ItemText(item) + " left" + ItemText(left));
            Snap();
        }
        SnapFrames();
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    SetUpProfileKit();
    SetUpBoxes();
    SetUpMenus();
    SetUpEquipment();
    g_partName = PartName;
    NameFn(&C_EquipmentPanel::OnScroll, 0x00671ac0, "OnScroll");
    NameFn(&C_EquipmentMenuBase::CallItemNotify13, 0x00672fb0, "Notify13");
    NameFn(&C_EquipmentMenuBase::CallItemNotify0A, 0x00672fc0, "Notify0A");
    NameFn(&C_EquipmentMenuBase::CallItemNotify08, 0x00672fd0, "Notify08");
    NameFn(&C_EquipmentMenuBase::CallItemNotify09, 0x00672fe0, "Notify09");
    NameFn(&C_EquipmentMenuBase::CallItemHover, 0x00672ff0, "Hover");
#define X(NAME, SLOT) g_menuVt[SLOT / 4] = const_cast<void *>(Fn(O_##NAME));
    NOTIFIES(X)
#undef X
    g_graphVt[0x18 / 4] = const_cast<void *>(Fn(G_ScrnX));
    g_graphVt[0x1C / 4] = const_cast<void *>(Fn(G_ScrnY));
    RedirectOriginal(0x007e5356, Fn(V_UpdateBound));
    RedirectOriginal(0x006e5380, Fn(O_GetText));
}

}  // namespace H

void __stdcall I3D_visual::UpdateWBoundProc() { H::V_UpdateBound(this); }
C_str C_GameTexts::Get(int id) const { return C_str(id == 0xAB4 ? "Weight" : "?"); }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("panel_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    g_case = "Panel";
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("panel_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
