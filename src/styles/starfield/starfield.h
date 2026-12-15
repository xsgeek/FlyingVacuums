// Star Field and Star Field Warp: stars streaming out from the centre of the screen at a constant rate.
// Portable C++20, no OS headers.
//
// Star Field: each star grows wider as it nears the edge, to at most a third larger than it started.
// Star Field Warp: each star stretches into a streak along its travel, blue near the centre, white, then red near
// the edge.
//
// Settings (apply) for both: "speed" = 0.25..4 and "density" = 0.25..4 (1 is normal).
#pragma once

#include "core/style.h"

namespace fv::styles {

const fv_style_api* starfield();
const fv_style_api* starfield_warp();

} // namespace fv::styles
