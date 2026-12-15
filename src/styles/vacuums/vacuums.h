// The vacuums style: a fleet of 1950s vacuum cleaners flying down to the lower right over a starry sky.
// Portable C++20, no OS headers.
//
// Settings (apply): "style" = wings | jets | mix, "count" = 1..24, "speed" = 0.25..3 (1 is normal).
#pragma once

#include "core/style.h"

namespace fv::styles {

const fv_style_api* vacuums();

} // namespace fv::styles
