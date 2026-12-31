// Scenes: modules made of data, not code. A scene is one JSON file and its SVG pictures; the scene player (scene_player.h)
// plays it like any built-in module. Everything here is portable C++20 and has no file I/O: the platform reads the
// files and hands over their text. The format is described for people and AI agents in docs/scene-format.md, and
// every limit below is the one source of truth for it.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace fv::scene {

inline constexpr int format_version = 1;

// Limits. A scene over any of them is refused with a message that says which.
inline constexpr std::size_t max_scene_bytes = 64 * 1024;        // scene.json
inline constexpr std::size_t max_picture_bytes = 64 * 1024;      // each SVG
inline constexpr std::size_t max_total_picture_bytes = 512 * 1024;
inline constexpr std::size_t max_pictures = 16;
inline constexpr std::size_t max_groups = 16;
inline constexpr int max_count = 1000;        // things in one group, at density 1
inline constexpr int max_total_count = 2000;  // things in the whole scene, at density 1
inline constexpr float max_density = 2;       // so a scene never draws more than 4000 things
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

enum class Motion { still, drift, fall, orbit, wander, path, radiate };
enum class Animation { spin, pulse, fade, twinkle, bend, flap };

struct Animate {
    Animation type = Animation::spin;
    Number speed; // spin: degrees a second
    Number rate;  // the others: cycles a second
    Number depth; // pulse: of the size; fade, twinkle: of the opacity; bend, flap: of the picture's height or width
    Number waves; // bend, flap
};

struct Group {
    int picture = 0;
    int count = 1;
    Number size;          // the picture's height, as a share of the screen's height
    Number opacity{1, 1};
    Number depth{1, 1};   // multiplies size and speed: far things are smaller and slower
    std::array<float, 3> tint_low{1, 1, 1}, tint_high{1, 1, 1};
    bool additive = false;
    Motion motion = Motion::still;
    Number speed;         // screen heights a second (orbit: degrees a second)
    Number angle;         // drift: the heading in degrees, 0 = right, 90 = down
    Number sway, sway_rate; // fall
    Number radius;        // orbit: screen heights from the centre
    Number turn{90, 90};  // wander: degrees a second at most
    Number grow{1, 1};    // radiate: the size at the edge, compared with at the centre
    Number swirl;         // radiate: degrees a second around the centre, clockwise
    std::vector<std::array<float, 2>> points; // path: shares of the screen's width and height
    bool closed = true;
    std::vector<Animate> animations;
};

struct Picture {
    std::string id, file;
    float view_box[4] = {0, 0, 0, 0}; // filled by set_picture()
};

struct Option {
    std::string key, label;
    float min = 0, max = 1, step = 0.1f, initial = 0;
};

struct Scene {
    std::string id, name, description;
    std::array<float, 3> sky_top{0, 0, 0}, sky_bottom{0, 0, 0};
    std::vector<Picture> pictures;
    std::vector<Option> options; // speed and density first, then the scene's own
    std::vector<Group> groups;
};

// Reads scene.json. On failure, errors says what is wrong and where, as "groups[1].motion.speed: ...".
bool parse(const std::string& text, Scene& scene, std::vector<std::string>& errors);

// Gives a picture its SVG text: checks the size and reads the root element's viewBox. False with an error if not.
bool set_picture(Picture& picture, const std::string& svg, std::vector<std::string>& errors);

// The ids a scene may not take, because built-in modules have them.
bool reserved_id(const std::string& id);

// Reads approved.json, the host's list of the added scenes a person approved: {"modules": [id, ...]}. False if it is
// not sound.
bool parse_approved(const std::string& text, std::vector<std::string>& ids);

} // namespace fv::scene
