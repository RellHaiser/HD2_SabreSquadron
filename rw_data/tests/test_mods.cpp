// Test of the port's additions: the mod archives of the Mods folder (src/dta_mods.cpp) and the LZ4
// blocks (src/dta_lz4.cpp). The original DLL has neither, so this test runs on the port only.
//
//   test_mods <fixture dir> [rw_data.dll]
//
// The fixture (made by build_rw_data.py --test, see make_mods_fixture there):
//   Game.dta             the host's archive, packed with the test key: readme.txt "game",
//                        game_only.txt "game only", Loose\loose.txt "game"
//   Loose/loose.txt      "disk" (a loose file on disk; the test runs in the fixture's folder)
//   Mods/a_mod.dta       blank key, LZ4:    readme.txt "mod a", a.txt "a", lz4.bin (Pattern 13)
//   Mods/B_Mod.DTA       blank key, LZ4 HC: readme.txt "mod b", b.txt "b", Loose\loose.txt "mod b",
//                        lz4hc.bin (Pattern 29)
//   Mods/Keyed.dta       packed with the test key (rejected)
//   Mods/Off.dta         blank key: off.txt "off"
//   Mods/NotAnArchive.dta "nope" (rejected)
// It follows the Rust port's tests/archive.rs mod_archives. Exit code 0 when every check passed.
#include "rw_data.h"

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
#include <unistd.h>
#if defined(_WIN32)
#include <direct.h>
#endif
#endif

namespace {

constexpr uint32_t KEY_LOW = 0x12345678;    // build_rw_data.py's TEST_KEY
constexpr uint32_t KEY_HIGH = 0x9ABCDEF0;
constexpr uint32_t BIG_SIZE = 3 * 0x8000 + 777;

struct S_Api {
    decltype(&dtaCreate) create;
    decltype(&dtaOpen) open;
    decltype(&dtaRead) read;
    decltype(&dtaClose) close;
    decltype(&dtaSetCallbackERR) setCallback;
    decltype(&dtaModsMounted) modsMounted;
};

S_Api g_api;
int g_failures = 0;
int g_errors = 0;

#if TEST_LOAD_DLL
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
    ok &= Load(dll, "_dtaRead@12", g_api.read);
    ok &= Load(dll, "_dtaClose@4", g_api.close);
    ok &= Load(dll, "_dtaSetCallbackERR@4", g_api.setCallback);
    ok &= Load(dll, "_dtaModsMounted@0", g_api.modsMounted);
    return ok;
}

void SetModsDir(const std::string &dir)
{
    SetEnvironmentVariableA("RW_DATA_MODS_DIR", dir.c_str());
}

bool ChangeDir(const std::string &dir)
{
    return SetCurrentDirectoryA(dir.c_str()) != FALSE;
}
#else
bool LoadApi(const char *)
{
    g_api = {dtaCreate, dtaOpen, dtaRead, dtaClose, dtaSetCallbackERR, dtaModsMounted};
    return true;
}

void SetModsDir(const std::string &dir)
{
#if defined(_WIN32)
    _putenv_s("RW_DATA_MODS_DIR", dir.c_str());
#else
    setenv("RW_DATA_MODS_DIR", dir.c_str(), 1);
#endif
}

bool ChangeDir(const std::string &dir)
{
#if defined(_WIN32)
    return _chdir(dir.c_str()) == 0;
#else
    return chdir(dir.c_str()) == 0;
#endif
}
#endif

void Check(bool ok, const std::string &what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what.c_str());
    if (!ok)
        ++g_failures;
}

void RW_DATA_CDECL CountErrors(C_DtaArchive *, const char *fileName, int error)
{
    std::printf("  error callback: %s %d\n", fileName ? fileName : "", error);
    ++g_errors;
}

std::string Join(const std::string &dir, const char *name)
{
    return dir + "/" + name;
}

std::string ReadText(const std::string &path)
{
    std::string text;
    if (FILE *f = std::fopen(path.c_str(), "rb")) {
        char buffer[4096];
        size_t n;
        while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0)
            text.append(buffer, n);
        std::fclose(f);
    }
    return text;
}

bool WriteText(const std::string &path, const char *text)
{
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f)
        return false;
    std::fputs(text, f);
    std::fclose(f);
    return true;
}

// Opens a file and reads it whole; "<none>" when it cannot be opened.
std::string Read(const char *name, bool archivesFirst)
{
    const int handle = g_api.open(name, archivesFirst);
    if (handle < 0)
        return "<none>";
    std::string data;
    char buffer[5000];   // (not a multiple of the 32 KB blocks)
    int n;
    while ((n = g_api.read(handle, buffer, sizeof(buffer))) > 0)
        data.append(buffer, static_cast<size_t>(n));
    g_api.close(handle);
    return data;
}

// The contents of lz4.bin / lz4hc.bin (build_rw_data.py's mods_pattern).
std::string Pattern(int k)
{
    std::string data(BIG_SIZE, '\0');
    for (uint32_t i = 0; i < BIG_SIZE; ++i)
        data[i] = static_cast<char>((i / 7 + (i >> 11) * k + (i % 251 == 0 ? i / 251 : 0)) & 0xFF);
    return data;
}

C_DtaArchive *MountGame(const std::string &dir)
{
    C_DtaArchive *archive = g_api.create(Join(dir, "Game.dta").c_str());
    if (archive)
        archive->SetKey(KEY_LOW, KEY_HIGH);
    return archive;
}

bool Contains(const std::string &text, const char *part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::printf("usage: test_mods <fixture dir> [rw_data.dll]\n");
        return 2;
    }
    const std::string dir = argv[1];
    const std::string mods = Join(dir, "Mods");
    if (!LoadApi(argc > 2 ? argv[2] : nullptr))
        return 2;
    Check(ChangeDir(dir), "the fixture is the current folder");
    SetModsDir(mods);
    std::remove(Join(mods, "load_order.txt").c_str());   // (left by an earlier run)
    std::remove(Join(mods, "mods.log").c_str());
    const dtaErrorCallback previous = g_api.setCallback(CountErrors);
    const char *loose = "Loose\\loose.txt";

    // 1. No load order: alphabetical, the first mod wins; loose files win over archives.
    Check(g_api.modsMounted() == 0, "nothing mounted before the first dtaCreate");
    C_DtaArchive *game = MountGame(dir);
    Check(game != nullptr, "the game's archive mounts");
    if (!game)
        return 1;
    Check(g_api.modsMounted() == 3, "a_mod, B_Mod and Off mounted (Keyed and NotAnArchive rejected)");
    Check(game->GetPriority() == 3, "the mods come before the game's archive");
    Check(Read("readme.txt", false) == "mod a", "the first mod wins");
    Check(Read("game_only.txt", false) == "game only", "the game's own file");
    Check(Read("b.txt", false) == "b", "the second mod's own file");
    Check(Read("off.txt", false) == "off", "Off is mounted without a load order");
    Check(Read("keyed.txt", false) == "<none>", "the keyed mod is not mounted");
    Check(Read(loose, false) == "disk", "a loose file wins over the archives");
    Check(Read(loose, true) == "mod b", "archivesFirst: the mod wins over the disk");
    Check(Read("lz4.bin", false) == Pattern(13), "LZ4 blocks decode");
    Check(Read("lz4hc.bin", false) == Pattern(29), "LZ4 HC blocks decode");
    Check(g_errors == 0, "the rejected mods did not reach the host's callback");
    std::string log = ReadText(Join(mods, "mods.log"));
    Check(Contains(log, "Mod archive 1: ") && Contains(log, "a_mod.dta"), "mods.log lists a_mod first");
    Check(Contains(log, "Keyed.dta' could not be read"), "mods.log: the keyed archive");
    Check(Contains(log, "NotAnArchive.dta' is not a .dta archive"), "mods.log: the file that is not an archive");

    // 2. Releasing the host's last archive releases the mods.
    game->Release();
    Check(g_api.modsMounted() == 0, "the mods go with the host's last archive");
    Check(Read("a.txt", true) == "<none>", "a mod's file is gone");

    // 3. A load order: B first and before loose files, Off disabled, a missing name, prefer_archives
    //    off. The next dtaCreate mounts the mods again.
    Check(WriteText(Join(mods, "load_order.txt"),
                    "# test\r\nprefer_archives = no\r\n+b_mod   # comment\r\n-off\r\nMissing.dta\r\n"),
          "load_order.txt written");
    game = MountGame(dir);
    Check(g_api.modsMounted() == 2, "B_Mod and a_mod mounted");
    Check(Read("readme.txt", false) == "mod b", "B_Mod comes first");
    Check(Read("a.txt", false) == "a", "a_mod is still mounted");
    Check(Read("off.txt", false) == "<none>", "Off is disabled");
    Check(Read(loose, false) == "mod b", "'+': B_Mod is searched before the disk");
    log = ReadText(Join(mods, "mods.log"));
    Check(Contains(log, "B_Mod.DTA (searched before loose files)"), "mods.log: '+'");
    Check(Contains(log, "'Missing.dta' is in load_order.txt"), "mods.log: the missing name");
    Check(Contains(log, "Mod archive disabled: "), "mods.log: the disabled archive");
    Check(Contains(log, "prefer_archives = no"), "mods.log: the setting");
    Check(Contains(log, "Keyed.dta' could not be read"), "mods.log keeps the first mount's lines");

    // 4. prefer_archives = yes: every archive comes before the disk, and the switch is restored.
    Check(!game->SetPreferArchives(false), "prefer_archives was no");
    game->Release();
    Check(WriteText(Join(mods, "load_order.txt"), "prefer_archives = yes\n"), "load_order.txt rewritten");
    game = MountGame(dir);
    Check(Read(loose, false) == "mod b", "prefer_archives: the archives come before the disk");
    Check(Read("readme.txt", false) == "mod a", "alphabetical again");
    game->Release();
    Check(g_api.modsMounted() == 0, "released again");
    SetModsDir(Join(dir, "no_such_folder"));
    C_DtaArchive *probe = MountGame(dir);
    Check(probe != nullptr && g_api.modsMounted() == 0, "no Mods folder: nothing mounted");
    if (probe) {
        Check(!probe->SetPreferArchives(false), "prefer_archives went back to no with the mods");
        probe->Release();
    }

    // 5. A failed dtaCreate mounts nothing.
    SetModsDir(mods);
    Check(g_api.create(Join(dir, "missing_archive.dta").c_str()) == nullptr, "a missing archive fails");
    Check(g_api.modsMounted() == 0, "a failed dtaCreate mounts nothing");

    g_api.setCallback(previous);
    std::printf("test_mods: %d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
