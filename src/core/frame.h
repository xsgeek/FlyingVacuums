// What a style sends each frame: a flat list of sprite instances. Portable C ABI, no OS headers.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A 2D affine transform: x' = a*x + c*y + e, y' = b*x + d*y + f.
typedef struct fv_affine {
    float a, b, c, d, e, f;
} fv_affine;

enum fv_instance_flags {
    FV_ADDITIVE = 1,    // adds light (flames, beams) instead of covering what is behind
    FV_BEND = 2,        // a bend-strip: shape = {amplitude, waves, phase, reach}, see below
    FV_BEND_ALONG_X = 4, // with FV_BEND: the bend runs along the sprite's x axis instead of its y axis
    FV_CURVE = 8,       // a curve: shape = four cubic Bezier control points x0, y0 .. x3, y3
};

// One sprite drawn once. The sprite's own view box is mapped through m to screen pixels.
//
// A bend-strip (FV_BEND) waves the sprite before m: each point moves across the bend axis by
//   amplitude * t^2 * sin(2 pi (waves * t - phase)),  t = min(1, distance from the origin along the axis / reach),
// so the origin (the part's root) stays put and the far end swings most. Wings and the bag bend this way.
//
// A curve (FV_CURVE) lays the sprite's texture along a cubic Bezier given in the sprite's own units (mapped
// through m): its x runs along the curve and its height is the strip's thickness. The cord is drawn this way.
typedef struct fv_instance {
    fv_affine m;
    float tint[4]; // multiplies the sprite's colour (r, g, b) and its opacity (a)
    float shape[8]; // for FV_BEND and FV_CURVE; zero otherwise
    uint16_t sprite;
    uint16_t flags;
    uint32_t reserved;
} fv_instance;

// The frame being built. The renderer owns the storage; a style only fills it, in back-to-front order.
typedef struct fv_frame {
    fv_instance* items;
    uint32_t count;
    uint32_t capacity;
    float width, height; // pixels
} fv_frame;

#ifdef __cplusplus
} // extern "C"

namespace fv {

inline bool push(fv_frame& frame, const fv_instance& instance) {
    if (frame.count >= frame.capacity) return false;
    frame.items[frame.count++] = instance;
    return true;
}

} // namespace fv
#endif
