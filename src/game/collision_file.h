// The level collision file's mesh block (tree.klz, after its frame references) read into the native
// structures of game/collision.h.
//
// The block is the original's S_CollisionMesh, its tables and its cells as a 32-bit build lays them
// out, with 32-bit file values where the structures hold pointers. A 32-bit build reads the block in
// place and relocates it (C_CollisionWorld::Load); any other build unpacks it here, each structure at
// its own size and alignment. Both give the same mesh.
#pragma once

#include "common/crt.h"
#include <cstddef>

#include "game/collision.h"

// Builds the mesh from the block: the header's values, the grid lines, the tables and the cells. The
// cells' entries point at their triangles and primitives (an entry of another kind keeps its file
// value, as the original's relocation leaves it). The triangles' vertex fields and the primitives'
// frame fields keep the file's values (a vertex reference, a frame reference index), which Load
// resolves; so do the 0xA0-byte records of COLLISION_PRIM_86, copied as they are.
//
// The mesh and everything it holds is one _aligned_malloc block (16), the cell table a new[] array:
// C_CollisionWorld::Free frees both. Null when the block is shorter than its header and tables say.
S_CollisionMesh *UnpackCollisionMesh(const void *block, size_t size);
