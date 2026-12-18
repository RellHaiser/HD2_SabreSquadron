// The main menu (original 0x00611200 .. 0x0063c740; part 9h). Part 9h-iii: the class, starting, stopping, the
// update, the messages, the building of the screens (0x006264c0 .. 0x00627690, 0x00636400, 0x0062f740,
// 0x00622af0, 0x006c1970 .. 0x006c1a90).
#include "common/crt.h"
#include "game/main_menu.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "common/os_files.h"
#include "game/campaign.h"
#include "game/control.h"
#include "game/controls.h"
#include "game/cursor.h"
#include "game/game_app.h"
#include "game/game_texts.h"
#include "game/mp_game_setup.h"
#include "game/options_handler.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/screen.h"
#include "game/session_menu.h"
#include "game/text_style.h"
#include "ls3d/i3d.h"
#include "common/ms_rand.h"

int g_gameInfoStyles[GAME_INFO_STYLES] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
S_ServerStatus *g_gameInfoStatus;

namespace {

constexpr int SCREEN_INDEX_SHIFT = 26;
constexpr uint32_t SCREEN_INDEX_MASK = 0x3F;
constexpr uint32_t SCREEN_KIND_MASK = 0xFC000000;

// The main screen's date (its style).
constexpr uint32_t DATE_TEXT = 0x4300000;
constexpr uint32_t DATE_STYLE = 0xC;
// The quit question's own ids for dropping the kept quit and closing it (its buttons' ids).
constexpr uint32_t QUIT_DROP = MENU_MSG_DEFERRED | 0x4000000 | 0x1000 | MENU_DEFERRED_DROP;
constexpr uint32_t QUIT_CLOSE = 0x4000000 | 0x1000 | MENU_MSG_CLOSE_POPUP;
// Where the quit question's model sits.
const S_vector QUIT_MODEL_POS(0.5f, -0.375f, -0.5f);

void Post(uint32_t id, uint32_t value)
{
    S_ControlMessage message;
    message.id = id;
    message.value = value;
    PostControlMessage(message);
}

// The date on the main screen (the original formats the date, as C_fstr's format).
void PostDate(const char *date)
{
    S_ControlMessage message;
    message.target = DATE_TEXT;
    message.id = CONTROL_MSG_SET_TEXT;
    message.value = DATE_STYLE;
    message.text = C_str(date ? date : "");
    PostControlMessage(message);
}

} // namespace

bool C_MainMenu::OnStart(void *)
{
    // (Dropped: the copy protection's check value written first.)
    InitializeCriticalSection(&m_foundLock);
    DrainFoundServers();
    m_mpSettings = new C_MpMenuSettings();
    m_options = new C_OptionsHandler(this);
    const char *date = nullptr;
    GetDateString(&date, false);
    PostDate(date);
    return true;
}

void C_MainMenu::OnStop()
{
    DrainFoundServers();
    delete m_mpSettings;
    m_mpSettings = nullptr;
    delete m_options;
    m_options = nullptr;
    // (0x0062f740.)
    for (int &style : g_gameInfoStyles) {
        ReleaseTextStyle(style);
        style = -1;
    }
    DeleteCriticalSection(&m_foundLock);
}

void C_MainMenu::OnUpdate(int)
{
    const char *date = nullptr;
    if (GetDateString(&date, false))
        PostDate(date);
}

void C_MainMenu::DrainFoundServers()
{
    EnterCriticalSection(&m_foundLock);
    while (!m_foundServers.empty()) {
        S_ServerEntry *server = m_foundServers.back();
        if (!m_mpSettings->IsInFirstList(server) && !m_mpSettings->IsInSecondList(server))
            delete server;
        m_foundServers.pop_back();
    }
    LeaveCriticalSection(&m_foundLock);
}

void C_MainMenu::OnMessage(S_ControlMessage *message)
{
    if (OnProfileMessage(message) || OnNetworkMessage(message) || OnMissionsMessage(message) ||
        m_options->HandleMessage(message) || OnConnectMessage(message))
        return;

    switch (message->id & CONTROL_MSG_MASK) {
    case MENU_MSG_ESCAPE: {
        const uint32_t top = g_menuScreens.empty() ? 0 : g_menuScreens.back()->GetId() >> SCREEN_INDEX_SHIFT &
                                                         SCREEN_INDEX_MASK;
        if (top == MAIN_SCREEN_PROFILE) {
            SelectProfile(this, nullptr, nullptr, 0, 0);
            Post(MENU_MSG_BACK, 0);
        } else if (top == MAIN_SCREEN_ADD_SERVER || top == MAIN_SCREEN_PASSWORD) {
            Post(MENU_MSG_DEFERRED | MENU_DEFERRED_DROP, 1);
            Post(MENU_MSG_CLOSE_POPUP, 0);
        } else if (top == MAIN_SCREEN_QUIT) {
            Post(QUIT_DROP, 1);
            Post(QUIT_CLOSE, 0);
        } else {
            Post(MENU_MSG_BACK, 0);
        }
        return;
    }
    case MAIN_MSG_PLAY_MOVIE:
        m_state = GAME_STATE_PLAY_AVI;
        return;
    case MAIN_MSG_LOAD_GAME:
        if (m_saveName.IsEmpty()) {
            GetGameApp()->m_pendingCommand = APP_COMMAND_LOAD_FROM_MENU;
            return;
        }
    {
        C_str path = g_gameProfile.GetProfileDirectory();
        path += m_saveName;
        GetGameApp()->RequestLoad(path);
        return;
    }
    default:
        return;
    }
}

bool C_MainMenu::SelectProfile(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (self->m_profileName.IsEmpty()) {
        g_gameProfile.SelectPlayer(nullptr);
        return true;
    }
    g_gameProfile.SelectPlayer(self->m_profileName.c_str());
    self->m_options->RequestFill();
    g_gameProfile.ResetGame();
    return true;
}

bool C_MainMenu::BuildScreens()
{
    S_MenuDesc *menu = Describe();
    for (S_ScreenDesc *desc : menu->screens) {
        I3D_frame *model = LoadModel(desc->name.c_str(), desc->file.c_str());
        if (!model)
            continue;
        switch ((desc->id & SCREEN_KIND_MASK) >> SCREEN_INDEX_SHIFT) {
        case MAIN_SCREEN_PROFILE: DescribeProfileScreen(desc, model); break;
        case MAIN_SCREEN_QUIT: model->SetPos(QUIT_MODEL_POS); break;
        case MAIN_SCREEN_MISSIONS: DescribeMissionsScreen(desc, model); break;
        case MAIN_SCREEN_OPTIONS: m_options->BuildScreen(desc, model); break;
        case MAIN_SCREEN_CINEMATICS: DescribeCinematicsScreen(desc, model); break;
        case MAIN_SCREEN_BROWSER: DescribeBrowserScreen(desc, model); break;
        case MAIN_SCREEN_CREATE_SERVER: DescribeCreateServerScreen(desc, model); break;
        case MAIN_SCREEN_PASSWORD: DescribePasswordScreen(desc, model); break;
        case MAIN_SCREEN_FILTERS: DescribeFiltersScreen(desc, model); break;
        case MAIN_SCREEN_GAME_INFO: DescribeGameInfoScreen(desc, model); break;
        case MAIN_SCREEN_CONNECT: DescribeConnectScreen(desc, model); break;
        case MAIN_SCREEN_ADD_SERVER: DescribeAddServerScreen(desc, model); break;
        default: break;
        }
        auto *screen = new C_Screen(m_scene, model);
        // (Quirk kept: a screen not built is leaked.)
        if (screen->Build(desc)) {
            screen->HandleMessages(desc->messages);
            m_screens.push_back(screen);
        }
    }
    delete menu;
    S_ControlMessage open;
    open.id = MENU_MSG_OPEN_SCREEN;
    open.value = MAIN_SCREEN_MAIN;
    HandleMessage(&open);
    return true;
}

// ---- the screens' descriptions (part 9h-iv) ---------------------------------------------------------------

namespace {

constexpr int CONTROL_FRAME_SWITCH = 0xC, CONTROL_SCROLLED_TEXT = 0xF, CONTROL_TEXT = 0x13, CONTROL_BUTTON = 0x14,
              CONTROL_EDIT = 0x1B;
// The texts' styles.
constexpr uint32_t STYLE_TITLE = 10, STYLE_LABEL = 0xB, STYLE_VALUE = 0xC, STYLE_BUTTON = 0xD, STYLE_VERSION = 0x28;
constexpr uint32_t TEXT_VERSION = 0x7D6, TEXT_EMPTY = 0x7D2;
// What the menu's buttons post: a menu message with the bits 0x04001000 (the main screen's; the quit
// question's own drop and post).
constexpr uint32_t FROM_SCREEN = 0x4001000;
constexpr uint32_t MAIN_MSG_LAN_GAME = 0x2000099, MAIN_MSG_INTERNET_GAME = 0x200009A, MAIN_MSG_OPEN_OPTIONS = 0x2000071;
// The profile's name: the characters a file name may not hold, its longest (but in Japanese).
const char *const FORBIDDEN_NAME_CHARS = "./\\*?|<>:\"";
constexpr uint32_t NAME_MAX_LENGTH = 0x11;
// The single-player screen's side switch's frames (in the original's order).
const char *const SIDE_FRAMES[] = {"ss1", "ss2", "ss3", "ss4", "ss5", "ss6", "ss8", "ss7"};

S_ControlDesc *AddText(S_ScreenDesc *desc, const char *name, uint32_t style, uint32_t text)
{
    S_ControlDesc *control = desc->AddControl(CONTROL_TEXT, name);
    AddDescMessage(control, 0, CONTROL_MSG_SET_TEXT_ID, style, text);
    return control;
}

S_ControlDesc *AddButton(S_ScreenDesc *desc, const char *name, uint32_t text)
{
    S_ControlDesc *control = desc->AddControl(CONTROL_BUTTON, name);
    AddDescMessage(control, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, text);
    return control;
}

// A button posting a menu message (value).
void AddMenuButton(S_ScreenDesc *desc, const char *name, uint32_t text, uint32_t message, uint32_t value)
{
    AddDescMessage(AddButton(desc, name, text), 0, FROM_SCREEN | message, value);
}

uintptr_t Callback(ControlCallback function) { return reinterpret_cast<uintptr_t>(function); }

} // namespace

S_MenuDesc *C_MainMenu::Describe()
{
    const auto self = reinterpret_cast<uintptr_t>(this);
    auto *menu = new S_MenuDesc();

    // The main screen.
    S_ScreenDesc *desc = menu->AddScreen("MAIN MENU", "main_menu");
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, self, Callback(&OnMainShown));
    AddText(desc, "text_screen", STYLE_TITLE, 0x835);
    AddText(desc, "text_date00", STYLE_LABEL, 0x836);
    AddText(desc, "text_date01", STYLE_VALUE, TEXT_EMPTY);
    AddText(desc, "text_profile00", STYLE_LABEL, 0x837);
    AddText(desc, "text_profile01", STYLE_VALUE, TEXT_EMPTY);
    AddText(desc, "text_last save00", STYLE_LABEL, 0x838);
    AddText(desc, "text_last save01", STYLE_VALUE, TEXT_EMPTY);
    AddMenuButton(desc, "bresume game", 0x839, MAIN_MSG_LOAD_GAME, 0);
    AddMenuButton(desc, "bchange profile", 0x83A, MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_PROFILE);
    AddMenuButton(desc, "bsingleplayer", 0x83B, MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_SINGLEPLAYER);
    AddMenuButton(desc, "bmultiplayerlan", 0x843, MAIN_MSG_LAN_GAME, 0);
    AddMenuButton(desc, "bmultiplayernet", 0x844, MAIN_MSG_INTERNET_GAME, 0);
    AddMenuButton(desc, "bcinematics", 0x83D, MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_CINEMATICS);
    AddMenuButton(desc, "boptions", 0x83E, MAIN_MSG_OPEN_OPTIONS, 0);
    AddMenuButton(desc, "bcredits", 0x83F, MAIN_MSG_PLAY_MOVIE, 0);
    AddMenuButton(desc, "bexit", 0x840, MENU_MSG_BACK, MAIN_SCREEN_MAIN << SCREEN_INDEX_SHIFT);
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);

    // The profile screen.
    desc = menu->AddScreen("CHANGE PROFIL", "change_profile");
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, self, Callback(&OnProfileShown));
    S_ControlDesc *control = desc->AddControl(CONTROL_EDIT, "bcurrent profile");
    AddDescMessage(control, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_EMPTY);
    AddDescMessage(control, 0, CONTROL_MSG_SET_FORBIDDEN, 0, reinterpret_cast<uintptr_t>(FORBIDDEN_NAME_CHARS));
    if (!g_gameProfile.IsLanguage("japan"))
        AddDescMessage(control, 0, CONTROL_MSG_SET_MAX_LENGTH, NAME_MAX_LENGTH);
    AddDescMessage(control, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_RETURN, self, Callback(&OnProfileButton));
    AddDescMessage(control, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_ESCAPE, self, Callback(&OnProfileButton));
    control = desc->AddControl(CONTROL_SCROLLED_TEXT, "LB_Profile*");
    AddDescMessage(control, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self, Callback(&OnProfileList));
    AddDescMessage(control, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_13, self, Callback(&OnProfileList));
    const struct {
        const char *name;
        uint32_t text;
    } difficulties[] = {{"beasy-*", 0x86D}, {"bnormal-*", 0x86E}, {"bhard-*", 0x86F}, {"bvery hard-*", 0x870}};
    for (const auto &difficulty : difficulties)
        AddDescMessage(AddButton(desc, difficulty.name, difficulty.text), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK,
                       self, Callback(&OnDifficulty));
    AddDescMessage(AddButton(desc, "bcreate profile", 0x868), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnProfileButton));
    AddDescMessage(AddButton(desc, "brename profile", 0x86A), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnProfileButton));
    AddDescMessage(AddButton(desc, "Bdelete profile", 0x86B), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnProfileButton));
    AddMenuButton(desc, "bback", 0x86C, MENU_MSG_BACK, 0);
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);
    AddText(desc, "text_current profile and save", STYLE_LABEL, 0x88F);
    desc->AddControl(CONTROL_TEXT, "text_date and time");
    AddText(desc, "text_list of profiles", STYLE_LABEL, 0x890);
    desc->AddControl(CONTROL_TEXT, "text01");
    AddText(desc, "text_screen", STYLE_TITLE, 0x867);
    AddText(desc, "text_difficulty", STYLE_LABEL, 0x891);

    // The single-player screen.
    desc = menu->AddScreen("SINGLEPLAYER", "singleplayer");
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, self, Callback(&OnSingleplayerShown));
    AddText(desc, "text_screen", STYLE_TITLE, 0x899);
    control = desc->AddControl(CONTROL_FRAME_SWITCH, "single side");
    for (const char *frame : SIDE_FRAMES)
        AddDescMessage(control, 0, CONTROL_MSG_ADD_FRAME, 0, reinterpret_cast<uintptr_t>(frame));
    desc->AddControl(CONTROL_TEXT, "text00");
    const struct {
        const char *name;
        uint32_t text;
    } modes[] = {{"bcampaign", 0x89A}, {"blone wolf", 0x89B}, {"carnage", 0x89C}, {"bsingle mission", 0x89D},
                 {"bsingle mission- carnage", 0x89E}, {"bcampaign01", 0x89A}, {"blone wolf01", 0x89B},
                 {"carnage01", 0x89C}, {"bback", 0x8A0}};
    for (const auto &mode : modes) {
        control = AddButton(desc, mode.name, mode.text);
        AddDescMessage(control, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_ENTER, self, Callback(&OnSingleplayerButton));
        AddDescMessage(control, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self, Callback(&OnSingleplayerButton));
    }
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);
    AddText(desc, "text_HD2original", STYLE_BUTTON, 0x4FB0);
    AddText(desc, "text_HD2datadisk", STYLE_BUTTON, 0x4FB1);

    // The quit question.
    desc = menu->AddScreen("CONFIRM", "confirm");
    AddText(desc, "text", STYLE_VALUE, 0x7D4);
    control = AddButton(desc, "byes*", 0x7D1);
    AddDescMessage(control, 0, MENU_MSG_DEFERRED | FROM_SCREEN | MENU_DEFERRED_POST, 0);
    AddDescMessage(control, 0, FROM_SCREEN | MENU_MSG_CLOSE_POPUP, 0);
    control = AddButton(desc, "bno*", 0x7D0);
    AddDescMessage(control, 0, MENU_MSG_DEFERRED | FROM_SCREEN | MENU_DEFERRED_DROP, 1);
    AddDescMessage(control, 0, FROM_SCREEN | MENU_MSG_CLOSE_POPUP, 0);
    AddDescMessage(desc->AddControl(CONTROL_BUTTON, "bok"), 0, CONTROL_MSG_HIDE, 0);

    // The others (described by their kinds' functions).
    menu->AddScreen("SINGLE MISSION 2", "single mission 2");
    menu->AddScreen("OPTIONS", "options");
    menu->AddScreen("SINGLE MISSION 2", "single mission 2");
    menu->AddScreen("multiplayer menu", "multiplayer menu");
    menu->AddScreen("create server", "create server");
    menu->AddScreen("PASSWORD", "password");
    menu->AddScreen("Server Filters", "server filters");
    menu->AddScreen("Game info", "gameinfo");
    menu->AddScreen("MP Connect console", "confirm");
    menu->AddScreen("ADD SERVER", "password");
    return menu;
}

// ---- the main screen shown (part 9h-iv) -------------------------------------------------------------------

namespace {

// The main screen's controls (screen 1: the control's index in bits 20-25).
constexpr uint32_t MAIN_PROFILE_TEXT = 0x4500000, MAIN_SAVE_TEXT = 0x4700000, MAIN_RESUME = 0x4800000,
                   MAIN_CHANGE_PROFILE = 0x4900000, MAIN_FIRST_MODE = 0x4A00000, MAIN_LAST_MODE = 0x4F00000;
constexpr uint32_t MAIN_CONTROL_STEP = 0x100000;
constexpr uint32_t TEXT_NO_PROFILE = 0x7E4, TEXT_NO_SAVE = 0x7E5, TEXT_CREATE_PROFILE = 0x845,
                   TEXT_CHANGE_PROFILE = 0x83A;
constexpr uint32_t STYLE_SAVE_LINE = 7;

void PostTo(uint32_t target, uint32_t id, uint32_t value, uintptr_t value2 = 0)
{
    S_ControlMessage message;
    message.target = target;
    message.id = id;
    message.value = value;
    message.value2 = value2;
    PostControlMessage(message);
}

void PostText(uint32_t target, uint32_t id, uint32_t style, const C_str &text)
{
    S_ControlMessage message;
    message.target = target;
    message.id = id;
    message.value = style;
    message.text = text;
    PostControlMessage(message);
}

} // namespace

bool C_MainMenu::OnMainShown(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    self->m_saveName = C_str("");
    g_netGame.Close(true);
    C_PlayerProfile *player = g_gameProfile.GetPlayerProfile();
    self->m_profileName = player->GetProfileName();
    if (self->m_profileName.IsEmpty()) {
        // No profile: "none", no save; resume off, "create a profile", the modes off.
        PostTo(MAIN_PROFILE_TEXT, CONTROL_MSG_SET_TEXT_ID, STYLE_VALUE, TEXT_NO_PROFILE);
        PostTo(MAIN_SAVE_TEXT, CONTROL_MSG_SET_TEXT_ID, STYLE_VALUE, TEXT_NO_SAVE);
        PostTo(MAIN_RESUME, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(MAIN_CHANGE_PROFILE, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_CREATE_PROFILE);
        for (uint32_t id = MAIN_FIRST_MODE; id <= MAIN_LAST_MODE; id += MAIN_CONTROL_STEP)
            PostTo(id, CONTROL_MSG_DEACTIVATE, 0);
        return true;
    }
    // (The original posts the name twice.)
    PostText(MAIN_PROFILE_TEXT, CONTROL_MSG_SET_TEXT, STYLE_VALUE, self->m_profileName);
    PostText(MAIN_PROFILE_TEXT, CONTROL_MSG_SET_TEXT, STYLE_VALUE, self->m_profileName);
    C_str mode, mission, date;
    if (player->GetLastSaveText(&mode, &mission, &date)) {
        PostTo(MAIN_SAVE_TEXT, CONTROL_MSG_CLEAR, 0);
        PostText(MAIN_SAVE_TEXT, CONTROL_MSG_ADD_TEXT, STYLE_SAVE_LINE, mode);
        PostText(MAIN_SAVE_TEXT, CONTROL_MSG_ADD_TEXT, STYLE_SAVE_LINE, mission);
        PostText(MAIN_SAVE_TEXT, CONTROL_MSG_ADD_TEXT, STYLE_SAVE_LINE, date);
        PostTo(MAIN_RESUME, CONTROL_MSG_ACTIVATE, 0);
    } else {
        PostTo(MAIN_SAVE_TEXT, CONTROL_MSG_CLEAR, 0);
        PostTo(MAIN_SAVE_TEXT, CONTROL_MSG_SET_TEXT_ID, STYLE_VALUE, TEXT_NO_SAVE);
        PostTo(MAIN_RESUME, CONTROL_MSG_DEACTIVATE, 0);
    }
    PostTo(MAIN_CHANGE_PROFILE, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_CHANGE_PROFILE);
    for (uint32_t id = MAIN_FIRST_MODE; id <= MAIN_LAST_MODE; id += MAIN_CONTROL_STEP)
        PostTo(id, CONTROL_MSG_ACTIVATE, 0);
    return true;
}

// ---- the profile screen (part 9h-v) -----------------------------------------------------------------------

namespace {

// The profile screen's controls (screen 2).
constexpr uint32_t PROFILE_NAME = 0x8100000, PROFILE_LIST = 0x8200000, PROFILE_FIRST_DIFFICULTY = 0x8300000,
                   PROFILE_LAST_DIFFICULTY = 0x8600000, PROFILE_CREATE = 0x8700000, PROFILE_RENAME = 0x8800000,
                   PROFILE_DELETE = 0x8900000, PROFILE_BACK = 0x8A00000;
constexpr uint32_t PROFILE_CONTROL_STEP = 0x100000;
// The list's selected line (its child 8) and the list's own id bits.
constexpr uint32_t PROFILE_LIST_SELECTED = 0x8200008;
constexpr uint32_t CONTROL_ID_CHILD_MASK = 0xFFFFFFF0;
// The profile screen's step while a new profile's difficulty is picked.
constexpr int STEP_PICK_DIFFICULTY = 3;
// The list's lines' style.
constexpr uint32_t STYLE_PROFILE_LINE = 0x13;
// The name's box edited (posted by the box).
constexpr uint32_t MAIN_MSG_EDIT_NAME = 0x20000C3;
// GET_TEXT's answer when no line is selected.
constexpr uint32_t NO_LINE = 0xFFFFFFFF;

// The name of the list's selected line (its answer to CONTROL_MSG_GET_TEXT).
C_str AskText(C_Control *control)
{
    S_ControlMessage ask;
    ask.id = CONTROL_MSG_GET_TEXT;
    control->HandleMessage(&ask);
    return ask.text;
}

} // namespace

bool C_MainMenu::DescribeProfileScreen(S_ScreenDesc *desc, I3D_frame *)
{
    ScanProfiles(&AddProfileLine, reinterpret_cast<intptr_t>(desc->controls[1]));
    return true;
}

void C_MainMenu::AddProfileLine(const char *name, intptr_t context)
{
    // (The original formats the name, as C_fstr's format.)
    S_ControlMessage line;
    line.id = CONTROL_MSG_ADD_TEXT;
    line.value = STYLE_PROFILE_LINE;
    line.text = C_str(name);
    reinterpret_cast<S_ControlDesc *>(context)->messages.push_back(line);
}

void C_MainMenu::PostProfileLine(const char *name, intptr_t)
{
    // (As AddProfileLine: the name formatted in the original.)
    PostText(PROFILE_LIST, CONTROL_MSG_ADD_TEXT, STYLE_PROFILE_LINE, C_str(name));
}

void C_MainMenu::RefreshProfile()
{
    if (m_profileName.IsEmpty()) {
        PostTo(PROFILE_NAME, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_EMPTY);
        for (uint32_t id = PROFILE_FIRST_DIFFICULTY; id <= PROFILE_LAST_DIFFICULTY; id += PROFILE_CONTROL_STEP)
            PostTo(id, CONTROL_MSG_WHITE_TEXT, 0);
        PostTo(PROFILE_RENAME, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(PROFILE_DELETE, CONTROL_MSG_DEACTIVATE, 0);
        return;
    }
    PostText(PROFILE_NAME, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, m_profileName);
    PostText(PROFILE_LIST, CONTROL_MSG_SELECT_TEXT, 0, m_profileName);
    const int difficulty = g_gameProfile.GetDifficulty();
    if (difficulty >= 1 && difficulty <= 4) {
        for (int i = 1; i <= 4; ++i)
            PostTo(PROFILE_FIRST_DIFFICULTY + static_cast<uint32_t>(i - 1) * PROFILE_CONTROL_STEP, CONTROL_MSG_WHITE_TEXT,
                   i == difficulty ? 1 : 0);
    }
    PostTo(PROFILE_RENAME, CONTROL_MSG_ACTIVATE, 0);
    PostTo(PROFILE_DELETE, CONTROL_MSG_ACTIVATE, 0);
}

bool C_MainMenu::OnProfileShown(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    self->RefreshProfile();
    PostTo(PROFILE_NAME, CONTROL_MSG_DEACTIVATE, 0);
    PostTo(PROFILE_LIST, CONTROL_MSG_REFRESH, 0);
    for (uint32_t id = PROFILE_FIRST_DIFFICULTY; id <= PROFILE_LAST_DIFFICULTY; id += PROFILE_CONTROL_STEP)
        PostTo(id, CONTROL_MSG_DEACTIVATE, 0);
    PostTo(PROFILE_CREATE, CONTROL_MSG_ACTIVATE, 0);
    const uint32_t picked = self->m_profileName.IsEmpty() ? CONTROL_MSG_DEACTIVATE : CONTROL_MSG_ACTIVATE;
    PostTo(PROFILE_RENAME, picked, 0);
    PostTo(PROFILE_DELETE, picked, 0);
    PostTo(PROFILE_BACK, CONTROL_MSG_ACTIVATE, 0);
    return true;
}

bool C_MainMenu::OnProfileList(void *menu, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!control || (control->GetId() & CONTROL_ID_CHILD_MASK) != PROFILE_LIST)
        return false;
    if (notification == CONTROL_NOTIFY_CLICK) {
        const C_str name = AskText(control);
        if (!name.IsEmpty()) {
            self->m_profileName = name;
            SelectProfile(self, nullptr, nullptr, 0, 0);
            self->RefreshProfile();
        }
    } else if (notification == CONTROL_NOTIFY_13) {
        // The current profile's line again: back.
        const C_str name = AskText(control);
        if (!name.IsEmpty() && std::strcmp(self->m_profileName.c_str(), name.c_str()) == 0)
            Post(MENU_MSG_BACK, 0);
    }
    return true;
}

bool C_MainMenu::OnDifficulty(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (self->m_step != STEP_PICK_DIFFICULTY)
        return false;
    PostTo(PROFILE_LIST, CONTROL_MSG_ACTIVATE, 0);
    for (uint32_t id = PROFILE_FIRST_DIFFICULTY; id <= PROFILE_LAST_DIFFICULTY; id += PROFILE_CONTROL_STEP)
        PostTo(id, CONTROL_MSG_DEACTIVATE, 0);
    for (uint32_t id = PROFILE_CREATE; id <= PROFILE_BACK; id += PROFILE_CONTROL_STEP)
        PostTo(id, CONTROL_MSG_ACTIVATE, 0);
    if (!control)
        return false;
    const uint32_t id = control->GetId();
    if (id < PROFILE_FIRST_DIFFICULTY || id > PROFILE_LAST_DIFFICULTY || (id - PROFILE_FIRST_DIFFICULTY) % PROFILE_CONTROL_STEP)
        return false;
    g_gameProfile.SetDifficulty(static_cast<int>((id - PROFILE_FIRST_DIFFICULTY) / PROFILE_CONTROL_STEP) + 1);
    S_ControlMessage white;
    white.id = CONTROL_MSG_WHITE_TEXT;
    white.value = 1;
    control->HandleMessage(&white);
    self->m_step = 0;
    g_gameProfile.GetPlayerProfile()->Save();
    return true;
}

bool C_MainMenu::OnProfileMessage(S_ControlMessage *message)
{
    switch (message->id & CONTROL_MSG_MASK) {
    case MENU_MSG_ESCAPE:
        // (Picking a difficulty: Escape taken.)
        return !g_menuScreens.empty() &&
               (g_menuScreens.back()->GetId() >> SCREEN_INDEX_SHIFT & SCREEN_INDEX_MASK) == MAIN_SCREEN_PROFILE &&
               m_step == STEP_PICK_DIFFICULTY;
    case CONTROL_MSG_REMOVE_SELECTED: {
        if (m_profileName.IsEmpty() || !DeleteProfile(m_profileName.c_str()))
            return true;
        S_ControlMessage remove;
        remove.target = PROFILE_LIST_SELECTED;
        remove.id = CONTROL_MSG_REMOVE_SELECTED;
        HandleMessage(&remove);
        S_ControlMessage ask;
        ask.target = PROFILE_LIST_SELECTED;
        ask.id = CONTROL_MSG_GET_TEXT;
        HandleMessage(&ask);
        m_profileName = ask.value == NO_LINE ? C_str("") : ask.text;
        SelectProfile(this, nullptr, nullptr, 0, 0);
        RefreshProfile();
        return true;
    }
    case MAIN_MSG_EDIT_NAME:
        PostTo(PROFILE_NAME, CONTROL_MSG_EDIT, 0);
        return true;
    default:
        return false;
    }
}

// ---- the profile screen's buttons (part 9h-vi) ------------------------------------------------------------

namespace {

// The profile screen's steps: a new profile's name typed, a profile's new name typed.
constexpr int STEP_NEW_NAME = 1, STEP_RENAME = 2;
// The questions: delete the profile; the name taken / not valid, creating and renaming.
constexpr uint32_t TEXT_DELETE_PROFILE = 0x7D4, TEXT_CREATE_EXISTS = 0x251C, TEXT_CREATE_FAILED = 0x251D,
                   TEXT_RENAME_EXISTS = 0x2526, TEXT_RENAME_FAILED = 0x2527;
constexpr int MESSAGE_KIND_QUESTION = 1, MESSAGE_KIND_INFO = 2;
// The name typed (the original's buffer).
constexpr int TYPED_NAME_SIZE = 100;

// The name box's text without its trailing spaces (ASCII ones).
void TypedName(C_Control *box, char (&name)[TYPED_NAME_SIZE])
{
    const C_str text = AskText(box);
    // Fix: at most 99 characters (the original copies the text whole; the box's limit is 17, none in Japanese).
    std::memset(name, 0, sizeof name);
    std::strncpy(name, text.c_str(), sizeof name - 1);
    size_t length = std::strlen(name);
    while (length > 0 && static_cast<unsigned char>(name[length - 1]) < 0x80 && std::isspace(name[length - 1]))
        name[--length] = '\0';
}

} // namespace

bool C_MainMenu::OnProfileButton(void *menu, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    // (Fix: no control: nothing; the original reads it.)
    if (!control)
        return true;
    switch (control->GetId() & CONTROL_ID_CHILD_MASK) {
    case PROFILE_DELETE:
        self->ShowMessageId(MESSAGE_KIND_QUESTION, TEXT_DELETE_PROFILE, CONTROL_MSG_REMOVE_SELECTED, 0);
        return true;
    case PROFILE_RENAME:
        // The name box edited, the rest off.
        PostTo(PROFILE_NAME, CONTROL_MSG_ACTIVATE, 0);
        PostTo(PROFILE_NAME, CONTROL_MSG_EDIT, 0);
        PostTo(PROFILE_LIST, CONTROL_MSG_DEACTIVATE, 0);
        for (uint32_t id = PROFILE_CREATE; id <= PROFILE_BACK; id += PROFILE_CONTROL_STEP)
            PostTo(id, CONTROL_MSG_DEACTIVATE, 0);
        self->m_step = STEP_RENAME;
        return true;
    case PROFILE_CREATE:
        // The name box emptied and edited, the rest off, no difficulty white.
        PostTo(PROFILE_NAME, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_EMPTY);
        PostTo(PROFILE_NAME, CONTROL_MSG_ACTIVATE, 0);
        PostTo(PROFILE_NAME, CONTROL_MSG_EDIT, 0);
        PostTo(PROFILE_LIST, CONTROL_MSG_DEACTIVATE, 0);
        for (uint32_t id = PROFILE_CREATE; id <= PROFILE_BACK; id += PROFILE_CONTROL_STEP)
            PostTo(id, CONTROL_MSG_DEACTIVATE, 0);
        for (uint32_t id = PROFILE_FIRST_DIFFICULTY; id <= PROFILE_LAST_DIFFICULTY; id += PROFILE_CONTROL_STEP)
            PostTo(id, CONTROL_MSG_WHITE_TEXT, 0);
        self->m_step = STEP_NEW_NAME;
        return true;
    case PROFILE_NAME:
        break;
    default:
        return true;
    }

    if (notification == CONTROL_NOTIFY_ESCAPE) {
        // The typing given up: the screen as it was (the step kept, as the original).
        self->RefreshProfile();
        PostTo(PROFILE_NAME, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(PROFILE_LIST, CONTROL_MSG_ACTIVATE, 0);
        PostTo(PROFILE_CREATE, CONTROL_MSG_ACTIVATE, 0);
        if (!self->m_profileName.IsEmpty()) {
            PostTo(PROFILE_RENAME, CONTROL_MSG_ACTIVATE, 0);
            PostTo(PROFILE_DELETE, CONTROL_MSG_ACTIVATE, 0);
        }
        PostTo(PROFILE_BACK, CONTROL_MSG_ACTIVATE, 0);
        return true;
    }
    if (notification != CONTROL_NOTIFY_RETURN)
        return true;

    char name[TYPED_NAME_SIZE];
    if (self->m_step == STEP_NEW_NAME) {
        TypedName(control, name);
        const int result = CreateProfile(name);
        if (result == -1) {
            self->ShowMessageId(MESSAGE_KIND_INFO, TEXT_CREATE_EXISTS, MAIN_MSG_EDIT_NAME, MAIN_MSG_EDIT_NAME);
        } else if (result == -2) {
            self->ShowMessageId(MESSAGE_KIND_INFO, TEXT_CREATE_FAILED, MAIN_MSG_EDIT_NAME, MAIN_MSG_EDIT_NAME);
        } else {
            // Made: its difficulty to pick, the list read again with it selected.
            PostTo(PROFILE_NAME, CONTROL_MSG_DEACTIVATE, 0);
            PostTo(PROFILE_LIST, CONTROL_MSG_CLEAR, 0);
            for (uint32_t id = PROFILE_FIRST_DIFFICULTY; id <= PROFILE_LAST_DIFFICULTY; id += PROFILE_CONTROL_STEP)
                PostTo(id, CONTROL_MSG_ACTIVATE, 0);
            self->m_profileName = C_str(name);
            SelectProfile(self, nullptr, nullptr, 0, 0);
            g_gameProfile.GetPlayerProfile()->Save();
            ScanProfiles(&PostProfileLine, 0);
            self->m_step = STEP_PICK_DIFFICULTY;
            PostText(PROFILE_NAME, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, self->m_profileName);
            PostText(PROFILE_LIST, CONTROL_MSG_SELECT_TEXT, 0, self->m_profileName);
        }
    }
    if (self->m_step == STEP_RENAME) {
        TypedName(control, name);
        if (name[0] == '\0') {
            // Nothing typed: the name as it was.
            self->RefreshProfile();
            PostTo(PROFILE_NAME, CONTROL_MSG_DEACTIVATE, 0);
            PostText(PROFILE_NAME, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, self->m_profileName);
            PostTo(PROFILE_LIST, CONTROL_MSG_ACTIVATE, 0);
            for (uint32_t id = PROFILE_CREATE; id <= PROFILE_BACK; id += PROFILE_CONTROL_STEP)
                PostTo(id, CONTROL_MSG_ACTIVATE, 0);
            return true;
        }
        const int result = g_gameProfile.GetPlayerProfile()->Rename(self->m_profileName.c_str(), name);
        if (result == -1) {
            self->ShowMessageId(MESSAGE_KIND_INFO, TEXT_RENAME_EXISTS, MAIN_MSG_EDIT_NAME, MAIN_MSG_EDIT_NAME);
        } else if (result == -2) {
            self->ShowMessageId(MESSAGE_KIND_INFO, TEXT_RENAME_FAILED, MAIN_MSG_EDIT_NAME, MAIN_MSG_EDIT_NAME);
        } else {
            PostTo(PROFILE_NAME, CONTROL_MSG_DEACTIVATE, 0);
            PostTo(PROFILE_LIST, CONTROL_MSG_CLEAR, 0);
            PostTo(PROFILE_LIST, CONTROL_MSG_ACTIVATE, 0);
            for (uint32_t id = PROFILE_CREATE; id <= PROFILE_BACK; id += PROFILE_CONTROL_STEP)
                PostTo(id, CONTROL_MSG_ACTIVATE, 0);
            self->m_profileName = C_str(name);
            ScanProfiles(&PostProfileLine, 0);
            g_gameProfile.m_config->SetLastProfile(self->m_profileName);
            self->RefreshProfile();
            self->m_step = 0;
        }
    }
    return true;
}

// ---- the single-player screen (part 9h-vii) ---------------------------------------------------------------

namespace {

// The single-player screen's controls (screen 3): the side switch, the description text, the mode buttons.
constexpr uint32_t SINGLE_SIDE = 0xC200000, SINGLE_TEXT = 0xC300000, SINGLE_MISSION = 0xC700000,
                   SINGLE_MISSION_CARNAGE = 0xC800000, SINGLE_BACK = 0xCC00000;
// The description's lines' styles: the heading's and the mode's.
constexpr uint32_t STYLE_MODE_HEADING = 2, STYLE_MODE_TEXT = 3;
constexpr uint32_t TEXT_MODE_HEADING = 0x8A2;
// What a mode's button starts (the menu's messages with the main screen's bits): a campaign, the single
// missions.
constexpr uint32_t MAIN_MSG_START_CAMPAIGN = 0x2000033, MAIN_MSG_SINGLE_MISSIONS = 0x2000074;

// A mode's button: its side's frame and text; what it starts (the campaign; the single missions: -1 none) and
// in which play mode.
struct S_SingleMode {
    uint32_t button;
    int frame;
    uint32_t text;
    int campaign;                                       // (-1: a single mission)
    int playMode;
};
const S_SingleMode SINGLE_MODES[] = {
    {0xC400000, 0, 0x8A3, 0, PLAY_MODE_CAMPAIGN},       // "bcampaign"
    {0xC500000, 1, 0x8A4, 0, PLAY_MODE_LONE_WOLF},      // "blone wolf"
    {0xC600000, 2, 0x8A5, 0, PLAY_MODE_CARNAGE},        // "carnage"
    {0xC700000, 3, 0x8A6, -1, 0},                       // "bsingle mission"
    {0xC800000, 4, 0x8A7, -1, PLAY_MODE_CARNAGE},       // "bsingle mission- carnage"
    {0xC900000, 5, 0x8A3, 1, PLAY_MODE_CAMPAIGN},       // "bcampaign01" (the second campaign's)
    {0xCA00000, 6, 0x8A4, 1, PLAY_MODE_LONE_WOLF},      // "blone wolf01"
    {0xCB00000, 7, 0x8A5, 1, PLAY_MODE_CARNAGE},        // "carnage01"
};

} // namespace

bool C_MainMenu::OnSingleplayerShown(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    self->m_saveName = C_str("");
    PostTo(SINGLE_MISSION, CONTROL_MSG_ACTIVATE, 0);
    PostTo(SINGLE_MISSION_CARNAGE, CONTROL_MSG_ACTIVATE, 0);
    return true;
}

bool C_MainMenu::OnSingleplayerButton(void *, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    if (!control)
        return false;
    PostTo(SINGLE_TEXT, CONTROL_MSG_CLEAR, 0);
    const uint32_t id = control->GetId() & CONTROL_ID_CHILD_MASK;
    const S_SingleMode *mode = nullptr;
    for (const S_SingleMode &known : SINGLE_MODES)
        if (known.button == id)
            mode = &known;

    if (notification == CONTROL_NOTIFY_ENTER) {
        // The cursor over a mode: its side shown, its description; over back: no side.
        if (id == SINGLE_BACK) {
            PostTo(SINGLE_SIDE, CONTROL_MSG_HIDE_FRAME, 0);
            return true;
        }
        if (!mode)
            return false;
        PostTo(SINGLE_SIDE, CONTROL_MSG_SELECT_FRAME, static_cast<uint32_t>(mode->frame));
        PostTo(SINGLE_TEXT, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_HEADING, TEXT_MODE_HEADING);
        PostTo(SINGLE_TEXT, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_HEADING, TEXT_EMPTY);
        PostTo(SINGLE_TEXT, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_TEXT, mode->text);
        return true;
    }
    if (notification != CONTROL_NOTIFY_CLICK)
        return false;

    // A click: the mode started (not a network game).
    PostTo(SINGLE_SIDE, CONTROL_MSG_HIDE_FRAME, 0);
    g_mpSettings->sessionType = SESSION_NONE;
    if (id == SINGLE_BACK) {
        Post(MENU_MSG_BACK, 0);
        return true;
    }
    if (!mode)
        return false;
    if (mode->campaign >= 0) {
        g_gameProfile.m_campaign->SetCurrentIndex(mode->campaign);
        g_gameProfile.m_playMode->singleMission = 0;
        g_gameProfile.m_playMode->mode = mode->playMode;
        Post(FROM_SCREEN | MAIN_MSG_START_CAMPAIGN, 0);
    } else {
        g_gameProfile.m_playMode->singleMission = 1;
        g_gameProfile.m_playMode->mode = mode->playMode;
        Post(FROM_SCREEN | MAIN_MSG_SINGLE_MISSIONS, 0);
    }
    return true;
}

// ---- the missions screen's description, lists and pick (part 9h-viii) -------------------------------------

namespace {

constexpr int CONTROL_PICTURE = 4, CONTROL_LABEL = 0x12, CONTROL_SCROLL_BAR = 8, CONTROL_HIDING_LIST = 0x23,
              CONTROL_LIST_ITEM = 6;
// The lists: their scroll (the hiding list's value), the lines shown, their step down; the lines' styles.
constexpr uint32_t MISSION_LIST_SCROLL = 0x14600000, MISSION_LIST_ROWS = 0x11;
constexpr float MISSION_LIST_STEP = 0.032f;
constexpr uint32_t STYLE_OPERATION = 0xD, STYLE_MISSION = 0xC;
// The missions screen's controls (by their order in its description: screen 5's).
constexpr uint32_t MISSIONS_PICTURE = 0x200000, MISSIONS_TEXT = 0x300000, MISSIONS_LOAD = 0x400000;
constexpr uint32_t MISSIONS_LOAD_LAST = 0x14B00000;
constexpr uint32_t MAIN_MSG_START_MISSION = 0x200001E;
// The description: its heading; a mission's texts from this id on have a title and lines; carnage's note.
constexpr uint32_t TEXT_MISSION_HEADING = 0x8D7, TEXT_CARNAGE_NOTE = 0x189C;
constexpr int FIRST_MISSION_TEXT = 0x1194, MISSION_EXTRA_LINES = 6;

uintptr_t FloatBits(float value)
{
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

// A mission list: a hiding list scrolled (by `scroll`), its rows, its step, the lines' origin the template's
// place. (The cinematics screen's list too.)
S_ControlDesc *AddMissionList(S_ScreenDesc *desc, const char *name, uint32_t scroll, I3D_frame *lineTemplate)
{
    S_ControlDesc *list = desc->AddControl(CONTROL_HIDING_LIST, name);
    AddDescMessage(list, 0, CONTROL_MSG_SET_VALUE, scroll);
    AddDescMessage(list, 0, CONTROL_MSG_SET_VISIBLE, MISSION_LIST_ROWS);
    AddDescMessage(list, 0, CONTROL_MSG_SET_DOWN_STEP, 0, FloatBits(MISSION_LIST_STEP));
    // (The list frees it.)
    auto *origin = static_cast<S_vector4 *>(_aligned_malloc(sizeof(S_vector4), 16));
    if (origin)
        std::memcpy(origin, &lineTemplate->GetPos(), sizeof(S_vector4));
    AddDescMessage(list, 0, CONTROL_MSG_SET_ORIGIN, 0, reinterpret_cast<uintptr_t>(origin));
    return list;
}

} // namespace

bool C_MainMenu::DescribeMissionsScreen(S_ScreenDesc *desc, I3D_frame *model)
{
    if (I3D_frame *video = model->FindChildFrame("video", FRAME_MASK_VISUAL))
        video->SetOn(false);
    if (auto *shot = static_cast<I3D_object_visual *>(model->FindChildFrame("screen_shot", FRAME_MASK_VISUAL))) {
        shot->DuplicateMesh();
        shot->GetVisualMesh()->DuplicateMaterials();
    }
    I3D_frame *operationTemplate = model->FindChildFrame("blong", FRAME_MASK_DUMMY);
    I3D_frame *missionTemplate = model->FindChildFrame("bshort", FRAME_MASK_DUMMY);
    I3D_frame *campaigns = AddFrame(C_str("GB_Campaign"), FRAME_DUMMY, model, S_vector(0.0f, 0.0f, 0.0f));
    I3D_frame *singles = AddFrame(C_str("GB_SingleMission"), FRAME_DUMMY, model, S_vector(0.0f, 0.0f, 0.0f));
    if (!campaigns || !singles)
        return false;
    // Fix: no templates: false (the original uses them unchecked).
    if (!operationTemplate || !missionTemplate)
        return false;
    operationTemplate->Update();
    operationTemplate->SetOn(false);
    missionTemplate->Update();
    missionTemplate->SetOn(false);
    campaigns->Update();
    singles->Update();

    AddText(desc, "text_screen", STYLE_TITLE, 0x8CB);
    desc->AddControl(CONTROL_PICTURE, "screen_shot");
    AddDescMessage(desc->AddControl(CONTROL_LABEL, "text00"), 0, CONTROL_MSG_SET_MARGIN, 0);
    S_ControlDesc *load = AddButton(desc, "bload mission", 0x935);
    AddDescMessage(load, 0, CONTROL_MSG_DEACTIVATE, 0);
    AddDescMessage(load, 0, FROM_SCREEN | MAIN_MSG_START_MISSION, 0);
    AddMenuButton(desc, "bexit", 0x8D0, MENU_MSG_BACK, 0);
    desc->AddControl(CONTROL_SCROLL_BAR, "scroll00");
    operationTemplate->LinkTo(campaigns, 1);
    missionTemplate->LinkTo(campaigns, 1);
    DescribeCampaignList(desc, campaigns, operationTemplate, missionTemplate);
    operationTemplate->LinkTo(singles, 1);
    DescribeSingleList(desc, singles, operationTemplate);
    AddText(desc, "text_list of profiles", STYLE_LABEL, 0x8D2);
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);
    S_ControlDesc *last = AddButton(desc, "bload lastsave", 0x839);
    AddDescMessage(last, 0, CONTROL_MSG_DEACTIVATE, 0);
    AddDescMessage(last, 0, FROM_SCREEN | MAIN_MSG_LOAD_GAME, 0);
    AddDescMessage(AddButton(desc, "bexit01", 0x8D0), 0, CONTROL_MSG_HIDE, 0);
    return true;
}

void C_MainMenu::DescribeCampaignList(S_ScreenDesc *desc, I3D_frame *group, I3D_frame *operationTemplate,
                                      I3D_frame *missionTemplate)
{
    S_ControlDesc *list = AddMissionList(desc, "GB_Campaign", MISSION_LIST_SCROLL, operationTemplate);
    const auto self = reinterpret_cast<uintptr_t>(this);
    C_Campaign *campaign = g_gameProfile.m_campaign;
    int index = 0;
    for (int c = 0; c < campaign->GetCount(); ++c) {
        const int operations = campaign->CountOperations(c);
        const int first = c == 0 ? 0 : campaign->CountMissions(0);
        for (int op = 0; op < operations; ++op) {
            const C_fstr name("Campaign%02d", op + first);
            CloneFrame(name, group, operationTemplate);
            const int operationText = campaign->GetOperationId(c, op);
            S_ControlDesc *line = list->AddChild(CONTROL_LIST_ITEM, name.c_str());
            AddDescMessage(line, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_OPERATION, static_cast<uintptr_t>(operationText));
            AddDescMessage(line, 0, CONTROL_MSG_IGNORE_INPUT, 0);
            const int missions = campaign->CountOperationMissions(c, op);
            for (int m = 0; m < missions; ++m, ++index) {
                const C_fstr missionName("Mission%02d", index);
                CloneFrame(missionName, group, missionTemplate);
                const int text = campaign->GetMissionId(c, index - first);
                S_ControlDesc *missionLine = list->AddChild(CONTROL_LIST_ITEM, missionName.c_str());
                AddDescMessage(missionLine, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_MISSION, static_cast<uintptr_t>(text));
                AddDescMessage(missionLine, 0, CONTROL_MSG_SET_INDEX, static_cast<uint32_t>(index));
                AddDescMessage(missionLine, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self, Callback(&OnMissionPick));
            }
        }
    }
    AddDescMessage(list, 0, CONTROL_MSG_REFRESH, 0);
}

void C_MainMenu::DescribeSingleList(S_ScreenDesc *desc, I3D_frame *group, I3D_frame *missionTemplate)
{
    S_ControlDesc *list = AddMissionList(desc, "GB_SingleMission", MISSION_LIST_SCROLL, missionTemplate);
    const auto self = reinterpret_cast<uintptr_t>(this);
    C_Campaign *campaign = g_gameProfile.m_campaign;
    for (int c = 0; c < campaign->GetCount(); ++c) {
        const int missions = campaign->CountMissions(c);
        const int first = c == 0 ? 0 : campaign->CountMissions(0);
        // (The first campaign's first mission is not among them.)
        for (int m = c == 0 ? 1 : 0; m < missions; ++m) {
            const int index = m + first;
            const C_fstr name("SMMission%02d", index);
            CloneFrame(name, group, missionTemplate);
            const int text = campaign->GetMissionId(c, m);
            S_ControlDesc *line = list->AddChild(CONTROL_LIST_ITEM, name.c_str());
            AddDescMessage(line, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_MISSION, static_cast<uintptr_t>(text));
            AddDescMessage(line, 0, CONTROL_MSG_SET_INDEX, static_cast<uint32_t>(index));
            AddDescMessage(line, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self, Callback(&OnMissionPick));
        }
    }
    AddDescMessage(list, 0, CONTROL_MSG_REFRESH, 0);
}

void C_MainMenu::ShowSaveSlot(int mission)
{
    m_saveName = C_str("");
    const S_PlayMode *mode = g_gameProfile.m_playMode;
    int slot = -1;
    if (mode->singleMission == 0) {
        if (mode->mode == PLAY_MODE_CAMPAIGN)
            slot = SAVE_SLOT_CAMPAIGN;
        else if (mode->mode == PLAY_MODE_LONE_WOLF)
            slot = SAVE_SLOT_LONE_WOLF;
        else if (mode->mode == PLAY_MODE_CARNAGE)
            slot = SAVE_SLOT_CARNAGE;
        else
            return;
    } else if (mode->singleMission == 1) {
        if (mode->mode == 0)
            slot = SAVE_SLOT_SINGLE_MISSION;
        else if (mode->mode == PLAY_MODE_CARNAGE)
            slot = SAVE_SLOT_SINGLE_CARNAGE;
        else
            return;
    }
    bool resumable = false;
    if (slot >= 0) {
        const C_PlayerProfile *player = g_gameProfile.GetPlayerProfile();
        m_saveName = player->GetSaveSlotFile(slot);
        const int saved = player->GetSaveSlotMission(slot);
        resumable = saved != -1 && mission == saved;
    }
    PostTo(MISSIONS_LOAD_LAST, resumable ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE, 0);
}

bool C_MainMenu::OnMissionPick(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!control)
        return false;
    // The line's index (through the campaigns), its screen.
    const int index = control->GetIndex();
    const uint32_t screen = control->GetId() >> SCREEN_INDEX_SHIFT & SCREEN_INDEX_MASK;
    C_Campaign *campaign = g_gameProfile.m_campaign;
    const int firstCount = campaign->CountMissions(0);
    const int campaignIndex = index >= firstCount ? 1 : 0;
    const int missionNumber = index >= firstCount ? index - firstCount : index;
    const C_str image = campaign->GetMissionImage(campaignIndex, missionNumber);
    self->m_operationPicked = false;
    self->m_mission = index;
#ifndef HD2_DEDICATED   // the server has only the server's side
    self->ShowSaveSlot(index);
#endif
    const uint32_t base = screen << SCREEN_INDEX_SHIFT;
    PostTo(base | MISSIONS_LOAD, CONTROL_MSG_ACTIVATE, 0);
    PostTo(base | MISSIONS_TEXT, CONTROL_MSG_CLEAR, 0);
    PostText(base | MISSIONS_PICTURE, CONTROL_MSG_LOAD_TEXTURE, 0, image);
    const int text = campaign->GetMissionText(campaignIndex, missionNumber, 1) - 1;
    if (text < FIRST_MISSION_TEXT)
        return true;
    const uint32_t description = base | MISSIONS_TEXT;
    PostTo(description, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_HEADING, TEXT_MISSION_HEADING);
    PostTo(description, CONTROL_MSG_ADD_TEXT_ID, STYLE_BUTTON, static_cast<uintptr_t>(text + 1));
    PostTo(description, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_HEADING, static_cast<uintptr_t>(text + 2));
    PostTo(description, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_HEADING, TEXT_EMPTY);
    PostTo(description, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_TEXT, static_cast<uintptr_t>(text + 3));
    PostTo(description, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_HEADING, TEXT_EMPTY);
    // The lines after it, while there are texts (six at most).
    for (int i = 0, id = text + 3; i < MISSION_EXTRA_LINES; ++i) {
        ++id;
        if (g_texts.Get(id).IsEmpty())
            break;
        PostTo(description, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_HEADING, static_cast<uintptr_t>(id));
    }
    if (g_gameProfile.m_playMode->mode == PLAY_MODE_CARNAGE)
        PostTo(description, CONTROL_MSG_ADD_TEXT_ID, STYLE_MODE_HEADING, TEXT_CARNAGE_NOTE);
    return true;
}

// ---- the missions screen's messages and lists shown (part 9h-ix) ----------------------------------------

namespace {

// The menu's own messages about the missions: a mission started, the single-mission flag / play mode set
// (value), the campaign started / the single missions opened (the single-player screen's).
constexpr uint32_t MAIN_MSG_SET_SINGLE_MISSION = 0x2000031, MAIN_MSG_SET_PLAY_MODE = 0x2000070;
// The missions screen's controls (absolute): its title, the campaigns' and the single missions' lists.
constexpr uint32_t MISSIONS_SCREEN = static_cast<uint32_t>(MAIN_SCREEN_MISSIONS) << SCREEN_INDEX_SHIFT;
constexpr uint32_t MISSIONS_TITLE = MISSIONS_SCREEN | 0x100000, CAMPAIGN_LIST = MISSIONS_SCREEN | 0x700000,
                   SINGLE_LIST = MISSIONS_SCREEN | 0x800000;
// A list's line by its place (from 1).
constexpr uint32_t LINE_INDEX_SHIFT = 12, LINE_INDEX_MASK = 0xFF;
// Every mission shown (the secret key's; else the player's progress).
constexpr int ALL_MISSIONS = 100;
// The titles: the campaign by play mode (1 .. 3), the single missions (mode 0 / carnage).
constexpr uint32_t TEXT_CAMPAIGN_TITLES[] = {0x8D3, 0x8D4, 0x8D5};
constexpr uint32_t TEXT_SINGLE_TITLE = 0x8CB, TEXT_SINGLE_CARNAGE_TITLE = 0x8D6;

uint32_t LineId(uint32_t list, int place)
{
    return (static_cast<uint32_t>(place) & LINE_INDEX_MASK) << LINE_INDEX_SHIFT | list;
}

// The missions screen made ready for a list: no save picked, the title, both lists hidden, the scroll bar on
// `list`, the picture restored, the description cleared, load and load the last save off.
void ResetMissionsScreen(uint32_t title, uint32_t list)
{
    PostTo(MISSIONS_TITLE, CONTROL_MSG_SET_TEXT_ID, STYLE_TITLE, title);
    PostTo(CAMPAIGN_LIST, CONTROL_MSG_HIDE_ALL, 0);
    PostTo(SINGLE_LIST, CONTROL_MSG_HIDE_ALL, 0);
    PostTo(MISSION_LIST_SCROLL, CONTROL_MSG_SET_VALUE, list);
    PostTo(MISSIONS_SCREEN | MISSIONS_PICTURE, CONTROL_MSG_RESTORE_TEXTURE, 0);
    PostTo(MISSIONS_SCREEN | MISSIONS_TEXT, CONTROL_MSG_CLEAR, 0);
    PostTo(MISSIONS_SCREEN | MISSIONS_LOAD, CONTROL_MSG_DEACTIVATE, 0);
    PostTo(MISSIONS_LOAD_LAST, CONTROL_MSG_DEACTIVATE, 0);
}

} // namespace

bool C_MainMenu::OnMissionsMessage(S_ControlMessage *message)
{
    switch (message->id & CONTROL_MSG_MASK) {
    case MENU_MSG_OPEN_POPUP:
        // (Taken: OnMessage leaves popups be.)
        return true;
    case MAIN_MSG_START_MISSION: {
        if (m_mission == -1)
            return true;
        g_mpSettings->sessionType = SESSION_NONE;
        g_gameProfile.ResetGame();
        C_Campaign *campaign = g_gameProfile.m_campaign;
        const int firstCount = campaign->CountMissions(0);
        // A single mission: its campaign and its number there set up.
        if (g_gameProfile.m_playMode->singleMission == 1) {
            int missionNumber = m_mission;
            if (m_mission < firstCount) {
                campaign->SetCurrentIndex(0);
            } else {
                campaign->SetCurrentIndex(1);
                missionNumber -= firstCount;
            }
            campaign->SetupSingleMission(campaign->GetCurrentIndex(), missionNumber);
            m_state = GAME_STATE_ENDED;
            return true;
        }
        // The campaign: a campaign's first mission begins it; another loads the save made before it.
        if (m_mission != 0 && m_mission != firstCount) {
            const int before = m_mission < firstCount ? m_mission - 1 : m_mission - firstCount - 1;
            GetGameApp()->LoadGame(g_gameProfile.GetSaveFileName(campaign->GetCurrentIndex(), before), false);
        }
        campaign->AdvanceToMission();
        m_state = GAME_STATE_ENDED;
        return true;
    }
    case MAIN_MSG_SET_SINGLE_MISSION:
        g_mpSettings->sessionType = SESSION_NONE;
        g_gameProfile.m_playMode->singleMission = static_cast<int>(message->value);
        return true;
    case MAIN_MSG_START_CAMPAIGN: {
        m_singleMissions = false;
        g_mpSettings->sessionType = SESSION_NONE;
        g_gameProfile.ResetGame();
        // Played before: its missions to pick from; else the roster (loaded when empty), the first mission.
        if (g_gameProfile.GetPlayerProfile()->HasProgress(g_gameProfile.m_campaign->GetCurrentIndex())) {
            ShowCampaignMissions();
            Post(MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_MISSIONS);
            return true;
        }
        C_HumanStore *store = g_gameProfile.m_humanStore;
        if (store->GetCount() == 0 && !store->Load(C_str("tables\\HumanStore.def")))
            return false;
        g_gameProfile.m_campaign->AdvanceToMission();
        Post(MENU_MSG_NEXT, 0);
        return true;
    }
    case MAIN_MSG_SET_PLAY_MODE:
        g_mpSettings->sessionType = SESSION_NONE;
        g_gameProfile.m_playMode->mode = static_cast<int>(message->value);
        return true;
    case MAIN_MSG_SINGLE_MISSIONS:
        m_singleMissions = true;
        ShowSingleMissions();
        Post(MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_MISSIONS);
        return true;
    case MENU_MSG_SECRET_KEY:
        // The single missions shown: every one of them shown / only those reached.
        if (m_singleMissions && !g_menuScreens.empty() &&
            (g_menuScreens.back()->GetId() >> SCREEN_INDEX_SHIFT & SCREEN_INDEX_MASK) == MAIN_SCREEN_MISSIONS) {
            m_progress = m_progress != ALL_MISSIONS ? ALL_MISSIONS : -1;
            ShowSingleMissions();
        }
        return true;
    default:
        return false;
    }
}

void C_MainMenu::ShowCampaignMissions()
{
    m_saveName = C_str("");
    C_Campaign *campaign = g_gameProfile.m_campaign;
    const int mode = g_gameProfile.m_playMode->mode;
    const uint32_t title = mode >= PLAY_MODE_CAMPAIGN && mode <= PLAY_MODE_CARNAGE ? TEXT_CAMPAIGN_TITLES[mode - 1] : 0;
    ResetMissionsScreen(title, CAMPAIGN_LIST);
    const int current = campaign->GetCurrentIndex();
    m_progress = g_gameProfile.GetPlayerProfile()->GetProgress(current);
    const int operations = campaign->CountOperations(current);
    // The lines before the campaign's: the first campaign's operations and missions.
    const int base = current == 0 ? 0 : campaign->CountMissions(0) + campaign->CountOperations(0);
    // Each operation's line, then its missions' up to the one after the progress.
    for (int op = 0, place = 1, shown = 0; op < operations; ++op) {
        PostTo(CAMPAIGN_LIST, CONTROL_MSG_ITEM_COUNTED, LineId(CAMPAIGN_LIST, base + place++));
        const int missions = campaign->CountOperationMissions(current, op);
        for (int m = 0; m < missions; ++m) {
            PostTo(CAMPAIGN_LIST, CONTROL_MSG_ITEM_COUNTED, LineId(CAMPAIGN_LIST, base + place++));
            if (m_progress < shown++)
                return;
        }
    }
}

void C_MainMenu::ShowSingleMissions()
{
    m_saveName = C_str("");
    const int mode = g_gameProfile.m_playMode->mode;
    const uint32_t title = mode == 0 ? TEXT_SINGLE_TITLE : mode == PLAY_MODE_CARNAGE ? TEXT_SINGLE_CARNAGE_TITLE : 0;
    ResetMissionsScreen(title, SINGLE_LIST);
    C_Campaign *campaign = g_gameProfile.m_campaign;
    for (int c = 0; c < campaign->GetCount(); ++c) {
        if (m_progress != ALL_MISSIONS)
            m_progress = g_gameProfile.GetPlayerProfile()->GetBestProgress(c);
        const int missions = campaign->CountMissions(c);
        const int first = c == 0 ? 0 : campaign->CountMissions(0);
        // (The first campaign's first mission is not among them.)
        for (int m = c == 0 ? 1 : 0; m < missions && m <= m_progress; ++m)
            PostTo(SINGLE_LIST, CONTROL_MSG_ITEM_COUNTED, LineId(SINGLE_LIST, m + first));
    }
}

bool C_MainMenu::OnOperationPick(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!control)
        return false;
    const int index = control->GetIndex();
    const uint32_t base = control->GetId() >> SCREEN_INDEX_SHIFT << SCREEN_INDEX_SHIFT;
    C_Campaign *campaign = g_gameProfile.m_campaign;
    const C_str name = campaign->GetOperationName(campaign->GetCurrentIndex(), index);
    self->m_operationPicked = true;
    self->m_mission = index;
    PostTo(base | MISSIONS_LOAD, CONTROL_MSG_ACTIVATE, 0);
    PostTo(base | MISSIONS_TEXT, CONTROL_MSG_CLEAR, 0);
    PostText(base | MISSIONS_PICTURE, CONTROL_MSG_LOAD_TEXTURE, 0, name);
    return true;
}

// ---- the cinematics screen (part 9h-ix) ---------------------------------------------------------------------

namespace {

constexpr int CONTROL_MOVIE = 0x22;
// The cinematics screen's controls (absolute; by their order in its description: screen 7's).
constexpr uint32_t CINEMATICS_SCREEN = static_cast<uint32_t>(MAIN_SCREEN_CINEMATICS) << SCREEN_INDEX_SHIFT;
constexpr uint32_t CINEMATICS_MOVIE = CINEMATICS_SCREEN | 0x300000, CINEMATICS_PLAY = CINEMATICS_SCREEN | 0x400000,
                   CINEMATICS_SCROLL = CINEMATICS_SCREEN | 0x600000, CINEMATICS_LIST = CINEMATICS_SCREEN | 0x700000;
// The title, play, the list's label; the lines' style.
constexpr uint32_t TEXT_CINEMATICS_TITLE = 0x83D, TEXT_PLAY = 0x8D8, TEXT_MOVIES_LABEL = 0x9F;
constexpr uint32_t STYLE_MOVIE = 0xC;

} // namespace

bool C_MainMenu::DescribeCinematicsScreen(S_ScreenDesc *desc, I3D_frame *model)
{
    if (I3D_frame *video = model->FindChildFrame("video", FRAME_MASK_VISUAL))
        video->SetOn(false);
    if (I3D_frame *text = model->FindChildFrame("text00", FRAME_MASK_VISUAL))
        text->SetOn(false);
    if (auto *shot = static_cast<I3D_object_visual *>(model->FindChildFrame("screen_shot", FRAME_MASK_VISUAL))) {
        shot->DuplicateMesh();
        shot->GetVisualMesh()->DuplicateMaterials();
    }
    I3D_frame *lineTemplate = model->FindChildFrame("blong", FRAME_MASK_DUMMY);
    I3D_frame *shortTemplate = model->FindChildFrame("bshort", FRAME_MASK_DUMMY);
    I3D_frame *group = AddFrame(C_str("GB_Cinematics"), FRAME_DUMMY, model, S_vector(0.0f, 0.0f, 0.0f));
    if (!group)
        return false;
    // Fix: no templates: false (the original uses them unchecked).
    if (!lineTemplate || !shortTemplate)
        return false;
    lineTemplate->Update();
    lineTemplate->SetOn(false);
    shortTemplate->Update();
    shortTemplate->SetOn(false);
    group->Update();
    lineTemplate->LinkTo(group, 1);
    const auto self = reinterpret_cast<uintptr_t>(this);
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_HIDDEN, self, Callback(&OnCinematicsHidden));
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, self, Callback(&OnCinematicsShown));

    AddText(desc, "text_screen", STYLE_TITLE, TEXT_CINEMATICS_TITLE);
    desc->AddControl(CONTROL_PICTURE, "screen_shot");
    desc->AddControl(CONTROL_MOVIE, "video");
    S_ControlDesc *play = AddButton(desc, "bexit01", TEXT_PLAY);
    AddDescMessage(play, 0, CONTROL_MSG_DEACTIVATE, 0);
    AddDescMessage(play, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self, Callback(&OnMoviePlay));
    AddMenuButton(desc, "bexit", 0x8D0, MENU_MSG_BACK, 0);
    AddDescMessage(desc->AddControl(CONTROL_SCROLL_BAR, "scroll00"), 0, CONTROL_MSG_SET_VALUE, CINEMATICS_LIST);
    // The movies' list: a line per movie (copies of the template "Anim%02d"), its text, picked: OnMoviePick.
    S_ControlDesc *list = AddMissionList(desc, "GB_Cinematics", CINEMATICS_SCROLL, lineTemplate);
    C_MovieList &movies = g_gameProfile.GetPlayerProfile()->GetMovies();
    for (int i = 0; i < movies.GetCount(); ++i) {
        const C_fstr name("Anim%02d", i);
        int text = 0;
        C_str file;
        movies.Get(i, &text, &file);
        CloneFrame(name, group, lineTemplate);
        S_ControlDesc *line = list->AddChild(CONTROL_LIST_ITEM, name.c_str());
        AddDescMessage(line, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_MOVIE, static_cast<uintptr_t>(text));
        AddDescMessage(line, 0, CONTROL_MSG_SET_INDEX, static_cast<uint32_t>(i));
        AddDescMessage(line, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self, Callback(&OnMoviePick));
    }
    AddDescMessage(list, 0, CONTROL_MSG_REFRESH, 0);
    AddText(desc, "text_list of profiles", STYLE_LABEL, TEXT_MOVIES_LABEL);
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);
    S_ControlDesc *last = desc->AddControl(CONTROL_BUTTON, "bload lastsave");
    AddDescMessage(last, 0, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, C_str("Load Last save"));
    AddDescMessage(last, 0, CONTROL_MSG_HIDE, 0);
    AddDescMessage(AddButton(desc, "bload mission", 0x8D0), 0, CONTROL_MSG_HIDE, 0);
    return true;
}

bool C_MainMenu::OnCinematicsHidden(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    PostTo(CINEMATICS_MOVIE, CONTROL_MSG_CLOSE_MOVIE, 0);
    static_cast<C_MainMenu *>(menu)->m_movie = C_str("");
    return true;
}

bool C_MainMenu::OnCinematicsShown(void *, void *, C_Control *, uint32_t, uintptr_t)
{
    PostTo(CINEMATICS_LIST, CONTROL_MSG_HIDE_ALL, 0);
    const C_MovieList &movies = g_gameProfile.GetPlayerProfile()->GetMovies();
    for (int i = 0; i < movies.GetCount(); ++i) {
        if (movies.IsSeen(i))
            PostTo(CINEMATICS_LIST, CONTROL_MSG_ITEM_COUNTED, LineId(CINEMATICS_LIST, i + 1));
    }
    return true;
}

bool C_MainMenu::OnMoviePlay(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    if (!control)
        return false;
    static_cast<C_MainMenu *>(menu)->m_state = GAME_STATE_PLAY_AVI;
    return true;
}

bool C_MainMenu::OnMoviePick(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!control)
        return false;
    int text = 0;
    g_gameProfile.GetPlayerProfile()->GetMovies().Get(control->GetIndex(), &text, &self->m_movie);
    PostTo(CINEMATICS_PLAY, CONTROL_MSG_ACTIVATE, 0);
    PostTo(CINEMATICS_MOVIE, CONTROL_MSG_CLOSE_MOVIE, 0);
    PostText(CINEMATICS_MOVIE, CONTROL_MSG_PLAY_MOVIE, 0, self->m_movie);
    return true;
}

// ---- the password screen (part 9h-x) ----------------------------------------------------------------------

namespace {

constexpr int CONTROL_EDIT_BOX = 3;
// The password screen's controls (screen 10's): the box, yes, no.
constexpr uint32_t PASSWORD_SCREEN = static_cast<uint32_t>(MAIN_SCREEN_PASSWORD) << SCREEN_INDEX_SHIFT;
constexpr uint32_t PASSWORD_INPUT = PASSWORD_SCREEN | 0x200000, PASSWORD_YES = PASSWORD_SCREEN | 0x300000,
                   PASSWORD_NO = PASSWORD_SCREEN | 0x400000;
// The step the browser sets while a server's password is asked (else: the parental lock's code).
constexpr int STEP_SERVER_PASSWORD = 7;
// The characters a password may not have.
const char *const PASSWORD_FORBIDDEN_CHARS = " \t>-\"";
// The options screen's parental lock check box.
constexpr uint32_t OPTIONS_PARENTAL_LOCK = 0x18A03000;
// The texts: the question, the box's, yes, no; the box's style.
constexpr uint32_t TEXT_PASSWORD_QUESTION = 0x7D3, TEXT_PASSWORD_BOX = 0x7D2, TEXT_YES = 0x7D1, TEXT_NO = 0x7D0;
constexpr uint32_t STYLE_PASSWORD_QUESTION = 0xC, STYLE_PASSWORD_BOX = 0xE;
// The connect screen opened over the browser; the connection's first state.
constexpr uint32_t CONNECT_POPUP = MAIN_SCREEN_CONNECT;
constexpr int CONNECT_START = 0;

// A control's text (GET_TEXT asked of it).
C_str ControlText(C_Control *control)
{
    S_ControlMessage ask;
    ask.id = CONTROL_MSG_GET_TEXT;
    control->HandleMessage(&ask);
    return ask.text;
}

} // namespace

bool C_MainMenu::DescribePasswordScreen(S_ScreenDesc *desc, I3D_frame *model)
{
    model->SetPos(QUIT_MODEL_POS);
    AddText(desc, "text", STYLE_PASSWORD_QUESTION, TEXT_PASSWORD_QUESTION);
    const auto self = reinterpret_cast<uintptr_t>(this);
    S_ControlDesc *input = desc->AddControl(CONTROL_EDIT_BOX, "binput");
    AddDescMessage(input, 0, CONTROL_MSG_SET_FORBIDDEN, 0, reinterpret_cast<uintptr_t>(PASSWORD_FORBIDDEN_CHARS));
    AddDescMessage(input, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_PASSWORD_BOX, TEXT_PASSWORD_BOX);
    AddDescMessage(input, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_RETURN, self, Callback(&OnPasswordInput));
    AddDescMessage(input, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_ESCAPE, self, Callback(&OnPasswordInput));
    AddDescMessage(AddButton(desc, "byes*", TEXT_YES), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnPasswordInput));
    AddDescMessage(AddButton(desc, "bno*", TEXT_NO), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnPasswordInput));
    AddDescMessage(desc->AddControl(CONTROL_EDIT_BOX, "binput01"), 0, CONTROL_MSG_HIDE, 0);
    AddDescMessage(desc->AddControl(CONTROL_EDIT_BOX, "binput02"), 0, CONTROL_MSG_HIDE, 0);
    return true;
}

bool C_MainMenu::OnPasswordInput(void *menu, void *argument, C_Control *control, uint32_t notification, uintptr_t value)
{
    if (static_cast<C_MainMenu *>(menu)->m_step == STEP_SERVER_PASSWORD)
        return OnServerPassword(menu, argument, control, notification, value);
    return OnParentalLockCode(menu, argument, control, notification, value);
}

bool C_MainMenu::OnServerPassword(void *menu, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!control)
        return false;
    // The password typed (none: nothing): kept, the connection started over the browser.
    const auto connect = [self](const C_str &password) {
        if (password.IsEmpty())
            return false;
        g_mpSettings->password = password;
        g_sessionPasswordSet = true;
        self->m_connectState = CONNECT_START;
        Post(MENU_MSG_CLOSE_POPUP, 0);
        Post(MENU_MSG_OPEN_POPUP, CONNECT_POPUP);
        return true;
    };
    switch (control->GetId()) {
    case PASSWORD_INPUT:
        if (notification == CONTROL_NOTIFY_RETURN) {
            connect(ControlText(control));
        } else if (notification == CONTROL_NOTIFY_ESCAPE) {
            Post(MENU_MSG_DEFERRED | MENU_DEFERRED_DROP, 1);
            Post(MENU_MSG_CLOSE_POPUP, 0);
        }
        self->m_step = 0;
        return true;
    case PASSWORD_YES: {
        // (Fix: no box: no password; the original uses it unchecked.)
        C_Control *input = self->FindControl(PASSWORD_INPUT);
        if (input && connect(ControlText(input)))
            self->m_step = 0;
        return true;
    }
    case PASSWORD_NO:
        Post(MENU_MSG_DEFERRED | MENU_DEFERRED_DROP, 1);
        Post(MENU_MSG_CLOSE_POPUP, 0);
        self->m_step = 0;
        return true;
    default:
        return false;
    }
}

bool C_MainMenu::OnParentalLockCode(void *menu, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!control)
        return false;
    C_GameConfig *config = g_gameProfile.m_config;
    // The code typed: the lock cleared with it (set: the code must match) or set; the options' check box,
    // the kept messages posted, the popup closed.
    const auto apply = [config](const C_str &code) {
        if (config->IsParentLockSet())
            config->ClearParentLock(code);
        else
            config->SetParentLock(code);
        PostTo(OPTIONS_PARENTAL_LOCK, CONTROL_MSG_SET_CHECKED_QUIET, config->IsParentLockSet());
        Post(MENU_MSG_DEFERRED | MENU_DEFERRED_POST, 0);
        Post(MENU_MSG_CLOSE_POPUP, 0);
    };
    // Cancelled: the check box as the lock is, the kept messages dropped (count: 0 by Escape, 1 by no).
    const auto cancel = [config](uint32_t count) {
        PostTo(OPTIONS_PARENTAL_LOCK, CONTROL_MSG_SET_CHECKED_QUIET, config->IsParentLockSet());
        Post(MENU_MSG_DEFERRED | MENU_DEFERRED_DROP, count);
        Post(MENU_MSG_CLOSE_POPUP, 0);
    };
    switch (control->GetId()) {
    case PASSWORD_INPUT:
        if (notification == CONTROL_NOTIFY_RETURN)
            apply(ControlText(control));
        else if (notification == CONTROL_NOTIFY_ESCAPE)
            cancel(0);
        break;
    case PASSWORD_YES: {
        // (Fix: no box: an empty code; the original uses it unchecked.)
        C_Control *input = self->FindControl(PASSWORD_INPUT);
        apply(input ? ControlText(input) : C_str(""));
        break;
    }
    case PASSWORD_NO:
        cancel(1);
        break;
    default:
        return false;
    }
    self->m_step = 0;
    return true;
}

// ---- the filters screen (part 9h-xi) ----------------------------------------------------------------------

namespace {

// The controls' kinds GetControlValue asks: check boxes, spin controls, highlight check boxes, check groups
// (their state / pick), titled edit boxes (their number), titled combo boxes (their text's value).
constexpr int CONTROL_CHECK_BOX = 9, CONTROL_TITLED_EDIT = 0xE, CONTROL_SPIN = 0x10, CONTROL_HIGHLIGHT_CHECK = 0x24,
              CONTROL_CHECK_GROUP = 0x27, CONTROL_TITLED_COMBO = 0x28;
// The filters screen's controls (screen 11's): the game type, the ping, the six check boxes.
constexpr uint32_t FILTERS_SCREEN = static_cast<uint32_t>(MAIN_SCREEN_FILTERS) << SCREEN_INDEX_SHIFT;
constexpr uint32_t FILTERS_GAME_TYPE = FILTERS_SCREEN | 0x100000, FILTERS_PING = FILTERS_SCREEN | 0x200000,
                   FILTERS_FIRST_CHECK = FILTERS_SCREEN | 0x300000;
constexpr uint32_t CONTROL_INDEX_STEP = 0x100000;
// The game types listed (-1: any .. 3).
constexpr int FIRST_GAME_TYPE = -1, GAME_TYPE_END = 4;
// The ping box's range, its style; no ping filter shown as the most.
constexpr uint32_t PING_MAX = 9999, STYLE_PING = 0xD;
// The browser's server list (cleared on accept); the browser's step then (refresh).
constexpr uint32_t BROWSER_SERVER_LIST = 0x20900000;
constexpr int STEP_REFRESH_SERVERS = 6;

// The six check boxes (in order) and their filter flags.
bool S_ServerFilter::*const FILTER_CHECKS[] = {&S_ServerFilter::hideUnreachable, &S_ServerFilter::dedicatedOnly,
                                               &S_ServerFilter::hideEmpty,       &S_ServerFilter::hideFull,
                                               &S_ServerFilter::noPassword,      &S_ServerFilter::sameVersion};
const struct {
    const char *name;
    uint32_t text;
} FILTER_CHECK_NAMES[] = {{"responding only", 0xA00}, {"dedicated only", 0xA01},   {"that are not empty", 0xA02},
                          {"that are not full", 0xA03}, {"without password", 0xA04}, {"current version", 0xA13}};

S_ControlMessage FilterMessage(uint32_t id, uint32_t value, uintptr_t value2 = 0)
{
    S_ControlMessage message;
    message.id = id;
    message.value = value;
    message.value2 = value2;
    return message;
}

} // namespace

void C_MainMenu::SendToControl(uint32_t id, const S_ControlMessage &message)
{
    if (C_Control *control = FindControl(id))
        control->HandleMessageCopy(message);
}

int C_MainMenu::GetControlValue(uint32_t id)
{
    C_Control *control = FindControl(id);
    if (!control)
        return -1;
    S_ControlMessage ask;
    switch (control->GetType()) {
    case CONTROL_CHECK_BOX:
    case CONTROL_HIGHLIGHT_CHECK:
    case CONTROL_CHECK_GROUP:
    case CONTROL_SPIN:
        ask.id = CONTROL_MSG_GET_CHECKED;
        break;
    case CONTROL_TITLED_EDIT:
        ask.id = CONTROL_MSG_GET_NUMBER;
        control->HandleMessage(&ask);
        return static_cast<int>(ask.value2);
    case CONTROL_TITLED_COMBO:
        ask.id = CONTROL_MSG_GET_TEXT;
        break;
    default:
        return -1;
    }
    control->HandleMessage(&ask);
    return static_cast<int>(ask.value);
}

bool C_MainMenu::DescribeFiltersScreen(S_ScreenDesc *desc, I3D_frame *)
{
    const auto self = reinterpret_cast<uintptr_t>(this);
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, self, Callback(&OnFiltersShown));
    S_ControlDesc *types = desc->AddControl(CONTROL_SPIN, "scan style");
    for (int type = FIRST_GAME_TYPE; type < GAME_TYPE_END; ++type)
        AddDescMessage(types, 0, CONTROL_MSG_ADD_ITEM, static_cast<uint32_t>(GetGameTypeTextId(type)));
    S_ControlDesc *ping = desc->AddControl(CONTROL_TITLED_EDIT, "bshort00");
    AddDescMessage(ping, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, 0x9FB);
    AddDescMessage(ping, 0, CONTROL_MSG_SET_RANGE, 0, PING_MAX);
    AddDescMessage(ping, 0, CONTROL_MSG_SET_DIGITS_ONLY, 1);
    for (const auto &check : FILTER_CHECK_NAMES)
        AddDescMessage(desc->AddControl(CONTROL_HIGHLIGHT_CHECK, check.name), 0, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON,
                       check.text);
    S_ControlDesc *accept = AddButton(desc, "baccept", 0x9FC);
    AddDescMessage(accept, 0, FROM_SCREEN | MENU_MSG_BACK, 0);
    AddDescMessage(accept, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self, Callback(&OnFiltersAccept));
    AddMenuButton(desc, "bback", 0x9FD, MENU_MSG_BACK, 0);
    AddText(desc, "text_screen", STYLE_TITLE, 0x9F7);
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);
    AddText(desc, "text_scan style", STYLE_LABEL, 0x9FA);
    AddText(desc, "text_show servers", STYLE_LABEL, 0x9F8);
    return true;
}

bool C_MainMenu::OnFiltersShown(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    const S_ServerFilter &filter = self->m_mpSettings->m_filter;
    self->SendToControl(FILTERS_GAME_TYPE, FilterMessage(CONTROL_MSG_SELECT_ITEM, static_cast<uint32_t>(filter.gameType + 1)));
    self->SendToControl(FILTERS_PING, FilterMessage(CONTROL_MSG_SET_NUMBER, STYLE_PING,
                                                   static_cast<uintptr_t>(filter.maxPing < 1 ? PING_MAX : filter.maxPing)));
    uint32_t id = FILTERS_FIRST_CHECK;
    for (bool S_ServerFilter::*check : FILTER_CHECKS) {
        self->SendToControl(id, FilterMessage(CONTROL_MSG_SET_CHECKED, filter.*check));
        id += CONTROL_INDEX_STEP;
    }
    return true;
}

bool C_MainMenu::OnFiltersAccept(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    S_ServerFilter &filter = self->m_mpSettings->m_filter;
    // Each value changed: kept, the filter marked changed.
    const int type = self->GetControlValue(FILTERS_GAME_TYPE);
    if (type != filter.gameType + 1) {
        filter.changed = true;
        filter.gameType = type - 1;
    }
    const int ping = self->GetControlValue(FILTERS_PING);
    if (ping != filter.maxPing) {
        filter.maxPing = ping;
        filter.changed = true;
    }
    uint32_t id = FILTERS_FIRST_CHECK;
    for (bool S_ServerFilter::*check : FILTER_CHECKS) {
        const bool on = self->GetControlValue(id) != 0;
        if (on != filter.*check) {
            filter.*check = on;
            filter.changed = true;
        }
        id += CONTROL_INDEX_STEP;
    }
    self->m_mpSettings->Save();
    // The browser's list emptied, its servers asked for again.
    S_ControlMessage clear;
    clear.target = BROWSER_SERVER_LIST;
    clear.id = CONTROL_MSG_CLEAR;
    self->HandleMessage(&clear);
    self->m_step = STEP_REFRESH_SERVERS;
    return true;
}

// ---- the game info screen (part 9h-xii) -------------------------------------------------------------------

namespace {

constexpr int CONTROL_SCROLLED_BOX = 0xF;
// The game info screen's controls (screen 12's): the players, the status text, the teams' scores.
constexpr uint32_t GAME_INFO_SCREEN = static_cast<uint32_t>(MAIN_SCREEN_GAME_INFO) << SCREEN_INDEX_SHIFT;
constexpr uint32_t GAME_INFO_PLAYERS = GAME_INFO_SCREEN | 0x100000, GAME_INFO_TEXT = GAME_INFO_SCREEN | 0x200000,
                   GAME_INFO_ALLIED = GAME_INFO_SCREEN | 0xA00000, GAME_INFO_AXIS = GAME_INFO_SCREEN | 0xB00000;
// The join button's messages (the browser's handler's: OnNetworkMessage).
constexpr uint32_t MAIN_MSG_9B = 0x200009B, MAIN_MSG_JOIN_SERVER = 0x200002A;
// The cooperative game type (no axis team).
constexpr int GAME_TYPE_COOPERATIVE = 3;
// The styles' uses (g_gameInfoStyles): a team mark (white / the other), the players' columns (name, kills,
// points), the header's columns, the status's labels and values, the scores' labels and values.
enum {
    STYLE_INFO_MARK = 0, STYLE_INFO_MARK_OTHER, STYLE_INFO_NAME, STYLE_INFO_KILLS, STYLE_INFO_POINTS,
    STYLE_INFO_HEAD_NAME, STYLE_INFO_HEAD_KILLS, STYLE_INFO_HEAD_POINTS, STYLE_INFO_LABEL, STYLE_INFO_VALUE,
    STYLE_INFO_SCORE_LABEL, STYLE_INFO_SCORE
};
const S_TextStyleDesc GAME_INFO_STYLE_DESCS[GAME_INFO_STYLES] = {
    {4, 0xFFFFFFFF, 0.02f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0, 1, 1, 1, 1, 0x98},
    {4, 0x00000000, 0.02f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0, 1, 1, 1, 1, 0x98},
    {2, 0xFF000000, 0.04f, 0.18f, 0.06f, -1.0f, 0.0f, 0.0f, 0, 1, 1, 1, 0, 0x10},
    {2, 0xFF000000, 0.04f, 0.05f, 0.65f, -1.0f, 0.0f, 0.0f, 0, 1, 1, 1, 0, 0x10},
    {2, 0xFF000000, 0.04f, 0.05f, 0.98f, -1.0f, 0.0f, 0.0f, 0, 3, 1, 1, 0, 0x10},
    {3, 0xFF000000, 0.02f, 0.18f, 0.0f, -1.0f, 0.0f, 0.0f, 0, 1, 1, 1, 0, 0x10},
    {3, 0xFF000000, 0.02f, 0.05f, 0.65f, -1.0f, 0.0f, 0.0f, 0, 1, 1, 1, 0, 0x10},
    {3, 0xFF000000, 0.02f, 0.05f, 0.98f, -1.0f, 0.0f, 0.0f, 0, 3, 1, 1, 0, 0x10},
    {3, 0xFF000000, 0.019f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0, 1, 1, 1, 1, 0x18},
    {3, 0xFF000000, 0.019f, 0.0f, 0.65f, -1.0f, 0.0f, 0.0f, 0, 1, 1, 1, 1, 0x10},
    {2, 0xFF000000, 0.04f, 0.18f, 0.02f, -1.0f, 0.0f, 0.0f, 0, 1, 2, 1, 0, 0x18},
    {2, 0xFF000000, 0.04f, 0.05f, 0.98f, -1.0f, 0.0f, 0.0f, 0, 3, 2, 1, 0, 0x10},
};
// The texts: the header's columns, the scores' labels; the status's labels; yes / no; a server name the font
// cannot show; difficulty's names (from 0x5015, by 1 .. 4).
constexpr uint32_t TEXT_INFO_PLAYER = 0xA0A, TEXT_INFO_KILLS = 0xA21, TEXT_INFO_POINTS = 0xA22,
                   TEXT_INFO_ALLIES = 0xA3C, TEXT_INFO_AXIS = 0xA3D;
constexpr uint32_t TEXT_YES_WORD = 0x7FD, TEXT_NO_WORD = 0x7FE, TEXT_SERVER_NAME_UNSHOWN = 0x7E9;
constexpr uint32_t TEXT_DIFFICULTY_BASE = 0x5014;
const char *const READING_SERVER = "Reading Data from server ...";

void AddInfoText(uint32_t target, int style, const C_str &text)
{
    PostText(target, CONTROL_MSG_ADD_TEXT, static_cast<uint32_t>(g_gameInfoStyles[style]), text);
}

void AddInfoTextId(uint32_t target, int style, uint32_t text)
{
    PostTo(target, CONTROL_MSG_ADD_TEXT_ID, static_cast<uint32_t>(g_gameInfoStyles[style]), text);
}

// The address as a.b.c.d (its top byte first).
C_str FormatAddress(uint32_t address)
{
    return C_fstr("%d.%d.%d.%d", address >> 24, address >> 16 & 0xFF, address >> 8 & 0xFF, address & 0xFF);
}

// A status line: its label, its value (a number / yes or no / a text id).
void AddStatusNumber(uint32_t label, int value)
{
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, label);
    AddInfoText(GAME_INFO_TEXT, STYLE_INFO_VALUE, C_fstr("%d", value));
}

void AddStatusYesNo(uint32_t label, bool value)
{
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, label);
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_VALUE, value ? TEXT_YES_WORD : TEXT_NO_WORD);
}

} // namespace

bool C_MainMenu::DescribeGameInfoScreen(S_ScreenDesc *desc, I3D_frame *)
{
    for (int i = 0; i < GAME_INFO_STYLES; ++i)
        g_gameInfoStyles[i] = CreateTextStyle(GAME_INFO_STYLE_DESCS[i]);
    const auto self = reinterpret_cast<uintptr_t>(this);
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, self, Callback(&OnGameInfoRefresh));
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SCREEN_TICK, self, Callback(&OnGameInfoTick));
    S_ControlDesc *players = desc->AddControl(CONTROL_SCROLLED_BOX, "LB_Players");
    AddDescMessage(players, 0, CONTROL_MSG_SET_MARGIN, 0);
    AddDescMessage(players, 0, CONTROL_MSG_IGNORE_INPUT, 0);
    desc->AddControl(CONTROL_TEXT, "text_01");
    AddDescMessage(AddButton(desc, "brefresh status", 0xA05), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnGameInfoRefresh));
    S_ControlDesc *join = AddButton(desc, "bjoin game", 0xA06);
    AddDescMessage(join, 0, FROM_SCREEN | MAIN_MSG_9B, 0);
    AddDescMessage(join, 0, FROM_SCREEN | MAIN_MSG_JOIN_SERVER, 0);
    AddMenuButton(desc, "breturn", 0xA07, MENU_MSG_BACK, 0);
    AddText(desc, "text_screen", STYLE_TITLE, 0xA08);
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);
    AddText(desc, "text_team status", STYLE_LABEL, 0xA09);
    S_ControlDesc *header = desc->AddControl(CONTROL_TEXT, "text_");
    AddDescMessage(header, 0, CONTROL_MSG_ADD_TEXT_ID, static_cast<uint32_t>(g_gameInfoStyles[STYLE_INFO_HEAD_NAME]),
                   TEXT_INFO_PLAYER);
    AddDescMessage(header, 0, CONTROL_MSG_ADD_TEXT_ID, static_cast<uint32_t>(g_gameInfoStyles[STYLE_INFO_HEAD_KILLS]),
                   TEXT_INFO_KILLS);
    AddDescMessage(header, 0, CONTROL_MSG_ADD_TEXT_ID, static_cast<uint32_t>(g_gameInfoStyles[STYLE_INFO_HEAD_POINTS]),
                   TEXT_INFO_POINTS);
    AddDescMessage(desc->AddControl(CONTROL_TEXT, "allied"), 0, CONTROL_MSG_FACE_FRONT, 0);
    AddDescMessage(desc->AddControl(CONTROL_TEXT, "axis"), 0, CONTROL_MSG_FACE_FRONT, 0);
    return true;
}

bool C_MainMenu::OnGameInfoRefresh(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    S_ServerEntry *server = self->m_server;
    if (!server)
        return false;
    PostTo(GAME_INFO_PLAYERS, CONTROL_MSG_CLEAR, 0);
    PostTo(GAME_INFO_TEXT, CONTROL_MSG_CLEAR_TEXT, 0);
    AddInfoText(GAME_INFO_TEXT, STYLE_INFO_LABEL, C_str(READING_SERVER));
    // A cooperative game has no axis.
    PostTo(GAME_INFO_AXIS, server->gameType == GAME_TYPE_COOPERATIVE ? CONTROL_MSG_HIDE : CONTROL_MSG_SHOW, 0);
    g_gameInfoStatus = nullptr;
    g_netGame.QueryServerStatus(&OnGameInfoStatus, server);
    return true;
}

void __fastcall C_MainMenu::OnGameInfoStatus(S_ServerStatus *status)
{
    // (The query's thread: kept only while the main menu runs and no password was asked.)
    if (!g_menuState || g_menuState->GetTypeId() != GAME_STATE_TYPE_MAIN_MENU || g_sessionPasswordSet)
        return;
    auto *menu = static_cast<C_MainMenu *>(g_menuState);
    EnterCriticalSection(&menu->m_foundLock);
    g_gameInfoStatus = status;
    LeaveCriticalSection(&menu->m_foundLock);
}

bool C_MainMenu::OnGameInfoTick(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    EnterCriticalSection(&self->m_foundLock);
    if (g_gameInfoStatus) {
        ShowGameInfo(g_gameInfoStatus);
        g_gameInfoStatus = nullptr;
    }
    LeaveCriticalSection(&self->m_foundLock);
    return true;
}

void C_MainMenu::ShowGameInfo(const S_ServerStatus *status)
{
    // Only on the game info screen of the main menu, a server picked, no password asked.
    if (!g_menuState || g_menuState->GetTypeId() != GAME_STATE_TYPE_MAIN_MENU || g_sessionPasswordSet ||
        g_menuScreens.empty() || !g_menuScreens.back())
        return;
    if ((g_menuScreens.back()->GetId() & SCREEN_KIND_MASK) != GAME_INFO_SCREEN)
        return;
    const S_ServerEntry *server = static_cast<C_MainMenu *>(g_menuState)->m_server;
    if (!server)
        return;
    // The players (the last first): the team's mark, the name, the kills, the points.
    PostTo(GAME_INFO_PLAYERS, CONTROL_MSG_CLEAR, 0);
    {
        for (auto player = status->players.rbegin(); player != status->players.rend(); ++player) {
            if (!player->name[0])
                continue;
            if (player->team == 0)
                AddInfoText(GAME_INFO_PLAYERS, STYLE_INFO_MARK, C_str("!"));
            else if (player->team == 1)
                AddInfoText(GAME_INFO_PLAYERS, STYLE_INFO_MARK, C_str("="));
            else if (player->team == 2)
                AddInfoText(GAME_INFO_PLAYERS, STYLE_INFO_MARK_OTHER, C_str("="));
            AddInfoText(GAME_INFO_PLAYERS, STYLE_INFO_NAME, C_str(player->name));
            AddInfoText(GAME_INFO_PLAYERS, STYLE_INFO_KILLS, C_fstr("%d", player->kills));
            AddInfoText(GAME_INFO_PLAYERS, STYLE_INFO_POINTS, C_fstr("%d", player->points));
        }
    }
    // The teams' scores (a cooperative game: the allies' only).
    PostTo(GAME_INFO_TEXT, CONTROL_MSG_CLEAR_TEXT, 0);
    PostTo(GAME_INFO_ALLIED, CONTROL_MSG_CLEAR, 0);
    PostTo(GAME_INFO_AXIS, CONTROL_MSG_CLEAR, 0);
    AddInfoTextId(GAME_INFO_ALLIED, STYLE_INFO_SCORE_LABEL, TEXT_INFO_ALLIES);
    AddInfoText(GAME_INFO_ALLIED, STYLE_INFO_SCORE, C_fstr("%d", status->alliedScore));
    if (server->gameType != GAME_TYPE_COOPERATIVE) {
        AddInfoTextId(GAME_INFO_AXIS, STYLE_INFO_SCORE_LABEL, TEXT_INFO_AXIS);
        AddInfoText(GAME_INFO_AXIS, STYLE_INFO_SCORE, C_fstr("%d", status->axisScore));
    }
    // The server: its name (one the font cannot show: a stand-in), address, ping, players, its flags.
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, 0xA0B);
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, TEXT_EMPTY);
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, 0xA0C);
    if (!g_gameProfile.UsesUnicodeFont() && HasUtf8Sequences(server->name))
        AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_VALUE, TEXT_SERVER_NAME_UNSHOWN);
    else
        AddInfoText(GAME_INFO_TEXT, STYLE_INFO_VALUE, C_str(server->name));
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, 0xA0D);
    AddInfoText(GAME_INFO_TEXT, STYLE_INFO_VALUE, FormatAddress(server->address));
    AddStatusNumber(0xA0E, static_cast<int>(server->ping));
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, 0xA0F);
    AddInfoText(GAME_INFO_TEXT, STYLE_INFO_VALUE, C_fstr("%d / %d", server->players, server->maxPlayers));
    AddStatusYesNo(0xA10, server->dedicated);
    AddStatusYesNo(0xA12, server->internet);
    AddStatusYesNo(0xA11, server->password);
    // The rules: the game type (cooperative: difficulty, team lives, lives), the map, the limits and flags.
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, TEXT_EMPTY);
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, 0xA14);
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, TEXT_EMPTY);
    const auto gameTypeText = static_cast<uint32_t>(GetGameTypeTextId(server->gameType));
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, 0xA15);
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_VALUE, gameTypeText);
    if (server->gameType == GAME_TYPE_COOPERATIVE) {
        AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, 0x501E);
        AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_VALUE, static_cast<uint32_t>(status->difficulty) + TEXT_DIFFICULTY_BASE);
        AddStatusYesNo(0x501F, status->teamLives != 0);
        AddStatusNumber(0x5020, status->lives);
    }
    AddInfoTextId(GAME_INFO_TEXT, STYLE_INFO_LABEL, 0xA16);
    AddInfoText(GAME_INFO_TEXT, STYLE_INFO_VALUE, C_str(server->map));
    AddStatusNumber(0xA17, status->fragLimit);
    AddStatusNumber(0xA18, status->roundLimit);
    AddStatusNumber(0xA19, status->roundCount);
    AddStatusNumber(0xA1A, status->preparationTime);
    AddStatusNumber(0xA1B, status->respawnTime);
    AddStatusYesNo(0xA1C, status->allowRespawn != 0);
    AddStatusYesNo(0xA1D, status->friendlyFire != 0);
    AddStatusNumber(0x5023, status->inverseDamage);
    AddStatusYesNo(0xA1E, status->autoTeamBalance != 0);
    AddStatusYesNo(0xA1F, status->thirdPersonView != 0);
    AddStatusNumber(0xA20, status->spawnProtectionTime);
    AddStatusYesNo(0x5021, status->allowCrosshair != 0);
    AddStatusYesNo(0x5022, status->allowVehicles != 0);
}

// ---- the create server screen's description (part 9h-xiii) -----------------------------------------------

namespace {

constexpr int CONTROL_CONTROL_GROUP = 5, CONTROL_COMBO_BOX = 0x11, CONTROL_POOL_LIST = 0x26;
// The create server screen's controls (screen 9's; their order below): the maps panel's scroll bars and lists.
constexpr uint32_t CREATE_SCROLL_MAPS = 0x24301000, CREATE_FIRST_MAP_LIST = 0x24302000,
                   CREATE_SCROLL_PICKED = 0x24306000, CREATE_PICKED_LIST = 0x24307000;
constexpr uint32_t CREATE_SCROLL_OPTIONS = 0x24600000, CREATE_OPTIONS_LIST = 0x24700000;
// The start button's message (OnNetworkMessage's).
constexpr uint32_t MAIN_MSG_START_SERVER = 0x2000029;
// Notifications: a combo box's pick, a map line's drag (started, moved, dropped) and double click.
constexpr uint32_t CONTROL_NOTIFY_PICKED = 0x400E000;
// The styles: a combo box's items.
constexpr uint32_t STYLE_COMBO_ITEM = 0x13;
// The map lists: the lines shown, their step; the picked list's lines (pooled).
constexpr uint32_t MAP_LIST_ROWS = 0xB, PICKED_MAP_LINES = 50;
constexpr float MAP_LIST_STEP = 0.0336f;
// The options list: the lines shown, their step.
constexpr uint32_t OPTIONS_LIST_ROWS = 7;
constexpr float OPTIONS_LIST_STEP = 0.04f;
// The voice chat's codecs (GetVoiceCodecTextId 0 .. 7).
constexpr int VOICE_CODECS = 8;
// The map list presets' texts (in order, then their label), the list's label.
constexpr uint32_t TEXT_PRESET_FIRST = 0x4EE8, PRESETS = 5;

// A map list's scrolling: its scroll bar, its rows, its step, shown or hidden, the lines from the template's
// place.
void DescribeMapListScroll(S_ControlDesc *list, uint32_t scroll, uint32_t shown, I3D_frame *lineTemplate)
{
    AddDescMessage(list, 0, CONTROL_MSG_SET_VALUE, scroll);
    AddDescMessage(list, 0, CONTROL_MSG_SET_VISIBLE, MAP_LIST_ROWS);
    AddDescMessage(list, 0, CONTROL_MSG_SET_DOWN_STEP, 0, FloatBits(MAP_LIST_STEP));
    AddDescMessage(list, 0, shown, 0);
    auto *origin = static_cast<S_vector4 *>(_aligned_malloc(sizeof(S_vector4), 16));
    if (origin)
        std::memcpy(origin, &lineTemplate->GetPos(), sizeof(S_vector4));
    AddDescMessage(list, 0, CONTROL_MSG_SET_ORIGIN, 0, reinterpret_cast<uintptr_t>(origin));
}

} // namespace

void C_MainMenu::AddMapLineCallbacks(S_ControlDesc *line, uintptr_t self)
{
    AddDescMessage(line, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_13, self, Callback(&OnMapLineDoubleClick));
    AddDescMessage(line, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_0A, self, Callback(&OnMapLineDragStart));
    AddDescMessage(line, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_08, self, Callback(&OnMapLineDragMove));
    AddDescMessage(line, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_09, self, Callback(&OnMapLineDrop));
}

bool C_MainMenu::DescribeCreateServerScreen(S_ScreenDesc *desc, I3D_frame *model)
{
    m_startable = false;
    const auto self = reinterpret_cast<uintptr_t>(this);
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, self, Callback(&OnCreateServerShown));
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_HIDDEN, self, Callback(&OnCreateServerHidden));
    S_ControlDesc *host = desc->AddControl(CONTROL_EDIT_BOX, "bhostname");
    AddDescMessage(host, 0, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, m_mpSettings->m_setup.serverName);
    AddDescMessage(host, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_0B, self, Callback(&OnHostNameChanged));
    S_ControlDesc *style = desc->AddControl(CONTROL_SPIN, "style");
    AddDescMessage(style, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CHANGED, self, Callback(&OnServerStyleChanged));
    for (int type = 0; type < MP_GAME_TYPES; ++type)
        AddDescMessage(style, 0, CONTROL_MSG_ADD_ITEM, static_cast<uint32_t>(GetGameTypeTextId(type)));
    // (Each panel's result unchecked: one not described leaves the controls after it their places.)
    DescribeMapsPanel(desc, model);
    DescribeOptionsPanel(desc, model);
    S_ControlDesc *voice = desc->AddControl(CONTROL_SPIN, "voice chat");
    AddDescMessage(voice, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CHANGED, self, Callback(&OnServerOptionChanged));
    for (int codec = 0; codec < VOICE_CODECS; ++codec)
        AddDescMessage(voice, 0, CONTROL_MSG_ADD_ITEM, static_cast<uint32_t>(GetVoiceCodecTextId(codec)));
    S_ControlDesc *start = AddButton(desc, "bstart", 0x935);
    AddDescMessage(start, 0, CONTROL_MSG_DEACTIVATE, 0);
    AddDescMessage(start, 0, FROM_SCREEN | MAIN_MSG_START_SERVER, 0);
    AddMenuButton(desc, "bback", 0x936, MENU_MSG_BACK, 0);
    AddText(desc, "text_screen", STYLE_TITLE, 0x92F);
    AddText(desc, "text_hostname and style", STYLE_LABEL, 0x930);
    AddText(desc, "text_available maps checklist", STYLE_LABEL, 0x932);
    AddText(desc, "text_server options", STYLE_LABEL, 0x933);
    AddText(desc, "text_voice chat", STYLE_LABEL, 0x947);
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);
    AddText(desc, "text_server type", STYLE_LABEL, 0x94C);
    S_ControlDesc *preset = desc->AddControl(CONTROL_COMBO_BOX, "maplist preset");
    AddDescMessage(preset, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_PICKED, self, Callback(&OnMapPresetPicked));
    AddDescMessage(preset, 0, CONTROL_MSG_SET_HEADER_TEXT_ID, STYLE_VALUE, 500);
    for (uint32_t i = 0; i < PRESETS; ++i)
        AddDescMessage(preset, 0, CONTROL_MSG_ADD_TEXT_ID, STYLE_COMBO_ITEM, TEXT_PRESET_FIRST + i);
    AddText(desc, "text_maplist preset", STYLE_LABEL, 0x4EED);
    AddText(desc, "text_maplist", STYLE_LABEL, 0x4EEE);
    return true;
}

bool C_MainMenu::DescribeMapsPanel(S_ScreenDesc *desc, I3D_frame *model)
{
    I3D_frame *panel = AddFrame(C_str("MP_MAPS_PANEL"), FRAME_DUMMY, model, S_vector(0.0f, 0.0f, 0.0f));
    if (!panel)
        return false;
    // The groups of the four game types' lines and of the picked ones.
    I3D_frame *groups[MP_GAME_TYPES];
    const char *const groupNames[MP_GAME_TYPES] = {"gr_mp_deathmatch", "gr_mp_zonegame", "gr_mp_hiddenmaps", "gr_mp_coopmaps"};
    for (int i = 0; i < MP_GAME_TYPES; ++i)
        groups[i] = AddFrame(C_str(groupNames[i]), FRAME_DUMMY, panel, S_vector(0.0f, 0.0f, 0.0f));
    I3D_frame *picked = AddFrame(C_str("gr_mp_sel_list"), FRAME_DUMMY, panel, S_vector(0.0f, 0.0f, 0.0f));
    I3D_frame *lineTemplate = model->FindChildFrame("bmap_A", FRAME_MASK_DUMMY);
    I3D_frame *pickedTemplate = model->FindChildFrame("bmap_B", FRAME_MASK_DUMMY);
    I3D_frame *mapsScroll = model->FindChildFrame("scroll00", FRAME_MASK_VISUAL);
    I3D_frame *pickedScroll = model->FindChildFrame("scroll13", FRAME_MASK_VISUAL);
    if (!mapsScroll || !pickedScroll || !lineTemplate || !pickedTemplate || !groups[0] || !groups[1] || !groups[2] ||
        !groups[3] || !picked)
        return false;
    mapsScroll->LinkTo(panel, 1);
    mapsScroll->Update();
    pickedScroll->LinkTo(panel, 1);
    pickedScroll->Update();
    lineTemplate->SetOn(false);
    lineTemplate->Update();
    pickedTemplate->SetOn(false);
    pickedTemplate->Update();
    C_MpGameSetup &setup = m_mpSettings->m_setup;
    S_ControlDesc *group = desc->AddControl(CONTROL_CONTROL_GROUP, "MP_MAPS_PANEL");
    AddDescMessage(group->AddChild(CONTROL_SCROLL_BAR, "scroll00"), 0, CONTROL_MSG_SET_VALUE, CREATE_FIRST_MAP_LIST);
    // Each game type's maps under its group (the line template moved there).
    for (int i = 0; i < MP_GAME_TYPES; ++i) {
        lineTemplate->LinkTo(groups[i], 1);
        DescribeMapList(group, setup.maps[i], groups[i], lineTemplate);
    }
    AddDescMessage(group->AddChild(CONTROL_SCROLL_BAR, "scroll13"), 0, CONTROL_MSG_SET_VALUE, CREATE_PICKED_LIST);
    pickedTemplate->LinkTo(picked, 1);
    DescribePickedMapList(group, setup.maps[MP_GAME_TYPES - 1], picked, pickedTemplate);
    return true;
}

void C_MainMenu::DescribeMapList(S_ControlDesc *panel, const S_MpMapGroup &maps, I3D_frame *group, I3D_frame *lineTemplate)
{
    S_ControlDesc *list = panel->AddChild(CONTROL_HIDING_LIST, group->GetShortName());
    DescribeMapListScroll(list, CREATE_SCROLL_MAPS, CONTROL_MSG_HIDE, lineTemplate);
    const auto self = reinterpret_cast<uintptr_t>(this);
    for (size_t i = 0; i < maps.maps.size(); ++i) {
        const C_fstr name("MPMap%02d", static_cast<int>(i));
        CloneFrame(name, group, lineTemplate);
        S_ControlDesc *line = list->AddChild(CONTROL_BUTTON, name.c_str());
        AddMapLineCallbacks(line, self);
        AddDescMessage(line, 0, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, C_str(maps.maps[i]->GetName()));
        AddDescMessage(line, 0, CONTROL_MSG_SET_INDEX, static_cast<uint32_t>(i));
    }
    AddDescMessage(list, 0, CONTROL_MSG_REFRESH, 0);
}

void C_MainMenu::DescribePickedMapList(S_ControlDesc *panel, const S_MpMapGroup &, I3D_frame *group, I3D_frame *lineTemplate)
{
    S_ControlDesc *list = panel->AddChild(CONTROL_POOL_LIST, group->GetShortName());
    DescribeMapListScroll(list, CREATE_SCROLL_PICKED, CONTROL_MSG_SHOW, lineTemplate);
    const auto self = reinterpret_cast<uintptr_t>(this);
    for (uint32_t i = 0; i < PICKED_MAP_LINES; ++i) {
        const C_fstr name("MPMap%02d", static_cast<int>(i));
        CloneFrame(name, group, lineTemplate);
        AddMapLineCallbacks(list->AddChild(CONTROL_BUTTON, name.c_str()), self);
    }
    AddDescMessage(list, 0, CONTROL_MSG_HIDE_ALL, 0);
    AddDescMessage(list, 0, CONTROL_MSG_REFRESH, 0);
}

bool C_MainMenu::DescribeOptionsPanel(S_ScreenDesc *desc, I3D_frame *model)
{
    I3D_frame *group = AddFrame(C_str("gr_setings"), FRAME_DUMMY, model, S_vector(0.0f, 0.0f, 0.0f));
    I3D_frame *yesNoTemplate = model->FindChildFrame("yes_no_tmpl", FRAME_MASK_DUMMY);
    I3D_frame *numberTemplate = model->FindChildFrame("bshort00", FRAME_MASK_DUMMY);
    I3D_frame *inputTemplate = model->FindChildFrame("binput", FRAME_MASK_DUMMY);
    I3D_frame *comboTemplate = model->FindChildFrame("combo_tmpl", FRAME_MASK_DUMMY);
    if (!group || !yesNoTemplate || !numberTemplate || !inputTemplate || !comboTemplate)
        return false;
    yesNoTemplate->SetOn(false);
    numberTemplate->SetOn(false);
    inputTemplate->SetOn(false);
    comboTemplate->SetOn(false);
    const auto self = reinterpret_cast<uintptr_t>(this);
    // The server's kind: internet, dedicated (unchecked; changes: OnServerOptionChanged).
    for (const auto &check : {std::make_pair("internet server", 0x94Du), std::make_pair("dedicated server", 0x94Eu)}) {
        S_ControlDesc *box = desc->AddControl(CONTROL_HIGHLIGHT_CHECK, check.first);
        AddDescMessage(box, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, check.second);
        AddDescMessage(box, 0, CONTROL_MSG_SET_CHECKED, 0);
        AddDescMessage(box, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CHANGED, self, Callback(&OnServerOptionChanged));
    }
    AddDescMessage(desc->AddControl(CONTROL_SCROLL_BAR, "scroll01"), 0, CONTROL_MSG_SET_VALUE, CREATE_OPTIONS_LIST);
    S_ControlDesc *list = desc->AddControl(CONTROL_HIDING_LIST, "gr_setings");
    AddDescMessage(list, 0, CONTROL_MSG_SET_VALUE, CREATE_SCROLL_OPTIONS);
    AddDescMessage(list, 0, CONTROL_MSG_SET_VISIBLE, OPTIONS_LIST_ROWS);
    AddDescMessage(list, 0, CONTROL_MSG_SET_DOWN_STEP, 0, FloatBits(OPTIONS_LIST_STEP));
    auto *origin = static_cast<S_vector4 *>(_aligned_malloc(sizeof(S_vector4), 16));
    if (origin)
        std::memcpy(origin, &numberTemplate->GetPos(), sizeof(S_vector4));
    AddDescMessage(list, 0, CONTROL_MSG_SET_ORIGIN, 0, reinterpret_cast<uintptr_t>(origin));

    // A row: a copy of its template under the group, its line in the list, its label.
    const auto row = [&](int type, const char *name, I3D_frame *lineTemplate, uint32_t text) {
        CloneFrame(C_str(name), group, lineTemplate);
        S_ControlDesc *line = list->AddChild(type, name);
        AddDescMessage(line, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, text);
        return line;
    };
    // A number: digits only, its default, its range and length; edited: OnServerOptionChanged.
    const auto number = [&](const char *name, uint32_t text, uint32_t value, int min, uint32_t max, uint32_t length) {
        S_ControlDesc *line = row(CONTROL_TITLED_EDIT, name, numberTemplate, text);
        AddDescMessage(line, 0, CONTROL_MSG_SET_DIGITS_ONLY, 1);
        AddDescMessage(line, 0, CONTROL_MSG_SET_NUMBER, STYLE_BUTTON, value);
        AddDescMessage(line, 0, CONTROL_MSG_SET_RANGE, static_cast<uint32_t>(min), max);
        AddDescMessage(line, 0, CONTROL_MSG_SET_MAX_LENGTH, length);
        AddDescMessage(line, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_0B, self, Callback(&OnServerOptionChanged));
    };
    // A yes / no pair.
    const auto yesNo = [&](const char *name, uint32_t text) {
        S_ControlDesc *line = row(CONTROL_CHECK_GROUP, name, yesNoTemplate, text);
        AddDescMessage(line, 0, CONTROL_MSG_FACE_FRONT, 0);
        AddDescMessage(line, 0, CONTROL_MSG_SET_MARGIN, 0);
        AddDescMessage(line, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CHANGED, self, Callback(&OnServerOptionChanged));
    };
    S_ControlDesc *difficulty = row(CONTROL_TITLED_COMBO, "coop difficulty", comboTemplate, 0x4EF2);
    AddDescMessage(difficulty, 0, CONTROL_MSG_SET_HEADER_TEXT_ID, STYLE_VALUE, 0x4EFE);
    for (uint32_t text = 0x4EFC; text <= 0x4EFF; ++text)
        AddDescMessage(difficulty, 0, CONTROL_MSG_ADD_TEXT_ID, STYLE_COMBO_ITEM, text);
    AddDescMessage(difficulty, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_PICKED, self, Callback(&OnServerOptionChanged));
    number("player num", 0x93C, 32, 2, 32, 3);
    yesNo("Team Respawn", 0x4EF3);
    number("Respawn Num", 0x4EF5, 555, -1, 99, 3);
    number("Frag Limit", 0x93D, 500, 0, 999, 4);
    number("Round Limit", 0x93E, 10, 1, 99, 3);
    number("Round Count", 0x93F, 5, 1, 999, 4);
    number("WarmUp Time", 0x940, 10, 0, 99, 3);
    yesNo("Allow respawn", 0x942);
    number("Respawn Time", 0x941, 20, 5, 99, 3);
    number("Spawn Protection", 0x948, 5, 0, 15, 3);
    number("Self Damage", 0x949, 100, 0, 999, 4);
    yesNo("Friendly Fire", 0x943);
    yesNo("Auto Team Balence", 0x944);
    yesNo("3person view", 0x945);
    yesNo("yn_crosshair", 0x4EF4);
    // The password (no blanks, '>', '-', '"'); the port.
    CloneFrame(C_str("bpassword"), group, inputTemplate);
    S_ControlDesc *password = list->AddChild(CONTROL_TITLED_EDIT, "bpassword");
    AddDescMessage(password, 0, CONTROL_MSG_SET_FORBIDDEN, 0, reinterpret_cast<uintptr_t>(PASSWORD_FORBIDDEN_CHARS));
    AddDescMessage(password, 0, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, 0x946);
    AddDescMessage(password, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_0B, self, Callback(&OnServerOptionChanged));
    S_ControlDesc *port = row(CONTROL_TITLED_EDIT, "bport", inputTemplate, 0x94A);
    AddDescMessage(port, 0, CONTROL_MSG_SET_DIGITS_ONLY, 1);
    AddDescMessage(port, 0, CONTROL_MSG_SET_RANGE, 0x400, 0xFFFA);
    AddDescMessage(port, 0, CONTROL_MSG_SET_MAX_LENGTH, 5);
    AddDescMessage(port, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_0B, self, Callback(&OnServerOptionChanged));
    AddDescMessage(list, 0, CONTROL_MSG_REFRESH, 0);
    return true;
}

// ---- the create server screen's callbacks: shown, hidden, the host, the preset, start (part 9h-xiv) --------

namespace {

// The create server screen's controls: the host, the style, the check boxes, the start button, the password and
// the port rows, the voice chat, the presets.
constexpr uint32_t CREATE_HOST = 0x24100000, CREATE_STYLE = 0x24200000, CREATE_INTERNET = 0x24400000,
                   CREATE_DEDICATED = 0x24500000, CREATE_PASSWORD = 0x24711000, CREATE_PORT = 0x24712000,
                   CREATE_VOICE = 0x24800000, CREATE_START = 0x24900000, CREATE_PRESET = 0x25200000;
// The session's listing kind: internet.
constexpr int LISTING_INTERNET = 1;

} // namespace

bool C_MainMenu::OnCreateServerShown(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    self->m_mpSettings->Load();
    const C_MpGameSetup &setup = self->m_mpSettings->m_setup;
    PostText(CREATE_HOST, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, setup.serverName);
    PostTo(CREATE_STYLE, CONTROL_MSG_SELECT_ITEM, static_cast<uint32_t>(setup.gameType));
    PostTo(CREATE_INTERNET, CONTROL_MSG_SET_CHECKED_QUIET, g_mpSettings->unknown174 == LISTING_INTERNET);
    PostTo(CREATE_DEDICATED, CONTROL_MSG_SET_CHECKED_QUIET, setup.dedicated);
    PostText(CREATE_PASSWORD, CONTROL_MSG_SET_NUMBER, STYLE_BUTTON, setup.password);
    PostTo(CREATE_PORT, CONTROL_MSG_SET_NUMBER, STYLE_BUTTON, static_cast<uintptr_t>(setup.port));
    PostTo(CREATE_VOICE, CONTROL_MSG_SELECT_ITEM, static_cast<uint32_t>(setup.voiceCodec));
    PostTo(CREATE_PRESET, CONTROL_MSG_PICK_INDEX, static_cast<uint32_t>(setup.rotation));
    return true;
}

bool C_MainMenu::OnCreateServerHidden(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    static_cast<C_MainMenu *>(menu)->m_mpSettings->Save();
    // (The original returns what was left in AL; the notification drops it.)
    return true;
}

bool C_MainMenu::OnHostNameChanged(void *menu, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (notification == CONTROL_NOTIFY_0B) {
        C_str &name = self->m_mpSettings->m_setup.serverName;
        const C_str typed = ControlText(control);
        if (typed.IsEmpty()) {
            // None: the name kept, shown again.
            S_ControlMessage restore;
            restore.id = CONTROL_MSG_SET_TEXT;
            restore.value = STYLE_BUTTON;
            restore.text = name;
            control->HandleMessage(&restore);
        } else {
            name = typed;
        }
        self->RefreshStartButton();
    }
    return true;
}

bool C_MainMenu::OnMapPresetPicked(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (control) {
        S_ControlMessage ask;
        ask.id = CONTROL_MSG_GET_TEXT;
        control->HandleMessage(&ask);
        self->m_mpSettings->m_setup.SelectRotation(static_cast<int>(ask.value));
        self->ShowPickedMaps();
        self->RefreshStartButton();
    }
    return true;
}

void C_MainMenu::ShowPickedMaps()
{
    // (The menu's hint fields hold a map line's drag: its index, dragging.)
    uint32_t current = 0xFFFFFFFF;
    if (!m_hint.m_on)
        Post(CONTROL_MSG_NOTIFY, CONTROL_NOTIFY_LEAVE);
    else
        current = static_cast<uint32_t>(m_hint.m_unknown00);
    PostTo(CREATE_PICKED_LIST, CONTROL_MSG_HIDE_ALL, 0);
    const std::vector<C_MpMap *> maps = m_mpSettings->m_setup.GetCurrentGroup().maps;
    for (uint32_t i = 0; i < maps.size(); ++i)
        PostTo(CREATE_PICKED_LIST, i != current ? CONTROL_MSG_ADD_ENTRY : CONTROL_MSG_ADD_CURRENT_ENTRY, i,
               reinterpret_cast<uintptr_t>(maps[i]));
    if (!m_hint.m_on)
        Post(CONTROL_MSG_NOTIFY, CONTROL_NOTIFY_05);
}

void C_MainMenu::RefreshStartButton()
{
    const C_MpGameSetup &setup = m_mpSettings->m_setup;
    m_startable = !setup.GetCurrentGroup().maps.empty() && !setup.serverName.IsEmpty();
    PostTo(CREATE_START, m_startable ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE, 0);
}

// ---- the create server screen's callbacks: the game type, the options (part 9h-xv) -------------------------

namespace {

// The options list's rows (their ids by their places in DescribeOptionsPanel).
enum : uint32_t {
    ROW_DIFFICULTY = 0x24701000, ROW_PLAYERS = 0x24702000, ROW_TEAM_LIVES = 0x24703000, ROW_LIVES = 0x24704000,
    ROW_POINT_LIMIT = 0x24705000, ROW_ROUND_LIMIT = 0x24706000, ROW_ROUND_COUNT = 0x24707000, ROW_WARMUP = 0x24708000,
    ROW_ALLOW_RESPAWN = 0x24709000, ROW_RESPAWN_TIME = 0x2470A000, ROW_SPAWN_PROTECTION = 0x2470B000,
    ROW_INVERSE_DAMAGE = 0x2470C000, ROW_FRIENDLY_FIRE = 0x2470D000, ROW_TEAM_BALANCE = 0x2470E000,
    ROW_THIRD_PERSON = 0x2470F000, ROW_CROSSHAIR = 0x24710000
};
// The screen's own controls by their places: internet, dedicated, the voice chat.
constexpr uint32_t PLACE_INTERNET = 4, PLACE_DEDICATED = 5, PLACE_VOICE = 8;
constexpr uint32_t CONTROL_PLACE_SHIFT = 20, CONTROL_PLACE_MASK = 0x3F, CHILD_INDEX_MASK = 0xFF000, CHILD_PART_MASK = 0xF;
// The game types: deathmatch, team play, hidden maps, cooperative; their players' ranges.
constexpr int GAME_TYPE_DEATHMATCH = 0, GAME_TYPE_TEAMPLAY = 1, GAME_TYPE_HIDDEN = 2;
constexpr uint32_t MIN_PLAYERS = 2, MAX_PLAYERS = 32, MAX_COOP_PLAYERS = 6;

void EnableRow(uint32_t row, bool on)
{
    PostTo(row, on ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE, 0);
}

} // namespace

bool C_MainMenu::OnServerStyleChanged(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    S_ControlMessage ask;
    ask.id = CONTROL_MSG_GET_SELECTED;
    control->HandleMessage(&ask);
    const auto type = static_cast<int>(ask.value);
    if (type > -1) {
        self->m_mpSettings->m_setup.SetGameType(type);
        self->ShowPickedMaps();
        self->RefreshStartButton();
        self->ShowMapList(type);
        self->ShowServerOptions(type);
    }
    return true;
}

void C_MainMenu::ShowMapList(int type)
{
    for (int i = 0; i < MP_GAME_TYPES; ++i) {
        const uint32_t list = CREATE_FIRST_MAP_LIST + 0x1000 * static_cast<uint32_t>(i);
        if (i == type) {
            PostTo(list, CONTROL_MSG_SHOW, 0);
            PostTo(CREATE_SCROLL_MAPS, CONTROL_MSG_SET_VALUE, list);
            PostTo(list, CONTROL_MSG_REFRESH, 0);
        } else {
            PostTo(list, CONTROL_MSG_HIDE, 0);
        }
    }
}

void C_MainMenu::ShowServerOptions(int type)
{
    const S_MpGameRules &rules = m_mpSettings->m_setup.GetCurrentRules();
    PostTo(ROW_TEAM_LIVES, CONTROL_MSG_SET_CHECKED_QUIET, static_cast<uint32_t>(rules.teamLives));
    PostTo(ROW_DIFFICULTY, CONTROL_MSG_PICK_INDEX, static_cast<uint32_t>(rules.coopDifficulty - 1));
    const std::pair<uint32_t, int> numbers[] = {
        {ROW_LIVES, rules.coopLives},         {ROW_PLAYERS, rules.maxClients},  {ROW_POINT_LIMIT, rules.pointLimit},
        {ROW_ROUND_LIMIT, rules.roundLimit},  {ROW_ROUND_COUNT, rules.roundCount}, {ROW_WARMUP, rules.warmup},
        {ROW_RESPAWN_TIME, rules.respawnTime}, {ROW_SPAWN_PROTECTION, rules.spawnProtection},
        {ROW_INVERSE_DAMAGE, rules.inverseDamage}};
    for (const auto &number : numbers)
        PostTo(number.first, CONTROL_MSG_SET_NUMBER, STYLE_BUTTON, static_cast<uintptr_t>(number.second));
    const std::pair<uint32_t, int> flags[] = {{ROW_ALLOW_RESPAWN, rules.allowRespawn}, {ROW_FRIENDLY_FIRE, rules.friendlyFire},
                                              {ROW_TEAM_BALANCE, rules.autoTeamBalance}, {ROW_THIRD_PERSON, rules.thirdPersonView},
                                              {ROW_CROSSHAIR, rules.allowCrosshair}};
    for (const auto &flag : flags)
        PostTo(flag.first, CONTROL_MSG_SET_CHECKED_QUIET, static_cast<uint32_t>(flag.second));
    // Inverse damage with friendly fire only; the respawn time with respawning only.
    EnableRow(ROW_INVERSE_DAMAGE, rules.friendlyFire != 0);
    EnableRow(ROW_RESPAWN_TIME, rules.allowRespawn != 0);
    // The rows the game type has.
    if (type == GAME_TYPE_DEATHMATCH || type == GAME_TYPE_TEAMPLAY || type == GAME_TYPE_HIDDEN) {
        const bool teams = type != GAME_TYPE_DEATHMATCH;
        PostTo(ROW_PLAYERS, CONTROL_MSG_SET_RANGE, MIN_PLAYERS, MAX_PLAYERS);
        EnableRow(ROW_DIFFICULTY, false);
        EnableRow(ROW_LIVES, false);
        EnableRow(ROW_TEAM_LIVES, false);
        EnableRow(ROW_POINT_LIMIT, type != GAME_TYPE_HIDDEN);
        EnableRow(ROW_ALLOW_RESPAWN, type == GAME_TYPE_HIDDEN);
        EnableRow(ROW_FRIENDLY_FIRE, teams);
        EnableRow(ROW_TEAM_BALANCE, teams);
        EnableRow(ROW_ROUND_LIMIT, true);
    } else if (type == GAME_TYPE_COOPERATIVE) {
        PostTo(ROW_ALLOW_RESPAWN, CONTROL_MSG_SET_CHECKED_QUIET, 1);
        EnableRow(ROW_RESPAWN_TIME, true);
        PostTo(ROW_PLAYERS, CONTROL_MSG_SET_RANGE, MIN_PLAYERS, MAX_COOP_PLAYERS);
        EnableRow(ROW_DIFFICULTY, true);
        EnableRow(ROW_LIVES, true);
        EnableRow(ROW_TEAM_LIVES, true);
        PostTo(ROW_TEAM_BALANCE, CONTROL_MSG_SET_CHECKED_QUIET, 0);
        EnableRow(ROW_POINT_LIMIT, false);
        EnableRow(ROW_ALLOW_RESPAWN, false);
        EnableRow(ROW_FRIENDLY_FIRE, true);
        EnableRow(ROW_TEAM_BALANCE, false);
        EnableRow(ROW_ROUND_LIMIT, false);
    }
}

C_str C_MainMenu::GetEditText(uint32_t id)
{
    C_Control *control = FindControl(id);
    if (!control || control->GetType() != CONTROL_TITLED_EDIT)
        return C_str();
    return ControlText(control);
}

bool C_MainMenu::OnServerOptionChanged(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!control)
        return false;
    C_MpGameSetup &setup = self->m_mpSettings->m_setup;
    S_MpGameRules &rules = setup.GetCurrentRules();
    const uint32_t id = control->GetId();
    // The screen's own controls: internet, dedicated, the voice codec.
    if ((id & CHILD_INDEX_MASK) == 0) {
        switch (id >> CONTROL_PLACE_SHIFT & CONTROL_PLACE_MASK) {
        case PLACE_INTERNET: setup.internet = self->GetControlValue(CREATE_INTERNET) != 0; break;
        case PLACE_DEDICATED: setup.dedicated = self->GetControlValue(CREATE_DEDICATED) != 0; break;
        case PLACE_VOICE: setup.voiceCodec = self->GetControlValue(CREATE_VOICE); break;
        default: break;
        }
        return true;
    }
    // A row: its rule.
    const uint32_t row = id & ~CHILD_PART_MASK;
    switch (row) {
    case ROW_DIFFICULTY: rules.coopDifficulty = self->GetControlValue(row) + 1; break;
    case ROW_PLAYERS: rules.maxClients = self->GetControlValue(row); break;
    case ROW_TEAM_LIVES: rules.teamLives = self->GetControlValue(row); break;
    case ROW_LIVES: rules.coopLives = self->GetControlValue(row); break;
    case ROW_POINT_LIMIT: rules.pointLimit = self->GetControlValue(row); break;
    case ROW_ROUND_LIMIT: rules.roundLimit = self->GetControlValue(row); break;
    case ROW_ROUND_COUNT: rules.roundCount = self->GetControlValue(row); break;
    case ROW_WARMUP: rules.warmup = self->GetControlValue(row); break;
    case ROW_ALLOW_RESPAWN: rules.allowRespawn = self->GetControlValue(row); break;
    case ROW_RESPAWN_TIME: rules.respawnTime = self->GetControlValue(row); break;
    case ROW_SPAWN_PROTECTION: rules.spawnProtection = self->GetControlValue(row); break;
    case ROW_INVERSE_DAMAGE: rules.inverseDamage = self->GetControlValue(row); break;
    case ROW_FRIENDLY_FIRE: rules.friendlyFire = self->GetControlValue(row); break;
    case ROW_TEAM_BALANCE: rules.autoTeamBalance = self->GetControlValue(row); break;
    case ROW_THIRD_PERSON: rules.thirdPersonView = self->GetControlValue(row); break;
    case ROW_CROSSHAIR: rules.allowCrosshair = self->GetControlValue(row); break;
    case CREATE_PASSWORD: setup.password = self->GetEditText(CREATE_PASSWORD); break;
    case CREATE_PORT: setup.port = self->GetControlValue(CREATE_PORT); break;
    default: break;
    }
    EnableRow(ROW_INVERSE_DAMAGE, rules.friendlyFire != 0);
    EnableRow(ROW_RESPAWN_TIME, rules.allowRespawn != 0);
    return true;
}

// ---- the create server screen's map lines: double click, drag and drop (part 9h-xvi) ---------------------

namespace {

// The picked list's lines (their parent's place in the maps panel).
constexpr uint32_t PICKED_LIST_PART = 0x7000;
// The screen's areas the cursor drops in: the maps' lists, the picked list (x between, y between; compared as
// doubles, as the original does).
constexpr double MAPS_AREA_LEFT = 0.08, MAPS_AREA_RIGHT = 0.26, PICKED_AREA_LEFT = 0.28, PICKED_AREA_RIGHT = 0.46,
                 AREA_TOP = -0.3, AREA_BOTTOM = -0.68;
// The dragged copy: a little in front of its line, facing up.
constexpr float DRAG_LIFT = 0.1f;
// The dragged map's name's style.
constexpr uint8_t STYLE_DRAGGED = 0xD;

bool InPickedArea(const S_vector &cursor)
{
    return cursor.x > PICKED_AREA_LEFT && cursor.x < PICKED_AREA_RIGHT && cursor.y < AREA_TOP && cursor.y > AREA_BOTTOM;
}

} // namespace

bool C_MainMenu::OnMapLineDoubleClick(void *menu, void *, C_Control *control, uint32_t notification, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (notification == CONTROL_NOTIFY_13 && control->GetParent()) {
        C_MpGameSetup &setup = self->m_mpSettings->m_setup;
        // A picked map's: taken off the rotation; another: added to it.
        if ((control->GetParent()->GetId() & CHILD_INDEX_MASK) == PICKED_LIST_PART)
            setup.RemoveMap(control->GetIndex());
        else
            setup.AddMap(control->GetIndex());
        self->ShowPickedMaps();
        self->RefreshStartButton();
    }
    return true;
}

bool C_MainMenu::OnMapLineDragStart(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!control->GetHighlightFrame())
        return false;
    // A copy of the line's frame, facing up, a little in front of it, in the scene.
    I3D_frame *frame = control->GetHighlightFrame();
    I3D_frame *copy = I3DGetDriver()->CreateVisual(frame->GetVisualType());
    if (!copy)
        return false;
    copy->Duplicate(control->GetHighlightFrame());
    copy->LinkTo(nullptr, 0);
    copy->SetDir(S_vector(0.0f, 1.0f, 0.0f), 0.0f);
    const S_vector &at = control->GetHighlightFrame()->GetWorldPos();
    copy->SetPos(S_vector(at.x, at.y, at.z - DRAG_LIFT));
    copy->LinkTo(self->m_scene->GetPrimarySector(), 1);
    copy->SetOn(true);
    copy->Update();
    // From a game type's list (not the picked one): its maps; else the rotation's.
    S_MenuHint &drag = self->m_hint;
    drag.m_unknown04 = (control->GetId() & CHILD_INDEX_MASK) != PICKED_LIST_PART;
    C_MpGameSetup &setup = self->m_mpSettings->m_setup;
    const std::vector<C_MpMap *> &maps = drag.m_unknown04 ? setup.GetCurrentMaps().maps : setup.GetCurrentGroup().maps;
    const auto index = static_cast<uint32_t>(control->GetIndex());
    if (!maps.empty() && index < maps.size()) {
        drag.m_unknown00 = static_cast<int>(index);
        drag.m_frame = copy;
        drag.SetText(maps[index]->name, STYLE_DRAGGED);
        drag.m_on = true;
    }
    return true;
}

bool C_MainMenu::OnMapLineDragMove(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    S_MenuHint &drag = self->m_hint;
    if (!drag.m_frame)
        return false;
    // The copy moved with the cursor (its depth the move's).
    const S_vector &at = drag.m_frame->GetWorldPos();
    S_vector move;
    self->m_cursor->GetMove(&move);
    drag.m_frame->SetPos(S_vector(at.x + move.x, at.y + move.y, 0.0f + move.z));
    drag.m_frame->Update();
    const bool fromList = drag.m_unknown04 != 0;
    S_vector cursor;
    self->m_cursor->GetPosition(&cursor);
    // A picked map over another picked line: moved to its place.
    if (InPickedArea(cursor) && !fromList) {
        C_Control *over = self->FindControl(self->m_cursor->GetHoveredId());
        if (over && (over->GetId() & CHILD_INDEX_MASK) == PICKED_LIST_PART && drag.m_unknown00 != over->GetIndex()) {
            self->m_mpSettings->m_setup.MoveMap(drag.m_unknown00, over->GetIndex());
            drag.m_unknown00 = over->GetIndex();
            self->ShowPickedMaps();
        }
    }
    return true;
}

bool C_MainMenu::OnMapLineDrop(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    S_MenuHint &drag = self->m_hint;
    if (drag.m_frame)
        drag.m_frame->Release();
    const bool fromList = drag.m_unknown04 != 0;
    drag.m_frame = nullptr;
    S_vector cursor;
    self->m_cursor->GetPosition(&cursor);
    const bool inMaps = cursor.x > MAPS_AREA_LEFT && cursor.x < MAPS_AREA_RIGHT && cursor.y < AREA_TOP && cursor.y > AREA_BOTTOM;
    C_MpGameSetup &setup = self->m_mpSettings->m_setup;
    if (inMaps && !fromList) {
        // A picked map dropped over the lists: taken off.
        setup.RemoveMap(drag.m_unknown00);
    } else if (InPickedArea(cursor) && fromList) {
        // A list's map dropped over the picked ones: added last, then moved to the line under the cursor.
        setup.AddMap(drag.m_unknown00);
        drag.m_unknown00 = static_cast<int>(setup.GetCurrentGroup().maps.size()) - 1;
        C_Control *over = self->FindControl(self->m_cursor->GetHoveredId());
        if (over && (over->GetId() & CHILD_INDEX_MASK) == PICKED_LIST_PART && drag.m_unknown00 != over->GetIndex()) {
            setup.MoveMap(drag.m_unknown00, over->GetIndex());
            drag.m_unknown00 = over->GetIndex();
            self->ShowPickedMaps();
        }
    }
    drag.Reset();
    self->ShowPickedMaps();
    self->RefreshStartButton();
    return true;
}

// ---- the hosted session set up from the create server screen (part 9h-xvii) -------------------------------

namespace {

// The session's names: the server's (first 100 bytes) and the host player's (the next 260).
constexpr size_t SESSION_NAME_SIZE = 100, SESSION_PLAYER_SIZE = 260;
// A non-cooperative game's cooperative rules.
constexpr int DEFAULT_COOP_DIFFICULTY = 3, DEFAULT_COOP_LIVES = -1;

} // namespace

void C_MainMenu::SetUpHostedSession()
{
    S_MultiplayerSettings *session = g_mpSettings;
    session->Reset();
    session->sessionType = SESSION_HOSTING;
    // (Fix: the names cut to their fields; the original copies them unbounded.)
    char names[SESSION_NAME_SIZE + SESSION_PLAYER_SIZE] = {};
    std::strncpy(names, m_mpSettings->m_setup.serverName.c_str(), SESSION_NAME_SIZE - 1);
    std::strncpy(names + SESSION_NAME_SIZE, m_profileName.c_str(), SESSION_PLAYER_SIZE - 1);
    std::memcpy(session->sessionName, names, sizeof names);
    session->gameType = GetControlValue(CREATE_STYLE);
    session->unknown174 = GetControlValue(CREATE_INTERNET) != 0;
    session->dedicated = GetControlValue(CREATE_DEDICATED) != 0;
    if (session->gameType == GAME_TYPE_COOPERATIVE) {
        session->coopDifficulty = GetControlValue(ROW_DIFFICULTY) + 1;
        session->coopLives = GetControlValue(ROW_LIVES);
        session->teamLives = GetControlValue(ROW_TEAM_LIVES);
    } else {
        session->coopDifficulty = DEFAULT_COOP_DIFFICULTY;
        session->coopLives = DEFAULT_COOP_LIVES;
        session->teamLives = 0;
    }
    session->maxClients = GetControlValue(ROW_PLAYERS);
    session->pointLimit = GetControlValue(ROW_POINT_LIMIT);
    session->roundLimit = GetControlValue(ROW_ROUND_LIMIT);
    session->roundCount = GetControlValue(ROW_ROUND_COUNT);
    session->warmup = GetControlValue(ROW_WARMUP);
    session->respawnTime = GetControlValue(ROW_RESPAWN_TIME);
    session->spawnProtection = GetControlValue(ROW_SPAWN_PROTECTION);
    session->inverseDamage = GetControlValue(ROW_INVERSE_DAMAGE);
    session->allowRespawn = GetControlValue(ROW_ALLOW_RESPAWN);
    session->friendlyFire = GetControlValue(ROW_FRIENDLY_FIRE);
    session->autoTeamBalance = GetControlValue(ROW_TEAM_BALANCE);
    session->thirdPersonView = GetControlValue(ROW_THIRD_PERSON);
    session->allowCrosshair = GetControlValue(ROW_CROSSHAIR);
    session->password = GetEditText(CREATE_PASSWORD);
    session->port = GetControlValue(CREATE_PORT);
    session->unknown178 = GetControlValue(CREATE_VOICE);
    // The rotation's maps, copied.
    for (const C_MpMap *map : m_mpSettings->m_setup.GetCurrentGroup().maps)
        session->maps.push_back(new C_MpMap(*map));
}

// ---- the connect screen (part 9h-xviii) -------------------------------------------------------------------

namespace {

// The connect screen's console text; its style's description.
constexpr uint32_t CONNECT_TEXT = static_cast<uint32_t>(MAIN_SCREEN_CONNECT) << SCREEN_INDEX_SHIFT | 0x100000;
const S_TextStyleDesc CONNECT_STYLE_DESC = {2, 0xFF000000, 0.035f, 0.0f, -1.0f, -1.0f, 0.0f, 0.0f, 0, 1, 3, 0, 1, 0};
// (Its OK posts Escape: OnConnectMessage cancels.) The network handler's messages when it ends.
constexpr uint32_t MAIN_MSG_28 = 0x2000028, MAIN_MSG_SERVER_STARTED = 0x2000069;
// The connection's states (m_connectState): start, connect, joining, host, hosted, done, failed, the dedicated
// server's host, hosted.
enum : int {
    CONNECT_STATE_START = 0, CONNECT_STATE_CONNECT = 1, CONNECT_STATE_JOINING = 2, CONNECT_STATE_HOST = 3,
    CONNECT_STATE_HOSTED = 4, CONNECT_STATE_DONE = 5, CONNECT_STATE_FAILED = 6, CONNECT_STATE_HOST_DEDICATED = 7,
    CONNECT_STATE_DEDICATED_HOSTED = 8
};
// The waits (ms): a step, an error, the host's start, a failure shown.
constexpr int CONNECT_WAIT_STEP = 300, CONNECT_WAIT_ERROR = 1000, CONNECT_WAIT_HOST = 1500, CONNECT_WAIT_FAILED = 2500;
// The lines (the session menu's console's).
constexpr uint32_t TEXT_CREATING_SERVER = 0x91B, TEXT_CREATING_CLIENT = 0x91C, TEXT_CONNECTING = 0x91D,
                   TEXT_CONNECT_ERROR = 0x91E, TEXT_CONNECTION_LOST = 0x91F, TEXT_HOST_FAILED = 0x920,
                   TEXT_CONNECT_ESCAPE = 0x921, TEXT_SERVER_CREATED = 0x922, TEXT_CONNECTED = 0x923,
                   TEXT_LOADING = 0x924, TEXT_SERVER_FULL = 0x925, TEXT_FULL_ESCAPE = 0x926, TEXT_BAD_PASSWORD = 0x927,
                   TEXT_REFUSED_ESCAPE = 0x928, TEXT_BAD_CD_KEY = 0x929, TEXT_BAD_VERSION = 0x92A,
                   TEXT_JOIN_REFUSED_6 = 0x22E9, TEXT_JOIN_REFUSED_8 = 0x1CD4, TEXT_CONNECT_OK = 0x7D8;
// DirectPlay's application and the session's two fields (the session menu's).
constexpr uint32_t CONNECT_APPLICATION_GUID[4] = {0xEBFE7BA0, 0x11D2628D, 0x60000FAE, 0x1114B097};
constexpr int16_t CONNECT_SESSION_15C = 100, CONNECT_SESSION_15E = 2000;

void AddConnectLine(uint32_t text)
{
    PostTo(CONNECT_TEXT, CONTROL_MSG_ADD_TEXT_ID, static_cast<uint32_t>(g_connectStyle), text);
}

} // namespace

int g_connectStyle = -1;

bool C_MainMenu::DescribeConnectScreen(S_ScreenDesc *desc, I3D_frame *model)
{
    model->SetPos(QUIT_MODEL_POS);
    const auto self = reinterpret_cast<uintptr_t>(this);
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SCREEN_TICK, self, Callback(&OnConnectTick));
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_HIDDEN, self, Callback(&OnConnectHidden));
    desc->AddControl(CONTROL_LABEL, "text");
    AddDescMessage(desc->AddControl(CONTROL_BUTTON, "byes*"), 0, CONTROL_MSG_HIDE, 0);
    AddDescMessage(desc->AddControl(CONTROL_BUTTON, "bno*"), 0, CONTROL_MSG_HIDE, 0);
    AddDescMessage(AddButton(desc, "bok", TEXT_CONNECT_OK), 0, FROM_SCREEN | MENU_MSG_ESCAPE, 0);
    g_connectStyle = CreateTextStyle(CONNECT_STYLE_DESC);
    return true;
}

bool C_MainMenu::OnConnectHidden(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    PostTo(CONNECT_TEXT, CONTROL_MSG_CLEAR, 0);
    static_cast<C_MainMenu *>(menu)->m_connectWait = 0;
    return true;
}

bool C_MainMenu::OnConnectTick(void *menu, void *, C_Control *control, uint32_t, uintptr_t value)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if ((control->GetId() >> SCREEN_INDEX_SHIFT & SCREEN_INDEX_MASK) != MAIN_SCREEN_CONNECT || !control->IsShown())
        return false;
    if (self->m_connectWait > 0) {
        self->m_connectWait -= static_cast<int>(value);
        return true;
    }
    S_MultiplayerSettings *settings = g_mpSettings;
    // A failure: its two lines, shown a while before the escape.
    const auto fail = [self](uint32_t first, uint32_t second) {
        AddConnectLine(first);
        AddConnectLine(second);
        self->m_connectWait = CONNECT_WAIT_FAILED;
        self->m_connectState = CONNECT_STATE_FAILED;
        return true;
    };
    switch (self->m_connectState) {
    case CONNECT_STATE_START:
        g_gameProfile.m_missionSquad->Clear();
        g_gameProfile.m_humanStore->Reload();
        PostTo(CONNECT_TEXT, CONTROL_MSG_CLEAR, 0);
        if (settings->sessionType == SESSION_HOSTING) {
            AddConnectLine(TEXT_CREATING_SERVER);
            self->m_connectWait = CONNECT_WAIT_HOST;
            self->m_connectState = settings->dedicated ? CONNECT_STATE_HOST_DEDICATED : CONNECT_STATE_HOST;
        } else if (settings->sessionType == SESSION_JOINING) {
            AddConnectLine(TEXT_CREATING_CLIENT);
            AddConnectLine(TEXT_CONNECTING);
            self->m_connectWait = CONNECT_WAIT_STEP;
            self->m_connectState = CONNECT_STATE_CONNECT;
        } else {
            AddConnectLine(TEXT_CONNECT_ERROR);
            AddConnectLine(TEXT_CONNECTION_LOST);
            self->m_connectWait = CONNECT_WAIT_ERROR;
            self->m_connectState = CONNECT_STATE_FAILED;
        }
        return true;
    case CONNECT_STATE_CONNECT:
        g_netGame.Connect(reinterpret_cast<S_ServerEntry *>(settings->unknown17C));
        self->m_connectState = CONNECT_STATE_JOINING;
        return true;
    case CONNECT_STATE_JOINING:
        switch (g_netGame.GetJoinStatus()) {
        case NET_JOIN_CONNECTED:
            AddConnectLine(TEXT_CONNECTED);
            AddConnectLine(TEXT_LOADING);
            self->m_connectWait = CONNECT_WAIT_STEP;
            self->m_connectState = CONNECT_STATE_DONE;
            return true;
        case NET_JOIN_FULL: return fail(TEXT_SERVER_FULL, TEXT_FULL_ESCAPE);
        case NET_JOIN_BAD_PASSWORD: return fail(TEXT_BAD_PASSWORD, TEXT_REFUSED_ESCAPE);
        case NET_JOIN_BAD_CD_KEY: return fail(TEXT_BAD_CD_KEY, TEXT_REFUSED_ESCAPE);
        case 6: return fail(TEXT_JOIN_REFUSED_6, TEXT_REFUSED_ESCAPE);
        case NET_JOIN_BAD_VERSION: return fail(TEXT_BAD_VERSION, TEXT_REFUSED_ESCAPE);
        case 8: return fail(TEXT_JOIN_REFUSED_8, TEXT_REFUSED_ESCAPE);
        default: return true;
        }
    case CONNECT_STATE_HOST: {
        S_NetSessionDesc desc;
        static_assert(sizeof desc == sizeof settings->sessionName, "the session's name");
        std::memcpy(&desc, settings->sessionName, sizeof desc);
        std::memcpy(desc.serviceProvider, CONNECT_APPLICATION_GUID, sizeof desc.serviceProvider);
        desc.unknown15C = CONNECT_SESSION_15C;
        desc.unknown15E = CONNECT_SESSION_15E;
        if (g_netGame.Host(desc, self->m_openFirewall) < 0)
            return fail(TEXT_HOST_FAILED, TEXT_CONNECT_ESCAPE);
        AddConnectLine(TEXT_SERVER_CREATED);
        self->m_connectWait = CONNECT_WAIT_STEP;
        self->m_connectState = CONNECT_STATE_HOSTED;
        return true;
    }
    case CONNECT_STATE_HOST_DEDICATED:
        if (!g_netGame.HostDedicated(self->m_openFirewall))
            return fail(TEXT_HOST_FAILED, TEXT_CONNECT_ESCAPE);
        AddConnectLine(TEXT_SERVER_CREATED);
        self->m_connectState = CONNECT_STATE_DEDICATED_HOSTED;
        self->m_connectWait = CONNECT_WAIT_STEP;
        return true;
    case CONNECT_STATE_HOSTED:
        Post(MAIN_MSG_SERVER_STARTED, 0);
        self->m_connectState = CONNECT_STATE_DONE;
        return true;
    case CONNECT_STATE_DEDICATED_HOSTED:
        Post(MENU_MSG_QUIT, 0);
        self->m_connectState = CONNECT_STATE_DONE;
        return true;
    default:
        return true;
    }
}

bool C_MainMenu::OnConnectMessage(S_ControlMessage *message)
{
    if ((message->id & CONTROL_MSG_MASK) != MENU_MSG_ESCAPE || g_menuScreens.empty())
        return false;
    // (Cancelled on the connect screen: closed, the network handler told, the create server screen's start.)
    if ((g_menuScreens.back()->GetId() >> SCREEN_INDEX_SHIFT & SCREEN_INDEX_MASK) != MAIN_SCREEN_CONNECT)
        return false;
    Post(MENU_MSG_CLOSE_POPUP, 0);
    Post(MAIN_MSG_28, 0);
    RefreshStartButton();
    return true;
}

// ---- the browser's description, list and sorting (part 9h-xix) --------------------------------------------

namespace {

constexpr int CONTROL_TOGGLE_BUTTON = 0xA, CONTROL_SERVER_LIST = 0x18;
// The browser's controls (screen 8's; their order in its description).
constexpr uint32_t BROWSER_SCREEN = static_cast<uint32_t>(MAIN_SCREEN_BROWSER) << SCREEN_INDEX_SHIFT;
constexpr uint32_t BROWSER_ARROWS = BROWSER_SCREEN | 0x200000, BROWSER_FIRST_HEADER = BROWSER_SCREEN | 0x300000,
                   BROWSER_SCROLL = BROWSER_SCREEN | 0x800000, BROWSER_LIST = BROWSER_SCREEN | 0x900000,
                   BROWSER_JOIN = BROWSER_SCREEN | 0xE00000, BROWSER_GAME_INFO = BROWSER_SCREEN | 0x1000000,
                   BROWSER_ONLINE = BROWSER_SCREEN | 0x1500000, BROWSER_FAVORITE = BROWSER_SCREEN | 0x1600000;
// The list's header buttons (the sort keys 1 .. 5 in order) and their texts.
const struct {
    const char *name;
    uint32_t text;
} BROWSER_HEADERS[] = {{"bhost name", 0x8FE}, {"bmap", 0x8FF}, {"bstyle", 0x900}, {"bping", 0x901}, {"bplayers/max", 0x902}};
constexpr uint32_t SORT_KEY_MASK = 7, SORT_TOGGLE = 0xC0;
// The list's rows: the template "sever00" and its copies "Server1" .. "Server11".
constexpr int SERVER_ROWS = 12;
// The online line's style, its text (" players online").
constexpr uint32_t STYLE_ONLINE = 9, TEXT_PLAYERS_ONLINE = 0x22AE;

} // namespace

bool C_MainMenu::DescribeBrowserScreen(S_ScreenDesc *desc, I3D_frame *model)
{
    const auto self = reinterpret_cast<uintptr_t>(this);
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SCREEN_TICK, self, Callback(&OnBrowserTick));
    AddScreenMessage(desc, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_SHOWN, self, Callback(&OnBrowserShown));
    AddText(desc, "text_screen", STYLE_TITLE, 0x8FD);
    AddDescMessage(desc->AddControl(CONTROL_TOGGLE_BUTTON, "barrows"), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CHANGED,
                   self, Callback(&OnServerSort));
    for (const auto &header : BROWSER_HEADERS)
        AddDescMessage(AddButton(desc, header.name, header.text), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                       Callback(&OnServerSort));
    // (Its result unchecked: no list leaves the controls after it their places.)
    DescribeServerList(desc, model);
    AddDescMessage(AddButton(desc, "brestore list", 0x915), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnRestoreList));
    AddDescMessage(AddButton(desc, "brefresh list", 0x917), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnRefreshList));
    S_ControlDesc *address = AddButton(desc, "benter server ip", 0x904);
    AddDescMessage(address, 0, FROM_SCREEN | MENU_MSG_OPEN_POPUP, MAIN_SCREEN_ADD_SERVER);
    AddDescMessage(address, 0, CONTROL_MSG_DEACTIVATE, 0);
    S_ControlDesc *filters = AddButton(desc, "bserver filters", 0x905);
    AddDescMessage(filters, 0, FROM_SCREEN | MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_FILTERS);
    AddDescMessage(filters, 0, FROM_SCREEN | MAIN_MSG_28, 0);
    S_ControlDesc *join = AddButton(desc, "bjoin game", 0x906);
    AddDescMessage(join, 0, FROM_SCREEN | MAIN_MSG_28, 0);
    AddDescMessage(join, 0, FROM_SCREEN | MAIN_MSG_9B, 0);
    AddDescMessage(join, 0, FROM_SCREEN | MAIN_MSG_JOIN_SERVER, 0);
    AddDescMessage(join, 0, CONTROL_MSG_DEACTIVATE, 0);
    S_ControlDesc *create = AddButton(desc, "bcreate server", 0x907);
    AddDescMessage(create, 0, FROM_SCREEN | MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_CREATE_SERVER);
    AddDescMessage(create, 0, FROM_SCREEN | MAIN_MSG_28, 0);
    S_ControlDesc *info = AddButton(desc, "bview game info", 0x908);
    AddDescMessage(info, 0, FROM_SCREEN | MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_GAME_INFO);
    AddDescMessage(info, 0, CONTROL_MSG_DEACTIVATE, 0);
    S_ControlDesc *back = AddButton(desc, "bback", 0x909);
    AddDescMessage(back, 0, FROM_SCREEN | MAIN_MSG_28, 0);
    AddDescMessage(back, 0, FROM_SCREEN | MAIN_MSG_9B, 0);
    AddDescMessage(back, BROWSER_LIST, FROM_SCREEN | CONTROL_MSG_CLEAR, 0);
    AddDescMessage(back, 0, FROM_SCREEN | MENU_MSG_BACK, 0);
    AddText(desc, "text_h&dversion", STYLE_VERSION, TEXT_VERSION);
    desc->AddControl(CONTROL_PICTURE, "gamespylogo");
    desc->AddControl(CONTROL_PICTURE, "esrb-US");
    AddText(desc, "text_online", STYLE_VERSION, TEXT_VERSION);
    AddDescMessage(AddButton(desc, "badd/remove", 0x4E86), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnFavoriteToggle));
    AddDescMessage(AddButton(desc, "bfavorites", 0x4E84), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnFavorites));
    return true;
}

bool C_MainMenu::DescribeServerList(S_ScreenDesc *desc, I3D_frame *model)
{
    I3D_frame *group = AddFrame(C_str("GB_ServerList"), FRAME_DUMMY, model, S_vector(0.0f, 0.0f, 0.0f));
    I3D_frame *row = model->FindChildFrame("sever00", FRAME_MASK_DUMMY);
    if (!row || !group)
        return false;
    row->LinkTo(group, 1);
    row->SetOn(false);
    row->Update();
    group->SetOn(true);
    group->Update();
    for (int i = 1; i < SERVER_ROWS; ++i) {
        I3D_frame *copy = CloneFrame(C_fstr("Server%d", i), group, row);
        copy->SetOn(false);
        copy->Update();
    }
    AddDescMessage(desc->AddControl(CONTROL_SCROLL_BAR, "scroll00"), 0, CONTROL_MSG_SET_VALUE, BROWSER_LIST);
    S_ControlDesc *list = desc->AddControl(CONTROL_SERVER_LIST, "GB_ServerList");
    AddDescMessage(list, 0, CONTROL_MSG_SET_VALUE, BROWSER_SCROLL);
    const auto self = reinterpret_cast<uintptr_t>(this);
    AddDescMessage(list, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_PICKED, self, Callback(&OnServerPicked));
    AddDescMessage(list, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_13, self, Callback(&OnServerJoin));
    AddDescMessage(list, 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CHANGED, self, Callback(&OnServerCountChanged));
    return true;
}

bool C_MainMenu::OnBrowserShown(void *, void *, C_Control *, uint32_t, uintptr_t)
{
    g_gameProfile.m_playMode->singleMission = -1;
    return true;
}

bool C_MainMenu::OnServerSort(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    if (!control)
        return false;
    auto *self = static_cast<C_MainMenu *>(menu);
    const uint32_t id = control->GetId();
    S_ControlMessage sort;
    sort.target = BROWSER_LIST;
    sort.id = CONTROL_MSG_GET_SORT;
    self->HandleMessage(&sort);
    const uint32_t key = sort.value & SORT_KEY_MASK;
    S_ControlMessage arrows;
    arrows.target = BROWSER_ARROWS;
    arrows.id = CONTROL_MSG_GET_CHECKED;
    self->HandleMessage(&arrows);
    // The arrows: the direction toggled; a header: its key (already the key: the arrows flipped, which sorts).
    if (id == BROWSER_ARROWS) {
        PostTo(BROWSER_LIST, CONTROL_MSG_SORT, SORT_TOGGLE);
        return true;
    }
    for (uint32_t i = 0; i < sizeof BROWSER_HEADERS / sizeof *BROWSER_HEADERS; ++i) {
        if (id != BROWSER_FIRST_HEADER + i * CONTROL_INDEX_STEP)
            continue;
        if (key == i + 1)
            PostTo(BROWSER_ARROWS, CONTROL_MSG_SET_CHECKED, arrows.value == 0);
        else
            PostTo(BROWSER_LIST, CONTROL_MSG_SORT, i + 1);
        return true;
    }
    return false;
}

void __fastcall C_MainMenu::IgnoreServer(S_ServerEntry *) {}

bool C_MainMenu::OnServerPicked(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    S_ControlMessage ask;
    ask.id = CONTROL_MSG_GET_SELECTED;
    control->HandleMessage(&ask);
    self->m_server = reinterpret_cast<S_ServerEntry *>(ask.value2);
    if (!self->m_server)
        return true;
    g_netGame.PingServer(&IgnoreServer, self->m_server);
    PostTo(BROWSER_JOIN, CONTROL_MSG_ACTIVATE, 0);
    PostTo(BROWSER_GAME_INFO, CONTROL_MSG_ACTIVATE, 0);
    if (g_mpSettings->unknown174 == LISTING_INTERNET)
        PostTo(BROWSER_FAVORITE, CONTROL_MSG_ACTIVATE, 0);
    return true;
}

bool C_MainMenu::OnServerJoin(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    if (static_cast<C_MainMenu *>(menu)->m_server) {
        Post(MAIN_MSG_28, 0);
        Post(MAIN_MSG_9B, 0);
        Post(MAIN_MSG_JOIN_SERVER, 0);
    }
    return true;
}

bool C_MainMenu::OnServerCountChanged(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    S_ControlMessage ask;
    ask.target = BROWSER_LIST;
    ask.id = CONTROL_MSG_GET_ENTRY_COUNT;
    self->HandleMessage(&ask);
    C_MpMenuSettings *settings = self->m_mpSettings;
    settings->CountServers();
    const C_str online = g_texts.Get(TEXT_PLAYERS_ONLINE);
    PostText(BROWSER_ONLINE, CONTROL_MSG_SET_TEXT, STYLE_ONLINE,
             C_fstr("%d/%d ----- %d %s", static_cast<int>(ask.value), settings->m_serverCount, settings->m_playerCount,
                    online.c_str()));
    return true;
}

// ---- the browser's searches, the servers found, the favourites (part 9h-xx) -------------------------------

namespace {

// The browser's states (m_step): idle; pinging the list ("REFRESH LIST"), only the reachable ones listed;
// searching the LAN ("UPDATE LIST"); the list shown again.
enum : int {
    BROWSER_IDLE = 0, BROWSER_PINGING = 4, BROWSER_SEARCHING = 5, BROWSER_RELIST = 6, BROWSER_PINGING_REACHABLE = 9
};
// The browser's other controls.
constexpr uint32_t BROWSER_RESTORE = BROWSER_SCREEN | 0xA00000, BROWSER_REFRESH = BROWSER_SCREEN | 0xB00000,
                   BROWSER_FILTERS = BROWSER_SCREEN | 0xD00000, BROWSER_FAVORITES = BROWSER_SCREEN | 0x1700000;
// The buttons' texts: "REFRESH LIST" / its "STOP", "UPDATE LIST" / its "STOP"; the favourites' (the list's
// switch, add / remove).
constexpr uint32_t TEXT_RESTORE = 0x915, TEXT_STOP_RESTORE = 0x916, TEXT_REFRESH = 0x917, TEXT_STOP_REFRESH = 0x918,
                   TEXT_FAVORITES = 0x4E84, TEXT_ALL_SERVERS = 0x4E85, TEXT_ADD_FAVORITE = 0x4E86,
                   TEXT_REMOVE_FAVORITE = 0x4E87;
// The network handler's: the LAN searched, the list pinged.
constexpr uint32_t MAIN_MSG_SEARCH_LAN = 0x2000027, MAIN_MSG_PING_LIST = 0x2000098;
// A search's length, the list sorted again every, the network polled every (ms).
constexpr int SEARCH_TIME = 15000, SORT_TIME = 1000, NET_POLL_TIME = 10;
// A ping not answered.
constexpr uint32_t PING_NONE = 9999;
// The settings' lists: the servers found, the favourites.
constexpr int SERVER_LIST_FOUND = 1, SERVER_LIST_FAVORITES = 2;
// LAN games (g_mpSettings->unknown174).
constexpr int LISTING_LAN = 0;

} // namespace

int g_netPollTime = 15;

void C_MainMenu::AddServerLine(S_ServerEntry *server, int)
{
    const C_MpMenuSettings *settings = m_mpSettings;
    // (Only the servers found are filtered, not the favourites.)
    if (settings->m_listKind == SERVER_LIST_FOUND) {
        const S_ServerFilter &filter = settings->m_filter;
        if (filter.hideUnreachable && server->ping >= PING_NONE)
            return;
        if (filter.maxPing > 0 && static_cast<uint32_t>(filter.maxPing) < server->ping)
            return;
        if (filter.gameType != -1 && server->gameType != filter.gameType)
            return;
        if (filter.hideEmpty && server->players == 0)
            return;
        if (filter.hideFull && server->players == server->maxPlayers)
            return;
        if (filter.dedicatedOnly && !server->dedicated)
            return;
        if (filter.noPassword && server->password)
            return;
        if (filter.sameVersion && (server->versionMajor != g_versionMajor || server->versionMinor != g_versionMinor))
            return;
    }
    PostTo(BROWSER_LIST, CONTROL_MSG_ADD_ENTRY, 0, reinterpret_cast<uintptr_t>(server));
}

void C_MainMenu::AddFoundServer(S_ServerEntry *server)
{
    EnterCriticalSection(&m_foundLock);
    m_foundServers.push_back(server);
    LeaveCriticalSection(&m_foundLock);
}

void __fastcall C_MainMenu::OnServerFound(S_ServerEntry *server)
{
    // (The net thread's: kept only while the main menu runs and no password was asked.)
    if (g_menuState && g_menuState->GetTypeId() == GAME_STATE_TYPE_MAIN_MENU && !g_sessionPasswordSet)
        static_cast<C_MainMenu *>(g_menuState)->AddFoundServer(server);
}

void C_MainMenu::ListFoundServers()
{
    EnterCriticalSection(&m_foundLock);
    bool refresh = false;
    while (!m_foundServers.empty()) {
        S_ServerEntry *server = m_foundServers.back();
        m_foundServers.pop_back();
        // A LAN's answers: one server an address (another answer dropped, unless listed).
        if (g_mpSettings->unknown174 == LISTING_LAN) {
            const std::vector<S_ServerEntry *> &list = m_mpSettings->GetList(0);
            bool known = false;
            for (size_t i = 0; i < list.size(); ++i) {
                if (list[i]->address == server->address) {
                    known = true;
                    break;
                }
            }
            if (known) {
                if (!m_mpSettings->IsInFirstList(server))
                    delete server;
                continue;
            }
        }
        if (m_step == BROWSER_SEARCHING) {
            // Searching: a new server listed (the search's time again).
            m_searchTime = 0;
            if (!m_mpSettings->IsInFirstList(server)) {
                m_mpSettings->GetList(0).push_back(server);
                AddServerLine(server);
            }
        } else if (m_mpSettings->IsInFirstList(server)) {
            // Pinging: a listed server answered (its line shown again).
            refresh = true;
        }
    }
    LeaveCriticalSection(&m_foundLock);
    if (refresh)
        PostTo(BROWSER_LIST, CONTROL_MSG_REFRESH, 0);
}

bool C_MainMenu::OnBrowserTick(void *menu, void *, C_Control *, uint32_t, uintptr_t value)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    const int step = self->m_step;
    if (step != BROWSER_PINGING && step != BROWSER_PINGING_REACHABLE && step != BROWSER_SEARCHING &&
        step != BROWSER_RELIST)
        return true;
    S_ControlMessage message;
    message.target = BROWSER_LIST;
    if (step == BROWSER_RELIST) {
        // The list shown again: its lines (filtered) from the list shown.
        message.id = CONTROL_MSG_CLEAR;
        self->HandleMessage(&message);
        const std::vector<S_ServerEntry *> &list = self->m_mpSettings->GetList(0);
        for (size_t i = 0; i < list.size(); ++i)
            self->AddServerLine(list[i]);
        S_ControlMessage refresh;
        refresh.target = BROWSER_LIST;
        refresh.id = CONTROL_MSG_REFRESH;
        self->HandleMessage(&refresh);
        self->m_step = BROWSER_IDLE;
        return true;
    }
    if (step == BROWSER_PINGING_REACHABLE) {
        // The servers answering listed (once each; the search's time again).
        const std::vector<S_ServerEntry *> &list = self->m_mpSettings->GetList(0);
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i]->ping < PING_NONE && !list[i]->listed) {
                self->m_searchTime = 0;
                list[i]->listed = true;
                self->AddServerLine(list[i]);
            }
        }
        if (self->m_searchTime == 0) {
            message.id = CONTROL_MSG_REFRESH;
            self->HandleMessage(&message);
        }
    } else {
        self->ListFoundServers();
    }
    const auto time = static_cast<int>(value);
    self->m_searchTime += time;
    self->m_sortTime += time;
    // Nothing new for a while: the search stopped (its button's).
    if (self->m_searchTime > SEARCH_TIME) {
        if (self->m_step == BROWSER_PINGING || self->m_step == BROWSER_PINGING_REACHABLE)
            OnRestoreList(menu, nullptr, nullptr, 0, 0);
        else if (self->m_step == BROWSER_SEARCHING)
            OnRefreshList(menu, nullptr, nullptr, 0, 0);
    }
    if (self->m_sortTime > SORT_TIME) {
        PostTo(BROWSER_LIST, CONTROL_MSG_SORT, 0);
        self->m_sortTime = 0;
    }
    g_netPollTime += time;
    if (g_netPollTime > NET_POLL_TIME) {
        g_netGame.PollSearch();
        g_netPollTime = 0;
    }
    return true;
}

bool C_MainMenu::OnRestoreList(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (self->m_step == BROWSER_IDLE) {
        // Started: the list's servers not answered yet, nothing picked; with the unreachable ones hidden the
        // list emptied (each listed when it answers); the buttons off, "STOP"; the list pinged.
        self->m_searchTime = 0;
        self->m_mpSettings->ResetServers();
        self->m_server = nullptr;
        if (!self->m_mpSettings->m_filter.hideUnreachable) {
            self->m_step = BROWSER_PINGING;
        } else {
            PostTo(BROWSER_LIST, CONTROL_MSG_CLEAR, 0);
            self->m_step = BROWSER_PINGING_REACHABLE;
        }
        PostTo(BROWSER_JOIN, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(BROWSER_GAME_INFO, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(BROWSER_FAVORITE, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(BROWSER_LIST, CONTROL_MSG_REFRESH, 0);
        PostTo(BROWSER_REFRESH, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(BROWSER_RESTORE, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_STOP_RESTORE);
        Post(MAIN_MSG_PING_LIST, 0);
    } else if (self->m_step == BROWSER_PINGING || self->m_step == BROWSER_PINGING_REACHABLE) {
        // Stopped: sorted again, its text back, the LAN's button on (the servers found shown).
        Post(MAIN_MSG_28, 0);
        PostTo(BROWSER_LIST, CONTROL_MSG_SORT, 0);
        PostTo(BROWSER_RESTORE, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_RESTORE);
        if (self->m_mpSettings->m_listKind == SERVER_LIST_FOUND)
            PostTo(BROWSER_REFRESH, CONTROL_MSG_ACTIVATE, 0);
        self->m_step = BROWSER_IDLE;
    }
    return true;
}

bool C_MainMenu::OnRefreshList(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (self->m_step == BROWSER_IDLE) {
        // Started: nothing picked, the servers found and listed dropped; the buttons off, the list emptied,
        // "STOP"; the LAN searched.
        self->m_searchTime = 0;
        self->m_server = nullptr;
        self->DrainFoundServers();
        self->m_mpSettings->ClearServers();
        PostTo(BROWSER_JOIN, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(BROWSER_GAME_INFO, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(BROWSER_FAVORITE, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(BROWSER_LIST, CONTROL_MSG_CLEAR, 0);
        PostTo(BROWSER_RESTORE, CONTROL_MSG_DEACTIVATE, 0);
        PostTo(BROWSER_REFRESH, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_STOP_REFRESH);
        Post(MAIN_MSG_SEARCH_LAN, 0);
        self->m_step = BROWSER_SEARCHING;
    } else if (self->m_step == BROWSER_SEARCHING) {
        // Stopped: sorted again, its text back; listing the Internet's: the ping's button on.
        Post(MAIN_MSG_28, 0);
        PostTo(BROWSER_LIST, CONTROL_MSG_SORT, 0);
        PostTo(BROWSER_REFRESH, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, TEXT_REFRESH);
        if (g_mpSettings->unknown174 == LISTING_INTERNET)
            PostTo(BROWSER_RESTORE, CONTROL_MSG_ACTIVATE, 0);
        self->m_step = BROWSER_IDLE;
    }
    return true;
}

bool C_MainMenu::OnFavoriteToggle(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    if (!self->m_server)
        return false;
    C_MpMenuSettings *settings = self->m_mpSettings;
    if (settings->m_listKind == SERVER_LIST_FOUND) {
        // The servers found: a copy of the server picked added to the favourites.
        settings->GetList(SERVER_LIST_FAVORITES).push_back(new S_ServerEntry(*self->m_server));
    } else if (settings->m_listKind == SERVER_LIST_FAVORITES) {
        // The favourites: the server picked removed (the last copy), deleted; the button off, the list again.
        std::vector<S_ServerEntry *> &list = settings->GetList(0);
        for (size_t i = list.size(); i-- > 0;) {
            if (list[i] == self->m_server) {
                self->m_server = nullptr;
                delete list[i];
                list.erase(list.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        PostTo(BROWSER_FAVORITE, CONTROL_MSG_DEACTIVATE, 0);
        self->m_step = BROWSER_RELIST;
    }
    return true;
}

bool C_MainMenu::OnFavorites(void *menu, void *, C_Control *, uint32_t, uintptr_t)
{
    auto *self = static_cast<C_MainMenu *>(menu);
    C_MpMenuSettings *settings = self->m_mpSettings;
    const int kind = settings->m_listKind;
    if (kind != SERVER_LIST_FOUND && kind != SERVER_LIST_FAVORITES)
        return true;
    // The other list shown: nothing picked, the searches stopped; the search buttons on with the servers found
    // (off with the favourites), the favourite button off, the texts switched; the list again.
    const bool favorites = kind == SERVER_LIST_FOUND;
    self->m_server = nullptr;
    settings->SetListKind(favorites ? SERVER_LIST_FAVORITES : SERVER_LIST_FOUND);
    S_ControlMessage stop;
    stop.id = MAIN_MSG_28;
    self->HandleMessage(&stop);
    const uint32_t buttons = favorites ? CONTROL_MSG_DEACTIVATE : CONTROL_MSG_ACTIVATE;
    PostTo(BROWSER_REFRESH, buttons, 0);
    PostTo(BROWSER_FILTERS, buttons, 0);
    PostTo(BROWSER_FAVORITE, CONTROL_MSG_DEACTIVATE, 0);
    PostTo(BROWSER_FAVORITES, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, favorites ? TEXT_ALL_SERVERS : TEXT_FAVORITES);
    PostTo(BROWSER_FAVORITE, CONTROL_MSG_SET_TEXT_ID, STYLE_BUTTON, favorites ? TEXT_REMOVE_FAVORITE : TEXT_ADD_FAVORITE);
    self->m_step = BROWSER_RELIST;
    return true;
}

// ---- the network handler and the join's password (part 9h-xxi) --------------------------------------------

namespace {

// The firewall's question's answers, then the connection started (the connect screen opened).
constexpr uint32_t MAIN_MSG_CONNECT = 0x20000C9, MAIN_MSG_OPEN_FIREWALL = 0x20000CA, MAIN_MSG_KEEP_FIREWALL = 0x20000CB;
// The firewall's question ("ports not open on your Windows XP Firewall"), its kind.
constexpr uint32_t TEXT_FIREWALL_QUESTION = 0x22EA;
constexpr int QUESTION_YES_NO = 3;
// The browser's title: "MULTIPLAYER GAME - LAN" / "- INTERNET"; its logo.
constexpr uint32_t TEXT_LAN_TITLE = 0x910, TEXT_INTERNET_TITLE = 0x911;
constexpr uint32_t BROWSER_TITLE = BROWSER_SCREEN | 0x100000, BROWSER_ADDRESS = BROWSER_SCREEN | 0xC00000,
                   BROWSER_LOGO = BROWSER_SCREEN | 0x1300000;

// The browser opened for LAN or Internet games: its title, the buttons (the Internet's: the ping, the logo, an
// address, the favourites), the favourite button off.
void OpenBrowser(bool internet)
{
    const uint32_t on = internet ? CONTROL_MSG_ACTIVATE : CONTROL_MSG_DEACTIVATE;
    PostTo(BROWSER_TITLE, CONTROL_MSG_SET_TEXT_ID, STYLE_TITLE, internet ? TEXT_INTERNET_TITLE : TEXT_LAN_TITLE);
    PostTo(BROWSER_RESTORE, on, 0);
    PostTo(BROWSER_LOGO, internet ? CONTROL_MSG_SHOW : CONTROL_MSG_HIDE, 0);
    PostTo(BROWSER_ADDRESS, on, 0);
    PostTo(BROWSER_FAVORITES, on, 0);
    PostTo(BROWSER_FAVORITE, CONTROL_MSG_DEACTIVATE, 0);
    Post(MENU_MSG_OPEN_SCREEN, MAIN_SCREEN_BROWSER);
}

} // namespace

bool C_MainMenu::OnNetworkMessage(S_ControlMessage *message)
{
    switch (message->id & CONTROL_MSG_MASK) {
    case MAIN_MSG_LAN_GAME:
        // LAN games: the settings read, the LAN searched, the browser opened.
        m_mpSettings->Load();
        g_mpSettings->unknown174 = LISTING_LAN;
        m_step = BROWSER_IDLE;
        OnRefreshList(this, nullptr, nullptr, 0, 0);
        OpenBrowser(false);
        return true;
    case MAIN_MSG_INTERNET_GAME:
        // Internet games: the servers listed before and the settings read, the list shown again.
        m_mpSettings->LoadServerList();
        m_mpSettings->Load();
        g_mpSettings->unknown174 = LISTING_INTERNET;
        m_step = BROWSER_RELIST;
        OpenBrowser(true);
        return true;
    case MAIN_MSG_SERVER_STARTED:
        m_state = GAME_STATE_NEXT_MAP;
        return true;
    case MAIN_MSG_9B:
        // Leaving the browser: the Internet's servers kept.
        if (g_mpSettings->unknown174 == LISTING_INTERNET)
            m_mpSettings->SaveServerList();
        return true;
    case MAIN_MSG_START_SERVER:
        // The create server screen's start: the settings saved, the session set up; the firewall asked about
        // when its ports are closed, else the connection started.
        if (!m_startable)
            return true;
        m_startable = false;
        m_openFirewall = false;
        m_mpSettings->Save();
        SetUpHostedSession();
        if (g_netGame.FirewallBlocks(static_cast<uint16_t>(g_mpSettings->port))) {
            ShowMessageId(QUESTION_YES_NO, TEXT_FIREWALL_QUESTION, MAIN_MSG_OPEN_FIREWALL, MAIN_MSG_KEEP_FIREWALL);
            return true;
        }
        Post(MAIN_MSG_CONNECT, 0);
        return true;
    case MAIN_MSG_OPEN_FIREWALL:
        m_openFirewall = true;
        Post(MAIN_MSG_CONNECT, 0);
        return true;
    case MAIN_MSG_KEEP_FIREWALL:
        m_openFirewall = false;
        Post(MAIN_MSG_CONNECT, 0);
        return true;
    case MAIN_MSG_CONNECT:
        m_connectState = 0;
        Post(MENU_MSG_OPEN_POPUP, MAIN_SCREEN_CONNECT);
        return true;
    case MAIN_MSG_JOIN_SERVER: {
        // Joining the server picked (none: nothing): kept as the session's; a password asked for first.
        if (!m_server)
            return true;
        S_MultiplayerSettings *settings = g_mpSettings;
        settings->sessionType = SESSION_JOINING;
        static_assert(sizeof settings->unknown17C == sizeof(S_ServerEntry), "the session's server");
        std::memcpy(settings->unknown17C, m_server, sizeof(S_ServerEntry));
        if (m_server->password) {
            AskJoinPassword();
            return true;
        }
        g_sessionPasswordSet = true;
        m_connectState = 0;
        Post(MENU_MSG_OPEN_POPUP, MAIN_SCREEN_CONNECT);
        return true;
    }
    case MAIN_MSG_SEARCH_LAN:
        DrainFoundServers();
        g_netGame.SearchServers(&OnServerFound);
        return true;
    case MAIN_MSG_PING_LIST:
        DrainFoundServers();
        g_netGame.PingServers(&OnServerFound, m_mpSettings->GetList(0));
        return true;
    case MAIN_MSG_28:
        // The searches stopped (their buttons'); none: the network closed, no password.
        if (m_step == BROWSER_PINGING || m_step == BROWSER_PINGING_REACHABLE) {
            OnRestoreList(this, nullptr, nullptr, 0, 0);
        } else if (m_step == BROWSER_SEARCHING) {
            OnRefreshList(this, nullptr, nullptr, 0, 0);
        } else {
            g_netGame.Close(true);
            g_sessionPasswordSet = false;
        }
        return true;
    case MENU_MSG_ESCAPE:
        // Escape on the browser: the searches stopped, the list emptied, back.
        if (g_menuScreens.empty() ||
            (g_menuScreens.back()->GetId() >> SCREEN_INDEX_SHIFT & SCREEN_INDEX_MASK) != MAIN_SCREEN_BROWSER)
            return false;
        Post(MAIN_MSG_28, 0);
        Post(MAIN_MSG_9B, 0);
        PostTo(BROWSER_LIST, CONTROL_MSG_CLEAR, 0);
        Post(MENU_MSG_BACK, 0);
        return true;
    default:
        return false;
    }
}

void C_MainMenu::AskJoinPassword()
{
    m_step = STEP_SERVER_PASSWORD;
    PostTo(PASSWORD_INPUT, CONTROL_MSG_SET_TEXT_ID, STYLE_PASSWORD_BOX, TEXT_PASSWORD_BOX);
    Post(MENU_MSG_OPEN_POPUP, MAIN_SCREEN_PASSWORD);
    PostTo(PASSWORD_INPUT, CONTROL_MSG_EDIT, 0);
}

// ---- the add server popup (part 9h-xxiii) -----------------------------------------------------------------

namespace {

// The popup's controls (screen 14's): the address, the port, yes, no.
constexpr uint32_t ADD_SERVER_SCREEN = static_cast<uint32_t>(MAIN_SCREEN_ADD_SERVER) << SCREEN_INDEX_SHIFT;
constexpr uint32_t ADD_SERVER_ADDRESS = ADD_SERVER_SCREEN | 0x200000, ADD_SERVER_PORT = ADD_SERVER_SCREEN | 0x300000,
                   ADD_SERVER_YES = ADD_SERVER_SCREEN | 0x400000, ADD_SERVER_NO = ADD_SERVER_SCREEN | 0x500000;
// "ENTER THE IP ADDRESS"; the address box's longest; the boxes' first texts.
constexpr uint32_t TEXT_ENTER_ADDRESS = 0x7E6, ADDRESS_MAX_LENGTH = 0xF;
const char *const DEFAULT_ADDRESS = "255.255.255.255";
const char *const DEFAULT_PORT = "11001";
// A server added by hand: its game type (none), its name and map.
constexpr int GAME_TYPE_UNKNOWN = 4;
const char *const UNKNOWN_SERVER = " ??? ";

// A box's text (its GET_TEXT through the menu).
C_str AskText(C_MainMenu *menu, uint32_t id)
{
    S_ControlMessage ask;
    ask.target = id;
    ask.id = CONTROL_MSG_GET_TEXT;
    menu->HandleMessage(&ask);
    return ask.text;
}

} // namespace

bool C_MainMenu::DescribeAddServerScreen(S_ScreenDesc *desc, I3D_frame *model)
{
    model->SetPos(QUIT_MODEL_POS);
    AddDescMessage(desc->AddControl(CONTROL_TEXT, "text"), 0, CONTROL_MSG_SET_TEXT_ID, STYLE_VALUE, TEXT_ENTER_ADDRESS);
    S_ControlDesc *address = desc->AddControl(CONTROL_EDIT_BOX, "binput01");
    AddDescMessage(address, 0, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, C_str(DEFAULT_ADDRESS));
    AddDescMessage(address, 0, CONTROL_MSG_SET_MAX_LENGTH, ADDRESS_MAX_LENGTH);
    S_ControlDesc *port = desc->AddControl(CONTROL_EDIT_BOX, "binput02");
    AddDescMessage(port, 0, CONTROL_MSG_SET_TEXT, STYLE_BUTTON, C_str(DEFAULT_PORT));
    AddDescMessage(port, 0, CONTROL_MSG_SET_DIGITS_ONLY, 1);
    const auto self = reinterpret_cast<uintptr_t>(this);
    AddDescMessage(AddButton(desc, "byes*", TEXT_YES), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnAddServerButton));
    AddDescMessage(AddButton(desc, "bno*", TEXT_NO), 0, CONTROL_MSG_ADD_CALLBACK, CONTROL_NOTIFY_CLICK, self,
                   Callback(&OnAddServerButton));
    AddDescMessage(desc->AddControl(CONTROL_EDIT_BOX, "binput"), 0, CONTROL_MSG_HIDE, 0);
    return true;
}

bool C_MainMenu::OnAddServerButton(void *menu, void *, C_Control *control, uint32_t, uintptr_t)
{
    if (!control)
        return false;
    auto *self = static_cast<C_MainMenu *>(menu);
    const uint32_t id = control->GetId();
    if (id == ADD_SERVER_YES) {
        // Both boxes filled: a server at the address and port added to the list shown (its line too).
        const C_str address = AskText(self, ADD_SERVER_ADDRESS);
        const C_str port = AskText(self, ADD_SERVER_PORT);
        if (!address.IsEmpty() && !port.IsEmpty()) {
            auto *server = new S_ServerEntry();
            server->Reset();
            server->Reset();
            int a = 0, b = 0, c = 0, d = 0;
            std::sscanf(address.c_str(), "%d.%d.%d.%d", &a, &b, &c, &d);
            // (The first number the lowest byte; the last unmasked, as the original.)
            server->address = ((static_cast<uint32_t>(c) & 0xFF | static_cast<uint32_t>(d) << 8) << 8 |
                               static_cast<uint32_t>(b) & 0xFF) << 8 |
                              static_cast<uint32_t>(a) & 0xFF;
            server->port = std::atoi(port.c_str());
            server->gameType = GAME_TYPE_UNKNOWN;
            server->internet = true;
            std::strcpy(server->name, UNKNOWN_SERVER);
            std::strcpy(server->map, UNKNOWN_SERVER);
            server->versionMinor = g_versionMinor;
            server->versionMajor = g_versionMajor;
            self->m_mpSettings->GetList(0).push_back(server);
            self->AddServerLine(server, 1);
        }
    } else if (id != ADD_SERVER_NO) {
        return false;
    }
    Post(MENU_MSG_CLOSE_POPUP, 0);
    self->m_step = BROWSER_IDLE;
    return true;
}

// Random letters (`minLength`..`maxLength` of them, both under 100, from 65 up over 57 codes); the text is static.
const char *RandomLetters(int minLength, int maxLength)     // 0x00636b80 (DS 0x0066a310)
{
    static char s_text[100];
    if (minLength < 100 && maxLength < 100) {
        const float toUnit = 3.0518509e-05f;              // 1 / RAND_MAX
        const int count = static_cast<int>(static_cast<float>(MsRand()) * toUnit * static_cast<float>(maxLength - minLength) +
                                           static_cast<float>(minLength));
        for (int i = 0; i < count; ++i)
            s_text[i] = static_cast<char>(static_cast<int>(static_cast<float>(MsRand()) * toUnit * 57.0f + 65.0f));
        s_text[count] = 0;
    }
    return s_text;
}
