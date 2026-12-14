// game/sound_table.cpp: a table made, files loaded (and loaded again), the dubbing lengths, cleared, ended; the sounds of
// the samples released (the port's ReleaseSounds and GetGroup are inline in the original's callers: checked apart).
namespace H {
alignas(16) uint8_t g_origTable[0x40];
int g_soundsReleased;
void *g_soundVt[64], *g_soundObject[40];
uint32_t __stdcall SoundRelease(void *s)
{
    ++g_soundsReleased;
    Log("sound %d Release", int(static_cast<void **>(s) - g_soundObject));
    return 0;
}

// The original's vectors of pointers: { data, capacity, count, grow }.
template <class T> int Count(const void *owner, uint32_t at) { return At<int>(owner, at + 8); }
void *Item(const void *owner, uint32_t at, int i) { return At<void **>(owner, at)[i]; }

// Every field of a table, the original's or the port's; sounds put into the samples when `fill`.
void LogTable(void *table, bool fill)
{
    const C_SoundTable *const port = static_cast<C_SoundTable *>(table);
    const int chapters = g_side ? port->NumChapters() : Count<void>(table, 4);
    Log("table loaded %d, %d chapters", At<bool>(table, 0), chapters);
    int sounds = 0;
    for (int c = 0; c < chapters; ++c) {
        void *const chapter = g_side ? port->GetChapter(c) : Item(table, 4, c);
        const int groups = g_side ? int(port->GetChapter(c)->groups.size()) : Count<void>(chapter, 4);
        Log(" chapter %d '%s', %d groups", c, CStr(chapter), groups);
        for (int g = 0; g < groups; ++g) {
            void *const group = g_side ? port->GetChapter(c)->groups[size_t(g)] : Item(chapter, 4, g);
            const int samples = g_side ? int(static_cast<S_SoundGroup *>(group)->samples.size()) : Count<void>(group, 4);
            Log("  group %d '%s' always %d, %d samples", g, CStr(group),
                (g_side ? static_cast<S_SoundGroup *>(group)->alwaysAudible : At<uint8_t>(group, 0x14) != 0), samples);
            for (int s = 0; s < samples; ++s) {
                void *const sample = g_side ? static_cast<S_SoundGroup *>(group)->samples[size_t(s)] : Item(group, 4, s);
                Log("   sample '%s' %d %x %x %x %x %x master %d", CStr(sample), At<int>(sample, 4), At<int>(sample, 8),
                    At<int>(sample, 0xC), At<int>(sample, 0x10), At<int>(sample, 0x14), At<int>(sample, 0x18),
                    At<void *>(sample, 0x1C) != nullptr);
                if (!fill || At<void *>(sample, 0x1C) || sounds + 4 > 40)
                    continue;
                if (sounds % 3 != 2)
                    Put(sample, 0x1C, &g_soundObject[sounds]);
                ++sounds;
                const int pool = (sounds * 7) % 4;   // (one of them null now and then)
                for (int k = 0; k < pool; ++k) {
                    void *const sound = k == 1 ? nullptr : &g_soundObject[sounds++];
                    if (g_side) {
                        static_cast<S_SoundSample *>(sample)->pool.push_back(static_cast<I3D_sound *>(sound));
                        continue;
                    }
                    void **list = At<void **>(sample, 0x24);
                    if (!list) {
                        list = static_cast<void **>(std::malloc(sizeof(void *) * 32));
                        Put(sample, 0x24, list);
                        Put(sample, 0x28, list);
                        Put(sample, 0x2C, list + 32);
                    }
                    void **end = At<void **>(sample, 0x28);
                    *end = sound;
                    Put(sample, 0x28, end + 1);
                }
            }
        }
    }
}
static_assert(offsetof(S_SoundSample, master) == 0x1C && offsetof(S_SoundSample, unknown18) == 0x18, "samples as the original's");

const char *const SOUND_NAMES[] = {"", "a", "shot_01", "Steps on gravel", "x%dy"};
std::string NameData() { return Text(P(0.02) ? std::string(size_t(I(900, 998)), 'n') : std::string(Pick(SOUND_NAMES))) + (P(0.1) ? RandomBytes(3) : ""); }
// A cut-off header, at a file's end only (`last`, one in a file), never after a name or as the first child.
bool g_cut;
std::string Cut(const std::string &body, bool last, bool afterName)
{
    if (!last || body.empty() || afterName || g_cut || !P(0.3))
        return "";
    g_cut = true;
    return RandomBytes(I(1, 5));
}
std::string SampleData(bool last)
{
    std::string body;
    bool name = false, read[6] = {};
    for (int n = I(0, 7); n > 0; --n) {
        const int kind = I(0, 6);
        name = kind == 6;
        if (P(0.01)) {
            body += Chunk(I(0, 0xFFFF), RandomBytes(I(0, 4)));   // (unknown: the load stops)
            name = true;
        } else if (name) {
            body += Chunk(0x578, NameData());
        } else {
            const int id[6] = {0x582, 0x58C, 0x596, 0x5A0, 0x5AA, 0x5BE};
            const bool brief = read[kind] && P(0.1);   // (short: the last value kept)
            body += Chunk(id[kind], RandomBytes(brief ? I(0, 3) : P(0.1) ? I(5, 9) : 4));
            read[kind] = true;
        }
    }
    return body + Cut(body, last, name);
}
std::string GroupData(bool last)
{
    std::string body;
    bool name = false;
    const int count = I(0, 4);
    for (int n = count; n > 0; --n) {
        const int kind = P(0.01) ? 3 : I(0, 2);
        name = kind == 0 || kind == 3;
        if (kind == 0)
            body += Chunk(0x4BA, NameData());
        else if (kind == 1)
            body += Chunk(0x514, SampleData(last && n == 1));
        else if (kind == 2)
            body += Chunk(0x51E, P(0.1) ? "" : RandomBytes(I(1, 2)).replace(0, 1, 1, char(I(0, 2))));
        else
            body += Chunk(I(0, 0xFFFF), "");
    }
    return body + Cut(body, last, name);
}
std::string ChapterData(bool last)
{
    std::string body;
    bool name = false;
    for (int n = I(0, 4); n > 0; --n) {
        const int kind = P(0.05) ? 3 : I(0, 2);
        name = kind == 0;
        if (kind == 0)
            body += Chunk(0x456, NameData());
        else if (kind == 3)
            body += Chunk(I(0, 0x400), RandomBytes(I(0, 9)));
        else
            body += Chunk(0x4B0, GroupData(last && n == 1));
    }
    return body + Cut(body, last, name);
}
std::string TableFile()
{
    g_cut = false;
    if (P(0.05))
        return RandomBytes(I(0, 5));
    std::string body;
    const int count = P(0.05) ? I(13, 18) : I(0, 5);
    for (int n = count; n > 0; --n) {
        if (P(0.3)) {
            std::string list;
            for (int k = I(0, 5); k > 0; --k)
                list += Bytes(I(-3, 12)) + Bytes(P(0.3) ? I(95, 105) : I(-10, 4000));
            body += Chunk(0x41A, list);
        } else if (P(0.1)) {
            body += Chunk(I(0, 0x400), RandomBytes(I(0, 9)));
        } else {
            body += Chunk(0x44C, ChapterData(n == 1));
        }
    }
    return Chunk(P(0.95) ? 1000 : I(0, 2000), body + Cut(body, true, false));
}

void SoundsSetUp()
{
    for (void *&s : g_soundVt)
        s = reinterpret_cast<void *>(F_Other);
    g_soundVt[0] = reinterpret_cast<void *>(SoundRelease);
    for (void *&s : g_soundObject)
        s = g_soundVt;
    // The lengths' map: its static constructor (the nil node).
    OriginalAt<void(__cdecl *)()>(0x00439040)();
}

void Sounds()
{
    g_files.erase("Tables\\IngameSounds.def");
    g_files.erase("Tables\\IngameSounds.dat");
    const int ops = I(1, 5);
    int op[5], ids[5];
    std::string def[5], dat[5];
    for (int k = 0; k < ops; ++k) {
        op[k] = I(0, 9);
        ids[k] = I(-4, 13);
        def[k] = P(0.5) ? TableFile() : "none";
        dat[k] = P(0.8) ? TableFile() : "none";
    }
    static C_SoundTable *port;
    RunSides("Sounds", [] { ResetFiles(); }, [&] {
        std::memset(g_origTable, 0, sizeof g_origTable);
        void *table = g_origTable;
        if (g_side)
            table = port = new C_SoundTable;
        else
            This<void *>(0x004394d0, table);
        LogTable(table, false);
        for (int k = 0; k < ops; ++k) {
            Log("op %d", op[k]);
            if (op[k] < 5) {
                def[k] == "none" ? void(g_files.erase("Tables\\IngameSounds.def")) : void(g_files["Tables\\IngameSounds.def"] = def[k]);
                dat[k] == "none" ? void(g_files.erase("Tables\\IngameSounds.dat")) : void(g_files["Tables\\IngameSounds.dat"] = dat[k]);
                const bool reload = op[k] < 3;
                Log("-> %d", g_side ? port->Load(reload) : This<bool, bool>(0x00439080, table, reload));
                LogTable(table, true);
            } else if (op[k] < 9) {
                Log("length of %d: %d", ids[k], g_side ? port->GetDubbingSampleSize(ids[k]) : This<int, int>(0x00439a10, table, ids[k]));
            } else {
                g_side ? port->Clear() : This<void>(0x004398b0, table);
                LogTable(table, false);
            }
        }
        for (int id = -4; id < 14; ++id)
            Log("length of %d: %d", id, g_side ? port->GetDubbingSampleSize(id) : This<int, int>(0x00439a10, table, id));
        if (g_side)
            delete port;
        else
            This<void>(0x00439770, table);
    });

    g_case = "Sounds, inline";
    ResetFiles();
    g_files["Tables\\IngameSounds.def"] = TableFile();
    g_side = 1;
    {
        C_SoundTable table;
        table.Load();
        g_log.clear();
        LogTable(&table, true);
        for (int c = -1; c <= table.NumChapters(); ++c) {
            const bool chapter = c >= 0 && c < table.NumChapters();
            const int groups = chapter ? int(table.m_chapters[size_t(c)]->groups.size()) : 2;
            for (int g = -1; g <= groups; ++g) {
                S_SoundGroup *const want = chapter && g >= 0 && g < groups ? table.m_chapters[size_t(c)]->groups[size_t(g)] : nullptr;
                CHECK(table.GetGroup(c, g) == want, "group %d %d", c, g);
            }
        }
        // (The sounds put there by LogTable, counted from its samples.)
        std::vector<int> want;
        for (size_t c = table.m_chapters.size(); c-- > 0;)
            for (size_t g = table.m_chapters[c]->groups.size(); g-- > 0;)
                for (size_t s = table.m_chapters[c]->groups[g]->samples.size(); s-- > 0;) {
                    const S_SoundSample *sample = table.m_chapters[c]->groups[g]->samples[s];
                    const auto add = [&](void *o) {
                        if (o)
                            want.push_back(int(static_cast<void **>(o) - g_soundObject));
                    };
                    add(sample->master);
                    for (size_t p = sample->pool.size(); p-- > 0;)
                        add(sample->pool[p]);
                }
        g_log.clear();
        table.ReleaseSounds();
        CHECK(g_log.size() == want.size(), "%u sounds released of %u", unsigned(g_log.size()), unsigned(want.size()));
        for (size_t k = 0; k < std::min(g_log.size(), want.size()); ++k)
            CHECK(g_log[k] == "sound " + std::to_string(want[k]) + " Release", "%s, not %d", g_log[k].c_str(), want[k]);
        g_log.clear();
        table.ReleaseSounds();
        CHECK(g_log.empty(), "released twice");
    }
    g_side = 0;
}
}  // namespace H
