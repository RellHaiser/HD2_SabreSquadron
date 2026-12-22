// Unit test of the level-of-detail fades' timing (src/i3d/lod_fade.h; LS3DF.ini LodFades): which moves of the view
// are cuts, and an object's fade from level to level, over a cut too.
//
// Usage: test_lod_fade.exe
#include <cstdio>

#include "../src/i3d/lod_fade.h"

using ls3d::i3d::S_lodFade;
using ls3d::i3d::S_lodView;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    if (!ok) {
        ++g_failures;
        std::printf("FAILED: %s\n", what);
    }
}

// The cuts in `frames` frames of steady motion, `step` metres a frame, after the first two.
int CutsMoving(float step, int frames)
{
    S_lodView v;
    int cuts = 0;
    for (int i = 0; i < frames; ++i)
        if (v.Move(100.0f + step * static_cast<float>(i), 5.0f, -30.0f, 1.0f) && i > 1)
            ++cuts;
    return cuts;
}

void Views()
{
    Check(CutsMoving(0.0f, 100) == 0, "a still view");
    Check(CutsMoving(0.03f, 100) == 0, "walking");
    Check(CutsMoving(0.8f, 100) == 0, "a car at 25 m/s, 30 frames a second");
    Check(CutsMoving(3.3f, 100) == 0, "an aircraft at 100 m/s, 30 frames a second");

    // In a moving car, from 5 m behind to the seat and back.
    S_lodView v;
    float at = 0.0f;
    for (int i = 0; i < 10; ++i, at += 0.4f)
        v.Move(at - 5.0f, 2.0f, 0.0f, 1.0f);
    Check(v.Move(at, 1.5f, 0.0f, 1.0f), "third to first person");
    at += 0.4f;
    v.Move(at, 1.5f, 0.0f, 1.0f);
    at += 0.4f;
    Check(!v.Move(at, 1.5f, 0.0f, 1.0f), "settled after the cut");
    at += 0.4f;
    Check(v.Move(at - 5.0f, 2.0f, 0.0f, 1.0f), "first to third person");

    S_lodView zoom;
    zoom.Move(0.0f, 0.0f, 0.0f, 1.0f);
    Check(zoom.Move(0.0f, 0.0f, 0.0f, 4.0f), "a scope raised at once");
    Check(!zoom.Move(0.0f, 0.0f, 0.0f, 4.0f), "the scope held");
    Check(!zoom.Move(0.0f, 0.0f, 0.0f, 3.9f), "a gradual zoom");
    Check(zoom.Move(0.0f, 0.0f, 0.0f, 1.0f), "the scope lowered at once");
}

void Fades()
{
    const int time = 500;
    float share = 0.0f;
    S_lodFade f;
    Check(f.Step(1, 3, 1000, time, 7, &share) == -1 && share == 1.0f, "first seen: no fade");
    Check(f.Step(0, 3, 1016, time, 7, &share) == 1 && share == 0.0f, "a new level: the fade starts");
    Check(f.Step(0, 3, 1141, time, 7, &share) == 1 && share == 0.25f, "a quarter through");
    Check(f.Step(1, 3, 1141, time, 7, &share) == 0 && share == 0.75f, "turned back: from where it got to");
    Check(f.Step(1, 3, 1266, time, 7, &share) == -1 && share == 1.0f, "over");

    Check(f.Step(0, 3, 1282, time, 8, &share) == -1 && share == 1.0f, "a new level by a cut: at once");
    Check(f.Step(0, 3, 1298, time, 8, &share) == -1 && share == 1.0f, "and still after it");
    Check(f.Step(1, 3, 1314, time, 8, &share) == 0, "the next change fades again");
    Check(f.Step(1, 3, 1330, time, 9, &share) == -1 && share == 1.0f, "a cut ends a fade under way");

    // Out of the picture as the view cuts, back in soon after.
    Check(f.Step(2, 3, 1450, time, 10, &share) == -1 && share == 1.0f, "seen again after a cut: at once");
    Check(f.Step(0, 3, 1800, time, 10, &share) == -1 && share == 1.0f, "not seen for a while: at once");
}

}  // namespace

int main()
{
    Views();
    Fades();
    std::printf("test_lod_fade: %s\n", g_failures ? "FAILED" : "all passed");
    return g_failures ? 1 : 0;
}
