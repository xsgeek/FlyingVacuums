#include "scene_player.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <utility>

#include "core/affine.h"
#include "styles/registry.h"

namespace fv::scene {
namespace {

constexpr float pi = 3.14159265f;
constexpr int sky_sprite = 0;
constexpr float sky_units = 100; // sky-fade.svg is 100 x 100
constexpr int area_least = 20;   // things in a group counted by area, however small the screen

// Which of a thing's random draws (u) each value uses.
enum Draw : int { d_size, d_opacity, d_depth, d_tint, d_speed, d_angle, d_sway, d_sway_rate, d_radius, d_turn, d_grow,
                  d_swirl, d_animations, draw_count = d_animations + 3 * static_cast<int>(max_animations) };

struct Slot {
    Scene scene;
    std::vector<std::string> names; // sprite resource names
    std::vector<fv_sprite_def> sprites;
    std::vector<fv_option> options;
    fv_style_info info{};
    fv_style_api api{};
};

std::unique_ptr<Slot> slots[max_loaded];
std::size_t slot_count = 0;

struct Random { // xorshift32: the same scene on every processor for a given seed
    uint32_t state;
    float next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) / 16777216.0f;
    }
};

struct Thing {
    float u[draw_count];
    float phase[max_animations + 1];
    float x, y;       // drift, fall, wander, still: where it is; fall: x is where it sways about
    float heading;    // wander: degrees
    float r, theta;   // orbit, radiate: from the centre; theta in radians
    float born;       // radiate: the distance it started at
    float end;        // radiate: the distance it goes to
    float along;      // path: pixels along the path
};

struct GroupState {
    int first = 0, capacity = 0, count = 0;
    float path[max_path_points + 1][2]; // in pixels, with the first point again at the end when closed
    float cumulative[max_path_points + 1];
    int path_points = 0;
};

struct State {
    const Slot* slot = nullptr;
    Random random{1};
    float width = 1280, height = 720;
    float clock = 0;
    bool low = false;
    float values[2 + max_options]; // the options now: speed, density, then the scene's own
    std::vector<Thing> things;
    std::vector<GroupState> groups;

    const Scene& scene() const { return slot->scene; }
    float speed() const { return values[0]; }
    float density() const { return values[1]; }
    float reach() const { return 0.5f * std::sqrt(width * width + height * height); }

    int wanted(const Group& g, const GroupState& gs) const {
        float n = static_cast<float>(g.count) * density() * (low ? 0.5f : 1.0f);
        if (g.most == 0) return std::clamp(static_cast<int>(std::lround(n)), 1, gs.capacity);
        n *= width * height / (1600.0f * 900.0f);
        return std::clamp(static_cast<int>(std::min(n, static_cast<float>(gs.capacity))), std::min(area_least, g.count), gs.capacity);
    }

    float size_px(const Group& g, const Thing& t) const {
        return g.size.at(t.u[d_size], values) * (g.short_side ? std::min(width, height) : height) * g.depth.at(t.u[d_depth], values);
    }

    // What a radiating group's speed and streak lengths are shares of.
    float measure(const Group& g) const { return g.to_edge ? reach() : height; }

    // How far a thing going out at an angle goes.
    float end_of(const Group& g, float theta) const {
        if (!g.to_edge) return reach();
        const float c = std::fabs(std::cos(theta)), s = std::fabs(std::sin(theta));
        return std::min(c > 1e-4f ? 0.5f * width / c : 1e9f, s > 1e-4f ? 0.5f * height / s : 1e9f);
    }

    // radiate: 0 where it started, 1 at its end.
    static float progress(const Thing& t) {
        const float span = t.end - t.born;
        return std::clamp(span > 1 ? (t.r - t.born) / span : 1.0f, 0.0f, 1.0f);
    }

    float streak_px(const Group& g, const Part& part, const Thing& t) const {
        return (part.length[0] + (part.length[1] - part.length[0]) * progress(t)) * measure(g) * g.depth.at(t.u[d_depth], values);
    }

    void layout_path(const Group& g, GroupState& gs) {
        gs.path_points = 0;
        if (g.motion != Motion::path) return;
        float length = 0;
        const std::size_t n = g.points.size();
        for (std::size_t i = 0; i <= n; ++i) {
            if (i == n && !g.closed) break;
            const auto& p = g.points[i % n];
            const int k = gs.path_points++;
            gs.path[k][0] = p[0] * width;
            gs.path[k][1] = p[1] * height;
            if (k > 0) length += std::hypot(gs.path[k][0] - gs.path[k - 1][0], gs.path[k][1] - gs.path[k - 1][1]);
            gs.cumulative[k] = length;
        }
    }

    float path_length(const GroupState& gs) const { return gs.path_points > 1 ? gs.cumulative[gs.path_points - 1] : 0; }

    void path_point(const GroupState& gs, float along, float& x, float& y) const {
        const float length = path_length(gs);
        if (length <= 0) {
            x = gs.path_points ? gs.path[0][0] : 0;
            y = gs.path_points ? gs.path[0][1] : 0;
            return;
        }
        along = std::fmod(along, length);
        if (along < 0) along += length;
        int k = 1;
        while (k < gs.path_points - 1 && gs.cumulative[k] < along) ++k;
        const float segment = gs.cumulative[k] - gs.cumulative[k - 1];
        const float f = segment > 0 ? (along - gs.cumulative[k - 1]) / segment : 0;
        x = gs.path[k - 1][0] + (gs.path[k][0] - gs.path[k - 1][0]) * f;
        y = gs.path[k - 1][1] + (gs.path[k][1] - gs.path[k - 1][1]) * f;
    }

    void spawn(const Group& g, const GroupState& gs, Thing& t, bool anywhere) {
        for (float& u : t.u) u = random.next();
        for (float& p : t.phase) p = random.next();
        const float margin = size_px(g, t);
        t.x = random.next() * width;
        t.y = random.next() * height;
        t.heading = 360 * random.next();
        t.theta = 2 * pi * random.next();
        t.r = g.radius.at(t.u[d_radius], values) * height;
        t.along = random.next() * std::max(1.0f, path_length(gs));
        if (g.motion == Motion::fall && !anywhere) t.y = -margin;
        if (g.motion == Motion::radiate) {
            t.end = end_of(g, t.theta);
            t.born = 0.03f * reach() * random.next();
            t.r = anywhere ? t.born + (t.end - t.born) * random.next() : t.born;
        }
    }

    void fill(std::size_t gi, bool anywhere) {
        const Group& g = scene().groups[gi];
        GroupState& gs = groups[gi];
        const int n = wanted(g, gs);
        for (int i = gs.count; i < n; ++i) spawn(g, gs, things[static_cast<std::size_t>(gs.first + i)], anywhere);
        gs.count = n;
    }

    void fill_all(bool anywhere) {
        for (std::size_t gi = 0; gi < groups.size(); ++gi) fill(gi, anywhere);
    }
};

void* create_in(std::size_t index, uint32_t seed) {
    if (index >= slot_count || !slots[index]) return nullptr;
    State* s = new (std::nothrow) State();
    if (!s) return nullptr;
    s->slot = slots[index].get();
    s->random.state = seed ? seed : 1u;
    const Scene& scene = s->scene();
    for (std::size_t i = 0; i < scene.options.size(); ++i) s->values[i] = scene.options[i].initial;
    int first = 0;
    s->groups.resize(scene.groups.size());
    for (std::size_t gi = 0; gi < scene.groups.size(); ++gi) {
        GroupState& gs = s->groups[gi];
        gs.first = first;
        gs.capacity = scene.capacity(scene.groups[gi]);
        first += gs.capacity;
        s->layout_path(scene.groups[gi], gs);
    }
    s->things.resize(static_cast<std::size_t>(first));
    s->fill_all(true);
    return s;
}

template <std::size_t N>
const fv_style_info* describe_slot() {
    return &slots[N]->info;
}
template <std::size_t N>
void* create_slot(uint32_t seed) {
    return create_in(N, seed);
}

void resize(void* p, float width, float height) {
    State& s = *static_cast<State*>(p);
    s.width = width;
    s.height = height;
    for (std::size_t gi = 0; gi < s.groups.size(); ++gi) {
        s.groups[gi].count = 0; // a new shape of screen: start again
        s.layout_path(s.scene().groups[gi], s.groups[gi]);
    }
    s.fill_all(true);
}

void set_quality(void* p, int quality) {
    State& s = *static_cast<State*>(p);
    s.low = quality == FV_QUALITY_LOW;
    for (std::size_t gi = 0; gi < s.groups.size(); ++gi) {
        GroupState& gs = s.groups[gi];
        gs.count = std::min(gs.count, s.wanted(s.scene().groups[gi], gs));
        s.fill(gi, true);
    }
}

void wrap(float& v, float low, float high) {
    const float span = high - low;
    if (span <= 0) return;
    if (v < low) v += span * std::ceil((low - v) / span);
    else if (v > high) v -= span * std::ceil((v - high) / span);
}

void update(void* p, float dt) {
    State& s = *static_cast<State*>(p);
    const float pace = dt * s.speed();
    s.clock += pace;
    const Scene& scene = s.scene();
    for (std::size_t gi = 0; gi < scene.groups.size(); ++gi) {
        const Group& g = scene.groups[gi];
        const GroupState& gs = s.groups[gi];
        for (int i = 0; i < gs.count; ++i) {
            Thing& t = s.things[static_cast<std::size_t>(gs.first + i)];
            const float depth = g.depth.at(t.u[d_depth], s.values);
            const float v = g.speed.at(t.u[d_speed], s.values) * s.measure(g) * depth * pace; // pixels this step
            const float margin = s.size_px(g, t) * (g.motion == Motion::radiate ? g.grow.at(t.u[d_grow], s.values) : 1);
            switch (g.motion) {
            case Motion::still: break;
            case Motion::drift: {
                const float a = g.angle.at(t.u[d_angle], s.values) * pi / 180;
                t.x += std::cos(a) * v;
                t.y += std::sin(a) * v;
                wrap(t.x, -margin, s.width + margin);
                wrap(t.y, -margin, s.height + margin);
                break;
            }
            case Motion::fall:
                t.y += v;
                if (t.y > s.height + margin) s.spawn(g, gs, t, false);
                break;
            case Motion::orbit:
                t.theta += g.speed.at(t.u[d_speed], s.values) * pi / 180 * pace;
                break;
            case Motion::wander: {
                t.heading += g.turn.at(t.u[d_turn], s.values) * std::sin(s.clock * 0.9f + 6.2832f * t.phase[0]) * pace;
                const float a = t.heading * pi / 180;
                t.x += std::cos(a) * v;
                t.y += std::sin(a) * v;
                wrap(t.x, -margin, s.width + margin);
                wrap(t.y, -margin, s.height + margin);
                break;
            }
            case Motion::path: t.along += v; break;
            case Motion::radiate: {
                t.r += v;
                const float turned = g.swirl.at(t.u[d_swirl], s.values) * pi / 180 * pace; // y points down: + is clockwise
                t.theta += turned;
                if (turned != 0) t.end = s.end_of(g, t.theta);
                float trail = 0; // a streak leaves the screen last
                for (const Part& part : g.parts)
                    if (part.streak) trail = std::max(trail, s.streak_px(g, part, t));
                if (t.r - trail > t.end + margin) s.spawn(g, gs, t, false);
                break;
            }
            }
        }
    }
}

void emit(void* p, fv_frame* frame) {
    const State& s = *static_cast<const State*>(p);
    const Scene& scene = s.scene();
    if (scene.sky_top != scene.sky_bottom) {
        fv_instance sky{};
        sky.sprite = sky_sprite;
        sky.m = axes(s.width / sky_units, 0, 0, s.height / sky_units, 0, 0);
        for (int k = 0; k < 3; ++k) sky.tint[k] = scene.sky_bottom[static_cast<std::size_t>(k)];
        sky.tint[3] = 1;
        push(*frame, sky);
    }
    const float cx = 0.5f * s.width, cy = 0.5f * s.height;
    for (std::size_t gi = 0; gi < scene.groups.size(); ++gi) {
        const Group& g = scene.groups[gi];
        const GroupState& gs = s.groups[gi];
        for (int i = 0; i < gs.count; ++i) {
            const Thing& t = s.things[static_cast<std::size_t>(gs.first + i)];
            float x = t.x, y = t.y, size = s.size_px(g, t), angle = 0, alpha = g.opacity.at(t.u[d_opacity], s.values);
            std::array<float, 3> along{1, 1, 1}; // the colour along the way out
            switch (g.motion) {
            case Motion::fall:
                x = t.x + g.sway.at(t.u[d_sway], s.values) * s.height *
                              std::sin(2 * pi * (g.sway_rate.at(t.u[d_sway_rate], s.values) * s.clock + t.phase[0]));
                break;
            case Motion::orbit:
                x = cx + t.r * std::cos(t.theta);
                y = cy + t.r * std::sin(t.theta);
                break;
            case Motion::path: s.path_point(gs, t.along, x, y); break;
            case Motion::radiate: {
                x = cx + t.r * std::cos(t.theta);
                y = cy + t.r * std::sin(t.theta);
                const float progress = State::progress(t);
                size *= 1 + (g.grow.at(t.u[d_grow], s.values) - 1) * progress;
                if (progress < 0.06f) alpha *= progress / 0.06f; // fade in, so nothing pops into being
                if (!g.tints.empty()) {
                    const float place = progress * static_cast<float>(g.tints.size() - 1);
                    const std::size_t from = std::min(static_cast<std::size_t>(place), g.tints.size() - 2);
                    const float f = place - static_cast<float>(from);
                    for (std::size_t k = 0; k < 3; ++k) along[k] = g.tints[from][k] + (g.tints[from + 1][k] - g.tints[from][k]) * f;
                }
                break;
            }
            default: break;
            }
            fv_instance item{};
            item.flags = g.additive ? FV_ADDITIVE : 0;
            const Animate* bending = nullptr;
            float bend_depth = 0, bend_cycle = 0, bend_waves = 0;
            for (std::size_t k = 0; k < g.animations.size(); ++k) {
                const Animate& a = g.animations[k];
                const int base = d_animations + 3 * static_cast<int>(k);
                const float rate = a.rate.at(t.u[base], s.values), depth = a.depth.at(t.u[base + 1], s.values);
                const float cycle = rate * s.clock + t.phase[k + 1];
                switch (a.type) {
                case Animation::spin: angle += 360 * t.phase[k + 1] + a.speed.at(t.u[base], s.values) * s.clock; break;
                case Animation::pulse: size *= 1 + depth * std::sin(2 * pi * cycle); break;
                case Animation::fade: alpha *= 1 - depth * (0.5f + 0.5f * std::sin(2 * pi * cycle)); break;
                case Animation::twinkle:
                    alpha *= 1 - depth * (0.5f + 0.5f * std::sin(2 * pi * cycle) * std::sin(2 * pi * cycle * 0.37f + 1.3f));
                    break;
                case Animation::bend:
                case Animation::flap:
                    bending = &a;
                    bend_depth = depth;
                    bend_cycle = cycle - std::floor(cycle);
                    bend_waves = a.waves.at(t.u[base + 2], s.values);
                    break;
                }
            }
            const float mix = t.u[d_tint];
            for (std::size_t k = 0; k < 3; ++k) item.tint[k] = (g.tint_low[k] + (g.tint_high[k] - g.tint_low[k]) * mix) * along[k];
            const fv_affine place = translate(x, y) * rotate_degrees(angle);
            for (const Part& part : g.parts) {
                const float* vb = scene.pictures[static_cast<std::size_t>(part.picture)].view_box;
                item.sprite = static_cast<uint16_t>(part.picture + 1);
                item.tint[3] = std::clamp(alpha * part.opacity, 0.0f, 1.0f);
                if (bending) {
                    const bool along_x = bending->type == Animation::flap;
                    const float reach = along_x ? vb[2] : vb[3];
                    item.flags |= FV_BEND | (along_x ? FV_BEND_ALONG_X : 0);
                    item.shape[0] = bend_depth * reach;
                    item.shape[1] = bend_waves;
                    item.shape[2] = bend_cycle;
                    item.shape[3] = reach;
                }
                fv_affine at = place;
                if (part.at[0] != 0 || part.at[1] != 0) at = at * translate(part.at[0] * size, part.at[1] * size);
                const float unit = size * part.scale / vb[3];
                if (part.streak) {
                    // Along the way it moves: outward, and round the centre with the swirl.
                    const float out = g.speed.at(t.u[d_speed], s.values) * s.measure(g) * g.depth.at(t.u[d_depth], s.values);
                    const float round = g.swirl.at(t.u[d_swirl], s.values) * pi / 180 * t.r;
                    const float fast = std::hypot(out, round);
                    const float o = fast > 0 ? out / fast : 1, r = fast > 0 ? round / fast : 0;
                    const float c = std::cos(t.theta), n = std::sin(t.theta);
                    const float dx = c * o - n * r, dy = n * o + c * r;
                    const float stretch = s.streak_px(g, part, t) / vb[2];
                    item.m = axes(dx * stretch, dy * stretch, -dy * unit, dx * unit, at.e, at.f);
                } else {
                    if (part.angle != 0) at = at * rotate_degrees(part.angle);
                    item.m = at * scale(unit);
                }
                push(*frame, item);
            }
        }
    }
}

int apply(void* p, const char* key, const char* value) {
    State& s = *static_cast<State*>(p);
    if (!key || !value) return 0;
    const Scene& scene = s.scene();
    for (std::size_t i = 0; i < scene.options.size(); ++i) {
        const Option& o = scene.options[i];
        if (o.key != key) continue;
        char* end = nullptr;
        const float x = std::strtof(value, &end);
        if (end == value || *end || !(x >= o.min && x <= o.max)) return 0;
        s.values[i] = x;
        if (i == 1) // density
            for (std::size_t gi = 0; gi < s.groups.size(); ++gi) {
                GroupState& gs = s.groups[gi];
                gs.count = std::min(gs.count, s.wanted(scene.groups[gi], gs));
                s.fill(gi, true);
            }
        return 1;
    }
    return 0;
}

void destroy(void* p) { delete static_cast<State*>(p); }

// The largest a picture is ever drawn, in screen heights, so the art is baked sharp enough.
float largest(const Scene& scene, const Number& n, float fallback = 0) {
    if (n.option >= 0) return scene.options[static_cast<std::size_t>(n.option)].max;
    return std::max(n.high, fallback);
}

using Describe = const fv_style_info* (*)();
using Create = void* (*)(uint32_t);

template <std::size_t... N>
std::pair<Describe, Create> entry(std::size_t i, std::index_sequence<N...>) {
    std::pair<Describe, Create> out{nullptr, nullptr};
    ((i == N ? (out = {describe_slot<N>, create_slot<N>}, 0) : 0), ...);
    return out;
}

} // namespace

const fv_style_api* add(Scene scene) {
    // A bundled scene takes the place of the built-in module with its id (registry.cpp); no other scene may.
    const fv_style_api* same = fv::styles::find(scene.id.c_str());
    if (slot_count >= max_loaded || (same && (!scene.bundled || scene_of(same)))) return nullptr;
    auto slot = std::make_unique<Slot>();
    slot->scene = std::move(scene);
    Slot& s = *slot;
    const Scene& sc = s.scene;
    s.names.push_back("SKY_FADE");
    for (const Picture& picture : sc.pictures) s.names.push_back("scene:" + sc.id + ":" + picture.id);
    s.sprites.push_back({nullptr, {0, 0, sky_units, sky_units}});
    for (const Picture& picture : sc.pictures)
        s.sprites.push_back({nullptr, {picture.view_box[0], picture.view_box[1], picture.view_box[2], picture.view_box[3]}});
    for (std::size_t i = 0; i < s.sprites.size(); ++i) s.sprites[i].resource = s.names[i].c_str();
    for (const Option& o : sc.options)
        s.options.push_back({o.key.c_str(), o.label.c_str(), FV_OPTION_NUMBER, nullptr, nullptr, o.min, o.max, o.step, o.initial});

    float per_height = 0.1f / 900.0f; // the sky
    uint32_t instances = 1;
    for (const Group& g : sc.groups) {
        float biggest = largest(sc, g.size) * largest(sc, g.depth, 1);
        if (g.motion == Motion::radiate) biggest *= std::max(1.0f, largest(sc, g.grow, 1));
        for (const Animate& a : g.animations)
            if (a.type == Animation::pulse) biggest *= 1 + largest(sc, a.depth);
        // A streak is baked for its width: along its length it is only a fade.
        for (const Part& part : g.parts)
            per_height = std::max(per_height, biggest * part.scale / sc.pictures[static_cast<std::size_t>(part.picture)].view_box[3]);
        instances += static_cast<uint32_t>(sc.capacity(g)) * static_cast<uint32_t>(g.parts.size());
    }

    s.info.id = sc.id.c_str();
    s.info.name = sc.name.c_str();
    s.info.description = sc.description.c_str();
    for (std::size_t k = 0; k < 3; ++k) s.info.background[k] = sc.sky_top[k];
    s.info.sprite_count = static_cast<uint32_t>(s.sprites.size());
    s.info.sprites = s.sprites.data();
    s.info.bake_scale_per_height = per_height;
    s.info.max_instances = instances;
    s.info.option_count = static_cast<uint32_t>(s.options.size());
    s.info.options = s.options.data();

    const auto [describe, create] = entry(slot_count, std::make_index_sequence<max_loaded>{});
    s.api = {FV_STYLE_ABI, describe, create, resize, set_quality, update, emit, apply, destroy};
    slots[slot_count] = std::move(slot);
    return &slots[slot_count++]->api;
}

std::size_t loaded() { return slot_count; }

const fv_style_api* loaded_at(std::size_t i) { return i < slot_count ? &slots[i]->api : nullptr; }

const Scene* scene_of(const fv_style_api* api) {
    for (std::size_t i = 0; i < slot_count; ++i)
        if (&slots[i]->api == api) return &slots[i]->scene;
    return nullptr;
}

void clear() {
    for (auto& s : slots) s.reset();
    slot_count = 0;
}

} // namespace fv::scene
