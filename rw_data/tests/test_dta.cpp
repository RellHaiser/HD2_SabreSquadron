// Functional test of rw_data through its public interface, writing a log of every call and result.
//
//   test_dta <fixture dir> [rw_data.dll]
//
// The fixture (made by build_rw_data.py --test, see make_fixture there) is a folder holding
// Test.dta, an archive of the folder pack/ packed by tools/dta_pack.py with the key below, and the
// same files on disk under disk/. The test mounts the archive, reads its files in pieces and with
// seeks, opens disk files under names in another case and with '\' (the POSIX build's case-insensitive
// path layer), writes files directly and through a temporary file, keeps a file log and records and
// plays back an FQL file.
//
// The log holds only what every correct build prints alike (no times, no handles' meaning beyond
// their sign), so the logs of the original DLL, of the 32-bit port and of a POSIX build can be
// compared line for line. On Windows the second argument names the DLL to load (the original or the
// port); a POSIX build links rw_data's sources in. Exit code 0 when every check passed.
#include "rw_data.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32) && !defined(LS3D_FORCE_POSIX)
#define TEST_LOAD_DLL 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#define TEST_LOAD_DLL 0
#include "platform/win_types.h"   // FILETIME, which rw_data.h only declares (-I rw_data/src)
#endif

namespace {

constexpr uint32_t KEY_LOW = 0x12345678;
constexpr uint32_t KEY_HIGH = 0x9ABCDEF0;

// The interface, loaded from a DLL or linked in.
struct S_Api {
    decltype(&dtaCreate) create;
    decltype(&dtaOpen) open;
    decltype(&dtaOpenWrite) openWrite;
    decltype(&dtaRead) read;
    decltype(&dtaWrite) write;
    decltype(&dtaSeek) seek;
    decltype(&dtaClose) close;
    decltype(&dtaFlush) flush;
    decltype(&dtaGetTime) getTime;
    decltype(&dtaDelete) remove;
    decltype(&dtaBin2Text) bin2Text;
    decltype(&dtaOpenFileLog) openFileLog;
    decltype(&dtaCloseFileLog) closeFileLog;
    decltype(&dtaAddDir) addDir;
    decltype(&dtaAddExtension) addExtension;
    decltype(&dtaCreateFQL) createFQL;
    decltype(&dtaCloseFQL) closeFQL;
    decltype(&dtaFQLBegin) fqlBegin;
    decltype(&dtaFQLEnd) fqlEnd;
    decltype(&dtaSetCallbackERR) setCallback;
};

S_Api g_api;
int g_failures = 0;

#if TEST_LOAD_DLL
// `name` is x86's decorated __stdcall name; other archs export it undecorated (_dtaOpen@8 is dtaOpen there).
template <typename T>
bool Load(HMODULE dll, const char *name, T &function)
{
#if !defined(_M_IX86)
    char plain[64];
    std::snprintf(plain, sizeof plain, "%s", name + 1);
    if (char *at = std::strchr(plain, '@'))
        *at = '\0';
    name = plain;
#endif
    function = reinterpret_cast<T>(GetProcAddress(dll, name));
    if (!function)
        std::printf("missing export %s\n", name);
    return function != nullptr;
}

bool LoadApi(const char *path)
{
    const HMODULE dll = LoadLibraryA(path);
    if (!dll) {
        std::printf("cannot load %s\n", path);
        return false;
    }
    bool ok = true;
    ok &= Load(dll, "_dtaCreate@4", g_api.create);
    ok &= Load(dll, "_dtaOpen@8", g_api.open);
    ok &= Load(dll, "_dtaOpenWrite@8", g_api.openWrite);
    ok &= Load(dll, "_dtaRead@12", g_api.read);
    ok &= Load(dll, "_dtaWrite@12", g_api.write);
    ok &= Load(dll, "_dtaSeek@12", g_api.seek);
    ok &= Load(dll, "_dtaClose@4", g_api.close);
    ok &= Load(dll, "_dtaFlush@4", g_api.flush);
    ok &= Load(dll, "_dtaGetTime@12", g_api.getTime);
    ok &= Load(dll, "_dtaDelete@4", g_api.remove);
    ok &= Load(dll, "_dtaBin2Text@8", g_api.bin2Text);
    ok &= Load(dll, "_dtaOpenFileLog@8", g_api.openFileLog);
    ok &= Load(dll, "_dtaCloseFileLog@4", g_api.closeFileLog);
    ok &= Load(dll, "_dtaAddDir@8", g_api.addDir);
    ok &= Load(dll, "_dtaAddExtension@8", g_api.addExtension);
    ok &= Load(dll, "_dtaCreateFQL@4", g_api.createFQL);
    ok &= Load(dll, "_dtaCloseFQL@0", g_api.closeFQL);
    ok &= Load(dll, "_dtaFQLBegin@4", g_api.fqlBegin);
    ok &= Load(dll, "_dtaFQLEnd@0", g_api.fqlEnd);
    ok &= Load(dll, "_dtaSetCallbackERR@4", g_api.setCallback);
    return ok;
}
#else
bool LoadApi(const char *)
{
    g_api = {dtaCreate,    dtaOpen,         dtaOpenWrite,   dtaRead,   dtaWrite,     dtaSeek,      dtaClose,
             dtaFlush,     dtaGetTime,      dtaDelete,      dtaBin2Text, dtaOpenFileLog, dtaCloseFileLog, dtaAddDir,
             dtaAddExtension, dtaCreateFQL, dtaCloseFQL,    dtaFQLBegin, dtaFQLEnd,  dtaSetCallbackERR};
    return true;
}
#endif

void Check(bool ok, const std::string &what)
{
    if (!ok) {
        ++g_failures;
        std::printf("FAILED: %s\n", what.c_str());
    }
}

uint32_t Crc32(const uint8_t *data, size_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

std::vector<uint8_t> ReadWhole(const std::string &path)
{
    std::vector<uint8_t> data;
    if (FILE *f = std::fopen(path.c_str(), "rb")) {
        uint8_t buffer[4096];
        size_t n;
        while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0)
            data.insert(data.end(), buffer, buffer + n);
        std::fclose(f);
    }
    return data;
}

void RW_DATA_CDECL OnError(C_DtaArchive *, const char *fileName, int error)
{
    // (Only the name's last part: the folder differs between runs.)
    const char *name = fileName ? fileName : "";
    for (const char *p = name; *p; ++p) {
        if (*p == '\\' || *p == '/')
            name = p + 1;
    }
    std::printf("  error callback: %s %d\n", name, error);
}

std::string g_fixture;   // the fixture's folder, left out of the log

// `name` without the fixture's folder.
std::string Shown(const char *name)
{
    const std::string text = name;
    return text.compare(0, g_fixture.size(), g_fixture) == 0 ? "<fixture>" + text.substr(g_fixture.size()) : text;
}

// Reads a whole file through dtaRead in pieces of `piece` bytes; logs its size and CRC and compares
// it with `expected`.
void ReadAll(const char *name, bool archivesFirst, int piece, const std::vector<uint8_t> &expected)
{
    const int handle = g_api.open(name, archivesFirst);
    std::printf("open %s archivesFirst=%d -> %s\n", Shown(name).c_str(), archivesFirst, handle >= 0 ? "ok" : "failed");
    Check(handle >= 0, std::string("open ") + name);
    if (handle < 0)
        return;
    const int size = g_api.seek(handle, 0, 2);
    g_api.seek(handle, 0, 0);
    std::vector<uint8_t> data;
    std::vector<uint8_t> buffer(static_cast<size_t>(piece));
    for (;;) {
        const int n = g_api.read(handle, buffer.data(), piece);
        if (n <= 0)
            break;
        data.insert(data.end(), buffer.begin(), buffer.begin() + n);
    }
    std::printf("  size %d, read %u bytes in pieces of %d, crc %08x\n", size, static_cast<unsigned>(data.size()),
                piece, Crc32(data.data(), data.size()));
    Check(data == expected, std::string("content of ") + name);
    _FILETIME time;
    std::printf("  dtaGetTime -> %d\n", g_api.getTime(handle, &time, false));
    g_api.close(handle);
}

// Seeks to positions around the 32 KB blocks and reads a few bytes at each.
void SeekAndRead(const char *name, const std::vector<uint8_t> &expected)
{
    const int handle = g_api.open(name, true);
    Check(handle >= 0, std::string("open for seeking ") + name);
    if (handle < 0)
        return;
    const int size = static_cast<int>(expected.size());
    const int positions[] = {0, 1, 0x7FFF, 0x8000, 0x8001, 0x10000 - 3, 70000, size / 2, size - 5, 0x8000 * 3 + 7, 3};
    uint32_t combined = 0;
    for (const int position : positions) {
        if (position < 0 || position >= size)
            continue;
        const int at = g_api.seek(handle, position, 0);
        uint8_t bytes[37] = {};
        const int n = g_api.read(handle, bytes, sizeof(bytes));
        const int want = std::min<int>(static_cast<int>(sizeof(bytes)), size - position);
        Check(at == position && n == want && std::memcmp(bytes, expected.data() + position, static_cast<size_t>(want)) == 0,
              std::string("seek and read ") + name + " at " + std::to_string(position));
        combined = combined * 31 + Crc32(bytes, static_cast<size_t>(n > 0 ? n : 0)) + static_cast<uint32_t>(at);
    }
    // Relative and from-the-end seeks.
    g_api.seek(handle, 100, 0);
    const int relative = g_api.seek(handle, 0x9000, 1);
    const int fromEnd = g_api.seek(handle, -10, 2);
    const int pastEnd = g_api.seek(handle, 1, 2);
    const int beyond = g_api.seek(handle, 2, 2);
    std::printf("seeks in %s: combined %08x, relative %d, from end %d, past end %d, beyond %d\n", Shown(name).c_str(), combined,
                relative, fromEnd, pastEnd, beyond);
    g_api.close(handle);
}

std::string Join(const std::string &dir, const char *name)
{
    return dir + "/" + name;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::printf("usage: test_dta <fixture dir> [rw_data.dll]\n");
        return 2;
    }
    const std::string dir = argv[1];
    g_fixture = dir;
    if (!LoadApi(argc > 2 ? argv[2] : nullptr))
        return 2;
    g_api.setCallback(OnError);

    const std::vector<uint8_t> text = ReadWhole(Join(dir, "disk/Tables/Items.txt"));
    const std::vector<uint8_t> big = ReadWhole(Join(dir, "disk/Data/Big.bin"));
    const std::vector<uint8_t> noise = ReadWhole(Join(dir, "disk/Data/Noise.bin"));
    const std::vector<uint8_t> empty;
    Check(!text.empty() && big.size() > 0x20000 && !noise.empty(), "fixture files");

    // A missing archive, then the test archive under a name in another case (POSIX: the path layer).
    std::printf("dtaCreate missing -> %s\n", g_api.create(Join(dir, "Missing.dta").c_str()) ? "archive" : "null");
    C_DtaArchive *archive = g_api.create((dir + "\\TEST.DTA").c_str());
    std::printf("dtaCreate TEST.DTA -> %s\n", archive ? "archive" : "null");
    Check(archive != nullptr, "dtaCreate");
    if (!archive)
        return 1;
    // The key in the game's two steps (app.cpp).
    const uint32_t maskLow = 0x0BADF00D;
    const uint32_t maskHigh = 0xC0FFEE11;
    archive->XorKey(KEY_LOW ^ maskLow, KEY_HIGH ^ maskHigh);
    const uint64_t current = archive->GetKey();
    const bool keyed = archive->XorKey(static_cast<uint32_t>(current) ^ KEY_LOW,
                                       static_cast<uint32_t>(current >> 32) ^ KEY_HIGH);
    std::printf("XorKey -> %d, priority %d\n", keyed, archive->GetPriority());

    // Archived files, in several piece sizes and with the names in other cases.
    ReadAll("Tables\\Items.txt", true, 4096, text);
    ReadAll("tables\\ITEMS.TXT", true, 7, text);
    ReadAll("DATA\\big.bin", true, 0x8000, big);
    ReadAll("Data\\Big.bin", true, 100000, big);
    ReadAll("Data\\Big.bin", true, 0x8000 + 1, big);
    ReadAll("data\\noise.BIN", true, 999, noise);
    ReadAll("Data\\Empty.bin", true, 16, empty);
    SeekAndRead("Data\\Big.bin", big);
    SeekAndRead("Data\\Noise.bin", noise);
    std::printf("open missing archived name -> %d\n", g_api.open("Data\\Nothing.bin", true));

    // Disk files under names in other cases and with '\' (the archive has the same names: the disk
    // is searched first when archivesFirst is false).
    const std::string diskText = dir + "\\DISK\\tables\\items.TXT";
    ReadAll(diskText.c_str(), false, 333, text);
    const std::string diskBig = dir + "/disk/DATA/Big.BIN";
    ReadAll(diskBig.c_str(), false, 0x8000, big);
    SeekAndRead(diskBig.c_str(), big);
    std::printf("open missing disk name -> %d\n", g_api.open((dir + "\\disk\\nothing.txt").c_str(), false));
    std::printf("open a directory -> %d\n", g_api.open((dir + "\\disk\\Tables").c_str(), false));

    // Writing: a new file, then the same through a temporary file, then a failed open.
    const std::string written = dir + "\\OUT\\written.bin";
    int handle = g_api.openWrite(written.c_str(), 0x10000);
    std::printf("dtaOpenWrite -> %s\n", handle >= 0 ? "ok" : "failed");
    Check(handle >= 0, "dtaOpenWrite");
    if (handle >= 0) {
        // (One call per statement: the order of a call's arguments is the compiler's choice.)
        const int first = g_api.write(handle, noise.data(), 1000);
        const int second = g_api.write(handle, noise.data() + 1000, static_cast<int>(noise.size()) - 1000);
        std::printf("  dtaWrite -> %d, %d\n", first, second);
        const int at = g_api.seek(handle, 10, 0);
        std::printf("  dtaSeek 10 -> %d, dtaWrite -> %d\n", at, g_api.write(handle, "0123", 4));
        uint8_t byte;
        std::printf("  dtaRead of a written file -> %d\n", g_api.read(handle, &byte, 1));
        const bool flushed = g_api.flush(handle);
        std::printf("  dtaFlush -> %d, dtaClose -> %d\n", flushed, g_api.close(handle));
        std::vector<uint8_t> expected = noise;
        std::memcpy(expected.data() + 10, "0123", 4);
        Check(ReadWhole(Join(dir, "Out/written.bin")) == expected, "written file");
        ReadAll(written.c_str(), false, 4096, expected);
    }
    handle = g_api.openWrite((dir + "\\out\\WRITTEN.bin").c_str(), 0x10100);
    std::printf("dtaOpenWrite through a temporary file -> %s\n", handle >= 0 ? "ok" : "failed");
    if (handle >= 0) {
        g_api.write(handle, "replaced", 8);
        std::printf("  dtaClose -> %d\n", g_api.close(handle));
        // (The old file is deleted and the temporary one renamed: the name is now spelt as given.)
        const std::vector<uint8_t> replaced = ReadWhole(Join(dir, "Out/WRITTEN.bin"));
        Check(replaced == std::vector<uint8_t>({'r', 'e', 'p', 'l', 'a', 'c', 'e', 'd'}), "file replaced through .tmp");
        Check(ReadWhole(Join(dir, "Out/WRITTEN.bin.tmp")).empty(), "temporary file gone");
    }
    handle = g_api.openWrite((dir + "\\out\\appended.bin").c_str(), 0);
    if (handle >= 0) {
        g_api.write(handle, "abc", 3);
        g_api.close(handle);
        handle = g_api.openWrite((dir + "\\OUT\\Appended.bin").c_str(), 0);   // OPEN_ALWAYS: kept, overwritten from 0
        g_api.write(handle, "X", 1);
        g_api.close(handle);
        const std::vector<uint8_t> appended = ReadWhole(Join(dir, "Out/appended.bin"));
        std::printf("dtaOpenWrite without truncation -> \"%.*s\"\n", static_cast<int>(appended.size()),
                    reinterpret_cast<const char *>(appended.data()));
    }
    std::printf("dtaOpenWrite in a missing directory -> %d\n",
                g_api.openWrite((dir + "\\nowhere\\x.bin").c_str(), 0x10000));
    const bool deleted = g_api.remove((dir + "\\OUT\\APPENDED.BIN").c_str());
    std::printf("dtaDelete -> %d, again -> %d\n", deleted, g_api.remove((dir + "\\out\\appended.bin").c_str()));

    // dtaBin2Text.
    char crlf[] = "a\r\nb\r\n\r\nc\r";
    std::printf("dtaBin2Text -> %d\n", g_api.bin2Text(crlf, static_cast<int>(std::strlen(crlf))));

    // A file log of the names opened under Data\.
    const int log = g_api.openFileLog((dir + "\\out\\files.log").c_str(), 0x10000);
    g_api.addDir(log, "data\\");
    g_api.addExtension(log, "txt");
    ReadAll("Data\\Noise.bin", true, 50000, noise);
    ReadAll("Tables\\Items.txt", true, 50000, text);
    std::printf("dtaCloseFileLog -> %d\n", g_api.closeFileLog(log));
    const std::vector<uint8_t> logged = ReadWhole(Join(dir, "Out/files.log"));
    std::string shownLog;   // (CR and LF escaped: Windows' stdout would turn "\n" into "\r\n")
    for (const uint8_t c : logged)
        shownLog += c == '\r' ? std::string("\\r") : c == '\n' ? std::string("\\n") : std::string(1, static_cast<char>(c));
    std::printf("file log: \"%s\"\n", shownLog.c_str());

    // FQL: record the reads of a "load", then play them back.
    const std::string fql = dir + "\\Out\\load.fql";
    std::printf("dtaCreateFQL -> %d\n", g_api.createFQL(fql.c_str()));
    ReadAll("Data\\Big.bin", true, 5000, big);
    ReadAll("Tables\\Items.txt", true, 64, text);
    g_api.closeFQL();
    std::printf("FQL file: %u bytes\n", static_cast<unsigned>(ReadWhole(Join(dir, "Out/load.fql")).size()));
    std::printf("dtaFQLBegin -> %d\n", g_api.fqlBegin(fql.c_str()));
    ReadAll("Data\\Big.bin", true, 5000, big);
    ReadAll("Tables\\Items.txt", true, 64, text);
    g_api.fqlEnd();

    std::printf("Release -> %d\n", archive->Release());
    std::printf("test_dta: %s\n", g_failures ? "FAILED" : "passed");
    return g_failures ? 1 : 0;
}
