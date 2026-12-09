// common/color.cpp and game/car_tables.cpp.
S_MaterialDef *g_materials;
uint32_t g_materialCount;

namespace H {
void Colors()
{
    for (int k = 0; k < 20; ++k) {
        float in[3], out[2][3];
        const bool wide = P(0.1);
        for (float &v : in)
            v = P(0.2) ? Pick({0.0f, 1.0f, 0.5f}) : wide ? F(-2, 3) : F(0, 1);
        if (P(0.2))
            in[I(0, 2)] = in[I(0, 2)];
        g_case = "RgbToHsv";
        std::fill(&out[0][0], &out[0][0] + 6, 7.0f);
        Fast<void>(0x006e9fe0, &in[0], &out[0][0]);
        RgbToHsv(in, out[1]);
        const bool gray = in[0] == in[1] && in[1] == in[2] && in[0] != 0.0f;
        CHECK(!gray || out[1][0] == 0.0f, "a gray's hue %g", out[1][0]);
        for (int i = gray ? 1 : 0; i < 3; ++i)
            CHECK(Bits(out[0][i]) == Bits(out[1][i]), "%g %g %g: %d: %.9g / %.9g", in[0], in[1], in[2], i, out[0][i], out[1][i]);
        g_case = "HsvToRgb";
        in[0] = P(0.2) ? Pick({-1.0f, 0.0f, 60.0f, 120.0f, 180.0f, 240.0f, 300.0f, 360.0f, -1e-9f}) : F(-70, 430);
        Fast<void>(0x006ea100, &in[0], &out[0][0]);
        HsvToRgb(in, out[1]);
        for (int i = 0; i < 3; ++i)
            CHECK(Bits(out[0][i]) == Bits(out[1][i]), "%g %g %g: %d: %.9g / %.9g", in[0], in[1], in[2], i, out[0][i], out[1][i]);
    }
}

void LogTyres()
{
    const std::vector<S_TyreType> types = g_side ? g_tyreTypes : OrigVector<S_TyreType>(OriginalAt<void *>(0x0089c174));
    for (const S_TyreType &t : types) {
        Log("type %d %s table %d", t.id, Hex(std::string(t.name, sizeof t.name)).c_str(), t.surfaces != nullptr);
        if (!t.surfaces)
            continue;
        for (const S_TyreSurface &s : g_side ? *t.surfaces : OrigVector<S_TyreSurface>(t.surfaces))
            Log(" %s", Hex(Bytes(s)).c_str());
    }
}
std::string TyreType(int entries, int least, int most)
{
    std::string name = Pick({"offroad", "pasy", "LKW offroad"});
    name.resize(0x20, P(0.5) ? '\0' : 'x');
    std::string s = Bytes(I(0, 500)) + name + Bytes(I(0, 9)) + Bytes(entries);
    for (; entries > 0; --entries) {
        const int size = I(least, most);
        std::string values;
        for (int k = 0; k < size; k += 4)
            values += Bytes(P(0.1) ? 0.0f : F(-90, 90));
        s += Bytes(I(0, 99)) + Bytes(size) + values.substr(0, size_t(size));
    }
    return s;
}
void Tyres()
{
    const int count = I(0, 4);
    std::string file = Bytes(P(0.9) ? 1 : I(0, 3)) + Bytes(count);
    for (int k = 0; k < count; ++k)
        file += TyreType(I(1, 5), 48, 70);
    const bool present = P(0.9), twice = P(0.3), freed = P(0.3);
    const auto load = [] { return g_side ? LoadTyres() : OriginalAt<bool(__cdecl *)()>(0x004d6900)(); };
    RunSides("Tyres", [&] {
        ResetFiles();
        g_files.clear();
        if (present)
            g_files["tables\\tyres.bin"] = file;
    }, [&] {
        Log("loaded %d", load());
        LogTyres();
        if (twice)
            Log("loaded %d", load());
        if (freed)
            g_side ? FreeTyres() : OriginalAt<void(__cdecl *)()>(0x004eccd0)();
        LogTyres();
        Log("open files %u", unsigned(g_openFiles.size()));
    });
    // The port's fixes: a type without a table, values fewer than 12.
    g_case = "Tyres, fixes";
    g_files["tables\\tyres.bin"] = Bytes(1) + Bytes(2) + TyreType(0, 0, 0) + TyreType(1, 8, 8);
    CHECK(LoadTyres() && g_tyreTypes.size() == 3 && g_tyreTypes[1].surfaces && g_tyreTypes[1].surfaces->empty() && g_tyreTypes[2].surfaces->size() == 1 &&
              g_tyreTypes[2].surfaces->front().unknown30 == 0.0f && g_tyreTypes[2].surfaces->front().unknown0C == 0.0f,
          "a type without a table, a short one");
    // (Files cut off: the port's values start at 0.)
    g_files["tables\\tyres.bin"] = "";
    CHECK(!LoadTyres() && g_tyreTypes.size() == 1, "an empty file");
    g_files["tables\\tyres.bin"] = Bytes(1);
    CHECK(LoadTyres() && g_tyreTypes.size() == 1, "a file without a count");
    g_files["tables\\tyres.bin"] = Bytes(1) + Bytes(1);
    CHECK(LoadTyres() && g_tyreTypes.size() == 2 && g_tyreTypes[1].surfaces->empty(), "a file without its type");
    FreeTyres();
}

constexpr int MATERIALS = 300;
alignas(16) uint8_t g_materialData[MATERIALS][0x100];
void Surfaces()
{
    static_assert(sizeof(S_MaterialDef) == 0x100 && sizeof(S_CarSurface) == 0x30, "the tables' layouts");
    if (g_round % 10)
        return;
    for (uint8_t *const m : {g_materialData[0]})
        for (int i = 0; i < MATERIALS; ++i)
            for (uint32_t o = 0xD8; o < 0x100; o += 4) {
                if (o >= 0xF4)
                    Put(m + i * 0x100, o, I(-40, 40));
                else
                    Put(m + i * 0x100, o, P(0.2) ? Pick({0.0f, 1.0f, 2.0f, 0.2f}) : o == 0xF0 ? F(-0.1f, 0.3f) : F(-0.5f, 2.5f));
            }
    const uint32_t count = P(0.2) ? 0 : P(0.3) ? 256 : uint32_t(I(1, 256));
    const int start = I(0, 999);
    const bool clear = P(0.2);
    g_materials = reinterpret_cast<S_MaterialDef *>(g_materialData);
    g_materialCount = count;
    *OriginalAt<void **>(0x0097b9b4) = g_materialData;
    *OriginalAt<uint32_t *>(0x0097b9b8) = count;
    RunSides("Surfaces", [&] {
        int *const table = g_side ? g_carSurfaceOfMaterial : OriginalAt<int *>(0x0089bd60);
        std::fill(table, table + 256, start);
    }, [&] {
        Log("made %d", g_side ? InitCarSurfaces() : OriginalAt<bool(__cdecl *)()>(0x004d57a0)());
        if (clear)
            g_side ? ClearCarSurfaces() : OriginalAt<void(__cdecl *)()>(0x004ecde0)();
        for (const S_CarSurface &s : g_side ? g_carSurfaces : OrigVector<S_CarSurface>(OriginalAt<void *>(0x0089c160)))
            Log(" %s", Hex(Bytes(s).substr(0, 0x2E)).c_str());
        const int *const table = g_side ? g_carSurfaceOfMaterial : OriginalAt<int *>(0x0089bd60);
        for (int i = 0; i < 256; ++i)
            Log("material %d: %d", i, table[i]);
    });
    g_case = "Surfaces, fix";
    g_materialCount = MATERIALS;
    CHECK(InitCarSurfaces() && g_carSurfaces.size() == size_t(MATERIALS) && g_carSurfaceOfMaterial[255] == 255, "%d materials", MATERIALS);
}
}  // namespace H
