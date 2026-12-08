// game/resource_cache.cpp: the five caches: files opened into objects and shared, entries dropped when full, cleared, the
// search directories, paths made relative, the directory trees added.
extern int g_animationSetsCreated;
namespace H {
enum { CACHE_MODELS, CACHE_SOUNDS, CACHE_ANIMATIONS, CACHE_SHADOWS, CACHE_VERSIONS, CACHES };
const uint32_t ORIG_CACHE[CACHES] = {0x008aeda0, 0x008aed64, 0x008aed28, 0x008aecec, 0x008aecb0};
void *OrigCache(int c) { return OriginalAt<void *>(ORIG_CACHE[c]); }

// The engine's objects the caches make.
constexpr int OBJECTS = 64;
alignas(16) uint8_t g_object[OBJECTS][0x200];
struct S_SoundSource {
    uint32_t pad[3];
    const void *name;   // a C_str: { refs, length, chars }
    struct {
        int refs;
        uint32_t length;
        char chars[80];
    } rep;
} g_source[OBJECTS];
int g_objects;
bool g_isAnimation[OBJECTS];
uint32_t g_openSeed;
void *g_objectVt[64], *g_setVt[16];

int ObjectOf(const void *p)
{
    for (int i = 0; i < g_objects; ++i)
        if (p == g_object[i])
            return i;
    return -1;
}
int Refs(int i) { return g_isAnimation[i] ? At<int>(g_object[i], 4) : At<int16_t>(g_object[i], 0xE4); }
void *MakeObject(bool animation)
{
    if (g_objects == OBJECTS) {
        std::printf("too many objects\n");
        std::exit(3);
    }
    const int i = g_objects++;
    std::memset(g_object[i], 0, sizeof g_object[i]);
    g_isAnimation[i] = animation;
    Put(g_object[i], 0, animation ? static_cast<void *>(g_setVt) : static_cast<void *>(g_objectVt));
    if (animation)
        Put(g_object[i], 4, 1);
    else
        Put(g_object[i], 0xE4, int16_t(1));
    return g_object[i];
}
uint32_t __stdcall Ob_Release(void *p)
{
    const int i = ObjectOf(p);
    if (i < 0) {
        Log("Release of no object");
        return 0;
    }
    if (g_isAnimation[i])
        Put(p, 4, At<int>(p, 4) - 1);
    else
        Put(p, 0xE4, int16_t(At<int16_t>(p, 0xE4) - 1));
    if (Refs(i) <= 0)
        Log("o%d freed (%d)", i, Refs(i));
    return uint32_t(Refs(i));
}
HRESULT OpenAnswer(const char *path)
{
    switch (Hash(path, g_openSeed) % 14) {
    case 0: return I3DERR_OUTOFMEM;
    case 1: return I3DERR_CANCELED;
    case 2: return I3DERR_BADFILEVERSION;
    case 3: return I3DERR_BADFILETIME;
    case 4: return I3DERR_GENERIC;
    case 5: return HRESULT(0x80000012);
    case 6:
    case 7:
    case 8: return I3DERR_NOFILE;
    case 9: return 1;
    default: return I3D_OK;
    }
}
HRESULT Opened(void *p, const char *path, uint32_t flags, const void *a, const void *b)
{
    const int i = ObjectOf(p);
    const HRESULT r = OpenAnswer(path);
    Log("o%d Open %s %x %p %p -> %lx", i, path, flags, a, b, r);
    if (r >= 0 && i >= 0 && !g_isAnimation[i]) {
        S_SoundSource &s = g_source[i];
        s.rep.refs = 1;
        std::snprintf(s.rep.chars, sizeof s.rep.chars, "%s", path);
        s.rep.length = std::strlen(s.rep.chars);
        s.name = flags % 3 == 1 ? nullptr : &s.rep;
        Put(p, 0x140, static_cast<const void *>(flags % 5 == 4 ? nullptr : &s));
        Put(p, 0x178, flags);
    }
    return r;
}
// (A model's Open has two arguments more than a sound's or shadow's.)
HRESULT __stdcall Ob_OpenModel(void *p, const char *path, uint32_t flags, const void *a, const void *b) { return Opened(p, path, flags, a, b); }
HRESULT __stdcall Ob_Open(void *p, const char *path, uint32_t flags) { return Opened(p, path, flags, nullptr, nullptr); }
void __stdcall Ob_DuplicateModel(void *p, void *source) { Log("o%d DuplicateModel o%d", ObjectOf(p), ObjectOf(source)); }
void __stdcall Ob_EnumFrames(void *p, I3D_ENUMPROC *callback, void *context, uint32_t mask, const char *name)
{
    Log("o%d EnumFrames %p %x %s", ObjectOf(p), context, mask, name ? name : "null");
    for (int k = 0; k < 2; ++k) {
        FrameAt(k)->m_data = reinterpret_cast<S_FrameData *>(0x1111);
        const uint32_t r = callback(FrameAt(k), context);
        Log(" callback %u, data %p", r, static_cast<void *>(FrameAt(k)->m_data));
    }
}
void *__stdcall D_CreateFrame(void *, int type)
{
    Log("driver CreateFrame %d", type);
    return MakeObject(false);
}
void *__stdcall D_CreateAnimationSet(void *)
{
    Log("driver CreateAnimationSet");
    return MakeObject(true);
}
void FC CacheError(const char *message, void *context) { Log("error '%s' %p", message, context); }
void __stdcall G_AddDir(void *, const char *dir, uint32_t flags) { Log("graph AddDir %s %x", dir, flags); }

std::string g_cwd;
char *__cdecl Getcwd(char *buffer, int size)
{
    Log("getcwd %d", size);
    return std::strcpy(buffer, g_cwd.c_str());
}

// The directories: a pattern's entries.
struct S_DirEntry {
    std::string name;
    uint32_t attributes;
};
std::map<std::string, std::vector<S_DirEntry>> g_tree;
struct S_Search {
    std::vector<S_DirEntry> entries;
    size_t at;
};
std::vector<S_Search> g_searches;
void Found(const S_DirEntry &e, WIN32_FIND_DATAA *data)
{
    std::memset(data, 0, sizeof *data);
    data->dwFileAttributes = e.attributes;
    std::strcpy(data->cFileName, e.name.c_str());
}
void MakeTree(const std::string &dir, int depth)
{
    std::vector<S_DirEntry> &list = g_tree[dir + "\\*.*"];
    list.clear();
    if (P(0.8)) {
        list.push_back({".", P(0.9) ? 0x10u : 0x20u});
        list.push_back({"..", 0x10});
    }
    for (int n = I(0, 3); n > 0; --n) {
        const std::string name = std::string(Pick({"Sub", "UPPER", "file.txt", "..x", ".svn", "e"})) + std::to_string(n);
        const bool isDir = P(0.6);
        list.push_back({name, (isDir ? 0x10u : 0u) | (U32() & 0x27)});
        if (isDir && depth > 0) {
            std::string path = dir + "\\" + name;
            for (char &c : path)
                c = char(std::tolower(uint8_t(c)));
            MakeTree(path, depth - 1);
        }
    }
    if (list.empty() || P(0.05))
        g_tree.erase(dir + "\\*.*");
}

void CachesSetUp()
{
    for (void *&s : g_objectVt)
        s = reinterpret_cast<void *>(F_Other);
    g_objectVt[0] = reinterpret_cast<void *>(Ob_Release);
    g_objectVt[0x44 / 4] = reinterpret_cast<void *>(Ob_EnumFrames);
    g_objectVt[0xD8 / 4] = reinterpret_cast<void *>(Ob_DuplicateModel);
    g_setVt[0] = reinterpret_cast<void *>(Ob_Release);
    g_setVt[1] = reinterpret_cast<void *>(Ob_Open);
    g_driverVt[0x54 / 4] = reinterpret_cast<void *>(D_CreateFrame);
    g_driverVt[0x70 / 4] = reinterpret_cast<void *>(D_CreateAnimationSet);
    g_graphVt[0x110 / 4] = reinterpret_cast<void *>(G_AddDir);
    RedirectOriginal(0x007e751e, Fn(Getcwd));
    for (const uint32_t at : {0x006d5020, 0x006d5360, 0x006d5690, 0x006d59b0, 0x006d5d50})
        OriginalAt<void(__cdecl *)()>(at)();
}

template <class C, class T> struct S_CacheOps {
    C &cache;
    HRESULT OpenInto(void *o, const char *name, uint32_t flags, void *callback) { return cache.OpenInto(static_cast<T *>(o), name, flags, callback); }
    HRESULT Get(const char *name, void **out, T_CacheErrorProc onError, void *context)
    {
        return cache.Get(name, reinterpret_cast<T **>(out), onError, context);
    }
};
// `f` with the port's cache `c`.
template <class F> void PortCache(int c, F f)
{
    switch (c) {
    case CACHE_MODELS: f(S_CacheOps<C_ModelCache, I3D_model>{g_modelCache}); break;
    case CACHE_SOUNDS: f(S_CacheOps<C_SoundCache, I3D_sound>{g_soundCache}); break;
    case CACHE_ANIMATIONS: f(S_CacheOps<C_AnimationCache, I3D_animation_set>{g_animationCache}); break;
    case CACHE_SHADOWS: f(S_CacheOps<C_ShadowCache, I3D_shadow>{g_shadowCache}); break;
    default: f(S_CacheOps<C_ModelCache, I3D_model>{g_versionModelCache}); break;
    }
}

void LogCache(int c)
{
    int entries = 0, dirs = 0;
    if (g_side)
        PortCache(c, [&](auto o) { entries = o.cache.NumEntries(), dirs = o.cache.NumDirs(); });
    else
        entries = Virtual<int>(OrigCache(c), 0x34), dirs = Virtual<int>(OrigCache(c), 0x24);
    Log("cache %d: %d entries, %d dirs", c, entries, dirs);
    for (int i = 0; i < entries; ++i) {
        if (g_side)
            PortCache(c, [&](auto o) { Log(" entry '%s' o%d", o.cache.m_entries[size_t(i)].name.c_str(), ObjectOf(o.cache.m_entries[size_t(i)].object)); });
        else
            Log(" entry '%s' o%d", CStr(At<uint8_t *>(OrigCache(c), 0x18) + i * 8 + 4), ObjectOf(At<void *>(At<uint8_t *>(OrigCache(c), 0x18), uint32_t(i) * 8)));
    }
    for (int i = 0; i < dirs; ++i) {
        if (g_side)
            PortCache(c, [&](auto o) { Log(" dir '%s'", o.cache.GetDir(i)); });
        else
            Log(" dir '%s'", Virtual<const char *, int>(OrigCache(c), 0x28, i));
    }
    std::string refs;
    for (int i = 0; i < g_objects; ++i)
        refs += " " + std::to_string(Refs(i));
    Log(" refs%s", refs.c_str());
}

void Caches()
{
    const int c = I(0, CACHES - 1);
    g_objectVt[0x74 / 4] = c == CACHE_MODELS || c == CACHE_VERSIONS ? reinterpret_cast<void *>(Ob_OpenModel) : reinterpret_cast<void *>(Ob_Open);
    g_openSeed = U32();
    g_cwd = Pick({"C:\\Games\\HD2", "c:\\games", "H:", "C:\\G?mes\\HD2"});
    g_tree.clear();
    static const char *const DIRS[] = {"models", "Models\\", "maps\\x", "a\\", "a", "", "\\", "MODELS", "c:\\games\\hd2\\sounds"};
    static const char *const FILES[] = {"one.4ds", "ONE.4ds", "two.4ds", "sub\\three.i3d", "four", "", "five.wav", "six.wav"};
    static const char *const PATHS[] = {"C:\\Games\\HD2\\models\\tank.4ds", "c:\\games\\HD2\\Maps\\X\\y.bmp", "models\\a.4ds", "a", "a\\",
                                        "c:\\games\\hd2\\sounds\\s.wav", "H:\\a\\b", "", "Maps\\xy", "a\\*", "mod*", "*", "C:\\Gomes\\HD2\\models\\q", "H:"};
    struct S_Op {
        int kind, file, dir, object, flags, max;
        bool callback, error;
        const char *path;
        int type;
    } ops[24];
    const int count = I(4, 24);
    for (S_Op &o : ops) {
        o = {I(0, 19), I(0, 7), I(0, 8), I(0, 9), I(0, 0x3F), I(0, 4), P(0.3), P(0.6), Pick(PATHS), I(0, 6)};
        if (o.kind == 15)
            MakeTree(DIRS[o.dir], 2);
    }
    const int max = P(0.3) ? 256 : I(0, 4), startDirs = I(0, 3);
    int dir[3];
    for (int &d : dir)
        d = I(0, 8);

    RunSides("Caches", [] {}, [&] {
        g_objects = 0;
        g_searches.clear();
        (g_side ? g_animationSetsCreated : *OriginalAt<int *>(0x008aedec)) = 0;
        void *held[10] = {};
        int holds = 0;
        const auto setMax = [&](int n) {
            if (g_side)
                PortCache(c, [&](auto o) { o.cache.SetMaxEntries(uint32_t(n)); });
            else
                Virtual<void, int>(OrigCache(c), 0, n);
        };
        const auto addDir = [&](const char *d) {
            if (g_side)
                PortCache(c, [&](auto o) { o.cache.AddDir(d); });
            else
                Virtual<void, const char *>(OrigCache(c), 0x18, d);
        };
        const auto clear = [&](int which) {
            if (g_side)
                PortCache(which, [&](auto o) { o.cache.Clear(); });
            else
                Virtual<void>(OrigCache(which), 0x10);
        };
        const auto clearDirs = [&](int which) {
            if (g_side)
                PortCache(which, [&](auto o) { o.cache.ClearDirs(); });
            else
                Virtual<void>(OrigCache(which), 0x20);
        };
        setMax(max);
        for (int k = 0; k < startDirs; ++k)
            addDir(DIRS[dir[k]]);
        for (int k = 0; k < count; ++k) {
            const S_Op &o = ops[k];
            Log("op %d", o.kind);
            switch (o.kind) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4: {   // into an object of ours (one the cache shares now and then)
                void *object = holds && o.object < holds ? held[o.object] : nullptr;
                if (!object) {
                    if (holds == 10)
                        break;
                    object = held[holds++] = MakeObject(c == CACHE_ANIMATIONS);
                }
                void *const callback = o.callback ? reinterpret_cast<void *>(0x2222) : nullptr;
                HRESULT r = 0;
                if (g_side)
                    PortCache(c, [&](auto p) { r = p.OpenInto(object, FILES[o.file], uint32_t(o.flags), callback); });
                else
                    r = Virtual<HRESULT, void *, const char *, uint32_t, void *, void *, int>(OrigCache(c), 4, object, FILES[o.file], uint32_t(o.flags), callback, nullptr, 0);
                Log("-> %lx", r);
                break;
            }
            case 5:
            case 6:
            case 7:
            case 8:
            case 9: {
                void *out = reinterpret_cast<void *>(0x3333);
                void *const context = reinterpret_cast<void *>(0x4444);
                const T_CacheErrorProc onError = o.error ? CacheError : nullptr;
                HRESULT r = 0;
                if (g_side)
                    PortCache(c, [&](auto p) { r = p.Get(FILES[o.file], &out, onError, context); });
                else
                    r = Virtual<HRESULT, const char *, void **, T_CacheErrorProc, void *>(OrigCache(c), 8, FILES[o.file], &out, onError, context);
                Log("-> %lx %s", r, out ? ("o" + std::to_string(ObjectOf(out))).c_str() : "null");
                if (out) {
                    if (holds < 10)
                        held[holds++] = out;
                    else
                        Ob_Release(out);
                }
                break;
            }
            case 10:
            case 11:
            case 12:   // one of ours let go
                if (o.object < holds) {
                    Ob_Release(held[o.object]);
                    held[o.object] = held[--holds];
                }
                break;
            case 13: addDir(DIRS[o.dir]); break;
            case 14:
                if (g_side)
                    PortCache(c, [&](auto p) { p.cache.RemoveDir(DIRS[o.dir]); });
                else
                    Virtual<void, const char *>(OrigCache(c), 0x1C, DIRS[o.dir]);
                break;
            case 15:
                if (g_side)
                    AddDataDirectory(DIRS[o.dir], E_DataDirectory(o.type));
                else
                    OriginalAt<void(FC *)(const char *, int)>(0x006edb30)(DIRS[o.dir], o.type);
                for (int all = 0; all < CACHES; ++all)
                    LogCache(all);
                break;
            case 16:
            case 17: {
                char path[0x200];
                std::strcpy(path, o.path);
                bool r = false;
                if (g_side)
                    PortCache(c, [&](auto p) { r = p.cache.MakeRelative(path); });
                else
                    r = Virtual<bool, char *>(OrigCache(c), 0x2C, path);
                Log("relative '%s' -> %d '%s'", o.path, r, path);
                break;
            }
            case 18: setMax(o.max); break;
            case 19:
                if (o.object < 4)
                    clear(c);
                else if (o.object < 6)
                    clearDirs(c);
                break;
            }
            LogCache(c);
        }
        for (int all = 0; all < CACHES; ++all) {
            clear(all);
            clearDirs(all);
            LogCache(all);
        }
        for (int i = 0; i < holds; ++i)
            Ob_Release(held[i]);
        LogCache(c);
        Log("animation sets made: %d", g_side ? g_animationSetsCreated : *OriginalAt<int *>(0x008aedec));
    });
}
}  // namespace H
char *X_getcwd(char *buffer, int size) { return H::Getcwd(buffer, size); }
HANDLE WINAPI X_FindFirstFileA(const char *pattern, WIN32_FIND_DATAA *data)
{
    using namespace H;
    const auto it = g_tree.find(pattern);
    Log("FindFirstFile %s -> %d", pattern, it != g_tree.end());
    if (it == g_tree.end())
        return INVALID_HANDLE_VALUE;
    g_searches.push_back({it->second, 0});
    Found(it->second[0], data);
    return reinterpret_cast<HANDLE>(g_searches.size());
}
BOOL WINAPI X_FindNextFileA(HANDLE h, WIN32_FIND_DATAA *data)
{
    using namespace H;
    S_Search &s = g_searches[reinterpret_cast<size_t>(h) - 1];
    if (++s.at >= s.entries.size())
        return FALSE;
    Found(s.entries[s.at], data);
    return TRUE;
}
BOOL WINAPI X_FindClose(HANDLE h)
{
    H::Log("FindClose %u", unsigned(reinterpret_cast<size_t>(h)));
    return TRUE;
}
