// The factory's classes as factory_diff.cpp makes them (found before src/game/controls.h): each one only says its name;
// what the factory calls on it is logged.
#pragma once
#include "game/control.h"

void *NewControl(const char *name, C_Control *control, I3D_scene *scene, uint32_t id, C_Control *parent);
bool CreateControl(C_Control *control, I3D_frame *frame, I3D_frame *root, const S_ControlDesc *desc);
void StringsOfControl(C_Control *control, const std::vector<C_str> &strings);
bool MessagesOfControl(C_Control *control, const std::vector<S_ControlMessage> &messages);
void DeleteControl(C_Control *control);
class C_Named : public C_Control {
public:
    C_Named(const char *name, I3D_scene *scene, uint32_t id, C_Control *parent) : C_Control(scene, id, parent) { NewControl(name, this, scene, id, parent); }
    ~C_Named() override { DeleteControl(this); }
    bool Create(I3D_frame *frame, I3D_frame *root, const S_ControlDesc *desc) override { return CreateControl(this, frame, root, desc); }
    void SetStrings(const std::vector<C_str> &strings) override { StringsOfControl(this, strings); }
    bool HandleMessages(std::vector<S_ControlMessage> &messages) override { return MessagesOfControl(this, messages); }
};
// The class, its type, the original's vtable (game/controls.h), its size.
#define FACTORY_CLASSES(X)                                                                                                   \
    X(C_Button, 0x00813f68, 0x84) X(C_EditBox, 0x00813d48, 0x9C) X(C_PictureControl, 0x00813ff0, 0x78)                        \
    X(C_ControlGroup, 0x00814430, 0x70) X(C_ListItem, 0x00814ed0, 0x7C) X(C_Slider, 0x00815288, 0xA0)                         \
    X(C_ScrollBar, 0x00814210, 0x94) X(C_CheckBox, 0x00815200, 0x84) X(C_ToggleButton, 0x00814c28, 0x84)                      \
    X(C_ListGroup, 0x00815068, 0xA0) X(C_FrameSwitch, 0x00815310, 0x80) X(C_HotKeyControl, 0x00814fe0, 0x7C)                  \
    X(C_TitledEditBox, 0x00814f58, 0x7C) X(C_ScrolledText, 0x008143a8, 0x78) X(C_SpinControl, 0x00815398, 0x94)               \
    X(C_ComboBox, 0x00814e48, 0x88) X(C_LabelControl, 0x00814188, 0x70) X(C_TitleControl, 0x00813cc0, 0x70)                   \
    X(C_TextButton, 0x00814cb0, 0x78) X(C_Tooltip, 0x008148f8, 0x78) X(C_BarControl, 0x008147e8, 0x7C)                        \
    X(C_UpgradeBar, 0x00814760, 0x98) X(C_ServerList, 0x00814980, 0xC8) X(C_SkillControl, 0x00814ba0, 0x8C)                   \
    X(C_SelectList, 0x00814298, 0x98) X(C_ItemInfo, 0x00814b18, 0x8C) X(C_ItemPictures, 0x00814a90, 0x88)                     \
    X(C_SideIndicator, 0x008146d8, 0x80) X(C_MarkBox, 0x00814650, 0x8C) X(C_PlayerList, 0x00814870, 0x90)                     \
    X(C_ChatInput, 0x008145c8, 0x80) X(C_MovieControl, 0x00814540, 0x8C) X(C_HidingList, 0x00814a08, 0xB4)                    \
    X(C_HighlightCheckBox, 0x00815178, 0x80) X(C_PagesControl, 0x00814d38, 0x70) X(C_PoolList, 0x008144b8, 0xB8)              \
    X(C_CheckGroup, 0x008150f0, 0x74) X(C_TitledComboBox, 0x00814dc0, 0x78)
#define X(CLASS, VTABLE, SIZE)                                                                                               \
    class CLASS : public C_Named {                                                                                           \
    public:                                                                                                                  \
        CLASS(I3D_scene *scene, uint32_t id, C_Control *parent) : C_Named(#CLASS, scene, id, parent) {}                      \
    };
FACTORY_CLASSES(X)
#undef X
