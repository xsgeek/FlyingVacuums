// Small 2D affine helpers for styles. Portable, header only.
#pragma once

#include <cmath>

#include "frame.h"

namespace fv {

inline constexpr fv_affine identity() { return {1, 0, 0, 1, 0, 0}; }

// a then b: the result maps a point through b first, then a (like matrix a * b).
inline constexpr fv_affine operator*(const fv_affine& a, const fv_affine& b) {
    return {a.a * b.a + a.c * b.b, a.b * b.a + a.d * b.b, a.a * b.c + a.c * b.d,
            a.b * b.c + a.d * b.d, a.a * b.e + a.c * b.f + a.e, a.b * b.e + a.d * b.f + a.f};
}

inline constexpr fv_affine translate(float x, float y) { return {1, 0, 0, 1, x, y}; }
inline constexpr fv_affine scale(float s) { return {s, 0, 0, s, 0, 0}; }

inline fv_affine rotate_degrees(float degrees) {
    const float r = degrees * 3.14159265f / 180.0f, c = std::cos(r), s = std::sin(r);
    return {c, s, -s, c, 0, 0};
}

// The plane spanned by axes u and v (in screen units), placed at origin o.
inline constexpr fv_affine axes(float ux, float uy, float vx, float vy, float ox, float oy) {
    return {ux, uy, vx, vy, ox, oy};
}

} // namespace fv
