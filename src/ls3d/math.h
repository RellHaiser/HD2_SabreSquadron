// LS3D engine math types.
//
// Layouts are fixed by the LS3DF.DLL ABI. Non-inline methods are exported by
// LS3DF.DLL as __stdcall member functions (mangled "QAG"/"QBG"); the inline ones
// were compiled into the game executable (original addresses noted).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include "ls3d/win_types.h"

#ifndef LS3D_API
#if LS3D_POSIX
#define LS3D_API
#else
#define LS3D_API __declspec(dllimport)
#endif
#endif

struct S_matrix;
struct S_quat;

struct S_vector2 {
    float x, y;

    S_vector2 operator-(const S_vector2 &v) const { return {x - v.x, y - v.y}; }    // 0x00562de0 (DS 0x00560bb0)
    float Square() const { return x * x + y * y; }                                  // 0x00562e00 (DS 0x00560be0)
};

struct S_vector {                                       // (its copy: 0x006fb7a0 (DS 0x00749f20))
    float x, y, z;

    S_vector() = default;
    S_vector(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    // 0x00404260
    void Set(float x_, float y_, float z_) { x = x_; y = y_; z = z_; }
    void Zero() { x = y = z = 0.0f; }

    // 0x00404280
    S_vector operator+(const S_vector &v) const { return S_vector(x + v.x, y + v.y, z + v.z); }
    S_vector operator-(const S_vector &v) const { return S_vector(x - v.x, y - v.y, z - v.z); }
    S_vector operator-() const { return S_vector(-x, -y, -z); }
    // 0x004042b0
    S_vector operator*(float s) const { return S_vector(x * s, y * s, z * s); }
    S_vector operator/(float s) const { return *this * (1.0f / s); }
    S_vector &operator+=(const S_vector &v) { x += v.x; y += v.y; z += v.z; return *this; }
    S_vector &operator-=(const S_vector &v) { x -= v.x; y -= v.y; z -= v.z; return *this; }
    S_vector &operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    bool operator==(const S_vector &v) const { return x == v.x && y == v.y && z == v.z; }
    bool operator!=(const S_vector &v) const { return !(*this == v); }

    float Dot(const S_vector &v) const { return x * v.x + y * v.y + z * v.z; }
    S_vector Cross(const S_vector &v) const {
        return S_vector(y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x);
    }
    float Square() const { return Dot(*this); }
    // The dot product summed z first ((z + y) + x), as many of the game's inline copies compile.
    float DotZyx(const S_vector &v) const { return (z * v.z + y * v.y) + x * v.x; }
    // SDK inline: exact 0 and 1 for (nearly) zero and unit vectors.
    float Magnitude() const { return MagnitudeBy(Square()); }
    // The same with the square as the caller's inline copy sums it (UpdateDetail: (z² + y²) + x²).
    static float MagnitudeBy(float sq) {
        if (sq < 1e-8f)
            return 0.0f;
        if (std::fabs(sq - 1.0f) < 1e-8f)
            return 1.0f;
        return std::sqrt(sq);
    }
    // SDK inline: a (nearly) zero vector becomes a unit vector along its first
    // non-zero axis (x, then z, then y). (Tested as !(sq < 1e-8): a NaN vector is scaled and stays
    // NaN, as the game's copies (vehicle Solve, 0x00510b45).)
    void Normalize() {
        const float sq = Square();
        if (std::fabs(sq - 1.0f) < 1e-8f)
            return;
        if (!(sq < 1e-8f)) {
            *this *= 1.0f / std::sqrt(sq);
        } else if (x != 0.0f) {
            x = x >= 0.0f ? 1.0f : -1.0f;
        } else if (z != 0.0f) {
            z = z >= 0.0f ? 1.0f : -1.0f;
        } else {
            y = y >= 0.0f ? 1.0f : -1.0f;
        }
    }
    S_vector Normalized() const { S_vector v(*this); v.Normalize(); return v; }
    // Normalized() as the game's inline copies of it compile (the mine, the spawn point, ...): the
    // square summed (y² + z²) + x², the same rules otherwise.
    S_vector NormalizedGame() const { return NormalizedBy((y * y + z * z) + x * x); }
    // The same with the square as the caller's inline copy sums it (UpdateCollisionVolumes: (x² + z²) + y²).
    S_vector NormalizedBy(float sq) const {
        if (std::fabs(sq - 1.0f) < 1e-8f)
            return *this;
        if (!(sq < 1e-8f)) {
            const float k = 1.0f / std::sqrt(sq);
            return S_vector(x * k, y * k, z * k);
        }
        S_vector v(*this);
        if (x != 0.0f)
            v.x = x >= 0.0f ? 1.0f : -1.0f;
        else if (z != 0.0f)
            v.z = z >= 0.0f ? 1.0f : -1.0f;
        else
            v.y = y >= 0.0f ? 1.0f : -1.0f;
        return v;
    }

    LS3D_API float __stdcall AngleTo(const S_vector &v) const;
    LS3D_API S_vector __stdcall RotateByMatrix(const S_matrix &m) const;
    LS3D_API S_vector __stdcall RotateByNormMatrix(const S_matrix &m) const;
    LS3D_API S_vector __stdcall operator*(const S_matrix &m) const;
    LS3D_API S_vector &__stdcall operator*=(const S_matrix &m);
};

// AngleTo's answer as the FPU holds it: its acos is FPATAN's, which the engine's single precision does
// not round, so code that computes on with it before storing it (the camera's turn ratios divide by
// it) sees more than a float's bits.
#if defined(_M_IX86) || defined(__i386__)
// The same LS3DF function, its ST0 read as a double (x86 returns a float in ST0).
inline double AngleToUnrounded(const S_vector &a, const S_vector &b)
{
    using T_Float = float (__stdcall S_vector::*)(const S_vector &) const;
    using T_Double = double (__stdcall S_vector::*)(const S_vector &) const;
    const T_Float f = &S_vector::AngleTo;
    static_assert(sizeof(T_Float) == sizeof(T_Double), "member pointers alike");
    T_Double d;
    std::memcpy(&d, &f, sizeof d);                      // (no cast: -Wcast-function-type)
    return (a.*d)(b);
}
#else
// Elsewhere a float comes back rounded (x64's XMM0), so LS3DF's AngleTo (ls3df/src/math/math.cpp,
// 0x1002e8c0) is worked out here as the engine does, its acos left unrounded (as GameAcos below).
inline double AngleToUnrounded(const S_vector &a, const S_vector &b)
{
    const float lengthA = S_vector::MagnitudeBy(a.x * a.x + a.y * a.y + a.z * a.z);
    const float lengthB = S_vector::MagnitudeBy(b.x * b.x + b.y * b.y + b.z * b.z);
    const float length = lengthB * lengthA;
    if (length < 1e-8f)
        return 0.0;
    const float cosine = ((b.x * a.x + b.z * a.z) + b.y * a.y) / length;
    const float c = !(cosine > -1.0f) ? -1.0f : cosine < 1.0f ? cosine : 1.0f;
    const float root = std::sqrt((1.0f + c) * (1.0f - c));
    return std::atan2(static_cast<double>(root), static_cast<double>(c));
}
#endif

// The game's asin of a float, as its CRT's (_CIasin, 0x007e66c0) works it out in the engine's single precision:
// atan2(x, sqrt((1 + x)(1 - x))) with the sum, difference, product and root each rounded to float (PC_24 rounds
// them), FPATAN not; the result rounded to float as stored. (Net part 2: the direction tracks' pitch.)
inline double GameAsinUnrounded(float x)
{
    const float a = 1.0f + x;
    const float b = 1.0f - x;
    const float root = std::sqrt(a * b);
    return std::atan2(static_cast<double>(x), static_cast<double>(root));
}
inline float GameAsin(float x) { return static_cast<float>(GameAsinUnrounded(x)); }

// The game's acos of a float (the CRT's _CIacos 0x007e6c30): atan2(sqrt((1 + c)(1 - c)), c), the sum, difference,
// product and root rounded to float, FPATAN's result unrounded (as interface_compass.cpp's AngleToNorth).
inline double GameAcos(float c)
{
    const float root = std::sqrt((1.0f + c) * (1.0f - c));
    return std::atan2(static_cast<double>(root), static_cast<double>(c));
}

inline S_vector operator*(float s, const S_vector &v) { return v * s; }

struct S_vector4 {
    float x, y, z, w;
};

// Quaternion. In memory the vector part comes first (identity = {0, 0, 0, 1}),
// while the game's files store the scalar first: use FromFile()/ToFile() for those.
// The constructor takes the scalar first, as in w + xi + yj + zk.
struct S_quat {
    S_vector v;
    float s;

    S_quat() = default;
    S_quat(float s_, float x, float y, float z) : v(x, y, z), s(s_) {}

    // File order {s, x, y, z} (track keys, saved games).
    static S_quat FromFile(const float f[4]) { return S_quat(f[0], f[1], f[2], f[3]); }
    void ToFile(float f[4]) const { f[0] = s; f[1] = v.x; f[2] = v.y; f[3] = v.z; }

    void Identity() { s = 1.0f; v.Zero(); }

    LS3D_API void __stdcall Make(const S_matrix &m);
    LS3D_API void __stdcall Make(const S_vector &axis, float angle);
    LS3D_API void __stdcall Normalize();
    LS3D_API void __stdcall SetDir(const S_vector &dir, float roll);
    LS3D_API S_vector __stdcall GetDir() const;
    // The rotation's axis (normalized) and angle (2 acos s; 0 for s >= 1, 2 pi for s <= -1).
    // Careful: it writes 16 bytes, s into the float after `axis` (pass an S_vector4's).
    LS3D_API void __stdcall Inverse(S_vector &axis, float &angle) const;
    LS3D_API S_matrix __stdcall RotationMatrix() const;
    LS3D_API S_quat __stdcall RotateByMatrix(const S_matrix &m) const;
    LS3D_API S_quat __stdcall Slerp(const S_quat &q, float t, bool shortestPath) const;
};

// Row-major 4x4 matrix; row 3 holds the translation (Direct3D convention).
struct S_matrix {
    float m[4][4];

    S_vector &operator()(int row) { return *reinterpret_cast<S_vector *>(m[row]); }
    const S_vector &operator()(int row) const { return *reinterpret_cast<const S_vector *>(m[row]); }

    LS3D_API void __stdcall Identity();
    LS3D_API void __stdcall SetDir(const S_vector &dir);
    LS3D_API void __stdcall SetDir(const S_vector &dir, float roll);
    LS3D_API void __stdcall SetDir(const S_vector &dir, const S_vector &up);
    LS3D_API void __stdcall SetDir3(const S_vector &dir);
    LS3D_API void __stdcall SetDir3(const S_vector &dir, const S_vector &up);
    LS3D_API void __stdcall SetRot(const S_quat &q);
    LS3D_API void __stdcall SetRot3(const S_quat &q);
    LS3D_API bool __stdcall Inverse(const S_matrix &src);
    LS3D_API S_vector __stdcall GetScale() const;
    LS3D_API float __stdcall GetUScale() const;
    LS3D_API S_matrix __stdcall RotateByMatrix(const S_matrix &m) const;
    LS3D_API S_matrix __stdcall operator*(const S_matrix &m) const;
    LS3D_API S_matrix &__stdcall operator*=(const S_matrix &m);
};

// Constant identity matrix (a static of the SDK headers, 0x0080f950 in the game).
inline const S_matrix &IdentityMatrix()
{
    static const S_matrix identity = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    return identity;
}

// Axis-aligned bounding box.
struct S_bbox {
    S_vector min;
    S_vector max;
};

struct S_plane {
    S_vector normal;
    float d;

    float Distance(const S_vector &p) const { return normal.Dot(p) + d; }

    LS3D_API bool __stdcall IntersectionLine(const S_plane &other, S_vector &linePos, S_vector &lineDir) const;
};

LS3D_API S_matrix __stdcall RotateXMatrix(float angle);
LS3D_API S_matrix __stdcall RotateYMatrix(float angle);
LS3D_API S_matrix __stdcall RotateZMatrix(float angle);

// Uniform random number in [0, 1).
extern "C" LS3D_API float RandFloat();

static_assert(sizeof(S_vector) == 0x0C, "S_vector layout");
static_assert(sizeof(S_quat) == 0x10, "S_quat layout");
static_assert(sizeof(S_matrix) == 0x40, "S_matrix layout");
static_assert(sizeof(S_plane) == 0x10, "S_plane layout");
