// File and directory wrappers, the date text (see os_files.h).
#include "common/os_files.h"

#include <cstdio>
#include <ctime>
#include <cstring>
#if !LS3D_POSIX
#include <direct.h>
#include <windows.h>
#else
#include <cerrno>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if defined(_WIN32)
#include <direct.h>   // (MinGW, for LS3D_FORCE_POSIX checks: its mkdir takes no mode)
#endif
#endif

#include "common/c_str.h"
#if LS3D_POSIX
#include "common/ci_path.h"
#endif

namespace {

const char *const MONTHS[12] = {"01", "02", "03", "04", "05", "06",
                                "07", "08", "09", "10", "11", "12"};   // 0x008440d0

C_str g_dateText;                                   // 0x008cb444 (freed by 0x006edee0)
tm g_dateTime;                                      // 0x008cb44c

// The hour and the minute are the same.
bool SameMinute(const tm &a, const tm &b)           // 0x006edd10
{
    return a.tm_hour == b.tm_hour && a.tm_min == b.tm_min;
}

} // namespace

bool FileExists(const char *path)                   // 0x006edc30
{
#if !LS3D_POSIX
    FILE *file = std::fopen(path, "r");
#else
    FILE *file = std::fopen(ci_path::Resolve(path).c_str(), "r");
#endif
    if (!file)
        return false;
    std::fclose(file);
    return true;
}

int MakeDirectory(const char *path)                 // 0x006edc60
{
#if !LS3D_POSIX
    return _mkdir(path);
#elif defined(_WIN32)
    return _mkdir(ci_path::Resolve(path).c_str());
#else
    return mkdir(ci_path::Resolve(path).c_str(), 0777) == 0 ? 0 : -1;
#endif
}

int ChangeDirectory(const char *path)               // 0x006edc70
{
#if !LS3D_POSIX
    return _chdir(path);
#else
    return chdir(ci_path::Resolve(path).c_str()) == 0 ? 0 : -1;
#endif
}

char *GetCurrentDir(char *buffer, int size)         // 0x006edc80
{
#if !LS3D_POSIX
    return _getcwd(buffer, size);
#elif defined(_WIN32)
    return getcwd(buffer, size);   // (MinGW's takes an int)
#else
    return getcwd(buffer, static_cast<size_t>(size));
#endif
}

bool RemoveDir(const char *path)                    // 0x006edca0
{
#if !LS3D_POSIX
    return RemoveDirectoryA(path) != FALSE;
#else
    return rmdir(ci_path::Resolve(path).c_str()) == 0;
#endif
}

bool DeleteFileAt(const char *path)                 // 0x006edcb0
{
#if !LS3D_POSIX
    return DeleteFileA(path) != FALSE;
#else
    const std::string name = ci_path::Resolve(path);
    struct stat st;
    if (stat(name.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
        return false;   // (DeleteFileA does not remove directories)
    return unlink(name.c_str()) == 0;
#endif
}

bool SetAttributes(const char *path, uint32_t attributes)   // 0x006edcc0
{
#if !LS3D_POSIX
    return SetFileAttributesA(path, attributes) != FALSE;
#else
    // Only the read-only attribute means something here: it takes the write permissions away.
    const std::string name = ci_path::Resolve(path);
    struct stat st;
    if (stat(name.c_str(), &st) != 0)
        return false;
    mode_t mode = st.st_mode & 07777;
    if (attributes & FILE_ATTRIBUTE_READONLY)
        mode &= static_cast<mode_t>(~0222);
    else
        mode |= S_IWUSR;
    return chmod(name.c_str(), mode) == 0;
#endif
}

bool RenameFile(const char *from, const char *to)   // 0x006edc90
{
#if !LS3D_POSIX
    return MoveFileA(from, to) != FALSE;
#else
    // MoveFileA does not replace an existing file (Resolve finds it in any case); rename() would.
    const std::string source = ci_path::Resolve(from);
    const std::string target = ci_path::Resolve(to);
    struct stat st;
    if (stat(target.c_str(), &st) == 0 && source != target) {
        errno = EEXIST;   // GetLastError's ERROR_ALREADY_EXISTS, which the profile's rename tests
        return false;
    }
    return std::rename(source.c_str(), target.c_str()) == 0;
#endif
}

#if !LS3D_POSIX

intptr_t FileFindFirst(const char *pattern, _finddata_t *data)   // 0x006edcd0
{
    return _findfirst(pattern, data);
}

int FileFindNext(intptr_t handle, _finddata_t *data)   // 0x006edce0
{
    return _findnext(handle, data);
}

void FileFindClose(intptr_t handle)                 // 0x006edcf0
{
    _findclose(handle);
}

#else

namespace {

// A search: the directory being read and the pattern of the names.
struct S_FileFind {
    DIR *dir;
    std::string folder;    // with a trailing '/', or empty for the current directory
    std::string pattern;
};

// `name` matches the wildcard pattern ('*': any run, '?': any one character), ASCII case ignored.
bool MatchWildcard(const char *pattern, const char *name)
{
    const char *star = nullptr;
    const char *resume = nullptr;
    while (*name) {
        if (*pattern == '*') {
            star = pattern++;
            resume = name;
        } else if (*pattern == '?' || (*pattern && ci_path::FoldCase(*pattern) == ci_path::FoldCase(*name))) {
            ++pattern;
            ++name;
        } else if (star) {
            pattern = star + 1;
            name = ++resume;
        } else {
            return false;
        }
    }
    while (*pattern == '*')
        ++pattern;
    // As on Windows, a pattern ending in ".*" also matches names without a dot ("*.*" matches all).
    return *pattern == '\0' || std::strcmp(pattern, ".*") == 0;
}

// The next entry of the search that matches, into `data`.
bool FindNextMatch(S_FileFind &find, _finddata_t *data)
{
    while (const dirent *entry = readdir(find.dir)) {
        if (!MatchWildcard(find.pattern.c_str(), entry->d_name))
            continue;
        const std::string path = find.folder + entry->d_name;
        struct stat st;
        if (stat(path.c_str(), &st) != 0)
            continue;   // (gone since it was listed, or a dangling link)
        std::memset(data, 0, sizeof(*data));
        if (S_ISDIR(st.st_mode))
            data->attrib = _A_SUBDIR;
        if (!(st.st_mode & S_IWUSR))
            data->attrib |= _A_RDONLY;
        if (entry->d_name[0] == '.' && std::strcmp(entry->d_name, ".") != 0 && std::strcmp(entry->d_name, "..") != 0)
            data->attrib |= _A_HIDDEN;
        data->time_create = static_cast<decltype(data->time_create)>(st.st_ctime);
        data->time_access = static_cast<decltype(data->time_access)>(st.st_atime);
        data->time_write = static_cast<decltype(data->time_write)>(st.st_mtime);
        data->size = S_ISDIR(st.st_mode) ? 0 : static_cast<decltype(data->size)>(st.st_size);
        std::strncpy(data->name, entry->d_name, sizeof(data->name) - 1);
        return true;
    }
    return false;
}

} // namespace

intptr_t FileFindFirst(const char *pattern, _finddata_t *data)   // 0x006edcd0
{
    // The directory part resolved; the last part is the pattern.
    const std::string text = ci_path::ForwardSlashes(pattern);
    const size_t slash = text.rfind('/');
    S_FileFind find;
    find.pattern = slash == std::string::npos ? text : text.substr(slash + 1);
    if (slash != std::string::npos)
        find.folder = ci_path::Resolve(text.substr(0, slash + 1).c_str());
    if (!find.folder.empty() && find.folder.back() != '/')
        find.folder += '/';
    find.dir = opendir(find.folder.empty() ? "." : find.folder.c_str());
    if (!find.dir) {
        errno = ENOENT;
        return -1;
    }
    if (!FindNextMatch(find, data)) {
        closedir(find.dir);
        errno = ENOENT;
        return -1;
    }
    return reinterpret_cast<intptr_t>(new S_FileFind(std::move(find)));
}

int FileFindNext(intptr_t handle, _finddata_t *data)   // 0x006edce0
{
    if (handle == -1 || handle == 0)
        return -1;
    return FindNextMatch(*reinterpret_cast<S_FileFind *>(handle), data) ? 0 : -1;
}

void FileFindClose(intptr_t handle)                 // 0x006edcf0
{
    if (handle == -1 || handle == 0)
        return;
    S_FileFind *find = reinterpret_cast<S_FileFind *>(handle);
    closedir(find->dir);
    delete find;
}

#endif

bool GetDateString(const char **text, bool forFileName)   // 0x006edd30
{
    bool made = true;
    const time_t now = std::time(nullptr);
    const tm local = *std::localtime(&now);
    if (!SameMinute(g_dateTime, local)) {
        g_dateTime = local;
        if (!forFileName)
            g_dateText = C_fstr("%d. %s. %d  %02d:%02d", local.tm_mday, MONTHS[local.tm_mon],
                                local.tm_year + 1900, local.tm_hour, local.tm_min);
        else
            g_dateText = C_fstr("%d_%s_%d--%d_%d_%d", local.tm_mday, MONTHS[local.tm_mon],
                                local.tm_year + 1900, local.tm_hour, local.tm_min, local.tm_sec);
    } else {
        made = false;
    }
    *text = g_dateText.c_str();
    return made;
}

// ---- a directory's contents deleted (part 9i-v) ------------------------------------------------------------

bool DeleteDirectoryTree(const char *path)          // 0x006e9170
{
    constexpr int PATH_SIZE = 0x200;
    char saved[PATH_SIZE];
    GetCurrentDir(saved, PATH_SIZE);
    // Fix: a directory not entered: nothing deleted (the original went on in the current directory).
    if (ChangeDirectory(path) != 0)
        return false;
    _finddata_t found;
    const intptr_t handle = FileFindFirst("*", &found);
    if (handle == -1) {
        ChangeDirectory(saved);
        return false;
    }
    bool ok = true;
    do {
        if (std::strcmp(found.name, ".") == 0 || std::strcmp(found.name, "..") == 0)
            continue;
        if (found.attrib & _A_SUBDIR) {
            // (A subdirectory not emptied is left and the rest goes on; one not removed ends it.)
            ok = DeleteDirectoryTree(found.name);
            if (!ok)
                continue;
            if (!RemoveDir(found.name)) {
                SetAttributes(found.name, FILE_ATTRIBUTE_NORMAL);
                if (!RemoveDir(found.name)) {
                    ok = false;
                    break;
                }
            }
        } else if (!DeleteFileAt(found.name)) {
            SetAttributes(found.name, FILE_ATTRIBUTE_NORMAL);
            DeleteFileAt(found.name);
        }
    } while (FileFindNext(handle, &found) != -1);
    FileFindClose(handle);
    ChangeDirectory(saved);
    return ok;
}
