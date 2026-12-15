// Unit test of platform/ci_path.h, the case-insensitive path layer.
//
// Most cases run against an in-memory, case-sensitive file system, so they mean the same on every
// platform. The last ones use the real file system of a POSIX build (LS3D_POSIX), in a temporary
// directory; on a case-insensitive one (MinGW's LS3D_FORCE_POSIX check on Windows, macOS by default)
// they only check that the resolved names open.
//
// Build: any C++17 compiler, with -I rw_data/src (see build_rw_data.py --test). Exit code 0 = passed.
#include "platform/ci_path.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

#if LS3D_POSIX
#include <sys/stat.h>
#include <unistd.h>
#if defined(_WIN32)
#include <direct.h>
#endif
#endif

namespace {

int g_failures = 0;
int g_checks = 0;

void Check(bool ok, const char *what, const std::string &detail = std::string())
{
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAILED: %s %s\n", what, detail.c_str());
    }
}

void CheckEqual(const std::string &got, const std::string &expected, const char *what)
{
    Check(got == expected, what, "got \"" + got + "\", expected \"" + expected + "\"");
}

// A case-sensitive file system in memory. Paths are as the resolver forms them: "a/b", "/a/b", ".".
class C_FakeFileSystem final : public ci_path::FileSystem {
public:
    C_FakeFileSystem() { m_dirs["."] = {}; m_dirs["/"] = {}; }

    // Adds a file and its directories.
    void AddFile(const std::string &path) { Add(path, false); }
    void AddDir(const std::string &path) { Add(path, true); }

    bool Exists(const std::string &path) override
    {
        const std::string p = Normal(path);
        return m_files.count(p) != 0 || m_dirs.count(p) != 0;
    }

    bool List(const std::string &dir, std::vector<std::string> &names) override
    {
        const auto it = m_dirs.find(Normal(dir));
        if (it == m_dirs.end())
            return false;
        names.assign(it->second.names.begin(), it->second.names.end());
        names.push_back(".");
        names.push_back("..");
        return true;
    }

    bool Stamp(const std::string &dir, uint64_t &stamp, bool &settled) override
    {
        const auto it = m_dirs.find(Normal(dir));
        if (it == m_dirs.end())
            return false;
        stamp = it->second.stamp;
        settled = m_settled;
        return true;
    }

    bool m_settled = true;

private:
    // The path without "." parts, "x/.." pairs, empty parts and a trailing '/' ("." for nothing).
    static std::string Normal(const std::string &path)
    {
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= path.size()) {
            size_t end = path.find('/', start);
            if (end == std::string::npos)
                end = path.size();
            const std::string part = path.substr(start, end - start);
            if (part == "..") {
                if (!parts.empty())
                    parts.pop_back();
            } else if (!part.empty() && part != ".") {
                parts.push_back(part);
            }
            start = end + 1;
        }
        std::string out = !path.empty() && path[0] == '/' ? "/" : "";
        for (size_t i = 0; i < parts.size(); ++i)
            out += (i ? "/" : "") + parts[i];
        return out.empty() ? "." : out;
    }

    struct S_Dir {
        std::set<std::string> names;
        uint64_t stamp = 1;
    };

    void Add(const std::string &path, bool dir)
    {
        const size_t slash = path.rfind('/');
        std::string parent = slash == std::string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
        const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        if (parent != "." && parent != "/" && !m_dirs.count(parent))
            Add(parent, true);
        S_Dir &p = m_dirs[parent];
        if (p.names.insert(name).second)
            ++p.stamp;
        if (dir)
            m_dirs[path];
        else
            m_files.insert(path);
    }

    std::map<std::string, S_Dir> m_dirs;
    std::set<std::string> m_files;
};

void TestFake()
{
    C_FakeFileSystem fs;
    fs.AddFile("Maps/Mission01/scene.4ds");
    fs.AddFile("Maps/Mission01/Scene.bin");
    fs.AddFile("Tables/Readme.TXT");
    fs.AddFile("Tables/readme.txt");
    fs.AddFile("/game/data/X.txt");
    fs.AddDir("Saves");
    ci_path::Resolver r(fs);

    // Names that exist as written: only the separators change, nothing is listed.
    CheckEqual(r.Resolve("Maps\\Mission01\\scene.4ds"), "Maps/Mission01/scene.4ds", "exact name");
    CheckEqual(r.Resolve("Maps/Mission01/Scene.bin"), "Maps/Mission01/Scene.bin", "exact name, '/'");
    Check(r.Listings() == 0, "an exact name lists nothing");

    // Every part in another case.
    CheckEqual(r.Resolve("maps\\MISSION01\\SCENE.4DS"), "Maps/Mission01/scene.4ds", "case of every part");
    CheckEqual(r.Resolve("MAPS/mission01/scene.BIN"), "Maps/Mission01/Scene.bin", "case, '/'");
    CheckEqual(r.Resolve("\\GAME\\Data\\x.TXT"), "/game/data/X.txt", "absolute name");
    CheckEqual(r.Resolve("saves\\"), "Saves/", "trailing separator kept");
    CheckEqual(r.Resolve("maps\\\\.\\mission01\\..\\Mission01\\scene.4ds"), "Maps/./Mission01/../Mission01/scene.4ds",
               "'.', '..' and an empty part");

    // Several names differing only in case: the exact one, else the smallest.
    CheckEqual(r.Resolve("tables\\readme.txt"), "Tables/readme.txt", "exact among case variants");
    CheckEqual(r.Resolve("tables\\README.TXT"), "Tables/Readme.TXT", "smallest among case variants");

    // A name that is not there: the existing directories' spelling, the rest as written.
    CheckEqual(r.Resolve("maps\\mission01\\New.sav"), "Maps/Mission01/New.sav", "new file in existing directory");
    CheckEqual(r.Resolve("MAPS\\Nowhere\\Sub\\a.TXT"), "Maps/Nowhere/Sub/a.TXT", "missing directory");
    CheckEqual(r.Resolve("nothing.txt"), "nothing.txt", "missing file in the current directory");
    CheckEqual(r.Resolve(""), "", "empty name");
    CheckEqual(r.Resolve(nullptr), "", "null name");
    // Non-ASCII bytes are compared as they are (only A-Z fold).
    fs.AddFile("Text/\xC8""esky.txt");
    CheckEqual(r.Resolve("text\\\xC8""ESKY.TXT"), "Text/\xC8""esky.txt", "non-ASCII byte kept");
    Check(r.Resolve("text\\\xE8""esky.txt") == "Text/\xE8""esky.txt", "non-ASCII letters do not fold");

    // The cache: a second lookup lists nothing more ...
    r.Forget();
    r.Resolve("maps\\mission01\\scene.4ds");
    const unsigned listed = r.Listings();
    r.Resolve("MAPS\\MISSION01\\SCENE.4DS");
    r.Resolve("maps\\mission01\\scene.bin");
    Check(r.Listings() == listed, "cached directories are not listed again");
    // ... until a directory changes: then a new file is found.
    fs.AddFile("Maps/Mission01/Added.txt");
    CheckEqual(r.Resolve("maps\\mission01\\ADDED.TXT"), "Maps/Mission01/Added.txt", "file added after the listing");
    Check(r.Listings() == listed + 1, "a changed directory is listed again");
    // A miss is cached too.
    const unsigned beforeMiss = r.Listings();
    r.Resolve("maps\\mission01\\missing.txt");
    r.Resolve("maps\\mission01\\missing.txt");
    Check(r.Listings() == beforeMiss, "misses come from the cache");
    // A directory whose time is too recent is listed every time.
    fs.m_settled = false;
    const unsigned unsettled = r.Listings();
    r.Resolve("maps\\mission01\\scene.4ds_");
    r.Resolve("maps\\mission01\\scene.4ds_");
    Check(r.Listings() > unsettled + 1, "unsettled directories are listed again");
}

#if LS3D_POSIX

bool MakeDir(const std::string &path)
{
#if defined(_WIN32)
    return _mkdir(path.c_str()) == 0;
#else
    return mkdir(path.c_str(), 0777) == 0;
#endif
}

bool WriteFile(const std::string &path, const char *text)
{
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f)
        return false;
    std::fputs(text, f);
    std::fclose(f);
    return true;
}

bool CanOpen(const std::string &path)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::fclose(f);
    return true;
}

void TestNative()
{
    char cwd[4096];
    if (!getcwd(cwd, sizeof(cwd))) {
        Check(false, "getcwd");
        return;
    }
    const std::string root = std::string(cwd) + "/ci_path_test_" + std::to_string(static_cast<long>(std::rand()));
    Check(MakeDir(root) && MakeDir(root + "/Data") && MakeDir(root + "/Data/Maps"), "temporary directories");
    Check(WriteFile(root + "/Data/Maps/Scene.TXT", "x"), "temporary file");
    // Whether this file system tells case apart.
    const bool sensitive = !CanOpen(root + "/DATA/maps/scene.txt");
    std::printf("native file system: case-%s\n", sensitive ? "sensitive" : "insensitive");

    ci_path::Resolver &r = ci_path::DefaultResolver();
    std::string resolved = r.Resolve((root + "\\data\\MAPS\\scene.txt").c_str());
    Check(CanOpen(resolved), "native: resolved name opens", resolved);
    if (sensitive)
        CheckEqual(resolved, root + "/Data/Maps/Scene.TXT", "native: resolved spelling");
    // A file created after the directory was listed (the cache must not hide it).
    Check(WriteFile(root + "/Data/Maps/Later.bin", "y"), "second temporary file");
    resolved = r.Resolve((root + "/DATA/Maps/LATER.BIN").c_str());
    Check(CanOpen(resolved), "native: file created after a listing", resolved);
    // A new file in an existing directory gets that directory's spelling.
    resolved = r.Resolve((root + "/data/maps/New.sav").c_str());
    if (sensitive)
        CheckEqual(resolved, root + "/Data/Maps/New.sav", "native: name of a new file");

    std::remove((root + "/Data/Maps/Scene.TXT").c_str());
    std::remove((root + "/Data/Maps/Later.bin").c_str());
    rmdir((root + "/Data/Maps").c_str());
    rmdir((root + "/Data").c_str());
    rmdir(root.c_str());
}

#endif

} // namespace

int main()
{
    TestFake();
#if LS3D_POSIX
    TestNative();
#else
    // Windows: names are passed through as they are.
    CheckEqual(ci_path::Resolve("Maps\\Scene.4ds"), "Maps\\Scene.4ds", "Windows: unchanged");
#endif
    std::printf("ci_path: %d checks, %s\n", g_checks, g_failures ? "FAILED" : "passed");
    return g_failures ? 1 : 0;
}
