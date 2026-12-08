// The menus' sources in their tests (part_*.cpp, one a source: their own names do not meet): the screens they make are
// C_TestScreen, whose constructor, Build and HandleMessages log (menu_fake.inc). The classes' members are all public.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

#define private public
#define protected public
#include "game/menu_state.h"
#include "game/screen.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"

class C_TestScreen : public C_Screen {
public:
    C_TestScreen(I3D_scene *scene, I3D_frame *frame);
    bool Build(const S_ScreenDesc *desc) override;
    bool HandleMessages(std::vector<S_ControlMessage> &messages) override;
};
