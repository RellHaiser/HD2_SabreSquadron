// game/lightmap_groups.cpp, mesh_player.cpp and tshift.cpp, with the engine's objects faked.
namespace H {
constexpr uint32_t PROPS = 0x3F0;   // a frame's visual type
alignas(16) uint8_t g_game[2][sizeof(C_game) + 16];
struct S_SceneObject {
    void **vt = g_sceneVt;
    uint8_t rest[0x200] = {};
} g_sceneObject;
void *g_bigDriverVt[64];
struct S_FakeTexture {
    void **vt;
    uint8_t pad[0x10];
    int refs;                                           // +0x14
};
struct S_FakeMaterial {
    void **vt;
    int refs;
    uint32_t flags;                                     // +0x08
    S_FakeTexture *texture;                             // +0x0C
};
struct S_FakeGroup {
    void **vt;
    S_FakeMaterial *material;                           // +0x04
    int numFaces;
    S_FakeGroup *next;
};
struct S_FakeLevel {
    void **vt;
    uint8_t pad[0x54];
    int count;                                          // +0x58
    S_FakeGroup *first;                                 // +0x5C
    S_FakeGroup groups[4];
    uint32_t absent;                                    // (a bit: GetFaceGroup gives none)
};
struct S_FakeMesh {
    void **vt;
    S_FakeLevel *level;
};
static_assert(offsetof(S_FakeTexture, refs) == 0x14 && offsetof(S_FakeMaterial, texture) == 0x0C && offsetof(S_FakeLevel, first) == 0x5C,
              "the engine's layouts");
constexpr int OBJECTS = 6;
struct S_Scenery {
    S_FakeTexture textures[OBJECTS];
    S_FakeMaterial materials[OBJECTS];
    S_FakeLevel levels[OBJECTS];
    S_FakeMesh meshes[OBJECTS];
} g_scenery, g_sceneryStart;
void *g_textureVt[4], *g_materialVt[20], *g_groupVt[8], *g_levelVt[12], *g_meshVt[8], *g_streamVt[24];
S_Fake g_stream{g_streamVt};
void *g_videoTexture = &g_scenery.textures[0];
int g_streamState, g_streamOpen;
template <class T> int IndexIn(const T (&list)[OBJECTS], const void *p)
{
    for (int i = 0; i < OBJECTS; ++i)
        if (p == &list[i])
            return i;
    return -1;
}
std::string EngineName(const void *p)
{
    if (p == &g_stream)
        return "stream";
    if (IndexIn(g_scenery.textures, p) >= 0)
        return "texture" + std::to_string(IndexIn(g_scenery.textures, p));
    if (IndexIn(g_scenery.materials, p) >= 0)
        return "material" + std::to_string(IndexIn(g_scenery.materials, p));
    if (IndexIn(g_scenery.levels, p) >= 0)
        return "level" + std::to_string(IndexIn(g_scenery.levels, p));
    if (IndexIn(g_scenery.meshes, p) >= 0)
        return "mesh" + std::to_string(IndexIn(g_scenery.meshes, p));
    return "";
}
void __stdcall Unexpected(void *o) { Log("%s: another slot", Name(o).c_str()); }
uint32_t __stdcall F_ReleaseRef(void *f)
{
    Log("%s Release", Name(f).c_str());
    return uint32_t(--static_cast<I3D_frame *>(f)->m_refCount);
}
uint32_t __stdcall F_VisualType(void *f) { return At<uint32_t>(f, PROPS); }
void __stdcall F_SelectLightmap(void *f, int index)
{
    Log("%s SelectLightmap %d", Name(f).c_str(), index);
    Put(f, 0x210, index);
}
uint32_t __stdcall T_Release(S_FakeTexture *t)
{
    Log("%s Release", Name(t).c_str());
    return uint32_t(--t->refs);
}
void __stdcall M_SetTexture(S_FakeMaterial *m, S_FakeTexture *t)
{
    Log("%s SetTexture %s", Name(m).c_str(), Name(t).c_str());
    m->texture = t;
}
void __stdcall M_Resolve(S_FakeMaterial *m)
{
    Log("%s ResolveTexture", Name(m).c_str());
    m->flags &= ~I3DMATERIAL_TEXTURE_PENDING_BIT;
    m->texture = &g_scenery.textures[(m - g_scenery.materials + 1) % OBJECTS];
}
S_FakeLevel *__stdcall ME_GetLevel(S_FakeMesh *m, int index)
{
    Log("%s GetLevel %d", Name(m).c_str(), index);
    return m->level;
}
S_FakeGroup *__stdcall L_GetFaceGroup(S_FakeLevel *l, int index)
{
    Log("%s GetFaceGroup %d", Name(l).c_str(), index);
    return index < 0 || index >= 4 || ((l->absent >> index) & 1) ? nullptr : &l->groups[index];
}
void *__stdcall G_CreateStream(void *)
{
    Log("graph CreateStream");
    return &g_stream;
}
template <int SLOT> int __stdcall ST_Call(void *)
{
    Log("stream slot %x", SLOT);
    return SLOT == 0x2C ? g_streamState : 0;
}
HRESULT __stdcall ST_Open(void *, const char *name, uint32_t flags)
{
    Log("stream Open %s %x -> %d", name, flags, g_streamOpen);
    return g_streamOpen;
}
void **__stdcall ST_Texture(void *)
{
    Log("stream GetVideoTexture");
    return &g_videoTexture;
}
void __stdcall ST_UpdateVideo(void *, int value) { Log("stream UpdateVideo %d", value); }

// The frames' names; the scene finds the even ones, the driver all but every fifth.
std::string g_frameNames[FRAMES];
I3D_frame *FrameNamed(const char *name)
{
    for (int i = 0; i < FRAMES; ++i)
        if (g_frameNames[i] == name)
            return FrameAt(i);
    return nullptr;
}
I3D_frame *FindInScene(const char *name)
{
    I3D_frame *const f = FrameNamed(name);
    return f && FrameIndex(f) % 2 == 0 ? f : nullptr;
}
void *__stdcall D_FindFrame(void *, void *scene, const char *name)
{
    Log("driver FindFrame %d %s", scene == &g_sceneObject, name);
    I3D_frame *const f = FrameNamed(name);
    return f && FrameIndex(f) % 5 ? f : nullptr;
}
void *__cdecl O_GetGame() { return g_game[g_side]; }
void SetScene(void *scene) { Put(g_game[g_side], g_side ? OFS(C_game, m_scene) : 0x18u, scene); }

template <size_t N> void FillVt(void *(&vt)[N])
{
    for (void *&s : vt)
        s = reinterpret_cast<void *>(Unexpected);
}
void EngineSetUp()
{
    for (int i = 0; i < FRAMES; ++i)
        g_frameNames[i] = (i & 4 ? "Frame " : "f") + std::to_string(i);
    g_partName = EngineName;
    g_findFrame = FindInScene;
    FillVt(g_bigDriverVt);
    g_bigDriverVt[0x88 / 4] = reinterpret_cast<void *>(D_FindFrame);
    g_driver.vt = g_bigDriverVt;
    g_graphVt[0x38 / 4] = reinterpret_cast<void *>(G_CreateStream);
    g_frameVt[0x00 / 4] = reinterpret_cast<void *>(F_ReleaseRef);
    g_frameVt[0x04 / 4] = reinterpret_cast<void *>(F_VisualType);
    g_frameVt[0xC8 / 4] = reinterpret_cast<void *>(F_SelectLightmap);
    FillVt(g_textureVt);
    FillVt(g_materialVt);
    FillVt(g_groupVt);
    FillVt(g_levelVt);
    FillVt(g_meshVt);
    FillVt(g_streamVt);
    g_textureVt[0] = reinterpret_cast<void *>(T_Release);
    g_materialVt[0x1C / 4] = reinterpret_cast<void *>(M_SetTexture);
    g_materialVt[0x44 / 4] = reinterpret_cast<void *>(M_Resolve);
    g_meshVt[0x04 / 4] = reinterpret_cast<void *>(ME_GetLevel);
    g_levelVt[0x14 / 4] = reinterpret_cast<void *>(L_GetFaceGroup);
    g_streamVt[0x04 / 4] = reinterpret_cast<void *>(ST_Call<0x04>);
    g_streamVt[0x0C / 4] = reinterpret_cast<void *>(ST_Open);
    g_streamVt[0x14 / 4] = reinterpret_cast<void *>(ST_Call<0x14>);
    g_streamVt[0x18 / 4] = reinterpret_cast<void *>(ST_Call<0x18>);
    g_streamVt[0x2C / 4] = reinterpret_cast<void *>(ST_Call<0x2C>);
    g_streamVt[0x48 / 4] = reinterpret_cast<void *>(ST_Texture);
    g_streamVt[0x4C / 4] = reinterpret_cast<void *>(ST_UpdateVideo);
    RedirectOriginal(0x006987d0, Fn(O_GetGame));
    new (g_game[1] + OFS(C_game, m_missionName)) C_str("Africa1");
    for (g_side = 0; g_side < 2; ++g_side)
        SetScene(&g_sceneObject);
    g_side = 0;
    // (The same string for the original: its pointer.)
    std::memcpy(g_game[0] + 0x6A, g_game[1] + OFS(C_game, m_missionName), 4);
}

// Frames with their names, types, parents, meshes; the meshes' levels, face groups, materials, textures.
void RandomScenery()
{
    S_Scenery &s = g_scenery;
    std::memset(static_cast<void *>(&s), 0, sizeof s);
    for (int i = 0; i < OBJECTS; ++i) {
        s.textures[i].vt = g_textureVt;
        s.textures[i].refs = 1;
        s.materials[i] = {g_materialVt, 1, (P(0.3) ? I3DMATERIAL_TEXTURE_PENDING_BIT : 0u) | (U32() & 0xFFFF),
                          P(0.8) ? &s.textures[I(0, OBJECTS - 1)] : nullptr};
        S_FakeLevel &l = s.levels[i];
        l.vt = g_levelVt;
        l.count = I(0, 4);
        l.first = P(0.85) ? l.groups : nullptr;
        for (S_FakeGroup &g : l.groups)
            g = {g_groupVt, P(0.8) ? &s.materials[I(0, OBJECTS - 1)] : nullptr, 0, nullptr};
        l.absent = P(0.3) ? U32() & 15 : 0;
        s.meshes[i] = {g_meshVt, P(0.85) ? &s.levels[I(0, OBJECTS - 1)] : nullptr};
    }
    static const uint32_t TYPES[] = {I3DVISUAL_LMAP, I3DVISUAL_LMAP, I3DVISUAL_LMAP, I3DVISUAL_MORPH, I3DVISUAL_SINGLEMESH, I3DVISUAL_SINGLEMORPH,
                                     I3DVISUAL_OBJECT, 0x44524242, 0};
    for (int i = 0; i < FRAMES; ++i) {
        std::memset(g_arena.frames[i], 0, FRAME_BYTES);
        Put(g_arena.frames[i], 0, &g_frameVt[0]);
        I3D_frame *const f = FrameAt(i);
        f->m_refCount = 10;
        f->m_name = g_frameNames[i].c_str();
        f->m_type = E_I3D_FRAME_TYPE(P(0.7) ? FRAME_VISUAL : P(0.5) ? FRAME_MODEL : 6);
        f->m_parent = i && P(0.7) ? FrameAt(I(0, i - 1)) : nullptr;
        Put(f, 0x11C, I(0, 3));
        Put(f, 0x1D0, (U32() & ~0x800u) | (P(0.8) ? 0x800u : 0u));
        Put(f, 0x1E0, P(0.85) ? &s.meshes[I(0, OBJECTS - 1)] : nullptr);
        Put(f, 0x210, I(0, 2));
        Put(f, PROPS, Pick(TYPES));
    }
    g_arenaStart = g_arena;
    g_sceneryStart = g_scenery;
}
// `run` on each side from the same scenery, what it leaves compared.
void RunScenery(const char *name, const std::function<void()> &run)
{
    static S_Arena arenas[2];
    static S_Scenery sceneries[2];
    RunSides(name, [] {
        g_arena = g_arenaStart;
        g_scenery = g_sceneryStart;
        ResetFiles();
    }, [&] {
        run();
        arenas[g_side] = g_arena;
        sceneries[g_side] = g_scenery;
    });
    CompareArenas(arenas[0], arenas[1]);
    CHECK(std::memcmp(&sceneries[0], &sceneries[1], sizeof(S_Scenery)) == 0, "the meshes differ");
}

// A name's chunk data: ended, or short of it or nothing where `buffer` (its kind's, as the names so far left it) ends it.
std::string NameData(const std::string &name, std::string &buffer)
{
    std::string data = Text(name) + (P(0.1) ? RandomBytes(I(1, 5)) : "");
    std::replace(data.begin(), data.end(), '%', 'p');
    if (P(0.15)) {
        const std::string part = P(0.5) ? "" : name.substr(0, size_t(I(0, int(name.size()))));
        if (part.size() < buffer.size() && buffer.find(char(0), part.size()) != std::string::npos)
            data = part;
    }
    buffer = data.substr(0, 999) + (buffer.size() > data.size() ? buffer.substr(data.size()) : "");
    return data;
}
std::string RandomFrameName() { return P(0.05) ? "none" : P(0.02) ? std::string(size_t(I(990, 998)), 'n') : g_frameNames[I(0, 11)]; }
std::string OtherCase(std::string s)
{
    for (char &c : s)
        c = char(P(0.5) ? std::toupper(c) : std::tolower(c));
    return s;
}
// The file's outer chunk said longer or shorter than it is, zeros after it (for files whose names' kinds were all read).
void SpoilFile(std::string &file)
{
    if (P(0.5))
        Put(&file[0], 2, uint32_t(int(file.size()) + I(-7, 7)));
    if (P(0.5))
        file += std::string(size_t(I(1, 8)), '\0');
}

// Whether a loader's loop over the file's outer chunk ends: it goes on past the chunk's end, so a chunk entered and not
// left (`leavesAll` false: any but 0x100 and 0x110) hangs it at the file's end, one left at its own start where it is.
// And whether each name it reads ends within what the names of its kind wrote so far, without a %.
bool LoaderEnds(const std::string &file, bool leavesAll)
{
    const int size = int(file.size());
    if (size < 6)
        return true;
    std::vector<int> ends = {At<int>(file.data(), 2)};
    int at = 6, id = -1;
    std::map<int, std::string> buffers;
    for (int step = 0; step < 250; ++step) {
        if (ends.empty() || at == -1 || at == ends.back())
            return true;
        if (at >= 0 && at + 6 <= size) {
            id = At<uint16_t>(file.data(), uint32_t(at));
            ends.push_back(at + At<int>(file.data(), uint32_t(at) + 2));
            at += 6;
        } else if (at >= 0 && at < size) {
            at = size;
        }
        if (id == 0x100 || id == 0x110 || id == 0x44C || id == 0x4B0) {
            const int left = std::min(ends.back() - at, 999);
            const std::string data = left > 0 && at >= 0 && at < size ? file.substr(size_t(at), size_t(left)) : "";
            std::string &buffer = buffers[id];
            buffer = data + (buffer.size() > data.size() ? buffer.substr(data.size()) : "");
            const size_t end = buffer.find(char(0));
            if (end == std::string::npos || buffer.find('%') < end)
                return false;
        }
        if (leavesAll || id == 0x100 || id == 0x110) {
            at = ends.back();
            ends.pop_back();
        }
    }
    return false;
}

std::string GroupsFile()
{
    static const char *const GROUPS[] = {"Cellar", "hall", "Room 1", "room 2"};
    std::string body, groupBuffer, frameBuffer;
    bool firstGroup = true, firstFrame = true;
    for (int n = I(0, 14); n > 0; --n) {
        if (firstGroup || P(0.3)) {
            body += Chunk(0x100, NameData(OtherCase(!firstGroup && P(0.1) ? "" : Pick(GROUPS)), groupBuffer));
            firstGroup = false;
        } else if (!firstFrame && P(0.05)) {
            body += Bytes(uint16_t(I(0, 0xFF))) + Bytes(uint32_t(6 + I(0, 40)));   // (entered, not left)
        } else {
            body += Chunk(0x110, NameData(P(0.2) ? OtherCase(RandomFrameName()) : RandomFrameName(), frameBuffer));
            firstFrame = false;
        }
    }
    std::string file = Chunk(0x99, body);
    if (!firstFrame && P(0.2))
        SpoilFile(file);
    return file;
}
void Lightmaps()
{
    RandomScenery();
    std::string file = GroupsFile();
    while (!LoaderEnds(file, false))
        file = GroupsFile();
    const int count = I(0, 4);
    std::string save = Bytes(count);
    for (int k = 0; k < count; ++k) {
        const std::string name = P(0.05) ? std::string(size_t(I(1020, 1022)), 'n') : RandomFrameName();
        save += Bytes(I(0, 3));
        if (k == count - 1 && count <= 2 && P(0.3)) {   // (the last cut off: in its lightmap, before its name)
            if (P(0.5))
                // (3 or 4 bytes: with 1 or 2 the length reads from the lightmap's bytes and the name not at all,
                // so both sides look up an unwritten stack buffer: garbage, not a difference)
                save.resize(save.size() - size_t(I(3, 4)));
            break;
        }
        save += P(0.1) ? Bytes(uint16_t(0)) : Bytes(uint16_t(name.size() + 1)) + Text(name);
    }
    if (P(0.03))
        save.clear();
    const int ops = I(2, 8);
    int op[8], frame[8], lightmap[8];
    std::string group[8];
    bool flag[8];
    for (int k = 0; k < 8; ++k) {
        op[k] = k == 0 ? 0 : I(0, 20);
        frame[k] = I(-1, 5);
        lightmap[k] = I(0, 2);
        group[k] = OtherCase(Pick({"Cellar", "hall", "Room 1", "room 2"}));
        flag[k] = P(0.5);
    }
    RunScenery("Lightmaps", [&] {
        alignas(16) uint8_t original[0x2C];
        std::memset(original, 0xCD, sizeof original);
        alignas(16) uint8_t portBytes[sizeof(C_LightMapGroupsModule)];
        C_LightMapGroupsModule &port = *reinterpret_cast<C_LightMapGroupsModule *>(portBytes);
        if (g_side)
            new (portBytes) C_LightMapGroupsModule(MODULE_LIGHTMAP_GROUPS, "LMapsGrp");
        else
            This<void *>(0x0048cb10, original, int(MODULE_LIGHTMAP_GROUPS), "LMapsGrp");
        const auto state = [&] {
            struct S_OrigGroup {
                const char *name;
                uint32_t frames[4];
            };
            if (g_side) {
                for (const S_LightmapGroup *g : port.m_groups) {
                    Log(" group '%s'", g->name.c_str());
                    for (const C_str &f : g->frames)
                        Log("  '%s'", f.c_str());
                }
                for (const S_LightmapChange *c : port.m_changes)
                    Log(" change %s %d", Name(c->frame).c_str(), c->original);
                return;
            }
            for (const S_OrigGroup *g : OrigVector<const S_OrigGroup *>(original + 0x0C)) {
                Log(" group '%s'", CStr(&g->name));
                for (const char *f : OrigVector<const char *>(g->frames))
                    Log("  '%s'", CStr(&f));
            }
            for (const void *c : OrigVector<const void *>(original + 0x1C))
                Log(" change %s %d", Name(At<void *>(c, 0)).c_str(), At<int>(c, 4));
        };
        const auto find = [&](const char *name) -> void * { return g_side ? port.FindGroup(name) : This<void *>(0x0041d5e0, original, name); };
        const auto setGroup = [&](void *g, int index) {
            g_side ? port.SetGroupLightmap(static_cast<S_LightmapGroup *>(g), index) : This<void>(0x0048d4e0, original, g, index);
        };
        for (int k = 0; k < ops; ++k) {
            I3D_frame *const f = frame[k] < 0 ? nullptr : FrameAt(frame[k]);
            Log("op %d", op[k]);
            switch (op[k]) {
            case 0: {
                g_files["scene"] = file;
                C_chunk chunk;
                chunk.Open("scene", false);
                uint16_t id = 0;
                chunk.Descend(id);
                Log("loaded %d", g_side ? port.LoadGroups(&chunk) : This<bool>(0x0048cd70, original, &chunk));
                LogChunk(chunk);
                break;
            }
            case 1: Log("loaded %d", g_side ? port.LoadGroups(nullptr) : This<bool>(0x0048cd70, original, static_cast<void *>(nullptr))); break;
            case 2: g_side ? port.FreeMissionData(flag[k]) : This<void>(0x0048cb70, original, flag[k]); break;
            case 3: g_side ? port.StopMission(flag[k]) : This<void>(0x0048cb60, original, flag[k]); break;
            case 4: g_side ? port.RestartMission(flag[k]) : This<void>(0x0048c790, original, flag[k]); break;
            case 5: {
                C_chunk chunk;
                chunk.Open("save", true);
                Log("saved %d", g_side ? port.SaveGame(chunk) : This<bool>(0x0048c820, original, &chunk));
                LogChunk(chunk);
                LogFile("save");
                break;
            }
            case 6: {
                g_files["load"] = Chunk(8, save);
                C_chunk chunk;
                chunk.Open("load", false);
                uint16_t id = 0;
                chunk.Descend(id);
                Log("loaded %d", g_side ? port.LoadGame(chunk) : This<bool>(0x0048c920, original, &chunk));
                LogChunk(chunk);
                break;
            }
            case 7: Log("found %d %d", find(nullptr) != nullptr, find("nothing") != nullptr); break;
            case 8: setGroup(nullptr, 1); break;
            case 9:
            case 10:
            case 11:
            case 12:
            case 13: {
                void *const g = find(group[k].c_str());
                Log("%s: %s", group[k].c_str(), !g ? "none" : g_side ? static_cast<S_LightmapGroup *>(g)->name.c_str() : CStr(g));
                if (op[k] == 9)
                    SetScene(nullptr);
                setGroup(g, lightmap[k]);
                SetScene(&g_sceneObject);
                break;
            }
            default: g_side ? port.SetFrameLightmap(f, lightmap[k]) : This<void>(0x0048d270, original, f, lightmap[k]); break;
            }
            state();
        }
        // (What is left dropped first: the destructor frees the vectors only.)
        g_side ? port.FreeMissionData(false) : This<void>(0x0048cb70, original, false);
        g_side ? port.~C_LightMapGroupsModule() : This<void>(0x0048cd30, original);
    });
    // The port's fix: a frame before the first group.
    g_case = "Lightmaps, fix";
    ResetFiles();
    g_files["scene"] = Chunk(0x99, Chunk(0x110, Text("f1")) + Chunk(0x100, Text("g")) + Chunk(0x110, Text("f2")));
    C_chunk chunk;
    chunk.Open("scene", false);
    uint16_t id;
    chunk.Descend(id);
    C_LightMapGroupsModule &module = *GetLightMapGroups();
    CHECK(&module == &g_lightMapGroupsModule && module.LoadGroups(&chunk) && module.m_groups.size() == 1 && module.m_groups[0]->frames.size() == 1 &&
              module.GetId() == MODULE_LIGHTMAP_GROUPS && std::strcmp(module.GetName(), "LMapsGrp") == 0,
          "a frame before the first group");
    // (Long names: 999 characters kept, the original's without an end; 1000 without a 0 after them.)
    for (const size_t length : {998u, 999u, 1000u, 1010u}) {
        const std::string name(length, 'n'), data = length == 1000 ? name : Text(name);
        g_files["scene"] = Chunk(0x99, Chunk(0x100, data));
        C_chunk named;
        named.Open("scene", false);
        named.Descend(id);
        CHECK(module.LoadGroups(&named) && module.m_groups.size() == 1 && module.m_groups[0]->name.Size() == std::min<size_t>(length, 999), "a group's name of %u",
              unsigned(length));
        g_files["missions\\Africa1\\meshplayer.bin"] = Chunk(0x3E8, Chunk(0x44C, data));
        C_MeshPlayer player;
        g_side = 1;
        player.Load();
        g_side = 0;
        CHECK(player.m_movie.Size() == std::min<size_t>(length, 999), "a movie's name of %u", unsigned(length));
    }
}

std::string MeshPlayerFile()
{
    std::string body, movieBuffer, frameBuffer;
    bool firstMovie = true, firstFrame = true;
    for (int n = I(0, 9); n > 0; --n) {
        if (P(0.25)) {
            body += Chunk(0x44C, NameData(Pick({"movie.bik", "Cinema 2.bik", ""}), movieBuffer));
            firstMovie = false;
        } else if (P(0.9)) {
            body += Chunk(0x4B0, NameData(RandomFrameName(), frameBuffer));
            firstFrame = false;
        } else {
            body += Chunk(I(0x300, 0x600) | 1, RandomBytes(I(0, 9)));
        }
    }
    std::string file = Chunk(0x3E8, body);
    if (!firstMovie && !firstFrame && P(0.2))
        SpoilFile(file);
    if (P(0.03))
        file = file.substr(0, size_t(I(0, 5)));
    return file;
}
void MeshPlayer()
{
    if (!OriginalHas(0x00484100))                           // (the server has no mesh player)
        return;
    RandomScenery();
    std::string file = MeshPlayerFile();
    while (!LoaderEnds(file, true))
        file = MeshPlayerFile();
    const bool present = P(0.95);
    const int open = P(0.15) ? -1 : 0, ops = I(1, 6);
    int op[6], opState[6], stamp[6];
    for (int k = 0; k < 6; ++k) {
        op[k] = k == 0 ? 0 : I(0, 6);
        opState[k] = I(0, 2);
        stamp[k] = I(0, 5);
    }
    RunScenery("MeshPlayer", [&] {
        g_files.clear();
        if (present)
            g_files["missions\\Africa1\\meshplayer.bin"] = file;
        uint32_t original[10];
        std::memset(original, 0xCD, sizeof original);
        alignas(8) uint8_t portBytes[sizeof(C_MeshPlayer)];
        C_MeshPlayer &port = *reinterpret_cast<C_MeshPlayer *>(portBytes);
        g_side ? void(new (portBytes) C_MeshPlayer) : void(This<void *>(0x00484100, original));
        for (int k = 0; k < ops; ++k) {
            Log("op %d", op[k]);
            g_streamOpen = k == 0 ? open : 0;
            g_streamState = opState[k];
            Put(&g_sceneObject, 0x11C, stamp[k]);
            if (op[k] == 0)
                g_side ? port.Load() : This<void>(0x00484260, original);
            else if (op[k] == 1)
                g_side ? port.Free() : This<void>(0x00484ae0, original);
            else
                g_side ? port.Update(40) : This<void>(0x00484a70, original, 40);
            std::vector<void *> frames, textures;
            if (g_side) {
                frames.assign(port.m_frames.begin(), port.m_frames.end());
                textures.assign(port.m_textures.begin(), port.m_textures.end());
            } else {
                frames = OrigVector<void *>(original + 2);
                textures = OrigVector<void *>(original + 6);
            }
            Log("stream %s movie '%s'", Name(g_side ? static_cast<void *>(port.m_stream) : At<void *>(original, 0)).c_str(),
                g_side ? port.m_movie.c_str() : CStr(original + 1));
            for (void *f : frames)
                Log(" frame %s", Name(f).c_str());
            for (void *t : textures)
                Log(" texture %s", Name(t).c_str());
        }
        g_side ? port.~C_MeshPlayer() : This<void>(0x004841e0, original);
        Log("open files %u", unsigned(g_openFiles.size()));
    });
}

void TShift()
{
    RandomScenery();
    const int ops = I(1, 12);
    int op[12], frame[12], mesh[12];
    S_TShiftEntry entry[12];
    for (int k = 0; k < 12; ++k) {
        op[k] = I(0, 13);
        frame[k] = P(0.1) ? -1 : I(0, 7);
        mesh[k] = I(0, OBJECTS - 1);
        entry[k] = {nullptr, nullptr, P(0.5), P(0.5), I(0, 99), I(0, 99), I(0, 99), I(1, 99)};
    }
    static_assert(sizeof(S_TShiftEntry) == 0x1C, "S_TShiftEntry");
    RunScenery("TShift", [&] {
        alignas(8) uint8_t original[0x1C];
        std::memset(original, 0xCD, sizeof original);
        alignas(8) uint8_t portBytes[sizeof(C_TShiftModule)];
        C_TShiftModule &port = *reinterpret_cast<C_TShiftModule *>(portBytes);
        g_side ? void(new (portBytes) C_TShiftModule(MODULE_TSHIFT, "TShift")) : void(This<void *>(0x0048e1f0, original, int(MODULE_TSHIFT), "TShift"));
        for (int k = 0; k < ops; ++k) {
            I3D_frame *const f = frame[k] < 0 ? nullptr : FrameAt(frame[k]);
            I3D_mesh *const m = reinterpret_cast<I3D_mesh *>(&g_scenery.meshes[mesh[k]]);
            Log("op %d", op[k]);
            switch (op[k]) {
            case 0: g_side ? port.FreeMissionData(frame[k] > 0) : This<void>(0x0048e190, original, frame[k] > 0); break;
            case 1: Log("-> %d", g_side ? port.HasFrame(f) : This<bool>(0x0048e2d0, original, f)); break;
            case 2: Log("-> %d", g_side ? port.HasMesh(m) : This<bool>(0x0048e280, original, m)); break;
            case 3: {
                const S_TShiftEntry *const e = g_side ? port.GetEntry(m) : This<S_TShiftEntry *>(0x0048e780, original, m);
                Log("-> %d", e ? int(e - (g_side ? port.m_entries.data() : At<S_TShiftEntry *>(original, 0x10))) : -1);
                break;
            }
            case 4: g_side ? port.RemoveMesh(m) : This<void>(0x0048e580, original, m); break;
            case 5: g_side ? port.RemoveFrame(f) : This<void>(0x0048e620, original, f); break;
            case 6: g_side ? port.RemoveModel(f) : This<void>(0x0048e6d0, original, f); break;
            case 7:
            case 8:
            case 9: g_side ? port.AddVisual(f, m) : This<void>(0x0048e330, original, f, m); break;
            default: {
                S_TShiftEntry e = entry[k];
                e.mesh = m;
                e.frame = f;
                g_side ? port.AddEntry(e) : void(This<void *>(0x006d39f0, original + 0x0C, At<void *>(original, 0x14), &e));
                break;
            }
            }
            for (const S_TShiftEntry &e : g_side ? port.m_entries : OrigVector<S_TShiftEntry>(original + 0x0C))
                Log(" %s %s %d %d %d %d %d %d", Name(e.mesh).c_str(), Name(e.frame).c_str(), e.on, e.unknown18 ? e.reverse : 0, e.unknown0C, e.unknown10,
                    e.unknown14, e.unknown18);
        }
        g_side ? port.~C_TShiftModule() : This<void>(0x0048e250, original);
    });
    CHECK(g_tshiftModule.GetId() == MODULE_TSHIFT && std::strcmp(g_tshiftModule.GetName(), "TShift") == 0, "the module");
}
}  // namespace H

namespace H {
// game/copy_protection.cpp's frames' game data: set, freed, freed over a scene (its EnumFrames: any other slot logs).
void *g_dataSceneVt[40];
S_Fake g_dataScene{g_dataSceneVt};
template <int SLOT> void __stdcall DS_Slot(void *) { Log("scene slot %x", SLOT * 4); }
template <int... S> void FillDataScene(std::integer_sequence<int, S...>)
{
    ((g_dataSceneVt[S] = reinterpret_cast<void *>(DS_Slot<S>)), ...);
}
int g_enumStop;
void __stdcall DS_EnumFrames(void *, uint32_t(__stdcall *callback)(I3D_frame *, void *), void *context, uint32_t mask, uint32_t flags)
{
    Log("scene EnumFrames %p %x %x", context, mask, flags);
    for (int i = 0; i < 8; ++i)
        Log(" %d -> %u", i, callback(FrameAt(i), context));
}
void LogFrameData(const void *before[8])
{
    for (int i = 0; i < 8; ++i) {
        const S_FrameData *const d = At<const S_FrameData *>(FrameAt(i), 0xEC);
        Log("frame %d: %s%s", i, d ? Hex(Bytes(*d)).c_str() : "none", d && d == before[i] ? " (the same block)" : "");
    }
}
void FrameData()
{
    static_assert(offsetof(I3D_frame, m_data) == 0xEC && sizeof(S_FrameData) == 0x20, "the frame's data");
    if (g_dataSceneVt[0] == nullptr) {
        FillDataScene(std::make_integer_sequence<int, 40>());
        g_dataSceneVt[0x44 / 4] = reinterpret_cast<void *>(DS_EnumFrames);
    }
    const int ops = I(1, 10);
    int op[10], frame[10];
    S_FrameData data[10];
    for (int k = 0; k < 10; ++k) {
        op[k] = I(0, 9);
        frame[k] = I(0, 7);
        for (uint32_t o = 0; o < 0x20; o += 4)
            Put(&data[k], o, U32());
    }
    RunSides("FrameData", [] {
        for (int i = 0; i < 8; ++i)
            Put(FrameAt(i), 0xEC, static_cast<void *>(nullptr));
    }, [&] {
        const void *before[8];
        for (int k = 0; k < ops; ++k) {
            for (int i = 0; i < 8; ++i)
                before[i] = At<const void *>(FrameAt(i), 0xEC);
            I3D_frame *const f = FrameAt(frame[k]);
            I3D_scene *const scene = op[k] == 9 ? nullptr : reinterpret_cast<I3D_scene *>(&g_dataScene);
            Log("op %d %d", op[k], frame[k]);
            if (op[k] < 5)
                g_side ? SetFrameData(f, data[k]) : Fast<void>(0x006e9ea0, f, &data[k]);
            else if (op[k] < 7)
                g_side ? FreeFrameData(f) : Fast<void>(0x006e9ef0, f);
            else
                g_side ? FreeAllFrameData(scene) : Fast<void>(0x006e9f20, scene);
            LogFrameData(before);
        }
        for (int i = 0; i < 8; ++i)
            g_side ? FreeFrameData(FrameAt(i)) : Fast<void>(0x006e9ef0, FrameAt(i));
    });
}
}  // namespace H

C_game *GetGame() { return reinterpret_cast<C_game *>(H::O_GetGame()); }
