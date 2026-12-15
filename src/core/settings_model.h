// The saved settings, checked against what each module accepts. Portable C++20, no OS headers, no file I/O: the
// platform reads and writes the file (on Windows, %LOCALAPPDATA%\FlyingVacuums\settings.json).
//
//   { "version": 1, "module": "vacuums",
//     "modules": { "vacuums": { "style": "mix", "count": 11, "speed": 1 }, "starfield": { "speed": 1 } } }
//
// Values that are missing, of the wrong kind or out of range fall back to the module's defaults. Keys this program
// does not know are kept.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "json.h"
#include "style.h"

namespace fv::settings {

inline constexpr int version = 1;

// The module to play: the saved one if it is one of known_ids, otherwise fallback.
std::string module_id(const json::Value& doc, const std::vector<std::string>& known_ids, const std::string& fallback);
void set_module_id(json::Value& doc, const std::string& id);

// The text to give apply() for one option: the saved value if it is valid, otherwise the default.
std::string option_text(const json::Value& doc, const char* module, const fv_option& option);

// Every option of a module, as key and text for apply(), in the module's order.
std::vector<std::pair<std::string, std::string>> options_for(const json::Value& doc, const fv_style_info& info);

// Saves one option's value: a choice as its string, a number as a number (snapped and clamped).
void set_option(json::Value& doc, const char* module, const fv_option& option, const std::string& text);

// The default text for an option, and helpers for choices.
std::string default_text(const fv_option& option);
std::vector<std::string> split_choices(const char* list);
std::string format_number(float value); // shortest form: "1", "0.25", "11"
float snap(const fv_option& option, float value);

} // namespace fv::settings
