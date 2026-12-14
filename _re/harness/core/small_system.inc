// game/perf_timer.cpp, common/os_files.cpp and config_file.cpp: the counter's time and the period timers; the directories'
// calls and a tree deleted; the date text; settings files read, changed and written, the game's directory.
static_assert(offsetof(_finddata_t, name) == 0x14 && sizeof(tm) == 36, "the original C library's layouts");
void DateForTest(C_str **text, tm **time);
char *GameDirectoryForTest();

namespace H {
// The answers of the system: the same numbers on each side.
std::mt19937 g_answers;
uint32_t Answer(uint32_t n) { return uint32_t(g_answers()) % n; }

int64_t g_counter, g_frequency, g_counterStep;
const char *g_modulePath = "";
bool g_chdirFails;
int g_chdirs;
time_t g_now;
tm g_local;
std::vector<int> g_listings;   // the entries left of each open listing
void FillFound(_finddata_t *data)
{
    static const char *const NAMES[] = {".", "..", "...", "a", "b.txt", "..b", ".c", "dir"};
    std::memset(data, 0xCD, sizeof *data);
    const uint32_t n = Answer(8);
    std::strcpy(data->name, NAMES[n]);
    const bool directory = n < 2 || (g_listings.size() < 4 && Answer(2));
    data->attrib = (directory ? 0x10u : 0u) | (Answer(16) & 7) | (Answer(2) ? 0x20u : 0u);
}
}  // namespace H

BOOL WINAPI X_RemoveDirectoryA(const char *path)
{
    const BOOL ok = H::Answer(3) ? 5 : 0;
    H::Log("RemoveDirectoryA %s -> %d", path, ok);
    return ok;
}
BOOL WINAPI X_DeleteFileA(const char *path)
{
    const BOOL ok = H::Answer(3) ? 0x100 : 0;
    H::Log("DeleteFileA %s -> %d", path, ok);
    return ok;
}
BOOL WINAPI X_SetFileAttributesA(const char *path, DWORD attributes)
{
    const BOOL ok = H::Answer(3) ? 1 : 0;
    H::Log("SetFileAttributesA %s %lx -> %d", path, attributes, ok);
    return ok;
}
BOOL WINAPI X_MoveFileA(const char *from, const char *to)
{
    const BOOL ok = H::Answer(3) ? 1 : 0;
    H::Log("MoveFileA %s %s -> %d", from, to, ok);
    return ok;
}
DWORD WINAPI X_GetModuleFileNameA(HMODULE module, char *text, DWORD size)
{
    H::Log("GetModuleFileNameA %p %lu", static_cast<void *>(module), size);
    std::strcpy(text, H::g_modulePath);
    return DWORD(std::strlen(text));
}
BOOL WINAPI X_QueryPerformanceFrequency(LARGE_INTEGER *value)
{
    H::Log("QueryPerformanceFrequency");
    value->QuadPart = H::g_frequency;
    return TRUE;
}
BOOL WINAPI X_QueryPerformanceCounter(LARGE_INTEGER *value)
{
    H::Log("QueryPerformanceCounter");
    value->QuadPart = H::g_counter;
    H::g_counter += H::g_counterStep;
    return TRUE;
}
extern "C" {
FILE *X_fopen(const char *path, const char *mode)
{
    FILE *const file = reinterpret_cast<FILE *>(uintptr_t(H::Answer(2) * 0x1200));
    H::Log("fopen %s %s -> %p", path, mode, static_cast<void *>(file));
    return file;
}
int X_fclose(FILE *file)
{
    H::Log("fclose %p", static_cast<void *>(file));
    return 0;
}
int X_mkdir(const char *path)
{
    const int r = H::Answer(2) ? 0 : -1;
    H::Log("_mkdir %s -> %d", path, r);
    return r;
}
int X_chdir(const char *path)
{
    H::Log("_chdir %s -> %d", path, H::g_chdirFails ? -1 : 0);
    if (H::g_chdirFails)
        return -1;
    ++H::g_chdirs;
    return 0;
}
char *X_getcwd(char *text, int size)   // (not logged: the original asks again after entering, for nothing)
{
    std::snprintf(text, size_t(size), "C:\\cwd %d of %d", H::g_chdirs, size);
    return text;
}
intptr_t X_findfirst(const char *pattern, _finddata_t *data)
{
    const int count = int(H::Answer(6));
    H::Log("_findfirst %s: %d", pattern, count);
    if (count == 0)
        return -1;
    H::g_listings.push_back(count - 1);
    H::FillFound(data);
    return intptr_t(H::g_listings.size());
}
int X_findnext(intptr_t handle, _finddata_t *data)
{
    H::Log("_findnext %d", int(handle));
    if (H::g_listings.at(size_t(handle - 1))-- == 0)
        return -1;
    H::FillFound(data);
    return 0;
}
int X_findclose(intptr_t handle)
{
    H::Log("_findclose %d of %u", int(handle), unsigned(H::g_listings.size()));
    H::g_listings.pop_back();
    return 0;
}
time_t X_time(time_t *at)
{
    if (at)
        *at = H::g_now;
    return H::g_now;
}
tm *X_localtime(const time_t *at)
{
    H::Log("localtime %d", int(*at));
    return &H::g_local;
}
}

namespace H {
int __cdecl MySscanf(const char *text, const char *format, char *word) { return std::sscanf(text, format, word); }
long __cdecl MyStrtol(const char *text, char **end, int base) { return std::strtol(text, end, base); }

void SystemSetUp()
{
    PatchImport(0x0080f078, Fn(X_RemoveDirectoryA));
    PatchImport(0x0080f08c, Fn(X_DeleteFileA));
    PatchImport(0x0080f080, Fn(X_SetFileAttributesA));
    PatchImport(0x0080f084, Fn(X_MoveFileA));
    PatchImport(0x0080f18c, Fn(X_GetModuleFileNameA));
    PatchImport(0x0080f1c4, Fn(X_QueryPerformanceFrequency));
    PatchImport(0x0080f1c8, Fn(X_QueryPerformanceCounter));
    RedirectOriginal(0x007e7092, Fn(X_fopen));
    RedirectOriginal(0x007e6ecd, Fn(X_fclose));
    RedirectOriginal(0x007e8184, Fn(X_mkdir));
    RedirectOriginal(0x007e81b0, Fn(X_chdir));
    RedirectOriginal(0x007e751e, Fn(X_getcwd));
    RedirectOriginal(0x007e8236, Fn(X_findfirst));
    RedirectOriginal(0x007e8303, Fn(X_findnext));
    RedirectOriginal(0x007e83cb, Fn(X_findclose));
    RedirectOriginal(0x007e767a, Fn(X_time));
    RedirectOriginal(0x007e844f, Fn(X_localtime));
    RedirectOriginal(0x007e604c, Fn(MySscanf));
    RedirectOriginal(0x007e7b35, Fn(MyStrtol));
}

void PerfTimers()
{
    const int64_t frequency = Pick<int64_t>({1, 1000, 1193182, 3579545, 10000000, 10000000, 2793000000LL});
    const int64_t base = int64_t(U32()) * I(0, 4000);
    const int64_t from = base + (P(0.05) ? -int64_t(I(0, 100000)) : int64_t(double(frequency) * (P(0.3) ? F(0, 2000000) : F(0, 60))));
    const int ops = I(1, 6), period = P(0.1) ? -I(1, 50) : I(0, 400);
    const bool init = g_round > 0;   // (the first round: the values both start with)
    int op[6];
    int64_t step[6];
    for (int k = 0; k < 6; ++k) {
        op[k] = I(0, 4);
        step[k] = g_round == 0 ? I(0, 3) : int64_t(double(frequency) * (P(0.2) ? 0.0 : P(0.5) ? period / 1000.0 : F(0, 0.6f)));
    }
    RunSides("PerfTimers", [&] {
        g_frequency = frequency;
        g_counter = base;
        g_counterStep = 0;
    }, [&] {
        if (init)
            g_side ? InitPerfTime() : OriginalAt<void(__cdecl *)()>(0x00748da0)();
        g_counter = g_round == 0 ? 1000 : from;
        int timer[3] = {77, 77, 77};
        static_assert(sizeof(S_PerfTimer) == 12, "S_PerfTimer");
        const bool withPeriod = (period & 1) != 0;
        if (withPeriod)
            g_side ? void(new (timer) S_PerfTimer(period)) : void(This<void *>(0x0073ee40, timer, period));
        else
            g_side ? void(new (timer) S_PerfTimer) : void(This<void *>(0x0073ee20, timer));
        if (!withPeriod)
            timer[1] = period;
        Log("made %d %d %d", timer[0], timer[1], timer[2] & 0xFF);
        S_PerfTimer *const port = reinterpret_cast<S_PerfTimer *>(timer);
        for (int k = 0; k < ops; ++k) {
            g_counterStep = step[k];
            if (op[k] == 0)
                g_side ? port->Start() : This<void>(0x0073ee90, timer);
            else if (op[k] == 1)
                Log("time %s", std::to_string(g_side ? GetPerfTimeMs() : OriginalAt<int64_t(__cdecl *)()>(0x00748dc0)()).c_str());
            else
                Log("fire %d", g_side ? port->Fire() : This<bool>(0x0073ee60, timer));
            Log("now %d %d %d", timer[0], timer[1], timer[2] & 0xFF);
        }
    });
    CHECK(S_PerfTimer().period == 0, "a default timer's period");
}

void Directories()
{
    const int op = I(0, 10);
    const unsigned seed = U32();
    const DWORD attributes = U32() & 0xFF;
    const char *const a = Pick({"x", "saves\\a b", ""}), *const b = Pick({"y", "c.d"});
    const int size = I(20, 60);
    const bool fails = op != 0 && P(0.3);
    RunSides("Directories", [&] {
        g_answers.seed(seed);
        g_listings.clear();
        g_chdirs = 0;
        g_chdirFails = fails;
    }, [&] {
        char text[64] = "";
        _finddata_t found;
        switch (op) {
        case 0: Log("-> %d", g_side ? DeleteDirectoryTree(a) : Fast<bool>(0x006e9170, a)); break;
        case 1: Log("-> %d", g_side ? FileExists(a) : Fast<bool>(0x006edc30, a)); break;
        case 2: Log("-> %d", g_side ? MakeDirectory(a) : Fast<int>(0x006edc60, a)); break;
        case 3: Log("-> %d", g_side ? ChangeDirectory(a) : Fast<int>(0x006edc70, a)); break;
        case 4: Log("-> %s", g_side ? GetCurrentDir(text, size) : Fast<char *>(0x006edc80, &text[0], size)); break;
        case 5: Log("-> %d", g_side ? RenameFile(a, b) : Fast<bool>(0x006edc90, a, b)); break;
        case 6: Log("-> %d", g_side ? RemoveDir(a) : Fast<bool>(0x006edca0, a)); break;
        case 7: Log("-> %d", g_side ? DeleteFileAt(a) : Fast<bool>(0x006edcb0, a)); break;
        case 8: Log("-> %d", g_side ? SetAttributes(a, attributes) : Fast<bool>(0x006edcc0, a, attributes)); break;
        default: {
            const intptr_t handle = g_side ? FileFindFirst(a, &found) : Fast<intptr_t>(0x006edcd0, a, &found);
            if (handle == -1)
                break;
            Log("found %s %x", found.name, found.attrib);
            const int next = g_side ? FileFindNext(handle, &found) : Fast<int>(0x006edce0, handle, &found);
            Log("next %d %s", next, found.name);
            g_side ? FileFindClose(handle) : Fast<void>(0x006edcf0, handle);
        }
        }
        Log("listings %u chdirs %d", unsigned(g_listings.size()), g_chdirs);
    });
    // The port's fix: a directory not entered.
    g_case = "Directories, fix";
    g_log.clear();
    g_chdirFails = true;
    CHECK(!DeleteDirectoryTree("x") && g_log.size() == 1, "%u calls after a directory not entered", unsigned(g_log.size()));
    g_chdirFails = false;
}

void Dates()
{
    const bool again = P(0.1);
    const int calls = I(1, 4);
    tm times[4];
    bool forFile[4];
    for (int k = 0; k < 4; ++k) {
        tm &t = times[k];
        if (k > 0 && P(0.4)) {
            t = times[k - 1];
            t.tm_sec = I(0, 59);
            t.tm_mday = I(1, 31);
            if (P(0.5))
                (P(0.5) ? t.tm_hour : t.tm_min) = I(0, 3);
        } else {
            t = tm{};
            t.tm_sec = I(0, 59);
            t.tm_min = P(0.3) ? 0 : I(0, 59);
            t.tm_hour = P(0.3) ? 0 : I(0, 23);
            t.tm_mday = I(1, 31);
            t.tm_mon = I(0, 11);
            t.tm_year = I(90, 140);
        }
        forFile[k] = P(0.5);
    }
    RunSides("Dates", [&] {
        if (!again)   // (else what the last round left, the same on both sides)
            return;
        C_str *text;
        tm *time;
        DateForTest(&text, &time);
        if (g_side) {
            *text = C_str();
            *time = tm{};
        } else {
            *OriginalAt<void **>(0x008cb444) = nullptr;
            *OriginalAt<tm *>(0x008cb44c) = tm{};
        }
    }, [&] {
        for (int k = 0; k < calls; ++k) {
            g_now = 1000 + k;
            g_local = times[k];
            const char *text = nullptr;
            const bool made = g_side ? GetDateString(&text, forFile[k]) : Fast<bool>(0x006edd30, &text, forFile[k]);
            Log("%d '%s'", made, text);
        }
    });
}

std::string SettingsLine()
{
    static const char *const KEYS[] = {"LASTSAVE", "LASTSAVETEXT", "A", "key", "Key", "SAVE"};
    static const char *const VALUES[] = {"12", "-7", "", " 5", "5 x", "5x", "x", "=3", "+8", "99999999999", "-99999999999", "0000000000000000012",
                                         "123456789012345x", "0x10", "\t44", "1234567890123456789", "some text = more"};
    return std::string(Pick(KEYS)) + (P(0.1) ? " " : "") + "=" + Pick(VALUES);
}
// (The original copies a line into a static buffer; the server's has 176 bytes before the date string, which a longer
// line would overwrite. The client has room there.)
#ifdef HD2_DEDICATED
constexpr int LONGEST = 169;
#else
constexpr int LONGEST = 300;
#endif
void Settings()
{
    std::string file;
    for (int n = I(0, 6); n > 0; --n) {
        file += P(0.1) ? std::string(size_t(I(0, LONGEST)), 'q') + "=1" : P(0.1) ? "" : SettingsLine();
        file += Pick({"\r\n", "\n", "\r", "\r\n\r\n", "\n\n\r"});
    }
    if (P(0.4))
        file += SettingsLine();
    if (P(0.05))
        file += std::string("\nN=\0L=4", 7);   // (a 0 within the line)
    const bool present = P(0.9), cut = P(0.05);
    const int writes = P(0.2) ? I(0, 9) : P(0.05) ? -2 : -1, ops = I(1, 6);
    int op[6];
    std::string key[6], value[6];
    for (int k = 0; k < 6; ++k) {
        op[k] = I(0, 5);
        key[k] = Pick({"LASTSAVE", "LASTSAVETEXT", "A", "key", "Key", "SAVE", "none", "q", "=", "N"});
        value[k] = Pick({"1", "", "two words", "x=y", "0123456789012345678"});
    }
    const char *const name = Pick({"game.cfg", "profile.pr"});
    const bool named = P(0.95);
    const char *const module = Pick({"C:\\Games\\HD2\\hd2.exe", "hd2.exe", "D:\\hd2.exe"});
    const bool again = P(0.3), fails = P(0.3);
    const char *const none = nullptr;
    const char *const dir[3] = {Pick({none, "Saves", "", "Player Profiles"}), Pick({none, "b%d", "x"}), Pick({none, "c", "d\\e"})};
    RunSides("Settings", [&] {
        ResetFiles();
        g_files.clear();
        if (present)
            g_files[name] = file;
        g_files[""] = "E=5";
        g_modulePath = module;
        g_chdirFails = fails;
        if (again)
            (g_side ? GameDirectoryForTest() : OriginalAt<char *>(0x008ca4d0))[0] = 0;
    }, [&] {
        uint32_t original[4] = {};
        C_ConfigFile port;
        const auto fileName = [&] {   // (by value: the original releases it)
            C_str text(named ? name : "");
            void *const rep = At<void *>(&text, 0);
            if (rep)
                ++*static_cast<int *>(rep);
            return rep;
        };
        const auto logLines = [&] {
            const std::vector<const char *> lines = OrigVector<const char *>(original);
            const size_t count = g_side ? port.m_lines.size() : lines.size();
            Log("%u lines", unsigned(count));
            for (size_t k = 0; k < count; ++k) {
                const char *const text = g_side ? port.m_lines[k].c_str() : CStr(&lines[k]);
                Log(" %u '%s'", g_side ? unsigned(port.m_lines[k].Size()) : lines[k] ? At<unsigned>(lines[k], 4) : 0u, text);
            }
        };
        const auto load = [&] {
            g_readCut = cut ? 1 : 0;
            Log("load %d", g_side ? port.Load(named ? name : "") : This<bool>(0x006e9600, original, fileName()));
            g_readCut = 0;
            logLines();
        };
        const auto getString = [&](const char *k, char *text, int size) {
            return g_side ? port.GetString(k, text, size) : Fast<bool>(0x006e9e40, static_cast<void *>(original), k, text);
        };
        load();
        for (int k = 0; k < ops; ++k) {
            const char *const kk = key[k].c_str(), *const vv = value[k].c_str();
            char text[1100] = "unset";
            Log("op %d %s", op[k], kk);
            switch (op[k]) {
            case 0:
                Log("set %d", g_side ? port.SetString(kk, vv) : Fast<bool>(0x006e9a60, static_cast<void *>(original), kk, vv));
                logLines();
                break;
            case 1:
            case 2: {
                // (Not a value without a word, or with one past the original's buffer.)
                int number = 4321;
                char word[1100] = "";
                if (getString(kk, text, sizeof text) && (std::sscanf(text, "%s", word) != 1 || std::strlen(word) > 19))
                    break;
                const bool got = g_side ? port.GetInt(kk, &number) : Fast<bool>(0x006e9cf0, static_cast<void *>(original), kk, &number);
                Log("int %d %d", got, number);
                break;
            }
            case 3: {
                const bool got = getString(kk, text, sizeof text);
                Log("string %d '%s'", got, text);
                break;
            }
            case 4:
                g_writesLeft = writes;
                Log("save %d", g_side ? port.Save(named ? name : "") : This<bool>(0x006e9880, original, fileName()));
                g_writesLeft = -1;
                LogFile(named ? name : "");
                break;
            case 5:
                load();
                break;
            }
        }
        Log("directory %s", g_side ? GetGameDirectory() : OriginalAt<const char *(__cdecl *)()>(0x006e92a0)());
        Log("enter %d", g_side ? SetWorkingDirectory(dir[0], dir[1], dir[2]) : Fast<bool>(0x006e92e0, dir[0], dir[1], dir[2]));
        Log("open files %u", unsigned(g_openFiles.size()));
    });
    g_chdirFails = false;
    // The port's fixes: a matching line without '=', a long line, a short buffer, an empty value, a long word.
    g_case = "Settings, fixes";
    C_ConfigFile config;
    config.m_lines.push_back("plain");
    config.m_lines.push_back(("long=" + std::string(3000, 'z')).c_str());
    config.m_lines.push_back("empty=");
    config.m_lines.push_back("word=1234567890123456789x");
    char text[2000];
    int number = 9;
    CHECK(!config.GetInt("plain", &number) && !config.GetString("plain", text, 10) && number == 9, "a line without '='");
    CHECK(config.GetString("long", text, sizeof text) && std::strlen(text) == 1023 - 5, "a long line: %u", unsigned(std::strlen(text)));
    std::memset(text, 'x', sizeof text);
    CHECK(config.GetString("long", text, 10) && std::strlen(text) == 9 && text[8] == 'z', "a short buffer");
    CHECK(config.GetInt("empty", &number) && number == 0, "an empty value: %d", number);
    CHECK(config.GetInt("word", &number) && number == 0x7FFFFFFF, "a long word: %d", number);
}
}  // namespace H
