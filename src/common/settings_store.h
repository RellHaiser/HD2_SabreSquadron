// The game's settings store: the values the original keeps in the registry (the CD key, the language, LS3D_setup,
// GameSpy's unique id), in an INI file of the user data directory (common/user_data.h), settings.ini.
//
// One section per registry key, named as the key's full path, and one line per value, the way .reg files write them:
//
//   [HKEY_LOCAL_MACHINE\Software\Illusion Softworks\Hidden & Dangerous 2]
//   key=ABCD-EFGH-...            a string (REG_SZ) that fits on a line
//   LS3D_setup=hex:0c,00,00,...  bytes (REG_BINARY)
//   Other=hex(4):01,00,00,00     any other type (here REG_DWORD), as its bytes; a string with a line break too
//   @=...                        the key's default (unnamed) value
//
// Sections and values are found without regard to case, as Windows does. A value set rewrites the file, changing only the
// lines it must (Merge): comments, blank lines, the order and the spelling of the rest stay as the player wrote them. The
// new text goes to a file beside it that then replaces it, so a crash or a full disk never leaves half a file.
//
// On Windows the registry stays the source the installer and setup.exe write to. The store's first run (no
// settings.ini yet) imports the game's keys from it, in its 32-bit view (where the 32-bit installer writes, also for a
// 64-bit build): HKLM\Software\Illusion Softworks\Hidden & Dangerous 2 and HKCU\Software\GameSpy\GameSpy 3D\Registration.
// Later, a key or value the file does not have is looked for in the registry too and kept when found (setup.exe, run by
// the game when LS3D_setup is missing, writes it after the first run). Values in the file win: the store never writes
// to the registry.
//
// Portable builds only (LS3D_PORTABLE); common/registry.h gives the game's registry calls over it. Included by
// common/win_shim.h: include that instead.
#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "common/user_data.h"

namespace settings {

// The registry's value types the store names.
constexpr uint32_t TYPE_TEXT = 1;          // REG_SZ
constexpr uint32_t TYPE_EXPAND_TEXT = 2;   // REG_EXPAND_SZ
constexpr uint32_t TYPE_BINARY = 3;        // REG_BINARY

inline bool IsText(uint32_t type)
{
    return type == TYPE_TEXT || type == TYPE_EXPAND_TEXT;
}

struct S_Value {
    std::string name;
    uint32_t type = TYPE_TEXT;
    std::string data;   // the bytes (a string's without its terminator)
};
struct S_Section {
    std::string name;   // the key's full path
    std::vector<S_Value> values;
};

inline bool SameName(const std::string &a, const std::string &b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

// ---------------------------------------------------------------- the file's text

inline std::string HexBytes(const char *p)
{
    std::string bytes;
    while (*p) {
        unsigned byte;
        int used;
        if (std::sscanf(p, "%2x%n", &byte, &used) != 1)
            break;
        bytes += static_cast<char>(byte);
        p += used;
        while (*p == ',' || *p == ' ' || *p == '\\')
            ++p;
    }
    return bytes;
}

// The file's lines, without their line ends (CR LF or LF).
inline std::vector<std::string> Lines(const std::string &text)
{
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

// A line that is neither blank nor a comment.
inline bool IsBlankOrComment(const std::string &line)
{
    return line.empty() || line[0] == ';' || line[0] == '#';
}

// A section line's name; false for any other line.
inline bool SectionName(const std::string &line, std::string &name)
{
    const size_t close = line.rfind(']');
    if (line.empty() || line[0] != '[' || close == std::string::npos)
        return false;
    name = line.substr(1, close - 1);
    return true;
}

// `text` without the blanks (spaces, tabs) at its ends.
inline std::string Trimmed(const std::string &text)
{
    const size_t first = text.find_first_not_of(" \t");
    return first == std::string::npos ? std::string() : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

// A value line's name and value, both without the blanks at their ends as Windows' profile functions read them ("Key = 5"
// is Key, 5); false for a blank line, a comment, a section line or a line without '='.
inline bool ParseValue(const std::string &line, S_Value &value)
{
    if (IsBlankOrComment(line) || line[0] == '[')
        return false;
    const size_t equals = line.find('=');
    if (equals == std::string::npos)
        return false;
    value = S_Value();
    value.name = Trimmed(line.substr(0, equals));
    if (value.name == "@")
        value.name.clear();
    const std::string data = Trimmed(line.substr(equals + 1));
    if (data.compare(0, 4, "hex:") == 0) {
        value.type = TYPE_BINARY;
        value.data = HexBytes(data.c_str() + 4);
    } else if (data.compare(0, 4, "hex(") == 0 && data.find("):") != std::string::npos) {
        value.type = static_cast<uint32_t>(std::strtoul(data.c_str() + 4, nullptr, 16));
        value.data = HexBytes(data.c_str() + data.find("):") + 2);
    } else {
        value.data = data;
    }
    return true;
}

inline std::vector<S_Section> Parse(const std::string &text)
{
    std::vector<S_Section> sections;
    size_t current = 0;   // the section the lines go to (a section named twice: the first, the values merged)
    for (const std::string &line : Lines(text)) {
        if (IsBlankOrComment(line))
            continue;
        std::string name;
        if (line[0] == '[') {
            if (!SectionName(line, name))
                continue;
            for (current = 0; current < sections.size() && !SameName(sections[current].name, name); ++current) {
            }
            if (current == sections.size())
                sections.push_back({name, {}});
            continue;
        }
        S_Value value;
        if (sections.empty() || !ParseValue(line, value))
            continue;
        S_Section &section = sections[current];
        bool replaced = false;   // (a name twice: the last one; a rewrite keeps one)
        for (S_Value &existing : section.values)
            if (SameName(existing.name, value.name)) {
                existing = value;
                replaced = true;
            }
        if (!replaced)
            section.values.push_back(value);
    }
    return sections;
}

// A value's line, without its line end: a string that fits on a line as it is, anything else as its bytes.
inline std::string FormatLine(const S_Value &value)
{
    std::string text = value.name.empty() ? std::string("@") : value.name;
    text += '=';
    const bool line = value.data.find_first_of("\r\n", 0) == std::string::npos && value.data.find('\0') == std::string::npos;
    if (value.type == TYPE_TEXT && line && value.data.compare(0, 3, "hex") != 0)
        return text + value.data;
    char hex[4];
    if (value.type == TYPE_BINARY) {
        text += "hex:";
    } else {
        std::snprintf(hex, sizeof hex, "%x", static_cast<unsigned>(value.type) & 0xFFFu);
        text += std::string("hex(") + hex + "):";
    }
    for (size_t i = 0; i < value.data.size(); ++i) {
        std::snprintf(hex, sizeof hex, "%02x", static_cast<unsigned char>(value.data[i]));
        if (i)
            text += ',';
        text += hex;
    }
    return text;
}

inline std::string Format(const std::vector<S_Section> &sections)
{
    std::string text;
    for (const S_Section &section : sections) {
        text += '[' + section.name + "]\n";
        for (const S_Value &value : section.values)
            text += FormatLine(value) + '\n';
        text += '\n';
    }
    return text;
}

// `text` (a file's) with the values of `sections`: a value line whose value is the same is kept as it is, one whose value
// changed is written again (with its name as the file spells it), a value the file does not have goes at the end of its
// section's first block (before the blank and comment lines that end it), a section the file does not have at the end.
// Every other line (comments, blank lines, lines without '=', values `sections` lacks) stays. Lines end as the file's
// first CR LF or LF does (LF for a new file).
inline std::string Merge(const std::string &text, const std::vector<S_Section> &sections)
{
    const std::string eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const size_t none = sections.size();
    std::vector<std::vector<bool>> done(none);   // the values written, or in the file (rewritten where they are)
    const std::vector<S_Section> file = Parse(text);
    for (size_t s = 0; s < none; ++s) {
        done[s].assign(sections[s].values.size(), false);
        for (const S_Section &f : file)
            if (SameName(f.name, sections[s].name))
                for (size_t v = 0; v < sections[s].values.size(); ++v)
                    for (const S_Value &value : f.values)
                        if (SameName(value.name, sections[s].values[v].name))
                            done[s][v] = true;
    }
    std::vector<bool> seen(none, false);          // the sections the file has
    std::string out;
    std::vector<std::string> held;                // blank and comment lines not written yet: a new value goes before them
    size_t current = none;                        // the section of the lines (none: one `sections` lacks, or before any)
    bool firstBlock = false;
    const auto addMissing = [&] {
        if (current == none || !firstBlock)
            return;
        for (size_t v = 0; v < sections[current].values.size(); ++v)
            if (!done[current][v]) {
                out += FormatLine(sections[current].values[v]) + eol;
                done[current][v] = true;
            }
    };
    const auto writeHeld = [&] {
        for (const std::string &line : held)
            out += line + eol;
        held.clear();
    };
    for (const std::string &line : Lines(text)) {
        if (IsBlankOrComment(line)) {
            held.push_back(line);
            continue;
        }
        std::string name;
        if (SectionName(line, name)) {
            addMissing();
            writeHeld();
            for (current = 0; current < none && !SameName(sections[current].name, name); ++current) {
            }
            firstBlock = current != none && !seen[current];
            if (current != none)
                seen[current] = true;
            out += line + eol;
            continue;
        }
        writeHeld();
        S_Value parsed;
        if (current != none && ParseValue(line, parsed)) {
            const std::vector<S_Value> &values = sections[current].values;
            size_t v = 0;
            while (v < values.size() && !SameName(values[v].name, parsed.name))
                ++v;
            if (v < values.size()) {
                if (values[v].type != parsed.type || values[v].data != parsed.data) {
                    out += FormatLine({parsed.name, values[v].type, values[v].data}) + eol;
                    continue;
                }
            }
        }
        out += line + eol;
    }
    addMissing();
    writeHeld();
    for (size_t s = 0; s < none; ++s) {
        if (seen[s])
            continue;
        const bool blankBefore = out.empty() || out == eol ||
                                 (out.size() >= 2 * eol.size() && out.compare(out.size() - 2 * eol.size(), std::string::npos, eol + eol) == 0);
        if (!blankBefore)
            out += eol;
        out += '[' + sections[s].name + ']' + eol;
        for (const S_Value &value : sections[s].values)
            out += FormatLine(value) + eol;
    }
    return out;
}

// Writes `text` to `path` through a file beside it (`path` + ".new") that then replaces it; false when either step fails
// (the old file is then as it was).
inline bool ReplaceFile(const std::string &path, const std::string &text)
{
    const std::string temporary = path + ".new";
    FILE *file = std::fopen(temporary.c_str(), "wb");
    if (!file)
        return false;
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    if (std::fclose(file) != 0 || !written) {
        std::remove(temporary.c_str());
        return false;
    }
#if defined(_WIN32) && !LS3D_POSIX
    if (MoveFileExA(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
#else
    if (std::rename(temporary.c_str(), path.c_str()) == 0)
        return true;
#if defined(_WIN32)   // (MinGW's LS3D_FORCE_POSIX checks: Windows' rename does not replace a file)
    std::remove(path.c_str());
    if (std::rename(temporary.c_str(), path.c_str()) == 0)
        return true;
#endif
#endif
    std::remove(temporary.c_str());
    return false;
}

// ---------------------------------------------------------------- the registry (Windows)

#if !LS3D_POSIX
// The keys the first run imports.
constexpr const char *const kImportedKeys[] = {
    "HKEY_LOCAL_MACHINE\\Software\\Illusion Softworks\\Hidden & Dangerous 2",
    "HKEY_CURRENT_USER\\Software\\GameSpy\\GameSpy 3D\\Registration",
};

// A section's registry key: its root and the path under it; false for a root the store does not know.
inline bool RegistryKeyOf(const std::string &section, HKEY &root, std::string &subKey)
{
    static const std::pair<const char *, HKEY> roots[] = {{"HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE},
                                                          {"HKEY_CURRENT_USER", HKEY_CURRENT_USER}};
    for (const auto &r : roots) {
        const size_t n = std::strlen(r.first);
        if (section.size() >= n && SameName(section.substr(0, n), r.first) && (section.size() == n || section[n] == '\\')) {
            root = r.second;
            subKey = section.size() == n ? std::string() : section.substr(n + 1);
            return true;
        }
    }
    return false;
}

// The value as stored: a string without its terminator (nor anything after a first NUL).
inline S_Value ValueFromRegistry(const char *name, DWORD type, const BYTE *data, DWORD size)
{
    S_Value value{name, type, std::string(reinterpret_cast<const char *>(data), size)};
    if (IsText(type) && value.data.find('\0') != std::string::npos)
        value.data.resize(value.data.find('\0'));
    return value;
}

// Reads the key of `section` (its every value, in the 32-bit view) into `out`; false when the registry has no such key.
// (Called as `(::RegOpenKeyExA)`: common/registry.h redirects the game's calls of these names to the store.)
inline bool ReadRegistryKey(const std::string &section, S_Section &out)
{
    HKEY root, key;
    std::string subKey;
    if (!RegistryKeyOf(section, root, subKey) ||
        (::RegOpenKeyExA)(root, subKey.c_str(), 0, KEY_READ | KEY_WOW64_32KEY, &key) != ERROR_SUCCESS)
        return false;
    out = {section, {}};
    DWORD nameMax = 0, dataMax = 0;
    (::RegQueryInfoKeyA)(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &nameMax, &dataMax, nullptr,
                         nullptr);
    std::vector<char> name(nameMax + 1);
    std::vector<BYTE> data(dataMax + 1);
    for (DWORD index = 0;; ++index) {
        DWORD nameSize = static_cast<DWORD>(name.size()), dataSize = static_cast<DWORD>(data.size()), type = 0;
        const LSTATUS status =
            (::RegEnumValueA)(key, index, name.data(), &nameSize, nullptr, &type, data.data(), &dataSize);
        if (status != ERROR_SUCCESS)
            break;
        out.values.push_back(ValueFromRegistry(name.data(), type, data.data(), dataSize));
    }
    (::RegCloseKey)(key);
    return true;
}

// Reads one value of the key of `section`; false when it is not there.
inline bool ReadRegistryValue(const std::string &section, const std::string &name, S_Value &out)
{
    HKEY root, key;
    std::string subKey;
    if (!RegistryKeyOf(section, root, subKey) ||
        (::RegOpenKeyExA)(root, subKey.c_str(), 0, KEY_QUERY_VALUE | KEY_WOW64_32KEY, &key) != ERROR_SUCCESS)
        return false;
    DWORD type = 0, size = 0;
    bool found = (::RegQueryValueExA)(key, name.c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS;
    std::vector<BYTE> data(size + 1);
    found = found && (::RegQueryValueExA)(key, name.c_str(), nullptr, &type, data.data(), &size) == ERROR_SUCCESS;
    if (found)
        out = ValueFromRegistry(name.c_str(), type, data.data(), size);
    (::RegCloseKey)(key);
    return found;
}
#endif

// ---------------------------------------------------------------- the store

class C_Store {
public:
    // `path`: the file. `imported`: the keys a first run copies from the registry, which a missing key or value is then
    // looked up in too (Windows only; none: the registry is never read).
    C_Store(std::string path, std::vector<std::string> imported) : m_path(std::move(path)), m_imported(std::move(imported))
    {
    }

    const std::string &FilePath() const { return m_path; }

    // The section exists (in the file, or found in the registry).
    bool HasSection(const std::string &section)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Load();
        return FindOrImport(section) != nullptr;
    }

    // Makes the section if it does not exist; true when it was made. (Written with its first value.)
    bool AddSection(const std::string &section)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Load();
        if (FindOrImport(section))
            return false;
        m_sections.push_back({section, {}});
        return true;
    }

    // The value, if the section has it.
    bool Get(const std::string &section, const std::string &name, S_Value &out)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Load();
        S_Section *found = FindOrImport(section);
        if (!found)
            return false;
        for (const S_Value &value : found->values)
            if (SameName(value.name, name)) {
                out = value;
                return true;
            }
#if !LS3D_POSIX
        if (!m_imported.empty() && ReadRegistryValue(section, name, out)) {
            found->values.push_back(out);
            Save();
            return true;
        }
#endif
        return false;
    }

    // Sets the value (and makes its section) and rewrites the file; false when the file could not be written.
    bool Set(const std::string &section, const std::string &name, uint32_t type, const std::string &data)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Load();
        S_Section *found = FindOrImport(section);
        if (!found) {
            m_sections.push_back({section, {}});
            found = &m_sections.back();
        }
        S_Value *value = nullptr;
        for (S_Value &v : found->values)
            if (SameName(v.name, name))
                value = &v;
        if (!value) {
            found->values.push_back({name, type, {}});
            value = &found->values.back();
        }
        value->type = type;
        value->data = IsText(type) && data.find('\0') != std::string::npos ? data.substr(0, data.find('\0')) : data;
        return Save();
    }

    // Adds the values of `sections` the file does not have yet (the registry is not asked) and rewrites it once; false when
    // it could not be written.
    bool AddMissing(const std::vector<S_Section> &sections)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Load();
        for (const S_Section &add : sections) {
            S_Section *found = Find(add.name);
            if (!found) {
                m_sections.push_back({add.name, {}});
                found = &m_sections.back();
            }
            for (const S_Value &value : add.values) {
                bool has = false;
                for (const S_Value &v : found->values)
                    has = has || SameName(v.name, value.name);
                if (!has)
                    found->values.push_back(value);
            }
        }
        return Save();
    }

    // Reads the file again (the next call does).
    void Reload()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_loaded = false;
        m_sections.clear();
        m_text.clear();
    }

private:
    void Load()
    {
        if (m_loaded)
            return;
        m_loaded = true;
        if (FILE *file = std::fopen(m_path.c_str(), "rb")) {
            std::string text;
            char buffer[4096];
            for (size_t n; (n = std::fread(buffer, 1, sizeof buffer, file)) > 0;)
                text.append(buffer, n);
            std::fclose(file);
            m_sections = Parse(text);
            m_text = text;
            return;
        }
#if !LS3D_POSIX
        // The first run: the registry's values.
        bool any = false;
        for (const std::string &key : m_imported) {
            S_Section section;
            if (ReadRegistryKey(key, section)) {
                m_sections.push_back(section);
                any = true;
            }
        }
        if (any)
            Save();
#endif
    }

    bool Save()
    {
        const std::string text = Merge(m_text, m_sections);
        if (!ReplaceFile(m_path, text))
            return false;
        m_text = text;
        return true;
    }

    S_Section *Find(const std::string &section)
    {
        for (S_Section &s : m_sections)
            if (SameName(s.name, section))
                return &s;
        return nullptr;
    }

    S_Section *FindOrImport(const std::string &section)
    {
        if (S_Section *found = Find(section))
            return found;
#if !LS3D_POSIX
        S_Section read;
        if (!m_imported.empty() && ReadRegistryKey(section, read)) {
            m_sections.push_back(read);
            Save();
            return &m_sections.back();
        }
#endif
        return nullptr;
    }

    std::mutex m_mutex;
    std::string m_path;
    std::vector<std::string> m_imported;
    std::vector<S_Section> m_sections;
    std::string m_text;   // the file's text as last read or written (Merge keeps its lines)
    bool m_loaded = false;
};

constexpr const char kFileName[] = "settings.ini";

// ---------------------------------------------------------------- the port's settings

// settings.ini also holds the port's own settings, which LS3DF.ini and HD2_Improved.ini in the game's folder held before
// (the engine's, and the game's improvements); [Settings] Version says it does, and the engine and the game then read it
// (ls3d::platform::SettingsPath) and those two files no more.
constexpr const char kVersionSection[] = "Settings";
constexpr const char kVersionKey[] = "Version";
constexpr const char kVersion[] = "1";
constexpr const char *const kLegacyFiles[] = {"HD2_Improved.ini", "LS3DF.ini"};

// HD2_SETTINGS=none in the environment: the port's settings stay in those two files (tests, runs that write them), as
// ls3d::platform::LegacySettingsOnly.
inline bool LegacyFilesOnly()
{
    const char *value = std::getenv("HD2_SETTINGS");
    return value && SameName(value, "none");
}

// The first run with one settings file: `store` takes in the values of the legacy files in `folder` (with its separator)
// that it does not have yet, and is marked as holding the port's settings. Nothing when it is marked already, or with
// LegacyFilesOnly. Returns what was done, for the log: empty when nothing was.
inline std::string TakeInLegacyFiles(C_Store &store, const std::string &folder)
{
    S_Value marker;
    if (LegacyFilesOnly() || store.Get(kVersionSection, kVersionKey, marker))
        return std::string();
    std::vector<S_Section> sections;
    std::string names;
    for (const char *name : kLegacyFiles) {
        FILE *file = std::fopen((folder + name).c_str(), "rb");
        if (!file)
            continue;
        std::string text;
        char buffer[4096];
        for (size_t n; (n = std::fread(buffer, 1, sizeof buffer, file)) > 0;)
            text.append(buffer, n);
        std::fclose(file);
        for (S_Section &section : Parse(text))
            sections.push_back(std::move(section));
        names += names.empty() ? name : std::string(", ") + name;
    }
    sections.push_back({kVersionSection, {{kVersionKey, TYPE_TEXT, kVersion}}});
    if (!store.AddMissing(sections))
        return store.FilePath() + ": could not be written; the port's settings stay in " +
               (names.empty() ? std::string("their defaults") : names);
    return names.empty() ? store.FilePath() + ": holds the port's settings from now on"
                         : store.FilePath() + ": took in " + names + ", which are not read from now on";
}

// The game's store: settings.ini in the user data directory.
inline C_Store &Store()
{
#if !LS3D_POSIX
    static C_Store store(user_data::Path(kFileName), std::vector<std::string>(std::begin(kImportedKeys), std::end(kImportedKeys)));
#else
    static C_Store store(user_data::Path(kFileName), {});
#endif
    return store;
}

}  // namespace settings
