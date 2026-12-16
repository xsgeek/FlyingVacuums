// The modules and their options as JSON, for "/list-modules" and the host's list_modules tool. Portable C++20.
//
//   { "version": 1, "default": "vacuums", "modules": [ { "id": "vacuums", "name": "...", "description": "...",
//     "options": [ { "key": "style", "label": "Style", "kind": "choice", "default": "mix",
//                    "choices": [ { "value": "wings", "label": "Wings" }, ... ] },
//                  { "key": "count", "label": "Vacuums", "kind": "number", "default": 11, "min": 1, "max": 30,
//                    "step": 1 } ] } ] }
#pragma once

#include <cstddef>
#include <string>

#include "json.h"
#include "style.h"

namespace fv {

json::Value module_list(const fv_style_api* const* modules, std::size_t count, const char* default_id);

// Base64 (RFC 4648, with padding), for pictures sent as text.
std::string base64(const std::string& bytes);

} // namespace fv
