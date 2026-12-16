// Reading and writing the settings file, %LOCALAPPDATA%\FlyingVacuums\settings.json. What it holds, and how values
// are checked, is in core/settings_model.h.
#pragma once

#include <string>

#include "core/json.h"

namespace fv::win {

std::wstring settings_folder(); // %LOCALAPPDATA%\FlyingVacuums
std::wstring settings_path();

// Loads the settings. A missing or unreadable file gives an empty object (every module at its defaults).
json::Value load_settings();

// Saves them: written to a temporary file next to it, then moved over the old one.
bool save_settings(const json::Value& doc);

// The same for any JSON file the saver keeps (the activity rules). load_json_file: true only if the file was there
// and held JSON; save_json_file makes the folder if needed.
bool load_json_file(const std::wstring& path, json::Value& doc);
bool save_json_file(const std::wstring& path, const json::Value& doc);

} // namespace fv::win
