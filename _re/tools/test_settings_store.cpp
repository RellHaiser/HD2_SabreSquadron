// Unit test of the settings store (src/common/settings_store.h), its registry calls (common/registry.h) and the user
// data directory (common/user_data.h). Built and run by test_settings_store.py; exit code 0 = passed.
//
// A portable build only: 64-bit MSVC on Windows (the store over the registry: its first run imports a test key made
// under HKCU\Software\HD2SettingsStoreTest, deleted again at the end), or any POSIX build (MinGW g++ with
// LS3D_FORCE_POSIX here: no registry). argv[1] is a scratch folder.
#include "common/win_shim.h"
#include "../../ls3df/src/platform/module.h"
#include "game/setup_settings.h"
#include "game/settings_keys.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if !LS3D_PORTABLE
#error "the settings store is the portable builds' (x64, or LS3D_FORCE_POSIX)"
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

std::string ReadFile(const std::string &path)
{
    std::string text;
    if (FILE *file = std::fopen(path.c_str(), "rb")) {
        char buffer[4096];
        for (size_t n; (n = std::fread(buffer, 1, sizeof buffer, file)) > 0;)
            text.append(buffer, n);
        std::fclose(file);
    }
    return text;
}

void WriteFile(const std::string &path, const std::string &text)
{
    FILE *file = std::fopen(path.c_str(), "wb");
    std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);
}

std::string Value(settings::C_Store &store, const char *section, const char *name, uint32_t *type = nullptr)
{
    settings::S_Value value;
    if (!store.Get(section, name, value))
        return "<missing>";
    if (type)
        *type = value.type;
    return value.data;
}

void RemoveFolder(const std::string &dir)
{
#if defined(_WIN32)
    _rmdir(dir.c_str());
#else
    rmdir(dir.c_str());
#endif
}

const char kGame[] = "HKEY_LOCAL_MACHINE\\Software\\Illusion Softworks\\Hidden & Dangerous 2";

// ---------------------------------------------------------------- the file's text

void TestText()
{
    const std::string text =
        "; a comment\r\n"
        "[HKEY_LOCAL_MACHINE\\Software\\Illusion Softworks\\Hidden & Dangerous 2]\r\n"
        "key=ABCD-EFGH-IJKL-MNOP\r\n"
        "language=english\r\n"
        "LS3D_setup=hex:0c,00,ff,\\\n"
        "  10\n"
        "Number=hex(4):01,00,00,00\n"
        "@=the default\n"
        "# another comment\n"
        "\n"
        "[HKEY_CURRENT_USER\\Software\\GameSpy\\GameSpy 3D\\Registration]\n"
        "Crypt=abcd-efgh-ijkl-mnop\n"
        "Crypt=ABCD-EFGH-IJKL-MNOP\n"
        "no equals sign\n"
        "[hkey_local_machine\\software\\Illusion Softworks\\Hidden & Dangerous 2]\n"
        "language=czech\n";
    const std::vector<settings::S_Section> sections = settings::Parse(text);
    Check(sections.size() == 2, "Parse: two sections");
    if (sections.size() != 2)
        return;
    CheckEqual(sections[0].name, kGame, "Parse: the section's name");
    Check(sections[0].values.size() == 5, "Parse: five values (a section named again merged, the continued hex line is one)");
    CheckEqual(sections[0].values[1].data, "czech", "Parse: a section named again: its values merged");
    CheckEqual(sections[0].values[0].data, "ABCD-EFGH-IJKL-MNOP", "Parse: a string (CR LF line)");
    Check(sections[0].values[0].type == settings::TYPE_TEXT, "Parse: a string's type");
    CheckEqual(sections[0].values[2].data, std::string("\x0c\x00\xff", 3), "Parse: hex: (a continuation line is not read)");
    Check(sections[0].values[2].type == settings::TYPE_BINARY, "Parse: hex: is REG_BINARY");
    CheckEqual(sections[0].values[3].data, std::string("\x01\x00\x00\x00", 4), "Parse: hex(4):");
    Check(sections[0].values[3].type == 4, "Parse: hex(4): is REG_DWORD");
    CheckEqual(sections[0].values[4].name, "", "Parse: @ is the default value");
    Check(sections[1].values.size() == 1, "Parse: a name twice is one value");
    CheckEqual(sections[1].values[0].data, "ABCD-EFGH-IJKL-MNOP", "Parse: the last one wins");

    // Round trips: every type, and strings a line cannot hold.
    std::vector<settings::S_Section> written = {{"[odd] name", {}}};
    written[0].values = {{"text", settings::TYPE_TEXT, "a = b ; c"},
                         {"", settings::TYPE_TEXT, "default"},
                         {"lines", settings::TYPE_TEXT, "one\r\ntwo"},
                         {"looks like hex", settings::TYPE_TEXT, "hex:01"},
                         {"expand", settings::TYPE_EXPAND_TEXT, "%HOME%"},
                         {"bytes", settings::TYPE_BINARY, std::string("\0\x01\x80\xff", 4)},
                         {"empty bytes", settings::TYPE_BINARY, ""},
                         {"dword", 4, std::string("\x2a\0\0\0", 4)},
                         {"empty text", settings::TYPE_TEXT, ""}};
    const std::string formatted = settings::Format(written);
    const std::vector<settings::S_Section> read = settings::Parse(formatted);
    Check(read.size() == 1 && read[0].values.size() == written[0].values.size(), "Format/Parse: all values", formatted);
    if (read.size() == 1 && read[0].values.size() == written[0].values.size()) {
        CheckEqual(read[0].name, "[odd] name", "Format/Parse: a section name with brackets");
        for (size_t i = 0; i < written[0].values.size(); ++i) {
            const settings::S_Value &a = written[0].values[i], &b = read[0].values[i];
            Check(a.name == b.name && a.type == b.type && a.data == b.data, "Format/Parse: round trip", a.name);
        }
    }
    Check(formatted.find("text=a = b ; c\n") != std::string::npos, "Format: a string is written as text");
    Check(formatted.find("lines=hex(1):6f,6e,65,0d,0a,74,77,6f\n") != std::string::npos, "Format: a string with a line break as hex(1)");
    Check(formatted.find("bytes=hex:00,01,80,ff\n") != std::string::npos, "Format: REG_BINARY as hex:");
    Check(formatted.find("@=default\n") != std::string::npos, "Format: the default value as @");
}

// ---------------------------------------------------------------- a rewrite keeps the player's lines

void TestMerge(const std::string &dir)
{
    // Spaces around '=' read as Windows' profile functions do.
    settings::S_Value spaced;
    Check(settings::ParseValue("  FieldOfView = 100 ", spaced) && spaced.name == "FieldOfView" && spaced.data == "100",
          "ParseValue: the blanks around the name and the value", spaced.name + "|" + spaced.data);

    const std::string text =
        "; HD2 settings: edit by hand or in the game's Options\r\n"
        "[Graphics]\r\n"
        "; the view\r\n"
        "FieldOfView = 100   \r\n"
        "HorPlus=1\r\n"
        "Unknown=keep me\r\n"
        "\r\n"
        "; the next section's own comment\r\n"
        "[Mouse]\r\n"
        "FullTurns=0\r\n";
    std::vector<settings::S_Section> sections = settings::Parse(text);
    CheckEqual(settings::Merge(text, sections), text, "Merge: nothing changed, the text is the same");

    sections[0].values[0].data = "110";                                    // FieldOfView changed
    sections[0].values.push_back({"MenuBars", settings::TYPE_TEXT, "1"});  // a new value in [Graphics]
    sections[1].values[0].data = "0";                                      // FullTurns the same
    sections.push_back({"Render", {{"MSAA", settings::TYPE_TEXT, "4"}}});  // a new section
    const std::string merged = settings::Merge(text, sections);
    const std::string expected =
        "; HD2 settings: edit by hand or in the game's Options\r\n"
        "[Graphics]\r\n"
        "; the view\r\n"
        "FieldOfView=110\r\n"
        "HorPlus=1\r\n"
        "Unknown=keep me\r\n"
        "MenuBars=1\r\n"
        "\r\n"
        "; the next section's own comment\r\n"
        "[Mouse]\r\n"
        "FullTurns=0\r\n"
        "\r\n"
        "[Render]\r\n"
        "MSAA=4\r\n";
    CheckEqual(merged, expected, "Merge: one line changed, a value added in its section, a section at the end, CR LF kept");

    // A section named twice: a new value goes to its first block; a value named in the second block is rewritten there.
    const std::string twice = "[A]\nx=1\n[B]\ny=2\n[a]\nz=3\n";
    std::vector<settings::S_Section> two = settings::Parse(twice);
    two[0].values.push_back({"w", settings::TYPE_TEXT, "4"});
    for (settings::S_Value &v : two[0].values)
        if (v.name == "z")
            v.data = "5";
    CheckEqual(settings::Merge(twice, two), "[A]\nx=1\nw=4\n[B]\ny=2\n[a]\nz=5\n", "Merge: a section named twice");
    CheckEqual(settings::Merge("", {{"S", {{"k", settings::TYPE_TEXT, "v"}}}, {"T", {}}}), "[S]\nk=v\n\n[T]\n",
               "Merge: a new file (LF, a blank line between sections)");

    // The store keeps a hand-written file's comments when it sets a value, and leaves no temporary file.
    const std::string path = dir + "merge.ini";
    WriteFile(path, text);
    {
        settings::C_Store store(path);
        Check(store.Set("Graphics", "FieldOfView", settings::TYPE_TEXT, "90"), "Store: Set over a hand-written file");
        CheckEqual(Value(store, "graphics", "fieldofview"), "90", "Store: the value read back");
    }
    const std::string written = ReadFile(path);
    Check(written.find("; the next section's own comment\r\n") != std::string::npos &&
              written.find("FieldOfView=90\r\n") != std::string::npos && written.find("Unknown=keep me\r\n") != std::string::npos,
          "Store: comments, CR LF and unknown values kept", written);
    Check(ReadFile(path + ".new").empty(), "Store: no temporary file left");
    std::remove(path.c_str());
}

// ---------------------------------------------------------------- the port's settings in one file

void SetEnvironment(const char *name, const char *value)
{
#if defined(_WIN32)
    _putenv_s(name, value ? value : "");
#else
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
#endif
}

void TestTakeIn(const std::string &dir)
{
    SetEnvironment("HD2_SETTINGS", nullptr);
    const std::string path = dir + "take.ini";
    std::remove(path.c_str());
    WriteFile(dir + "HD2_Improved.ini", "; the player's notes\r\n[Graphics]\r\nHorPlus=1\r\nFieldOfView = 100\r\n[Mouse]\r\nFullTurns=1\r\n");
    WriteFile(dir + "LS3DF.ini", "[Graphics]\nAnisotropicFiltering=16\n[Render]\nMSAA=4\nSDLGPU=1\n");
    WriteFile(path, std::string("[") + kGame + "]\nlanguage=czech\n[Render]\nMSAA=8\n");
    {
        settings::C_Store store(path);
        const std::string done = settings::TakeInLegacyFiles(store, dir);
        Check(done.find("took in HD2_Improved.ini, LS3DF.ini") != std::string::npos, "TakeIn: the report", done);
        CheckEqual(Value(store, "Graphics", "HorPlus"), "1", "TakeIn: a value of HD2_Improved.ini");
        CheckEqual(Value(store, "Graphics", "FieldOfView"), "100", "TakeIn: a spaced value, trimmed");
        CheckEqual(Value(store, "graphics", "AnisotropicFiltering"), "16", "TakeIn: LS3DF.ini's [Graphics] joins the same section");
        CheckEqual(Value(store, "Render", "MSAA"), "8", "TakeIn: a value settings.ini has already wins");
        CheckEqual(Value(store, "Render", "SDLGPU"), "1", "TakeIn: a new value in a section settings.ini has");
        CheckEqual(Value(store, kGame, "language"), "czech", "TakeIn: the registry's section kept");
        CheckEqual(Value(store, "Settings", "Version"), "1", "TakeIn: marked");
        WriteFile(dir + "LS3DF.ini", "[Render]\nMSAA=2\nOpenGL=1\n");
        CheckEqual(settings::TakeInLegacyFiles(store, dir), "", "TakeIn: once only");
        CheckEqual(Value(store, "Render", "OpenGL"), "<missing>", "TakeIn: the legacy file is not read again");
    }
    {
        std::remove(path.c_str());
        SetEnvironment("HD2_SETTINGS", "NONE");
        settings::C_Store store(path);
        CheckEqual(settings::TakeInLegacyFiles(store, dir), "", "TakeIn: HD2_SETTINGS=none takes nothing in");
        Check(ReadFile(path).empty(), "TakeIn: HD2_SETTINGS=none writes no file");
        SetEnvironment("HD2_SETTINGS", nullptr);
    }
    {
        std::remove((dir + "HD2_Improved.ini").c_str());
        std::remove((dir + "LS3DF.ini").c_str());
        settings::C_Store store(path);
        const std::string done = settings::TakeInLegacyFiles(store, dir);
        Check(done.find("holds the port's settings from now on") != std::string::npos, "TakeIn: no legacy files, marked", done);
    }
    std::remove(path.c_str());

    // The engine's and the game's lookup (ls3d::platform::SettingsPath), next to this executable (writable: its folder).
    char found[1024];
    const std::string beside = user_data::Path(settings::kFileName);
    const auto lookup = [&] {
        return ls3d::platform::SettingsPath(reinterpret_cast<const void *>(&TestTakeIn), "LS3DF.ini", found, sizeof found)
                   ? std::string(found)
                   : std::string("<none>");
    };
    const std::string legacy = user_data::GameDirectory() + "LS3DF.ini";
    if (!ls3d::platform::ModuleFilePath(reinterpret_cast<const void *>(&TestTakeIn), "", found, sizeof found)) {
        // (A LS3D_FORCE_POSIX build on Windows: no module path, as GameDirectory's check says.)
        CheckEqual(lookup(), "<none>", "SettingsPath: no module path: no file");
        std::printf("SettingsPath: no module path in this build: its lookups not checked\n");
        return;
    }
    std::remove(beside.c_str());
    CheckEqual(lookup(), legacy, "SettingsPath: no settings.ini: the legacy file");
    WriteFile(beside, std::string("[") + kGame + "]\nlanguage=english\n");
    CheckEqual(lookup(), legacy, "SettingsPath: settings.ini without [Settings] Version: the legacy file");
    WriteFile(beside, "[Settings]\nVersion=1\n[Render]\nMSAA=4\n");
    CheckEqual(lookup(), beside, "SettingsPath: a marked settings.ini");
    Check(ls3d::platform::IniInt("Render", "MSAA", 0, found) == 4, "SettingsPath: the engine's reader reads it");
    SetEnvironment("HD2_SETTINGS", "none");
    CheckEqual(lookup(), legacy, "SettingsPath: HD2_SETTINGS=none: the legacy file");
    SetEnvironment("HD2_SETTINGS", nullptr);
    std::remove(beside.c_str());
}

// ---------------------------------------------------------------- the store over a file

void TestStore(const std::string &dir)
{
    const std::string path = dir + "store.ini";
    std::remove(path.c_str());
    {
        settings::C_Store store(path);
        Check(!store.HasSection(kGame), "Store: no file, no section");
        CheckEqual(Value(store, kGame, "key"), "<missing>", "Store: no file, no value");
        Check(ReadFile(path).empty(), "Store: reading makes no file");
        Check(store.AddSection("HKEY_CURRENT_USER\\Empty"), "Store: AddSection makes a section");
        Check(!store.AddSection("hkey_current_user\\EMPTY"), "Store: AddSection finds it again, ignoring case");
        Check(store.Set(kGame, "key", settings::TYPE_TEXT, std::string("ABCD-EFGH\0junk", 14)), "Store: Set");
        Check(store.Set(kGame, "LS3D_setup", settings::TYPE_BINARY, std::string("\x0c\0\x01", 3)), "Store: Set bytes");
        CheckEqual(Value(store, "hkey_local_machine\\SOFTWARE\\illusion softworks\\hidden & dangerous 2", "KEY"), "ABCD-EFGH",
                   "Store: Get ignores case; a string ends at its NUL");
        Check(store.Set(kGame, "Key", settings::TYPE_TEXT, "WXYZ"), "Store: Set again");
    }
    const std::string text = ReadFile(path);
    Check(text.find("key=WXYZ\n") != std::string::npos, "Store: the file has the value, set once (its first name kept)", text);
    Check(text.find("LS3D_setup=hex:0c,00,01\n") != std::string::npos, "Store: the file has the bytes", text);
    {
        settings::C_Store store(path);
        uint32_t type = 0;
        CheckEqual(Value(store, kGame, "key", &type), "WXYZ", "Store: another store reads the file");
        Check(type == settings::TYPE_TEXT, "Store: the type read back");
        CheckEqual(Value(store, kGame, "ls3d_setup", &type), std::string("\x0c\0\x01", 3), "Store: bytes read back");
        Check(type == settings::TYPE_BINARY, "Store: REG_BINARY read back");
        Check(store.HasSection("HKEY_CURRENT_USER\\Empty"), "Store: an empty section is kept");
        // Edited by hand, then reloaded.
        WriteFile(path, "[" + std::string(kGame) + "]\nkey=HAND\n");
        CheckEqual(Value(store, kGame, "key"), "WXYZ", "Store: read once");
        store.Reload();
        CheckEqual(Value(store, kGame, "key"), "HAND", "Store: Reload reads it again");
        // A write while the player has changed the file by hand: their change stays.
        WriteFile(path, "; mine\n[" + std::string(kGame) + "]\nkey=HAND\n[Render]\nMSAA=8\n");
        Check(store.Set("Graphics", "HorPlus", settings::TYPE_TEXT, "1"), "Store: Set after a hand edit");
        CheckEqual(ReadFile(path), "; mine\n[" + std::string(kGame) + "]\nkey=HAND\n[Render]\nMSAA=8\n\n[Graphics]\nHorPlus=1\n",
                   "Store: a write keeps what the player changed since");
        CheckEqual(Value(store, "Render", "MSAA"), "8", "Store: and reads it");
        // Several values in one write (the Options menu's), the player's lines kept.
        Check(store.SetAll({{"Graphics", {{"FieldOfView", settings::TYPE_TEXT, "95"}, {"HorPlus", settings::TYPE_TEXT, "0"}}},
                            {"Mouse", {{"FullTurns", settings::TYPE_TEXT, "1"}}}}),
              "Store: SetAll");
        CheckEqual(ReadFile(path),
                   "; mine\n[" + std::string(kGame) + "]\nkey=HAND\n[Render]\nMSAA=8\n\n[Graphics]\nHorPlus=0\nFieldOfView=95\n\n"
                   "[Mouse]\nFullTurns=1\n",
                   "Store: SetAll writes every value once, in place or added");
    }
    {
        settings::C_Store store(dir + "no such folder" + user_data::kSeparator + "store.ini");
        Check(!store.Set(kGame, "key", settings::TYPE_TEXT, "x"), "Store: Set fails when the file cannot be written");
        CheckEqual(Value(store, kGame, "key"), "x", "Store: the value is kept in memory still");
    }
    std::remove(path.c_str());
}

// ---------------------------------------------------------------- the user data directory

void TestUserData()
{
    using user_data::E_Platform;
    using user_data::FallbackDirectory;
    CheckEqual(FallbackDirectory(E_Platform::UNIX, "/data", "/home/u", nullptr), "/data/HD2SabreSquadron/", "XDG_DATA_HOME");
    CheckEqual(FallbackDirectory(E_Platform::UNIX, "/data/", "/home/u", nullptr), "/data/HD2SabreSquadron/", "XDG_DATA_HOME/");
    CheckEqual(FallbackDirectory(E_Platform::UNIX, nullptr, "/home/u", nullptr), "/home/u/.local/share/HD2SabreSquadron/",
               "no XDG_DATA_HOME: ~/.local/share");
    CheckEqual(FallbackDirectory(E_Platform::UNIX, "", "/home/u/", nullptr), "/home/u/.local/share/HD2SabreSquadron/",
               "an empty XDG_DATA_HOME: ~/.local/share");
    CheckEqual(FallbackDirectory(E_Platform::UNIX, "relative", "/home/u", nullptr), "/home/u/.local/share/HD2SabreSquadron/",
               "a relative XDG_DATA_HOME is ignored");
    CheckEqual(FallbackDirectory(E_Platform::UNIX, nullptr, nullptr, nullptr), "", "no HOME: none");
    CheckEqual(FallbackDirectory(E_Platform::MACOS, "/data", "/Users/u", nullptr),
               "/Users/u/Library/Application Support/HD2SabreSquadron/", "macOS: Application Support (no XDG)");
    CheckEqual(FallbackDirectory(E_Platform::WINDOWS, nullptr, nullptr, "C:\\Users\\u\\AppData\\Roaming"),
               "C:\\Users\\u\\AppData\\Roaming\\HD2SabreSquadron\\", "Windows: %APPDATA%");

    // Here the executable's folder (the scratch folder) can be written: it is the directory.
    const std::string game = user_data::GameDirectory();
    const std::string &dir = user_data::Directory();
#if defined(_WIN32) && LS3D_POSIX
    // (MinGW's LS3D_FORCE_POSIX check build: win_shim's GetModuleFileNameA knows no path there.)
    CheckEqual(game, "", "GameDirectory: unknown in a LS3D_FORCE_POSIX build");
#else
    Check(!game.empty() && game.back() == user_data::kSeparator, "GameDirectory: ends in the separator", game);
    CheckEqual(dir, game, "Directory: the game's folder when it is writable");
#endif
    CheckEqual(user_data::Path("settings.ini"), dir + "settings.ini", "Path");
    Check(user_data::IsWritable(dir), "Directory: writable");

    // MakeDirectories makes the parents.
    const std::string nested = dir + "user_data_test" + user_data::kSeparator + "a" + user_data::kSeparator + "b" +
                               user_data::kSeparator;
    Check(user_data::MakeDirectories(nested), "MakeDirectories", nested);
    RemoveFolder(nested);
    RemoveFolder(dir + "user_data_test" + user_data::kSeparator + "a");
    RemoveFolder(dir + "user_data_test");
}

// ---------------------------------------------------------------- the game's registry calls (common/registry.h)

// The calls as the game makes them (net_console.cpp's GetCDKey, gamespy_util.cpp's GetUniqueId, app.cpp's LS3D_setup).
void TestRegistryCalls()
{
    const char *const sub = "Software\\HD2SettingsStoreTest\\Calls";
    HKEY key;
    Check(RegOpenKeyExA(HKEY_CURRENT_USER, sub, 0, KEY_ALL_ACCESS, &key) == ERROR_FILE_NOT_FOUND, "Reg: no key yet");
    DWORD disposition = 0;
    Check(RegCreateKeyExA(HKEY_CURRENT_USER, sub, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &key, &disposition) == ERROR_SUCCESS &&
              disposition == REG_CREATED_NEW_KEY,
          "Reg: RegCreateKeyExA makes it");
    const char crypt[] = "abcd-efgh-ijkl-mnop";
    Check(RegSetValueExA(key, "Crypt", 0, REG_SZ, reinterpret_cast<const BYTE *>(crypt), sizeof crypt) == ERROR_SUCCESS,
          "Reg: RegSetValueExA");
    const unsigned char setup[4] = {0x0c, 0, 0, 1};
    Check(RegSetValueExA(key, "LS3D_setup", 0, REG_BINARY, setup, sizeof setup) == ERROR_SUCCESS, "Reg: RegSetValueExA bytes");
    RegCloseKey(key);

    Check(RegCreateKeyExA(HKEY_CURRENT_USER, sub, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &key, &disposition) == ERROR_SUCCESS &&
              disposition == REG_OPENED_EXISTING_KEY,
          "Reg: RegCreateKeyExA opens it");
    RegCloseKey(key);
    Check(RegOpenKeyA(HKEY_CURRENT_USER, sub, &key) == ERROR_SUCCESS, "Reg: RegOpenKeyA");
    char text[0x40] = {};
    DWORD size = sizeof text - 1, type = REG_NONE;
    Check(RegQueryValueExA(key, "crypt", nullptr, &type, reinterpret_cast<BYTE *>(text), &size) == ERROR_SUCCESS &&
              type == REG_SZ && size == sizeof crypt && std::strcmp(text, crypt) == 0,
          "Reg: RegQueryValueExA, its size counting the terminator");
    size = 4;
    Check(RegQueryValueExA(key, "Crypt", nullptr, &type, reinterpret_cast<BYTE *>(text), &size) == ERROR_MORE_DATA &&
              size == sizeof crypt,
          "Reg: a buffer too small: ERROR_MORE_DATA and the size");
    size = 0;
    Check(RegQueryValueExA(key, "Crypt", nullptr, nullptr, nullptr, &size) == ERROR_SUCCESS && size == sizeof crypt,
          "Reg: no buffer: the size");
    unsigned char read[8] = {};
    size = sizeof read;
    Check(RegQueryValueExA(key, "LS3D_setup", nullptr, &type, read, &size) == ERROR_SUCCESS && type == REG_BINARY &&
              size == sizeof setup && std::memcmp(read, setup, sizeof setup) == 0,
          "Reg: bytes");
    Check(RegQueryValueExA(key, "missing", nullptr, &type, read, &size) == ERROR_FILE_NOT_FOUND, "Reg: a missing value");
    RegCloseKey(key);

    // In the store's file, under the key's full path.
    const std::string text2 = ReadFile(settings::Store().FilePath());
    Check(text2.find("[HKEY_CURRENT_USER\\Software\\HD2SettingsStoreTest\\Calls]\nCrypt=abcd-efgh-ijkl-mnop\nLS3D_setup=hex:0c,00,00,01\n") !=
              std::string::npos,
          "Reg: written to settings.ini", text2);
    CheckEqual(settings::Store().FilePath(), user_data::Path("settings.ini"), "Reg: the store is settings.ini in the user data directory");
#if !LS3D_POSIX
    // Not written to the registry.
    HKEY real;
    Check((::RegOpenKeyExA)(HKEY_CURRENT_USER, sub, 0, KEY_READ, &real) == ERROR_FILE_NOT_FOUND,
          "Reg: the registry is not written");
#endif
}

#if !LS3D_POSIX
// ---------------------------------------------------------------- no registry (Windows)

void TestNoRegistry(const std::string &dir)
{
    const char *const root = "Software\\HD2SettingsStoreTest";
    RegDeleteTreeA(HKEY_CURRENT_USER, root);
    HKEY key;
    if ((::RegCreateKeyExA)(HKEY_CURRENT_USER, "Software\\HD2SettingsStoreTest\\Game", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr,
                            &key, nullptr) == ERROR_SUCCESS) {
        (::RegSetValueExA)(key, "language", 0, REG_SZ, reinterpret_cast<const BYTE *>("czech"), 6);
        (::RegCloseKey)(key);
    }
    const std::string path = dir + "noregistry.ini";
    std::remove(path.c_str());
    {
        settings::C_Store store(path);
        Check(!store.HasSection("HKEY_CURRENT_USER\\Software\\HD2SettingsStoreTest\\Game"),
              "no registry: a key the registry has is not read");
        CheckEqual(Value(store, "HKEY_CURRENT_USER\\Software\\HD2SettingsStoreTest\\Game", "language"), "<missing>",
                   "no registry: nor its value");
    }
    Check(ReadFile(path).empty(), "no registry: no file");
    // The game's store on a first run: empty, whatever the registry has (the installer's key, setup.exe's LS3D_setup).
    Check(!settings::Store().HasSection(kGame), "no registry: the game's store has no registry key");
    RegDeleteTreeA(HKEY_CURRENT_USER, root);
}
#endif

// ---------------------------------------------------------------- the key table (game/settings_keys.h)

void TestKeyTable()
{
    using namespace settings_keys;
    size_t setupKeys = 0;
    bool fields[sizeof(S_LS3DSetup)] = {};
    for (size_t i = 0; i < std::size(kKeys); ++i) {
        const S_SettingKey &key = kKeys[i];
        const std::string name = std::string(key.section) + "/" + key.name;
        for (size_t j = 0; j < i; ++j)
            Check(!(settings::SameName(kKeys[j].section, key.section) && settings::SameName(kKeys[j].name, key.name)),
                  "Keys: named once", name);
        Check(Find(key.section, key.name) == &key, "Keys: Find", name);
        if (key.kind != KIND_TEXT_CHOICE) {
            Check(key.min <= key.defaultValue && key.defaultValue <= key.max && key.step >= 1, "Keys: the default in range", name);
            Check(Clamped(key, key.defaultValue) == key.defaultValue, "Keys: the default one of the choices", name);
        }
        if (key.kind == KIND_NUMBER) {
            const long last = Positions(key) - 1;
            Check(last >= 1 && last < kMaxPositions, "Keys: slider positions", name);
            Check(ValueAt(key, 0) == key.min && ValueAt(key, last) == key.max && ValueAt(key, last + 1) == key.max &&
                      ValueAt(key, -1) == key.min,
                  "Keys: the slider's ends", name);
            Check(PositionOf(key, key.min) == 0 && PositionOf(key, key.max) == last, "Keys: the ends' positions", name);
            bool rising = true, roundTrip = true;
            for (long p = 1; p <= last; ++p) {
                rising = rising && ValueAt(key, p) >= ValueAt(key, p - 1);
                roundTrip = roundTrip && ValueAt(key, PositionOf(key, ValueAt(key, p))) == ValueAt(key, p);
            }
            Check(rising && roundTrip, "Keys: positions rise, a position's value goes back to it", name);
        }
        if (key.kind == KIND_BOOL)
            Check(key.min == 0 && key.max == 1, "Keys: a check is 0 or 1", name);
        Check((key.kind == KIND_CHOICE) == (key.choices != nullptr && key.kind != KIND_TEXT_CHOICE),
              "Keys: choices exactly for a choice row", name);
        if (key.parent) {
            const char *slash = std::strchr(key.parent, '/');
            Check(slash && Find(std::string(key.parent, slash).c_str(), slash + 1), "Keys: the parent is a row", name);
        }
        Check(key.backends != 0 && (key.backends & ~BACKEND_ANY) == 0, "Keys: renderers", name);
        if (key.setupOffset != kNoField) {
            ++setupKeys;
            Check((key.setupSize == 1 || key.setupSize == 4) && key.setupOffset + key.setupSize <= sizeof(S_LS3DSetup),
                  "Keys: the set-up field", name);
            for (size_t b = key.setupOffset; b < key.setupOffset + key.setupSize && b < sizeof fields; ++b) {
                Check(!fields[b], "Keys: one key a field", name);
                fields[b] = true;
            }
            // The default is g_setup's (game/app.cpp): the same table of values, kept here.
            S_LS3DSetup defaults = {0x0C, 0, 1024, 768, 32, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 0, 0, 0, 1, 1, 4, 0};
            CheckEqual(std::to_string(setup_settings::FieldOf(defaults, key)), std::to_string(key.defaultValue),
                       ("Keys: the set-up default is g_setup's: " + name).c_str());
        }
    }
    Check(setupKeys == 18, "Keys: 18 set-up keys");
    Check(std::size(kKeys) == 78, "Keys: 78 rows", std::to_string(std::size(kKeys)));
    const S_SettingKey *sharp = Find("render", "sharpening");
    Check(sharp && Clamped(*sharp, 7) == 7 && Clamped(*sharp, 250) == 100 && Clamped(*sharp, -3) == 0,
          "Keys: Clamped, a typed number kept exact in its range");
    Check(sharp && Positions(*sharp) == 21 && PositionOf(*sharp, 7) == 1 && PositionOf(*sharp, 8) == 2 && ValueAt(*sharp, 2) == 10,
          "Keys: the slider on its steps");
    const S_SettingKey *fov = Find("Graphics", "FieldOfView");
    Check(fov && Positions(*fov) == 61 && ValueAt(*fov, 0) == 60 && ValueAt(*fov, 60) == 120 && PositionOf(*fov, 80) == 20,
          "Keys: FieldOfView, 61 positions");
    const S_SettingKey *mouse = Find("Mouse", "SensitivityPercent");
    Check(mouse && Logarithmic(*mouse) && ValueAt(*mouse, 0) == 1 && ValueAt(*mouse, Positions(*mouse) - 1) == 1000 &&
              ValueAt(*mouse, (Positions(*mouse) - 1) * 2 / 3) == 100,
          "Keys: SensitivityPercent, logarithmic (100 two thirds along)");
    const S_SettingKey *msaa = Find("Render", "MSAA");
    Check(msaa && Clamped(*msaa, 4) == 4 && Clamped(*msaa, 3) == 0, "Keys: Clamped, a choice not listed: the default");
    Check(Find("Diagnostics", "Events") == nullptr, "Keys: no developer keys");
}

// ---------------------------------------------------------------- the set-up and the language (game/setup_settings.h)

std::string SetupBytes(const S_LS3DSetup &setup)
{
    return std::string(reinterpret_cast<const char *>(&setup), sizeof setup);
}

void TestSetup(const std::string &dir)
{
    const std::string path = dir + "setup.ini";
    S_LS3DSetup defaults = {};
    defaults.version = 0x0C;
    defaults.width = 1024;
    defaults.height = 768;
    defaults.bitsPerPixel = 32;
    defaults.hardwareTnl = 1;
    defaults.soundQuality = 4;
    S_LS3DSetup blob = defaults;
    blob.width = 1280;
    blob.height = 720;
    blob.fullscreen = 1;
    blob.antialiasing = 4;
    blob.refreshRate = 60;
    blob.renderState19 = 1;
    blob.soundQuality = 1;
    blob.adapter = 1;
    const std::string legacy = std::string("[") + kGame + "]\nkey=ABCD\n" + settings::FormatLine({"LS3D_setup", settings::TYPE_BINARY, SetupBytes(blob)}) +
                               "\nlanguage=EnglishUS\n";
    S_LS3DSetup out;

    // No file: the defaults, nothing written.
    std::remove(path.c_str());
    {
        settings::C_Store store(path);
        CheckEqual(setup_settings::ReadSetup(store, defaults, true, out), "", "Setup: no file: nothing written");
        Check(out.width == 1024 && out.height == 768 && !out.fullscreen && out.version == 0x0C, "Setup: no file: the defaults");
        CheckEqual(setup_settings::ReadLanguage(store, true), "", "Language: no file: none");
    }
    Check(ReadFile(path).empty(), "Setup: no file: no file written");

    // A former build's LS3D_setup: converted once, the value left as it is.
    WriteFile(path, legacy);
    {
        settings::C_Store store(path);
        const std::string done = setup_settings::ReadSetup(store, defaults, true, out);
        Check(done.find("1280x720, full screen") != std::string::npos, "Setup: the conversion's report", done);
        Check(out.width == 1280 && out.height == 720 && out.fullscreen == 1 && out.antialiasing == 4 && out.refreshRate == 60 &&
                  out.renderState19 == 1 && out.soundQuality == 1 && out.adapter == 1 && out.hardwareTnl == 1,
              "Setup: the blob's values");
        CheckEqual(Value(store, "Display", "Width"), "1280", "Setup: [Display] Width written");
        CheckEqual(Value(store, "Display", "CompressedTextures"), "1", "Setup: a texture state written");
        CheckEqual(Value(store, "Sound", "Speakers"), "1", "Setup: [Sound] Speakers written");
        CheckEqual(setup_settings::ReadLanguage(store, true), "EnglishUS", "Language: the former build's value");
        CheckEqual(Value(store, "Game", "Language"), "EnglishUS", "Language: written as [Game] Language");
        CheckEqual(setup_settings::ReadSetup(store, defaults, true, out), "", "Setup: a second run writes nothing");
    }
    const std::string converted = ReadFile(path);
    Check(converted.find("LS3D_setup=hex:0c,01,") != std::string::npos, "Setup: the old value stays", converted);
    Check(converted.find("[Display]\nAdapter=1\nWidth=1280\nHeight=720\n") != std::string::npos, "Setup: the keys' block", converted);

    // The player's keys win, each on its own; a bad one keeps the blob's value.
    WriteFile(path, converted);
    {
        settings::C_Store store(path);
        store.Set("Display", "Width", settings::TYPE_TEXT, "1920 ; the new screen");
        store.Set("Display", "Height", settings::TYPE_TEXT, "1080");
        store.Set("Display", "Fullscreen", settings::TYPE_TEXT, "yes");
        store.Set("Game", "Language", settings::TYPE_TEXT, " czech ");
        setup_settings::ReadSetup(store, defaults, true, out);
        Check(out.width == 1920 && out.height == 1080, "Setup: the player's size");
        Check(out.fullscreen == 1, "Setup: a key that is not a number: the blob's value");
        CheckEqual(setup_settings::ReadLanguage(store, true), "czech", "Language: [Game] Language wins, trimmed");
        store.Set("Game", "Language", settings::TYPE_TEXT, "german   ; a folder of Text");
        CheckEqual(setup_settings::ReadLanguage(store, true), "german", "Language: a comment on its line left out");
        store.Set("Game", "Language", settings::TYPE_TEXT, " ; none");
        CheckEqual(setup_settings::ReadLanguage(store, true), "EnglishUS", "Language: only a comment: the old value");
    }

    // A partial [Display] and no blob: the defaults for the rest, nothing written.
    WriteFile(path, "[Display]\nWidth=800\nHeight=100\n");
    {
        settings::C_Store store(path);
        CheckEqual(setup_settings::ReadSetup(store, defaults, true, out), "", "Setup: no blob: nothing written");
        Check(out.width == 800 && out.height == 768, "Setup: a key out of its range: the default");
    }
    CheckEqual(ReadFile(path), "[Display]\nWidth=800\nHeight=100\n", "Setup: no blob: the file as it was");

    // A blob that is not the original's is not read.
    S_LS3DSetup wrong = blob;
    wrong.version = 0x0B;
    WriteFile(path, std::string("[") + kGame + "]\n" + settings::FormatLine({"LS3D_setup", settings::TYPE_BINARY, SetupBytes(wrong)}) + "\n");
    {
        settings::C_Store store(path);
        setup_settings::ReadSetup(store, defaults, true, out);
        Check(out.width == 1024, "Setup: a blob of another version: the defaults");
        CheckEqual(Value(store, "Display", "Width"), "<missing>", "Setup: a blob of another version: nothing written");
    }

    // HD2_SETTINGS=none: the blob is read, nothing is written.
    WriteFile(path, legacy);
    {
        settings::C_Store store(path);
        setup_settings::ReadSetup(store, defaults, false, out);
        Check(out.width == 1280 && out.fullscreen == 1, "Setup: not writing: the blob's values still");
        CheckEqual(setup_settings::ReadLanguage(store, false), "EnglishUS", "Language: not writing: the old value still");
    }
    CheckEqual(ReadFile(path), legacy, "Setup: not writing: the file as it was");
    std::remove(path.c_str());

    // The shim's calls refuse a null key (GameSpy's id asks with one when its key is missing).
    DWORD size = 0;
    Check(RegQueryValueExA(nullptr, "Crypt", nullptr, nullptr, nullptr, &size) == ERROR_FILE_NOT_FOUND, "Reg: a null key");
}

}  // namespace

int main(int argc, char **argv)
{
    std::string dir = argc > 1 ? argv[1] : ".";
    if (dir.back() != '/' && dir.back() != '\\')
        dir += user_data::kSeparator;
    // The game's store lives beside this executable: start without one.
    std::remove(user_data::Path(settings::kFileName).c_str());

    TestText();
    TestMerge(dir);
    TestTakeIn(dir);
    TestStore(dir);
    TestUserData();
#if !LS3D_POSIX
    TestNoRegistry(dir);
#endif
    TestSetup(dir);
    TestKeyTable();
    TestRegistryCalls();

    std::remove(user_data::Path(settings::kFileName).c_str());
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
