// The popup the in-game menu makes, in its test: the calls log (game_menu_diff.cpp).
#pragma once

#include "menu_screen.h"

class C_TestDescription : public C_DescriptionScreen {
public:
    C_TestDescription(I3D_scene *scene, I3D_frame *frame) : C_DescriptionScreen(scene, frame) {}
    ~C_TestDescription() override;
    bool HandleMessage(S_ControlMessage *message) override;
    bool Build(const S_ScreenDesc *desc) override;
};
