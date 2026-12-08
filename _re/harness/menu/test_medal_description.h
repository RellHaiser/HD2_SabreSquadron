// The medals' popup the squad screen makes, in its test: the calls log (squad_menu_diff.cpp).
#pragma once

#include "menu_screen.h"

class C_TestMedalDescription : public C_MedalDescriptionScreen {
public:
    C_TestMedalDescription(I3D_scene *scene, I3D_frame *frame);
    ~C_TestMedalDescription() override;
    bool HandleMessage(S_ControlMessage *message) override;
    bool Build(const S_ScreenDesc *desc) override;
};
