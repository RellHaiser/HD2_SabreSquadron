// The Microsoft C runtime's rand() and srand() on every platform.
//
// The game and its engines were written against Microsoft's rand(): 0..0x7FFF (RAND_MAX 32767), and
// much of their code scales it by 1 / 32767 or takes it modulo small numbers with that range in mind.
// Other C libraries give other ranges (glibc's and the BSDs' go up to 2^31 - 1) and other sequences.
// MsRand / MsSrand keep Microsoft's: on Windows they are the C runtime's own (the reference build's
// calls stay what they were); elsewhere they are its generator (holdrand * 214013 + 2531011, bits
// 16..30), kept per thread and seeded with 1, as the C runtime keeps it.
//
// Shared copies, kept identical (_re/tools/check_shared.py): src/common/ms_rand.h,
// ls3df/src/platform/ms_rand.h and ls3drf/src/platform/ms_rand.h. (rw_data has its own, DtaRand.)
#pragma once

#include <cstdlib>

#if defined(_WIN32)
// (Macros, not functions: the reference build does not inline, and its calls stay rand()'s and srand()'s.)
#define MsRand() std::rand()
#define MsSrand(seed) std::srand(seed)
#else
inline unsigned &MsRandState()
{
    static thread_local unsigned holdrand = 1;
    return holdrand;
}
inline int MsRand()
{
    unsigned &holdrand = MsRandState();
    holdrand = holdrand * 214013u + 2531011u;
    return static_cast<int>((holdrand >> 16) & 0x7FFF);
}
inline void MsSrand(unsigned seed) { MsRandState() = seed; }
#endif
