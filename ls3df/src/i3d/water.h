// (Port: LS3DF.ini WaterReflections, WaterShoreline.) Which draws are water. The game's water is not one kind of
// material: rivers are animated materials (IsWaterMaterial), but the sea of Normandy and the Arctic missions is a
// plain textured mesh. The game's collision knows the water surfaces (COLLISION_FLAG_WATER triangles and
// rectangles: what a soldier swims in); a port game hands them over after loading a level's collision
// (LS3DF_SetWaterSurfaces), and a visual whose world box is flat and lies on one of them, at its height, is
// water too. The backend then checks each draw's own triangles (flat, in one plane) before it reflects in it.
#pragma once

#include <cstdint>

#include "platform/win_types.h"

class I3D_material;
class I3D_visual;

namespace ls3d::i3d {

// A draw of `material` by `visual` is water (only asked while the backend draws water: gfx::Device::WaterSurfaces).
bool IsWaterDraw(const I3D_material *material, I3D_visual *visual);

}  // namespace ls3d::i3d

// The level's water surfaces in world space: `count` triangles of 9 floats (x, y, z of each corner); none
// (count 0) for a level without water. The game calls it, if the DLL has it, after loading the collision.
extern "C" LS3D_EXPORT void LS3DF_SetWaterSurfaces(const float *triangles, uint32_t count);
