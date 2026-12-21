// (Port: LS3DF.ini WaterReflections, WaterShoreline.) Which draws are water: see water.h.
#include "i3d/water.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "core/enhance.h"
#include "gfx/gfx.h"
#include "i3d/i3d.h"
#include "i3d/light.h"
#include "i3d/material.h"
#include "i3d/render_helpers.h"
#include "i3d/sector.h"
#include "i3d/visual.h"
#include "igraph/ishow.h"
#include "igraph/itexture.h"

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
// (LS3DF.ini WaterFrameBlend.) The movie tiles already logged.
std::unordered_map<const ITexture *, bool> g_loggedMovies;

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

// Still water's sun: the light sector's strongest directional light that is on.
void Sun(gfx::S_stillWater *water)
{
    const I3D_sector *sector = GetLightSector();
    const I3D_light *sun = nullptr;
    float strongest = 0.0f;
    for (int i = 0; sector && i < sector->lights.Size(); ++i) {
        const I3D_light *l = sector->lights[i];
        if (l->lightType != I3DLIGHT_DIRECTIONAL || !(l->frameFlags & FRMFLAGS_ON))
            continue;
        const float strength = l->effectiveColor.x + l->effectiveColor.y + l->effectiveColor.z;
        if (strength > strongest)
            strongest = strength, sun = l;
    }
    if (!sun)
        return;
    const D3DVECTOR &d = sun->d3dLight.Direction;
    const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (!(length > 1e-6f))
        return;
    water->sun[0] = d.x / length, water->sun[1] = d.y / length, water->sun[2] = d.z / length;
    water->sunColor[0] = std::min(std::max(sun->d3dLight.Diffuse.r, 0.0f), 1.0f);
    water->sunColor[1] = std::min(std::max(sun->d3dLight.Diffuse.g, 0.0f), 1.0f);
    water->sunColor[2] = std::min(std::max(sun->d3dLight.Diffuse.b, 0.0f), 1.0f);
}

// (LS3DF.ini WaterFrameBlend.) Water's pictures and how far between them the time has gone:
// - a movie's tile (a mission's sea, the mesh player's): the two pictures its even playing is between (the tile
//   holds the later);
// - an animated material's frame (UpdateTexture has picked it for the time) and the next. Not for a material that
//   picks a random frame each time.
void WaterFrame(const I3D_material *material, const ITexture *texture)
{
    const ITexture *previous = nullptr;
    float progress = 0;
    if (texture && texture->deviceTexture && ig::VideoPictures(texture, &previous, &progress)) {
        if (!previous->deviceTexture)
            return;
        if (!g_loggedMovies[texture]) {
            g_loggedMovies[texture] = true;
            gfx::fixed::Trace("water: a movie's picture (%dx%d) fades into the next, at even spacing", texture->width, texture->height);
        }
        // (The device's frame is the one the draw binds, the later: from the one before, `1 - progress` back.)
        gfx::g_pGfx->MarkWaterFrame(texture->deviceTexture, previous->deviceTexture, 1.0f - progress);
        return;
    }
    if (!material || !(material->matFlags & MATF_ANIMATED))
        return;
    const auto *m = static_cast<const I3D_anim_material *>(material);
    const I3D_anim_material::Sequence &seq = m->textures;
    const int n = seq.frames.Size();
    if (n < 2 || m->interval <= 0 || m->loopStart < 0 || m->loopStart >= n || seq.frame < 0 || seq.frame >= n)
        return;
    const ITexture *current = seq.frames[seq.frame];
    const ITexture *next = seq.frames[seq.frame + 1 < n ? seq.frame + 1 : m->loopStart];
    if (!current || !next || !current->deviceTexture || !next->deviceTexture || current == next)
        return;
    // (Time since the last update too: the frame was picked when the draw was queued, at this time.)
    int elapsed = seq.elapsed;
    if (seq.lastTime)
        elapsed += std::max(g_driverTime - seq.lastTime, 0);
    const float fraction = std::min(std::max(static_cast<float>(elapsed) / static_cast<float>(m->interval), 0.0f), 1.0f);
    gfx::g_pGfx->MarkWaterFrame(current->deviceTexture, next->deviceTexture, fraction);
}

}  // namespace

bool BeginWaterDraw(const I3D_material *material, I3D_visual *visual, const ITexture *texture)
{
    bool water = IsWaterMaterial(material), still = false;
    if (!water && !g_surfaces.empty() && visual) {
        const I3D_bbox &box = visual->GetWorldBound();
        auto found = g_answers.find(visual);
        if (found != g_answers.end() && std::memcmp(&found->second.box, &box, sizeof box) == 0) {
            still = found->second.water;
        } else {
            still = OnSurface(box);
            if (still && found == g_answers.end())
                gfx::fixed::Trace("water: \"%s\" lies on the level's water (%.2f m high, %.0f x %.0f m)", visual->GetName(),
                                  (box.min.y + box.max.y) * 0.5f, box.max.x - box.min.x, box.max.z - box.min.z);
            g_answers[visual] = {box, still};
        }
        water = still;
    }
    if (!water)
        return false;
    if (still) {
        gfx::S_stillWater s = {};
        s.time = g_driverTime;
        Sun(&s);
        gfx::g_pGfx->MarkStillWater(s);
    }
    // (Still water can have pictures too: Normandy 3's sea is a movie.)
    if (Enhancements().waterFrameBlend)
        WaterFrame(material, texture);
    gfx::g_pGfx->MarkWater(true);
    return true;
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
