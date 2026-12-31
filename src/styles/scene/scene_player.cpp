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
constexpr float axis_x[2] = {0.7071f, 0.4083f};  // the isometric view the art is drawn in, on screen: forward,
constexpr float axis_y[2] = {0, -0.8165f};       // up,
constexpr float axis_z[2] = {-0.7071f, 0.4083f}; // and towards the near side
constexpr int area_least = 20;   // things in a group counted by area, however small the screen

// Which of a thing's random draws (u) each value uses.
enum Draw : int { d_size, d_opacity, d_depth, d_tint, d_speed, d_angle, d_sway, d_sway_rate, d_radius, d_turn, d_grow,
                  d_swirl, d_animations, draw_count = d_animations + 3 * static_cast<int>(max_animations) };

// A group that visits: whose turn it is. Every screen has its own State, and they share this, so that there is one
// visitor at a time on all of them together.
struct Visit {
    const void* host = nullptr; // the State it is in now
    bool started = false;
    float wait = 0;       // seconds until the next one
    int turn = -1;        // screens to pass over before it comes in; -1: it is not time yet
    uint32_t round = 0;   // goes up once each time all screens have been updated
    int screens = 0, counted = 0; // that could have it: in the last round, and so far in this one
};

struct Slot {
    Scene scene;
    std::array<Visit, max_groups> visits{};
    int playing = 0; // States
    std::vector<std::string> names; // sprite resource names
    std::vector<fv_sprite_def> sprites;
    std::vector<std::array<std::string, 2>> choices; // a drop-down's values and labels, each joined by |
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
    float way;        // -1: goes the other way across, and is drawn as in a mirror
    uint8_t kind;     // in a shuffled lineup: which variant it was dealt
};

struct GroupState {
    int first = 0, capacity = 0, count = 0;
    float path[max_path_points + 1][2]; // in pixels, with the first point again at the end when closed
    float cumulative[max_path_points + 1];
    int path_points = 0;
    uint32_t round = 0; // visits: the last round this screen was in
};

// A puff's own number from 0 to 1, always the same for the same puff.
float puff_random(int puff, uint32_t which) {
    uint32_t h = static_cast<uint32_t>(puff) * 2654435761u + which * 40503u;
    h = (h ^ (h >> 15)) * 2246822519u;
    h = (h ^ (h >> 13)) * 3266489917u;
    return static_cast<float>((h ^ (h >> 16)) >> 8) / 16777216.0f;
}

struct State {
    Slot* slot = nullptr;
    Random random{1};
    float width = 1280, height = 720;
    float clock = 0;  // for the animations
    float travel = 0; // for the motions
    bool low = false;
    float values[2 + max_options]; // the options now: speed, density, then the scene's own
    std::vector<Thing> things;
    std::vector<GroupState> groups;

    const Scene& scene() const { return slot->scene; }
    float speed() const { return values[0]; }
    float density() const { return values[1]; }
    float reach() const { return 0.5f * std::sqrt(width * width + height * height); }

    int wanted(const Group& g, const GroupState& gs) const {
        const int count = g.count_option >= 0 ? static_cast<int>(std::lround(values[g.count_option])) : g.count;
        const float n = static_cast<float>(count) * density() * (low && g.low < 0 ? 0.5f : 1.0f);
        int things_now = 0;
        if (g.most == 0)
            things_now = std::clamp(static_cast<int>(std::lround(n)), 1, gs.capacity);
        else
            things_now = std::clamp(static_cast<int>(std::min(n * (width * height / (1600.0f * 900.0f)), static_cast<float>(gs.capacity))),
                                    std::min(area_least, count), gs.capacity);
        return low && g.low >= 0 ? std::min(things_now, g.low) : things_now;
    }

    // A shuffled lineup's variant for a thing that comes in: any of those there are fewest of now, but not the one it
    // was if there is another. So no two are the same while there are enough kinds to go round.
    uint8_t deal(const Group& g, const GroupState& gs, const Thing& t) {
        std::array<int, max_variants> there{};
        for (int i = 0; i < gs.count; ++i) {
            const Thing& other = things[static_cast<std::size_t>(gs.first + i)];
            if (&other != &t) ++there[other.kind];
        }
        const std::size_t n = g.variants.size();
        const int fewest = *std::min_element(there.begin(), there.begin() + static_cast<std::ptrdiff_t>(n));
        std::array<uint8_t, max_variants> pick{};
        std::size_t picks = 0;
        for (std::size_t k = 0; k < n; ++k)
            if (there[k] == fewest && k != t.kind) pick[picks++] = static_cast<uint8_t>(k);
        return picks ? pick[static_cast<std::size_t>(random.next() * static_cast<float>(picks))] : t.kind;
    }

    // drift, cross: the way a thing goes, in radians.
    float heading(const Group& g, const Thing& t) const {
        const float a = g.angle.at(t.u[d_angle], values) * pi / 180;
        return t.way < 0 ? pi - a : a;
    }

    // ground: where between its far and near edges a thing lies, so that the ground is covered evenly, and how large
    // things are there.
    float nearness(const Group& g, const Thing& t) const {
        const float far_edge = 1 / scene().nearness(g.from), near_edge = 1 / scene().nearness(g.to);
        return 1 / (far_edge + (near_edge - far_edge) * t.u[d_depth]);
    }

    // What the i-th thing of a group is.
    const Variant& variant(const Group& g, const Thing& t, int i) const {
        if (g.shuffled) return g.variants[t.kind];
        if (g.lineup.empty()) return g.variants[0];
        const std::vector<int>& turns = g.lineup[g.lineup_option >= 0 ? static_cast<std::size_t>(values[g.lineup_option]) : 0];
        return g.variants[static_cast<std::size_t>(turns[static_cast<std::size_t>(i) % turns.size()])];
    }

    float speed_of(const Group& g, const Variant& v, const Thing& t) const {
        return (v.own_speed ? v.speed : g.speed).at(t.u[d_speed], values);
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
        const float place = t.u[d_depth];
        for (float& u : t.u) u = random.next();
        if (g.even) t.u[d_depth] = place; // set by fill()
        for (float& p : t.phase) p = random.next();
        const float margin = size_px(g, t);
        t.x = random.next() * width;
        t.y = (g.band[0] + random.next() * (g.band[1] - g.band[0])) * height;
        t.heading = 360 * random.next();
        t.theta = 2 * pi * random.next();
        t.r = g.radius.at(t.u[d_radius], values) * height;
        t.along = random.next() * std::max(1.0f, path_length(gs));
        t.way = g.both_ways && random.next() < 0.5f ? -1.0f : 1.0f;
        t.kind = g.shuffled ? deal(g, gs, t) : uint8_t{0};
        if (g.motion == Motion::fall && !anywhere) t.y = -margin;
        if (g.motion == Motion::cross && !anywhere) {
            // Back along its way from there, to just outside the screen.
            const float a = heading(g, t), c = std::cos(a), n = std::sin(a);
            const float across = std::fabs(c) > 1e-4f ? (c > 0 ? t.x + margin : width + margin - t.x) / std::fabs(c) : 1e9f;
            const float down = std::fabs(n) > 1e-4f ? (n > 0 ? t.y + margin : height + margin - t.y) / std::fabs(n) : 1e9f;
            const float back = std::min(across, down);
            t.x -= c * back;
            t.y -= n * back;
        }
        if (g.motion == Motion::radiate) {
            t.end = end_of(g, t.theta);
            t.born = 0.03f * reach() * random.next();
            t.r = anywhere ? t.born + (t.end - t.born) * random.next() : t.born;
        }
    }

    bool here(std::size_t gi) const { return !scene().groups[gi].visits || slot->visits[gi].host == this; }

    // The visitor has gone, or its screen has: nobody comes for a while.
    void leave(std::size_t gi) {
        Visit& v = slot->visits[gi];
        if (v.host != this) return;
        const auto& rest = scene().groups[gi].rest;
        v.host = nullptr;
        v.wait = rest[0] + (rest[1] - rest[0]) * random.next();
    }

    // One step of a group that visits. True if the visitor is on this screen.
    bool visit(std::size_t gi, float dt) {
        const Group& g = scene().groups[gi];
        GroupState& gs = groups[gi];
        Visit& v = slot->visits[gi];
        if (gs.round == v.round) { // all the others have had their turn: time goes on, once for all screens
            ++v.round;
            v.screens = v.counted;
            v.counted = 0;
            if (!v.host && v.turn < 0) {
                if (!v.started) v.wait = g.rest[0] * random.next(); // the first one comes sooner
                v.started = true;
                v.wait -= dt;
                if (v.wait <= 0) v.turn = static_cast<int>(random.next() * static_cast<float>(v.screens));
            }
        }
        gs.round = v.round;
        if (gs.count == 0) return false;
        ++v.counted;
        if (v.host || v.turn < 0) return v.host == this;
        if (v.turn-- > 0) return false;
        v.host = this;
        spawn(g, gs, things[static_cast<std::size_t>(gs.first)], false);
        return true;
    }

    void fill(std::size_t gi, bool anywhere) {
        const Group& g = scene().groups[gi];
        GroupState& gs = groups[gi];
        const int n = wanted(g, gs);
        if (g.even) // from far to near, which is also the order they are drawn in
            for (int i = 0; i < n; ++i)
                things[static_cast<std::size_t>(gs.first + i)].u[d_depth] = n > 1 ? static_cast<float>(i) / static_cast<float>(n - 1) : 0.6f;
        for (; gs.count < n; ++gs.count) spawn(g, gs, things[static_cast<std::size_t>(gs.first + gs.count)], anywhere);
        gs.count = n;
        if (g.visits && n == 0) leave(gi);
        if (g.motion == Motion::ground) // side to side by the golden ratio, so none bunch up; x is a share of the ground's width
            for (int i = 0; i < n; ++i) {
                Thing& t = things[static_cast<std::size_t>(gs.first + i)];
                const float x = things[static_cast<std::size_t>(gs.first)].u[d_speed] + 0.618034f * static_cast<float>(i) +
                                0.3f * t.u[d_angle] / std::sqrt(static_cast<float>(n));
                t.x = x - std::floor(x);
            }
    }

    // After the number wanted has changed.
    void refill(std::size_t gi) {
        groups[gi].count = std::min(groups[gi].count, wanted(scene().groups[gi], groups[gi]));
        fill(gi, true);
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
    if (s->slot->playing++ == 0) s->slot->visits = {};
    s->random.state = seed ? seed : 1u;
    const Scene& scene = s->scene();
    for (std::size_t i = 0; i < scene.options.size(); ++i) s->values[i] = scene.options[i].initial;
    int first = 0;
    s->groups.resize(scene.groups.size());
    for (std::size_t gi = 0; gi < scene.groups.size(); ++gi) {
        GroupState& gs = s->groups[gi];
        gs.first = first;
        gs.round = s->slot->visits[gi].round - 1;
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
        if (s.scene().groups[gi].visits) s.leave(gi);
        s.layout_path(s.scene().groups[gi], s.groups[gi]);
    }
    s.fill_all(true);
}

void set_quality(void* p, int quality) {
    State& s = *static_cast<State*>(p);
    s.low = quality == FV_QUALITY_LOW;
    for (std::size_t gi = 0; gi < s.groups.size(); ++gi) s.refill(gi);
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
    const Scene& scene = s.scene();
    s.travel += pace;
    s.clock += scene.speed_moves_only ? dt : pace;
    for (std::size_t gi = 0; gi < scene.groups.size(); ++gi) {
        const Group& g = scene.groups[gi];
        const GroupState& gs = s.groups[gi];
        if (g.visits && !s.visit(gi, dt)) continue;
        for (int i = 0; i < gs.count; ++i) {
            Thing& t = s.things[static_cast<std::size_t>(gs.first + i)];
            const float depth = g.depth.at(t.u[d_depth], s.values);
            const Variant& variant = s.variant(g, t, i);
            const float speed = s.speed_of(g, variant, t);
            const float v = speed * s.measure(g) * depth * pace; // pixels this step
            const float margin = s.size_px(g, t) * (g.motion == Motion::radiate ? g.grow.at(t.u[d_grow], s.values) : 1);
            switch (g.motion) {
            case Motion::still:
            case Motion::ground: break;
            case Motion::drift: {
                const float a = s.heading(g, t);
                t.x += std::cos(a) * v;
                t.y += std::sin(a) * v;
                wrap(t.x, -margin, s.width + margin);
                wrap(t.y, -margin, s.height + margin);
                break;
            }
            case Motion::cross: {
                const float a = s.heading(g, t), c = std::cos(a), n = std::sin(a);
                t.x += c * v;
                t.y += n * v;
                float out = margin;
                if (g.visits) // what it leaves behind goes off the screen too, before it is gone
                    for (const Part& part : variant.parts)
                        if (part.shape == Shape::trail)
                            out = std::max(out, margin + std::hypot(part.to[0], part.to[1]) * s.size_px(g, t) / (g.units > 0 ? g.units : 1));
                if ((c > 1e-4f && t.x > s.width + out) || (c < -1e-4f && t.x < -out) ||
                    (n > 1e-4f && t.y > s.height + out) || (n < -1e-4f && t.y < -out)) {
                    if (g.visits) s.leave(gi);
                    else s.spawn(g, gs, t, false);
                }
                break;
            }
            case Motion::fall:
                t.y += v;
                if (t.y > s.height + margin) s.spawn(g, gs, t, false);
                break;
            case Motion::orbit:
                t.theta += speed * pi / 180 * pace;
                break;
            case Motion::wander: {
                t.heading += g.turn.at(t.u[d_turn], s.values) * std::sin(s.travel * 0.9f + 6.2832f * t.phase[0]) * pace;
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
                for (const Part& part : variant.parts)
                    if (part.shape == Shape::streak) trail = std::max(trail, s.streak_px(g, part, t));
                if (t.r - trail > t.end + margin) s.spawn(g, gs, t, false);
                break;
            }
            }
        }
    }
}

// What the animations of a group or a part do to it now.
struct Pose {
    float angle = 0, size = 1, alpha = 1, bob = 0, stretch = 1;
    const Animate* bending = nullptr;
    float bend_depth = 0, bend_cycle = 0, bend_waves = 0;
};

// The parts of a thing share its first phase and its draws, so that they keep time with each other.
Pose pose(const State& s, const Thing& t, const std::vector<Animate>& animations, bool in_part) {
    Pose out;
    for (std::size_t k = 0; k < animations.size(); ++k) {
        const Animate& a = animations[k];
        const int base = d_animations + 3 * static_cast<int>(k);
        const float phase = in_part ? t.phase[0] + a.phase : t.phase[k + 1];
        const float rate = a.rate.at(t.u[base], s.values), depth = a.depth.at(t.u[base + 1], s.values);
        const float cycle = rate * s.clock + phase;
        switch (a.type) {
        case Animation::spin: out.angle += (in_part ? 360 * a.phase : 360 * phase) + a.speed.at(t.u[base], s.values) * s.clock; break;
        case Animation::swing: out.angle += depth * std::sin(2 * pi * cycle); break;
        case Animation::pulse: out.size *= 1 + depth * std::sin(2 * pi * cycle); break;
        case Animation::fade: out.alpha *= 1 - depth * (0.5f + 0.5f * std::sin(2 * pi * cycle)); break;
        case Animation::twinkle:
            out.alpha *= 1 - depth * (0.5f + 0.5f * std::sin(2 * pi * cycle) * std::sin(2 * pi * cycle * 0.37f + 1.3f));
            break;
        case Animation::bob: out.bob += depth * std::sin(2 * pi * cycle); break;
        case Animation::flicker:
            out.stretch *= 1 + depth * (0.714f * std::sin(2 * pi * cycle) + 0.286f * std::sin(2 * pi * cycle * 1.71f));
            break;
        case Animation::bend:
        case Animation::flap:
            out.bending = &a;
            out.bend_depth = depth;
            out.bend_cycle = cycle - std::floor(cycle);
            out.bend_waves = a.waves.at(t.u[base + 2], s.values);
            break;
        }
    }
    return out;
}

// A cord: a few points of a travelling wave, joined by Catmull-Rom curves as cubic Bezier pieces. `at` is the near end;
// `length` is how many pixels one of the part's lengths is.
void emit_cord(fv_frame& frame, const State& s, const Thing& t, const Part& part, const fv_affine& at, float length, float unit,
               float end_unit, fv_instance item) {
    const float k = length / unit; // the curve is given in the picture's units
    const float cycle = part.rate * s.clock + t.phase[0];
    float pts[cord_pieces + 1][2];
    for (int i = 0; i <= cord_pieces; ++i) {
        const float u = static_cast<float>(i) / cord_pieces, swing = std::pow(u, 1.3f);
        const float w = 2 * pi * (part.waves * u - (cycle - std::floor(cycle)));
        pts[i][0] = k * (part.to[0] * u + part.wave[0] * swing * std::cos(w));
        pts[i][1] = k * (part.to[1] * u + 4 * part.sag * u * (1 - u) + part.wave[1] * swing * std::sin(w));
    }
    item.m = at * scale(unit);
    item.flags |= FV_CURVE;
    for (int i = 0; i < cord_pieces; ++i) {
        const float *a = pts[i > 0 ? i - 1 : 0], *b = pts[i], *c = pts[i + 1], *d = pts[std::min(i + 2, cord_pieces)];
        const float shape[8] = {b[0], b[1], b[0] + (c[0] - a[0]) / 6, b[1] + (c[1] - a[1]) / 6,
                                c[0] - (d[0] - b[0]) / 6, c[1] - (d[1] - b[1]) / 6, c[0], c[1]};
        std::copy(std::begin(shape), std::end(shape), std::begin(item.shape));
        push(frame, item);
    }
    if (part.end < 0) return;
    const float *end = pts[cord_pieces], *before = pts[cord_pieces - 1];
    fv_instance plug{};
    plug.sprite = static_cast<uint16_t>(part.end + 1);
    plug.flags = item.flags & FV_ADDITIVE;
    std::copy(std::begin(item.tint), std::end(item.tint), std::begin(plug.tint));
    plug.m = item.m * translate(end[0], end[1]) * rotate_degrees(std::atan2(end[1] - before[1], end[0] - before[0]) * 180 / pi) *
             scale(end_unit * part.end_scale / unit);
    push(frame, plug);
}

void emit(void* p, fv_frame* frame) {
    const State& s = *static_cast<const State*>(p);
    const Scene& scene = s.scene();
    if (scene.sky_top != scene.sky_bottom) {
        fv_instance sky{};
        sky.sprite = sky_sprite;
        // A little wider than the screen: the picture's own edges are soft once it is drawn this large.
        sky.m = axes(1.04f * s.width / sky_units, 0, 0, s.height / sky_units, -0.02f * s.width, 0);
        for (int k = 0; k < 3; ++k) sky.tint[k] = scene.sky_bottom[static_cast<std::size_t>(k)];
        sky.tint[3] = 1;
        push(*frame, sky);
    }
    const float cx = 0.5f * s.width, cy = 0.5f * s.height;
    for (std::size_t gi = 0; gi < scene.groups.size(); ++gi) {
        const Group& g = scene.groups[gi];
        const GroupState& gs = s.groups[gi];
        if (!s.here(gi)) continue;
        for (int i = 0; i < gs.count; ++i) {
            const Thing& t = s.things[static_cast<std::size_t>(gs.first + i)];
            const Variant& variant = s.variant(g, t, i);
            float x = t.x, y = t.y, size = s.size_px(g, t), alpha = g.opacity.at(t.u[d_opacity], s.values);
            std::array<float, 3> along{1, 1, 1}; // the colour along the way out
            switch (g.motion) {
            case Motion::fall:
                x = t.x + g.sway.at(t.u[d_sway], s.values) * s.height *
                              std::sin(2 * pi * (g.sway_rate.at(t.u[d_sway_rate], s.values) * s.travel + t.phase[0]));
                break;
            case Motion::orbit:
                x = cx + t.r * std::cos(t.theta);
                y = cy + t.r * std::sin(t.theta);
                break;
            case Motion::path: s.path_point(gs, t.along, x, y); break;
            case Motion::ground: {
                // The ground is as wide as the screen and what the pan shows beside it, and near things slide further.
                const float near_by = s.nearness(g, t);
                size *= near_by;
                const float slide = scene.pan * near_by * s.height, beside = size + slide;
                x = t.x * (s.width + 2 * beside) - beside + slide * std::sin(2 * pi * s.travel / scene.pan_period);
                y = (scene.horizon + near_by * (1 - scene.horizon)) * s.height;
                break;
            }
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
            const Pose whole = pose(s, t, g.animations, false);
            size *= whole.size;
            alpha *= whole.alpha;
            y += whole.bob * s.height;
            const float mix = t.u[d_tint];
            float tint[3];
            for (std::size_t k = 0; k < 3; ++k) tint[k] = (g.tint_low[k] + (g.tint_high[k] - g.tint_low[k]) * mix) * along[k];
            const float light = g.light[0] + (g.light[1] - g.light[0]) * t.u[d_depth];
            const float length = g.units > 0 ? size / g.units : size; // pixels in one of a part's lengths
            fv_affine place = translate(x, y) * rotate_degrees(whole.angle);
            if (t.way < 0) place = place * axes(-1, 0, 0, 1, 0, 0);
            for (const Part& part : variant.parts) {
                if (s.low && !part.low) continue;
                const Pose own = pose(s, t, part.animations, true);
                const Pose& bend = own.bending ? own : whole;
                const float* vb = scene.pictures[static_cast<std::size_t>(part.picture)].view_box;
                fv_instance item{};
                item.flags = part.additive ? FV_ADDITIVE : 0;
                item.sprite = static_cast<uint16_t>(part.picture + 1);
                for (std::size_t k = 0; k < 3; ++k) item.tint[k] = tint[k] * part.tint[k] * (part.additive ? 1 : light);
                const float opacity = alpha * own.alpha * part.opacity;
                item.tint[3] = std::clamp(opacity, 0.0f, 1.0f);
                if (bend.bending && part.shape != Shape::cord) {
                    const bool along_x = bend.bending->type == Animation::flap;
                    const float reach = along_x ? vb[2] : vb[3];
                    item.flags |= FV_BEND | (along_x ? FV_BEND_ALONG_X : 0);
                    item.shape[0] = bend.bend_depth * reach;
                    item.shape[1] = bend.bend_waves;
                    item.shape[2] = bend.bend_cycle;
                    item.shape[3] = reach;
                }
                fv_affine at = place;
                if (part.at[0] != 0 || part.at[1] != 0) at = at * translate(part.at[0] * length, part.at[1] * length);
                const float drawn = g.units > 0 ? length : size / vb[3]; // pixels in one of the picture's units, at scale 1
                const float unit_y = drawn * part.scale[1] * own.size, unit_x = drawn * part.scale[0] * own.size * own.stretch;
                const float angle = part.angle + own.angle;
                if (part.shape == Shape::streak) {
                    // Along the way it moves: outward, and round the centre with the swirl.
                    const float out = s.speed_of(g, variant, t) * s.measure(g) * g.depth.at(t.u[d_depth], s.values);
                    const float round = g.swirl.at(t.u[d_swirl], s.values) * pi / 180 * t.r;
                    const float fast = std::hypot(out, round);
                    const float o = fast > 0 ? out / fast : 1, r = fast > 0 ? round / fast : 0;
                    const float c = std::cos(t.theta), n = std::sin(t.theta);
                    const float dx = c * o - n * r, dy = n * o + c * r;
                    const float stretch = s.streak_px(g, part, t) / vb[2];
                    item.m = axes(dx * stretch, dy * stretch, -dy * unit_y, dx * unit_y, at.e, at.f);
                    push(*frame, item);
                    continue;
                }
                if (part.shape == Shape::floor) {
                    at = at * axes(axis_x[0], axis_x[1], axis_z[0], axis_z[1], 0, 0);
                } else if (part.shape == Shape::hinge) {
                    const float lift = (part.lift + part.beat * std::sin(2 * pi * (part.rate * s.clock + t.phase[0]))) * pi / 180;
                    const float up = std::sin(lift), out = part.side * std::cos(lift);
                    at = at * axes(axis_x[0], axis_x[1], -(up * axis_y[0] + out * axis_z[0]), -(up * axis_y[1] + out * axis_z[1]), 0, 0);
                }
                if (part.shape == Shape::trail) {
                    const float cycle = part.rate * s.clock + t.phase[0] + part.phase;
                    for (int k = 0; k < part.puffs; ++k) {
                        const float u = (static_cast<float>(k) + cycle - std::floor(cycle)) / static_cast<float>(part.puffs);
                        float grown = part.grow[0] + (part.grow[1] - part.grow[0]) * u, aside = 0;
                        const int puff = static_cast<int>(std::floor(cycle)) - k; // which one it is, since the start
                        if (part.every > 0) {
                            const float began = (static_cast<float>(puff) - t.phase[0] - part.phase) / part.rate;
                            const float turn = began / part.every + t.phase[0];
                            if ((turn - std::floor(turn)) * part.every >= part.lasts) continue;
                        }
                        if (part.vary > 0) grown *= 1 - part.vary * puff_random(puff, 1);
                        if (part.wobble > 0)
                            aside = part.wobble * std::min(1.0f, 4 * u) *
                                    std::sin(2 * pi * ((1.5f + 1.5f * puff_random(puff, 2)) * u + puff_random(puff, 3)));
                        item.tint[3] = std::clamp(opacity * (part.fade[0] + (part.fade[1] - part.fade[0]) * u), 0.0f, 1.0f);
                        item.m = at * translate((part.from[0] + (part.to[0] - part.from[0]) * u + aside) * length,
                                                (part.from[1] + (part.to[1] - part.from[1]) * u) * length) *
                                 rotate_degrees(angle) * axes(unit_x * grown, 0, 0, unit_y * grown, 0, 0);
                        push(*frame, item);
                    }
                    continue;
                }
                if (angle != 0) at = at * rotate_degrees(angle);
                if (part.shape == Shape::cord) {
                    const float end = part.end < 0 || g.units > 0 ? length : size / scene.pictures[static_cast<std::size_t>(part.end)].view_box[3];
                    emit_cord(*frame, s, t, part, at, length, unit_y, end, item);
                    continue;
                }
                item.m = at * axes(unit_x, 0, 0, unit_y, 0, 0);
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
        if (o.key != key || o.hidden) continue;
        if (!o.choices.empty()) {
            for (std::size_t k = 0; k < o.choices.size(); ++k)
                if (o.choices[k].first == value) {
                    s.values[i] = static_cast<float>(k);
                    return 1;
                }
            return 0;
        }
        char* end = nullptr;
        const float x = std::strtof(value, &end);
        if (end == value || *end || !(x >= o.min && x <= o.max)) return 0;
        s.values[i] = x;
        for (std::size_t gi = 0; gi < s.groups.size(); ++gi)
            if (i == 1 || scene.groups[gi].count_option == static_cast<int>(i)) s.refill(gi); // 1: density
        return 1;
    }
    return 0;
}

void destroy(void* p) {
    State* s = static_cast<State*>(p);
    if (!s) return;
    for (std::size_t gi = 0; gi < s->groups.size(); ++gi)
        if (s->scene().groups[gi].visits) s->leave(gi);
    --s->slot->playing;
    delete s;
}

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
    if (slot_count >= max_loaded || fv::styles::find(scene.id.c_str())) return nullptr;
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
    s.choices.resize(sc.options.size());
    for (std::size_t i = 0; i < sc.options.size(); ++i) {
        const Option& o = sc.options[i];
        if (o.hidden) continue;
        if (o.choices.empty()) {
            s.options.push_back({o.key.c_str(), o.label.c_str(), FV_OPTION_NUMBER, nullptr, nullptr, o.min, o.max, o.step, o.initial});
            continue;
        }
        for (const auto& [value, label] : o.choices) {
            s.choices[i][0] += (s.choices[i][0].empty() ? "" : "|") + value;
            s.choices[i][1] += (s.choices[i][1].empty() ? "" : "|") + label;
        }
        s.options.push_back({o.key.c_str(), o.label.c_str(), FV_OPTION_CHOICE, s.choices[i][0].c_str(), s.choices[i][1].c_str(), 0, 0, 0,
                             o.initial});
    }

    float per_height = 0.1f / 900.0f; // the sky
    uint32_t instances = 1;
    for (const Group& g : sc.groups) {
        float biggest = largest(sc, g.size) * largest(sc, g.depth, 1);
        if (g.motion == Motion::radiate) biggest *= std::max(1.0f, largest(sc, g.grow, 1));
        if (g.motion == Motion::ground) biggest *= sc.nearness(g.to);
        for (const Animate& a : g.animations)
            if (a.type == Animation::pulse) biggest *= 1 + largest(sc, a.depth);
        // A streak is baked for its width: along its length it is only a fade.
        for (const Variant& v : g.variants)
            for (const Part& part : v.parts) {
                if (sc.pictures[static_cast<std::size_t>(part.picture)].soft) continue;
                float times = std::max(part.scale[0], part.scale[1]) * (part.shape == Shape::trail ? std::max(part.grow[0], part.grow[1]) : 1);
                for (const Animate& a : part.animations)
                    if (a.type == Animation::pulse) times *= 1 + largest(sc, a.depth);
                if (g.units > 0) {
                    // Every picture is baked at one scale, so a part drawn a little larger than the rest is not worth
                    // a bigger atlas for all of them: up to half as large again, it is only a little softer.
                    per_height = std::max(per_height, biggest / g.units * (times > 1 ? std::max(1.0f, times / 1.5f) : times));
                } else {
                    per_height = std::max(per_height, biggest * times / sc.pictures[static_cast<std::size_t>(part.picture)].view_box[3]);
                    if (part.end >= 0)
                        per_height = std::max(per_height, biggest * part.end_scale / sc.pictures[static_cast<std::size_t>(part.end)].view_box[3]);
                }
            }
        instances += static_cast<uint32_t>(sc.drawn(g));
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
