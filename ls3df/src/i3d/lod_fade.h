// (Port enhancement, LS3DF.ini LodFades.) The timing of the level-of-detail cross-fades: when the view cuts, and
// each object's fade. Nothing here needs the engine (tests/test_lod_fade.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ls3d::i3d {

// A scene's view from frame to frame. A cut (the game's change between the third and the first person, a cutscene's
// next camera, a scope raised at once) is a step unlike the one before it, or the picture's scale changed at once:
// steady motion is none, however fast. The step after a cut mostly counts as one too, which does no harm.
struct S_lodView {
    static constexpr float kJump = 1.0f;    // metres a frame's step may differ from the last one's
    static constexpr float kZoom = 1.1f;    // the scale's largest change in a frame

    float x = 0.0f, y = 0.0f, z = 0.0f, scale = 0.0f;
    float stepX = 0.0f, stepY = 0.0f, stepZ = 0.0f;
    bool seen = false;

    // The view of a new frame; true: it cut to there.
    bool Move(float newX, float newY, float newZ, float newScale)
    {
        const float sx = newX - x, sy = newY - y, sz = newZ - z;
        const float dx = sx - stepX, dy = sy - stepY, dz = sz - stepZ;
        const bool cut = !seen || !(dx * dx + dy * dy + dz * dz <= kJump * kJump) ||
                         std::max(scale, newScale) > std::min(scale, newScale) * kZoom;
        // (The first view has no step to it.)
        stepX = seen ? sx : 0.0f;
        stepY = seen ? sy : 0.0f;
        stepZ = seen ? sz : 0.0f;
        x = newX;
        y = newY;
        z = newZ;
        scale = newScale;
        seen = true;
        return cut;
    }
};

// An object's fade: the level it draws, the one that level took over from (-1: none) and when, when the object was
// last prepared, and the view's last cut then. Times in ms.
struct S_lodFade {
    int level = -1, from = -1;
    int start = 0, seen = 0;
    uint32_t cut = 0;

    // The object prepared at `now` with `newLevel` (of `numLevels`), a fade taking `time`, `lastCut` the number of
    // the view's last cut: the level fading out, or -1, and the share of the pixels the new one has. Not prepared in
    // the last quarter of a second, or not since the cut: drawn as chosen, without a fade.
    int Step(int newLevel, int numLevels, int now, int time, uint32_t lastCut, float *newShare)
    {
        *newShare = 1.0f;
        if (level < 0 || cut != lastCut || now - seen > 250 || now < seen || level >= numLevels || from >= numLevels) {
            level = newLevel;
            from = -1;
            start = now;
            cut = lastCut;
        }
        seen = now;
        if (newLevel != level) {
            const int elapsed = now - start;
            // Back to the level it was fading from: back from where the fade got to.
            start = from == newLevel && elapsed >= 0 && elapsed < time ? now - (time - elapsed) : now;
            from = level;
            level = newLevel;
        }
        if (from < 0)
            return -1;
        const int elapsed = now - start;
        if (elapsed >= time || elapsed < 0) {
            from = -1;
            return -1;
        }
        *newShare = static_cast<float>(elapsed) / static_cast<float>(time);
        return from;
    }
};

}  // namespace ls3d::i3d
