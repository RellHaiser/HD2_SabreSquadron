// Test of the level collision loader's two paths (game/collision.cpp, game/collision_file.cpp), run by
// test_collision.py on the game's own tree.klz files.
//
//   test_collision extract <rw_data.dll> <game folder> <names file> <output folder>
//       (32-bit Windows) mounts the game's archives as the game does and writes each file named in the
//       names file (one per line) to the output folder, as <mission>.klz.
//   test_collision dump <file.klz> <output> [reference]
//       writes the mesh of the file as text: every value of the header, the tables and the cells, pointers
//       as the table and index they point at. With `reference` (32-bit builds only) the mesh is the
//       original's: the block read in place and relocated as C_CollisionWorld::Load does in a 32-bit
//       build; without, UnpackCollisionMesh's. Frames and triangle vertices keep their file values in both
//       (Load resolves them with the scene's frames), so the two texts must be the same, and the same in a
//       32-bit and a 64-bit build.
#include "game/collision_file.h"

#include <malloc.h>

#include <cinttypes>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "ls3d/layout.h"

#if defined(_WIN32) && LS3D_ABI32
#define TEST_EXTRACT 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../../rw_data/include/rw_data.h"
#else
#define TEST_EXTRACT 0
#endif

namespace {

struct S_FileHeader {                                       // collision.cpp's S_CollisionFileHeader
    uint32_t magic;
    uint32_t version;
    int32_t frameBlockEnd;
    int32_t numFrames;
    uint32_t unknown10;
    uint32_t unknown14;
};

bool ReadFile(const char *path, std::vector<uint8_t> &data)
{
    FILE *f = std::fopen(path, "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    data.resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    const bool ok = std::fread(data.data(), 1, data.size(), f) == data.size();
    std::fclose(f);
    return ok;
}

// ---- the text

class C_Dump {
public:
    explicit C_Dump(const S_CollisionMesh &mesh) : m_mesh(mesh) {}

    void Line(const char *format, ...)
    {
        char buffer[512];
        va_list args;
        va_start(args, format);
        std::vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
        m_text += buffer;
    }
    void Float(float value)
    {
        uint32_t bits;
        std::memcpy(&bits, &value, 4);
        Line(" %08x", bits);
    }
    void Floats(const float *values, size_t count)
    {
        for (size_t i = 0; i < count; ++i)
            Float(values[i]);
    }
    void Vector(const S_vector &v) { Floats(&v.x, 3); }
    void Vector4(const S_vector4 &v) { Floats(&v.x, 4); }
    void Matrix(const S_matrix &m) { Floats(&m.m[0][0], 16); }
    void Bytes(const void *data, size_t size)
    {
        Line(" ");
        for (size_t i = 0; i < size; ++i)
            Line("%02x", static_cast<const uint8_t *>(data)[i]);
    }
    void Value(const void *p) { Line(" %" PRIxPTR, reinterpret_cast<uintptr_t>(p)); }

    // A pointer as the table and index it points at.
    void Ref(const void *p)
    {
        if (!p) {
            Line(" null");
            return;
        }
        const S_CollisionMesh &m = m_mesh;
        if (Find(p, "T", m.triangles, m.numTriangles) || Find(p, "B", m.boxes, m.numBoxes) ||
            Find(p, "A", m.aabbs, m.numAabbs) || Find(p, "S", m.spheres, m.numSpheres) ||
            Find(p, "R", m.rects, m.numRects) || Find(p, "P", m.poles, m.numPoles) ||
            Find(p, "C", m.convexes, m.numConvexes) || Find(p, "K", m.capsules, m.numCapsules))
            return;
        Line(" raw:%" PRIxPTR, reinterpret_cast<uintptr_t>(p));
    }

    const std::string &Text() const { return m_text; }

private:
    template <class T>
    bool Find(const void *p, const char *name, const T *table, int count)
    {
        const auto *at = static_cast<const uint8_t *>(p);
        const auto *begin = reinterpret_cast<const uint8_t *>(table);
        if (!table || at < begin || at >= begin + static_cast<size_t>(count) * sizeof(T))
            return false;
        const size_t offset = static_cast<size_t>(at - begin);
        if (offset % sizeof(T))
            Line(" %s%zu+%zu", name, offset / sizeof(T), offset % sizeof(T));
        else
            Line(" %s%zu", name, offset / sizeof(T));
        return true;
    }

    const S_CollisionMesh &m_mesh;
    std::string m_text;
};

std::string DumpMesh(const S_CollisionMesh &m)
{
    C_Dump d(m);
    d.Line("bounds");
    d.Floats(&m.minX, 6);
    d.Line("\ncells %d %d %d", m.cellsX, m.cellsY, m.cellsZ);
    d.Float(m.volumeCellSize);
    d.Float(m.minY);
    d.Float(m.unknown28);
    d.Float(m.cellSizeY);
    d.Line(" %d", m.unknown38);
    d.Bytes(m.unknown98, sizeof(m.unknown98));
    d.Line("\ncounts %d %d %d %d %d %d %d %d %d %d\n", m.numTriangles, m.numBoxes, m.numAabbs, m.numSpheres, m.numRects,
           m.numPoles, m.numVertices, m.numConvexes, m.numPrims86, m.numCapsules);
    d.Line("linesX");
    d.Floats(m.gridLinesX, static_cast<size_t>(m.cellsX) + 1);
    d.Line("\nlinesY");
    d.Floats(m.gridLinesY, static_cast<size_t>(m.cellsY) + 1);
    d.Line("\nlinesZ");
    d.Floats(m.gridLinesZ, static_cast<size_t>(m.cellsZ) + 5);
    d.Line("\n");
    for (int i = 0; i < m.numTriangles; ++i) {
        const S_CollisionTriangle &t = m.triangles[i];
        d.Line("T%d %08x", i, t.flags);
        d.Value(t.v0);
        d.Value(t.v1);
        d.Value(t.v2);
        d.Vector(t.normal);
        d.Float(t.d);
        d.Line("\n");
    }
    for (int i = 0; i < m.numBoxes; ++i) {
        const S_CollisionBox &b = m.boxes[i];
        d.Line("B%d %08x", i, b.flags);
        d.Value(b.frame);
        d.Vector(b.worldMin);
        d.Vector(b.worldMax);
        d.Vector4(b.localMin);
        d.Vector4(b.localMax);
        d.Matrix(b.matrix);
        d.Matrix(b.invMatrix);
        d.Line("\n");
    }
    for (int i = 0; i < m.numAabbs; ++i) {
        const S_CollisionAabb &a = m.aabbs[i];
        d.Line("A%d %08x", i, a.flags);
        d.Value(a.frame);
        d.Vector(a.min);
        d.Vector(a.max);
        d.Line("\n");
    }
    for (int i = 0; i < m.numSpheres; ++i) {
        const S_CollisionSphere &s = m.spheres[i];
        d.Line("S%d %08x", i, s.flags);
        d.Value(s.frame);
        d.Float(s.radius);
        d.Float(s.unknown0C);
        d.Vector4(s.center);
        d.Line("\n");
    }
    for (int i = 0; i < m.numRects; ++i) {
        const S_CollisionRect &r = m.rects[i];
        d.Line("R%d %08x", i, r.flags);
        d.Value(r.frame);
        d.Vector(r.min);
        d.Vector(r.max);
        d.Matrix(r.matrix);
        d.Matrix(r.invMatrix);
        d.Line("\n");
    }
    for (int i = 0; i < m.numPoles; ++i) {
        const S_CollisionPole &p = m.poles[i];
        d.Line("P%d %08x", i, p.flags);
        d.Value(p.frame);
        d.Float(p.x);
        d.Float(p.z);
        d.Float(p.radius);
        d.Bytes(p.unknown14, sizeof(p.unknown14));
        d.Line("\n");
    }
    for (int i = 0; i < m.numConvexes; ++i) {
        const S_CollisionConvexPrim &c = m.convexes[i];
        d.Line("C%d %08x", i, c.flags);
        d.Value(c.frame);
        d.Line(" %u %u", c.numPlanes, c.unknown0C);
        d.Vector(c.center);
        d.Line(" %u", c.unknown1C);
        for (const S_plane &plane : c.planes) {
            d.Vector(plane.normal);
            d.Float(plane.d);
        }
        d.Line("\n");
    }
    for (int i = 0; i < m.numPrims86; ++i) {
        d.Line("X%d", i);
        d.Bytes(static_cast<const uint8_t *>(m.prims86) + i * 0xA0, 0xA0);
        d.Line("\n");
    }
    for (int i = 0; i < m.numCapsules; ++i) {
        const S_CollisionCapsule &k = m.capsules[i];
        d.Line("K%d %08x", i, k.flags);
        d.Value(k.frame);
        d.Float(k.halfHeight);
        d.Float(k.radius);
        d.Matrix(k.matrix);
        d.Matrix(k.invMatrix);
        d.Line("\n");
    }
    if (m.vertices || m.numVertices) {
        for (int i = 0; i <= m.numVertices; ++i) {   // (and the spare one)
            d.Line("V%d", i);
            d.Vector4(m.vertices[i]);
            d.Line("\n");
        }
    }
    const int numCells = m.cellsX * m.cellsY * m.cellsZ;
    for (int i = 0; i < numCells; ++i) {
        const S_CollisionMeshCell &c = *m.cells[i];
        d.Line("cell%d %d", i, c.count);
        d.Float(c.maxY);
        d.Float(c.minY);
        for (int e = 0; e < c.count; ++e)
            d.Ref(c.entries[e]);
        d.Line("\n");
    }
    return d.Text();
}

#if LS3D_ABI32
// The original's mesh: C_CollisionWorld::Load's 32-bit path without the scene (frames and vertices keep
// their file values).
S_CollisionMesh *ReferenceMesh(const uint8_t *block, size_t size)
{
    auto *mesh = static_cast<S_CollisionMesh *>(_aligned_malloc(size, 16));
    std::memcpy(mesh, block, size);
    const auto address = [](void *p, uint32_t offset) { return static_cast<uint8_t *>(p) + offset; };
    mesh->gridLinesX = reinterpret_cast<float *>(mesh + 1);
    mesh->gridLinesY = mesh->gridLinesX + mesh->cellsX + 1;
    mesh->gridLinesZ = mesh->gridLinesY + mesh->cellsY + 1;
    uint8_t *table = reinterpret_cast<uint8_t *>(mesh->gridLinesZ + mesh->cellsZ + 5);
    const auto place = [&table](int count, int itemSize) -> uint8_t * {
        uint8_t *at = count ? table : nullptr;
        table += count * itemSize;
        return at;
    };
    mesh->triangles = reinterpret_cast<S_CollisionTriangle *>(table);
    table += mesh->numTriangles * sizeof(S_CollisionTriangle);
    mesh->aabbs = reinterpret_cast<S_CollisionAabb *>(place(mesh->numAabbs, sizeof(S_CollisionAabb)));
    mesh->boxes = reinterpret_cast<S_CollisionBox *>(place(mesh->numBoxes, sizeof(S_CollisionBox)));
    mesh->poles = reinterpret_cast<S_CollisionPole *>(place(mesh->numPoles, sizeof(S_CollisionPole)));
    mesh->rects = reinterpret_cast<S_CollisionRect *>(place(mesh->numRects, sizeof(S_CollisionRect)));
    mesh->spheres = reinterpret_cast<S_CollisionSphere *>(place(mesh->numSpheres, sizeof(S_CollisionSphere)));
    mesh->convexes = reinterpret_cast<S_CollisionConvexPrim *>(place(mesh->numConvexes, sizeof(S_CollisionConvexPrim)));
    mesh->prims86 = place(mesh->numPrims86, 0xA0);
    mesh->capsules = reinterpret_cast<S_CollisionCapsule *>(place(mesh->numCapsules, sizeof(S_CollisionCapsule)));
    mesh->vertices = reinterpret_cast<S_vector4 *>(place(mesh->numVertices, sizeof(S_vector4)));
    table += sizeof(S_vector4);
    auto *cell = reinterpret_cast<S_CollisionMeshCell *>(table);
    mesh->cells = new S_CollisionMeshCell *[mesh->cellsY * mesh->cellsZ * mesh->cellsX];
    for (int z = 0; z < mesh->cellsZ; ++z) {
        for (int y = 0; y < mesh->cellsY; ++y) {
            for (int x = 0; x < mesh->cellsX; ++x) {
                cell->entries = reinterpret_cast<void **>(cell + 1);
                auto *next = reinterpret_cast<S_CollisionMeshCell *>(cell->entries + cell->count);
                mesh->cells[(mesh->cellsZ * y + z) * mesh->cellsX + x] = cell;
                for (int i = 0; i < cell->count; ++i) {
                    const uint32_t entry = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(cell->entries[i]));
                    const uint32_t offset = entry & 0xFFFFFF;
                    void *base = nullptr;
                    switch (entry >> 24) {
                    case 0: cell->entries[i] = address(mesh->triangles, entry); continue;
                    case COLLISION_PRIM_BOX: base = mesh->boxes; break;
                    case COLLISION_PRIM_AABB: base = mesh->aabbs; break;
                    case COLLISION_PRIM_SPHERE: base = mesh->spheres; break;
                    case COLLISION_PRIM_RECT: base = mesh->rects; break;
                    case COLLISION_PRIM_POLE: base = mesh->poles; break;
                    case COLLISION_PRIM_CONVEX: base = mesh->convexes; break;
                    case COLLISION_PRIM_CAPSULE: base = mesh->capsules; break;
                    default: continue;
                    }
                    cell->entries[i] = address(base, offset);
                }
                cell = next;
            }
        }
    }
    return mesh;
}
#endif

int Dump(const char *path, const char *output, bool reference)
{
    std::vector<uint8_t> data;
    if (!ReadFile(path, data) || data.size() < sizeof(S_FileHeader)) {
        std::printf("%s: cannot read\n", path);
        return 1;
    }
    S_FileHeader header;
    std::memcpy(&header, data.data(), sizeof(header));
    if (header.magic != 0x43666947 || header.frameBlockEnd < 0 || static_cast<size_t>(header.frameBlockEnd) > data.size()) {
        std::printf("%s: not a level collision file\n", path);
        return 1;
    }
    const uint8_t *block = data.data() + header.frameBlockEnd;
    const size_t size = data.size() - static_cast<size_t>(header.frameBlockEnd);
    S_CollisionMesh *mesh;
    if (reference) {
#if LS3D_ABI32
        mesh = ReferenceMesh(block, size);
#else
        std::printf("reference: 32-bit builds only\n");
        return 1;
#endif
    } else {
        mesh = UnpackCollisionMesh(block, size);
    }
    if (!mesh) {
        std::printf("%s: UnpackCollisionMesh failed\n", path);
        return 1;
    }
    const std::string text = DumpMesh(*mesh);
    delete[] mesh->cells;
    _aligned_free(mesh);
    FILE *f = std::fopen(output, "wb");
    if (!f || std::fwrite(text.data(), 1, text.size(), f) != text.size()) {
        std::printf("%s: cannot write\n", output);
        return 1;
    }
    std::fclose(f);
    return 0;
}

#if TEST_EXTRACT
int Extract(const char *dllPath, const char *gameDir, const char *namesPath, const char *outDir)
{
    const HMODULE dll = LoadLibraryA(dllPath);
    if (!dll) {
        std::printf("cannot load %s\n", dllPath);
        return 1;
    }
    const auto create = reinterpret_cast<decltype(&dtaCreate)>(GetProcAddress(dll, "_dtaCreate@4"));
    const auto open = reinterpret_cast<decltype(&dtaOpen)>(GetProcAddress(dll, "_dtaOpen@8"));
    const auto read = reinterpret_cast<decltype(&dtaRead)>(GetProcAddress(dll, "_dtaRead@12"));
    const auto seek = reinterpret_cast<decltype(&dtaSeek)>(GetProcAddress(dll, "_dtaSeek@12"));
    const auto close = reinterpret_cast<decltype(&dtaClose)>(GetProcAddress(dll, "_dtaClose@4"));
    if (!create || !open || !read || !seek || !close) {
        std::printf("%s: missing exports\n", dllPath);
        return 1;
    }
    // The archives that hold missions, in the game's order (app.cpp MountDataArchives) and with its keys.
    static const struct {
        const char *name;
        uint32_t low, high;
    } ARCHIVES[] = {
        {"PatchX01.dta", 0xA0A0A0A2, 0xA0A0A0A0},
        {"SabreSquadron.dta", 0xA0A0A0A1, 0xA0A0A0A0},
        {"Patch.dta", 0x5D805270, 0x10ACB252},
        {"Missions.dta", 0x7654A3F0, 0x22BCDA98},
    };
    for (const auto &a : ARCHIVES) {
        const std::string path = std::string(gameDir) + "\\" + a.name;
        if (C_DtaArchive *archive = create(path.c_str()))
            archive->SetKey(a.low, a.high);
    }
    std::vector<uint8_t> names;
    if (!ReadFile(namesPath, names))
        return 1;
    names.push_back('\n');
    int files = 0, failed = 0;
    std::string name;
    for (uint8_t c : names) {
        if (c != '\n' && c != '\r') {
            name += static_cast<char>(c);
            continue;
        }
        if (name.empty())
            continue;
        const int handle = open(name.c_str(), true);
        if (handle < 0) {
            std::printf("missing: %s\n", name.c_str());
            ++failed;
            name.clear();
            continue;
        }
        const int size = seek(handle, 0, 2);
        seek(handle, 0, 0);
        std::vector<uint8_t> data(static_cast<size_t>(size));
        const int got = read(handle, data.data(), size);
        close(handle);
        // missions\<mission>\tree.klz -> <mission>.klz
        const size_t first = name.find('\\'), second = name.find('\\', first + 1);
        const std::string out = std::string(outDir) + "\\" + name.substr(first + 1, second - first - 1) + ".klz";
        FILE *f = std::fopen(out.c_str(), "wb");
        if (got != size || !f || std::fwrite(data.data(), 1, data.size(), f) != data.size()) {
            std::printf("cannot extract %s\n", name.c_str());
            ++failed;
        } else {
            ++files;
        }
        if (f)
            std::fclose(f);
        name.clear();
    }
    std::printf("extracted %d files\n", files);
    return failed ? 1 : 0;
}
#endif

}  // namespace

int main(int argc, char **argv)
{
    if (argc >= 4 && std::strcmp(argv[1], "dump") == 0)
        return Dump(argv[2], argv[3], argc >= 5 && std::strcmp(argv[4], "reference") == 0);
#if TEST_EXTRACT
    if (argc == 6 && std::strcmp(argv[1], "extract") == 0)
        return Extract(argv[2], argv[3], argv[4], argv[5]);
#endif
    std::printf("usage: test_collision dump <file.klz> <output> [reference] | extract <rw_data.dll> <game folder> <names> <output folder>\n");
    return 2;
}
