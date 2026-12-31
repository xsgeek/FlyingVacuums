#include "registry.h"

#include <cstring>

#include "scene/scene_player.h"

namespace fv::styles {

const fv_style_api* const* all(std::size_t& count) {
    static const fv_style_api* list[scene::max_loaded];
    count = scene::loaded();
    for (std::size_t i = 0; i < count; ++i) list[i] = scene::loaded_at(i);
    return list;
}

const fv_style_api* find(const char* id) {
    std::size_t count = 0;
    const fv_style_api* const* list = all(count);
    for (std::size_t i = 0; i < count; ++i)
        if (id && std::strcmp(list[i]->describe()->id, id) == 0) return list[i];
    return nullptr;
}

const fv_style_api* default_style() {
    const fv_style_api* fleet = find("vacuums");
    return fleet ? fleet : scene::loaded_at(0);
}

} // namespace fv::styles
