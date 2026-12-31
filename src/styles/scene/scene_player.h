// The scene player: plays a Scene (scene.h) as a Saver Style Module. Each loaded scene gets its own module entry,
// so the registry, the settings and the MCP treat it like a built-in module. Portable C++20.
//
// Sprite 0 of every scene is SKY_FADE (art/parts/sky-fade.svg), for a two-colour sky; picture i is sprite i + 1,
// named "scene:<scene id>:<picture id>", which the platform resolves to the picture's SVG text.
#pragma once

#include <cstddef>

#include "core/style.h"
#include "scene.h"

namespace fv::scene {

inline constexpr std::size_t max_loaded = 32;

// Adds a scene whose pictures have their view boxes (set_picture). Returns its module, or nullptr if 32 scenes are
// loaded already or a module has its id. (A bundled scene may have a built-in module's id: it takes its place.)
const fv_style_api* add(Scene scene);

// The scenes added so far, in order.
std::size_t loaded();
const fv_style_api* loaded_at(std::size_t i);
const Scene* scene_of(const fv_style_api* api); // nullptr for a built-in module

// Forgets every scene (for tests).
void clear();

} // namespace fv::scene
