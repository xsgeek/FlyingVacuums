// Cycle and Random: choices in the module list that play the other modules in turn, each for a time span, each with
// its own saved settings. They are not styles (they draw nothing themselves): the platform asks a Rotation which
// module to play and when to move on, and bakes and starts that module. Portable C++20, no OS headers.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/style.h"

namespace fv::styles {

const fv_style_api* cycle();         // id "cycle": in the order of the module list
const fv_style_api* random_order();  // id "random": a different module, picked at random, each time
bool is_rotation(const fv_style_api* api);

inline constexpr const char* rotation_minutes_key = "minutes";
inline constexpr float default_rotation_minutes = 5;

// What people choose from: every module (styles::all), then Cycle and Random.
const fv_style_api* const* choices(std::size_t& count);
const fv_style_api* find_choice(const char* id); // nullptr if there is no such choice

// Which module plays now, and when to move to the next. With a plain module it plays that one and never moves.
class Rotation {
public:
    // seed: where Random starts (any number; 0 is taken as 1).
    void start(const fv_style_api* choice, float minutes, uint32_t seed);
    void set_minutes(float minutes); // from the option's text, as apply() would take it; keeps the time played so far
    bool set_minutes(const char* text);
    // Picks up where an earlier run stopped: `module` (by id) has already played `seconds` of its time span. Ignored
    // if the module is gone; if its time is up, the next one plays. Call it after start().
    void resume(const char* module, float seconds);
    const fv_style_api* current() const { return current_; }
    bool rotating() const { return rotation_ != nullptr; }
    const fv_style_api* rotation() const { return rotation_; }
    float minutes() const { return minutes_; }
    float played() const { return played_; } // seconds the current module has played
    // Moves time on. True when it has moved to another module (current() is the new one).
    bool update(float dt);

private:
    const fv_style_api* next();
    const fv_style_api* rotation_ = nullptr;
    const fv_style_api* current_ = nullptr;
    float minutes_ = default_rotation_minutes;
    float played_ = 0; // seconds the current module has played
    uint32_t random_ = 1;
};

} // namespace fv::styles
