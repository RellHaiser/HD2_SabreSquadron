// The Win32 file functions rw_data uses, over POSIX file descriptors (see dta_posix.h). Empty in
// the Windows build.
#include "dta_posix.h"

#if LS3D_POSIX

#include "platform/ci_path.h"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if defined(_WIN32)
#include <io.h>   // _commit (MinGW, for LS3D_FORCE_POSIX checks)
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

namespace dta_posix {

namespace {

struct S_File {
    int fd;
};

thread_local DWORD t_lastError = NO_ERROR;

BOOL Fail()
{
    t_lastError = errno != 0 ? static_cast<DWORD>(errno) : static_cast<DWORD>(EIO);
    return FALSE;
}

int Descriptor(HANDLE file)
{
    if (file == nullptr || file == INVALID_HANDLE_VALUE)
        return -1;
    return static_cast<S_File *>(file)->fd;
}

// Seconds since 1970 as a FILETIME (100 ns units since 1601).
FILETIME ToFileTime(int64_t seconds, int64_t nanoseconds)
{
    const uint64_t ticks = static_cast<uint64_t>(seconds + 11644473600LL) * 10000000u +
                           static_cast<uint64_t>(nanoseconds / 100);
    FILETIME time;
    time.dwLowDateTime = static_cast<DWORD>(ticks);
    time.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
    return time;
}

bool IsDirectory(const std::string &path)
{
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

} // namespace

HANDLE CreateFileA(const char *name, DWORD access, DWORD, void *, DWORD disposition, DWORD, HANDLE)
{
    if (name == nullptr) {
        errno = EINVAL;
        Fail();
        return INVALID_HANDLE_VALUE;
    }
    const std::string path = ci_path::Resolve(name);
    int flags = O_BINARY | O_CLOEXEC;
    if ((access & GENERIC_READ) && (access & GENERIC_WRITE))
        flags |= O_RDWR;
    else if (access & GENERIC_WRITE)
        flags |= O_WRONLY;
    else
        flags |= O_RDONLY;
    if (disposition == CREATE_ALWAYS)
        flags |= O_CREAT | O_TRUNC;
    else if (disposition == OPEN_ALWAYS)
        flags |= O_CREAT;
    // CreateFileA does not open directories (without FILE_FLAG_BACKUP_SEMANTICS); open() does.
    if (IsDirectory(path)) {
        errno = EISDIR;
        Fail();
        return INVALID_HANDLE_VALUE;
    }
    const int fd = open(path.c_str(), flags, 0666);
    if (fd < 0) {
        Fail();
        return INVALID_HANDLE_VALUE;
    }
    return new S_File{fd};
}

BOOL ReadFile(HANDLE file, void *buffer, DWORD size, DWORD *read, void *)
{
    if (read)
        *read = 0;
    const int fd = Descriptor(file);
    if (fd < 0) {
        errno = EBADF;
        return Fail();
    }
    DWORD done = 0;
    while (done < size) {
        const auto n = ::read(fd, static_cast<char *>(buffer) + done, size - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return Fail();
        }
        if (n == 0)
            break;   // the end of the file: a short read, which is a success
        done += static_cast<DWORD>(n);
    }
    if (read)
        *read = done;
    return TRUE;
}

BOOL WriteFile(HANDLE file, const void *buffer, DWORD size, DWORD *written, void *)
{
    if (written)
        *written = 0;
    const int fd = Descriptor(file);
    if (fd < 0) {
        errno = EBADF;
        return Fail();
    }
    DWORD done = 0;
    while (done < size) {
        const auto n = ::write(fd, static_cast<const char *>(buffer) + done, size - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (written)
                *written = done;
            return Fail();
        }
        done += static_cast<DWORD>(n);
    }
    if (written)
        *written = done;
    return TRUE;
}

DWORD SetFilePointer(HANDLE file, LONG distance, LONG *high, DWORD method)
{
    const int fd = Descriptor(file);
    if (fd < 0 || high != nullptr || method > FILE_END) {
        errno = fd < 0 ? EBADF : EINVAL;
        Fail();
        return INVALID_SET_FILE_POINTER;
    }
    const int whence = method == FILE_BEGIN ? SEEK_SET : method == FILE_CURRENT ? SEEK_CUR : SEEK_END;
    const auto position = lseek(fd, static_cast<off_t>(distance), whence);
    if (position < 0) {
        Fail();
        return INVALID_SET_FILE_POINTER;
    }
    // (As Win32 without `high`: past 4 GB the position does not fit; the archives stay below.)
    if (static_cast<uint64_t>(position) >= INVALID_SET_FILE_POINTER) {
        errno = EOVERFLOW;
        Fail();
        return INVALID_SET_FILE_POINTER;
    }
    t_lastError = NO_ERROR;
    return static_cast<DWORD>(position);
}

BOOL CloseHandle(HANDLE file)
{
    const int fd = Descriptor(file);
    if (fd < 0) {
        errno = EBADF;
        return Fail();
    }
    delete static_cast<S_File *>(file);
    return close(fd) == 0 ? TRUE : Fail();
}

BOOL FlushFileBuffers(HANDLE file)
{
    const int fd = Descriptor(file);
    if (fd < 0) {
        errno = EBADF;
        return Fail();
    }
#if defined(_WIN32)
    return _commit(fd) == 0 ? TRUE : Fail();
#else
    return fsync(fd) == 0 ? TRUE : Fail();
#endif
}

BOOL GetFileTime(HANDLE file, FILETIME *creation, FILETIME *access, FILETIME *write)
{
    const int fd = Descriptor(file);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) {
        if (fd < 0)
            errno = EBADF;
        return Fail();
    }
#if defined(__APPLE__)
    const int64_t nanoseconds = st.st_mtimespec.tv_nsec;
#elif defined(_WIN32)
    const int64_t nanoseconds = 0;
#else
    const int64_t nanoseconds = st.st_mtim.tv_nsec;
#endif
    const FILETIME time = ToFileTime(static_cast<int64_t>(st.st_mtime), nanoseconds);
    for (FILETIME *out : {creation, access, write}) {
        if (out)
            *out = time;
    }
    return TRUE;
}

DWORD GetLastError()
{
    return t_lastError;
}

BOOL DeleteFileA(const char *name)
{
    const std::string path = ci_path::Resolve(name);
    if (IsDirectory(path)) {
        errno = EISDIR;
        return Fail();
    }
    return unlink(path.c_str()) == 0 ? TRUE : Fail();
}

BOOL MoveFileA(const char *from, const char *to)
{
    const std::string source = ci_path::Resolve(from);
    const std::string target = ci_path::Resolve(to);
    // MoveFileA fails when the target exists (in any case: Resolve found it); rename() replaces it.
    struct stat st;
    if (stat(target.c_str(), &st) == 0 && source != target) {
        errno = EEXIST;
        return Fail();
    }
    return std::rename(source.c_str(), target.c_str()) == 0 ? TRUE : Fail();
}

BOOL CopyFileA(const char *from, const char *to, BOOL failIfExists)
{
    const HANDLE source = CreateFileA(from, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (source == INVALID_HANDLE_VALUE)
        return FALSE;
    if (failIfExists && GetFileAttributesA(to) != INVALID_FILE_ATTRIBUTES) {
        CloseHandle(source);
        errno = EEXIST;
        return Fail();
    }
    const HANDLE target = CreateFileA(to, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                      nullptr);
    if (target == INVALID_HANDLE_VALUE) {
        CloseHandle(source);
        return FALSE;
    }
    BOOL ok = TRUE;
    char buffer[0x10000];
    for (;;) {
        DWORD read = 0;
        DWORD written = 0;
        if (!ReadFile(source, buffer, sizeof(buffer), &read, nullptr)) {
            ok = FALSE;
            break;
        }
        if (read == 0)
            break;
        if (!WriteFile(target, buffer, read, &written, nullptr) || written != read) {
            ok = FALSE;
            break;
        }
    }
    CloseHandle(source);
    CloseHandle(target);
    return ok;
}

DWORD GetFileAttributesA(const char *name)
{
    const std::string path = ci_path::Resolve(name);
    struct stat st;
    if (stat(path.c_str(), &st) != 0) {
        Fail();
        return INVALID_FILE_ATTRIBUTES;
    }
    if (S_ISDIR(st.st_mode))
        return FILE_ATTRIBUTE_DIRECTORY;
    return (st.st_mode & S_IWUSR) ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_READONLY;
}

BOOL SetFileAttributesA(const char *name, DWORD attributes)
{
    const std::string path = ci_path::Resolve(name);
    struct stat st;
    if (stat(path.c_str(), &st) != 0)
        return Fail();
    mode_t mode = st.st_mode & 07777;
    if (attributes & FILE_ATTRIBUTE_READONLY)
        mode &= static_cast<mode_t>(~0222);
    else
        mode |= S_IWUSR;
    return chmod(path.c_str(), mode) == 0 ? TRUE : Fail();
}

int MessageBoxA(HWND, const char *text, const char *caption, UINT)
{
    std::fprintf(stderr, "%s: %s\n", caption ? caption : "", text ? text : "");
    return 1;   // IDOK
}

} // namespace dta_posix

#endif  // LS3D_POSIX
