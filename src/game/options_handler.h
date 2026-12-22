// The options screen's messages, the main menu's and the in-game menu's (0x0C bytes; C_GameMenu
// +0x1EC): opening it (its controls filled from the player's options the first time), saving the
// options, leaving it (not with a function without a key: the key bindings' page showing it).
// Original 0x0061bf00..0x00620e90 (part 9e-viii; 9e-x: the screen's description; 9e-xi: the video,
// sound, game and multiplayer pages; 9e-xii: the controls and keys pages).
#pragma once

#include <cstdint>
#include <string>
#include <initializer_list>
#include <vector>

#include "common/c_str.h"

class C_Control;
class C_Cursor;
class C_MenuState;
class I3D_frame;
struct S_ControlDesc;
struct S_ControlMessage;
struct S_ScreenDesc;
struct S_vector;
namespace settings_keys {
struct S_SettingKey;
}

class C_OptionsHandler {
public:
    explicit C_OptionsHandler(C_MenuState *menu) : m_menu(menu) {}
    C_OptionsHandler(const C_OptionsHandler &) = delete;
    C_OptionsHandler &operator=(const C_OptionsHandler &) = delete;
    // The cursor released.
    ~C_OptionsHandler();                                // 0x0061cfa0 (DS 0x00649ce0) (__fastcall)

    // True: an options message, handled. Escape on the options screen: leaving it; the options
    // saved and applied (with the key bindings changed); the screen opened (the first time its
    // controls filled); leaving: a function without a key asked about, else the pages hidden, the
    // options saved and back; the unbound function's page, group and place shown.
    bool HandleMessage(S_ControlMessage *message);      // 0x0061bf00
    // The options screen's description: its index kept, the player's name shown when the screen is,
    // the screen's texts, a group (a dummy frame "GROptions" under the model, the pages' buttons
    // moved under it) of the pages' buttons (each showing its page; back leaving), the pages'
    // controls, the version's text. False (nothing described) without the group's frame or one of
    // the buttons' frames.
    bool BuildScreen(S_ScreenDesc *desc, I3D_frame *model);   // 0x0061cfc0
    // The controls filled again the next time the screen opens (the main menu's profile picked).
    void RequestFill() { m_fillOnOpen = true; }
    // The screen shown: the player's name (none: its text) on the screen's third control.
    static bool OnShown(void *handler, void *argument, C_Control *control, uint32_t notification,
                        uintptr_t value);                // 0x00620530 (__thiscall)
    // (Port) A choice of a settings.ini row of choices (below): its text and the keys it writes.
    struct S_PortWrite {
        const settings_keys::S_SettingKey *key;
        std::string value;
        bool match;             // false: written, but not looked at to find the choice the file has
    };
    struct S_PortChoice {
        std::string text;
        std::vector<S_PortWrite> writes;
    };

private:
    // The controls of the screen's pages from the player's options.
    void Fill();
    // The key bindings' groups refreshed, the one the group list chooses last; false without the
    // list.
    bool RefreshKeyGroups();                            // 0x00620be0 (__fastcall)
    // The pages: each a group (hidden; shown, the others hidden) of its texts and controls. True.
    // The video page: the model's detail switches' frames named GD00..GD06 first; the gamma, the
    // detail level, the switches (the morphing's inactive in a game; the high models' hidden).
    bool BuildVideoPage(S_ScreenDesc *desc, I3D_frame *model);         // 0x0061dc20 (page 0x600000)
    // The sound and music volumes.
    bool BuildSoundPage(S_ScreenDesc *desc, I3D_frame *model);         // 0x0061e1a0 (0x700000)
    // The controls page (the mouse; the joystick's hidden) and the keys page (0x900000; shown by the
    // controls page's button): the groups' list, its scroll bar, the five groups' key lists (false
    // without the "hkinput" dummy or the "hktext" visual: none), the layouts' buttons.
    bool BuildControlsPage(S_ScreenDesc *desc, I3D_frame *model);      // 0x0061e3f0 (0x800000)
    // A key group's list under `page`: a dummy named `name` under "keysscreen01" (the menu's model)
    // holding a copy of "hkinput" per binding of the group (by the bindings' order, 0.036 apart); the
    // list's bindings (each refreshing the groups when changed); the first group shown. False
    // without the frames.
    bool BuildKeyGroup(S_ControlDesc *page, I3D_frame *model, C_str name, int group);   // 0x0061f600
    // The subtitles and the crosshair (inactive in a game).
    bool BuildGamePage(S_ScreenDesc *desc, I3D_frame *model);          // 0x0061f230 (0xA00000)
    // The connection (its group hidden twice: the original's), the voice chat and its volume.
    bool BuildMultiplayerPage(S_ScreenDesc *desc, I3D_frame *model);   // 0x0061f3b0 (0xB00000)
    // The pages' callbacks (their controls' CONTROL_NOTIFY_CHANGED; false: not theirs). The sliders:
    // the gamma, the volumes (the sound's with a click; the music's below 1 off), the mouse, the voice.
    static bool OnSlider(void *handler, void *argument, C_Control *control, uint32_t notification,
                         uintptr_t value);               // 0x00620300 (__thiscall)
    // (Its body:) a slider's position taken into the options and applied; false: not one of the sliders.
    bool ApplySlider(uint32_t id, float position) const;
    // A slider's value in the options (0: not one of them).
    float SliderValue(uint32_t id) const;
    // The detail level (the switches shown by it, active at level 3 only) and the switches.
    static bool OnDetail(void *handler, void *argument, C_Control *control, uint32_t notification,
                         uintptr_t value);               // 0x0061fd00 (__thiscall)
    // The check boxes: the mouse's inversion, the subtitles, the crosshair.
    static bool OnCheck(void *handler, void *argument, C_Control *control, uint32_t notification,
                        uintptr_t value);                // 0x006204a0 (DS 0x0064df60) (__thiscall)
    // The voice chat (its volume active with it).
    static bool OnVoiceChat(void *handler, void *argument, C_Control *control, uint32_t notification,
                            uintptr_t value);            // 0x00620780 (__thiscall)
    // The groups' list: the chosen group's list shown, the scroll bar's, refreshed; the others hidden.
    static bool OnKeyGroup(void *handler, void *argument, C_Control *control, uint32_t notification,
                           uintptr_t value);             // 0x006209c0 (__thiscall)
    // A binding changed: the groups refreshed.
    static bool OnKeyChanged(void *handler, void *argument, C_Control *control, uint32_t notification,
                             uintptr_t value);           // 0x006209b0 (DS 0x0064e5e0) (__thiscall)
    // The layouts' buttons: the player's key layout (0 the defaults', 1 the other's), the groups refreshed.
    static bool OnKeyLayout(void *handler, void *argument, C_Control *control, uint32_t notification,
                            uintptr_t value);            // 0x0061fcb0 (__thiscall)
    // A page's group: hidden; when shown, the other pages hidden.
    S_ControlDesc *AddPage(S_ScreenDesc *desc, const char *name, uint32_t page);

    // (Port) The settings.ini pages, built in the portable builds only (none with HD2_SETTINGS=none, or before
    // settings.ini has taken in the old files: the game would not read what they write). A row: a key of
    // settings_keys::kKeys, its controls (a number: its slider and its box; a choice: its spin; on / off: its check
    // box), the list it is on, its value shown and the one in the file, whether it is active (-1: not known).
    // A row of choices (the renderer, the resolution, ...) has a label key of its own and writes one or more keys: its
    // value is the choice's index, and the one shown when the screen opens is the choice the file has (none exactly:
    // the one with the most of its keys), so opening and leaving writes nothing.
    struct S_PortRow {
        const settings_keys::S_SettingKey *key = nullptr;
        uint32_t control = 0;   // the slider, the spin, the check box
        uint32_t box = 0;       // the number's box (none: 0)
        uint32_t list = 0;      // (none: 0)
        long value = 0;
        long stored = 0;
        int active = -1;
        int profile = 0;        // not 0: the profile's own option (the gamma, the detail level, a switch), not the file's
        int index = 0;          // a switch's
        std::vector<S_PortChoice> choices;
    };
    struct S_PortTemplates;
    // A page's scrolling list as it is built: its control, its lines' frames, where its lines start.
    struct S_PortList {
        S_ControlDesc *desc = nullptr;
        I3D_frame *frame = nullptr;
        const char *prefix = "";
        int lines = 0;
        float top = 0.0f, right = 0.0f;
    };
    // The pages after the version's text (so no control of the original's moves), their buttons after "bback" in
    // `buttons` (copies of the multiplayer page's, a step below each other); each page's rows on a scrolling list.
    // The display page: the renderer, the resolution, the window, the widescreen choice and the display's keys, then
    // the gamma, the field of view, the weapon's, the sights' original angles, the cutscenes' fill. The graphics page:
    // the detail level and its switches, then its keys. With both: their buttons first, the video page's hidden (its
    // options are on them). False: the page not built.
    // Rows are copies of the options model's frames (the list's scroll bar: the keys page's) and of "create server"'s
    // bshort00 (the model loaded again, hidden).
    void BuildPortPages(S_ScreenDesc *desc, I3D_frame *model, S_ControlDesc *buttons, I3D_frame *buttonGroup);
    bool BuildDisplayPage(S_ScreenDesc *desc, S_ControlDesc *buttons, I3D_frame *buttonGroup, const S_PortTemplates &t);
    bool BuildGraphicsPage(S_ScreenDesc *desc, S_ControlDesc *buttons, I3D_frame *buttonGroup, const S_PortTemplates &t);
    // A page's list (a control of its own after the page; shown and hidden with it) from `top` down, `visible` lines
    // shown, with a scroll bar (under `pageFrames`) when `scroll`; false without its frames.
    bool AddList(S_ScreenDesc *desc, S_ControlDesc *page, I3D_frame *pageFrames, const char *prefix,
                 const S_PortTemplates &t, S_PortList &list, float top, int visible, bool scroll);
    // The settings.ini rows under the sound, controls and game pages' own controls (each a list of its own, as many
    // lines as fit above the port pages' lists' bottom).
    void BuildPageRows(S_ScreenDesc *desc, const S_PortTemplates &t);
    // True while the MONITOR row shows another display than the file's (the RESOLUTION row then inactive, not written).
    bool MonitorChanged() const;
    // The original sliders' number boxes (the volumes', the mouse's, the voice's): each at its title's line's right,
    // showing the slider's position and taking a typed one.
    void AddSliderBoxes(S_ScreenDesc *desc, const S_PortTemplates &t);
    // A slider's box shown its position, or sent `message` (activate / deactivate); none: nothing.
    void ShowSliderNumber(uint32_t slider, float position) const;
    void PostSliderBox(uint32_t slider, uint32_t message) const;
    // A box's number typed (CONTROL_NOTIFY_0B): its slider moved there and applied.
    static bool OnSliderBox(void *handler, void *argument, C_Control *control, uint32_t notification, uintptr_t value);
    // One original page's rows: `keys` ("Section/Name"), and the languages' choice when `language`, below the lowest
    // of the frames `below`; false: none made.
    bool AddPageRows(S_ScreenDesc *desc, uint32_t page, const char *pageName, uint32_t listId, const char *prefix,
                     std::initializer_list<const char *> below, std::initializer_list<const char *> keys,
                     const S_PortTemplates &t, bool language);
    // A line of the list: a copy of `source` (from `sourceParent`) at the list's top, at its right edge or across as
    // its template, under a dummy of its own (the list places the dummy). Its frame's name; empty: none.
    C_str AddLine(S_PortList &list, I3D_frame *source, I3D_frame *sourceParent, bool alignRight);
    // A key's row on the list (a number: its box titled `title`, none: the key's text, and its slider; a choice: a
    // spin; on / off: a check box), or a row of choices; false: not made.
    bool AddKeyRow(S_PortList &list, const settings_keys::S_SettingKey &key, const S_PortTemplates &t, S_PortRow row,
                   const C_str &title = C_str());
    bool AddChoiceRow(S_PortList &list, const settings_keys::S_SettingKey &label, std::vector<S_PortChoice> choices,
                      const S_PortTemplates &t);
    // A scroll bar made `height` tall (world): its track and its knob's run stretched from the top, its arrows at the
    // ends (they and the knob keep their size).
    void StretchBar(I3D_frame *bar, float height);
    // A profile row's value written to the profile (the original video page's way: at once).
    void ApplyProfileRow(S_PortRow &row, long previous);
    // A row's controls (their ids): a slider, a number's box (`title`: its label on a list), a check box; a page's
    // button.
    uint32_t AddSliderRow(S_ControlDesc *parent, const char *name, const settings_keys::S_SettingKey &key);
    uint32_t AddBoxRow(S_ControlDesc *parent, const char *name, const settings_keys::S_SettingKey &key,
                       const C_str &title);
    uint32_t AddCheckRow(S_ControlDesc *parent, const char *name, const settings_keys::S_SettingKey &key);
    void AddPageButton(S_ControlDesc *buttons, const char *name, const C_str &text, uint32_t page);
    // A copy of `source`'s frames named `name` under `parent`, where `source` is (from `sourceParent`), moved by
    // `offset` (world); null when it cannot be made. A page's button: the multiplayer page's, `step` buttons below.
    I3D_frame *CopyFrame(const char *name, I3D_frame *source, I3D_frame *sourceParent, I3D_frame *parent,
                         const S_vector &offset);
    I3D_frame *CopyButton(const char *name, const S_PortTemplates &t, I3D_frame *buttonGroup, int step);
    // The rows from settings.ini (read again), every time the screen opens; their values written (the changed ones,
    // in one write) and the options read again when it saves.
    void FillPortRows();
    // True when a key that takes effect when the game starts again was written.
    bool SavePortRows();
    // The question whether to start the game again now (its yes: OPTIONS_MSG_RESTART).
    void OfferRestart();
    // The rows' controls: the inactive ones (another back end's options, an option whose parent is off, the sights'
    // angles at 80 degrees).
    void RefreshPortRows();
    // A key's value as the rows have it (a row of choices: its choice's), else as the file has it.
    long RowValue(const settings_keys::S_SettingKey &key) const;
    // A row's slider moved, box edited or check box changed: its value, its other control shown it.
    static bool OnPortRow(void *handler, void *argument, C_Control *control, uint32_t notification, uintptr_t value);
    // The id of the options screen's control (the screen's index in the top 6 bits).
    uint32_t Id(uint32_t control) const { return static_cast<uint32_t>(m_screen) << 26 | control; }

    C_Cursor *m_cursor = nullptr;                       // +0x00
    C_MenuState *m_menu;                                // +0x04
    bool m_fillOnOpen = true;                           // +0x08
    uint8_t m_screen = 0;                               // +0x09 the options screen's index
    std::vector<S_PortRow> m_rows;                      // (port)
    struct S_SliderBox {
        uint32_t slider, box;
    };
    std::vector<S_SliderBox> m_sliderBoxes;             // (port) the original sliders' boxes
    unsigned m_backend = 1;                             // (port) the engine's back end, settings_keys::BACKEND_*
};
