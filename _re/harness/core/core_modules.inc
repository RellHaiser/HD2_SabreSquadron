// game/module.cpp: modules made and ended, every broadcast, the messages' dispatch, the saves written and read.
namespace H {
alignas(16) uint8_t g_module[MODULE_COUNT][0x20];
void *g_moduleVt[2][20];
uint32_t g_moduleSeed;

int ModuleId(const void *m)
{
    for (int i = 0; i < MODULE_COUNT; ++i)
        if (m == g_module[i])
            return i;
    return -1;
}
// (A module's virtuals: the slot's number and argument logged; the answers of OnMessage and Unknown28.)
template <int SLOT> int TC ModuleCall0(void *m)
{
    Log("module %d slot %x", ModuleId(m), SLOT);
    return 0;
}
template <int SLOT, class A> bool TC ModuleCall1(void *m, A a)
{
    Log("module %d slot %x (%x)", ModuleId(m), SLOT, uint32_t(uintptr_t(a)));
    return ((g_moduleSeed >> ModuleId(m)) & 1) != 0;
}
bool TC ModuleSave(void *m, C_chunk &chunk)
{
    Log("module %d SaveGame", ModuleId(m));
    const uint32_t value = g_moduleSeed * uint32_t(ModuleId(m) + 3);
    for (uint32_t k = value % 3; k > 0; --k)
        chunk.Write(value);
    return (value & 4) != 0;
}
bool TC ModuleLoad(void *m, C_chunk &chunk)
{
    uint32_t value = 0;
    const bool read = ((g_moduleSeed >> (ModuleId(m) + 2)) & 1) != 0 && chunk.Read(value);
    Log("module %d LoadGame %d %x", ModuleId(m), read, value);
    return false;
}
template <class R, class... A> R Broadcast(uint32_t at, A... a) { return OriginalAt<R(FC *)(A...)>(at)(a...); }

void FillModuleVt(int side)
{
    void **v = g_moduleVt[side] + side;   // (g++: a second destructor)
    v[1] = reinterpret_cast<void *>(ModuleCall0<0x04>);
    v[2] = reinterpret_cast<void *>(ModuleCall0<0x08>);
    v[3] = reinterpret_cast<void *>(ModuleCall1<0x0C, int>);
    v[4] = reinterpret_cast<void *>(ModuleCall1<0x10, int>);
    v[5] = reinterpret_cast<void *>(ModuleCall1<0x14, bool>);
    v[6] = reinterpret_cast<void *>(ModuleCall1<0x18, bool>);
    v[7] = reinterpret_cast<void *>(ModuleCall1<0x1C, bool>);
    v[8] = reinterpret_cast<void *>(ModuleCall1<0x20, bool>);
    v[9] = reinterpret_cast<void *>(ModuleCall1<0x24, void *>);
    v[10] = reinterpret_cast<void *>(ModuleCall1<0x28, void *>);
    v[11] = reinterpret_cast<void *>(ModuleCall1<0x2C, bool>);
    v[12] = reinterpret_cast<void *>(ModuleSave);
    v[13] = reinterpret_cast<void *>(ModuleLoad);
    v[14] = reinterpret_cast<void *>(ModuleCall1<0x38, void *>);
    v[15] = reinterpret_cast<void *>(ModuleCall1<0x3C, void *>);
}

void Modules()
{
    FillModuleVt(0);
    FillModuleVt(1);
    g_moduleSeed = U32();
    bool present[MODULE_COUNT];
    const double share = P(0.2) ? 0.0 : F(0.1f, 1.0f);
    std::vector<int> ids;
    for (int i = 0; i < MODULE_COUNT; ++i) {
        present[i] = P(share);
        if (present[i])
            ids.push_back(i);
    }
    const int arg = I(-3, 300), ops = I(1, 4);
    int op[4], target[4];
    for (int k = 0; k < 4; ++k) {
        op[k] = I(0, 14);
        target[k] = I(0, MODULE_COUNT - 1);
    }
    // The file read: modules that are there, in any order, a cut-off header at the end now and then.
    std::string body;
    for (int n = ids.empty() ? 0 : I(0, 4); n > 0; --n)
        body += Chunk(ids[size_t(I(0, int(ids.size()) - 1))], RandomBytes(I(0, 8)));
    if (!body.empty() && P(0.3))
        body += RandomBytes(I(1, 5));
    const std::string file = P(0.05) ? RandomBytes(I(0, 5)) : Chunk(P(0.9) ? 0x52DC : I(0, 0xFFFF), body);
    const bool openSave = P(0.9);

    RunSides("Modules", [] { ResetFiles(); }, [&] {
        void **table = g_side ? reinterpret_cast<void **>(g_modules) : OriginalAt<void **>(0x0089bbe8);
        std::memset(table, 0, sizeof(void *) * MODULE_COUNT);
        std::memset(g_module, 0xCD, sizeof g_module);
        for (const int i : ids) {
            const std::string name = "module " + std::to_string(i);
            if (g_side)
                new (g_module[i]) C_Module(i, name.c_str());
            else
                This<void *, int, const char *>(0x0048d950, g_module[i], i, name.c_str());
            Log("made %d: %s %d", i, CStr(g_module[i] + 4), At<int>(g_module[i], 8));
            Put(g_module[i], 0, g_moduleVt[g_side]);
        }
        const auto logTable = [&] {
            for (int i = 0; i < MODULE_COUNT; ++i)
                if (table[i])
                    Log("table %d: %d", i, ModuleId(table[i]));
        };
        logTable();
        void *const msg = reinterpret_cast<void *>(0x1234);
        C_BitStream *const stream = static_cast<C_BitStream *>(msg);
        const bool flag = (arg & 1) != 0;
        for (int k = 0; k < ops; ++k) {
            Log("op %d", op[k]);
            switch (op[k]) {
            case 0: g_side ? ModuleManager::BroadcastInit() : Broadcast<void>(0x0048da60); break;
            case 1: g_side ? ModuleManager::BroadcastDone() : Broadcast<void>(0x0048da80); break;
            case 2: g_side ? ModuleManager::BroadcastTick(arg) : Broadcast<void>(0x0048daa0, arg); break;
            case 3: g_side ? ModuleManager::BroadcastUpdate(arg) : Broadcast<void>(0x0048dad0, arg); break;
            case 4: g_side ? ModuleManager::BroadcastLoadMissionData(flag) : Broadcast<void>(0x0048dbf0, flag); break;
            case 5: g_side ? ModuleManager::BroadcastFreeMissionData(flag) : Broadcast<void>(0x0048dc20, flag); break;
            case 6: g_side ? ModuleManager::BroadcastStartMission(flag) : Broadcast<void>(0x0048db00, flag); break;
            case 7: g_side ? ModuleManager::BroadcastStopMission(flag) : Broadcast<void>(0x0048db90, flag); break;
            case 8: g_side ? ModuleManager::BroadcastRestartMission(flag) : Broadcast<void>(0x0048dbc0, flag); break;
            case 9: g_side ? ModuleManager::BroadcastWriteState(stream) : Broadcast<void>(0x0048db30, msg); break;
            case 10: g_side ? ModuleManager::BroadcastReadState(stream) : Broadcast<void>(0x0048db60, msg); break;
            case 11: Log("-> %d", g_side ? ModuleManager::DispatchMessage(target[k], stream) : Broadcast<bool>(0x0048dc70, target[k], msg)); break;
            case 12: Log("-> %d", g_side ? ModuleManager::CallUnknown28(target[k], stream) : Broadcast<bool>(0x0048dc50, target[k], msg)); break;
            case 13: {
                g_files["save"].clear();
                C_chunk chunk;
                if (openSave)
                    chunk.Open("save", true);
                Log("-> %d", g_side ? ModuleManager::SaveGame(chunk) : Broadcast<bool>(0x0048dc90, &chunk));
                LogChunk(chunk);
                LogFile("save");
                break;
            }
            case 14: {
                g_files["load"] = file;
                C_chunk chunk;
                chunk.Open("load", false);
                Log("-> %d", g_side ? ModuleManager::LoadGame(chunk) : Broadcast<bool>(0x0048de60, &chunk));
                LogChunk(chunk);
                break;
            }
            }
        }
        for (const int i : ids) {
            if (i % 2)
                continue;
            if (g_side)
                reinterpret_cast<C_Module *>(g_module[i])->C_Module::~C_Module();
            else
                This<void>(0x0048da30, g_module[i]);
        }
        logTable();
    });

    // The port's fixes: no such module, in a message or a file.
    g_case = "Modules, fixes";
    g_log.clear();
    std::memset(g_modules, 0, sizeof g_modules);
    const int none = I(0, 2) ? I(0, MODULE_COUNT - 1) : I(MODULE_COUNT, 31);
    CHECK(!ModuleManager::DispatchMessage(none, nullptr) && !ModuleManager::CallUnknown28(none, nullptr), "module %d answered", none);
    ResetFiles();
    g_files["load"] = Chunk(0x52DC, Chunk(none, RandomBytes(I(0, 8))) + Chunk(MODULE_COUNT, "")) + "x";
    C_chunk chunk;
    chunk.Open("load", false);
    CHECK(ModuleManager::LoadGame(chunk) && chunk.m_depth == 0 && FileSeek(chunk.m_handle, 0, 1) == int(g_files["load"].size()) - 1,
          "a file with module %d", none);
}
}  // namespace H
