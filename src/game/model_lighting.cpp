// 1.12-improved (graphics): see model_lighting.h.
#include "game/model_lighting.h"

#include <unordered_map>

#include "game/actor.h"                                 // GetFrameActor
#include "game/collision.h"                             // g_collisionWorld
#include "game/game.h"                                  // GetGame
#include "game/human_movement.h"                        // g_missionClimate
#include "ls3d/i3d.h"

namespace model_lighting {

namespace {

// A car's shade.
struct S_carShade {
    float level = 1.0f;                                 // the last measure (finished)
    float shown = 1.0f;                                 // eased toward it
    int sinceSample = 100;                              // ms (the first frame drawn measures)
    bool applied = false;                               // the visuals have `shown`
};

std::unordered_map<const C_Actor *, S_carShade> s_cars;

// `level` to the object visuals of `frame`'s hierarchy, but not into the frames of another actor
// (the crew, whose own lighting sets theirs).
void ApplyLevel(I3D_frame *frame, const C_Actor *owner, float level)
{
    if (frame->GetType() == FRAME_VISUAL && frame->GetVisualType() == I3DVISUAL_OBJECT)
        static_cast<I3D_object_visual *>(frame)->SetLightLevel(level);
    for (int i = frame->NumChildren(); i-- > 0;) {
        I3D_frame *child = frame->GetChild(i);
        const C_Actor *actor = GetFrameActor(child);
        if (actor && actor != owner)
            continue;
        ApplyLevel(child, owner, level);
    }
}

}  // namespace

float LightAt(const S_vector &pos, I3D_sector *sector)
{
    const float open = GetGame()->GetLightIntensity(pos, sector, false);
    if (!(open > 0.0f))
        return 1.0f;
    return GetGame()->GetLightIntensity(pos, sector, true) / open;
}

float FinishLevel(float level)
{
    level = (1.0f - level) * g_missionClimate + level;
    if (level > 1.0f)
        return 1.0f;
    if (level < 0.1f)
        return 0.1f;
    return level;
}

void UpdateCar(const C_Actor *car, I3D_frame *model, const S_vector &localCentre, S_CollisionVolume *ignored,
               bool drawn, int ms)
{
    if (!model)
        return;
    S_carShade &s = s_cars[car];
    s.sinceSample += ms;
    if (drawn && s.sinceSample >= 100) {
        s.sinceSample = 0;
        const S_matrix &m = model->GetMatrix();
        const S_vector centre = localCentre * m;
        const S_vector ahead = m(2).Normalized() * 1.2f;
        g_collisionWorld.SetIgnoredVolume(ignored, 0);
        const float sum = LightAt(centre, nullptr) + LightAt(centre + ahead, nullptr) + LightAt(centre - ahead, nullptr);
        g_collisionWorld.SetIgnoredVolume(nullptr, 0);
        s.level = FinishLevel(sum * (1.0f / 3.0f));
    }
    // (C_HumanLighting::Approach: 2 a second.)
    const float step = static_cast<float>(ms) * 0.002f;
    const float before = s.shown;
    if (s.level < s.shown)
        s.shown = s.shown - step < s.level ? s.level : s.shown - step;
    else
        s.shown = s.shown + step > s.level ? s.level : s.shown + step;
    if (s.shown != before || !s.applied || s.sinceSample == 0) {
        // (Again after each measure: parts and seat weapons come and go.)
        ApplyLevel(model, car, s.shown);
        s.applied = true;
    }
}

void ForgetCar(const C_Actor *car) { s_cars.erase(car); }

}  // namespace model_lighting
