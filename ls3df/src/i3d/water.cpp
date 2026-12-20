// (Port: LS3DF.ini WaterReflections, WaterShoreline.) Which draws are water: see water.h.
#include "i3d/water.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "i3d/material.h"
#include "i3d/visual.h"

namespace ls3d::gfx::fixed {
void Trace(const char *format, ...);        // (LS3DF_render.log, with SDLGPUStats or SDLGPUDebug)
}

namespace ls3d::i3d {

namespace {

// A water surface's box (a collision triangle's).
struct S_surface {
    float minX, maxX, minY, maxY, minZ, maxZ;
};

std::vector<S_surface> g_surfaces;
// Each visual's answer, while its world box stays the same (visuals are few; the map is cleared with the surfaces).
struct S_answer {
    I3D_bbox box;
    bool water;
};
std::unordered_map<const I3D_visual *, S_answer> g_answers;

// How far the mesh may lie from the collision's surface (the two are modelled apart).
constexpr float kHeightTolerance = 0.5f;
// The least a water mesh measures across.
constexpr float kMinimumSize = 4.0f;

// A flat box (10 cm high, and 0.2 % of its size: a large sea's float precision and small unevenness) over a water
// surface, at its height.
bool OnSurface(const I3D_bbox &box)
{
    const float sizeX = box.max.x - box.min.x, sizeZ = box.max.z - box.min.z;
    if (!(sizeX >= 0.0f && sizeZ >= 0.0f) || sizeX > 1e6f || sizeZ > 1e6f)
        return false;
    const float size = std::sqrt(sizeX * sizeX + sizeZ * sizeZ);
    // (Water is large: a level's flags, signs and the menus' and score table's 3D text, which can stand at the
    // water's height somewhere over a sea that covers the whole level, are not.)
    if (size < kMinimumSize)
        return false;
    if (!(box.max.y - box.min.y <= 0.1f + 0.002f * size))
        return false;
    const float y = (box.min.y + box.max.y) * 0.5f;
    for (const S_surface &s : g_surfaces)
        if (s.minX < box.max.x && s.maxX > box.min.x && s.minZ < box.max.z && s.maxZ > box.min.z &&
            y >= s.minY - kHeightTolerance && y <= s.maxY + kHeightTolerance)
            return true;
    return false;
}

}  // namespace

bool IsWaterDraw(const I3D_material *material, I3D_visual *visual)
{
    if (IsWaterMaterial(material))
        return true;
    if (g_surfaces.empty() || !visual)
        return false;
    const I3D_bbox &box = visual->GetWorldBound();
    auto found = g_answers.find(visual);
    if (found != g_answers.end() && std::memcmp(&found->second.box, &box, sizeof box) == 0)
        return found->second.water;
    const bool water = OnSurface(box);
    if (water && found == g_answers.end())
        gfx::fixed::Trace("water: \"%s\" lies on the level's water (%.2f m high, %.0f x %.0f m)", visual->GetName(),
                          (box.min.y + box.max.y) * 0.5f, box.max.x - box.min.x, box.max.z - box.min.z);
    g_answers[visual] = {box, water};
    return water;
}

}  // namespace ls3d::i3d

extern "C" LS3D_EXPORT void LS3DF_SetWaterSurfaces(const float *triangles, uint32_t count)
{
    using namespace ls3d::i3d;
    g_surfaces.clear();
    g_answers.clear();
    float low = 0.0f, high = 0.0f;
    for (uint32_t i = 0; triangles && i < count; ++i) {
        const float *t = triangles + i * 9;
        S_surface s = {t[0], t[0], t[1], t[1], t[2], t[2]};
        for (int k = 1; k < 3; ++k) {
            s.minX = std::min(s.minX, t[k * 3]), s.maxX = std::max(s.maxX, t[k * 3]);
            s.minY = std::min(s.minY, t[k * 3 + 1]), s.maxY = std::max(s.maxY, t[k * 3 + 1]);
            s.minZ = std::min(s.minZ, t[k * 3 + 2]), s.maxZ = std::max(s.maxZ, t[k * 3 + 2]);
        }
        if (!(std::isfinite(s.minX) && std::isfinite(s.maxX) && std::isfinite(s.minY) && std::isfinite(s.maxY) &&
              std::isfinite(s.minZ) && std::isfinite(s.maxZ)))
            continue;
        low = g_surfaces.empty() ? s.minY : std::min(low, s.minY);
        high = g_surfaces.empty() ? s.maxY : std::max(high, s.maxY);
        g_surfaces.push_back(s);
    }
    ls3d::gfx::fixed::Trace("water: the level's collision has %zu water triangles, %.2f to %.2f m high", g_surfaces.size(),
                            low, high);
}
