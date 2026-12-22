// I3D_object: the mesh visual (OBJ_; vtable 0x1009c7c8, 0x210 bytes; 0x10035fc0 - 0x10038410)
// and the base of the other mesh visuals (morph, billboard, single mesh, single morph; the
// lightmap visual shares its methods).
//
// An object draws one level of its mesh, chosen by the camera distance (the levels' lodDistance;
// the last level fades out with g_lodFadeScale), each face group a queued item with its material's
// textures. With VISF_TEXTURE_LOD the levels share level 0's geometry and the chosen level gives
// the texture coordinates and materials (falling back to a level whose textures are loaded).
// A mirror's copy (VISF_MIRRORED) draws the visual it reflects (`data`) with mirrored lights.
#pragma once

#include "core/layout.h"
#include "i3d/render_helpers.h"
#include "i3d/visual.h"

class I3D_face_group;
class I3D_mesh;
class I3D_mesh_level;
class I3D_material;

class I3D_object : public I3D_visual {
public:
    // 0x4C 0x100361e0: the frame, and of a mesh visual (or a lens: no mesh) the mesh (shared),
    // the light level, alpha and bounds.
    I3D_RESULT __stdcall Duplicate(I3D_frame *source) override;
    // 0x60 / 0x64 0x10035fc0 / 0x10036020
    void Init() override;
    void Uninit() override;
    // 0x70 0x10038410: the frame, then the mesh.
    void Load() override;
    // 0x7C 0x10036350: the mesh copied (DuplicateMesh) and its vertices baked into world space,
    // or back into the frame's space.
    void __stdcall SetWorldSpace(bool on) override;
    // 0x94 0x10036990: the level for the camera distance, its render vertices, lights, and an
    // item per face group.
    void Prepare() override;
    // 0x98 0x10037010: DrawMeshItem.
    void Draw(const ls3d::i3d::S_renderItem *item) override;
    // 0x9C 0x10036040: the mesh (a reference; the local bound follows unless in world space).
    virtual I3D_RESULT __stdcall SetMesh(I3D_mesh *newMesh, uint32_t flags);
    // 0xA0 0x10036160: a mesh shared with others replaced by a copy of its own.
    virtual I3D_RESULT __stdcall DuplicateMesh();
    virtual void __stdcall SetLightLevel(float level);                  // 0xA4 0x100368d0
    virtual void __stdcall SetAlpha(float value);                       // 0xA8 0x100368f0
    // 0xAC / 0xB0 0x10036960 / 0x10036910: a level's / every level's render vertices refilled
    // when next drawn.
    virtual void __stdcall RefreshLevel(int level);
    virtual void __stdcall RefreshLevels();

    // The level to draw for the squared distance (0x1005eb90): LOD levels by lodDistance (one
    // past the last: none); texture LODs pick textureLevel and return 0.
    int SelectLevel(const float &distance2);

    // Prepare's steps (shared with the billboard's): a mirror's copy prepares its original
    // (false when not a copy); the squared distance of the LOD point from g_rc.lodPosition; the
    // last level's fade; an item per face group of `level` (`uvGroup`: the texture level's).
    bool PrepareMirrored();
    float LodDistance2();
    void SetLodFade(int levelIndex, const I3D_mesh_level *level, float distance2);
    void QueueFaceGroups(I3D_mesh_level *level, I3D_face_group *uvGroup);

    // (Port enhancement, LS3DF.ini LodFades.) The level this object's `level` (SelectLevel's choice) cross-fades
    // with: for LodFadeTime after the choice changed, the level drawn before it, while the device can draw a share
    // of the pixels; -1: none (also for texture LODs, with the option off, and outside the scene's own pass).
    // `newShare`: the share of the pixels `level` keeps (0 - 1), growing over the time.
    int FadePartner(int level, float *newShare);
    // The items queued from `first` on (Prepare's, of `level`) marked for DrawMeshItem: drawn with that level,
    // keeping their share of the pixels (`partner`: the level the other share is drawn with, -1: all of them;
    // `chosen`: `level` is the new one, keeping the pattern's places below `newShare`, else those from it up).
    void MarkFadeItems(int first, int level, int partner, float newShare, bool chosen);

    I3D_mesh *mesh;                        // +0x1E0
    int textureLevel;                       // +0x1E4 the level drawn (VISF_TEXTURE_LOD: whose UVs and materials)
    float lightLevel;                       // +0x1E8
    float alpha;                            // +0x1EC
    float lodFade;                          // +0x1F0 the last level's fade out, else 1
    ls3d::i3d::S_visualLights lights;       // +0x1F4
    uint32_t padding20C;
#if !LS3D_ABI32
    // (64-bit: the 4 bytes MSVC leaves after the last member, named. The Itanium C++ ABI, GCC's and Clang's,
    // would put a subclass's first member in them, not where the game reads it: _re/tools/engine_layout.py.)
    uint32_t paddingTail;
#endif
};
LS3D_LAYOUT32(sizeof(I3D_object) == 0x210, "I3D_object layout");
LS3D_LAYOUT32(offsetof(I3D_object, mesh) == 0x1E0, "I3D_object layout");
LS3D_LAYOUT32(offsetof(I3D_object, lights) == 0x1F4, "I3D_object layout");

namespace ls3d::i3d {

// The mesh visuals' item drawing (0x10037010; also the lightmap visual's, from 0x10029c90): the
// material's colors and blending, the textures and their stages by the material's bits, the
// visual's lights, then the face group's triangles.
void DrawMeshItem(I3D_object *visual, const S_renderItem *item);

// The lightmap visuals' shared material (0x100be408): DrawMeshItem draws them with it, set from
// the face group's material.
extern I3D_material *g_lightmapMaterial;
// The last level's fade-out range (0x100adf30; set by the driver's states).
extern float g_lodFadeScale;

// (Port enhancement, LS3DF.ini LodFades.) An item of an object or single mesh queued while the option is on
// carries in data08 LODFADE_ITEM when it is drawn as part of a cross-fade (else 0), then its level (bits 0 - 7)
// and the range of the screen pattern it keeps, in 255ths (from: bits 8 - 15, to: bits 16 - 23).
enum : uint32_t {
    LODFADE_ITEM = 0x80000000u,
};
// True when the levels of detail cross-fade: the option is on and the device can draw a share of the pixels.
bool LodFadesOn();
// Set while the visuals are prepared outside the scene's own view (the device reset's pass over every level):
// the fades' times are left alone.
extern bool g_lodFadesHeld;
// The scene about to be drawn, from where and at which scale (the field of view's): where the view cut (S_lodView,
// lod_fade.h), its objects' fades end and their new levels show at once.
void LodFadesView(const I3D_scene *scene, const S_vector4 &position, float scale);

}  // namespace ls3d::i3d
