#include "rotation.h"

#include <cstdlib>
#include <cstring>

#include "registry.h"

namespace fv::styles {
namespace {

const fv_option options[] = {
    {rotation_minutes_key, "Time span (minutes)", FV_OPTION_NUMBER, nullptr, nullptr, 1, 120, 1, default_rotation_minutes},
};

fv_style_info make_info(bool random) {
    fv_style_info s{};
    s.id = random ? "random" : "cycle";
    s.name = random ? "Random" : "Cycle";
    s.description = random ? "Plays a module picked at random, a different one each time, for the time span, each with "
                             "its own settings."
                           : "Plays each module in turn, in the order of this list, for the time span, each with its own "
                             "settings.";
    s.option_count = 1;
    s.options = options;
    return s;
}

const fv_style_info* describe_cycle() {
    static const fv_style_info info = make_info(false);
    return &info;
}

const fv_style_info* describe_random() {
    static const fv_style_info info = make_info(true);
    return &info;
}

// The rest of the interface is never used to draw: the platform plays the module a Rotation picks instead.
int dummy_state = 0;
void* create(uint32_t) { return &dummy_state; }
void resize(void*, float, float) {}
void set_quality(void*, int) {}
void update(void*, float) {}
void emit(void*, fv_frame*) {}

bool parse_minutes(const char* text, float& minutes) {
    if (!text) return false;
    char* end = nullptr;
    const float x = std::strtof(text, &end);
    if (end == text || *end || !(x >= options[0].min && x <= options[0].max)) return false;
    minutes = x;
    return true;
}

int apply(void*, const char* key, const char* value) {
    float minutes;
    return key && std::strcmp(key, rotation_minutes_key) == 0 && parse_minutes(value, minutes) ? 1 : 0;
}
void destroy(void*) {}

const fv_style_api cycle_api = {FV_STYLE_ABI, describe_cycle, create, resize, set_quality, update, emit, apply, destroy};
const fv_style_api random_api = {FV_STYLE_ABI, describe_random, create, resize, set_quality, update, emit, apply, destroy};

} // namespace

const fv_style_api* cycle() { return &cycle_api; }
const fv_style_api* random_order() { return &random_api; }
bool is_rotation(const fv_style_api* api) { return api == &cycle_api || api == &random_api; }

const fv_style_api* const* choices(std::size_t& count) {
    static const fv_style_api* list[64];
    std::size_t n = 0;
    const fv_style_api* const* modules = all(n);
    count = 0;
    for (std::size_t i = 0; i < n && count < 62; ++i) list[count++] = modules[i];
    list[count++] = cycle();
    list[count++] = random_order();
    return list;
}

const fv_style_api* find_choice(const char* id) {
    if (!id) return nullptr;
    if (std::strcmp(id, "cycle") == 0) return cycle();
    if (std::strcmp(id, "random") == 0) return random_order();
    return find(id);
}

void Rotation::start(const fv_style_api* choice, float minutes, uint32_t seed) {
    random_ = seed ? seed : 1u;
    played_ = 0;
    set_minutes(minutes);
    rotation_ = is_rotation(choice) ? choice : nullptr;
    current_ = nullptr;
    current_ = rotation_ ? next() : choice;
}

void Rotation::set_minutes(float minutes) {
    minutes_ = minutes < options[0].min ? options[0].min : minutes > options[0].max ? options[0].max : minutes;
}

bool Rotation::set_minutes(const char* text) {
    float minutes;
    if (!parse_minutes(text, minutes)) return false;
    set_minutes(minutes);
    return true;
}

void Rotation::resume(const char* module, float seconds) {
    if (!rotation_ || !module) return;
    std::size_t count = 0;
    const fv_style_api* const* modules = all(count);
    for (std::size_t i = 0; i < count; ++i)
        if (std::strcmp(modules[i]->describe()->id, module) == 0) {
            current_ = modules[i];
            played_ = 0;
            update(seconds > 0 ? seconds : 0);
            return;
        }
}

bool Rotation::update(float dt) {
    if (!rotation_) return false;
    played_ += dt;
    if (played_ < minutes_ * 60) return false;
    played_ = 0;
    const fv_style_api* was = current_;
    current_ = next();
    return current_ != was;
}

const fv_style_api* Rotation::next() {
    std::size_t count = 0;
    const fv_style_api* const* modules = all(count);
    if (count == 0) return nullptr;
    std::size_t at = count; // where the current module is in the list; count if none
    for (std::size_t i = 0; i < count; ++i)
        if (modules[i] == current_) at = i;
    if (rotation_ == &cycle_api) return modules[at == count ? 0 : (at + 1) % count];
    if (count == 1) return modules[0];
    // Random: any module but the current one, each as likely.
    random_ ^= random_ << 13;
    random_ ^= random_ >> 17;
    random_ ^= random_ << 5;
    const std::size_t others = at == count ? count : count - 1;
    std::size_t pick = random_ % others;
    if (at != count && pick >= at) ++pick;
    return modules[pick];
}

} // namespace fv::styles
