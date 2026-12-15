#include "starfield.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

#include "core/affine.h"

namespace fv::styles {
namespace {

constexpr float pi = 3.14159265f;
constexpr int max_stars = 1200;
constexpr float stars_per_screen = 400; // at density 1 on a 1600 x 900 screen; more on bigger screens
constexpr float max_growth = 1.0f / 3.0f; // Star Field: never more than a third wider than at the start

enum Sprite : uint16_t { star_dot, warp_streak, sprite_count };
constexpr float dot_units = 32;     // star.svg is 32 units across
constexpr float streak_length = 100; // warp-streak.svg runs 100 units back from the star
constexpr float streak_width = 8;

const fv_sprite_def sprites[sprite_count] = {
    {"STAR", {-16, -16, 32, 32}},
    {"WARP_STREAK", {-100, -4, 100, 8}},
};

const fv_option options[] = {
    {"speed", "Speed", FV_OPTION_NUMBER, nullptr, nullptr, 0.25f, 4, 0.05f, 1},
    {"density", "Density", FV_OPTION_NUMBER, nullptr, nullptr, 0.25f, 4, 0.05f, 1},
};

fv_style_info make_info(bool warp) {
    fv_style_info s{};
    s.id = warp ? "starfield-warp" : "starfield";
    s.name = warp ? "Star Field Warp" : "Star Field";
    s.description = warp ? "Stars stream out from the centre and stretch into streaks, blue at the centre, white, then "
                           "red at the edges."
                         : "Stars stream out from the centre of the screen at a steady rate, growing a little as they "
                           "near the edges.";
    s.background[0] = s.background[1] = s.background[2] = 0;
    s.sprite_count = sprite_count;
    s.sprites = sprites;
    s.bake_scale_per_height = 0.45f / 900.0f;
    s.max_instances = max_stars * 2;
    s.option_count = sizeof options / sizeof options[0];
    s.options = options;
    return s;
}

const fv_style_info* describe_plain() {
    static const fv_style_info info = make_info(false);
    return &info;
}

const fv_style_info* describe_warp() {
    static const fv_style_info info = make_info(true);
    return &info;
}

struct Random { // xorshift32: the same sky on every processor for a given seed
    uint32_t state;
    float next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) / 16777216.0f;
    }
};

struct Star {
    float dx, dy;  // direction of travel from the centre
    float start;   // distance from the centre where it appeared
    float r;       // distance from the centre now
    float edge;    // distance from the centre to the screen edge along its direction
    float size;    // its own size, 0.6 to 1.4
    float bright;  // its own brightness, 0.5 to 1
};

struct State {
    bool warp = false;
    Random random{1};
    float width = 1280, height = 720;
    float speed = 1, density = 1;
    bool low = false;
    int count = 0;
    Star stars[max_stars];

    float unit() const { return (width < height ? width : height) / 900.0f; }
    float reach() const { return 0.5f * std::sqrt(width * width + height * height); } // centre to corner

    int wanted() const {
        const float n = stars_per_screen * density * (width * height) / (1600.0f * 900.0f) * (low ? 0.5f : 1.0f);
        return n < 20 ? 20 : n > max_stars ? max_stars : static_cast<int>(n);
    }

    void spawn(Star& s, bool anywhere) {
        const float a = 2 * pi * random.next();
        s.dx = std::cos(a);
        s.dy = std::sin(a);
        const float to_side = std::fabs(s.dx) > 1e-4f ? 0.5f * width / std::fabs(s.dx) : 1e9f;
        const float to_top = std::fabs(s.dy) > 1e-4f ? 0.5f * height / std::fabs(s.dy) : 1e9f;
        s.edge = to_side < to_top ? to_side : to_top;
        s.start = 0.03f * reach() * random.next();
        s.r = anywhere ? s.start + (s.edge - s.start) * random.next() : s.start;
        s.size = 0.6f + 0.8f * random.next();
        s.bright = 0.5f + 0.5f * random.next();
    }

    // How far along its way to the edge a star is: 0 where it appeared, 1 at the edge.
    float progress(const Star& s) const {
        const float t = (s.r - s.start) / (s.edge - s.start > 1 ? s.edge - s.start : 1);
        return t < 0 ? 0 : t > 1 ? 1 : t;
    }

    float trail(const Star& s) const { return warp ? (3 + 0.22f * reach() / unit() * progress(s)) * unit() : 0; }

    void fill() {
        const int n = wanted();
        for (int i = count; i < n; ++i) spawn(stars[i], true);
        count = n;
    }
};

void* create_with(uint32_t seed, bool warp) {
    State* s = new (std::nothrow) State();
    if (!s) return nullptr;
    s->warp = warp;
    s->random.state = seed ? seed : 1u;
    s->fill();
    return s;
}

void* create_plain(uint32_t seed) { return create_with(seed, false); }
void* create_warp(uint32_t seed) { return create_with(seed, true); }

void resize(void* p, float width, float height) {
    State& s = *static_cast<State*>(p);
    s.width = width;
    s.height = height;
    s.count = 0; // a new shape of screen: start a new sky
    s.fill();
}

void set_quality(void* p, int quality) {
    State& s = *static_cast<State*>(p);
    s.low = quality == FV_QUALITY_LOW;
    s.count = s.count < s.wanted() ? s.count : s.wanted();
    s.fill();
}

void update(void* p, float dt) {
    State& s = *static_cast<State*>(p);
    const float pace = (s.warp ? 0.4f : 0.22f) * s.reach() * s.speed; // pixels a second, the same for every star
    for (int i = 0; i < s.count; ++i) {
        Star& star = s.stars[i];
        star.r += pace * dt;
        if (star.r - s.trail(star) > star.edge + 12 * s.unit()) s.spawn(star, false);
    }
}

void emit(void* p, fv_frame* frame) {
    const State& s = *static_cast<const State*>(p);
    const float cx = 0.5f * s.width, cy = 0.5f * s.height;
    for (int i = 0; i < s.count; ++i) {
        const Star& star = s.stars[i];
        const float t = s.progress(star);
        const float x = cx + star.dx * star.r, y = cy + star.dy * star.r;
        const float appear = t < 0.06f ? t / 0.06f : 1.0f; // fade in, so no star pops into being
        fv_instance dot{};
        dot.sprite = star_dot;
        dot.flags = FV_ADDITIVE;
        dot.tint[0] = dot.tint[1] = dot.tint[2] = 1;
        dot.tint[3] = star.bright * appear;
        if (!s.warp) {
            const float across = 5.0f * s.unit() * star.size * (1 + max_growth * t); // pixels
            dot.m = translate(x, y) * scale(across / dot_units);
            push(*frame, dot);
            continue;
        }
        // Warp: blue near the centre, through white, to red at the edge.
        const float blue[3] = {0.55f, 0.72f, 1.0f}, red[3] = {1.0f, 0.42f, 0.3f};
        float colour[3];
        for (int k = 0; k < 3; ++k)
            colour[k] = t < 0.5f ? blue[k] + (1 - blue[k]) * (t / 0.5f) : 1 + (red[k] - 1) * ((t - 0.5f) / 0.5f);
        const float length = s.trail(star), wide = 2.4f * s.unit() * star.size;
        fv_instance streak = dot;
        streak.sprite = warp_streak;
        streak.m = axes(star.dx * length / streak_length, star.dy * length / streak_length,
                        -star.dy * wide / streak_width, star.dx * wide / streak_width, x, y);
        dot.m = translate(x, y) * scale(2.2f * wide / dot_units);
        for (int k = 0; k < 3; ++k) streak.tint[k] = dot.tint[k] = colour[k];
        push(*frame, streak);
        push(*frame, dot);
    }
}

bool equals(const char* a, const char* b) { return a && b && std::strcmp(a, b) == 0; }

int apply(void* p, const char* key, const char* value) {
    State& s = *static_cast<State*>(p);
    if (!value) return 0;
    char* end = nullptr;
    const float x = std::strtof(value, &end);
    if (end == value || *end || !(x >= 0.25f && x <= 4.0f)) return 0;
    if (equals(key, "speed")) {
        s.speed = x;
        return 1;
    }
    if (equals(key, "density")) {
        s.density = x;
        s.count = s.count < s.wanted() ? s.count : s.wanted();
        s.fill();
        return 1;
    }
    return 0;
}

void destroy(void* p) { delete static_cast<State*>(p); }

const fv_style_api plain_api = {FV_STYLE_ABI, describe_plain, create_plain, resize, set_quality, update, emit, apply, destroy};
const fv_style_api warp_api = {FV_STYLE_ABI, describe_warp, create_warp, resize, set_quality, update, emit, apply, destroy};

} // namespace

const fv_style_api* starfield() { return &plain_api; }
const fv_style_api* starfield_warp() { return &warp_api; }

} // namespace fv::styles
