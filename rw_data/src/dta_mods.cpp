// (port only) Mod archives: every .dta archive of the Mods folder is mounted ahead of the host's
// archives, so a file in a mod replaces the game's copy. Nothing in the host has to change: the
// host's first dtaCreate mounts the mods, and they are released again with the host's last archive.
// (The same feature as the Rust port's src/mods.rs, with the same load_order.txt and mods.log.)
//
// The Mods folder is the one next to the executable, or the folder named by the RW_DATA_MODS_DIR
// environment variable. The game, its dedicated server and rw_data.dll all sit in one folder.
//
// Mod archives are not encrypted: they are packed with a blank key
// (dta_pack.py MyMod Mods/MyMod.dta --key blank). One packed with a key is rejected: its ISD1 header
// and table fail their checksums with the blank key. (ISD0 archives have no checksums, so a wrong
// key goes unnoticed there unless the table falls outside the file; dta_pack.py writes ISD1.)
//
// The first archive mounted is searched first, so it wins when two mods hold the same file. The
// order is alphabetical (ignoring case) unless Mods/load_order.txt says otherwise:
//
//   # Comments start with '#'; blank lines are skipped.
//   prefer_archives = yes      every archive is searched before loose files on disk
//   HighestPriority.dta        archives in search order, the first one wins
//   Second                     (".dta" may be left out; names ignore case)
//   +Textures.dta              searched before loose files on disk (the other archives after)
//   -Disabled.dta              not mounted at all
//
// Archives in the folder that the file does not name are mounted after the named ones, in
// alphabetical order. prefer_archives is the global switch of C_DtaArchive::SetPreferArchives: it
// applies to every archive, the game's own included, and is set back when the mods are released.
// Without it a loose file on disk overrides any archive except the ones marked '+'.
//
// What was mounted, and any problem, is written to Mods/mods.log (rewritten by the first mount of a
// process, appended to by later ones). Errors of the mod archives while they are mounted go to the
// log, not to the host's error callback.
#include "dta_archive.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#if LS3D_POSIX
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__FreeBSD__)
#include <sys/sysctl.h>
#include <sys/types.h>
#endif
#endif

namespace {

const char *const MODS_DIR_VARIABLE = "RW_DATA_MODS_DIR";
const char *const LOAD_ORDER = "load_order.txt";
const char *const LOG_NAME = "mods.log";
#if LS3D_POSIX
const char SEPARATOR = '/';
#else
const char SEPARATOR = '\\';
#endif

std::string Join(const std::string &dir, const std::string &name)
{
    if (!dir.empty() && (dir.back() == '/' || dir.back() == '\\'))
        return dir + name;
    return dir + SEPARATOR + name;
}

// The folder of the executable, or "" when it cannot be found.
std::string ExecutableDir()
{
    std::string path;
#if !LS3D_POSIX
    char buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return std::string();
    path.assign(buffer, length);
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size + 1);
    if (_NSGetExecutablePath(buffer.data(), &size) != 0)
        return std::string();
    path = buffer.data();
#elif defined(_WIN32)   // (MinGW with LS3D_FORCE_POSIX: no <windows.h> here)
    if (_pgmptr == nullptr)
        return std::string();
    path = _pgmptr;
#elif defined(__FreeBSD__)
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
    char buffer[4096];
    size_t size = sizeof(buffer);
    if (sysctl(mib, 4, buffer, &size, nullptr, 0) != 0)
        return std::string();
    path = buffer;
#else
    char buffer[4096];
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length <= 0)
        return std::string();
    path.assign(buffer, static_cast<size_t>(length));
#endif
    const size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

// RW_DATA_MODS_DIR, or Mods next to the executable; "" when neither can be found.
std::string ModsDir()
{
#if !LS3D_POSIX
    // The process's environment, not the C runtime's copy (the DLL links its own runtime, whose copy
    // is taken when it loads).
    char variable[MAX_PATH];
    const DWORD length = GetEnvironmentVariableA(MODS_DIR_VARIABLE, variable, MAX_PATH);
    if (length > 0 && length < MAX_PATH)
        return variable;
#else
    const char *variable = std::getenv(MODS_DIR_VARIABLE);
    if (variable != nullptr && *variable != '\0')
        return variable;
#endif
    const std::string exe = ExecutableDir();
    return exe.empty() ? std::string() : Join(exe, "Mods");
}

// Mods/mods.log; writing failures are ignored.
class C_ModsLog {
public:
    explicit C_ModsLog(const std::string &dir)
    {
        m_file = std::fopen(Join(dir, LOG_NAME).c_str(), g_mods.logStarted ? "a" : "w");
        g_mods.logStarted = true;
    }
    ~C_ModsLog()
    {
        if (m_file != nullptr)
            std::fclose(m_file);
    }
    C_ModsLog(const C_ModsLog &) = delete;
    C_ModsLog &operator=(const C_ModsLog &) = delete;

    void Line(const std::string &text)
    {
        if (m_file != nullptr)
            std::fprintf(m_file, "%s\n", text.c_str());
    }

private:
    std::FILE *m_file = nullptr;
};

bool SameName(const std::string &a, const std::string &b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    }
    return true;
}

bool ContainsName(const std::vector<std::string> &names, const std::string &name)
{
    return std::any_of(names.begin(), names.end(), [&](const std::string &n) { return SameName(n, name); });
}

bool HasDtaExtension(const std::string &name)
{
    return name.size() >= 4 && SameName(name.substr(name.size() - 4), ".dta");
}

// "Name" -> "Name.dta"; a name that already ends with ".dta" is kept.
std::string WithDtaExtension(const std::string &name)
{
    return HasDtaExtension(name) ? name : name + ".dta";
}

std::string Trim(const std::string &text)
{
    const char *const space = " \t\r\n\v\f";
    const size_t first = text.find_first_not_of(space);
    if (first == std::string::npos)
        return std::string();
    return text.substr(first, text.find_last_not_of(space) - first + 1);
}

std::string Lower(std::string text)
{
    for (char &c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

struct S_LoadOrder {
    std::vector<std::pair<std::string, bool>> order;   // named archives in search order, and '+'
    std::vector<std::string> disabled;                 // archives named with a leading '-'
    int preferArchives = -1;                           // -1 not set, 0 no, 1 yes
};

// Parses Mods/load_order.txt (see the comment at the top).
S_LoadOrder ParseLoadOrder(const std::string &text, C_ModsLog &log)
{
    S_LoadOrder config;
    size_t start = 0;
    for (int number = 1; start <= text.size(); ++number) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        line = Trim(line.substr(0, line.find('#')));
        if (line.empty())
            continue;

        // Settings: "name = value". Only known setting names are taken as settings, so an archive
        // whose name holds '=' still works.
        const size_t equals = line.find('=');
        if (equals != std::string::npos && SameName(Trim(line.substr(0, equals)), "prefer_archives")) {
            const std::string value = Trim(line.substr(equals + 1));
            const std::string lower = Lower(value);
            if (lower == "yes" || lower == "true" || lower == "on" || lower == "1") {
                config.preferArchives = 1;
            } else if (lower == "no" || lower == "false" || lower == "off" || lower == "0") {
                config.preferArchives = 0;
            } else {
                log.Line(std::string("ERROR: ") + LOAD_ORDER + " line " + std::to_string(number) +
                         ": prefer_archives must be yes or no, not '" + value + "'");
            }
            continue;
        }

        if (line[0] == '-') {
            const std::string name = Trim(line.substr(1));
            if (!name.empty() && !ContainsName(config.disabled, WithDtaExtension(name)))
                config.disabled.push_back(WithDtaExtension(name));
            continue;
        }
        const bool prefer = line[0] == '+';
        const std::string bare = prefer ? Trim(line.substr(1)) : line;
        if (bare.empty())
            continue;
        const std::string name = WithDtaExtension(bare);
        auto entry = std::find_if(config.order.begin(), config.order.end(),
                                  [&](const std::pair<std::string, bool> &e) { return SameName(e.first, name); });
        if (entry != config.order.end())
            entry->second = entry->second || prefer;
        else
            config.order.emplace_back(name, prefer);
    }
    return config;
}

// The whole file, read from disk (not through the archives); false when it cannot be read.
bool ReadWholeFile(const std::string &path, std::string &text)
{
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return false;
    char buffer[4096];
    size_t n;
    while ((n = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, n);
    std::fclose(file);
    return true;
}

// The names of the .dta files in the folder, alphabetical ignoring case.
std::vector<std::string> FindArchives(const std::string &dir)
{
    std::vector<std::string> names;
#if LS3D_POSIX
    DIR *d = opendir(dir.c_str());
    if (d == nullptr)
        return names;
    while (const dirent *entry = readdir(d)) {
        const std::string name = entry->d_name;
        struct stat info;
        if (name.size() > 4 && HasDtaExtension(name) && stat(Join(dir, name).c_str(), &info) == 0 &&
            !S_ISDIR(info.st_mode)) {
            names.push_back(name);
        }
    }
    closedir(d);
#else
    WIN32_FIND_DATAA found;
    const HANDLE find = FindFirstFileA(Join(dir, "*").c_str(), &found);
    if (find == INVALID_HANDLE_VALUE)
        return names;
    do {
        const std::string name = found.cFileName;
        if (name.size() > 4 && HasDtaExtension(name) && (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            names.push_back(name);
    } while (FindNextFileA(find, &found));
    FindClose(find);
#endif
    std::sort(names.begin(), names.end(),
              [](const std::string &a, const std::string &b) { return Lower(a) < Lower(b); });
    return names;
}

std::string ErrorNames(const std::vector<int> &errors)
{
    std::string text;
    for (int error : errors) {
        if (!text.empty())
            text += ", ";
        switch (error) {
        case DTA_ERROR_OPEN: text += "open"; break;
        case DTA_ERROR_SIZE: text += "size"; break;
        case DTA_ERROR_CHECKSUM: text += "checksum"; break;
        case DTA_ERROR_FORMAT: text += "format"; break;
        case DTA_ERROR_MEMORY: text += "memory"; break;
        case DTA_ERROR_READ: text += "read"; break;
        default: text += "?"; break;
        }
    }
    return text;
}

// While mounting, the errors of the mod archives are collected here instead of going to the host's
// callback (the lock is held throughout, so the callback cannot be changed meanwhile).
std::vector<int> *s_capturedErrors = nullptr;

void RW_DATA_CDECL CaptureError(C_DtaArchive *, const char *, int error)
{
    if (s_capturedErrors != nullptr)
        s_capturedErrors->push_back(error);
}

enum E_ModCheck { MOD_OK, MOD_NOT_ARCHIVE, MOD_KEYED };

// Reads the archive's header with the blank key before it is mounted: the table loader trusts the
// table's offset and size, which a keyed archive decrypts to garbage.
E_ModCheck CheckModArchive(const std::string &path, std::vector<int> &errors)
{
    const HANDLE file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        errors.push_back(DTA_ERROR_OPEN);
        return MOD_NOT_ARCHIVE;
    }
    E_ModCheck result = MOD_OK;
    const DWORD fileSize = SetFilePointer(file, 0, nullptr, FILE_END);
    SetFilePointer(file, 0, nullptr, FILE_BEGIN);
    uint8_t header[0x18] = {};
    DWORD read = 0;
    uint32_t magic = 0;
    if (!ReadFile(file, header, sizeof(header), &read, nullptr) || read < 4) {
        errors.push_back(DTA_ERROR_SIZE);
        result = MOD_NOT_ARCHIVE;
    } else {
        std::memcpy(&magic, header, 4);
        if (magic != DTA_MAGIC_ISD0 && magic != DTA_MAGIC_ISD1) {
            errors.push_back(DTA_ERROR_FORMAT);
            result = MOD_NOT_ARCHIVE;
        } else if (read < (magic == DTA_MAGIC_ISD1 ? 0x18u : 0x14u)) {
            errors.push_back(DTA_ERROR_SIZE);
            result = MOD_NOT_ARCHIVE;
        } else {
            uint32_t fields[5];   // with the blank key the fields are stored as they are
            std::memcpy(fields, header + 4, sizeof(fields));
            const uint64_t tableEnd = static_cast<uint64_t>(fields[1]) + fields[2];
            if (magic == DTA_MAGIC_ISD1) {
                const uint32_t headerChecksum = fields[4];
                std::memset(header + 0x14, 0, 4);
                if (headerChecksum != Checksum16(header, sizeof(header), CHECKSUM_SEED))
                    errors.push_back(DTA_ERROR_CHECKSUM);
                if (tableEnd != fileSize)
                    errors.push_back(DTA_ERROR_SIZE);
            } else if (tableEnd > fileSize) {
                errors.push_back(DTA_ERROR_SIZE);
            }
            if (!errors.empty())
                result = MOD_KEYED;
        }
    }
    CloseHandle(file);
    return result;
}

} // namespace

void ModsMount()
{
    g_mods.mounted = true;
    const std::string dir = ModsDir();
    if (dir.empty())
        return;
    const DWORD attributes = GetFileAttributesA(dir.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        return;
    C_ModsLog log(dir);
    log.Line("Mods folder: " + dir);

    S_LoadOrder config;
    std::string text;
    if (ReadWholeFile(Join(dir, LOAD_ORDER), text))
        config = ParseLoadOrder(text, log);
    const std::vector<std::string> found = FindArchives(dir);

    // Named archives first, in the file's order, then the rest alphabetically.
    std::vector<std::pair<std::string, bool>> order;
    for (const auto &named : config.order) {
        if (ContainsName(config.disabled, named.first))
            continue;
        auto file = std::find_if(found.begin(), found.end(), [&](const std::string &f) { return SameName(f, named.first); });
        if (file != found.end())
            order.emplace_back(*file, named.second);
        else
            log.Line("ERROR: '" + named.first + "' is in " + LOAD_ORDER + " but not in the Mods folder");
    }
    for (const std::string &file : found) {
        const bool listed = std::any_of(order.begin(), order.end(),
                                        [&](const std::pair<std::string, bool> &o) { return SameName(o.first, file); });
        if (!listed && !ContainsName(config.disabled, file))
            order.emplace_back(file, false);
    }

    const dtaErrorCallback hostCallback = g_errorCallback;
    for (const auto &entry : order) {
        const std::string path = Join(dir, entry.first);
        std::vector<int> errors;
        const E_ModCheck check = CheckModArchive(path, errors);
        if (check != MOD_OK) {
            log.Line("ERROR: '" + path + "' " +
                     (check == MOD_NOT_ARCHIVE ? "is not a .dta archive"
                                               : "could not be read: it must be packed with a blank key") +
                     " (" + ErrorNames(errors) + ")");
            continue;
        }

        // The errors of the mod archives go to the log, not to the host's callback.
        s_capturedErrors = &errors;
        g_errorCallback = CaptureError;
        bool ok = false;
        C_DtaRead *archive = new (std::nothrow) C_DtaRead(path.c_str(), ok);
        bool loaded = false;
        if (archive != nullptr && ok)
            loaded = archive->SetKey(0, 0);
        g_errorCallback = hostCallback;
        s_capturedErrors = nullptr;

        if (archive == nullptr || !ok) {
            if (archive == nullptr)
                errors.push_back(DTA_ERROR_MEMORY);
            log.Line("ERROR: '" + path + "' is not a .dta archive (" + ErrorNames(errors) + ")");
            if (archive != nullptr)
                archive->Release();   // (it leaks, as a failed dtaCreate does)
            continue;
        }
        if (!loaded || !errors.empty()) {
            log.Line("ERROR: '" + path + "' could not be read: it must be packed with a blank key (" +
                     ErrorNames(errors) + ")");
            archive->Release();   // the one reference of the constructor: unmounts it
            continue;
        }
        if (entry.second) {
            for (S_DtaSearchSlot &slot : g_searchOrder) {
                if (slot.archive == archive)
                    slot.prefer = true;
            }
        }
        g_mods.archives.push_back(archive);
        ++g_leaks.modArchives;
        log.Line("Mod archive " + std::to_string(g_mods.archives.size()) + ": " + path +
                 (entry.second ? " (searched before loose files)" : ""));
    }

    for (const std::string &file : found) {
        if (ContainsName(config.disabled, file))
            log.Line("Mod archive disabled: " + Join(dir, file));
    }

    if (config.preferArchives >= 0) {
        g_mods.savedPreferArchives = g_preferArchives ? 1 : 0;
        g_preferArchives = config.preferArchives != 0;
        log.Line(std::string("prefer_archives = ") + (config.preferArchives ? "yes" : "no"));
    }
}

void ModsUnmount()
{
    g_mods.mounted = false;
    if (g_mods.savedPreferArchives >= 0) {
        g_preferArchives = g_mods.savedPreferArchives != 0;
        g_mods.savedPreferArchives = -1;
    }
    std::vector<C_DtaRead *> archives;
    archives.swap(g_mods.archives);
    for (C_DtaRead *archive : archives) {
        --g_leaks.modArchives;
        archive->Release();   // the library's one reference
    }
}
