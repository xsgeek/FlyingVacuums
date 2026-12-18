// Every Saver Style Module, in the order people see them: the built-in ones, then the scenes that were added. Portable C++20, no OS headers.
#pragma once

#include <cstddef>

#include "core/style.h"

namespace fv::styles {

const fv_style_api* const* all(std::size_t& count);
const fv_style_api* find(const char* id); // nullptr if there is no such module
const fv_style_api* default_style();

} // namespace fv::styles
