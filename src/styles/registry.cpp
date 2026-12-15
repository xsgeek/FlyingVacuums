#include "registry.h"

#include <cstring>

#include "starfield/starfield.h"
#include "vacuums/vacuums.h"

namespace fv::styles {

const fv_style_api* const* all(std::size_t& count) {
    static const fv_style_api* const list[] = {vacuums(), starfield(), starfield_warp()};
    count = sizeof list / sizeof list[0];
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
