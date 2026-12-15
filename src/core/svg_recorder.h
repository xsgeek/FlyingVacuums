// Writes a frame as SVG text: for tests and for reviewing what a style sends. Portable; it allocates, so it is never
// used in the frame loop.
#pragma once

#include <string>

#include "style.h"

namespace fv {

// Each instance becomes <use href="#RESOURCE" transform="matrix(...)"/>, with its tint and flags as attributes.
// Numbers are rounded to two places so the output is stable across compilers and processors.
std::string record_svg(const fv_frame& frame, const fv_style_info& info);

} // namespace fv
