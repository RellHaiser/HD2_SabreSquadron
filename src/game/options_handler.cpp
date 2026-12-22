// The options screen's messages (original 0x0061bf00..0x00620e90; part 9e-viii; 9e-x: its description;
// 9e-xi: the video, sound, game and multiplayer pages; 9e-xii: the controls and keys pages).
#include "game/options_handler.h"

#include "game/control.h"
#include "common/c_str.h"
#include "game/controls.h"
#include "game/cursor.h"
#include "game/game.h"
#include "game/items_module.h"
#include "game/key_bindings.h"
#include "game/menu_state.h"
#include "game/profile.h"
#include "game/screen.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"

#include <cstring>

#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
#include "common/win_shim.h"   // (first: common/user_data.h's GetModuleFileNameA)
#include "common/os_files.h"
#include "common/settings_store.h"
#include "game/camera_module.h"
#include "game/game_texts.h"
#include "game/improved_options.h"
#include "game/settings_keys.h"
#include "game/port_texts.h"
#include "game/setup_settings.h"
#if LS3D_POSIX && !defined(_WIN32)
#include <dlfcn.h>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#endif

namespace {

// A screen's index: its id's top 6 bits.
constexpr int SCREEN_INDEX_SHIFT = 26;
constexpr uint32_t SCREEN_INDEX_MASK = 0x3F;

// The handler's messages (target 0).
enum : uint32_t {
    OPTIONS_MSG_SAVE = 0x200006F,
    OPTIONS_MSG_OPEN = 0x2000071,
    OPTIONS_MSG_LEAVE = 0x20000C4,
    OPTIONS_MSG_SHOW_UNBOUND = 0x20000C7,
    OPTIONS_MSG_RESTART = 0x2000300,        // (Port) the restart question's yes
};
// What leaving posts: the save and the menu's back, with bits 0x04001000.
constexpr uint32_t LEAVE_SAVE = 0x600106F, LEAVE_BACK = 0x6001003;
constexpr uint32_t TEXT_UNBOUND_KEY = 0x2530;

// (Port) The settings.ini pages' groups, each followed by its list (a place of its own: its lines' controls have
// parts): after the original's controls (the version's text is the 12th).
constexpr uint32_t DISPLAY_PAGE = 0xD00000, DISPLAY_LIST = 0xE00000, GRAPHICS_PAGE = 0xF00000, GRAPHICS_LIST = 0x1000000;
// (Port) The lists of settings.ini rows under the sound, controls and game pages' own controls.
constexpr uint32_t SOUND_ROWS = 0x1100000, CONTROLS_ROWS = 0x1200000, GAME_ROWS = 0x1300000;
// The screen's pages and their controls (below the screen's index).
constexpr uint32_t PAGES[] = {0x600000, 0x700000, 0x800000, 0x900000, 0xA00000, 0xB00000,
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
                              DISPLAY_PAGE, DISPLAY_LIST, GRAPHICS_PAGE, GRAPHICS_LIST, SOUND_ROWS, CONTROLS_ROWS, GAME_ROWS,
#endif
};
constexpr uint32_t KEYS_PAGE = 0x900000;
constexpr uint32_t GAMMA = 0x604000;
constexpr uint32_t DETAIL_LEVEL = 0x605000;
constexpr uint32_t SOUND_VOLUME = 0x706000;
constexpr uint32_t MUSIC_VOLUME = 0x707000;
constexpr uint32_t INVERT_MOUSE = 0x804000;
constexpr uint32_t MOUSE_SENSITIVITY = 0x806000;
constexpr uint32_t KEY_GROUPS = 0x902000;               // the groups' choice
constexpr uint32_t KEY_GROUP_LIST = 0x903000;
constexpr uint32_t SUBTITLES = 0xA02000;
constexpr uint32_t CROSSHAIR = 0xA03000;                // (the "parental lock" control)
constexpr uint32_t VOICE_CHAT = 0xB04000;
constexpr uint32_t VOICE_VALUE = 0xB06000;
// The key bindings' groups' lists: KEYS_PAGE | group << 12, groups 4 .. 8.
constexpr int FIRST_KEY_GROUP = 4, KEY_GROUP_END = 9;
// IGraph's info flags: the same as S_IGraphInit's (GetInfo is the engine's GetInitData).
constexpr uint32_t IGRAPH_FULLSCREEN = IG_INIT_FULLSCREEN;

// The screen's description: its controls' types, the texts and their styles.
constexpr int CONTROL_GROUP = 5, CONTROL_TEXT = 0x13, CONTROL_BUTTON = 0x14;
constexpr uint32_t BUTTON_STYLE = 0xD, VERSION_STYLE = 0x28;
constexpr uint32_t TEXT_VERSION = 0x7D6, TEXT_NO_NAME = 0x7E4;
// The third control (text_date01) gets the player's name, style 0xC.
constexpr uint32_t NAME_TEXT = 0x300000, NAME_STYLE = 0xC;
const char *const GROUP_FRAME = "GROptions";
// The pages' buttons: their frames (moved under the group's), texts and pages (back: leaving).
struct S_PageButton {
    const char *name;
    uint32_t textId;
    uint32_t page;
};
// The pages' controls' types and texts' styles.
constexpr int CONTROL_SLIDER = 8, CONTROL_LIST = 0x10, CONTROL_CHECK = 0x24;
constexpr uint32_t TITLE_STYLE = 0xB, CHECK_STYLE = 0xD;
constexpr uint32_t SLIDER_POSITIONS = 100;
// The detail switches' frames (renamed GD00..GD06) and texts; the detail levels' texts.
const char *const DETAIL_FRAMES[7] = {"nextdetail", "shadows", "mirrors", "morphing", "dynamic lightning",
                                      "light glow", "use high models"};
constexpr int DETAIL_MORPHING = 3, DETAIL_HIGH_MODELS = 6, DETAIL_CUSTOM = 3;
// The video page's controls by their index (after the texts and the gamma): the level list, GD00..
constexpr uint32_t DETAIL_LIST_INDEX = 5, DETAIL_SWITCHES = 7;
const uint32_t PAGES_ALL[] = {0x600000, 0x700000, 0x800000, 0x900000, 0xA00000, 0xB00000,
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
                              DISPLAY_PAGE, GRAPHICS_PAGE,
#endif
};
// The keys page: the layouts' buttons, the key lists' and the bindings' controls, their rows' spacing.
constexpr uint32_t DEFAULT_LAYOUT_BUTTON = 0x909000, LAYOUT_1_BUTTON = 0x90A000;
constexpr int CONTROL_KEY_LIST = 0xB, CONTROL_KEY = 0xD;
constexpr uint32_t KEY_LIST_ROWS = 9;
constexpr float KEY_ROW_STEP = -0.036f;
const char *const KEY_GROUPS_NAMES[] = {"GR_Movements", "GR_Weapons", "GR_Other", "GR_Selections", "GR_Tactical"};
// The "min / norm / max" texts' runs (styles 0x1B..0x1D, texts 0x7EE..0x7F0).
void AddLimits(S_ControlDesc *text)
{
    AddDescMessage(text, 0, CONTROL_MSG_ADD_TEXT_ID, 0x1B, 0x7EE);
    AddDescMessage(text, 0, CONTROL_MSG_ADD_TEXT_ID, 0x1C, 0x7EF);
    AddDescMessage(text, 0, CONTROL_MSG_ADD_TEXT_ID, 0x1D, 0x7F0);
}
void AddTitle(S_ControlDesc *group, const char *name, uint32_t textId)
{
    AddDescMessage(group->AddChild(CONTROL_TEXT, name), 0, CONTROL_MSG_SET_TEXT_ID, TITLE_STYLE, textId);
}
void AddCallback(S_ControlDesc *control, void *handler, ControlCallback callback)
{
    AddDescMessage(control, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CHANGED, reinterpret_cast<uintptr_t>(handler),
                   reinterpret_cast<uintptr_t>(callback));
}
// A slider's position (the control's CONTROL_MSG_GET_SLIDER: a float in value2).
float SliderPosition(C_Control *control)
{
    S_ControlMessage message;
    message.id = CONTROL_MSG_GET_SLIDER;
    control->HandleMessage(&message);
    const uint32_t bits = static_cast<uint32_t>(message.value2);
    float position;
    std::memcpy(&position, &bits, sizeof position);
    return position;
}

const S_PageButton PAGE_BUTTONS[] = {
    {"bvideo setup", 0x965, 0x600000}, {"bsound setup", 0x966, 0x700000}, {"bcontrols", 0x967, 0x800000},
    {"bgame setup", 0x968, 0xA00000}, {"bmultiplayer setup", 0x969, 0xB00000}, {"bback", 0x96A, 0},
};

void Post(uint32_t target, uint32_t id, uint32_t value = 0)
{
    S_ControlMessage message;
    message.target = target;
    message.id = id;
    message.value = value;
    PostControlMessage(message);
}

} // namespace

C_OptionsHandler::~C_OptionsHandler()
{
    if (m_cursor) {
        m_cursor->Release();
        m_cursor = nullptr;
    }
}

bool C_OptionsHandler::HandleMessage(S_ControlMessage *message)
{
    C_PlayerProfile *player = g_gameProfile.m_player;
    switch (message->id & CONTROL_MSG_MASK) {
    case MENU_MSG_ESCAPE: {
        C_Screen *top = g_menuScreens.empty() ? nullptr : g_menuScreens.back();
        if (!top || (top->GetId() >> SCREEN_INDEX_SHIFT & SCREEN_INDEX_MASK) != m_screen)
            return false;
        Post(0, OPTIONS_MSG_LEAVE);
        return true;
    }
    case OPTIONS_MSG_SAVE:
        player->SaveOptions();
        player->ApplyHardwareOption();
        player->GetKeyBindings()->ApplyChanged();
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
        // (Port) A change that waits for the next start: from the main menu the game offers to start again now (in a
        // mission the mission would be lost: the rows' (R) says it).
        if (SavePortRows() && !GetGame())
            OfferRestart();
#endif
        return true;
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
    case OPTIONS_MSG_RESTART:
        g_restartRequested = true;
        Post(0, MENU_MSG_QUIT);
        return true;
#endif
    case OPTIONS_MSG_OPEN:
        if (m_fillOnOpen) {
            Fill();
            m_fillOnOpen = false;
        }
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
        // (The file each time: it may have been changed by hand, or in the other menu.)
        FillPortRows();
#endif
        Post(0, MENU_MSG_OPEN_SCREEN, m_screen);
        return true;
    case OPTIONS_MSG_LEAVE:
        if (player->GetKeyBindings()->FindUnbound() != -1) {
            m_menu->ShowMessageId(MESSAGE_BOX_OK, TEXT_UNBOUND_KEY, OPTIONS_MSG_SHOW_UNBOUND, OPTIONS_MSG_SHOW_UNBOUND);
            return true;
        }
        for (uint32_t page : PAGES)
            Post(Id(page), CONTROL_MSG_HIDE);
        Post(0, LEAVE_SAVE);
        Post(0, LEAVE_BACK);
        return true;
    case OPTIONS_MSG_SHOW_UNBOUND: {
        // (The original asks a copy of the bindings.)
        const C_KeyBindings &bindings = *player->GetKeyBindings();
        const int index = bindings.FindUnbound();
        int textId = 0, group = 0;
        bindings.GetTextAndGroup(index, &textId, &group);
        for (uint32_t page : PAGES)
            Post(Id(page), page == KEYS_PAGE ? CONTROL_MSG_SHOW : CONTROL_MSG_HIDE);
        Post(Id(KEY_GROUPS), CONTROL_MSG_SET_CHECKED, static_cast<uint32_t>(group));
        int position = 0;
        bindings.GetGroupPosition(index, &position);
        if (position > 0)
            Post(Id(KEYS_PAGE) | (static_cast<uint32_t>(group + FIRST_KEY_GROUP) & 0xFF) << 12, CONTROL_MSG_SELECT_INDEX,
                 static_cast<uint32_t>(position - 1));
        return true;
    }
    default:
        return false;
    }
}

void C_OptionsHandler::Fill()
{
    const auto *options = g_gameProfile.GetDetailSettings();
    // (Only full screen has a gamma ramp.)
    const bool gamma = (GetIGraph()->GetInfo()->flags & IGRAPH_FULLSCREEN) != 0;
    Post(Id(GAMMA), gamma ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE);
    Post(Id(GAMMA), CONTROL_MSG_SET_POSITION, static_cast<uint32_t>(static_cast<int>(options->gamma)));
    Post(Id(SOUND_VOLUME), CONTROL_MSG_SET_POSITION, static_cast<uint32_t>(static_cast<int>(options->soundVolume)));
    Post(Id(MUSIC_VOLUME), CONTROL_MSG_SET_POSITION, static_cast<uint32_t>(static_cast<int>(options->musicVolume)));
    Post(Id(MOUSE_SENSITIVITY), CONTROL_MSG_SET_POSITION,
         static_cast<uint32_t>(static_cast<int>(options->mouseSensitivity)));
    Post(Id(DETAIL_LEVEL), CONTROL_MSG_SET_CHECKED, static_cast<uint32_t>(options->level));
    Post(Id(INVERT_MOUSE), CONTROL_MSG_SET_CHECKED_QUIET, options->invertMouse);
    Post(Id(SUBTITLES), CONTROL_MSG_SET_CHECKED_QUIET, options->subtitles);
    Post(Id(VOICE_CHAT), CONTROL_MSG_SET_CHECKED_QUIET, options->voiceChat);
    Post(Id(VOICE_VALUE), CONTROL_MSG_SET_POSITION, static_cast<uint32_t>(static_cast<int>(options->voiceValue)));
    Post(Id(CROSSHAIR), CONTROL_MSG_SET_CHECKED_QUIET, options->crosshair);
    Post(Id(VOICE_VALUE), options->voiceChat ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE);
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
    for (const S_SliderBox &pair : m_sliderBoxes)
        ShowSliderNumber(pair.slider, SliderValue(pair.slider));
    PostSliderBox(Id(VOICE_VALUE), options->voiceChat ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE);
#endif
    RefreshKeyGroups();
}

bool C_OptionsHandler::BuildScreen(S_ScreenDesc *desc, I3D_frame *model)
{
    I3D_frame *group = m_menu->AddFrame(C_str(GROUP_FRAME), FRAME_DUMMY, model, S_vector(0.0f, 0.0f, 0.0f));
    if (!group)
        return false;
    I3D_frame *buttons[6];
    for (int i = 0; i < 6; ++i)
        buttons[i] = model->FindChildFrame(PAGE_BUTTONS[i].name, FRAME_MASK_DUMMY);
    // The second "min / norm / max" text where the first is.
    I3D_frame *limits = model->FindChildFrame("text_min norm max", FRAME_MASK_VISUAL);
    I3D_frame *limits2 = model->FindChildFrame("text_min norm max02", FRAME_MASK_VISUAL);
    if (limits && limits2)
        limits2->SetPos(limits->GetWorldPos());
    for (I3D_frame *button : buttons) {
        if (!button)
            return false;
    }
    for (I3D_frame *button : buttons)
        button->LinkTo(group, 1);
    m_screen = static_cast<uint8_t>(desc->id >> 26 & 0x3F);
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, reinterpret_cast<uintptr_t>(this),
                     reinterpret_cast<uintptr_t>(&C_OptionsHandler::OnShown));
    AddDescMessage(desc->AddControl(CONTROL_TEXT, "text_screen"), 0, CONTROL_MSG_SET_TEXT_ID, 0xA, 0x961);
    AddDescMessage(desc->AddControl(CONTROL_TEXT, "text_date00"), 0, CONTROL_MSG_SET_TEXT_ID, 0xB, 0x962);
    AddDescMessage(desc->AddControl(CONTROL_TEXT, "text_date01"), 0, CONTROL_MSG_SET_TEXT_ID, 0xC, 0x963);
    AddDescMessage(desc->AddControl(CONTROL_TEXT, "text_profile00"), 0, CONTROL_MSG_SET_TEXT_ID, 0xB, 0x964);
    S_ControlDesc *options = desc->AddControl(CONTROL_GROUP, GROUP_FRAME);
    for (const S_PageButton &page : PAGE_BUTTONS) {
        S_ControlDesc *button = options->AddChild(CONTROL_BUTTON, page.name);
        AddDescMessage(button, 0, CONTROL_MSG_SET_TEXT_ID, BUTTON_STYLE, page.textId);
        if (page.page)
            AddDescMessage(button, Id(page.page), CONTROL_NOTIFY_CLICK | CONTROL_MSG_SHOW, 0);
        else
            AddDescMessage(button, 0, CONTROL_NOTIFY_CLICK | OPTIONS_MSG_LEAVE, 0);
    }
    BuildVideoPage(desc, model);
    BuildSoundPage(desc, model);
    BuildControlsPage(desc, model);
    BuildGamePage(desc, model);
    BuildMultiplayerPage(desc, model);
    AddDescMessage(desc->AddControl(CONTROL_TEXT, "text_h&dversion"), 0, CONTROL_MSG_SET_TEXT_ID, VERSION_STYLE,
                   TEXT_VERSION);
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
    BuildPortPages(desc, model, options, group);
#endif
    return true;
}

bool C_OptionsHandler::OnShown(void *handler, void *, C_Control *, uint32_t, uintptr_t)
{
    const auto *self = static_cast<C_OptionsHandler *>(handler);
    const C_str name = g_gameProfile.m_player->GetName();
    S_ControlMessage message;
    message.target = self->Id(NAME_TEXT);
    message.value = NAME_STYLE;
    if (name.IsEmpty()) {
        message.id = CONTROL_MSG_SET_TEXT_ID;
        message.value2 = TEXT_NO_NAME;
    } else {
        message.id = CONTROL_MSG_SET_TEXT;
        message.text = name;
    }
    PostControlMessage(message);
    return true;
}

S_ControlDesc *C_OptionsHandler::AddPage(S_ScreenDesc *desc, const char *name, uint32_t page)
{
    S_ControlDesc *group = desc->AddControl(CONTROL_GROUP, name);
    AddDescMessage(group, 0, CONTROL_MSG_HIDE, 0);
    for (uint32_t other : PAGES_ALL) {
        if (other != page)
            AddDescMessage(group, Id(other), CONTROL_NOTIFY_SHOWN | CONTROL_MSG_HIDE, 0);
    }
    return group;
}

bool C_OptionsHandler::BuildVideoPage(S_ScreenDesc *desc, I3D_frame *model)
{
    for (int i = 0; i < 7; ++i) {
        if (I3D_frame *frame = model->FindChildFrame(DETAIL_FRAMES[i], FRAME_MASK_VISUAL))
            frame->SetName(C_fstr("GD%02d", i).c_str());
    }
    S_ControlDesc *page = AddPage(desc, "graphics setup", 0x600000);
    AddTitle(page, "text_graphics setup", 0x96B);
    AddTitle(page, "text_gama correction", 0x96C);
    AddLimits(page->AddChild(CONTROL_TEXT, "text_min norm max02"));
    S_ControlDesc *gamma = page->AddChild(CONTROL_SLIDER, "scrollbar03");
    AddDescMessage(gamma, 0, CONTROL_MSG_SET_COUNT, SLIDER_POSITIONS);
    AddCallback(gamma, this, &C_OptionsHandler::OnSlider);
    S_ControlDesc *levels = page->AddChild(CONTROL_LIST, "geometry detail");
    for (uint32_t textId = 0x96E; textId <= 0x971; ++textId)
        AddDescMessage(levels, 0, CONTROL_MSG_ADD_ENTRY, textId);
    AddCallback(levels, this, &C_OptionsHandler::OnDetail);
    S_ControlDesc *detail = nullptr;
    for (int i = 0; i < 7; ++i) {
        detail = page->AddChild(CONTROL_CHECK, C_fstr("GD%02d", i).c_str());
        AddDescMessage(detail, 0, CONTROL_MSG_SET_TEXT_ID, CHECK_STYLE, 0x972 + static_cast<uint32_t>(i));
        AddCallback(detail, this, &C_OptionsHandler::OnDetail);
        // The morphing not switched in a game.
        if (i == DETAIL_MORPHING && GetGame())
            AddDescMessage(detail, 0, CONTROL_MSG_DEACTIVATE, 0);
    }
    // (The high models' switch hidden.)
    AddDescMessage(detail, 0, CONTROL_MSG_HIDE, 0);
    AddDescMessage(page->AddChild(CONTROL_TEXT, "text_modifications"), 0, CONTROL_MSG_ADD_TEXT_ID, TITLE_STYLE, 0x97E);
    return true;
}

bool C_OptionsHandler::BuildControlsPage(S_ScreenDesc *desc, I3D_frame *model)
{
    S_ControlDesc *page = AddPage(desc, "keysscreen", 0x800000);
    AddTitle(page, "text_controls setup", 0x989);
    S_ControlDesc *keys = page->AddChild(CONTROL_BUTTON, "bcontrols01");
    AddDescMessage(keys, 0, CONTROL_MSG_SET_TEXT_ID, BUTTON_STYLE, 0x98A);
    AddDescMessage(keys, Id(KEYS_PAGE), CONTROL_NOTIFY_CLICK | CONTROL_MSG_SHOW, 0);
    AddTitle(page, "text_mouse setup", 0x98B);
    S_ControlDesc *invert = page->AddChild(CONTROL_CHECK, "invert mouse");
    AddDescMessage(invert, 0, CONTROL_MSG_SET_TEXT_ID, CHECK_STYLE, 0x98C);
    AddCallback(invert, this, &C_OptionsHandler::OnCheck);
    AddTitle(page, "text_mouse sensitivity", 0x98D);
    S_ControlDesc *slider = page->AddChild(CONTROL_SLIDER, "scrollbar");
    AddDescMessage(slider, 0, CONTROL_MSG_SET_COUNT, SLIDER_POSITIONS);
    AddCallback(slider, this, &C_OptionsHandler::OnSlider);
    AddLimits(page->AddChild(CONTROL_TEXT, "text_minimal normal maximal"));
    // The joystick's, hidden.
    S_ControlDesc *joystick = page->AddChild(CONTROL_TEXT, "text_joystick setup");
    AddDescMessage(joystick, 0, CONTROL_MSG_SET_TEXT_ID, TITLE_STYLE, 0x98F);
    AddDescMessage(joystick, 0, CONTROL_MSG_HIDE, 0);
    const struct {
        int type;
        const char *name;
        uint32_t textId;
    } hidden[] = {{CONTROL_BUTTON, "bcalibrate", 0x990}, {CONTROL_CHECK, "force feedback", 0x991}, {CONTROL_CHECK, "lock fire", 0x992}};
    for (const auto &control : hidden) {
        S_ControlDesc *child = page->AddChild(control.type, control.name);
        AddDescMessage(child, 0, CONTROL_MSG_SET_TEXT_ID, CHECK_STYLE, control.textId);
        AddDescMessage(child, 0, CONTROL_MSG_HIDE, 0);
    }

    // The keys page (hidden; shown: the controls page hidden).
    S_ControlDesc *bindings = desc->AddControl(CONTROL_GROUP, "keysscreen01");
    AddDescMessage(bindings, 0, CONTROL_MSG_HIDE, 0);
    AddDescMessage(bindings, Id(0x800000), CONTROL_NOTIFY_SHOWN | CONTROL_MSG_HIDE, 0);
    AddTitle(bindings, "text_last save01", 0x993);
    S_ControlDesc *groups = bindings->AddChild(CONTROL_LIST, "controls");
    for (uint32_t textId = 0x994; textId <= 0x998; ++textId)
        AddDescMessage(groups, 0, CONTROL_MSG_ADD_ENTRY, textId);
    AddCallback(groups, this, &C_OptionsHandler::OnKeyGroup);
    AddDescMessage(bindings->AddChild(CONTROL_SLIDER, "scroll00"), 0, CONTROL_MSG_SET_VALUE, Id(KEYS_PAGE | FIRST_KEY_GROUP << 12));
    I3D_frame *input = model->FindChildFrame("hkinput", FRAME_MASK_DUMMY);
    I3D_frame *text = model->FindChildFrame("hktext", FRAME_MASK_VISUAL);
    if (!input || !text)
        return false;
    text->LinkTo(input, 1);
    for (int group = 0; group < 5; ++group)
        BuildKeyGroup(bindings, model, C_str(KEY_GROUPS_NAMES[group]), group);
    for (const auto &button : {std::make_pair("bdefault*", 0x999u), std::make_pair("bback01", 0x99Bu)}) {
        S_ControlDesc *layout = bindings->AddChild(CONTROL_BUTTON, button.first);
        AddDescMessage(layout, 0, CONTROL_MSG_SET_TEXT_ID, CHECK_STYLE, button.second);
        AddDescMessage(layout, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, reinterpret_cast<uintptr_t>(this),
                       reinterpret_cast<uintptr_t>(&C_OptionsHandler::OnKeyLayout));
    }
    return true;
}

bool C_OptionsHandler::BuildKeyGroup(S_ControlDesc *page, I3D_frame *model, C_str name, int group)
{
    I3D_frame *dummy = I3DGetDriver()->CreateFrame(FRAME_DUMMY);
    I3D_frame *input = model->FindChildFrame("hkinput", FRAME_MASK_DUMMY);
    I3D_frame *screen = model->FindChildFrame("keysscreen01", FRAME_MASK_DUMMY);
    // (The dummy leaked, as the original.)
    if (!input || !dummy || !screen)
        return false;
    dummy->LinkTo(screen, 0);
    dummy->SetPos(S_vector(0.0f, 0.0f, 0.0f));
    dummy->SetName(name.c_str());
    m_menu->GetModels().push_back(dummy);
    dummy->Update();
    input->LinkTo(dummy, 1);
    input->SetOn(true);
    input->Update();
    S_ControlDesc *list = page->AddChild(CONTROL_KEY_LIST, name.c_str());
    AddDescMessage(list, 0, CONTROL_MSG_SET_VISIBLE, KEY_LIST_ROWS);
    AddDescMessage(list, 0, CONTROL_MSG_SET_VALUE, Id(KEY_GROUP_LIST));
    const float step = -KEY_ROW_STEP;
    uint32_t stepBits;
    std::memcpy(&stepBits, &step, sizeof stepBits);
    AddDescMessage(list, 0, CONTROL_MSG_SET_DOWN_STEP, 0, stepBits);
    if (group != 0)
        AddDescMessage(list, 0, CONTROL_MSG_HIDE, 0);
    // (The original asks a copy of the bindings.)
    const C_KeyBindings &bindings = *g_gameProfile.m_player->GetKeyBindings();
    int row = 0;
    for (int i = 0; i < bindings.GetCount(); ++i) {
        int textId = 0, bindingGroup = 0;
        bindings.GetTextAndGroup(i, &textId, &bindingGroup);
        if (bindingGroup != group)
            continue;
        const C_str rowName = C_fstr("Control%2d", i);
        I3D_frame *copy = nullptr;
        CloneFrameTree(copy, input, nullptr);
        m_menu->GetFrames().push_back(copy);
        copy->SetName(rowName.c_str());
        const S_vector &pos = input->GetPos();
        copy->SetPosInline(S_vector(pos.x, pos.y, static_cast<float>(row) * KEY_ROW_STEP + pos.z));
        ++row;
        copy->LinkTo(dummy, 0);
        copy->SetOn(true);
        copy->Update();
        S_ControlDesc *binding = list->AddChild(CONTROL_KEY, rowName.c_str());
        AddDescMessage(binding, 0, CONTROL_MSG_SET_BINDING, static_cast<uint32_t>(i), static_cast<uintptr_t>(textId));
        AddCallback(binding, this, &C_OptionsHandler::OnKeyChanged);
    }
    if (group == 0)
        AddDescMessage(list, 0, CONTROL_MSG_REFRESH, 0);
    input->SetOn(false);
    input->Update();
    return true;
}

bool C_OptionsHandler::OnKeyGroup(void *handler, void *, C_Control *control, uint32_t, uintptr_t)
{
    const auto *self = static_cast<C_OptionsHandler *>(handler);
    S_ControlMessage selected;
    selected.id = CONTROL_MSG_GET_SELECTED;
    control->HandleMessage(&selected);
    const int index = static_cast<int>(selected.value);
    if (index > -1) {
        for (uint32_t group = FIRST_KEY_GROUP; group < KEY_GROUP_END; ++group) {
            const uint32_t list = self->Id(KEYS_PAGE | group << 12);
            if (group == static_cast<uint32_t>(index) + FIRST_KEY_GROUP) {
                Post(list, CONTROL_MSG_SHOW);
                Post(self->Id(KEY_GROUP_LIST), CONTROL_MSG_SET_VALUE, list);
                Post(list, CONTROL_MSG_REFRESH);
            } else {
                Post(list, CONTROL_MSG_HIDE);
            }
        }
    }
    return true;
}

bool C_OptionsHandler::OnKeyChanged(void *handler, void *, C_Control *, uint32_t, uintptr_t)
{
    return static_cast<C_OptionsHandler *>(handler)->RefreshKeyGroups();
}

bool C_OptionsHandler::OnKeyLayout(void *handler, void *, C_Control *control, uint32_t, uintptr_t)
{
    if (!control)
        return false;
    auto *self = static_cast<C_OptionsHandler *>(handler);
    const uint32_t id = control->GetId();
    const int layout = id != self->Id(DEFAULT_LAYOUT_BUTTON) && id == self->Id(LAYOUT_1_BUTTON) ? 1 : 0;
    g_gameProfile.m_player->SetKeyLayout(layout);
    self->RefreshKeyGroups();
    return true;
}

bool C_OptionsHandler::BuildSoundPage(S_ScreenDesc *desc, I3D_frame *)
{
    S_ControlDesc *page = AddPage(desc, "sound setup", 0x700000);
    AddTitle(page, "text_sound setup", 0x979);
    AddTitle(page, "text_sound volume", 0x97A);
    AddLimits(page->AddChild(CONTROL_TEXT, "text_min norm max"));
    AddTitle(page, "text_music volume", 0x97C);
    S_ControlDesc *limits = page->AddChild(CONTROL_TEXT, "text_min norm max01");
    AddDescMessage(limits, 0, CONTROL_MSG_SET_MARGIN, 1);
    AddLimits(limits);
    for (const char *name : {"scrollbar01", "scrollbar02"}) {
        S_ControlDesc *slider = page->AddChild(CONTROL_SLIDER, name);
        AddDescMessage(slider, 0, CONTROL_MSG_SET_COUNT, SLIDER_POSITIONS);
        AddCallback(slider, this, &C_OptionsHandler::OnSlider);
    }
    return true;
}

bool C_OptionsHandler::BuildGamePage(S_ScreenDesc *desc, I3D_frame *)
{
    S_ControlDesc *page = AddPage(desc, "gameoptions", 0xA00000);
    AddTitle(page, "text_game options", 0x99D);
    S_ControlDesc *subtitles = page->AddChild(CONTROL_CHECK, "subtitles");
    AddDescMessage(subtitles, 0, CONTROL_MSG_SET_TEXT_ID, CHECK_STYLE, 0x99E);
    AddCallback(subtitles, this, &C_OptionsHandler::OnCheck);
    // (The crosshair's: the "parental lock" control with a text of its own.)
    S_ControlDesc *crosshair = page->AddChild(CONTROL_CHECK, "parental lock");
    AddDescMessage(crosshair, 0, CONTROL_MSG_SET_TEXT_ID, CHECK_STYLE, 0x4EF4);
    AddCallback(crosshair, this, &C_OptionsHandler::OnCheck);
    if (GetGame())
        AddDescMessage(crosshair, 0, CONTROL_MSG_DEACTIVATE, 0);
    return true;
}

bool C_OptionsHandler::BuildMultiplayerPage(S_ScreenDesc *desc, I3D_frame *)
{
    S_ControlDesc *page = AddPage(desc, "network settings", 0xB00000);
    // (Quirk kept: the connection's controls added, the group hidden again for each.)
    page->AddChild(CONTROL_TEXT, "text_connection rate");
    AddDescMessage(page, 0, CONTROL_MSG_HIDE, 0);
    page->AddChild(CONTROL_LIST, "connection");
    AddDescMessage(page, 0, CONTROL_MSG_HIDE, 0);
    AddTitle(page, "text_voice-chat settings", 0x981);
    S_ControlDesc *voice = page->AddChild(CONTROL_CHECK, "enable voice-chat");
    AddDescMessage(voice, 0, CONTROL_MSG_SET_TEXT_ID, CHECK_STYLE, 0x97F);
    AddCallback(voice, this, &C_OptionsHandler::OnVoiceChat);
    AddTitle(page, "text_voice-chat volume", 0x980);
    S_ControlDesc *slider = page->AddChild(CONTROL_SLIDER, "scrollbar04");
    AddDescMessage(slider, 0, CONTROL_MSG_SET_COUNT, SLIDER_POSITIONS);
    AddCallback(slider, this, &C_OptionsHandler::OnSlider);
    S_ControlDesc *limits = page->AddChild(CONTROL_TEXT, "text_min norm max020");
    AddDescMessage(limits, 0, CONTROL_MSG_SET_MARGIN, 1);
    AddLimits(limits);
    AddTitle(page, "text_network setup", 0x9A9);
    return true;
}

bool C_OptionsHandler::OnSlider(void *handler, void *, C_Control *control, uint32_t, uintptr_t)
{
    if (!control)
        return false;
    const auto *self = static_cast<C_OptionsHandler *>(handler);
    const float position = SliderPosition(control);
    if (!self->ApplySlider(control->GetId(), position))
        return false;
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
    self->ShowSliderNumber(control->GetId(), position);
#endif
    return true;
}

bool C_OptionsHandler::ApplySlider(uint32_t id, float position) const
{
    const C_OptionsHandler *self = this;
    C_PlayerProfile *player = g_gameProfile.m_player;
    auto *options = player->GetOptions();
    if (id == self->Id(GAMMA)) {
        options->gamma = position;
        player->ApplyGamma();
    } else if (id == self->Id(SOUND_VOLUME)) {
        options->soundVolume = position;
        player->ApplyVolume();
        self->m_menu->PlayClick();
    } else if (id == self->Id(MUSIC_VOLUME)) {
        // (Not below 1: off; NaN kept.)
        if (position < 1.0f)
            position = 0.0f;
        options->musicVolume = position;
        player->ApplyMusicVolume();
    } else if (id == self->Id(MOUSE_SENSITIVITY)) {
        options->mouseSensitivity = position;
        player->ApplyMouse();
    } else if (id == self->Id(VOICE_VALUE)) {
        options->voiceValue = position;
        player->ApplyVoiceValue();
    } else {
        return false;
    }
    return true;
}

float C_OptionsHandler::SliderValue(uint32_t id) const
{
    const auto *options = g_gameProfile.GetDetailSettings();
    if (id == Id(GAMMA))
        return options->gamma;
    if (id == Id(SOUND_VOLUME))
        return options->soundVolume;
    if (id == Id(MUSIC_VOLUME))
        return options->musicVolume;
    if (id == Id(MOUSE_SENSITIVITY))
        return options->mouseSensitivity;
    if (id == Id(VOICE_VALUE))
        return options->voiceValue;
    return 0.0f;
}

bool C_OptionsHandler::OnDetail(void *handler, void *, C_Control *control, uint32_t, uintptr_t value)
{
    if (!control)
        return false;
    const auto *self = static_cast<C_OptionsHandler *>(handler);
    auto *options = g_gameProfile.GetDetailSettings();
    const uint32_t index = control->GetId() >> 12 & 0xFF;
    if (index == DETAIL_LIST_INDEX) {
        if (value < 4)
            options->level = static_cast<int>(value);
        for (uint32_t i = 0; i < 7; ++i)
            Post(self->Id(0x600000 | (DETAIL_SWITCHES - 1 + i) << 12), CONTROL_MSG_SET_CHECKED_QUIET,
                 options->IsEnabled(static_cast<int>(i)));
        // The switches settable at the custom level only.
        const uint32_t activity = options->level == DETAIL_CUSTOM ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE;
        for (uint32_t i = 0; i < 7; ++i)
            Post(self->Id(0x600000 | (DETAIL_SWITCHES - 1 + i) << 12), activity);
        g_gameProfile.m_player->ApplyHardwareOption();
    } else if (index > DETAIL_LIST_INDEX && index < DETAIL_LIST_INDEX + 8) {
        options->SetSwitch(static_cast<int>(index - DETAIL_LIST_INDEX - 1), static_cast<uint8_t>(value) != 0);
    }
    return true;
}

bool C_OptionsHandler::OnCheck(void *handler, void *, C_Control *control, uint32_t, uintptr_t value)
{
    if (!control)
        return false;
    const auto *self = static_cast<C_OptionsHandler *>(handler);
    C_PlayerProfile *player = g_gameProfile.m_player;
    const uint32_t id = control->GetId();
    if (id == self->Id(INVERT_MOUSE)) {
        player->GetOptions()->invertMouse = static_cast<uint8_t>(value) != 0;
        player->ApplyMouse();
    } else if (id == self->Id(SUBTITLES)) {
        player->GetOptions()->subtitles = static_cast<uint8_t>(value) != 0;
    } else if (id == self->Id(CROSSHAIR)) {
        player->GetOptions()->crosshair = static_cast<uint8_t>(value) != 0;
    } else {
        return false;
    }
    return true;
}

bool C_OptionsHandler::OnVoiceChat(void *handler, void *, C_Control *, uint32_t, uintptr_t value)
{
    const auto *self = static_cast<C_OptionsHandler *>(handler);
    // (The switch the value's low byte; its volume by the whole value.)
    g_gameProfile.GetDetailSettings()->voiceChat = static_cast<uint8_t>(value) != 0;
    Post(self->Id(VOICE_VALUE), value ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE);
#if LS3D_PORTABLE && !defined(HD2_DEDICATED)
    self->PostSliderBox(self->Id(VOICE_VALUE), value ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE);
#endif
    return true;
}

bool C_OptionsHandler::RefreshKeyGroups()
{
    C_Control *list = m_menu->FindControl(Id(KEY_GROUP_LIST));
    if (!list)
        return false;
    S_ControlMessage value;
    value.id = CONTROL_MSG_GET_VALUE;
    list->HandleMessage(&value);
    const uint32_t chosen = value.value >> 12 & 0xFF;
    for (uint32_t group = FIRST_KEY_GROUP; group < KEY_GROUP_END; ++group) {
        if (group != chosen)
            Post(Id(KEYS_PAGE | group << 12), CONTROL_MSG_REFRESH);
    }
    Post(Id(KEYS_PAGE | chosen << 12), CONTROL_MSG_REFRESH);
    return true;
}

#if LS3D_PORTABLE && !defined(HD2_DEDICATED)

// ---- (port) the settings.ini pages: the display and graphics pages --------------------------------------------------

namespace {

constexpr int CONTROL_TITLED_EDIT = 0xE, CONTROL_SPIN = 0x10, CONTROL_HIDING_LIST = 0x23;
constexpr uint32_t VALUE_STYLE = 0xD;
constexpr uint32_t CHILD_PART_MASK = 0xF;
// The port's texts (24000..24999; until the text files have them, English).
constexpr int TEXT_DISPLAY_BUTTON = 24000, TEXT_DISPLAY_TITLE = 24001, TEXT_GRAPHICS_BUTTON = 24006,
              TEXT_GRAPHICS_TITLE = 24007, TEXT_RESTART_NOTE = 24008, TEXT_CHOICE_OFF = 24009;
// The display page's choices.
constexpr int TEXT_WINDOWED = 24060, TEXT_FULL_SCREEN = 24061, TEXT_MENU_BARS = 24062, TEXT_STRETCHED_MENUS = 24063,
              TEXT_PILLARBOX = 24064, TEXT_ON = 24066, TEXT_MAILBOX = 24067, TEXT_RESTART_QUESTION = 24068,
              TEXT_ADVANCED = 24090;
constexpr uint32_t TEXT_DETAIL_LEVELS = 0x96E, TEXT_DETAIL_SWITCHES = 0x972;
// The rows' labels by key (a number's: its box's title), in capitals as the original's check boxes.
struct S_PortLabel {
    const char *section;
    const char *name;
    int textId;
    const char *english;
};
const S_PortLabel PORT_LABELS[] = {
    {"Port", "Renderer", 24050, "RENDERER"},
    {"Port", "Resolution", 24051, "RESOLUTION"},
    {"Port", "WindowMode", 24052, "WINDOW MODE"},
    {"Port", "Widescreen", 24053, "WIDESCREEN"},
    {"Port", "Monitor", 24076, "MONITOR"},
    {"Render", "Stretch", 24054, "STRETCH TO THE SCREEN"},
    {"Render", "PresentMode", 24055, "VSYNC"},
    {"Render", "LowLatency", 24056, "LOW LATENCY"},
    {"Render", "MinimizeOnFocusLoss", 24057, "MINIMIZE ON ALT-TAB"},
    {"Display", "WaitInactive", 24058, "PAUSE IN THE BACKGROUND"},
    {"Profile", "Gamma", 24059, "GAMMA CORRECTION"},
    {"Graphics", "FieldOfView", 24002, "FIELD OF VIEW"},
    {"Graphics", "WeaponFieldOfView", 24003, "WEAPON FOV"},
    {"Graphics", "OriginalSightsFov", 24004, "ORIGINAL SIGHTS ZOOM"},
    {"Graphics", "CutsceneFill", 24005, "CUTSCENES FILL THE SCREEN"},
    {"Graphics", "VehicleLighting", 24020, "VEHICLE LIGHTING"},
    {"Graphics", "SoldierLighting", 24021, "SOLDIER LIGHTING"},
    {"Graphics", "SeatedShadows", 24022, "SEATED SOLDIERS' SHADOWS"},
    {"Graphics", "AnisotropicFiltering", 24023, "ANISOTROPIC FILTERING"},
    {"Graphics", "ImprovedMipmaps", 24024, "IMPROVED MIPMAPS"},
    {"Graphics", "ColorKeyMipmaps", 24025, "COLOR KEY MIPMAPS"},
    {"Render", "MSAA", 24026, "ANTI-ALIASING"},
    {"Render", "AlphaToCoverage", 24027, "ALPHA TO COVERAGE"},
    {"Render", "AmbientOcclusion", 24028, "AMBIENT OCCLUSION"},
    {"Render", "AmbientOcclusionStrength", 24029, "OCCLUSION STRENGTH %"},
    {"Render", "BicubicLightmaps", 24030, "SMOOTH LIGHTMAPS"},
    {"Render", "SoftParticles", 24031, "SOFT PARTICLES"},
    {"Render", "PerPixelLighting", 24032, "PER-PIXEL LIGHTING"},
    {"Render", "SunShadows", 24033, "SUN SHADOWS"},
    {"Render", "DetailedShadows", 24034, "DETAILED SHADOWS"},
    {"Render", "WaterReflections", 24035, "WATER REFLECTIONS"},
    {"Render", "WaterReflectionStrength", 24036, "REFLECTIONS %"},
    {"Render", "WaterShoreline", 24037, "SOFT SHORELINES"},
    {"Render", "WaterMotion", 24038, "MOVING WATER"},
    {"Render", "WaterGlint", 24039, "SUN GLINT ON WATER"},
    {"Render", "WaterFrameBlend", 24040, "SMOOTH WATER ANIMATION"},
    {"Render", "LodFades", 24041, "DETAIL LEVEL FADES"},
    {"Render", "RenderScale", 24042, "RENDER SCALE %"},
    {"Render", "Sharpening", 24043, "SHARPENING %"},
    {"Render", "Bloom", 24044, "BLOOM"},
    {"Render", "BloomStrength", 24045, "BLOOM STRENGTH %"},
    {"Render", "ToneCurve", 24046, "TONE CURVE"},
    {"Render", "ToneCurveStrength", 24047, "TONE CURVE %"},
    {"Sound", "Disabled", 24069, "SOUND OFF"},
    {"Mouse", "SensitivityPercent", 24071, "SENSITIVITY SCALE %"},
    {"Mouse", "FullTurns", 24072, "FULL FAST TURNS"},
    {"Mouse", "ZoomMatched", 24073, "MOUSE SPEED FOLLOWS ZOOM"},
    {"Fixes", "Simulation", 24074, "SIMULATION FIXES"},
    {"Game", "Language", 24075, "LANGUAGE"},
    {"Graphics", "TrilinearFiltering", 24077, "TRILINEAR FILTERING"},
    {"Graphics", "TrueColorTextures", 24078, "32-BIT IMAGE TEXTURES"},
    {"Graphics", "TrueColorLightmaps", 24079, "32-BIT LIGHTMAPS"},
    {"Graphics", "NearPortalDistance", 24080, "NEAR PORTAL REACH CM"},
    {"Render", "OpenGLStreaming", 24081, "OPENGL BUFFER STREAMING"},
    {"Render", "AmbientOcclusionRadius", 24082, "OCCLUSION RADIUS CM"},
    {"Render", "SoftParticlesDistance", 24083, "PARTICLE FADE CM"},
    {"Render", "WaterShorelineDistance", 24084, "SHORELINE FADE CM"},
    {"Render", "LodFadeTime", 24085, "DETAIL FADE TIME MS"},
    {"Render", "BloomThreshold", 24086, "BLOOM THRESHOLD %"},
    {"Display", "TrueColorTextures", 24087, "32-BIT TEXTURES"},
    {"Display", "HalfSizeTextures", 24088, "HALF-SIZE TEXTURES"},
    {"Display", "CompressedTextures", 24089, "COMPRESSED TEXTURES"},
};
// The display page's keys after its choices: the picture's and the window's ("Section/Name"), then (after the gamma)
// the view's ([Graphics]).
const char *const DISPLAY_KEYS[] = {"Render/LowLatency", "Render/MinimizeOnFocusLoss", "Display/WaitInactive"};
const char *const VIEW_KEYS[] = {"FieldOfView", "WeaponFieldOfView", "OriginalSightsFov", "CutsceneFill"};
constexpr const char VIEW_SECTION[] = "Graphics";
// The most sizes the resolution offers.
constexpr int MAX_SIZES = 64;
// A list's lines' step (the keys page's); the gaps around its column (world units).
constexpr float LINE_STEP = 0.036f;
constexpr float LIST_GAP = 0.012f;
// OriginalSightsFov changes nothing at the original's field of view.
constexpr long ORIGINAL_FOV = 80;
// A list's lines shown.
constexpr int LIST_LINES = 13;
// The profile's own options on the port's pages (Options.bin's, the original video page's): the gamma (50: linear), the
// detail level (DETAIL_CUSTOM: its switches settable), a switch.
enum E_ProfileRow { PROFILE_NONE, PROFILE_GAMMA, PROFILE_LEVEL, PROFILE_SWITCH };
constexpr settings_keys::S_SettingKey GAMMA_KEY = {"Profile", "Gamma", settings_keys::KIND_NUMBER, 0, 100, 1, 50, nullptr,
                                                   settings_keys::APPLY_LIVE, settings_keys::BACKEND_ANY,
                                                   settings_keys::PAGE_DISPLAY, nullptr, settings_keys::kNoField, 0, false};
constexpr settings_keys::S_SettingKey LEVEL_KEY = {"Profile", "DetailLevel", settings_keys::KIND_CHOICE, 0, 3, 1, 2,
                                                   "0|1|2|3", settings_keys::APPLY_LIVE, settings_keys::BACKEND_ANY,
                                                   settings_keys::PAGE_GRAPHICS, nullptr, settings_keys::kNoField, 0, false};
constexpr settings_keys::S_SettingKey SWITCH_KEY = {"Profile", "DetailSwitch", settings_keys::KIND_BOOL, 0, 1, 1, 0,
                                                    nullptr, settings_keys::APPLY_LIVE, settings_keys::BACKEND_ANY,
                                                    settings_keys::PAGE_GRAPHICS, nullptr, settings_keys::kNoField, 0, false};
// The display page's rows of choices that write more than one key, or a key under another name: their labels.
constexpr settings_keys::S_SettingKey ChoiceLabel(const char *name)
{
    return {"Port", name, settings_keys::KIND_CHOICE, 0, 0, 0, 0, nullptr, settings_keys::APPLY_RESTART,
            settings_keys::BACKEND_ANY, settings_keys::PAGE_DISPLAY, nullptr, settings_keys::kNoField, 0, false};
}
constexpr settings_keys::S_SettingKey RENDERER_KEY = ChoiceLabel("Renderer"), RESOLUTION_KEY = ChoiceLabel("Resolution"),
                                      WINDOW_KEY = ChoiceLabel("WindowMode"), WIDESCREEN_KEY = ChoiceLabel("Widescreen"),
                                      MONITOR_KEY = ChoiceLabel("Monitor");

// A profile row's value in the profile.
long ProfileValue(int profile, int index)
{
    const C_PlayerOptions *options = g_gameProfile.GetDetailSettings();
    if (!options)
        return 0;
    switch (profile) {
    case PROFILE_GAMMA:
        return settings_keys::Clamped(GAMMA_KEY, std::lround(options->gamma));
    case PROFILE_LEVEL:
        return options->level;
    default:
        return options->IsEnabled(index) ? 1 : 0;
    }
}

// The local axis of `frame` the nearest the world's up.
int UpAxis(I3D_frame *frame)
{
    const S_matrix &m = frame->GetMatrix();
    int axis = 0;
    for (int i = 1; i < 3; ++i) {
        if (std::fabs(m.m[i][1]) > std::fabs(m.m[axis][1]))
            axis = i;
    }
    return axis;
}

// The frame's scale along its local axis the nearest the world's up multiplied by `factor`.
void ScaleUp(I3D_frame *frame, float factor)
{
    S_vector scale = frame->GetScale();
    float *const parts[] = {&scale.x, &scale.y, &scale.z};
    *parts[UpAxis(frame)] *= factor;
    frame->SetScale(scale);
    frame->Update();
}

C_str PortText(int id, const char *english)
{
    // The language's text files first (a translation of one's own), then the port's translations, then English.
    if (g_texts.Has(id))
        return g_texts.Get(id);
    if (const char *translated = port_texts::Find(id, g_gameProfile.GetLanguage().c_str()))
        return C_str(translated);
    return C_str(english);
}

// A game text in capitals, as the menus' rows: the letters of Windows-1252 and 1250 too (the game's texts' code pages;
// both put a capital 0x20 below its small letter from 0xE0, and 0x10 below at 0x9A, 0x9C - 0x9E); none with the unicode
// font (Japanese, Russian: other encodings).
std::string UpperText(std::string text)
{
    if (g_gameProfile.UsesUnicodeFont())
        return text;
    for (char &c : text) {
        const auto b = static_cast<unsigned char>(c);
        if (b >= 'a' && b <= 'z')
            c = static_cast<char>(b - 0x20);
        else if (b >= 0xE0 && b != 0xF7 && b != 0xFF)
            c = static_cast<char>(b - 0x20);
        else if (b == 0x9A || b == 0x9C || b == 0x9D || b == 0x9E)
            c = static_cast<char>(b - 0x10);
    }
    return text;
}

// A key's label (none in the table: its name in capitals).
C_str KeyLabel(const settings_keys::S_SettingKey &key)
{
    for (const S_PortLabel &label : PORT_LABELS) {
        if (std::strcmp(label.section, key.section) == 0 && std::strcmp(label.name, key.name) == 0)
            return PortText(label.textId, label.english);
    }
    std::string name = key.name;
    for (char &c : name)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return C_str(name.c_str());
}

// A row's text: its label, " (R)" when it takes effect when the game starts again.
C_str RowText(const settings_keys::S_SettingKey &key)
{
    const C_str label = KeyLabel(key);
    return key.apply == settings_keys::APPLY_RESTART ? C_fstr("%s (R)", label.c_str()) : label;
}

// A choice key's choices ("0|2|4|8": four), and one's text on its row ("ANTI-ALIASING - 4X"; 0: off).
std::vector<std::string> Choices(const settings_keys::S_SettingKey &key)
{
    std::vector<std::string> choices;
    if (!key.choices)
        return choices;
    const char *start = key.choices;
    for (const char *p = start;; ++p) {
        if (*p == '|' || *p == 0) {
            choices.emplace_back(start, p);
            if (*p == 0)
                break;
            start = p + 1;
        }
    }
    return choices;
}

C_str ChoiceText(const settings_keys::S_SettingKey &key, const std::string &choice)
{
    const C_str label = RowText(key);
    if (choice == "0" || choice.empty())
        return C_fstr("%s - %s", label.c_str(), PortText(TEXT_CHOICE_OFF, "OFF").c_str());
    return C_fstr("%s - %sX", label.c_str(), choice.c_str());
}

// A number choice's index (not one of them: the default's, else the first).
uint32_t ChoiceIndex(const settings_keys::S_SettingKey &key, long value)
{
    const std::vector<std::string> choices = Choices(key);
    for (size_t pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < choices.size(); ++i) {
            if (std::atol(choices[i].c_str()) == (pass == 0 ? value : key.defaultValue))
                return static_cast<uint32_t>(i);
        }
    }
    return 0;
}

// The key a "Section/Name" names (none: null).
const settings_keys::S_SettingKey *KeyByPath(const char *path)
{
    const char *slash = path ? std::strchr(path, '/') : nullptr;
    if (!slash)
        return nullptr;
    const std::string section(path, slash);
    return settings_keys::Find(section.c_str(), slash + 1);
}

// A key's value in settings.ini (missing or not a number: its default; kept to its range).
long StoredValue(const settings_keys::S_SettingKey &key)
{
    settings::S_Value stored;
    long number = 0;
    if (settings::Store().Get(key.section, key.name, stored) && setup_settings::ParseNumber(stored.data, number))
        return settings_keys::Clamped(key, number);
    return key.defaultValue;
}

// A named export of the port's engine (the original's has none: null).
void *EngineExport(const char *name)
{
#if !LS3D_POSIX
    const HMODULE engine = GetModuleHandleA("LS3DF.dll");
    return engine ? reinterpret_cast<void *>(GetProcAddress(engine, name)) : nullptr;
#elif !defined(_WIN32)
    return dlsym(RTLD_DEFAULT, name);
#else
    (void)name;
    return nullptr;     // (a LS3D_FORCE_POSIX check build on Windows)
#endif
}

// The engine's back end (settings_keys::BACKEND_*): its GPU report starts with the SDL_GPU or OpenGL device it made;
// none made (or an engine without the report): Direct3D 8.
unsigned RunningBackend()
{
    using T_report = int (*)(char *, int);
    const auto report = reinterpret_cast<T_report>(EngineExport("LS3DF_GpuReport"));
    char text[128] = {};
    if (!report || report(text, static_cast<int>(sizeof text)) <= 0)
        return settings_keys::BACKEND_D3D8;
    if (std::strncmp(text, "GPU: SDL_GPU", 12) == 0)
        return settings_keys::BACKEND_SDLGPU;
    if (std::strncmp(text, "GPU: OpenGL", 11) == 0)
        return settings_keys::BACKEND_OPENGL;
    return settings_keys::BACKEND_D3D8;
}

// The key has a word in settings.ini (not missing, not empty before a comment).
bool HasWord(const settings_keys::S_SettingKey &key)
{
    settings::S_Value stored;
    return settings::Store().Get(key.section, key.name, stored) &&
           !settings::Trimmed(stored.data.substr(0, stored.data.find(';'))).empty();
}

// A key's word in settings.ini (up to a comment, without blanks; missing: empty). An empty PresentMode is the game's
// own: vsync in a window, in full screen [Display] VSync's (the engine's ChoosePresentMode).
std::string StoredWord(const settings_keys::S_SettingKey &key)
{
    settings::S_Value stored;
    std::string word;
    if (settings::Store().Get(key.section, key.name, stored))
        word = settings::Trimmed(stored.data.substr(0, stored.data.find(';')));
    if (word.empty() && settings::SameName(key.name, "PresentMode")) {
        const settings_keys::S_SettingKey *full = settings_keys::Find("Display", "Fullscreen");
        const settings_keys::S_SettingKey *vsync = settings_keys::Find("Display", "VSync");
        return full && vsync && StoredValue(*full) != 0 && StoredValue(*vsync) == 0 ? "immediate" : "vsync";
    }
    return word;
}

// The choice the file has: the first whose keys all have its values there, else the one with the most of them.
long StoredChoice(const std::vector<C_OptionsHandler::S_PortChoice> &choices)
{
    long best = 0;
    int bestScore = -1;
    for (size_t i = 0; i < choices.size(); ++i) {
        int asked = 0, matched = 0;
        for (const C_OptionsHandler::S_PortWrite &write : choices[i].writes) {
            if (!write.match)
                continue;
            ++asked;
            if (write.key->kind == settings_keys::KIND_TEXT_CHOICE)
                matched += settings::SameName(StoredWord(*write.key), write.value) ? 1 : 0;
            else
                matched += StoredValue(*write.key) == std::atol(write.value.c_str()) ? 1 : 0;
        }
        const int score = matched == asked ? 1 << 16 : matched;
        if (score > bestScore) {
            best = static_cast<long>(i);
            bestScore = score;
        }
    }
    return best;
}

// The displays when there are two or more (the engine's LS3DF_Displays; none with an engine without it): each writes its
// adapter number and its desktop's size (the RESOLUTION row's, unless that changes too).
std::vector<C_OptionsHandler::S_PortChoice> MonitorChoices()
{
    const settings_keys::S_SettingKey *adapter = settings_keys::Find("Display", "Adapter");
    const settings_keys::S_SettingKey *width = settings_keys::Find("Display", "Width");
    const settings_keys::S_SettingKey *height = settings_keys::Find("Display", "Height");
    using T_displays = int (*)(char *, int, int);
    using T_modesOf = int (*)(int, int *, int);
    const auto displays = reinterpret_cast<T_displays>(EngineExport("LS3DF_Displays"));
    const auto modesOf = reinterpret_cast<T_modesOf>(EngineExport("LS3DF_DisplayModesOf"));
    std::vector<C_OptionsHandler::S_PortChoice> choices;
    if (!adapter || !width || !height || !displays || !modesOf)
        return choices;
    constexpr int MAX_DISPLAYS = 8, NAME_SIZE = 64, NAME_SHOWN = 18;
    char names[MAX_DISPLAYS][NAME_SIZE] = {};
    const int count = std::min(displays(&names[0][0], NAME_SIZE, MAX_DISPLAYS), MAX_DISPLAYS);
    if (count < 2)
        return choices;
    for (int i = 0; i < count; ++i) {
        int size[2] = {};
        if (modesOf(i, size, 1) < 1)
            continue;
        std::string name(names[i], strnlen(names[i], NAME_SIZE));
        if (name.size() > NAME_SHOWN)
            name.resize(NAME_SHOWN);
        for (char &c : name)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const std::string text = name.empty() ? std::to_string(i + 1) : std::to_string(i + 1) + ": " + name;
        choices.push_back({text,
                           {{adapter, std::to_string(i), true},
                            {width, std::to_string(size[0]), false},
                            {height, std::to_string(size[1]), false}}});
    }
    if (choices.size() < 2)
        choices.clear();
    return choices;
}

// The languages: the folders of Text with the game's texts, english first (the game's when the file names none), the
// others by name.
std::vector<C_OptionsHandler::S_PortChoice> LanguageChoices()
{
    std::vector<C_OptionsHandler::S_PortChoice> choices;
    const settings_keys::S_SettingKey *key = settings_keys::Find(setup_settings::kGameSection, setup_settings::kLanguageKey);
    if (!key)
        return choices;
    std::vector<std::string> names;
    _finddata_t found;
    const intptr_t find = FileFindFirst("Text\\*", &found);
    if (find != -1) {
        do {
            const std::string name = found.name;
            if ((found.attrib & _A_SUBDIR) && name != "." && name != ".." &&
                FileExists(C_fstr("Text\\%s\\TEXTY.txt", name.c_str())))
                names.push_back(name);
        } while (FileFindNext(find, &found) == 0);
        FileFindClose(find);
    }
    const auto lower = [](std::string text) {
        for (char &c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    };
    std::sort(names.begin(), names.end(), [&](const std::string &a, const std::string &b) {
        const bool aFirst = settings::SameName(a, "english"), bFirst = settings::SameName(b, "english");
        return aFirst != bFirst ? aFirst : lower(a) < lower(b);
    });
    for (const std::string &name : names) {
        std::string text = name;
        for (char &c : text)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        choices.push_back({text, {{key, name, true}}});
    }
    return choices;
}

// The renderers (the portable builds': no Direct3D 8): OpenGL (the default, also with neither key), or SDL_GPU with
// its own choice of driver or one named.
std::vector<C_OptionsHandler::S_PortChoice> RendererChoices()
{
    const settings_keys::S_SettingKey *gpu = settings_keys::Find("Render", "SDLGPU");
    const settings_keys::S_SettingKey *openGl = settings_keys::Find("Render", "OpenGL");
    const settings_keys::S_SettingKey *driver = settings_keys::Find("Render", "SDLGPUDriver");
    if (!gpu || !openGl || !driver)
        return {};
    std::vector<C_OptionsHandler::S_PortChoice> choices = {{"OPENGL", {{gpu, "0", true}, {openGl, "1", false}}}};
    const char *const drivers[][2] = {
        {"", "SDL_GPU"},
#ifdef _WIN32
        {"direct3d12", "SDL_GPU: DIRECT3D 12"},
#endif
#ifndef __APPLE__
        {"vulkan", "SDL_GPU: VULKAN"},
#endif
    };
    for (const auto &d : drivers)
        choices.push_back({d[1], {{gpu, "1", true}, {openGl, "0", false}, {driver, d[0], true}}});
    return choices;
}

// The display's sizes (the engine's list: the desktop's first, then from the largest; with the original engine none),
// and the file's size where the list has not got it.
std::vector<C_OptionsHandler::S_PortChoice> ResolutionChoices()
{
    const settings_keys::S_SettingKey *width = settings_keys::Find("Display", "Width");
    const settings_keys::S_SettingKey *height = settings_keys::Find("Display", "Height");
    if (!width || !height)
        return {};
    // (The file's display's sizes; an engine without LS3DF_DisplayModesOf: the first display's.)
    using T_modes = int (*)(int *, int);
    using T_modesOf = int (*)(int, int *, int);
    const auto modes = reinterpret_cast<T_modes>(EngineExport("LS3DF_DisplayModes"));
    const auto modesOf = reinterpret_cast<T_modesOf>(EngineExport("LS3DF_DisplayModesOf"));
    const settings_keys::S_SettingKey *adapter = settings_keys::Find("Display", "Adapter");
    int sizes[2 * MAX_SIZES] = {};
    int count = modesOf && adapter ? modesOf(static_cast<int>(StoredValue(*adapter)), sizes, MAX_SIZES)
                : modes        ? modes(sizes, MAX_SIZES)
                               : 0;
    count = count < 0 ? 0 : count > MAX_SIZES ? MAX_SIZES : count;
    const int storedWidth = static_cast<int>(StoredValue(*width)), storedHeight = static_cast<int>(StoredValue(*height));
    bool listed = false;
    for (int i = 0; i < count; ++i)
        listed = listed || (sizes[2 * i] == storedWidth && sizes[2 * i + 1] == storedHeight);
    std::vector<C_OptionsHandler::S_PortChoice> choices;
    const auto add = [&](int w, int h) {
        choices.push_back({C_fstr("%d X %d", w, h).c_str(), {{width, std::to_string(w), true}, {height, std::to_string(h), true}}});
    };
    for (int i = 0; i < count; ++i) {
        // (The file's size among the others by its size: after the desktop's, before the first smaller one.)
        if (!listed && i > 0 && (sizes[2 * i] < storedWidth || (sizes[2 * i] == storedWidth && sizes[2 * i + 1] < storedHeight))) {
            add(storedWidth, storedHeight);
            listed = true;
        }
        add(sizes[2 * i], sizes[2 * i + 1]);
    }
    if (!listed)
        add(storedWidth, storedHeight);
    return choices;
}

// A window, or full screen (with SDL_GPU and OpenGL a borderless window over the display, its mode kept).
std::vector<C_OptionsHandler::S_PortChoice> WindowChoices()
{
    const settings_keys::S_SettingKey *full = settings_keys::Find("Display", "Fullscreen");
    if (!full)
        return {};
    return {{PortText(TEXT_WINDOWED, "WINDOW").c_str(), {{full, "0", true}}},
            {PortText(TEXT_FULL_SCREEN, "FULL SCREEN").c_str(), {{full, "1", true}}}};
}

// Widescreen: the view widened for the screen (HorPlus) with the menus kept 4:3 (MenuBars) or stretched across it, the
// original (neither), or the game drawn at 4:3 with bars at the sides (the engine's Pillarbox). (The original's view
// with 4:3 menus is not offered: a hand-made one shows the nearest.)
std::vector<C_OptionsHandler::S_PortChoice> WidescreenChoices()
{
    const settings_keys::S_SettingKey *view = settings_keys::Find("Graphics", "HorPlus");
    const settings_keys::S_SettingKey *menus = settings_keys::Find("Graphics", "MenuBars");
    const settings_keys::S_SettingKey *bars = settings_keys::Find("Render", "Pillarbox");
    if (!view || !menus || !bars)
        return {};
    const auto choice = [&](int text, const char *english, const char *v, const char *m, const char *b) {
        return C_OptionsHandler::S_PortChoice{PortText(text, english).c_str(),
                                              {{view, v, true}, {menus, m, true}, {bars, b, true}}};
    };
    return {choice(TEXT_MENU_BARS, "4:3 MENUS", "1", "1", "0"), choice(TEXT_STRETCHED_MENUS, "STRETCH MENUS", "1", "0", "0"),
            choice(TEXT_CHOICE_OFF, "OFF", "0", "0", "0"), choice(TEXT_PILLARBOX, "4:3 WITH BARS", "0", "0", "1")};
}

// The presents: waiting for the display (vsync), the newest frame each refresh (mailbox), or at once.
std::vector<C_OptionsHandler::S_PortChoice> PresentChoices(const settings_keys::S_SettingKey &present)
{
    return {{PortText(TEXT_ON, "ON").c_str(), {{&present, "vsync", true}}},
            {PortText(TEXT_MAILBOX, "FAST (MAILBOX)").c_str(), {{&present, "mailbox", true}}},
            {PortText(TEXT_CHOICE_OFF, "OFF").c_str(), {{&present, "immediate", true}}}};
}

void PostValues(uint32_t target, uint32_t id, uint32_t value, uintptr_t value2)
{
    S_ControlMessage message;
    message.target = target;
    message.id = id;
    message.value = value;
    message.value2 = value2;
    PostControlMessage(message);
}

uintptr_t FloatBits(float value)
{
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

// The frame moved by `offset` in the world (its virtual SetPos takes a world position).
void MoveWorld(I3D_frame *frame, const S_vector &offset)
{
    frame->SetPos(frame->GetWorldPos() + offset);
    frame->Update();
}

I3D_frame *Visual(I3D_frame *root, const char *name)
{
    return root ? root->FindChildFrame(name, FRAME_MASK_VISUAL) : nullptr;
}

// A control's part by its name's start ("normal*": the wildcard bit, as the controls find them).
constexpr uint32_t FIND_PART = 0x10000 | FRAME_MASK_VISUAL;

I3D_frame *Part(I3D_frame *root, const char *mask)
{
    return root ? root->FindChildFrame(mask, FIND_PART) : nullptr;
}

// A visual's world bound (its own: not its children's, whose states' frames overlap).
const I3D_bbox &Bound(I3D_frame *visual)
{
    return static_cast<I3D_visual *>(visual)->GetWorldBound();
}

// A copy's part that places it: a number box's face, a slider's or scroll bar's track and arrows, a spin's or check
// box's own visual.
I3D_frame *PlacingPart(I3D_frame *copy)
{
    if (copy->GetType() == FRAME_VISUAL)
        return copy;
    return Part(copy, "normal*");
}

// The frame moved so that its part's top is at `top`, and its right edge at `right` (none: across as its template,
// whose column the options' rows already share). (The parts' children's bounds are not used: the copies' are not
// placed yet.)
void Align(I3D_frame *frame, I3D_frame *part, float top, const float *right = nullptr)
{
    if (!part)
        return;
    const I3D_bbox &bound = Bound(part);
    MoveWorld(frame, S_vector(right ? *right - bound.max.x : 0.0f, top - bound.max.y, 0.0f));
}

// The port's pages' buttons first (where the video page's was: its options are on them), the others below in their
// order, the video page's hidden.
void ArrangeButtons(I3D_frame *model, S_ControlDesc *buttons)
{
    const char *const now[] = {"bvideo setup", "bsound setup", "bcontrols", "bgame setup", "bmultiplayer setup",
                               "bport display", "bport graphics"};
    const int order[] = {5, 6, 1, 2, 3, 4};
    // (By their faces' corners: the buttons' frames are not where their faces are.)
    I3D_frame *frames[7], *faces[7];
    S_vector slots[7];
    for (int i = 0; i < 7; ++i) {
        frames[i] = model->FindChildFrame(now[i], FRAME_MASK_DUMMY);
        faces[i] = Part(frames[i], "normal*");
        if (!faces[i])
            return;
        const I3D_bbox &bound = Bound(faces[i]);
        slots[i] = S_vector(bound.min.x, bound.max.y, 0.0f);
    }
    for (int slot = 0; slot < 6; ++slot) {
        const I3D_bbox &bound = Bound(faces[order[slot]]);
        MoveWorld(frames[order[slot]], slots[slot] - S_vector(bound.min.x, bound.max.y, 0.0f));
    }
    for (S_ControlDesc *child : buttons->children) {
        if (std::strcmp(child->name.c_str(), now[0]) == 0)
            AddDescMessage(child, 0, CONTROL_MSG_HIDE, 0);
    }
}

} // namespace

// The frames the pages copy: the options model's, and the templates model's ("create server", loaded hidden).
struct C_OptionsHandler::S_PortTemplates {
    I3D_frame *model = nullptr;
    I3D_frame *title = nullptr;         // the video page's title
    I3D_frame *label = nullptr;         // its gamma's title
    I3D_frame *slider = nullptr;        // its gamma's slider
    I3D_frame *spin = nullptr;          // its detail levels' spin
    I3D_frame *check = nullptr;         // the game page's subtitles
    I3D_frame *check2 = nullptr;        // its parental lock (a row below)
    I3D_frame *gameFace = nullptr;      // the game and multiplayer pages' buttons' faces
    I3D_frame *lastFace = nullptr;
    I3D_frame *lastButton = nullptr;
    I3D_frame *box = nullptr;           // "create server"'s bshort00 (none: sliders alone)
    I3D_frame *scroll = nullptr;        // the keys page's scroll bar (its list's lines are a list's)
};

I3D_frame *C_OptionsHandler::CopyFrame(const char *name, I3D_frame *source, I3D_frame *sourceParent, I3D_frame *parent,
                                       const S_vector &offset)
{
    I3D_frame *copy = nullptr;
    if (!source || !sourceParent || !CloneFrameTree(copy, source, nullptr) || !copy)
        return nullptr;
    m_menu->GetFrames().push_back(copy);
    copy->SetName(name);
    copy->LinkTo(sourceParent, 0);
    copy->Update();
    copy->LinkTo(parent, I3DLINK_KEEP_WORLD);
    copy->SetOn(true);
    copy->Update();
    MoveWorld(copy, offset);
    return copy;
}

I3D_frame *C_OptionsHandler::CopyButton(const char *name, const S_PortTemplates &t, I3D_frame *buttonGroup, int step)
{
    return CopyFrame(name, t.lastButton, t.lastButton->GetParent(), buttonGroup,
                     (t.lastFace->GetWorldPos() - t.gameFace->GetWorldPos()) * static_cast<float>(step));
}

void C_OptionsHandler::BuildPortPages(S_ScreenDesc *desc, I3D_frame *model, S_ControlDesc *buttons,
                                      I3D_frame *buttonGroup)
{
    m_rows.clear();
    settings::S_Value marker;
    if (settings::LegacyFilesOnly() || !settings::Store().Get(settings::kVersionSection, settings::kVersionKey, marker)) {
        dbgPrintf("Options: no port pages (the settings stay in the old files)");
        return;
    }
    S_PortTemplates t;
    t.model = model;
    t.title = Visual(model, "text_graphics setup");
    t.label = Visual(model, "text_gama correction");
    t.slider = Visual(model, "scrollbar03");
    t.spin = Visual(model, "geometry detail");
    t.check = Visual(model, "subtitles");
    t.check2 = Visual(model, "parental lock");
    t.scroll = Visual(model, "scroll00");
    I3D_frame *gameButton = model->FindChildFrame("bgame setup", FRAME_MASK_DUMMY);
    t.lastButton = model->FindChildFrame("bmultiplayer setup", FRAME_MASK_DUMMY);
    t.gameFace = Part(gameButton, "normal*");
    t.lastFace = Part(t.lastButton, "normal*");
    if (!t.title || !t.label || !t.slider || !t.spin || !t.check || !t.check2 || !t.scroll || !t.gameFace || !t.lastFace) {
        dbgPrintf("Options: no port pages (a frame of options.4ds missing)");
        return;
    }
    // The number boxes' template ("create server"'s copy with it: the Sabre Squadron and patch archives').
    if (I3D_frame *templates = m_menu->LoadHiddenModel("OPTIONS TEMPLATES", "create server"))
        t.box = templates->FindChildFrame("bshort00", FRAME_MASK_DUMMY);
    m_backend = RunningBackend();
    const bool display = desc->controls.size() + 1 == DISPLAY_PAGE >> 20 && BuildDisplayPage(desc, buttons, buttonGroup, t);
    const bool graphics = desc->controls.size() + 1 == GRAPHICS_PAGE >> 20 && BuildGraphicsPage(desc, buttons, buttonGroup, t);
    if (display && graphics)
        ArrangeButtons(model, buttons);
    BuildPageRows(desc, t);
    AddSliderBoxes(desc, t);
    dbgPrintf("Options: port pages, %u rows%s", static_cast<unsigned>(m_rows.size()),
              t.box ? "" : " (no number boxes: this \"create server\" model has no bshort00)");
}

void C_OptionsHandler::BuildPageRows(S_ScreenDesc *desc, const S_PortTemplates &t)
{
    // ([Sound] OpenAL not offered: the portable builds always play through OpenAL Soft.)
    AddPageRows(desc, 0x700000, "sound setup", SOUND_ROWS, "PS", {"scrollbar02", "text_min norm max01"}, {"Sound/Disabled"},
                t, false);
    AddPageRows(desc, 0x800000, "keysscreen", CONTROLS_ROWS, "PC", {"scrollbar", "text_minimal normal maximal"},
                {"Mouse/SensitivityPercent", "Mouse/FullTurns", "Mouse/ZoomMatched"}, t, false);
    AddPageRows(desc, 0xA00000, "gameoptions", GAME_ROWS, "PO", {"subtitles", "parental lock"}, {"Fixes/Simulation"}, t,
                true);
}

void C_OptionsHandler::AddSliderBoxes(S_ScreenDesc *desc, const S_PortTemplates &t)
{
    m_sliderBoxes.clear();
    if (!t.box)
        return;
    const S_vector none(0.0f, 0.0f, 0.0f);
    const struct {
        uint32_t page, slider;
        const char *pageName, *sliderName, *titleName, *boxName;
        uint32_t textId;
        const char *english;
    } sliders[] = {
        {0x700000, SOUND_VOLUME, "sound setup", "scrollbar01", "text_sound volume", "PS_box_sound", 0x97A, "Sound level"},
        {0x700000, MUSIC_VOLUME, "sound setup", "scrollbar02", "text_music volume", "PS_box_music", 0x97C, "Music level"},
        {0x800000, MOUSE_SENSITIVITY, "keysscreen", "scrollbar", "text_mouse sensitivity", "PC_box_mouse", 0x98D,
         "Mouse sensitivity"},
        {0xB00000, VOICE_VALUE, "network settings", "scrollbar04", "text_voice-chat volume", "PM_box_voice", 0x980,
         "Voice-chat volume"},
    };
    for (const auto &entry : sliders) {
        I3D_frame *pageFrames = t.model->FindChildFrame(entry.pageName, FRAME_MASK_DUMMY);
        I3D_frame *slider = Visual(t.model, entry.sliderName);
        I3D_frame *title = Visual(t.model, entry.titleName);
        if (!pageFrames || !slider || !title || desc->controls.size() < entry.page >> 20)
            continue;
        I3D_frame *copy = CopyFrame(entry.boxName, t.box, t.box->GetParent(), pageFrames, none);
        I3D_frame *part = copy ? PlacingPart(copy) : nullptr;
        if (!part)
            continue;
        // As the port's number rows: a line above the slider (a list's step), at its right arrow's edge, the title's text
        // (in capitals, as theirs) the box's, the original title hidden.
        I3D_frame *rightArrow = Part(slider, "normaldown*");
        const float right = rightArrow ? Bound(rightArrow).max.x : Bound(slider).max.x;
        Align(copy, part, Bound(slider).max.y + LINE_STEP, &right);
        S_ControlDesc *pageDesc = desc->controls[(entry.page >> 20) - 1];
        for (S_ControlDesc *child : pageDesc->children) {
            if (std::strcmp(child->name.c_str(), entry.titleName) == 0)
                AddDescMessage(child, 0, CONTROL_MSG_HIDE, 0);
        }
        std::string label = PortText(static_cast<int>(entry.textId), entry.english).c_str();
        while (!label.empty() && (label.back() == ':' || label.back() == ' '))
            label.pop_back();
        label = UpperText(label);
        S_ControlDesc *edit = pageDesc->AddChild(CONTROL_TITLED_EDIT, entry.boxName);
        AddDescMessage(edit, 0, CONTROL_MSG_SET_TEXT, VALUE_STYLE, C_str(label.c_str()));
        AddDescMessage(edit, 0, CONTROL_MSG_SET_DIGITS_ONLY, 1);
        AddDescMessage(edit, 0, CONTROL_MSG_SET_MAX_LENGTH, static_cast<uint32_t>(C_fstr("%u", SLIDER_POSITIONS - 1).Size()));
        AddDescMessage(edit, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_0B, reinterpret_cast<uintptr_t>(this),
                       reinterpret_cast<uintptr_t>(&C_OptionsHandler::OnSliderBox));
        m_sliderBoxes.push_back({Id(entry.slider), edit->id});
    }
}

void C_OptionsHandler::ShowSliderNumber(uint32_t slider, float position) const
{
    for (const S_SliderBox &pair : m_sliderBoxes) {
        if (pair.slider == slider)
            PostValues(pair.box, CONTROL_MSG_SET_NUMBER, VALUE_STYLE,
                       static_cast<uintptr_t>(std::lround(std::max(position, 0.0f))));
    }
}

void C_OptionsHandler::PostSliderBox(uint32_t slider, uint32_t message) const
{
    for (const S_SliderBox &pair : m_sliderBoxes) {
        if (pair.slider == slider)
            Post(pair.box, message);
    }
}

bool C_OptionsHandler::OnSliderBox(void *handler, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    const auto *self = static_cast<C_OptionsHandler *>(handler);
    if (!control || notification != CONTROL_NOTIFY_0B)
        return false;
    const uint32_t id = control->GetId() & ~CHILD_PART_MASK;
    for (const S_SliderBox &pair : self->m_sliderBoxes) {
        if (pair.box != id)
            continue;
        // A number typed, kept to the slider's positions; none: the value it had.
        S_ControlMessage ask;
        ask.id = CONTROL_MSG_GET_TEXT;
        control->HandleMessage(&ask);
        long typed = 0;
        float position = self->SliderValue(pair.slider);
        if (setup_settings::ParseNumber(std::string(ask.text.c_str()), typed))
            position = static_cast<float>(std::clamp(typed, 0L, static_cast<long>(SLIDER_POSITIONS - 1)));
        Post(pair.slider, CONTROL_MSG_SET_POSITION, static_cast<uint32_t>(position));
        self->ApplySlider(pair.slider, position);
        self->ShowSliderNumber(pair.slider, position);
        return true;
    }
    return false;
}

bool C_OptionsHandler::AddPageRows(S_ScreenDesc *desc, uint32_t page, const char *pageName, uint32_t listId,
                                   const char *prefix, std::initializer_list<const char *> below,
                                   std::initializer_list<const char *> keys, const S_PortTemplates &t, bool language)
{
    // (The list's id is its place among the screen's controls: the lists before it made.)
    if (desc->controls.size() + 1 != listId >> 20 || desc->controls.size() < page >> 20)
        return false;
    S_ControlDesc *pageDesc = desc->controls[(page >> 20) - 1];
    I3D_frame *pageFrames = t.model->FindChildFrame(pageName, FRAME_MASK_DUMMY);
    float top = 0.0f;
    bool found = false;
    for (const char *name : below) {
        if (I3D_frame *frame = Visual(t.model, name)) {
            const float y = Bound(frame).min.y;
            top = found ? std::min(top, y) : y;
            found = true;
        }
    }
    if (!pageDesc || !pageFrames || !found)
        return false;
    top -= LIST_GAP;
    std::vector<const settings_keys::S_SettingKey *> rows;
    int lines = 0;
    for (const char *path : keys) {
        if (const settings_keys::S_SettingKey *key = KeyByPath(path)) {
            rows.push_back(key);
            lines += key->kind == settings_keys::KIND_NUMBER ? 2 : 1;
        }
    }
    std::vector<S_PortChoice> languages;
    const settings_keys::S_SettingKey *languageKey = nullptr;
    if (language) {
        languages = LanguageChoices();
        languageKey = settings_keys::Find(setup_settings::kGameSection, setup_settings::kLanguageKey);
        if (languages.size() > 1 && languageKey)
            ++lines;
        else
            languages.clear();
    }
    if (lines == 0)
        return false;
    // Down to the port pages' lists' last line.
    const float bottom = Bound(t.title).min.y - LIST_GAP - LINE_STEP * static_cast<float>(LIST_LINES);
    const int room = std::max(1, static_cast<int>((top - bottom) / LINE_STEP));
    S_PortList list;
    if (!AddList(desc, pageDesc, pageFrames, prefix, t, list, top, std::min(lines, room), lines > room)) {
        dbgPrintf("Options: no rows under the %s page (their list not made)", pageName);
        return false;
    }
    for (const settings_keys::S_SettingKey *key : rows)
        AddKeyRow(list, *key, t, S_PortRow());
    if (!languages.empty())
        AddChoiceRow(list, *languageKey, std::move(languages), t);
    AddDescMessage(list.desc, 0, CONTROL_MSG_REFRESH, 0);
    return true;
}

bool C_OptionsHandler::AddList(S_ScreenDesc *desc, S_ControlDesc *page, I3D_frame *pageFrames, const char *prefix,
                               const S_PortTemplates &t, S_PortList &list, float top, int visible, bool scroll)
{
    const S_vector none(0.0f, 0.0f, 0.0f);
    const C_fstr name("%s list", page->name.c_str());
    list.prefix = prefix;
    list.lines = 0;
    list.frame = m_menu->AddFrame(name, FRAME_DUMMY, t.model, none);
    if (!list.frame)
        return false;
    // The list's column: the gamma slider's (to its right arrow).
    I3D_frame *rightArrow = Part(t.slider, "normaldown*");
    list.right = rightArrow ? Bound(rightArrow).max.x : Bound(t.slider).max.x;
    list.top = top;
    // The scroll bar right of the column, as tall as the list's lines.
    S_ControlDesc *bar = nullptr;
    if (scroll) {
        const C_fstr barName("%s_scroll", prefix);
        if (I3D_frame *barFrame = CopyFrame(barName.c_str(), t.scroll, t.scroll->GetParent(), pageFrames, none)) {
            const I3D_bbox bound = Bound(barFrame);
            const float barRight = list.right + LIST_GAP * 0.5f + (bound.max.x - bound.min.x);
            Align(barFrame, barFrame, list.top, &barRight);
            StretchBar(barFrame, LINE_STEP * static_cast<float>(visible) - LIST_GAP * 0.5f);
        }
        bar = page->AddChild(CONTROL_SLIDER, barName.c_str());
    }
    list.desc = desc->AddControl(CONTROL_HIDING_LIST, name.c_str());
    if (bar) {
        AddDescMessage(bar, 0, CONTROL_MSG_SET_VALUE, list.desc->id);
        AddDescMessage(list.desc, 0, CONTROL_MSG_SET_VALUE, bar->id);
    }
    AddDescMessage(list.desc, 0, CONTROL_MSG_SET_VISIBLE, static_cast<uint32_t>(visible));
    AddDescMessage(list.desc, 0, CONTROL_MSG_SET_DOWN_STEP, 0, FloatBits(LINE_STEP));
    if (auto *origin = static_cast<S_vector4 *>(_aligned_malloc(sizeof(S_vector4), 16))) {
        std::memset(origin, 0, sizeof *origin);
        AddDescMessage(list.desc, 0, CONTROL_MSG_SET_ORIGIN, 0, reinterpret_cast<uintptr_t>(origin));
    }
    // Shown and hidden with its page.
    AddDescMessage(list.desc, 0, CONTROL_MSG_HIDE, 0);
    AddDescMessage(page, list.desc->id, CONTROL_NOTIFY_SHOWN | CONTROL_MSG_SHOW, 0);
    AddDescMessage(page, list.desc->id, CONTROL_NOTIFY_HIDDEN | CONTROL_MSG_HIDE, 0);
    return true;
}

C_str C_OptionsHandler::AddLine(S_PortList &list, I3D_frame *source, I3D_frame *sourceParent, bool alignRight)
{
    // Built at the list's top, then under a dummy where it is (the list places the copy at the dummy, a step down per
    // line).
    const S_vector none(0.0f, 0.0f, 0.0f);
    const C_fstr name("%s_line%d", list.prefix, list.lines);
    I3D_frame *copy = CopyFrame(name.c_str(), source, sourceParent, list.frame, none);
    if (!copy)
        return C_str();
    Align(copy, PlacingPart(copy), list.top, alignRight ? &list.right : nullptr);
    I3D_frame *place = m_menu->AddFrame(C_fstr("%s_place%d", list.prefix, list.lines), FRAME_DUMMY, list.frame, none);
    if (!place)
        return C_str();
    MoveWorld(place, copy->GetWorldPos() - place->GetWorldPos());
    copy->LinkTo(place, I3DLINK_KEEP_WORLD);
    copy->Update();
    ++list.lines;
    return name;
}

bool C_OptionsHandler::AddKeyRow(S_PortList &list, const settings_keys::S_SettingKey &key, const S_PortTemplates &t,
                                 S_PortRow row, const C_str &title)
{
    row.key = &key;
    row.list = list.desc->id;
    if (key.kind == settings_keys::KIND_NUMBER) {
        // Two lines: the box with the label as its title, the slider.
        const C_str boxName = AddLine(list, t.box, t.model, true);
        const C_str sliderName = AddLine(list, t.slider, t.slider->GetParent(), false);
        if (boxName.IsEmpty() || sliderName.IsEmpty())
            return false;
        row.box = AddBoxRow(list.desc, boxName.c_str(), key, title.IsEmpty() ? RowText(key) : title);
        row.control = AddSliderRow(list.desc, sliderName.c_str(), key);
    } else if (key.kind == settings_keys::KIND_CHOICE) {
        const C_str name = AddLine(list, t.spin, t.spin->GetParent(), false);
        if (name.IsEmpty())
            return false;
        S_ControlDesc *spin = list.desc->AddChild(CONTROL_SPIN, name.c_str());
        for (const std::string &choice : Choices(key))
            AddDescMessage(spin, 0, CONTROL_MSG_ADD_ITEM, 0, ChoiceText(key, choice));
        AddCallback(spin, this, &C_OptionsHandler::OnPortRow);
        row.control = spin->id;
    } else if (key.kind == settings_keys::KIND_BOOL) {
        const C_str name = AddLine(list, t.check, t.check->GetParent(), false);
        if (name.IsEmpty())
            return false;
        row.control = AddCheckRow(list.desc, name.c_str(), key);
    } else {
        return false;
    }
    m_rows.push_back(row);
    return true;
}

bool C_OptionsHandler::AddChoiceRow(S_PortList &list, const settings_keys::S_SettingKey &label,
                                    std::vector<S_PortChoice> choices, const S_PortTemplates &t)
{
    if (choices.empty())
        return false;
    const C_str name = AddLine(list, t.spin, t.spin->GetParent(), false);
    if (name.IsEmpty())
        return false;
    S_ControlDesc *spin = list.desc->AddChild(CONTROL_SPIN, name.c_str());
    const C_str text = RowText(label);
    for (const S_PortChoice &choice : choices)
        AddDescMessage(spin, 0, CONTROL_MSG_ADD_ITEM, 0, C_fstr("%s - %s", text.c_str(), choice.text.c_str()));
    AddCallback(spin, this, &C_OptionsHandler::OnPortRow);
    S_PortRow row;
    row.key = &label;
    row.list = list.desc->id;
    row.control = spin->id;
    row.choices = std::move(choices);
    m_rows.push_back(std::move(row));
    return true;
}

bool C_OptionsHandler::BuildDisplayPage(S_ScreenDesc *desc, S_ControlDesc *buttons, I3D_frame *buttonGroup,
                                        const S_PortTemplates &t)
{
    const S_vector none(0.0f, 0.0f, 0.0f);
    I3D_frame *frames = m_menu->AddFrame(C_str("port display"), FRAME_DUMMY, t.model, none);
    if (!frames || !t.box || !CopyButton("bport display", t, buttonGroup, 1) ||
        !CopyFrame("PD_title", t.title, t.title->GetParent(), frames, none)) {
        dbgPrintf("Options: no display page (its frames not copied)");
        return false;
    }
    S_ControlDesc *page = AddPage(desc, "port display", DISPLAY_PAGE);
    AddDescMessage(page->AddChild(CONTROL_TEXT, "PD_title"), 0, CONTROL_MSG_SET_TEXT, TITLE_STYLE,
                   PortText(TEXT_DISPLAY_TITLE, "Display options:  (R) = requires restart"));
    S_PortList list;
    if (!AddList(desc, page, frames, "PD", t, list, Bound(t.title).min.y - LIST_GAP, LIST_LINES, true)) {
        dbgPrintf("Options: no display page (its list not made)");
        return false;
    }
    // The renderer, the size, the window, the widescreen choice; the picture's and the window's keys.
    AddChoiceRow(list, RENDERER_KEY, RendererChoices(), t);
    if (std::vector<S_PortChoice> monitors = MonitorChoices(); !monitors.empty())
        AddChoiceRow(list, MONITOR_KEY, std::move(monitors), t);
    AddChoiceRow(list, RESOLUTION_KEY, ResolutionChoices(), t);
    AddChoiceRow(list, WINDOW_KEY, WindowChoices(), t);
    AddChoiceRow(list, WIDESCREEN_KEY, WidescreenChoices(), t);
    if (const settings_keys::S_SettingKey *stretch = settings_keys::Find("Render", "Stretch"))
        AddKeyRow(list, *stretch, t, S_PortRow());
    if (const settings_keys::S_SettingKey *present = settings_keys::Find("Render", "PresentMode"))
        AddChoiceRow(list, *present, PresentChoices(*present), t);
    for (const char *path : DISPLAY_KEYS) {
        if (const settings_keys::S_SettingKey *key = KeyByPath(path))
            AddKeyRow(list, *key, t, S_PortRow());
    }
    // The profile's gamma, then the view's keys.
    S_PortRow gamma;
    gamma.profile = PROFILE_GAMMA;
    AddKeyRow(list, GAMMA_KEY, t, gamma);
    for (const char *name : VIEW_KEYS) {
        if (const settings_keys::S_SettingKey *key = settings_keys::Find(VIEW_SECTION, name))
            AddKeyRow(list, *key, t, S_PortRow());
    }
    AddDescMessage(list.desc, 0, CONTROL_MSG_REFRESH, 0);
    AddPageButton(buttons, "bport display", PortText(TEXT_DISPLAY_BUTTON, "DISPLAY SETUP"), DISPLAY_PAGE);
    return true;
}

bool C_OptionsHandler::BuildGraphicsPage(S_ScreenDesc *desc, S_ControlDesc *buttons, I3D_frame *buttonGroup,
                                         const S_PortTemplates &t)
{
    const S_vector none(0.0f, 0.0f, 0.0f);
    I3D_frame *frames = m_menu->AddFrame(C_str("port graphics"), FRAME_DUMMY, t.model, none);
    if (!frames || !t.box || !CopyButton("bport graphics", t, buttonGroup, 2) ||
        !CopyFrame("PG_title", t.title, t.title->GetParent(), frames, none)) {
        dbgPrintf("Options: no graphics page (its frames not copied)");
        return false;
    }
    S_ControlDesc *page = AddPage(desc, "port graphics", GRAPHICS_PAGE);
    AddDescMessage(page->AddChild(CONTROL_TEXT, "PG_title"), 0, CONTROL_MSG_SET_TEXT, TITLE_STYLE,
                   PortText(TEXT_GRAPHICS_TITLE, "Graphics options:  (R) = requires restart"));
    S_PortList list;
    if (!AddList(desc, page, frames, "PG", t, list, Bound(t.title).min.y - LIST_GAP, LIST_LINES, true)) {
        dbgPrintf("Options: no graphics page (its list not made)");
        return false;
    }
    // The profile's detail level and its switches first (the original video page's, its texts), the morphing's not
    // in a game; the high models' not shown (as the original).
    if (const C_str name = AddLine(list, t.spin, t.spin->GetParent(), false); !name.IsEmpty()) {
        S_ControlDesc *spin = list.desc->AddChild(CONTROL_SPIN, name.c_str());
        for (uint32_t i = 0; i < 4; ++i)
            AddDescMessage(spin, 0, CONTROL_MSG_ADD_ENTRY, TEXT_DETAIL_LEVELS + i);
        AddCallback(spin, this, &C_OptionsHandler::OnPortRow);
        S_PortRow portRow;
        portRow.key = &LEVEL_KEY;
        portRow.profile = PROFILE_LEVEL;
        portRow.list = list.desc->id;
        portRow.control = spin->id;
        m_rows.push_back(portRow);
    }
    for (int i = 0; i < DETAIL_HIGH_MODELS; ++i) {
        const C_str name = AddLine(list, t.check, t.check->GetParent(), false);
        if (name.IsEmpty())
            continue;
        S_ControlDesc *box = list.desc->AddChild(CONTROL_CHECK, name.c_str());
        AddDescMessage(box, 0, CONTROL_MSG_SET_TEXT_ID, CHECK_STYLE, TEXT_DETAIL_SWITCHES + static_cast<uint32_t>(i));
        AddCallback(box, this, &C_OptionsHandler::OnPortRow);
        S_PortRow portRow;
        portRow.key = &SWITCH_KEY;
        portRow.profile = PROFILE_SWITCH;
        portRow.index = i;
        portRow.list = list.desc->id;
        portRow.control = box->id;
        m_rows.push_back(portRow);
    }
    // The keys (none of another back end's: they take effect only with it, after a restart).
    for (const settings_keys::S_SettingKey &key : settings_keys::kKeys) {
        if (key.page == settings_keys::PAGE_GRAPHICS && (key.backends & m_backend) != 0)
            AddKeyRow(list, key, t, S_PortRow());
    }
    // Under a title, the advanced keys: the effects' tuning, the textures' formats (the original setup's three among
    // them), OpenGL's buffers.
    if (const C_str name = AddLine(list, t.label, t.label->GetParent(), false); !name.IsEmpty())
        AddDescMessage(list.desc->AddChild(CONTROL_TEXT, name.c_str()), 0, CONTROL_MSG_SET_TEXT, TITLE_STYLE,
                       PortText(TEXT_ADVANCED, "Advanced:"));
    for (const settings_keys::S_SettingKey &key : settings_keys::kKeys) {
        if (key.page == settings_keys::PAGE_ADVANCED && (key.backends & m_backend) != 0)
            AddKeyRow(list, key, t, S_PortRow());
    }
    AddDescMessage(list.desc, 0, CONTROL_MSG_REFRESH, 0);
    AddPageButton(buttons, "bport graphics", PortText(TEXT_GRAPHICS_BUTTON, "GRAPHICS SETUP"), GRAPHICS_PAGE);
    return true;
}

void C_OptionsHandler::StretchBar(I3D_frame *bar, float height)
{
    I3D_frame *up = bar->FindChildFrame("barrow up*", 0x10000 | FRAME_MASK_DUMMY);
    I3D_frame *down = bar->FindChildFrame("barrow down*", 0x10000 | FRAME_MASK_DUMMY);
    I3D_frame *slider = bar->FindChildFrame("slider*", 0x10000 | FRAME_MASK_DUMMY);
    I3D_frame *upFace = Part(up, "normal*"), *downFace = Part(down, "normal*"), *base = Part(slider, "sliderbase*");
    const I3D_bbox track = Bound(bar);
    const float grow = height - (track.max.y - track.min.y);
    if (grow <= 0.0f || !upFace || !downFace || !base)
        return;
    const S_vector sliderPlace = slider->GetWorldPos();
    const float upTop = Bound(upFace).max.y, downBottom = Bound(downFace).min.y;
    const I3D_bbox run = Bound(base);
    // The track stretched from its top; its parts kept their size (the slider's world scale 1: it places its knob by
    // its knob's own offset), the arrows at its ends.
    const float factor = (track.max.y - track.min.y + grow) / (track.max.y - track.min.y);
    ScaleUp(bar, factor);
    MoveWorld(bar, S_vector(0.0f, track.max.y - Bound(bar).max.y, 0.0f));
    for (I3D_frame *part : {up, down, slider})
        ScaleUp(part, 1.0f / factor);
    slider->SetPos(sliderPlace);
    slider->Update();
    MoveWorld(up, S_vector(0.0f, upTop - Bound(upFace).max.y, 0.0f));
    MoveWorld(down, S_vector(0.0f, downBottom - grow - Bound(downFace).min.y, 0.0f));
    // The knob's run: its base's world bound (the slider's limits), stretched from its top.
    ScaleUp(base, (run.max.y - run.min.y + grow) / (run.max.y - run.min.y));
    MoveWorld(base, S_vector(0.0f, run.max.y - Bound(base).max.y, 0.0f));
}

uint32_t C_OptionsHandler::AddSliderRow(S_ControlDesc *parent, const char *name, const settings_keys::S_SettingKey &key)
{
    S_ControlDesc *bar = parent->AddChild(CONTROL_SLIDER, name);
    AddDescMessage(bar, 0, CONTROL_MSG_SET_COUNT, static_cast<uint32_t>(settings_keys::Positions(key)));
    AddCallback(bar, this, &C_OptionsHandler::OnPortRow);
    return bar->id;
}

uint32_t C_OptionsHandler::AddBoxRow(S_ControlDesc *parent, const char *name, const settings_keys::S_SettingKey &key,
                                     const C_str &title)
{
    S_ControlDesc *edit = parent->AddChild(CONTROL_TITLED_EDIT, name);
    AddDescMessage(edit, 0, CONTROL_MSG_SET_TEXT, VALUE_STYLE, title);
    AddDescMessage(edit, 0, CONTROL_MSG_SET_DIGITS_ONLY, 1);
    AddDescMessage(edit, 0, CONTROL_MSG_SET_MAX_LENGTH, static_cast<uint32_t>(C_fstr("%ld", key.max).Size()));
    AddDescMessage(edit, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_0B, reinterpret_cast<uintptr_t>(this),
                   reinterpret_cast<uintptr_t>(&C_OptionsHandler::OnPortRow));
    return edit->id;
}

uint32_t C_OptionsHandler::AddCheckRow(S_ControlDesc *parent, const char *name, const settings_keys::S_SettingKey &key)
{
    S_ControlDesc *box = parent->AddChild(CONTROL_CHECK, name);
    AddDescMessage(box, 0, CONTROL_MSG_SET_TEXT, CHECK_STYLE, RowText(key));
    AddCallback(box, this, &C_OptionsHandler::OnPortRow);
    return box->id;
}

void C_OptionsHandler::AddPageButton(S_ControlDesc *buttons, const char *name, const C_str &text, uint32_t page)
{
    S_ControlDesc *button = buttons->AddChild(CONTROL_BUTTON, name);
    AddDescMessage(button, 0, CONTROL_MSG_SET_TEXT, BUTTON_STYLE, text);
    AddDescMessage(button, Id(page), CONTROL_NOTIFY_CLICK | CONTROL_MSG_SHOW, 0);
}

void C_OptionsHandler::FillPortRows()
{
    if (m_rows.empty())
        return;
    settings::Store().Reload();
    m_backend = RunningBackend();
    uint32_t list = 0;
    for (S_PortRow &row : m_rows) {
        // A list from its top.
        if (row.list && row.list != list) {
            list = row.list;
            Post(list, CONTROL_MSG_SET_POSITION, 0);
        }
        const settings_keys::S_SettingKey &key = *row.key;
        row.active = -1;
        if (!row.choices.empty()) {
            // (It notifies: the choice it already has, so nothing is written.)
            row.value = row.stored = StoredChoice(row.choices);
            Post(row.control, CONTROL_MSG_SELECT_ITEM, static_cast<uint32_t>(row.value));
            continue;
        }
        row.value = row.stored = row.profile != PROFILE_NONE ? ProfileValue(row.profile, row.index) : StoredValue(key);
        if (key.kind == settings_keys::KIND_NUMBER) {
            Post(row.control, CONTROL_MSG_SET_POSITION, static_cast<uint32_t>(settings_keys::PositionOf(key, row.value)));
            if (row.box)
                PostValues(row.box, CONTROL_MSG_SET_NUMBER, VALUE_STYLE, static_cast<uintptr_t>(row.value));
        } else if (key.kind == settings_keys::KIND_CHOICE) {
            // (It notifies: the value it already has.)
            Post(row.control, CONTROL_MSG_SELECT_ITEM, ChoiceIndex(key, row.value));
        } else {
            Post(row.control, CONTROL_MSG_SET_CHECKED_QUIET, row.value != 0);
        }
    }
    RefreshPortRows();
}

void C_OptionsHandler::OfferRestart()
{
    m_menu->ShowMessage(MESSAGE_BOX_YES_NO,
                        PortText(TEXT_RESTART_QUESTION, "Some changes take effect when the game starts again. Restart now?"),
                        OPTIONS_MSG_RESTART, 0);
}

bool C_OptionsHandler::SavePortRows()
{
    std::vector<settings::S_Section> sections;
    bool live = false, restart = false;
    const auto put = [&](const settings_keys::S_SettingKey &key, const std::string &value) {
        auto section = std::find_if(sections.begin(), sections.end(),
                                    [&](const settings::S_Section &s) { return s.name == key.section; });
        if (section == sections.end()) {
            sections.push_back({key.section, {}});
            section = sections.end() - 1;
        }
        section->values.push_back({key.name, settings::TYPE_TEXT, value});
        live |= key.apply == settings_keys::APPLY_LIVE;
        restart |= key.apply == settings_keys::APPLY_RESTART;
    };
    // An empty PresentMode follows the window mode in the engine (vsync in a window, [Display] VSync in full screen):
    // with the window mode changed, the vsync the row shows is written too, so it stays what the row says.
    const bool windowChanged = std::any_of(m_rows.begin(), m_rows.end(), [](const S_PortRow &row) {
        return row.key == &WINDOW_KEY && row.value != row.stored;
    });
    // Another display: its desktop's size, not the sizes the RESOLUTION row listed (the display before's).
    const bool monitorChanged = MonitorChanged();
    for (const S_PortRow &row : m_rows) {
        const bool followsWindow = windowChanged && !row.choices.empty() &&
                                   settings::SameName(row.key->name, "PresentMode") && !HasWord(*row.key);
        // (The profile's rows are written as they change; the profile saves them.)
        if ((row.value == row.stored && !followsWindow) || row.profile != PROFILE_NONE ||
            (monitorChanged && row.key == &RESOLUTION_KEY))
            continue;
        if (row.choices.empty()) {
            put(*row.key, C_fstr("%ld", row.value).c_str());
        } else if (row.value >= 0 && static_cast<size_t>(row.value) < row.choices.size()) {
            for (const S_PortWrite &write : row.choices[static_cast<size_t>(row.value)].writes)
                put(*write.key, write.value);
        }
    }
    if (sections.empty())
        return false;
    if (!settings::Store().SetAll(sections))
        return false;
    for (S_PortRow &row : m_rows)
        row.stored = row.value;
    if (!live)
        return restart;
    improved::Reload();
    // In a mission: the view's angles set again (the camera takes the options only when one is set: a change of
    // view, the sights).
    if (GetGame()) {
        if (C_CameraModule *camera = GetCameraModule())
            camera->ReapplyFovs();
    }
    return restart;
}

long C_OptionsHandler::RowValue(const settings_keys::S_SettingKey &key) const
{
    for (const S_PortRow &row : m_rows) {
        if (row.choices.empty()) {
            if (row.key == &key)
                return row.value;
        } else if (row.value >= 0 && static_cast<size_t>(row.value) < row.choices.size()) {
            for (const S_PortWrite &write : row.choices[static_cast<size_t>(row.value)].writes) {
                if (write.key == &key)
                    return std::atol(write.value.c_str());
            }
        }
    }
    return StoredValue(key);
}

bool C_OptionsHandler::MonitorChanged() const
{
    return std::any_of(m_rows.begin(), m_rows.end(),
                       [](const S_PortRow &row) { return row.key == &MONITOR_KEY && row.value != row.stored; });
}

void C_OptionsHandler::RefreshPortRows()
{
    const auto valueOf = [&](const settings_keys::S_SettingKey *key) { return RowValue(*key); };
    const settings_keys::S_SettingKey *fov = settings_keys::Find(VIEW_SECTION, "FieldOfView");
    const settings_keys::S_SettingKey *bars = settings_keys::Find("Render", "Pillarbox");
    // (Only full screen has a gamma ramp.)
    const bool fullScreen = (GetIGraph()->GetInfo()->flags & IGRAPH_FULLSCREEN) != 0;
    const long level = valueOf(&LEVEL_KEY);
    const bool monitorChanged = MonitorChanged();
    std::vector<uint32_t> lists;
    for (S_PortRow &row : m_rows) {
        const settings_keys::S_SettingKey &key = *row.key;
        // Inactive: a back end's option on another, an option whose parent is off, the sights' angles at 80 degrees,
        // the stretch with the picture drawn at 4:3 (the engine keeps its shape); the gamma in a window, a detail switch but at the custom level (the morphing's in a game).
        bool active = (key.backends & m_backend) != 0;
        if (const settings_keys::S_SettingKey *parent = KeyByPath(key.parent))
            active = active && valueOf(parent) != 0;
        if (fov && std::strcmp(key.name, "OriginalSightsFov") == 0)
            active = active && valueOf(fov) != ORIGINAL_FOV;
        if (bars && std::strcmp(key.section, "Render") == 0 && std::strcmp(key.name, "Stretch") == 0)
            active = active && valueOf(bars) == 0;
        if (&key == &RESOLUTION_KEY)
            active = active && !monitorChanged;
        if (row.profile == PROFILE_GAMMA)
            active = fullScreen;
        else if (row.profile == PROFILE_SWITCH)
            active = level == DETAIL_CUSTOM && !(row.index == DETAIL_MORPHING && GetGame());
        if (row.active == static_cast<int>(active))
            continue;
        row.active = active;
        const uint32_t message = active ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE;
        Post(row.control, message);
        if (row.box)
            Post(row.box, message);
        if (row.list && std::find(lists.begin(), lists.end(), row.list) == lists.end())
            lists.push_back(row.list);
    }
    // (A list's lines scrolled out stay hidden.)
    for (uint32_t list : lists)
        Post(list, CONTROL_MSG_REFRESH);
}

bool C_OptionsHandler::OnPortRow(void *handler, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    auto *self = static_cast<C_OptionsHandler *>(handler);
    if (!control)
        return false;
    const uint32_t id = control->GetId();
    for (S_PortRow &row : self->m_rows) {
        const settings_keys::S_SettingKey &key = *row.key;
        const long previous = row.value;
        if (id == row.control && !row.choices.empty()) {
            S_ControlMessage ask;
            ask.id = CONTROL_MSG_GET_SELECTED;
            control->HandleMessage(&ask);
            if (ask.value < row.choices.size())
                row.value = static_cast<long>(ask.value);
        } else if (id == row.control && key.kind == settings_keys::KIND_NUMBER) {
            S_ControlMessage ask;
            ask.id = CONTROL_MSG_GET_POSITION;
            control->HandleMessage(&ask);
            row.value = settings_keys::ValueAt(key, static_cast<long>(ask.value));
            if (row.box)
                PostValues(row.box, CONTROL_MSG_SET_NUMBER, VALUE_STYLE, static_cast<uintptr_t>(row.value));
        } else if (id == row.control && key.kind == settings_keys::KIND_CHOICE) {
            S_ControlMessage ask;
            ask.id = CONTROL_MSG_GET_SELECTED;
            control->HandleMessage(&ask);
            const std::vector<std::string> choices = Choices(key);
            if (ask.value < choices.size())
                row.value = std::atol(choices[ask.value].c_str());
        } else if (id == row.control) {
            S_ControlMessage ask;
            ask.id = CONTROL_MSG_GET_CHECKED;
            control->HandleMessage(&ask);
            row.value = ask.value != 0 ? 1 : 0;
        } else if (row.box && (id & ~CHILD_PART_MASK) == row.box && notification == CONTROL_NOTIFY_0B) {
            // A number typed, kept to the range; none: the value it had.
            S_ControlMessage ask;
            ask.id = CONTROL_MSG_GET_TEXT;
            control->HandleMessage(&ask);
            long typed = 0;
            if (setup_settings::ParseNumber(std::string(ask.text.c_str()), typed))
                row.value = settings_keys::Clamped(key, typed);
            PostValues(row.box, CONTROL_MSG_SET_NUMBER, VALUE_STYLE, static_cast<uintptr_t>(row.value));
            Post(row.control, CONTROL_MSG_SET_POSITION, static_cast<uint32_t>(settings_keys::PositionOf(key, row.value)));
        } else {
            continue;
        }
        if (row.profile != PROFILE_NONE)
            self->ApplyProfileRow(row, previous);
        self->RefreshPortRows();
        return true;
    }
    return false;
}

void C_OptionsHandler::ApplyProfileRow(S_PortRow &row, long previous)
{
    C_PlayerProfile *player = g_gameProfile.m_player;
    C_PlayerOptions *options = g_gameProfile.GetDetailSettings();
    if (!player || !options)
        return;
    row.stored = row.value;
    if (row.profile == PROFILE_GAMMA) {
        options->gamma = static_cast<float>(row.value);
        player->ApplyGamma();
    } else if (row.profile == PROFILE_LEVEL) {
        if (row.value < 0 || row.value > DETAIL_CUSTOM)
            return;
        options->level = static_cast<int>(row.value);
        // The switches the level's.
        for (S_PortRow &other : m_rows) {
            if (other.profile == PROFILE_SWITCH) {
                other.value = other.stored = options->IsEnabled(other.index) ? 1 : 0;
                Post(other.control, CONTROL_MSG_SET_CHECKED_QUIET, static_cast<uint32_t>(other.value));
            }
        }
        if (row.value != previous)
            player->ApplyHardwareOption();
    } else if (row.profile == PROFILE_SWITCH) {
        options->SetSwitch(row.index, row.value != 0);
    }
}

#endif
