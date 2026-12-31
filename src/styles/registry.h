// Every Saver Style Module, in the order people see them: the scenes that come with the saver, then the added ones.
// Portable C++20, no OS headers.
#pragma once

#include <cstddef>

#include "core/style.h"

namespace fv::styles {

const fv_style_api* const* all(std::size_t& count);
const fv_style_api* find(const char* id); // nullptr if there is no such module
const fv_style_api* default_style(); // the vacuums, or the first module without them; nullptr if there are none

} // namespace fv::styles
