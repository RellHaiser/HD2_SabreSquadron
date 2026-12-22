// Case-insensitive file names on POSIX file systems.
//
// The game's data, scripts and saves name files the Windows way: '\' or '/' between the parts, in
// any case ("Maps\\Mission01\\scene.4DS" for maps/mission01/Scene.4ds). Linux and FreeBSD file
// systems are case-sensitive, and macOS ones can be. ci_path::Resolve turns such a name into the name
// the file system uses: '\' becomes '/', and each part that does not exist as written is looked up in
// its directory without regard to case (ASCII letters only, as rw_data's UpperCase). The first part
// that matches nothing ends the lookup: it and the rest are kept as written, so a file about to be
// created gets the existing directories' spelling and its own. When a directory holds several names
// that differ only in case, the one written exactly wins, else the smallest in byte order.
//
// Directory listings are cached with the directory's modification time, and used again only while
// that time has not changed and lies at least two seconds in the past (a time with a resolution of
// one second could otherwise miss a change made in the same second as the listing).
//
// On Windows (LS3D_POSIX 0) Resolve returns the name unchanged: the file system already does all this.
// The Resolver itself is portable and takes its file system as an interface, which the tests use.
//
// Shared copies, kept identical (_re/tools/check_shared.py): rw_data/src/platform/ci_path.h,
// src/common/ci_path.h and ls3df/src/platform/posix/ci_path.h. Header-only, so each library has its
// own cache.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// As platform/win_types.h has it: 1 off Windows, or on Windows with LS3D_FORCE_POSIX.
#ifndef LS3D_POSIX
#if defined(_WIN32) && !defined(LS3D_FORCE_POSIX)
#define LS3D_POSIX 0
#else
#define LS3D_POSIX 1
#endif
#endif

#if LS3D_POSIX
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace ci_path {

inline char FoldCase(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

inline std::string Folded(std::string text)
{
    for (char &c : text)
        c = FoldCase(c);
    return text;
}

// '\' replaced by '/'.
inline std::string ForwardSlashes(const char *path)
{
    std::string text = path ? path : "";
    for (char &c : text) {
        if (c == '\\')
            c = '/';
    }
    return text;
}

// What the resolver needs of a file system.
class FileSystem {
public:
    virtual ~FileSystem() = default;
    // A file or directory of exactly this name exists.
    virtual bool Exists(const std::string &path) = 0;
    // The names in a directory ("." and ".." may be among them); false when it cannot be listed.
    virtual bool List(const std::string &dir, std::vector<std::string> &names) = 0;
    // A value that changes whenever the directory's names change, and whether it can be trusted
    // yet (see the top of this file); false when the directory does not exist.
    virtual bool Stamp(const std::string &dir, uint64_t &stamp, bool &settled) = 0;
};

class Resolver {
public:
    explicit Resolver(FileSystem &fs) : m_fs(fs) {}
    Resolver(const Resolver &) = delete;
    Resolver &operator=(const Resolver &) = delete;

    std::string Resolve(const char *path)
    {
        std::string text = ForwardSlashes(path);
        if (text.empty())
            return text;
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_fs.Exists(text))
            return text;

        // Root, then the parts between the slashes (empty parts, from "//", dropped).
        std::string result = text[0] == '/' ? "/" : "";
        size_t start = result.size();
        while (start < text.size()) {
            size_t end = text.find('/', start);
            if (end == std::string::npos)
                end = text.size();
            const std::string part = text.substr(start, end - start);
            start = end + 1;
            if (part.empty())
                continue;
            std::string name = part;
            if (part != "." && part != ".." && !Find(result, part, name)) {
                // Nothing of that name in any case: the rest as written.
                Append(result, text.substr(end - part.size()));
                return result;
            }
            Append(result, name);
        }
        if (text.back() == '/' && result.back() != '/')
            result += '/';
        return result;
    }

    // Empties the cache.
    void Forget()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_dirs.clear();
    }

    // How many directories were listed so far (for the tests).
    unsigned Listings() const { return m_listings; }

private:
    struct S_Dir {
        uint64_t stamp = 0;
        std::unordered_map<std::string, std::vector<std::string>> names;   // folded name -> names
    };

    static void Append(std::string &path, const std::string &part)
    {
        if (!path.empty() && path.back() != '/')
            path += '/';
        path += part;
    }

    // The name in directory `dir` ("" = the current one) that `part` stands for.
    bool Find(const std::string &dir, const std::string &part, std::string &name)
    {
        const std::string listed = dir.empty() ? "." : dir;
        uint64_t stamp = 0;
        bool settled = false;
        if (!m_fs.Stamp(listed, stamp, settled))
            return false;
        auto it = m_dirs.find(listed);
        if (it == m_dirs.end() || it->second.stamp != stamp || !settled) {
            std::vector<std::string> names;
            if (!m_fs.List(listed, names)) {
                m_dirs.erase(listed);
                return false;
            }
            ++m_listings;
            S_Dir entry;
            entry.stamp = stamp;
            for (const std::string &n : names) {
                if (n != "." && n != "..")
                    entry.names[Folded(n)].push_back(n);
            }
            it = m_dirs.insert_or_assign(listed, std::move(entry)).first;
        }
        const auto match = it->second.names.find(Folded(part));
        if (match == it->second.names.end())
            return false;
        const std::vector<std::string> &candidates = match->second;
        name = candidates[0];
        for (const std::string &n : candidates) {
            if (n == part) {
                name = n;
                break;
            }
            if (n < name)
                name = n;
        }
        return true;
    }

    FileSystem &m_fs;
    std::mutex m_mutex;
    std::unordered_map<std::string, S_Dir> m_dirs;   // by the directory's resolved name
    unsigned m_listings = 0;
};

#if LS3D_POSIX

// The real file system: stat and readdir.
class NativeFileSystem final : public FileSystem {
public:
    bool Exists(const std::string &path) override
    {
        struct stat st;
        return stat(path.c_str(), &st) == 0;
    }

    bool List(const std::string &dir, std::vector<std::string> &names) override
    {
        DIR *d = opendir(dir.c_str());
        if (!d)
            return false;
        while (const dirent *e = readdir(d))
            names.emplace_back(e->d_name);
        closedir(d);
        return true;
    }

    bool Stamp(const std::string &dir, uint64_t &stamp, bool &settled) override
    {
        struct stat st;
        if (stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
            return false;
        const int64_t seconds = static_cast<int64_t>(st.st_mtime);
#if defined(__APPLE__)
        const int64_t nanoseconds = st.st_mtimespec.tv_nsec;
#elif defined(_WIN32)
        const int64_t nanoseconds = 0;   // (MinGW, for LS3D_FORCE_POSIX checks)
#else
        const int64_t nanoseconds = st.st_mtim.tv_nsec;
#endif
        // (The inode too: a directory replaced by another one within the same nanosecond.)
        stamp = (static_cast<uint64_t>(seconds) * 1000000000u + static_cast<uint64_t>(nanoseconds)) ^
                (static_cast<uint64_t>(st.st_ino) << 1);
        settled = static_cast<int64_t>(std::time(nullptr)) - seconds >= 2;
        return true;
    }
};

inline Resolver &DefaultResolver()
{
    static NativeFileSystem fs;
    static Resolver resolver(fs);
    return resolver;
}

// The file system's name for `path` (see the top of this file).
inline std::string Resolve(const char *path)
{
    return DefaultResolver().Resolve(path);
}

#else

inline std::string Resolve(const char *path)
{
    return path ? path : "";
}

#endif

} // namespace ci_path
