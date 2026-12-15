#include "test_flight.h"

#include <cmath>
#include <cstdint>
#include <new>

#include "core/affine.h"
#include "styles/art/rig.h"

namespace fv::styles {
namespace {

constexpr int fleet_size = 11;
constexpr float pi = 3.14159265f;
constexpr int instances_per_vacuum = 16; // jets: 8 smoke, 4 streaks, 2 flames, body, beam

fv_sprite_def g_sprites[art::sprite_count];

const fv_style_info* describe() {
    static fv_style_info info = [] {
        for (int i = 0; i < art::sprite_count; ++i) {
            g_sprites[i].resource = art::sprites[i].resource;
            for (int k = 0; k < 4; ++k) g_sprites[i].view_box[k] = art::sprites[i].view_box[k];
        }
        fv_style_info s{};
        s.id = "test-flight";
        s.name = "Test flight";
        s.sprite_count = art::sprite_count;
        s.sprites = g_sprites;
        s.bake_scale_per_height = 0.44f / 900.0f;
        s.max_instances = fleet_size * instances_per_vacuum;
        return s;
    }();
    return &info;
}

struct Random { // xorshift32: the same fleet on every processor for a given seed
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

struct Fleet {
    Random random;
    float width = 1280, height = 720, time = 0;
    float dir_x, dir_y;
    Vacuum vacuums[fleet_size];

    float size(const Vacuum& v) const { return (0.14f + 0.3f * v.depth) * height / 900.0f; }
    float speed(const Vacuum& v) const { return (v.jets ? 260.0f : 140.0f) * (0.5f + v.depth) * height / 900.0f; }

    void spawn(Vacuum& v, bool anywhere) {
        // Pick a point on screen; a new arrival starts back along its path, just outside the top or left edge.
        const float sx = random.next() * width, sy = random.next() * height;
        const float margin = 250.0f * height / 900.0f;
        const float to_left = (sx + margin) / dir_x, to_top = (sy + margin) / dir_y;
        const float back = anywhere ? 0.0f : (to_left < to_top ? to_left : to_top);
        v.x = sx - dir_x * back;
        v.y = sy - dir_y * back;
    }
};

art::Vec2 project(float x, float y, float z) {
    return {x * art::axis_x.x + y * art::axis_y.x + z * art::axis_z.x, x * art::axis_x.y + y * art::axis_y.y + z * art::axis_z.y};
}

void* create(uint32_t seed) {
    Fleet* f = new (std::nothrow) Fleet();
    if (!f) return nullptr;
    f->random.state = seed ? seed : 1u;
    const float len = std::sqrt(art::axis_x.x * art::axis_x.x + art::axis_x.y * art::axis_x.y);
    f->dir_x = art::axis_x.x / len;
    f->dir_y = art::axis_x.y / len;
    for (int i = 0; i < fleet_size; ++i) {
        Vacuum& v = f->vacuums[i];
        v.jets = i % 3 == 2;
        v.depth = static_cast<float>(i) / (fleet_size - 1); // stored far to near: the draw order
        v.phase = f->random.next();
        f->spawn(v, true);
    }
    return f;
}

void resize(void* p, float width, float height) {
    Fleet& f = *static_cast<Fleet*>(p);
    const float sx = width / f.width, sy = height / f.height;
    for (Vacuum& v : f.vacuums) {
        v.x *= sx;
        v.y *= sy;
    }
    f.width = width;
    f.height = height;
}

void set_quality(void*, int) {}

void update(void* p, float dt) {
    Fleet& f = *static_cast<Fleet*>(p);
    f.time += dt;
    for (Vacuum& v : f.vacuums) {
        const float s = f.speed(v) * dt;
        v.x += f.dir_x * s;
        v.y += f.dir_y * s;
        const float margin = 400.0f * f.height / 900.0f;
        if (v.x > f.width + margin || v.y > f.height + margin) f.spawn(v, false);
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

fv_affine wing_matrix(float lift_deg, float scale, float side, art::Vec2 at) {
    const float a = lift_deg * pi / 180.0f, sa = std::sin(a), ca = std::cos(a);
    return axes(scale * art::axis_x.x, scale * art::axis_x.y,
                -scale * (sa * art::axis_y.x + side * ca * art::axis_z.x),
                -scale * (sa * art::axis_y.y + side * ca * art::axis_z.y), at.x, at.y);
}

void emit(void* p, fv_frame* frame) {
    const Fleet& f = *static_cast<const Fleet*>(p);
    for (const Vacuum& v : f.vacuums) {
        const fv_affine place = translate(v.x, v.y) * scale(f.size(v));
        const float t = f.time;
        const fv_affine beam = axes(art::beam_scale * art::axis_x.x, art::beam_scale * art::axis_x.y,
                                    art::beam_scale * art::axis_z.x, art::beam_scale * art::axis_z.y, 0, 0);
        if (!v.jets) {
            const float beat = art::wing_beat_deg * std::sin(2 * pi * (t * 1.6f + v.phase));
            fv_instance far = make(art::wing_metal, place * wing_matrix(art::wing_far_lift_deg + beat, art::wing_far_scale,
                                                                       -1, art::wings_wing_far));
            far.tint[0] = far.tint[1] = 0.55f;
            far.tint[2] = 0.6f;
            push(*frame, far);
            push(*frame, make(art::body_wings, place));
            push(*frame, make(art::headlight_glow, place * translate(art::wings_beam.x, art::wings_beam.y) * beam, 1, FV_ADDITIVE));
            push(*frame, make(art::wing_metal, place * wing_matrix(art::wing_near_lift_deg + beat, art::wing_near_scale, 1,
                                                                  art::wings_wing_near)));
            continue;
        }
        // Jets: smoke and streaks behind, the far flame, the body, the beam, the near flame.
        for (int side = 0; side < 2; ++side) {
            const art::Vec2 o = side ? art::jets_jet_near : art::jets_jet_far;
            const float cycle = std::fmod(t * 1.5f + v.phase + side * 0.5f, 1.0f);
            for (int i = 0; i < 4; ++i) {
                const float u = (i + cycle) / 4.0f;
                const art::Vec2 q = project(-150 - 260 * u, 10 + 30 * u, 0);
                push(*frame, make(art::exhaust_puff, place * translate(o.x + q.x, o.y + q.y) * scale((0.35f + 0.6f * u) * 0.8165f),
                                  0.8f - 0.65f * u));
            }
        }
        const float angle = std::atan2(art::axis_x.y, art::axis_x.x) * 180.0f / pi;
        const float streaks[4][3] = {{-120, 1.3f, 0.5f}, {-30, 0.9f, 0.4f}, {70, 1.4f, 0.45f}, {150, 1.0f, 0.3f}};
        for (const auto& s : streaks) {
            const art::Vec2 q = project(-140, s[0], 0);
            push(*frame, make(art::speed_streak, place * translate(q.x, q.y) * rotate_degrees(angle) * scale(s[1]), s[2]));
        }
        const float flick = 0.85f + 0.2f * std::sin(t * 31 + v.phase * 7) + 0.08f * std::sin(t * 53);
        auto flame = [&](art::Vec2 at, float length) {
            return make(art::jet_flame, place * axes(-length * art::axis_x.x, -length * art::axis_x.y, art::axis_z.x,
                                                     art::axis_z.y, at.x, at.y), 1, FV_ADDITIVE);
        };
        push(*frame, flame(art::jets_jet_far, flick));
        push(*frame, make(art::body_jets, place));
        push(*frame, make(art::headlight_glow, place * translate(art::jets_beam.x, art::jets_beam.y) * beam, 1, FV_ADDITIVE));
        push(*frame, flame(art::jets_jet_near, flick * 1.08f));
    }
}

int apply(void*, const char*, const char*) { return 0; }

void destroy(void* p) { delete static_cast<Fleet*>(p); }

const fv_style_api api = {FV_STYLE_ABI, describe, create, resize, set_quality, update, emit, apply, destroy};

} // namespace

const fv_style_api* test_flight() { return &api; }

} // namespace fv::styles
