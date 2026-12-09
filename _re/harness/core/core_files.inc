// The data files in memory (both sides), and the making of chunked ones.
namespace H {
std::map<std::string, std::string> g_files;
struct S_OpenFile {
    std::string name;
    int at = 0;
};
std::map<int, S_OpenFile> g_openFiles;
int g_nextFile = 1;
int g_readCut = 0, g_writesLeft = -1;   // bytes each read gives too few, writes until one fails (-1: none does; -2: no file opened for them)
int __stdcall FileOpen(const char *name, bool archivesFirst)
{
    const int h = g_files.count(name) ? g_nextFile++ : -1;
    if (h != -1)
        g_openFiles[h] = S_OpenFile{name, 0};
    Log("dtaOpen %s %d -> %d", name, archivesFirst, h);
    return h;
}
int __stdcall FileOpenWrite(const char *name, int flags)
{
    if (g_writesLeft == -2) {
        Log("dtaOpenWrite %s %x -> -1", name, flags);
        return -1;
    }
    g_files[name].clear();
    g_openFiles[g_nextFile] = S_OpenFile{name, 0};
    Log("dtaOpenWrite %s %x -> %d", name, flags, g_nextFile);
    return g_nextFile++;
}
int __stdcall FileSeek(int handle, int offset, int origin)
{
    if (!g_openFiles.count(handle))
        return -1;
    S_OpenFile &o = g_openFiles[handle];
    o.at = origin == 0 ? offset : origin == 1 ? o.at + offset : int(g_files[o.name].size()) + offset;
    return o.at;
}
int __stdcall FileRead(int handle, void *data, int size)
{
    if (!g_openFiles.count(handle))
        return -1;
    S_OpenFile &o = g_openFiles[handle];
    const std::string &f = g_files[o.name];
    const int got = o.at < 0 || o.at >= int(f.size()) ? 0 : std::max(0, std::min(int(f.size()) - o.at, size - g_readCut));
    if (got)
        std::memcpy(data, f.data() + o.at, size_t(got));
    o.at += got;
    return got;
}
int __stdcall FileWrite(int handle, const void *data, int size)
{
    if (g_writesLeft == 0)
        return 0;
    if (g_writesLeft > 0)
        --g_writesLeft;
    S_OpenFile &o = g_openFiles[handle];
    std::string &f = g_files[o.name];
    if (o.at + size > int(f.size()))
        f.resize(size_t(o.at + size));
    std::memcpy(&f[size_t(o.at)], data, size_t(size));
    o.at += size;
    return size;
}
bool __stdcall FileClose(int handle)
{
    Log("dtaClose %d", handle);
    return g_openFiles.erase(handle) != 0;
}
void FilesSetUp()
{
    RedirectOriginal(0x007e53a4, Fn(FileOpen));
    RedirectOriginal(0x007e53aa, Fn(FileOpenWrite));
    RedirectOriginal(0x007e53b0, Fn(FileClose));
    RedirectOriginal(0x007e5392, Fn(FileWrite));
    RedirectOriginal(0x007e5398, Fn(FileSeek));
    RedirectOriginal(0x007e539e, Fn(FileRead));
}
void ResetFiles()
{
    g_openFiles.clear();
    g_nextFile = 1;
}

template <class T> std::string Bytes(T v) { return std::string(reinterpret_cast<const char *>(&v), sizeof v); }
std::string Chunk(int id, const std::string &data) { return Bytes(uint16_t(id)) + Bytes(uint32_t(data.size() + 6)) + data; }
std::string Text(const std::string &s) { return s + std::string(1, 0); }
std::string RandomBytes(int size)
{
    std::string s;
    while (int(s.size()) < size)
        s += char(U32());
    return s;
}
std::string Hex(const std::string &s)
{
    std::string out;
    char text[4];
    for (const char c : s) {
        std::snprintf(text, sizeof text, "%02x", uint8_t(c));
        out += text;
    }
    return out;
}
// A file's contents, in lines the log does not cut.
void LogFile(const char *name)
{
    const std::string hex = Hex(g_files[name]);
    Log("%s %u bytes", name, unsigned(hex.size() / 2));
    for (size_t k = 0; k < hex.size(); k += 400)
        Log("  %s", hex.substr(k, 400).c_str());
}
// (C_chunk's layout is the original's.)
void LogChunk(const C_chunk &c) { Log("chunk depth %d at %d", c.m_depth, c.m_open ? FileSeek(c.m_handle, 0, 1) : -2); }
static_assert(sizeof(C_chunk) == 0x414, "C_chunk as the original's");
}  // namespace H
int RW_DATA_CALL dtaOpen(const char *name, bool archivesFirst) { return H::FileOpen(name, archivesFirst); }
int RW_DATA_CALL dtaOpenWrite(const char *name, int flags) { return H::FileOpenWrite(name, flags); }
int RW_DATA_CALL dtaSeek(int h, int offset, int origin) { return H::FileSeek(h, offset, origin); }
int RW_DATA_CALL dtaRead(int h, void *data, int size) { return H::FileRead(h, data, size); }
int RW_DATA_CALL dtaWrite(int h, const void *data, int size) { return H::FileWrite(h, data, size); }
bool RW_DATA_CALL dtaClose(int h) { return H::FileClose(h); }
