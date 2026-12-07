// What the profile group's differential tests share (roster_diff.cpp, squad_diff.cpp, player_diff.cpp: game/profile_*.cpp
// and player_profile.cpp against the original's), over interface/interface_kit.inc: the data files in memory (the port's
// rw_data functions, the original's imports redirected to them), the chunk builder, the original's vectors (16 bytes: an
// allocator, then first, last, end; g++'s are 12), the strings of both, the seeds.
#include "ls3d/rw_data.h"

namespace H {

int g_side;                                             // 0: the original's, 1: the port's (as campaign_diff's)
template <class T> T &Ref(const void *p, uint32_t off)
{
    return *reinterpret_cast<T *>(const_cast<uint8_t *>(static_cast<const uint8_t *>(p)) + off);
}
template <class T> struct S_OVec {
    uint32_t allocator;
    T *first, *last, *end;
    size_t Size() const { return first ? size_t(last - first) : 0; }
};
template <class R, class... A> R OThis(uint32_t at, void *self, A... args)
{
    return OriginalAt<R(__attribute__((thiscall)) *)(void *, A...)>(at)(self, args...);
}
template <class R, class... A> R OFast(uint32_t at, A... args)
{
    return OriginalAt<R(__attribute__((fastcall)) *)(A...)>(at)(args...);
}

// ---- the data files ----
std::map<std::string, std::string> g_files;
bool g_writeFails;                                      // (files that cannot be opened for writing)
struct S_OpenFile {
    std::string name;
    size_t at = 0;
};
std::map<int, S_OpenFile> g_openFiles;
int g_nextFile = 1;
int FileOpen(const char *name, bool write, int flag)
{
    if (flag != (write ? 2 : 0))
        Log("dta open flag %d", flag);
    if (write ? g_writeFails : !g_files.count(name)) {
        Log("dta open %s %d -> -1", name, write);
        return -1;
    }
    if (write)
        g_files[name].clear();
    g_openFiles[g_nextFile] = S_OpenFile{name, 0};
    Log("dta open %s %d -> %d", name, write, g_nextFile);
    return g_nextFile++;
}
int FileSeek(int handle, int offset, int origin)
{
    if (!g_openFiles.count(handle))
        return -1;
    S_OpenFile &o = g_openFiles[handle];
    const std::string &f = g_files[o.name];
    o.at = origin == 0 ? size_t(offset) : origin == 1 ? o.at + size_t(offset) : f.size() + size_t(offset);
    return int(o.at);
}
int g_reads;
int FileRead(int handle, void *data, int size)
{
    // (A loading that never ends: told, and stopped.)
    if (++g_reads > 200000) {
        std::printf("FAIL [%s round %d] side %d reads for ever\n", g_case, g_round, g_side);
        std::exit(3);
    }
    if (!g_openFiles.count(handle))
        return -1;
    S_OpenFile &o = g_openFiles[handle];
    const std::string &f = g_files[o.name];
    const int got = o.at >= f.size() ? 0 : std::max(0, std::min(int(f.size() - o.at), size));
    if (got)
        std::memcpy(data, f.data() + o.at, size_t(got));
    o.at += size_t(got);
    return got;
}
int FileWrite(int handle, const void *data, int size)
{
    if (!g_openFiles.count(handle))
        return -1;
    S_OpenFile &o = g_openFiles[handle];
    std::string &f = g_files[o.name];
    if (o.at + size_t(size) > f.size())
        f.resize(o.at + size_t(size));
    std::memcpy(&f[o.at], data, size_t(size));
    o.at += size_t(size);
    return size;
}
bool FileClose(int handle)
{
    Log("dta close %d", handle);
    return g_openFiles.erase(handle) != 0;
}
int __stdcall O_dtaOpen(const char *name, bool flag) { return FileOpen(name, false, flag); }
int __stdcall O_dtaOpenWrite(const char *name, int flag) { return FileOpen(name, true, flag); }
int __stdcall O_dtaSeek(int h, int offset, int origin) { return FileSeek(h, offset, origin); }
int __stdcall O_dtaRead(int h, void *data, int size) { return FileRead(h, data, size); }
int __stdcall O_dtaWrite(int h, const void *data, int size) { return FileWrite(h, data, size); }
bool __stdcall O_dtaClose(int h) { return FileClose(h); }
// The original's sprintf and vsprintf (its CRT's locks are not set up), its atexit.
int __cdecl O_Sprintf(char *buffer, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = std::vsprintf(buffer, format, args);
    va_end(args);
    return n;
}
int __cdecl O_Atexit(void (*)()) { return 0; }
// Zeroed, as the port's initialisers leave what the original's constructors do not set.
void *__cdecl O_NewZero(size_t size) { return std::calloc(1, size ? size : 1); }

// ---- the chunks ----
std::string Raw(const void *p, size_t n) { return std::string(static_cast<const char *>(p), n); }
template <class T> std::string Pod(T v) { return Raw(&v, sizeof v); }
std::string Chunk(int id, const std::string &payload)
{
    return Pod(uint16_t(id)) + Pod(uint32_t(6 + payload.size())) + payload;
}
std::string Hex(const std::string &s)
{
    const char *const digits = "0123456789abcdef";
    std::string out(s.size() * 2, ' ');
    for (size_t k = 0; k < s.size(); ++k) {
        out[k * 2] = digits[uint8_t(s[k]) >> 4];
        out[k * 2 + 1] = digits[uint8_t(s[k]) & 15];
    }
    return out;
}
std::string Quote(const C_str &s) { return "'" + std::string(s.c_str(), s.Size()) + "'"; }
// The files both sides may have written.
void SnapFiles()
{
    for (const auto &f : g_files)
        g_log.push_back("file " + f.first + " " + Hex(f.second));
    for (const auto &o : g_openFiles)
        g_log.push_back("open " + o.second.name + " at " + std::to_string(o.second.at));
}

void StartSide(int side, const std::map<std::string, std::string> &files)
{
    g_side = side;
    g_log.clear();
    g_files = files;
    g_openFiles.clear();
    g_nextFile = 1;
    g_reads = 0;
}

struct S_Redirect {
    uint32_t at;
    const void *to;
};
void SetUpProfileKit()
{
    const S_Redirect redirects[] = {
        {0x007e6334, reinterpret_cast<const void *>(O_Sprintf)},
        {0x007e562e, reinterpret_cast<const void *>(O_Atexit)},
        {0x007e566f, reinterpret_cast<const void *>(O_NewZero)},
        {0x007e53a4, reinterpret_cast<const void *>(O_dtaOpen)},
        {0x007e53aa, reinterpret_cast<const void *>(O_dtaOpenWrite)},
        {0x007e53b0, reinterpret_cast<const void *>(O_dtaClose)},
        {0x007e5392, reinterpret_cast<const void *>(O_dtaWrite)},
        {0x007e5398, reinterpret_cast<const void *>(O_dtaSeek)},
        {0x007e539e, reinterpret_cast<const void *>(O_dtaRead)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

// HD2_PROFILE_SEED, HD2_PROFILE_ROUNDS (default 1,500; HD2_PROFILE_QUICK: 300).
int Rounds()
{
    if (const char *s = std::getenv("HD2_PROFILE_SEED"))
        g_rng.seed(uint32_t(std::strtoul(s, nullptr, 10)) * 7919u + 64u);
    if (const char *s = std::getenv("HD2_PROFILE_ROUNDS"))
        return std::atoi(s);
    return std::getenv("HD2_PROFILE_QUICK") ? 300 : 1500;
}

}  // namespace H
int RW_DATA_CALL dtaOpen(const char *name, bool flag) { return H::FileOpen(name, false, flag); }
int RW_DATA_CALL dtaOpenWrite(const char *name, int flag) { return H::FileOpen(name, true, flag); }
int RW_DATA_CALL dtaSeek(int h, int offset, int origin) { return H::FileSeek(h, offset, origin); }
int RW_DATA_CALL dtaRead(int h, void *data, int size) { return H::FileRead(h, data, size); }
int RW_DATA_CALL dtaWrite(int h, const void *data, int size) { return H::FileWrite(h, data, size); }
bool RW_DATA_CALL dtaClose(int h) { return H::FileClose(h); }
