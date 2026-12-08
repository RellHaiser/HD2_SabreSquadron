// game/actor.cpp: an actor made, given a frame, (de)activated, saved and loaded, its seat's ammunition, its box, its end;
// the frames a small tree in the arena, their engine calls logged.
namespace H {
alignas(16) uint8_t g_origActor[0x100];
alignas(16) uint8_t g_game[2][sizeof(C_game) + 16];
void *g_origActorVt[0x40], *g_storeVt[0x20], *g_boxContainerVt[2][0x20], *g_defVt[2][0x20];
constexpr int PROPS = 0x300;   // a frame's visual type, kept past the engine's fields

struct T_Actor : C_Actor {
    explicit T_Actor(E_ActorType type) : C_Actor(type) {}
    void CopyFrom(const C_Actor *source) override { C_Actor::CopyFrom(source); }
    void StartMission(bool) override {}
    void StopMission(bool) override {}
    void RestartMission(bool) override {}
    bool HasSeatWeapon(int seat) override;
    C_ItemDef *GetSeatWeaponDef(int seat) override;
};
T_Actor *g_portActor;
std::string ActorName(const void *p) { return p == (g_side ? static_cast<const void *>(g_portActor) : g_origActor) ? "actor" : "?"; }
struct S_SeatWorld {
    bool weapon;
    int ammo, slots;
    int count[4], type[4];
} g_seat;
void *g_def[2];
alignas(16) uint8_t g_item[4][0x40];

bool TC SeatWeapon(void *, int seat) { Log("HasSeatWeapon %d", seat); return g_seat.weapon; }
void *TC SeatWeaponDef(void *, int seat) { Log("GetSeatWeaponDef %d", seat); return &g_def[g_side]; }
int TC DefAmmo(void *) { return g_seat.ammo; }

// The vehicles' item store, the original's (the port's is C_ItemStore itself, its members below).
void *TC StoreDelete(void *s, int flags)
{
    Log("store deleted, max weight %s", FloatText(At<float>(s, 8)).c_str());
    if (flags & 1)
        std::free(s);
    return s;
}
void TC StoreMaxWeight(void *s, float w) { Put(s, 8, w); }
void *TC StoreMake(void *s, int kind)
{
    Log("store made %d", kind);
    Put(s, 0, g_storeVt);
    Put(s, 8, 100.0f);
    return s;
}
// The container the seat's ammunition is in.
std::vector<C_Item *> g_portSlots[4];
struct S_OrigVector {
    void *allocator, **begin, **end, **capacity;
} g_origSlots[4];
void *g_origSlotList[4], *g_slotItems[4][4], *g_boxContainer[2];
void *TC ContainerSlots(void *) { return g_side ? static_cast<void *>(g_portSlots) : static_cast<void *>(g_origSlotList); }
int TC ContainerSlotCount(void *) { return g_seat.slots; }

void TC ActorsSetActive(void *module, void *actor, bool on)
{
    const void *const want = g_side ? static_cast<const void *>(&g_actorsModule) : OriginalAt<const void *>(0x0089b4b0);
    Log("actors %d SetActorActive %s %d", module == want, ActorName(actor).c_str(), on);
}
void TC TemporarySetActive(void *module, void *actor, bool on)
{
    const void *const want = g_side ? static_cast<const void *>(&g_temporaryActors) : OriginalAt<const void *>(0x0089b5d0);
    Log("temporary %d SetActorActive %s %d", module == want, ActorName(actor).c_str(), on);
}
void FC ForgetActorLog(void *actor) { Log("ForgetActor %s", ActorName(actor).c_str()); }
bool SaveItems(void *actor, C_chunk &chunk)
{
    Log("SaveActorItems %s", ActorName(actor).c_str());
    chunk.WriteChunk(0x99, uint32_t(0x1234567));
    return true;
}
bool LoadItems(void *actor, C_chunk &chunk)
{
    Log("LoadActorItems %s", ActorName(actor).c_str());
    LogChunk(chunk);
    return true;
}
bool TC SaveItemsOrig(void *, void *actor, C_chunk *chunk) { return SaveItems(actor, *chunk); }
bool TC LoadItemsOrig(void *, void *actor, C_chunk *chunk) { return LoadItems(actor, *chunk); }
void *__cdecl O_GetGame() { return g_game[g_side]; }

uint32_t g_linkLost;   // (a bit for each LinkTo: the frame stays without a parent)
int g_links;
void __stdcall F_LinkParent(void *f, void *parent, uint32_t flags)
{
    const bool lost = ((g_linkLost >> (g_links++ % 32)) & 1) != 0;
    Log("%s LinkTo %s %u%s", Name(f).c_str(), Name(parent).c_str(), flags, lost ? " lost" : "");
    static_cast<I3D_frame *>(f)->m_parent = lost ? nullptr : static_cast<I3D_frame *>(parent);
}
uint32_t __stdcall F_VisualType(void *f) { return At<uint32_t>(f, PROPS); }
void __stdcall F_LocalBound(void *f)
{
    Log("%s UpdateLocalBound", Name(f).c_str());
    Put(f, 0x1D0, At<uint32_t>(f, 0x1D0) | 0x20000u);
    Put(f, 0x1B0, At<float>(f, 0x1B0) + 0.5f);
}
void __stdcall SC_UpdateSector(void *, void *f, const S_vector &pos) { Log("scene UpdateFrameSector %s %s", Name(f).c_str(), VecText(pos).c_str()); }
uint32_t g_findSeed;
I3D_frame *FindByName(const char *name)
{
    const uint32_t h = Hash(name, g_findSeed);
    return h % 3 ? FrameAt(8 + int(h >> 8) % 4) : nullptr;
}

void ActorSetUp()
{
    void **const vt = OriginalAt<void **>(0x008137f0);
    for (int i = 0; i < 56; ++i)
        g_origActorVt[i] = vt[i];
    g_origActorVt[0x98 / 4] = reinterpret_cast<void *>(SeatWeapon);
    g_origActorVt[0xB4 / 4] = reinterpret_cast<void *>(SeatWeaponDef);
    g_storeVt[0] = reinterpret_cast<void *>(StoreDelete);
    g_storeVt[1] = reinterpret_cast<void *>(StoreMaxWeight);
    g_boxContainerVt[0][0x3C / 4] = reinterpret_cast<void *>(ContainerSlots);
    g_boxContainerVt[0][0x44 / 4] = reinterpret_cast<void *>(ContainerSlotCount);
    g_boxContainerVt[1][Slot(&C_ItemContainer::GetSlots)] = reinterpret_cast<void *>(ContainerSlots);
    g_boxContainerVt[1][Slot(&C_ItemContainer::GetSlotCount)] = reinterpret_cast<void *>(ContainerSlotCount);
    g_defVt[0][0x18 / 4] = reinterpret_cast<void *>(DefAmmo);
    g_defVt[1][Slot(&C_ItemDef::GetAmmoItemId)] = reinterpret_cast<void *>(DefAmmo);
    for (int s = 0; s < 2; ++s) {
        g_boxContainer[s] = g_boxContainerVt[s];
        g_def[s] = g_defVt[s];
        Put(g_game[s], s ? OFS(C_game, m_scene) : 0x18u, static_cast<void *>(&g_scene));
    }
    g_frameVt[0x04 / 4] = reinterpret_cast<void *>(F_VisualType);
    g_frameVt[0x38 / 4] = reinterpret_cast<void *>(F_LinkParent);
    g_frameVt[0x90 / 4] = reinterpret_cast<void *>(F_LocalBound);
    g_sceneVt[0xEC / 4] = reinterpret_cast<void *>(SC_UpdateSector);
    g_findFrame = FindByName;
    RedirectOriginal(0x00475ec0, Fn(ActorsSetActive));
    RedirectOriginal(0x00477330, Fn(TemporarySetActive));
    RedirectOriginal(0x004cff70, Fn(ForgetActorLog));
    RedirectOriginal(0x007de3c0, Fn(SaveItemsOrig));
    RedirectOriginal(0x007de5a0, Fn(LoadItemsOrig));
    RedirectOriginal(0x006987d0, Fn(O_GetGame));
    RedirectOriginal(0x007d7470, Fn(StoreMake));
}

const char *const FRAME_NAMES[] = {"", "Primary sector", "car.body", "a"};
const char *const USER_PROPS[] = {"", "matid7", "x matid 12 y", "matid", "version=3 matid-4matid9", "MATID3", "mati", "matid+5x", "matid99999"};

// Frames 0 .. 7 a tree below frame 0, 8 .. 11 parents; every one's visual type and bound.
void MakeFrames()
{
    for (int i = 0; i < 12; ++i) {
        RandomFrame(i);
        I3D_frame *const f = FrameAt(i);
        f->m_refCount = 3;
        f->m_frameFlags |= uint32_t(I(0, 3)) << 2 | (P(0.5) ? uint32_t(FRMFLAGS_LMATRIX_VALID) : 0u) | (P(0.5) ? uint32_t(FRMFLAGS_ROT_VALID) : 0u);
        f->m_scale = P(0.5) ? S_vector(1, 1, 1) : S_vector(F(0.3f, 2), F(0.3f, 2), F(0.3f, 2));
        for (int r = 0; r < 4; ++r) {
            f->m_localMatrix.m[r][3] = r == 3 ? 1.0f : 0.0f;
            f->m_worldMatrix.m[r][3] = P(0.9) ? (r == 3 ? 1.0f : 0.0f) : F(0, 1);
        }
        if (P(0.3)) {   // the direction (nearly) zero or unit
            const float tiny = Pick({0.0f, 3e-5f, 9e-5f, 1.1e-4f});
            f->m_worldMatrix(2) = P(0.5) ? S_vector(0, 0, P(0.5) ? 1.0f : -1.0f)
                                         : S_vector(P(0.4) ? F(-tiny, tiny) : 0.0f, P(0.5) ? F(-tiny, tiny) : 0.0f, P(0.5) ? F(-tiny, tiny) : 0.0f);
        }
        f->m_name = P(0.2) ? nullptr : Pick(FRAME_NAMES);
        f->m_userProps = P(0.2) ? nullptr : Pick(USER_PROPS);
        Put(f, PROPS, P(0.7) ? Pick({0x5F4A424Fu, 0x50414D4Cu, 0x4D474E53u, 0x524D4D53u}) : Pick({0u, 0x4850524Du, 0x534E454Cu}));
        float box[8];
        for (float &b : box)
            b = F(-3, 3);
        for (int k = 0; k < 3; ++k)
            if (box[k] > box[4 + k] && !P(0.2))
                std::swap(box[k], box[4 + k]);
        if (P(0.05))
            box[0] = box[4];
        std::memcpy(g_arena.frames[i] + 0x1A0, box, sizeof box);
        Put(f, 0x1D0, (P(0.7) ? 0x20000u : 0u) | (U32() & 0xFFFF));
    }
    // The tree (a node's children before its siblings).
    for (int i = 1; i < 8; ++i) {
        if (P(0.25))
            continue;
        I3D_frame *parent = FrameAt(I(0, i - 1));
        if (parent != FrameAt(0) && !parent->m_parent)
            parent = FrameAt(0);
        I3D_frame *const f = FrameAt(i);
        f->m_parent = parent;
        f->m_nextSibling = parent->m_firstChild;
        parent->m_firstChild = f;
    }
    FrameAt(0)->m_parent = P(0.7) ? FrameAt(I(8, 11)) : nullptr;
}
std::string ActorFile()
{
    std::string body;
    bool cut = true;
    const auto floats = [](int n) {
        std::string s;
        while (n-- > 0)
            s += Bytes(F(-50, 50));
        return s;
    };
    for (int n = I(0, 7); n > 0; --n) {
        const int kind = I(0, 6);
        cut = kind == 6;
        const std::string more = P(0.1) ? RandomBytes(I(1, 5)) : "";
        switch (kind) {
        case 0: body += Chunk(0, Text(P(0.05) ? std::string(size_t(I(700, 998)), 'p') : std::string(Pick(FRAME_NAMES)))); break;
        case 1:
        case 2:
        case 3: body += Chunk(kind, floats(3) + more); break;
        case 4: body += Chunk(4, Bytes(P(0.5) ? I(0, 2) : 0x100) + more); break;
        case 5: body += Chunk(5, floats(4) + more); break;
        default: body += Chunk(I(6, 0xFFFF), RandomBytes(I(0, 9))); break;
        }
    }
    if (cut && P(0.4))   // (after an unknown chunk or at once: the last id is none of the values')
        body += RandomBytes(I(1, 5));
    return P(0.05) ? RandomBytes(I(0, 5)) : Chunk(P(0.9) ? 0x3039 : I(0, 0xFFFF), body);
}

void LogActor(void *a)
{
    const auto vec = [&](const char *name, uint32_t at, bool w) {
        Log(" %s %s%s", name, VecText(At<S_vector>(a, at)).c_str(), w ? (" " + FloatText(At<float>(a, at + 12))).c_str() : "");
    };
    const uint32_t d = g_side ? OFS(C_Actor, m_netId) - 0x10 : 0;
    Log("actor net %d active %d type %d temporary %d frame %s parent %s containers %d single %d weight %s name '%s'", At<int>(a, d + 0x10), At<int>(a, d + 0x14),
        At<int>(a, g_side ? OFS(C_Actor, m_type) : 0x18), At<uint8_t>(a, g_side ? OFS(C_Actor, m_temporary) : 0x1C),
        Name(At<void *>(a, g_side ? OFS(C_Actor, m_frame) : 0x20)).c_str(), Name(At<void *>(a, g_side ? OFS(C_Actor, m_initialParent) : 0x70)).c_str(),
        At<void *>(a, g_side ? OFS(C_Actor, m_containers) : 0x74) != nullptr, At<uint8_t>(a, g_side ? OFS(C_Actor, m_singleContainer) : 0x78),
        FloatText(At<float>(a, g_side ? OFS(C_Actor, m_carriedWeight) : 0x7C)).c_str(), CStr(static_cast<uint8_t *>(a) + (g_side ? OFS(C_Actor, m_name) : 0x80)));
    vec("position", g_side ? OFS(C_Actor, m_position) : 0x30, false);
    vec("direction", g_side ? OFS(C_Actor, m_direction) : 0x40, false);
    vec("initial pos", g_side ? OFS(C_Actor, m_initialPos) : 0x50, true);
    vec("initial rot", g_side ? OFS(C_Actor, m_initialRot) : 0x60, true);
    Log(" frame parent %s refs %d %d %d %d", Name(FrameAt(0)->m_parent).c_str(), FrameAt(8)->m_refCount, FrameAt(9)->m_refCount, FrameAt(10)->m_refCount, FrameAt(11)->m_refCount);
}
uint32_t NoSignZero(float f) { return f == 0.0f ? 0 : Bits(f); }

void Actors()
{
    MakeFrames();
    std::memcpy(&g_arenaStart, &g_arena, sizeof g_arena);
    g_linkLost = U32() & U32();
    g_findSeed = U32();
    const int type = P(0.5) ? Pick({4, 0x14, 0x15, 0x22}) : I(0, 38);
    const uint32_t role = uint32_t(I(0, 7));
    const bool temporary = P(0.25);
    const bool frame = P(0.95);
    const int ops = frame ? I(1, 7) : 0;
    struct S_Op {
        int kind;
        bool flag;
        std::string file;
        S_SeatWorld seat;
        int frame;
        float weight;
    } op[7];
    for (S_Op &o : op) {
        o = {I(0, 10), P(0.5), ActorFile(), {}, I(0, 12), F(0, 50)};
        o.seat = {P(0.8), I(0, 3), I(0, 4), {}, {}};
        for (int k = 0; k < 4; ++k) {
            o.seat.count[k] = I(0, 3);
            o.seat.type[k] = I(0, 3);
        }
    }
    const bool openSave = P(0.95);
    S_Arena after[2];
    g_gameRole = role;
    *OriginalAt<uint32_t *>(0x00982100) = role;

    RunSides("Actor", [] {
        ResetFiles();
        g_files.erase("save");
        g_links = 0;
        std::memcpy(&g_arena, &g_arenaStart, sizeof g_arena);
    }, [&] {
        void *actor = g_origActor;
        std::memset(g_origActor, 0, sizeof g_origActor);
        if (g_side) {
            actor = g_portActor = new T_Actor(E_ActorType(type));
            g_portActor->m_initialRot = {0, 0, 0, 0};   // (the original leaves it unset)
        } else {
            This<void *, int>(0x00610070, actor, type);
            CHECK(At<uint32_t>(actor, 0) == 0x008137f0, "the actor's vtable");
            Put(actor, 0, g_origActorVt);
        }
        LogActor(actor);
        Log("no frame -> %d", g_side ? g_portActor->SetFrame(nullptr) : This<bool, void *>(0x00610200, actor, nullptr));
        if (frame)
            Log("frame -> %d", g_side ? g_portActor->SetFrame(FrameAt(0)) : This<bool, void *>(0x00610200, actor, FrameAt(0)));
        Log("frame refs %d", FrameAt(0)->m_refCount);
        g_side ? void(g_portActor->m_temporary = temporary) : Put(actor, 0x1C, temporary);
        for (int k = 0; k < ops; ++k) {
            const S_Op &o = op[k];
            Log("op %d", o.kind);
            switch (o.kind) {
            case 0:
            case 1:
                g_side ? g_portActor->Activate(o.flag) : This<void, bool>(0x00610240, actor, o.flag);
                Log("w %s %s", FloatText(At<float>(actor, g_side ? OFS(C_Actor, m_position) + 12 : 0x3Cu)).c_str(),
                    FloatText(At<float>(actor, g_side ? OFS(C_Actor, m_direction) + 12 : 0x4Cu)).c_str());
                break;
            case 2:
            case 3: g_side ? g_portActor->Deactivate(o.flag) : This<void, bool>(0x00610510, actor, o.flag); break;
            case 4:
                g_side ? g_portActor->SetCarriedWeight(o.weight) : Put(actor, 0x7C, o.weight);
                g_side ? g_portActor->Reactivate(o.flag) : This<void, bool>(0x00610710, actor, o.flag);
                break;
            case 5: {
                g_files["save"].clear();
                C_chunk chunk;
                if (openSave)
                    chunk.Open("save", true);
                Log("-> %d", g_side ? g_portActor->SaveGame(chunk) : This<bool, void *>(0x00610780, actor, &chunk));
                LogChunk(chunk);
                LogFile("save");
                break;
            }
            case 6: {
                const bool own = o.flag && g_files.count("save") && !g_files["save"].empty();
                g_files["load"] = own ? g_files["save"] : o.file;
                C_chunk chunk;
                chunk.Open("load", false);
                Log("-> %d", g_side ? g_portActor->LoadGame(chunk) : This<bool, void *>(0x00610a80, actor, &chunk));
                LogChunk(chunk);
                break;
            }
            case 10:   // the frame moved and turned meanwhile
                FrameAt(0)->m_localMatrix(3) = S_vector(o.weight, o.weight + 1, -o.weight);
                FrameAt(0)->m_rot = S_quat(0.5f, o.weight, 1, 0);
                break;
            case 7: {
                g_seat = o.seat;
                for (int s = 0; s < 4; ++s) {
                    g_portSlots[s].clear();
                    for (int n = 0; n < g_seat.count[s]; ++n) {
                        Put(g_item[s], g_side ? OFS(C_Item, m_typeId) : 0xCu, g_seat.type[s]);
                        g_portSlots[s].push_back(reinterpret_cast<C_Item *>(g_item[s]));
                        g_slotItems[s][n] = g_item[s];
                    }
                    g_origSlots[s] = {nullptr, g_slotItems[s], g_slotItems[s] + g_seat.count[s], nullptr};
                    g_origSlotList[s] = &g_origSlots[s];
                }
                void *container = &g_boxContainer[g_side];
                void *list = &container;
                const uint32_t at = g_side ? OFS(C_Actor, m_containers) : 0x74;
                void *const own = At<void *>(actor, at);
                Put(actor, at, list);
                Log("ammo %d", g_side ? g_portActor->GetSeatAmmoCount(o.frame) : This<int, int>(0x00611140, actor, o.frame));
                Put(actor, at, own);
                break;
            }
            case 8: {
                S_vector4 corners[8];
                g_side ? g_portActor->GetBoxCorners(corners) : This<void, S_vector4 *>(0x006115b0, actor, corners);
                for (const S_vector4 &c : corners)
                    Log(" corner %x %x %x", NoSignZero(c.x), NoSignZero(c.y), NoSignZero(c.z));
                break;
            }
            case 9: {
                I3D_frame *const f = o.frame == 12 ? nullptr : FrameAt(o.frame);
                Log("material %d", g_side ? GetFrameMaterialId(f) : OriginalAt<int(__stdcall *)(I3D_frame *)>(0x00611090)(f));
                if (!f || o.frame > 7)
                    break;
                const I3D_bbox box = g_side ? ComputeHierarchyBox(f) : *OriginalAt<I3D_bbox *(FC *)(I3D_frame *)>(0x006111f0)(f);
                Log("box %x %x %x .. %x %x %x", NoSignZero(box.min.x), NoSignZero(box.min.y), NoSignZero(box.min.z), NoSignZero(box.max.x), NoSignZero(box.max.y),
                    NoSignZero(box.max.z));
                break;
            }
            }
            LogActor(actor);
        }
        if (g_side)
            delete g_portActor;
        else
            This<void>(0x00610170, actor);
        std::memcpy(&after[g_side], &g_arena, sizeof g_arena);
    });
    CompareArenas(after[0], after[1]);
}
}  // namespace H

bool H::T_Actor::HasSeatWeapon(int seat) { return SeatWeapon(nullptr, seat); }
C_ItemDef *H::T_Actor::GetSeatWeaponDef(int seat) { return static_cast<C_ItemDef *>(SeatWeaponDef(nullptr, seat)); }
C_game *GetGame() { return reinterpret_cast<C_game *>(H::O_GetGame()); }
void C_ActorsModule::SetActorActive(C_Actor *actor, bool active) { H::ActorsSetActive(this, actor, active); }
void C_TemporaryActorsList::SetActorActive(C_Actor *actor, bool active) { H::TemporarySetActive(this, actor, active); }
void ForgetActor(C_Actor *actor) { H::ForgetActorLog(actor); }
bool SaveActorItems(C_Actor *actor, C_chunk &chunk) { return H::SaveItems(actor, chunk); }
bool LoadActorItems(C_Actor *actor, C_chunk &chunk) { return H::LoadItems(actor, chunk); }
C_ItemContainer::C_ItemContainer(int kind) : m_kind(kind) {}
C_ItemStore::C_ItemStore(int kind) : C_ItemContainer(kind) { H::Log("store made %d", kind); }
C_ItemStore::~C_ItemStore() { H::Log("store deleted, max weight %s", H::FloatText(m_maxWeight).c_str()); }
float C_ItemStore::GetTotalWeight() { return 0; }
float C_ItemStore::GetTotalSpace() { return 0; }
int C_ItemStore::CountItems(int) { return 0; }
int C_ItemStore::AddItem(C_Item *, C_Item **, int) { return 0; }
int C_ItemStore::RemoveItem(C_Item *, int) { return 0; }
void C_ItemStore::Clear() {}
// LS3DF's own math.
S_matrix __stdcall S_matrix::operator*(const S_matrix &m) const
{
    static const auto f = reinterpret_cast<void *(__stdcall *)(const S_matrix *, S_matrix *, const S_matrix &)>(H::Ls3df("??DS_matrix@@QBG?AU0@ABU0@@Z"));
    S_matrix r;
    f(this, &r, m);
    return r;
}
void __stdcall S_matrix::SetRot3(const S_quat &q)
{
    static const auto f = reinterpret_cast<void(__stdcall *)(S_matrix *, const S_quat &)>(H::Ls3df("?SetRot3@S_matrix@@QAGXABUS_quat@@@Z"));
    f(this, q);
}
S_vector __stdcall S_vector::operator*(const S_matrix &m) const
{
    static const auto f = reinterpret_cast<void *(__stdcall *)(const S_vector *, float *, const S_matrix &)>(H::Ls3df("??DS_vector@@QBG?AU0@ABUS_matrix@@@Z"));
    float r[4];   // (it writes a w too)
    f(this, r, m);
    return S_vector(r[0], r[1], r[2]);
}
S_vector &__stdcall S_vector::operator*=(const S_matrix &m)
{
    static const auto f = reinterpret_cast<S_vector *(__stdcall *)(S_vector *, const S_matrix &)>(H::Ls3df("??XS_vector@@QAGAAU0@ABUS_matrix@@@Z"));
    return *f(this, m);
}
