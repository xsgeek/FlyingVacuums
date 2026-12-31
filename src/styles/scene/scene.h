// Scenes: modules made of data, not code. A scene is one JSON file and its SVG pictures; the scene player (scene_player.h)
// plays it. Everything here is portable C++20 and has no file I/O: the platform reads the
// files and hands over their text. The format is described for people and AI agents in docs/scene-format.md, and
// every limit below is the one source of truth for it.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace fv::scene {

inline constexpr int format_version = 4; // the newest; older files play as they always did

// Limits. A scene over any of them is refused with a message that says which.
inline constexpr std::size_t max_scene_bytes = 64 * 1024;        // scene.json
inline constexpr std::size_t max_picture_bytes = 256 * 1024;     // each SVG
inline constexpr std::size_t max_total_picture_bytes = 512 * 1024;
inline constexpr std::size_t max_pictures = 96;     // format 3; before it, 16
inline constexpr std::size_t max_pictures_before_3 = 16;
inline constexpr std::size_t max_groups = 16;
inline constexpr int max_count = 1000;        // things in one group, at density 1
inline constexpr int max_total_count = 2000;  // things in the whole scene, at density 1
inline constexpr float usual_density = 2;     // the most density goes to, unless a scene sets its own range
inline constexpr float max_density = 4;       // the most it can set
inline constexpr int max_drawn = 4000;        // things times their parts in the whole scene, at its highest density
inline constexpr std::size_t max_parts = 16;  // in one group or variant
inline constexpr std::size_t max_variants = 64;     // format 3; before it, 4
inline constexpr std::size_t max_variants_before_3 = 4;
inline constexpr std::size_t max_lineup = 8;
inline constexpr std::size_t max_choices = 8; // in a drop-down
inline constexpr int max_trail = 16;          // puffs at once
inline constexpr int cord_pieces = 6;         // cubic Bezier pieces along a cord
inline constexpr std::size_t max_tints = 4;   // along the way out
inline constexpr std::size_t max_options = 4; // besides speed and density, which every scene has
inline constexpr std::size_t max_animations = 4;
inline constexpr std::size_t max_path_points = 32;
inline constexpr float max_view_box = 4096;   // a picture's viewBox width and height, in its own units

// A number in a scene: a fixed value, a [low, high] range each thing picks from, or "$key", an option's value now.
struct Number {
    float low = 0, high = 0;
    int option = -1; // index into Scene::options, or -1
    // The value for a thing that drew u (0 to 1), with the options' values now.
    float at(float u, const float* options) const { return option >= 0 ? options[option] : low + (high - low) * u; }
};

enum class Motion { still, drift, fall, orbit, wander, path, radiate, cross, ground };
enum class Animation { spin, pulse, fade, twinkle, bend, flap, bob, flicker, swing };

struct Animate {
    Animation type = Animation::spin;
    Number speed; // spin: degrees a second
    Number rate;  // the others: cycles a second
    Number depth; // pulse: of the size; fade, twinkle: of the opacity; bend, flap: of the picture's height or width; swing: degrees
    Number waves; // bend, flap
    float phase = 0; // in a part: how far into its cycle it starts
};

// How a part is drawn: flat on the screen, or in one of the ways below.
enum class Shape { flat, streak, floor, hinge, cord, trail };

// One picture of a thing. A group with a single picture has one plain part. Places and lengths are in the thing's
// sizes, or in drawing units in a group with `units`.
struct Part {
    int picture = 0;
    float at[2] = {0, 0};    // from the thing's place
    float scale[2] = {1, 1}; // x and y; 1: the picture is as high as the thing's size, or, with units, as it is drawn
    std::array<float, 3> tint{1, 1, 1};
    bool additive = false;
    bool low = true;         // drawn in low mode
    std::vector<Animate> animations;
    Shape shape = Shape::flat;
    float angle = 0;      // degrees
    float opacity = 1;
    float length[2] = {0, 0}; // streak (radiate): turned along the way the thing moves, and stretched to a length:
                              // at the centre and at the end, in the speed's measure
    // hinge: the picture's x axis is the hinge, and its upper side reaches out to the near side (1) or the far one (-1).
    float side = 1, lift = 0, beat = 0;
    float rate = 1; // hinge: beats a second; cord: waves a second; trail: puffs a second
    float to[2] = {0, 0}; // cord: the far end at rest; trail: where the puffs end. Both from `at`.
    float sag = 0, wave[2] = {0, 0}, waves = 1; // cord
    int end = -1;           // cord: the picture on its far end
    float end_scale = 1;
    int puffs = 0;          // trail
    float from[2] = {0, 0}, grow[2] = {1, 1}, fade[2] = {1, 0}, phase = 0; // trail
    float every = 0, lasts = 0; // trail: puffs come only in the first `lasts` seconds of every `every`; 0: always
    float wobble = 0, vary = 0; // trail: how far puffs swing sideways, and how much smaller some are

    int drawn() const { return shape == Shape::cord ? cord_pieces + (end >= 0) : shape == Shape::trail ? puffs : 1; }
};

// One of the different things in a group. A group without variants has one.
struct Variant {
    std::string id;
    std::vector<Part> parts; // drawn in order
    bool own_speed = false;
    Number speed;
};

struct Group {
    std::vector<Variant> variants;
    std::vector<std::vector<int>> lineup; // which variant each thing is, in turn: one list, or one for each choice
    int lineup_option = -1;  // the drop-down that picks the list
    bool shuffled = false;   // each thing is dealt a variant when it comes in, all of them before any comes again
    int count = 1;           // at density 1
    int count_option = -1;   // an option that gives the count; `count` is then the most it can be
    int low = -1;            // the most in low mode; -1: half
    float units = 0;         // drawing units in one size; 0: none
    bool even = false;       // spread evenly from far to near, and drawn in that order
    std::array<float, 2> light{1, 1}; // far and near: darkens parts that do not add light
    int most = 0;            // with count_by "area": the most there can be; 0: the count does not follow the screen
    bool short_side = false; // size is a share of the screen's shorter side, not of its height
    Number size;          // the thing's height, as a share of the screen's height
    Number opacity{1, 1};
    Number depth{1, 1};   // multiplies size and speed: far things are smaller and slower
    std::array<float, 3> tint_low{1, 1, 1}, tint_high{1, 1, 1};
    bool additive = false;
    Motion motion = Motion::still;
    Number speed;         // screen heights a second (orbit: degrees a second)
    Number angle;         // drift, cross: the heading in degrees, 0 = right, 90 = down
    bool both_ways = false; // drift, cross: half of them go the other way across, drawn as in a mirror
    std::array<float, 2> band{0, 1}; // where things start, from top to bottom, in shares of the screen's height
    bool visits = false;  // cross: it comes in now and then, on one screen at a time
    std::array<float, 2> rest{0, 0}; // visits: seconds with nobody there, picked anew each time
    float from = 0, to = 1; // ground: the far and near edges of the part it covers, in shares of the screen's height
    Number sway, sway_rate; // fall
    Number radius;        // orbit: screen heights from the centre
    Number turn{90, 90};  // wander: degrees a second at most
    Number grow{1, 1};    // radiate: the size at the edge, compared with at the centre
    Number swirl;         // radiate: degrees a second around the centre, clockwise
    bool to_edge = false; // radiate: ends at the screen's edge, and speed is in centre-to-corner distances a second
    std::vector<std::array<float, 3>> tints; // radiate: colours along the way, centre to end
    std::vector<std::array<float, 2>> points; // path: shares of the screen's width and height
    bool closed = true;
    std::vector<Animate> animations;
};

struct Picture {
    std::string id, file;
    bool soft = false; // a blur or a glow, which looks the same baked small and drawn large
    float view_box[4] = {0, 0, 0, 0}; // filled by set_picture()
};

struct Option {
    std::string key, label;
    float min = 0, max = 1, step = 0.1f, initial = 0;
    std::vector<std::pair<std::string, std::string>> choices; // a drop-down's values and labels; initial is an index
    bool hidden = false; // density, in a scene without it: always 1
};

struct Scene {
    std::string id, name, description;
    std::array<float, 3> sky_top{0, 0, 0}, sky_bottom{0, 0, 0};
    std::vector<Picture> pictures;
    std::vector<Option> options; // speed and density first, then the scene's own
    std::vector<Group> groups;
    bool speed_moves_only = false; // the speed option does not change the animations

    // The ground, for the ground motion: a floor that goes back to a horizon, and slides from side to side as one.
    bool has_ground = false;
    float horizon = 0.75f;  // the vanishing line, in shares of the screen's height
    float pan = 0;          // how far the bottom edge slides each way, in screen heights
    float pan_period = 90;  // seconds there and back
    // How large things on the ground at y (a share of the screen's height) are, compared with at the bottom edge.
    float nearness(float y) const { return (y - horizon) / (1 - horizon); }

    // The most things a group can have: at the highest density, or its own limit.
    int capacity(const Group& g) const;
    // The most pictures it can draw.
    int drawn(const Group& g) const;
};

// Reads scene.json. On failure, errors says what is wrong and where, as "groups[1].motion.speed: ...". Only a scene
// that comes with the saver (bundled) may take a reserved id.
bool parse(const std::string& text, Scene& scene, std::vector<std::string>& errors, bool bundled = false);

// Gives a picture its SVG text: checks the size and reads the root element's viewBox. False with an error if not.
bool set_picture(Picture& picture, const std::string& svg, std::vector<std::string>& errors);

// The ids an added scene may not take, because modules that come with the saver have them.
bool reserved_id(const std::string& id);

// Reads approved.json, the host's list of the added scenes a person approved: {"modules": [id, ...]}. False if it is
// not sound.
bool parse_approved(const std::string& text, std::vector<std::string>& ids);

} // namespace fv::scene
