// Scenes on disk: each is a folder with scene.json and its SVG pictures (docs/scene-format.md). Approved scenes live
// in %LOCALAPPDATA%\FlyingVacuums\modules\<id>; the host keeps drafts elsewhere and moves one here only when a
// person approves it.
#pragma once

#include <string>
#include <vector>

#include "core/style.h"

namespace fv::win {

std::wstring scenes_folder(); // %LOCALAPPDATA%\FlyingVacuums\modules

// Reads the scene in a folder, checks it, and adds it to the module list. nullptr, with errors, if it is not sound.
// With `expected_id`, the scene must have that id.
const fv_style_api* load_scene_folder(const std::wstring& folder, std::vector<std::string>& errors,
                                      const std::string& expected_id = {});

// Adds the scenes that come with the saver (Star Field II, Quiet Snow), then every approved one: those the host listed
// in approved.json, or every folder if there is no such file (an older host, or none). A scene with errors is left
// out and the errors are logged.
void load_installed_scenes();

} // namespace fv::win
