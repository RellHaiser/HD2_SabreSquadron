// The level collision file's mesh block read into native structures (see game/collision_file.h).
#include "game/collision_file.h"

#include "common/crt.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "ls3d/layout.h"

namespace {

// ---- the file's structures: the native ones as a 32-bit build lays them out, 32-bit values for pointers

struct S_FileMesh {                                         // S_CollisionMesh
    float minX, minZ, maxX, maxZ;
    float cellSizeX, cellSizeZ;
    int32_t cellsX, cellsZ;
    float volumeCellSize, minY, unknown28, cellSizeY;
    int32_t cellsY;
    uint32_t gridLinesY;
    int32_t unknown38;
    uint32_t gridLinesX, gridLinesZ, cells;
    int32_t numTriangles;
    uint32_t triangles;
    int32_t numBoxes;
    uint32_t boxes;
    int32_t numAabbs;
    uint32_t aabbs;
    int32_t numSpheres;
    uint32_t spheres;
    int32_t numRects;
    uint32_t rects;
    int32_t numPoles;
    uint32_t poles;
    int32_t numVertices;
    uint32_t vertices;
    int32_t numConvexes;
    uint32_t convexes;
    int32_t numPrims86;
    uint32_t prims86;
    int32_t numCapsules;
    uint32_t capsules;
    uint8_t unknown98[0x0C];
};

struct S_FileTriangle {                                     // S_CollisionTriangle
    uint32_t flags;
    uint32_t v0, v1, v2;                                    // (frame reference index << 16 | vertex index)
    S_vector normal;
    float d;
};

struct S_FileBox {                                          // S_CollisionBox
    uint32_t flags;
    uint32_t frame;                                         // (the frame reference index, as in the others)
    S_vector worldMin, worldMax;
    S_vector4 localMin, localMax;
    S_matrix matrix, invMatrix;
};

struct S_FileAabb {                                         // S_CollisionAabb
    uint32_t flags, frame;
    S_vector min, max;
};

struct S_FileSphere {                                       // S_CollisionSphere
    uint32_t flags, frame;
    float radius, unknown0C;
    S_vector4 center;
};

struct S_FileRect {                                         // S_CollisionRect
    uint32_t flags, frame;
    S_vector min, max;
    S_matrix matrix, invMatrix;
};

struct S_FilePole {                                         // S_CollisionPole
    uint32_t flags, frame;
    float x, z, radius;
    uint8_t unknown14[0x0C];
};

struct S_FileConvex {                                       // S_CollisionConvexPrim
    uint32_t flags, frame;
    uint32_t numPlanes, unknown0C;
    S_vector center;
    uint32_t unknown1C;
    S_plane planes[COLLISION_CONVEX_MAX_PLANES];
};

struct S_FileCapsule {                                      // S_CollisionCapsule
    uint32_t flags, frame;
    float halfHeight, radius;
    S_matrix matrix, invMatrix;
};

struct S_FileCell {                                         // S_CollisionMeshCell; its entries follow it
    int32_t count;
    uint32_t entries;
    float maxY, minY;
};

constexpr size_t PRIM86_SIZE = 0xA0;                        // COLLISION_PRIM_86's records

// The file's sizes, in every build.
static_assert(sizeof(S_FileMesh) == 0xA4, "S_FileMesh");
static_assert(sizeof(S_FileTriangle) == 0x20, "S_FileTriangle");
static_assert(sizeof(S_FileBox) == 0xC0, "S_FileBox");
static_assert(sizeof(S_FileAabb) == 0x20, "S_FileAabb");
static_assert(sizeof(S_FileSphere) == 0x20, "S_FileSphere");
static_assert(sizeof(S_FileRect) == 0xA0, "S_FileRect");
static_assert(sizeof(S_FilePole) == 0x20, "S_FilePole");
static_assert(sizeof(S_FileConvex) == 0x220, "S_FileConvex");
static_assert(sizeof(S_FileCapsule) == 0x90, "S_FileCapsule");
static_assert(sizeof(S_FileCell) == 0x10, "S_FileCell");
// In a 32-bit build the native structures are the file's (C_CollisionWorld::Load reads them in place).
LS3D_LAYOUT32(sizeof(S_CollisionMesh) == sizeof(S_FileMesh), "S_CollisionMesh");
LS3D_LAYOUT32(offsetof(S_CollisionMesh, gridLinesY) == offsetof(S_FileMesh, gridLinesY), "S_CollisionMesh::gridLinesY");
LS3D_LAYOUT32(offsetof(S_CollisionMesh, unknown98) == offsetof(S_FileMesh, unknown98), "S_CollisionMesh::unknown98");
LS3D_LAYOUT32(sizeof(S_CollisionTriangle) == sizeof(S_FileTriangle), "S_CollisionTriangle");
LS3D_LAYOUT32(sizeof(S_CollisionBox) == sizeof(S_FileBox), "S_CollisionBox");
LS3D_LAYOUT32(sizeof(S_CollisionAabb) == sizeof(S_FileAabb), "S_CollisionAabb");
LS3D_LAYOUT32(sizeof(S_CollisionSphere) == sizeof(S_FileSphere), "S_CollisionSphere");
LS3D_LAYOUT32(sizeof(S_CollisionRect) == sizeof(S_FileRect), "S_CollisionRect");
LS3D_LAYOUT32(sizeof(S_CollisionPole) == sizeof(S_FilePole), "S_CollisionPole");
LS3D_LAYOUT32(sizeof(S_CollisionConvexPrim) == sizeof(S_FileConvex), "S_CollisionConvexPrim");
LS3D_LAYOUT32(sizeof(S_CollisionCapsule) == sizeof(S_FileCapsule), "S_CollisionCapsule");
LS3D_LAYOUT32(sizeof(S_CollisionMeshCell) == sizeof(S_FileCell), "S_CollisionMeshCell");

// Kind of a cell entry (its top byte; 0: a triangle's offset, else a primitive table's).
constexpr uint32_t CELL_ENTRY_TRIANGLE = 0;

// The block, read in order.
class C_BlockReader {
public:
    C_BlockReader(const void *data, size_t size) : m_data(static_cast<const uint8_t *>(data)), m_size(size) {}

    // The next `count` records of `recordSize` bytes; null (and the reader failed) past the end.
    const uint8_t *Take(int64_t count, size_t recordSize)
    {
        if (count < 0 || static_cast<uint64_t>(count) > (m_size - m_at) / recordSize) {
            m_failed = true;
            return nullptr;
        }
        const uint8_t *at = m_data + m_at;
        m_at += static_cast<size_t>(count) * recordSize;
        return at;
    }
    bool Failed() const { return m_failed; }

private:
    const uint8_t *m_data;
    size_t m_size;
    size_t m_at = 0;
    bool m_failed = false;
};

template <class T>
T Load(const uint8_t *records, size_t index)
{
    T value;
    std::memcpy(&value, records + index * sizeof(T), sizeof(T));
    return value;
}

void *FileValue(uint32_t value) { return reinterpret_cast<void *>(static_cast<uintptr_t>(value)); }
I3D_frame *FileFrame(uint32_t index) { return static_cast<I3D_frame *>(FileValue(index)); }
S_vector4 *FileVertex(uint32_t reference) { return static_cast<S_vector4 *>(FileValue(reference)); }

// The native block: each part at its alignment.
class C_NativeLayout {
public:
    template <class T>
    size_t Add(size_t count)
    {
        m_size = (m_size + alignof(T) - 1) & ~(alignof(T) - 1);
        const size_t at = m_size;
        m_size += count * sizeof(T);
        return at;
    }
    size_t Size() const { return m_size; }

private:
    size_t m_size = 0;
};

// The element of a native table that a cell entry's file offset names (offsets count the file's records).
template <class T>
void *Element(T *table, int count, uint32_t offset, size_t fileSize)
{
    if (offset % fileSize != 0 || offset / fileSize >= static_cast<uint32_t>(count))
        return nullptr;                                     // (not in the game's files)
    return &table[offset / fileSize];
}

}  // namespace

S_CollisionMesh *UnpackCollisionMesh(const void *block, size_t size)
{
    C_BlockReader in(block, size);
    const uint8_t *headerBytes = in.Take(1, sizeof(S_FileMesh));
    if (!headerBytes)
        return nullptr;
    const auto file = Load<S_FileMesh>(headerBytes, 0);
    if (file.cellsX < 0 || file.cellsY < 0 || file.cellsZ < 0)
        return nullptr;

    // The file's parts, in its order.
    const uint8_t *linesX = in.Take(int64_t{file.cellsX} + 1, sizeof(float));
    const uint8_t *linesY = in.Take(int64_t{file.cellsY} + 1, sizeof(float));
    const uint8_t *linesZ = in.Take(int64_t{file.cellsZ} + 5, sizeof(float));
    const uint8_t *triangles = in.Take(file.numTriangles, sizeof(S_FileTriangle));
    const uint8_t *aabbs = in.Take(file.numAabbs, sizeof(S_FileAabb));
    const uint8_t *boxes = in.Take(file.numBoxes, sizeof(S_FileBox));
    const uint8_t *poles = in.Take(file.numPoles, sizeof(S_FilePole));
    const uint8_t *rects = in.Take(file.numRects, sizeof(S_FileRect));
    const uint8_t *spheres = in.Take(file.numSpheres, sizeof(S_FileSphere));
    const uint8_t *convexes = in.Take(file.numConvexes, sizeof(S_FileConvex));
    const uint8_t *prims86 = in.Take(file.numPrims86, PRIM86_SIZE);
    const uint8_t *capsules = in.Take(file.numCapsules, sizeof(S_FileCapsule));
    const uint8_t *vertices = in.Take(int64_t{file.numVertices} + 1, sizeof(S_vector4));   // (and a spare one)
    const int64_t numCells = int64_t{file.cellsX} * file.cellsY * file.cellsZ;
    std::vector<const uint8_t *> cells;
    size_t numEntries = 0;
    for (int64_t i = 0; i < numCells && !in.Failed(); ++i) {
        const uint8_t *cell = in.Take(1, sizeof(S_FileCell));
        if (!cell)
            break;
        const int32_t count = Load<S_FileCell>(cell, 0).count;
        if (!in.Take(count, sizeof(uint32_t)))
            break;
        cells.push_back(cell);
        numEntries += static_cast<size_t>(count);
    }
    if (in.Failed())
        return nullptr;

    // The native block.
    C_NativeLayout layout;
    const size_t meshAt = layout.Add<S_CollisionMesh>(1);
    const size_t linesXAt = layout.Add<float>(static_cast<size_t>(file.cellsX) + 1);
    const size_t linesYAt = layout.Add<float>(static_cast<size_t>(file.cellsY) + 1);
    const size_t linesZAt = layout.Add<float>(static_cast<size_t>(file.cellsZ) + 5);
    const size_t trianglesAt = layout.Add<S_CollisionTriangle>(static_cast<size_t>(file.numTriangles));
    const size_t aabbsAt = layout.Add<S_CollisionAabb>(static_cast<size_t>(file.numAabbs));
    const size_t boxesAt = layout.Add<S_CollisionBox>(static_cast<size_t>(file.numBoxes));
    const size_t polesAt = layout.Add<S_CollisionPole>(static_cast<size_t>(file.numPoles));
    const size_t rectsAt = layout.Add<S_CollisionRect>(static_cast<size_t>(file.numRects));
    const size_t spheresAt = layout.Add<S_CollisionSphere>(static_cast<size_t>(file.numSpheres));
    const size_t convexesAt = layout.Add<S_CollisionConvexPrim>(static_cast<size_t>(file.numConvexes));
    const size_t prims86At = layout.Add<uint8_t>(static_cast<size_t>(file.numPrims86) * PRIM86_SIZE);
    const size_t capsulesAt = layout.Add<S_CollisionCapsule>(static_cast<size_t>(file.numCapsules));
    const size_t verticesAt = layout.Add<S_vector4>(static_cast<size_t>(file.numVertices) + 1);
    const size_t cellsAt = layout.Add<S_CollisionMeshCell>(cells.size());
    const size_t entriesAt = layout.Add<void *>(numEntries);
    auto *base = static_cast<uint8_t *>(_aligned_malloc(layout.Size(), 16));
    if (!base)
        return nullptr;
    std::memset(base, 0, layout.Size());
    const auto at = [base](size_t offset) { return base + offset; };

    // The header: its values; the tables (null when empty, the triangles' and the grid lines' always set).
    auto *mesh = reinterpret_cast<S_CollisionMesh *>(at(meshAt));
    mesh->minX = file.minX;
    mesh->minZ = file.minZ;
    mesh->maxX = file.maxX;
    mesh->maxZ = file.maxZ;
    mesh->cellSizeX = file.cellSizeX;
    mesh->cellSizeZ = file.cellSizeZ;
    mesh->cellsX = file.cellsX;
    mesh->cellsZ = file.cellsZ;
    mesh->volumeCellSize = file.volumeCellSize;
    mesh->minY = file.minY;
    mesh->unknown28 = file.unknown28;
    mesh->cellSizeY = file.cellSizeY;
    mesh->cellsY = file.cellsY;
    mesh->unknown38 = file.unknown38;
    mesh->numTriangles = file.numTriangles;
    mesh->numBoxes = file.numBoxes;
    mesh->numAabbs = file.numAabbs;
    mesh->numSpheres = file.numSpheres;
    mesh->numRects = file.numRects;
    mesh->numPoles = file.numPoles;
    mesh->numVertices = file.numVertices;
    mesh->numConvexes = file.numConvexes;
    mesh->numPrims86 = file.numPrims86;
    mesh->numCapsules = file.numCapsules;
    std::memcpy(mesh->unknown98, file.unknown98, sizeof(mesh->unknown98));
    const auto table = [&at](int count, size_t offset) { return count ? at(offset) : nullptr; };
    mesh->gridLinesX = reinterpret_cast<float *>(at(linesXAt));
    mesh->gridLinesY = reinterpret_cast<float *>(at(linesYAt));
    mesh->gridLinesZ = reinterpret_cast<float *>(at(linesZAt));
    mesh->triangles = reinterpret_cast<S_CollisionTriangle *>(at(trianglesAt));
    mesh->aabbs = reinterpret_cast<S_CollisionAabb *>(table(file.numAabbs, aabbsAt));
    mesh->boxes = reinterpret_cast<S_CollisionBox *>(table(file.numBoxes, boxesAt));
    mesh->poles = reinterpret_cast<S_CollisionPole *>(table(file.numPoles, polesAt));
    mesh->rects = reinterpret_cast<S_CollisionRect *>(table(file.numRects, rectsAt));
    mesh->spheres = reinterpret_cast<S_CollisionSphere *>(table(file.numSpheres, spheresAt));
    mesh->convexes = reinterpret_cast<S_CollisionConvexPrim *>(table(file.numConvexes, convexesAt));
    mesh->prims86 = table(file.numPrims86, prims86At);
    mesh->capsules = reinterpret_cast<S_CollisionCapsule *>(table(file.numCapsules, capsulesAt));
    mesh->vertices = reinterpret_cast<S_vector4 *>(table(file.numVertices, verticesAt));

    // The grid lines, the vertices and COLLISION_PRIM_86's records: plain data.
    std::memcpy(mesh->gridLinesX, linesX, (static_cast<size_t>(file.cellsX) + 1) * sizeof(float));
    std::memcpy(mesh->gridLinesY, linesY, (static_cast<size_t>(file.cellsY) + 1) * sizeof(float));
    std::memcpy(mesh->gridLinesZ, linesZ, (static_cast<size_t>(file.cellsZ) + 5) * sizeof(float));
    std::memcpy(at(verticesAt), vertices, (static_cast<size_t>(file.numVertices) + 1) * sizeof(S_vector4));
    if (file.numPrims86)
        std::memcpy(mesh->prims86, prims86, static_cast<size_t>(file.numPrims86) * PRIM86_SIZE);

    // The tables, field by field.
    for (int i = 0; i < file.numTriangles; ++i) {
        const auto f = Load<S_FileTriangle>(triangles, i);
        S_CollisionTriangle &n = mesh->triangles[i];
        n.flags = f.flags;
        n.v0 = FileVertex(f.v0);
        n.v1 = FileVertex(f.v1);
        n.v2 = FileVertex(f.v2);
        n.normal = f.normal;
        n.d = f.d;
    }
    for (int i = 0; i < file.numAabbs; ++i) {
        const auto f = Load<S_FileAabb>(aabbs, i);
        S_CollisionAabb &n = mesh->aabbs[i];
        n.flags = f.flags;
        n.frame = FileFrame(f.frame);
        n.min = f.min;
        n.max = f.max;
    }
    for (int i = 0; i < file.numBoxes; ++i) {
        const auto f = Load<S_FileBox>(boxes, i);
        S_CollisionBox &n = mesh->boxes[i];
        n.flags = f.flags;
        n.frame = FileFrame(f.frame);
        n.worldMin = f.worldMin;
        n.worldMax = f.worldMax;
        n.localMin = f.localMin;
        n.localMax = f.localMax;
        n.matrix = f.matrix;
        n.invMatrix = f.invMatrix;
    }
    for (int i = 0; i < file.numPoles; ++i) {
        const auto f = Load<S_FilePole>(poles, i);
        S_CollisionPole &n = mesh->poles[i];
        n.flags = f.flags;
        n.frame = FileFrame(f.frame);
        n.x = f.x;
        n.z = f.z;
        n.radius = f.radius;
        std::memcpy(n.unknown14, f.unknown14, sizeof(n.unknown14));
    }
    for (int i = 0; i < file.numRects; ++i) {
        const auto f = Load<S_FileRect>(rects, i);
        S_CollisionRect &n = mesh->rects[i];
        n.flags = f.flags;
        n.frame = FileFrame(f.frame);
        n.min = f.min;
        n.max = f.max;
        n.matrix = f.matrix;
        n.invMatrix = f.invMatrix;
    }
    for (int i = 0; i < file.numSpheres; ++i) {
        const auto f = Load<S_FileSphere>(spheres, i);
        S_CollisionSphere &n = mesh->spheres[i];
        n.flags = f.flags;
        n.frame = FileFrame(f.frame);
        n.radius = f.radius;
        n.unknown0C = f.unknown0C;
        n.center = f.center;
    }
    for (int i = 0; i < file.numConvexes; ++i) {
        const auto f = Load<S_FileConvex>(convexes, i);
        S_CollisionConvexPrim &n = mesh->convexes[i];
        n.flags = f.flags;
        n.frame = FileFrame(f.frame);
        n.numPlanes = f.numPlanes;
        n.unknown0C = f.unknown0C;
        n.center = f.center;
        n.unknown1C = f.unknown1C;
        std::memcpy(n.planes, f.planes, sizeof(n.planes));
    }
    for (int i = 0; i < file.numCapsules; ++i) {
        const auto f = Load<S_FileCapsule>(capsules, i);
        S_CollisionCapsule &n = mesh->capsules[i];
        n.flags = f.flags;
        n.frame = FileFrame(f.frame);
        n.halfHeight = f.halfHeight;
        n.radius = f.radius;
        n.matrix = f.matrix;
        n.invMatrix = f.invMatrix;
    }

    // The cells, in the file's order (z, y, x), into the [cellsY][cellsZ][cellsX] table.
    mesh->cells = new S_CollisionMeshCell *[cells.size()];
    auto *cell = reinterpret_cast<S_CollisionMeshCell *>(at(cellsAt));
    auto *entries = reinterpret_cast<void **>(at(entriesAt));
    size_t next = 0;
    for (int z = 0; z < file.cellsZ; ++z) {
        for (int y = 0; y < file.cellsY; ++y) {
            for (int x = 0; x < file.cellsX; ++x) {
                const uint8_t *fileCell = cells[next++];
                const auto f = Load<S_FileCell>(fileCell, 0);
                cell->count = f.count;
                cell->entries = entries;
                cell->maxY = f.maxY;
                cell->minY = f.minY;
                mesh->cells[(file.cellsZ * y + z) * file.cellsX + x] = cell;
                const uint8_t *fileEntries = fileCell + sizeof(S_FileCell);
                for (int i = 0; i < f.count; ++i) {
                    const uint32_t entry = Load<uint32_t>(fileEntries, i);
                    const uint32_t offset = entry & 0xFFFFFF;
                    void *element;
                    switch (entry >> 24) {
                    case CELL_ENTRY_TRIANGLE:
                        element = Element(mesh->triangles, file.numTriangles, entry, sizeof(S_FileTriangle));
                        break;
                    case COLLISION_PRIM_BOX: element = Element(mesh->boxes, file.numBoxes, offset, sizeof(S_FileBox)); break;
                    case COLLISION_PRIM_AABB: element = Element(mesh->aabbs, file.numAabbs, offset, sizeof(S_FileAabb)); break;
                    case COLLISION_PRIM_SPHERE:
                        element = Element(mesh->spheres, file.numSpheres, offset, sizeof(S_FileSphere));
                        break;
                    case COLLISION_PRIM_RECT: element = Element(mesh->rects, file.numRects, offset, sizeof(S_FileRect)); break;
                    case COLLISION_PRIM_POLE: element = Element(mesh->poles, file.numPoles, offset, sizeof(S_FilePole)); break;
                    case COLLISION_PRIM_CONVEX:
                        element = Element(mesh->convexes, file.numConvexes, offset, sizeof(S_FileConvex));
                        break;
                    case COLLISION_PRIM_CAPSULE:
                        element = Element(mesh->capsules, file.numCapsules, offset, sizeof(S_FileCapsule));
                        break;
                    default: element = FileValue(entry); break;   // (kept, as the original's relocation keeps it)
                    }
                    entries[i] = element;
                }
                entries += f.count;
                ++cell;
            }
        }
    }
    return mesh;
}
