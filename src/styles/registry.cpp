#include "registry.h"

#include <cstring>

#include "scene/scene_player.h"
#include "starfield/starfield.h"
#include "vacuums/vacuums.h"

namespace fv::styles {

const fv_style_api* const* all(std::size_t& count) {
    // The built-in modules, then the scenes that were added (scene/scene_player.h).
    static const fv_style_api* list[3 + scene::max_loaded];
    // A scene with a built-in module's id plays instead of it: the star fields are scenes now, and their C++ is only
    // here until the scenes are approved.
    count = 0;
    for (const fv_style_api* built_in : {vacuums(), starfield(), starfield_warp()}) {
        bool replaced = false;
        for (std::size_t i = 0; i < scene::loaded(); ++i)
            replaced = replaced || std::strcmp(scene::loaded_at(i)->describe()->id, built_in->describe()->id) == 0;
        if (!replaced) list[count++] = built_in;
    }
    for (std::size_t i = 0; i < scene::loaded(); ++i) list[count++] = scene::loaded_at(i);
    return list;
}

const fv_style_api* find(const char* id) {
    std::size_t count = 0;
    const fv_style_api* const* list = all(count);
    for (std::size_t i = 0; i < count; ++i)
        if (id && std::strcmp(list[i]->describe()->id, id) == 0) return list[i];
    return nullptr;
}

const fv_style_api* default_style() { return vacuums(); }

} // namespace fv::styles
