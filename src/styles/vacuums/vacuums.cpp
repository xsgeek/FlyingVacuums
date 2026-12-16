#include "vacuums.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

#include "core/affine.h"
#include "styles/art/rig.h"

namespace fv::styles {
namespace {

constexpr float pi = 3.14159265f;
constexpr int max_vacuums = 24;
constexpr int default_count = 11;
constexpr int low_count = 3; // the low mode: a few vacuums at a slow frame rate
constexpr int star_layers = 3;
constexpr int stars_per_layer = 50;
constexpr int cord_segments = 6;           // cubic Bezier pieces along the cord
constexpr int instances_per_vacuum = 24;   // jets: 8 smoke, 4 streaks, 6 cord, plug, 2 flames, body, beam
constexpr float plug_scale = 0.8165f;      // the plug and puffs are drawn in the plane of the screen-facing side

enum class Fleet { wings, jets, mix };

fv_sprite_def g_sprites[art::sprite_count];

const fv_option options[] = {
    {"style", "Flight", FV_OPTION_CHOICE, "wings|jets|mix", "Wings|Jets|Mix", 0, 0, 0, 2},
    {"count", "Vacuums", FV_OPTION_NUMBER, nullptr, nullptr, 1, max_vacuums, 1, default_count},
    {"speed", "Speed", FV_OPTION_NUMBER, nullptr, nullptr, 0.25f, 3, 0.05f, 1},
};

const fv_style_info* describe() {
    static fv_style_info info = [] {
        for (int i = 0; i < art::sprite_count; ++i) {
            g_sprites[i].resource = art::sprites[i].resource;
            for (int k = 0; k < 4; ++k) g_sprites[i].view_box[k] = art::sprites[i].view_box[k];
        }
        fv_style_info s{};
        s.id = "vacuums";
        s.name = "Before Light Flying Vacuums";
        s.description = "A fleet of 1950s vacuum cleaners with satin wings or twin jets, flying over a starry sky.";
        s.background[0] = 0.031f;
        s.background[1] = 0.047f;
        s.background[2] = 0.11f;
        s.sprite_count = art::sprite_count;
        s.sprites = g_sprites;
        s.bake_scale_per_height = 0.44f / 900.0f;
        s.max_instances = max_vacuums * instances_per_vacuum + star_layers * stars_per_layer;
        s.option_count = sizeof options / sizeof options[0];
        s.options = options;
        return s;
    }();
    return &info;
}

struct Random { // xorshift32: the same flight on every processor for a given seed
    uint32_t state;
    float next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) / 16777216.0f;
    }
};

struct Vacuum {
    bool jets;
    float depth; // 0 far .. 1 near
    float x, y, phase;
};

struct Star {
    float x, y, alpha, twinkle;
};

struct State {
    Random random;
    float width = 1280, height = 720, time = 0;
    float dir_x = 1, dir_y = 0;
    Fleet fleet = Fleet::mix;
    int count = default_count;
    float speed = 1;
    bool low = false;
    Vacuum vacuums[max_vacuums];
    Star stars[star_layers][stars_per_layer];

    float unit() const { return height / 900.0f; } // the art is sized for a 900-pixel-high screen
    float size(const Vacuum& v) const { return (0.14f + 0.3f * v.depth) * unit(); }
    float pace(const Vacuum& v) const { return (v.jets ? 260.0f : 140.0f) * (0.5f + v.depth) * speed * unit(); }
    int active() const { return low ? std::min(count, low_count) : count; }

    void spawn(Vacuum& v, bool anywhere) {
        // Pick a point on screen; a new arrival starts back along its path, just outside the top or left edge.
        const float sx = random.next() * width, sy = random.next() * height;
        const float margin = 250.0f * unit();
        const float to_left = (sx + margin) / dir_x, to_top = (sy + margin) / dir_y;
        const float back = anywhere ? 0.0f : (to_left < to_top ? to_left : to_top);
        v.x = sx - dir_x * back;
        v.y = sy - dir_y * back;
        v.phase = random.next();
    }

    void assign_kinds() {
        for (int i = 0; i < max_vacuums; ++i)
            vacuums[i].jets = fleet == Fleet::jets || (fleet == Fleet::mix && i % 3 == 2);
    }

    void build_fleet() {
        const int n = active();
        for (int i = 0; i < n; ++i) {
            Vacuum& v = vacuums[i];
            v.depth = n > 1 ? static_cast<float>(i) / (n - 1) : 0.6f; // stored far to near: the draw order
            spawn(v, true);
        }
        assign_kinds();
    }
};

art::Vec2 project(float x, float y, float z) {
    return {x * art::axis_x.x + y * art::axis_y.x + z * art::axis_z.x, x * art::axis_x.y + y * art::axis_y.y + z * art::axis_z.y};
}

void* create(uint32_t seed) {
    State* s = new (std::nothrow) State();
    if (!s) return nullptr;
    s->random.state = seed ? seed : 1u;
    const float len = std::sqrt(art::axis_x.x * art::axis_x.x + art::axis_x.y * art::axis_x.y);
    s->dir_x = art::axis_x.x / len;
    s->dir_y = art::axis_x.y / len;
    for (auto& layer : s->stars)
        for (Star& star : layer) star = {s->random.next(), s->random.next(), 0.3f + 0.6f * s->random.next(), s->random.next()};
    s->build_fleet();
    return s;
}

void resize(void* p, float width, float height) {
    State& s = *static_cast<State*>(p);
    const float sx = width / s.width, sy = height / s.height;
    for (Vacuum& v : s.vacuums) {
        v.x *= sx;
        v.y *= sy;
    }
    s.width = width;
    s.height = height;
}

void set_quality(void* p, int quality) {
    State& s = *static_cast<State*>(p);
    const bool low = quality == FV_QUALITY_LOW;
    if (low == s.low) return;
    s.low = low;
    s.build_fleet();
}

void update(void* p, float dt) {
    State& s = *static_cast<State*>(p);
    s.time += dt;
    const int n = s.active();
    for (int i = 0; i < n; ++i) {
        Vacuum& v = s.vacuums[i];
        const float step = s.pace(v) * dt;
        v.x += s.dir_x * step;
        v.y += s.dir_y * step;
        const float margin = 400.0f * s.unit();
        if (v.x > s.width + margin || v.y > s.height + margin) s.spawn(v, false);
    }
    // The stars drift back against the flight, the nearer layers faster: the sense of moving through the sky.
    for (int layer = 0; layer < star_layers; ++layer) {
        const float drift = (4.0f + 7.0f * layer * layer) * s.speed * dt * s.unit();
        for (Star& star : s.stars[layer]) {
            star.x -= s.dir_x * drift / s.width;
            star.y -= s.dir_y * drift / s.height;
            if (star.x < 0) star.x += 1;
            if (star.y < 0) star.y += 1;
        }
    }
}

fv_instance make(uint16_t sprite, const fv_affine& m, float alpha = 1.0f, uint16_t flags = 0) {
    fv_instance n{};
    n.m = m;
    n.tint[0] = n.tint[1] = n.tint[2] = 1.0f;
    n.tint[3] = alpha;
    n.sprite = sprite;
    n.flags = flags;
    return n;
}

void shade(fv_instance& n, float light) {
    n.tint[0] *= light;
    n.tint[1] *= light;
    n.tint[2] *= light;
}

fv_affine wing_matrix(float lift_deg, float scale, float side, art::Vec2 at) {
    const float a = lift_deg * pi / 180.0f, sa = std::sin(a), ca = std::cos(a);
    return axes(scale * art::axis_x.x, scale * art::axis_x.y,
                -scale * (sa * art::axis_y.x + side * ca * art::axis_z.x),
                -scale * (sa * art::axis_y.y + side * ca * art::axis_z.y), at.x, at.y);
}

// The cord: a few points of a travelling wave, joined by Catmull-Rom curves as cubic Bezier pieces.
void emit_cord(fv_frame& frame, const fv_affine& place, art::Vec2 root, float wave_phase, float light) {
    art::Vec2 pts[cord_segments + 1];
    for (int i = 0; i <= cord_segments; ++i) {
        const float u = static_cast<float>(i) / cord_segments, s = std::pow(u, 1.3f);
        const float w = 2 * pi * (1.4f * u - wave_phase);
        const art::Vec2 q = project(-art::cord_length * u, 20 * s * std::sin(w) - 26 * u * u, 14 * s * std::sin(w + 1.3f) + 22 * u);
        pts[i] = {root.x + q.x, root.y + q.y};
    }
    for (int i = 0; i < cord_segments; ++i) {
        const art::Vec2 a = pts[i > 0 ? i - 1 : 0], b = pts[i], c = pts[i + 1], d = pts[i + 2 <= cord_segments ? i + 2 : cord_segments];
        fv_instance n = make(art::cord, place, 1, FV_CURVE);
        const float shape[8] = {b.x, b.y, b.x + (c.x - a.x) / 6, b.y + (c.y - a.y) / 6,
                                c.x - (d.x - b.x) / 6, c.y - (d.y - b.y) / 6, c.x, c.y};
        std::memcpy(n.shape, shape, sizeof shape);
        shade(n, light);
        push(frame, n);
    }
    const art::Vec2 end = pts[cord_segments], before = pts[cord_segments - 1];
    const float angle = std::atan2(end.y - before.y, end.x - before.x) * 180.0f / pi;
    fv_instance plug = make(art::cord_plug, place * translate(end.x, end.y) * rotate_degrees(angle) * scale(plug_scale));
    shade(plug, light);
    push(frame, plug);
}

void emit(void* p, fv_frame* out) {
    const State& s = *static_cast<const State*>(p);
    fv_frame& frame = *out;
    const float t = s.time;

    if (!s.low) {
        for (int layer = 0; layer < star_layers; ++layer) {
            const float size = (0.11f + 0.075f * layer) * s.unit(); // 3.5 to 8 pixels across on a 900-pixel screen
            for (const Star& star : s.stars[layer]) {
                const float twinkle = 0.8f + 0.2f * std::sin(t * (1.1f + star.twinkle) + star.twinkle * 40);
                push(frame, make(art::star, translate(star.x * s.width, star.y * s.height) * scale(size), star.alpha * twinkle));
            }
        }
    }

    const fv_affine beam = axes(art::beam_scale * art::axis_x.x, art::beam_scale * art::axis_x.y,
                                art::beam_scale * art::axis_z.x, art::beam_scale * art::axis_z.y, 0, 0);
    const int n = s.active();
    for (int i = 0; i < n; ++i) {
        const Vacuum& v = s.vacuums[i];
        const float bob = 6.0f * s.unit() * std::sin(t * 0.8f + v.phase * 2 * pi);
        const fv_affine place = translate(v.x, v.y + bob) * scale(s.size(v));
        const float light = 0.62f + 0.38f * v.depth; // far vacuums sink a little into the night
        const float cord_phase = std::fmod(t * 1.3f + v.phase, 1.0f);

        // The bag and handle sway: a gentle bend up the body, rooted at the hood.
        fv_instance body = make(v.jets ? art::body_jets : art::body_wings, place, 1, FV_BEND);
        body.shape[0] = 5.0f;
        body.shape[1] = 0.6f;
        body.shape[2] = std::fmod(t * 0.9f + v.phase, 1.0f);
        body.shape[3] = 600.0f;
        shade(body, light);

        fv_instance glow = make(art::headlight_glow, place * translate(v.jets ? art::jets_beam.x : art::wings_beam.x,
                                                                      v.jets ? art::jets_beam.y : art::wings_beam.y) * beam,
                                1, FV_ADDITIVE);
        if (!v.jets) {
            const float cycle = t * 1.6f + v.phase;
            const float beat = art::wing_beat_deg * std::sin(2 * pi * cycle);
            auto wing = [&](float lift, float size, float side, art::Vec2 root, float tone) {
                fv_instance w = make(art::wing_metal, place * wing_matrix(lift + beat, size, side, root), 1, FV_BEND);
                w.shape[0] = 22.0f; // the tip lags the beat, so the wing curls
                w.shape[1] = 0.25f;
                w.shape[2] = std::fmod(cycle + 0.25f, 1.0f);
                w.shape[3] = 262.0f;
                shade(w, light * tone);
                w.tint[2] *= tone < 1 ? 1.09f : 1.0f; // the far wing is in shade, a little blue
                return w;
            };
            emit_cord(frame, place, art::wings_cord, cord_phase, light);
            push(frame, wing(art::wing_far_lift_deg, art::wing_far_scale, -1, art::wings_wing_far, 0.55f));
            push(frame, body);
            push(frame, glow);
            push(frame, wing(art::wing_near_lift_deg, art::wing_near_scale, 1, art::wings_wing_near, 1.0f));
            continue;
        }

        // Jets: smoke and streaks behind, the cord, the far flame, the body, the beam, the near flame.
        if (!s.low) {
            for (int side = 0; side < 2; ++side) {
                const art::Vec2 o = side ? art::jets_jet_near : art::jets_jet_far;
                const float cycle = std::fmod(t * 1.5f + v.phase + side * 0.5f, 1.0f);
                for (int k = 0; k < 4; ++k) {
                    const float u = (k + cycle) / 4.0f;
                    const art::Vec2 q = project(-150 - 260 * u, 10 + 30 * u, 0);
                    fv_instance puff = make(art::exhaust_puff, place * translate(o.x + q.x, o.y + q.y) *
                                                                   scale((0.35f + 0.6f * u) * plug_scale), 0.8f - 0.65f * u);
                    shade(puff, light);
                    push(frame, puff);
                }
            }
        }
        const float heading = std::atan2(art::axis_x.y, art::axis_x.x) * 180.0f / pi;
        const float streaks[4][3] = {{-120, 1.3f, 0.5f}, {-30, 0.9f, 0.4f}, {70, 1.4f, 0.45f}, {150, 1.0f, 0.3f}};
        for (const auto& streak : streaks) {
            const art::Vec2 q = project(-140, streak[0], 0);
            push(frame, make(art::speed_streak, place * translate(q.x, q.y) * rotate_degrees(heading) * scale(streak[1]),
                             streak[2] * light));
        }
        emit_cord(frame, place, art::jets_cord, cord_phase, light);
        const float flick = 0.85f + 0.2f * std::sin(t * 31 + v.phase * 7) + 0.08f * std::sin(t * 53);
        auto flame = [&](art::Vec2 at, float length) {
            fv_instance f = make(art::jet_flame, place * axes(-length * art::axis_x.x, -length * art::axis_x.y,
                                                              art::axis_z.x, art::axis_z.y, at.x, at.y),
                                 1, FV_ADDITIVE | FV_BEND | FV_BEND_ALONG_X);
            f.shape[0] = 3.0f; // the flame licks sideways
            f.shape[1] = 1.0f;
            f.shape[2] = std::fmod(t * 4.0f + v.phase, 1.0f);
            f.shape[3] = 126.0f;
            return f;
        };
        push(frame, flame(art::jets_jet_far, flick));
        push(frame, body);
        push(frame, glow);
        push(frame, flame(art::jets_jet_near, flick * 1.08f));
    }
}

bool equals(const char* a, const char* b) { return a && b && std::strcmp(a, b) == 0; }

int apply(void* p, const char* key, const char* value) {
    State& s = *static_cast<State*>(p);
    if (!value) return 0;
    if (equals(key, "style")) {
        if (equals(value, "wings")) s.fleet = Fleet::wings;
        else if (equals(value, "jets")) s.fleet = Fleet::jets;
        else if (equals(value, "mix")) s.fleet = Fleet::mix;
        else return 0;
        s.assign_kinds();
        return 1;
    }
    if (equals(key, "count")) {
        char* end = nullptr;
        const long n = std::strtol(value, &end, 10);
        if (end == value || *end || n < 1 || n > max_vacuums) return 0;
        s.count = static_cast<int>(n);
        s.build_fleet();
        return 1;
    }
    if (equals(key, "speed")) {
        char* end = nullptr;
        const float x = std::strtof(value, &end);
        if (end == value || *end || !(x >= 0.25f && x <= 3.0f)) return 0;
        s.speed = x;
        return 1;
    }
    return 0;
}

void destroy(void* p) { delete static_cast<State*>(p); }

const fv_style_api api = {FV_STYLE_ABI, describe, create, resize, set_quality, update, emit, apply, destroy};

} // namespace

const fv_style_api* vacuums() { return &api; }

} // namespace fv::styles
