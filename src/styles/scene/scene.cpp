#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/json.h"

namespace fv::scene {
namespace {

using json::Value;

std::string format(float x) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%g", static_cast<double>(x));
    return buffer;
}

bool word_char(char c, bool digits_ok, const char* extra) {
    return (c >= 'a' && c <= 'z') || (digits_ok && c >= '0' && c <= '9') || (extra && std::strchr(extra, c));
}

// A lower-case name: a letter, then letters, digits and the extra characters; first..last characters long.
bool is_name(const std::string& s, std::size_t first, std::size_t last, const char* extra) {
    if (s.size() < first || s.size() > last || !(s[0] >= 'a' && s[0] <= 'z')) return false;
    for (char c : s)
        if (!word_char(c, true, extra)) return false;
    return true;
}

bool parse_colour(const Value& v, std::array<float, 3>& out) {
    if (v.kind != Value::Kind::string) return false;
    const std::string& s = v.text;
    if (s.size() != 4 && s.size() != 7) return false;
    if (s[0] != '#') return false;
    unsigned digits[6];
    for (std::size_t i = 1; i < s.size(); ++i) {
        const char c = s[i];
        unsigned d;
        if (c >= '0' && c <= '9') d = static_cast<unsigned>(c - '0');
        else if (c >= 'a' && c <= 'f') d = static_cast<unsigned>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = static_cast<unsigned>(c - 'A' + 10);
        else return false;
        digits[i - 1] = d;
    }
    for (int k = 0; k < 3; ++k) {
        const unsigned byte = s.size() == 4 ? digits[k] * 17 : digits[2 * k] * 16 + digits[2 * k + 1];
        out[static_cast<std::size_t>(k)] = static_cast<float>(byte) / 255.0f;
    }
    return true;
}

struct Reader {
    std::vector<std::string>& errors;
    const std::vector<Option>* options = nullptr;
    int version = 1;
    bool speed_moves_only = false;

    void fail(const std::string& path, const std::string& message) {
        if (errors.size() < 50) errors.push_back(path + ": " + message);
    }

    // Every key must be one this format knows, so a misspelling is caught.
    void known_keys(const Value& object, const std::string& path, std::initializer_list<const char*> keys) {
        for (const auto& [key, value] : object.members) {
            bool known = false;
            for (const char* k : keys) known = known || key == k;
            if (!known) {
                std::string list;
                for (const char* k : keys) list += (list.empty() ? "" : ", ") + std::string(k);
                fail(path.empty() ? key : path + "." + key, "not a key here; the keys are " + list);
            }
        }
    }

    // Keys that came with a later format than 1.
    void newer_keys(const Value& object, const std::string& path, std::initializer_list<const char*> keys, int since = 2) {
        if (version >= since) return;
        for (const char* k : keys)
            if (object.find(k)) fail(path.empty() ? k : path + "." + k, "needs \"format\": " + std::to_string(since));
    }

    // A plain number, or what `out` holds already if it is not there.
    void plain(const Value& object, const std::string& path, const char* key, float& out, float min, float max,
               bool required = false) {
        Number n{out, out, -1};
        number(object, path, key, n, min, max, required, false);
        out = n.low;
    }

    bool text(const Value& object, const std::string& path, const char* key, std::string& out, std::size_t first,
              std::size_t last, bool required = true) {
        const Value* v = object.find(key);
        if (!v) {
            if (required) fail(path + key, "missing");
            return false;
        }
        if (v->kind != Value::Kind::string || v->text.size() < first || v->text.size() > last) {
            fail(path + key, "must be text, " + std::to_string(first) + " to " + std::to_string(last) + " characters");
            return false;
        }
        out = v->text;
        return true;
    }

    int option_named(const std::string& name) const {
        if (options)
            for (std::size_t i = 0; i < options->size(); ++i)
                if ((*options)[i].key == name && !(*options)[i].hidden) return static_cast<int>(i);
        return -1;
    }

    // true or false, or what `out` holds already if it is not there.
    void flag(const Value& object, const std::string& path, const char* key, bool& out) {
        const Value* v = object.find(key);
        if (!v) return;
        if (v->kind != Value::Kind::boolean) fail(path + "." + key, "true or false");
        else out = v->boolean;
    }

    // [a, b], both from min to max; or what `out` holds already if it is not there.
    void pair(const Value& object, const std::string& path, const char* key, float* out, float min, float max, bool required = false) {
        const Value* v = object.find(key);
        if (!v) {
            if (required) fail(path + "." + key, "missing");
        } else if (!two_numbers(*v, min, max, out)) {
            fail(path + "." + key, "two numbers, [a, b], each from " + format(min) + " to " + format(max));
        }
    }

    // A whole number.
    void whole(const Value& object, const std::string& path, const char* key, int& out, int min, int max, bool required = false) {
        float x = static_cast<float>(out);
        plain(object, path, key, x, static_cast<float>(min), static_cast<float>(max), required);
        out = static_cast<int>(x);
        if (static_cast<float>(out) != x) fail(path + "." + key, "must be a whole number");
    }

    // A number: fixed, a [low, high] range, or "$option". It and any option it names must stay within min..max.
    void number(const Value& object, const std::string& path, const char* key, Number& out, float min, float max,
                bool required, bool allow_range = true) {
        const Value* v = object.find(key);
        const std::string where = path + "." + key;
        if (!v) {
            if (required) fail(where, "missing");
            return;
        }
        const std::string bounds = "from " + format(min) + " to " + format(max);
        auto in = [&](double x) { return std::isfinite(x) && x >= min && x <= max; };
        if (v->kind == Value::Kind::number) {
            if (!in(v->number)) return fail(where, "must be " + bounds + " (it is " + format(static_cast<float>(v->number)) + ")");
            out = {static_cast<float>(v->number), static_cast<float>(v->number), -1};
        } else if (allow_range && v->kind == Value::Kind::array) {
            if (v->items.size() != 2 || v->items[0].kind != Value::Kind::number || v->items[1].kind != Value::Kind::number)
                return fail(where, "a range is two numbers, [low, high]");
            const double a = v->items[0].number, b = v->items[1].number;
            if (!in(a) || !in(b)) return fail(where, "both ends must be " + bounds);
            if (a > b) return fail(where, "the low end comes first");
            out = {static_cast<float>(a), static_cast<float>(b), -1};
        } else if (allow_range && v->kind == Value::Kind::string && !v->text.empty() && v->text[0] == '$') {
            const std::string name = v->text.substr(1);
            int found = -1;
            found = option_named(name);
            if (found < 0) return fail(where, "there is no option '" + name + "'");
            const Option& o = (*options)[static_cast<std::size_t>(found)];
            if (!o.choices.empty()) return fail(where, "option '" + name + "' is a drop-down, only for lineup_by");
            if (o.min < min || o.max > max)
                return fail(where, "option '" + name + "' goes from " + format(o.min) + " to " + format(o.max) +
                                       ", but this takes " + bounds);
            out = {o.initial, o.initial, found};
        } else {
            fail(where, allow_range ? "must be a number, a range [low, high], or \"$option\"" : "must be a number");
        }
    }

    // A scene's own range for speed or density.
    void own_range(const Value* v, const std::string& path, Option& o, float lowest, float highest) {
        if (!v) return;
        if (!v->is_object()) return fail(path, "must be an object");
        if (path == "speed") {
            known_keys(*v, path, {"min", "max", "step", "default", "affects"});
            if (std::string affects; v->find("affects") && text(*v, path + ".", "affects", affects, 1, 16)) {
                speed_moves_only = affects == "motion";
                if (!speed_moves_only && affects != "all") fail(path + ".affects", "one of all, motion");
            }
        } else {
            known_keys(*v, path, {"min", "max", "step", "default"});
        }
        plain(*v, path, "min", o.min, lowest, highest);
        plain(*v, path, "max", o.max, lowest, highest);
        plain(*v, path, "step", o.step, 0.001f, highest);
        plain(*v, path, "default", o.initial, lowest, highest);
        if (o.min >= o.max) fail(path, "min must be less than max");
        else if (o.initial < o.min || o.initial > o.max) fail(path + ".default", "must be from min to max");
    }

    void options_list(const Value& doc, std::vector<Option>& out) {
        out.push_back({"speed", "Speed", 0.25f, 4, 0.05f, 1});
        out.push_back({"density", "Density", 0.25f, usual_density, 0.05f, 1});
        own_range(doc.find("speed"), "speed", out[0], 0.05f, 10);
        const Value* density = doc.find("density");
        if (density && density->kind == Value::Kind::boolean && !density->boolean) {
            out[1].hidden = true;
            out[1].min = out[1].max = 1;
        } else {
            own_range(density, "density", out[1], 0.05f, max_density);
        }
        const Value* list = doc.find("options");
        if (!list) return;
        if (list->kind != Value::Kind::array) return fail("options", "must be a list");
        if (list->items.size() > max_options) fail("options", "at most " + std::to_string(max_options) + " options");
        for (std::size_t i = 0; i < list->items.size() && i < max_options; ++i) {
            const Value& o = list->items[i];
            const std::string path = "options[" + std::to_string(i) + "]";
            if (!o.is_object()) {
                fail(path, "must be an object");
                continue;
            }
            const bool drop_down = o.find("choices") != nullptr;
            if (drop_down) known_keys(o, path, {"key", "label", "choices", "default"});
            else known_keys(o, path, {"key", "label", "min", "max", "step", "default"});
            newer_keys(o, path, {"choices"});
            Option option;
            if (text(o, path + ".", "key", option.key, 1, 16) && !is_name(option.key, 1, 16, "_"))
                fail(path + ".key", "a lower-case name: a letter, then letters, digits or _");
            for (const Option& before : out)
                if (before.key == option.key) fail(path + ".key", "'" + option.key + "' is taken");
            text(o, path + ".", "label", option.label, 1, 24);
            if (drop_down) {
                choices(o, path, option);
                out.push_back(option);
                continue;
            }
            Number min, max, step, initial;
            number(o, path, "min", min, -1000, 1000, true, false);
            number(o, path, "max", max, -1000, 1000, true, false);
            number(o, path, "step", step, 0.001f, 1000, true, false);
            number(o, path, "default", initial, -1000, 1000, true, false);
            option.min = min.low;
            option.max = max.low;
            option.step = step.low;
            option.initial = initial.low;
            if (option.min >= option.max) fail(path, "min must be less than max");
            else if (option.initial < option.min || option.initial > option.max) fail(path + ".default", "must be from min to max");
            out.push_back(option);
        }
    }

    void choices(const Value& o, const std::string& path, Option& option) {
        const Value& list = *o.find("choices");
        if (list.kind != Value::Kind::array || list.items.size() < 2 || list.items.size() > max_choices)
            return fail(path + ".choices", "a list of 2 to " + std::to_string(max_choices) + " choices");
        for (std::size_t i = 0; i < list.items.size(); ++i) {
            const Value& c = list.items[i];
            const std::string where = path + ".choices[" + std::to_string(i) + "]";
            if (!c.is_object()) {
                fail(where, "must be an object");
                continue;
            }
            known_keys(c, where, {"value", "label"});
            std::string value, label;
            if (text(c, where + ".", "value", value, 1, 16) && !is_name(value, 1, 16, "_-"))
                fail(where + ".value", "a lower-case name: a letter, then letters, digits, - or _");
            if (text(c, where + ".", "label", label, 1, 24) && label.find('|') != std::string::npos)
                fail(where + ".label", "must not have a |");
            for (const auto& before : option.choices)
                if (before.first == value) fail(where + ".value", "'" + value + "' is taken");
            option.choices.emplace_back(value, label);
        }
        std::string initial;
        if (!text(o, path + ".", "default", initial, 1, 16)) return;
        for (std::size_t i = 0; i < option.choices.size(); ++i)
            if (option.choices[i].first == initial) {
                option.initial = static_cast<float>(i);
                return;
            }
        fail(path + ".default", "must be one of the choices' values");
    }

    void motion(const Value* v, const std::string& path, Group& g) {
        if (!v || !v->is_object()) return fail(path, v ? "must be an object" : "missing");
        std::string type;
        if (!text(*v, path + ".", "type", type, 1, 16)) return;
        static const char* const names[] = {"still", "drift", "fall", "orbit", "wander", "path", "radiate", "cross", "ground"};
        int found = -1;
        for (int i = 0; i < 9; ++i)
            if (type == names[i]) found = i;
        if (found < 0)
            return fail(path + ".type", std::string("one of still, drift, fall, orbit, wander, path, radiate") + (version >= 2 ? ", cross" : "") + (version >= 3 ? ", ground" : ""));
        if (found == 7 && version < 2) return fail(path + ".type", "cross needs \"format\": 2");
        if (found == 8 && version < 3) return fail(path + ".type", "ground needs \"format\": 3");
        g.motion = static_cast<Motion>(found);
        switch (g.motion) {
        case Motion::still: known_keys(*v, path, {"type"}); break;
        case Motion::cross:
        case Motion::drift:
            if (g.motion == Motion::cross) known_keys(*v, path, {"type", "speed", "angle", "both_ways", "rest"});
            else known_keys(*v, path, {"type", "speed", "angle", "both_ways"});
            newer_keys(*v, path, {"both_ways"}, 3);
            newer_keys(*v, path, {"rest"}, 4);
            if (v->find("rest")) {
                g.visits = true;
                pair(*v, path, "rest", g.rest.data(), 1, 3600);
                if (g.rest[0] > g.rest[1]) fail(path + ".rest", "the shorter comes first");
            }
            flag(*v, path, "both_ways", g.both_ways);
            number(*v, path, "speed", g.speed, 0, 2, true);
            number(*v, path, "angle", g.angle, -360, 360, false);
            break;
        case Motion::fall:
            known_keys(*v, path, {"type", "speed", "sway", "sway_rate"});
            number(*v, path, "speed", g.speed, 0, 2, true);
            number(*v, path, "sway", g.sway, 0, 0.5f, false);
            g.sway_rate = {0.5f, 0.5f, -1};
            number(*v, path, "sway_rate", g.sway_rate, 0, 5, false);
            break;
        case Motion::orbit:
            known_keys(*v, path, {"type", "speed", "radius"});
            number(*v, path, "speed", g.speed, -360, 360, true);
            number(*v, path, "radius", g.radius, 0, 1, true);
            break;
        case Motion::wander:
            known_keys(*v, path, {"type", "speed", "turn"});
            number(*v, path, "speed", g.speed, 0, 2, true);
            number(*v, path, "turn", g.turn, 0, 720, false);
            break;
        case Motion::path: {
            known_keys(*v, path, {"type", "speed", "points", "closed"});
            number(*v, path, "speed", g.speed, 0, 2, true);
            const Value* points = v->find("points");
            if (!points || points->kind != Value::Kind::array || points->items.size() < 2 ||
                points->items.size() > max_path_points) {
                fail(path + ".points", "a list of 2 to " + std::to_string(max_path_points) + " points [x, y]");
                break;
            }
            for (std::size_t i = 0; i < points->items.size(); ++i) {
                const Value& p = points->items[i];
                const bool ok = p.kind == Value::Kind::array && p.items.size() == 2 &&
                                p.items[0].kind == Value::Kind::number && p.items[1].kind == Value::Kind::number &&
                                p.items[0].number >= -0.5 && p.items[0].number <= 1.5 && p.items[1].number >= -0.5 &&
                                p.items[1].number <= 1.5;
                if (!ok) fail(path + ".points[" + std::to_string(i) + "]", "[x, y], shares of the screen from -0.5 to 1.5");
                else g.points.push_back({static_cast<float>(p.items[0].number), static_cast<float>(p.items[1].number)});
            }
            if (const Value* c = v->find("closed")) {
                if (c->kind != Value::Kind::boolean) fail(path + ".closed", "true or false");
                else g.closed = c->boolean;
            }
            break;
        }
        case Motion::ground:
            known_keys(*v, path, {"type", "from", "to"});
            plain(*v, path, "from", g.from, 0, 1.5f, true);
            plain(*v, path, "to", g.to, 0, 1.5f, true);
            g.even = true; // from far to near, so near things cover far ones
            break;
        case Motion::radiate:
            known_keys(*v, path, {"type", "speed", "grow", "swirl", "until", "tints"});
            newer_keys(*v, path, {"until", "tints"});
            if (std::string until; v->find("until") && text(*v, path + ".", "until", until, 1, 16)) {
                g.to_edge = until == "edge";
                if (!g.to_edge && until != "corner") fail(path + ".until", "one of corner, edge");
            }
            if (const Value* list = v->find("tints")) {
                bool ok = list->kind == Value::Kind::array && list->items.size() >= 2 && list->items.size() <= max_tints;
                for (std::size_t i = 0; ok && i < list->items.size(); ++i) ok = parse_colour(list->items[i], g.tints.emplace_back());
                if (!ok) fail(path + ".tints", "a list of 2 to " + std::to_string(max_tints) + " colours \"#rrggbb\", from the centre out");
            }
            number(*v, path, "speed", g.speed, 0, 2, true);
            number(*v, path, "grow", g.grow, 0.1f, 10, false);
            number(*v, path, "swirl", g.swirl, -360, 360, false);
            break;
        }
    }

    void animation(const Value& v, const std::string& path, Animate& a, bool in_part) {
        if (!v.is_object()) return fail(path, "must be an object");
        std::string type;
        if (!text(v, path + ".", "type", type, 1, 16)) return;
        static const char* const names[] = {"spin", "pulse", "fade", "twinkle", "bend", "flap", "bob", "flicker", "swing"};
        int found = -1;
        for (int i = 0; i < 9; ++i)
            if (type == names[i]) found = i;
        if (found == (in_part ? 6 : 7)) return fail(path + ".type", in_part ? "bob is for groups, not parts" : "flicker is for parts, not groups");
        if (found < 0)
            return fail(path + ".type", std::string("one of spin, pulse, fade, twinkle, bend, flap") +
                                            (in_part ? ", flicker" : version >= 2 ? ", bob" : "") + (version >= 4 ? ", swing" : ""));
        if (found == 6 && version < 2) return fail(path + ".type", "bob needs \"format\": 2");
        if (found == 8 && version < 4) return fail(path + ".type", "swing needs \"format\": 4");
        a.type = static_cast<Animation>(found);
        if (in_part) plain(v, path, "phase", a.phase, 0, 1);
        else if (v.find("phase")) fail(path + ".phase", "only in a part's animations");
        if (a.type == Animation::bob) {
            known_keys(v, path, {"type", "rate", "height"});
            number(v, path, "rate", a.rate, 0, 10, true);
            number(v, path, "height", a.depth, 0, 0.2f, true);
            return;
        }
        if (a.type == Animation::spin) {
            known_keys(v, path, {"type", "speed", "phase"});
            number(v, path, "speed", a.speed, -720, 720, true);
            return;
        }
        if (a.type == Animation::swing) {
            known_keys(v, path, {"type", "rate", "degrees", "phase"});
            number(v, path, "rate", a.rate, 0, 10, true);
            number(v, path, "degrees", a.depth, 0, 180, true);
            return;
        }
        const bool bends = a.type == Animation::bend || a.type == Animation::flap;
        if (bends) known_keys(v, path, {"type", "rate", "depth", "waves", "phase"});
        else known_keys(v, path, {"type", "rate", "depth", "phase"});
        number(v, path, "rate", a.rate, 0, 10, true);
        number(v, path, "depth", a.depth, 0, a.type == Animation::pulse || a.type == Animation::flicker ? 0.9f : 1, true);
        a.waves = {0.5f, 0.5f, -1};
        if (bends) number(v, path, "waves", a.waves, 0, 3, false);
    }

    int picture(const Value& v, const std::string& path, const Scene& scene, const char* key = "picture") {
        std::string name;
        if (!text(v, path + ".", key, name, 1, 24)) return 0;
        for (std::size_t i = 0; i < scene.pictures.size(); ++i)
            if (scene.pictures[i].id == name) return static_cast<int>(i);
        fail(path + "." + key, "there is no picture '" + name + "'");
        return 0;
    }

    static bool two_numbers(const Value& v, float min, float max, float* out) {
        if (v.kind != Value::Kind::array || v.items.size() != 2) return false;
        for (std::size_t i = 0; i < 2; ++i) {
            const Value& n = v.items[i];
            if (n.kind != Value::Kind::number || !(n.number >= min && n.number <= max)) return false;
            out[i] = static_cast<float>(n.number);
        }
        return true;
    }

    // The animations of a group or a part.
    void animations(const Value& v, const std::string& path, std::vector<Animate>& out, bool in_part) {
        const Value* list = v.find("animations");
        if (!list) return;
        if (list->kind != Value::Kind::array || list->items.size() > max_animations)
            return fail(path + ".animations", "a list of at most " + std::to_string(max_animations));
        int bends = 0;
        for (std::size_t i = 0; i < list->items.size(); ++i) {
            Animate a;
            animation(list->items[i], path + ".animations[" + std::to_string(i) + "]", a, in_part);
            bends += a.type == Animation::bend || a.type == Animation::flap;
            out.push_back(a);
        }
        if (bends > 1) fail(path + ".animations", "one bend or flap at most");
    }

    // far: the longest `at` and lengths may be (10 sizes).
    void part(const Value& v, const std::string& path, const Scene& scene, const Group& g, Part& p) {
        const float far_most = 10 * (g.units > 0 ? g.units : 1);
        p.additive = g.additive;
        if (!v.is_object()) return fail(path, "must be an object");
        known_keys(v, path, {"picture", "at", "scale", "angle", "opacity", "tint", "additive", "low", "animations", "streak", "plane",
                             "hinge", "cord", "trail"});
        p.picture = picture(v, path, scene);
        if (const Value* at = v.find("at"); at && !two_numbers(*at, -far_most, far_most, p.at))
            fail(path + ".at", "[x, y], each from " + format(-far_most) + " to " + format(far_most));
        if (const Value* s = v.find("scale"); s && s->kind == Value::Kind::array) {
            pair(v, path, "scale", p.scale, 0.01f, 10);
        } else {
            plain(v, path, "scale", p.scale[0], 0.01f, 10);
            p.scale[1] = p.scale[0];
        }
        plain(v, path, "angle", p.angle, -360, 360);
        plain(v, path, "opacity", p.opacity, 0, 1);
        if (const Value* tint = v.find("tint"); tint && !parse_colour(*tint, p.tint)) fail(path + ".tint", "a colour \"#rrggbb\"");
        flag(v, path, "additive", p.additive);
        flag(v, path, "low", p.low);
        animations(v, path, p.animations, true);
        int shapes = 0;
        for (const char* key : {"streak", "plane", "hinge", "cord", "trail"}) shapes += v.find(key) != nullptr;
        if (shapes > 1) return fail(path, "at most one of streak, plane, hinge, cord, trail");
        if (std::string plane; v.find("plane") && text(v, path + ".", "plane", plane, 1, 16)) {
            if (plane == "floor") p.shape = Shape::floor;
            else if (plane != "screen") fail(path + ".plane", "one of screen, floor");
        }
        if (const Value* h = v.find("hinge")) {
            const std::string where = path + ".hinge";
            p.shape = Shape::hinge;
            if (!h->is_object()) return fail(where, "must be an object");
            known_keys(*h, where, {"side", "lift", "beat", "rate"});
            if (std::string side; text(*h, where + ".", "side", side, 1, 16)) {
                p.side = side == "far" ? -1.0f : 1.0f;
                if (side != "far" && side != "near") fail(where + ".side", "one of near, far");
            }
            plain(*h, where, "lift", p.lift, -90, 90, true);
            plain(*h, where, "beat", p.beat, 0, 90);
            plain(*h, where, "rate", p.rate, 0, 10);
        }
        if (const Value* c = v.find("cord")) {
            const std::string where = path + ".cord";
            p.shape = Shape::cord;
            if (!c->is_object()) return fail(where, "must be an object");
            known_keys(*c, where, {"to", "sag", "wave", "waves", "rate", "end", "end_scale"});
            pair(*c, where, "to", p.to, -far_most, far_most, true);
            plain(*c, where, "sag", p.sag, -far_most, far_most);
            pair(*c, where, "wave", p.wave, 0, far_most);
            plain(*c, where, "waves", p.waves, 0, 3);
            plain(*c, where, "rate", p.rate, 0, 10);
            if (c->find("end")) p.end = picture(*c, where, scene, "end");
            plain(*c, where, "end_scale", p.end_scale, 0.01f, 10);
            for (const Animate& a : p.animations)
                if (a.type != Animation::fade && a.type != Animation::twinkle) return fail(path + ".animations", "a cord can only fade or twinkle");
        }
        if (const Value* t = v.find("trail")) {
            const std::string where = path + ".trail";
            p.shape = Shape::trail;
            if (!t->is_object()) return fail(where, "must be an object");
            known_keys(*t, where, {"count", "rate", "from", "to", "scale", "opacity", "phase", "bursts", "wobble", "vary"});
            newer_keys(*t, where, {"bursts", "wobble", "vary"}, 4);
            whole(*t, where, "count", p.puffs, 1, max_trail, true);
            plain(*t, where, "rate", p.rate, 0, 10, true);
            pair(*t, where, "from", p.from, -far_most, far_most, true);
            pair(*t, where, "to", p.to, -far_most, far_most, true);
            pair(*t, where, "scale", p.grow, 0.01f, 10);
            pair(*t, where, "opacity", p.fade, 0, 1);
            plain(*t, where, "phase", p.phase, 0, 1);
            plain(*t, where, "wobble", p.wobble, 0, far_most);
            plain(*t, where, "vary", p.vary, 0, 0.9f);
            if (const Value* b = t->find("bursts")) {
                if (!b->is_object()) return fail(where + ".bursts", "must be an object");
                known_keys(*b, where + ".bursts", {"every", "lasts"});
                plain(*b, where + ".bursts", "every", p.every, 0.5f, 600, true);
                plain(*b, where + ".bursts", "lasts", p.lasts, 0.1f, 600, true);
                if (p.lasts > p.every) fail(where + ".bursts", "lasts must be at most every");
                if (p.rate <= 0) fail(where + ".bursts", "needs a rate above 0");
            }
        }
        if (const Value* streak = v.find("streak")) {
            p.shape = Shape::streak;
            for (const Animate& a : p.animations)
                if (a.type == Animation::spin || a.type == Animation::swing || a.type == Animation::flicker) return fail(path + ".animations", "a streak cannot spin, swing or flicker");
            if (!two_numbers(*streak, 0, 2, p.length)) fail(path + ".streak", "[length at the centre, length at the end], each from 0 to 2");
            if (v.find("angle")) fail(path + ".angle", "not with streak, which turns the picture itself");
        }
    }

    void group(const Value& v, const std::string& path, const Scene& scene, Group& g) {
        if (!v.is_object()) return fail(path, "must be an object");
        known_keys(v, path, {"picture", "parts", "variants", "lineup", "lineup_by", "count", "count_by", "max_count", "low", "size",
                             "size_by", "units", "opacity", "depth", "spread", "light", "tint", "additive", "motion", "animations", "band"});
        newer_keys(v, path, {"band"}, 3);
        newer_keys(v, path, {"parts", "variants", "lineup", "lineup_by", "count_by", "max_count", "low", "size_by", "units", "spread", "light"});
        flag(v, path, "additive", g.additive);
        plain(v, path, "units", g.units, 1, max_view_box);
        whole(v, path, "low", g.low, 0, max_count);
        if (std::string spread; v.find("spread") && text(v, path + ".", "spread", spread, 1, 16)) {
            g.even = spread == "even";
            if (!g.even && spread != "random") fail(path + ".spread", "one of random, even");
        }
        pair(v, path, "light", g.light.data(), 0, 1);
        pair(v, path, "band", g.band.data(), 0, 1);
        if (g.band[0] > g.band[1]) fail(path + ".band", "the top comes first");
        if ((v.find("picture") != nullptr) + (v.find("parts") != nullptr) + (v.find("variants") != nullptr) > 1)
            fail(path, v.find("variants") ? "give picture, parts or variants, only one of them" : "give picture or parts, not both");
        if (const Value* list = v.find("variants")) {
            variants(*list, path, scene, g);
        } else if (v.find("parts")) {
            parts(v, path, scene, g, g.variants.emplace_back().parts);
        } else {
            Part& only = g.variants.emplace_back().parts.emplace_back();
            only.picture = picture(v, path, scene);
            only.additive = g.additive;
        }
        lineup(v, path, g);
        if (const Value* c = v.find("count"); c && c->kind == Value::Kind::string && !c->text.empty() && c->text[0] == '$' && version >= 2) {
            Number count; // checks the option and its range
            number(v, path, "count", count, 1, static_cast<float>(max_count), true);
            if (count.option >= 0) {
                const Option& o = (*options)[static_cast<std::size_t>(count.option)];
                for (float x : {o.min, o.max, o.step, o.initial})
                    if (x != std::floor(x)) {
                        fail(path + ".count", "option '" + o.key + "' must have whole numbers");
                        break;
                    }
                g.count_option = count.option;
                g.count = static_cast<int>(o.max);
            }
        } else {
            whole(v, path, "count", g.count, 1, max_count, true);
        }
        if (std::string by; v.find("count_by") && text(v, path + ".", "count_by", by, 1, 16)) {
            if (by == "area") {
                float most = 0;
                plain(v, path, "max_count", most, 1, static_cast<float>(max_drawn), true);
                g.most = static_cast<int>(most);
                if (static_cast<float>(g.most) != most) fail(path + ".max_count", "must be a whole number");
                else if (g.most < g.count && most > 0) fail(path + ".max_count", "must be at least the count");
            } else if (by != "screen") {
                fail(path + ".count_by", "one of screen, area");
            }
        }
        if (v.find("max_count") && g.most == 0) fail(path + ".max_count", "only with \"count_by\": \"area\"");
        number(v, path, "size", g.size, 0.001f, 0.5f, true);
        if (std::string by; v.find("size_by") && text(v, path + ".", "size_by", by, 1, 16)) {
            g.short_side = by == "short_side";
            if (!g.short_side && by != "height") fail(path + ".size_by", "one of height, short_side");
        }
        number(v, path, "opacity", g.opacity, 0, 1, false);
        number(v, path, "depth", g.depth, 0.1f, 1, false);
        if (const Value* tint = v.find("tint")) {
            const bool one = parse_colour(*tint, g.tint_low);
            if (one) g.tint_high = g.tint_low;
            else if (!(tint->kind == Value::Kind::array && tint->items.size() == 2 &&
                       parse_colour(tint->items[0], g.tint_low) && parse_colour(tint->items[1], g.tint_high)))
                fail(path + ".tint", "a colour \"#rrggbb\", or two to mix between");
        }
        motion(v.find("motion"), path + ".motion", g);
        if (g.motion == Motion::ground) {
            if (!scene.has_ground) fail(path + ".motion.type", "ground needs the scene's \"ground\"");
            else if (!(g.from > scene.horizon && g.to > g.from)) fail(path + ".motion", "from must be below the ground's horizon, and to below from");
            for (const char* key : {"depth", "spread", "band"})
                if (v.find(key)) fail(path + "." + key, "not with the ground motion, which places things itself");
        }
        if (g.visits && (g.count != 1 || g.count_option >= 0 || g.most > 0)) fail(path + ".motion.rest", "only with \"count\": 1");
        const Value* list = v.find("variants");
        for (std::size_t k = 0; k < g.variants.size(); ++k) {
            Variant& variant = g.variants[k];
            const std::string where = list ? path + ".variants[" + std::to_string(k) + "]" : path;
            for (std::size_t i = 0; i < variant.parts.size(); ++i)
                if (variant.parts[i].shape == Shape::streak && g.motion != Motion::radiate)
                    fail(where + ".parts[" + std::to_string(i) + "].streak", "only with the radiate motion");
            if (!variant.own_speed) continue;
            if (g.motion == Motion::still) fail(where + ".speed", "not with the still motion");
            else number(list->items[k], where, "speed", variant.speed, g.motion == Motion::orbit ? -360.0f : 0.0f, g.motion == Motion::orbit ? 360.0f : 2.0f, true);
        }
        animations(v, path, g.animations, false);
    }

    void parts(const Value& v, const std::string& path, const Scene& scene, const Group& g, std::vector<Part>& out) {
        const Value* list = v.find("parts");
        if (!list || list->kind != Value::Kind::array || list->items.empty() || list->items.size() > max_parts)
            return fail(path + ".parts", "a list of 1 to " + std::to_string(max_parts) + " parts");
        for (std::size_t i = 0; i < list->items.size(); ++i)
            part(list->items[i], path + ".parts[" + std::to_string(i) + "]", scene, g, out.emplace_back());
    }

    void variants(const Value& list, const std::string& path, const Scene& scene, Group& g) {
        const std::size_t most = version >= 3 ? max_variants : max_variants_before_3;
        if (list.kind != Value::Kind::array || list.items.size() < 2 || list.items.size() > most)
            return fail(path + ".variants", "a list of 2 to " + std::to_string(most) + " variants");
        for (std::size_t i = 0; i < list.items.size(); ++i) {
            const Value& v = list.items[i];
            const std::string where = path + ".variants[" + std::to_string(i) + "]";
            Variant variant;
            if (!v.is_object()) {
                fail(where, "must be an object");
            } else {
                known_keys(v, where, {"id", "speed", "parts"});
                if (text(v, where + ".", "id", variant.id, 1, 24) && !is_name(variant.id, 1, 24, "-"))
                    fail(where + ".id", "a lower-case name: a letter, then letters, digits or -");
                for (const Variant& before : g.variants)
                    if (before.id == variant.id) fail(where + ".id", "'" + variant.id + "' is taken");
                variant.own_speed = v.find("speed") != nullptr; // read once the motion is known
                parts(v, where, scene, g, variant.parts);
            }
            g.variants.push_back(std::move(variant));
        }
    }

    // One list of variant ids.
    void lineup_list(const Value* list, const std::string& path, Group& g) {
        std::vector<int>& out = g.lineup.emplace_back();
        if (!list || list->kind != Value::Kind::array || list->items.empty() || list->items.size() > max_lineup)
            return fail(path, "a list of 1 to " + std::to_string(max_lineup) + " variants' ids");
        for (const Value& v : list->items) {
            int found = -1;
            for (std::size_t i = 0; i < g.variants.size(); ++i)
                if (v.kind == Value::Kind::string && g.variants[i].id == v.text) found = static_cast<int>(i);
            if (found < 0) fail(path, "there is no variant '" + v.text + "'");
            out.push_back(std::max(found, 0));
        }
    }

    void lineup(const Value& v, const std::string& path, Group& g) {
        const Value* list = v.find("lineup");
        const Value* by = v.find("lineup_by");
        if (!v.find("variants")) {
            if (list || by) fail(path + (list ? ".lineup" : ".lineup_by"), "only with variants");
            return;
        }
        if (!by) {
            if (list && list->kind == Value::Kind::string && list->text == "shuffle") {
                if (version < 3) return fail(path + ".lineup", "shuffle needs \"format\": 3");
                g.shuffled = true;
                list = nullptr;
            }
            if (list) return lineup_list(list, path + ".lineup", g);
            std::vector<int>& each = g.lineup.emplace_back(); // each in turn
            for (std::size_t i = 0; i < g.variants.size(); ++i) each.push_back(static_cast<int>(i));
            return;
        }
        const int option = by->kind == Value::Kind::string && by->text.size() > 1 && by->text[0] == '$' ? option_named(by->text.substr(1)) : -1;
        if (option < 0 || (*options)[static_cast<std::size_t>(option)].choices.empty())
            return fail(path + ".lineup_by", "\"$key\" of a drop-down option");
        g.lineup_option = option;
        if (!list || !list->is_object()) return fail(path + ".lineup", "with lineup_by, an object with a list for each choice");
        const auto& choices = (*options)[static_cast<std::size_t>(option)].choices;
        for (const auto& [key, value] : list->members)
            if (std::none_of(choices.begin(), choices.end(), [&](const auto& c) { return c.first == key; }))
                fail(path + ".lineup." + key, "not one of the option's choices");
        for (const auto& c : choices) lineup_list(list->find(c.first), path + ".lineup." + c.first, g);
    }
};

} // namespace

int Scene::capacity(const Group& g) const {
    if (g.visits) return 1;
    if (g.most > 0) return g.most;
    return static_cast<int>(std::ceil(static_cast<float>(g.count) * (options.size() > 1 ? options[1].max : usual_density)));
}

int Scene::drawn(const Group& g) const {
    int most = 0;
    for (const Variant& v : g.variants) {
        int n = 0;
        for (const Part& p : v.parts) n += p.drawn();
        most = std::max(most, n);
    }
    return capacity(g) * most;
}

bool reserved_id(const std::string& id) {
    return id == "vacuums" || id == "starfield" || id == "starfield-warp" || id == "scene" || id == "mystify";
}

bool parse_approved(const std::string& text, std::vector<std::string>& ids) {
    ids.clear();
    Value doc;
    if (!json::parse(text, doc)) return false;
    const Value* modules = doc.find("modules");
    if (!modules || modules->kind != Value::Kind::array) return false;
    for (const Value& id : modules->items) {
        if (id.kind != Value::Kind::string) {
            ids.clear();
            return false;
        }
        ids.push_back(id.text);
    }
    return true;
}

bool parse(const std::string& text, Scene& scene, std::vector<std::string>& errors, bool bundled) {
    errors.clear();
    scene = Scene{};
    if (text.size() > max_scene_bytes) {
        errors.push_back("scene.json: at most " + std::to_string(max_scene_bytes / 1024) + " KB");
        return false;
    }
    Value doc;
    if (!json::parse(text, doc)) {
        errors.push_back("scene.json: not valid JSON");
        return false;
    }
    if (!doc.is_object()) {
        errors.push_back("scene.json: must be an object");
        return false;
    }
    Reader r{errors};
    r.known_keys(doc, "", {"format", "id", "name", "description", "sky", "pictures", "speed", "density", "options", "groups", "ground"});
    const Value* format = doc.find("format");
    if (!format || format->kind != Value::Kind::number || (format->number != 1 && format->number != 2 && format->number != 3 && format->number != format_version))
        r.fail("format", "must be 1, 2, 3 or " + std::to_string(format_version));
    else
        r.version = static_cast<int>(format->number);
    r.newer_keys(doc, "", {"speed", "density"});
    r.newer_keys(doc, "", {"ground"}, 3);
    if (const Value* ground = doc.find("ground")) {
        scene.has_ground = true;
        if (!ground->is_object()) {
            r.fail("ground", "must be an object");
        } else {
            r.known_keys(*ground, "ground", {"horizon", "pan", "pan_period"});
            r.plain(*ground, "ground", "horizon", scene.horizon, 0, 0.95f, true);
            r.plain(*ground, "ground", "pan", scene.pan, 0, 1);
            r.plain(*ground, "ground", "pan_period", scene.pan_period, 5, 3600);
        }
    }
    if (r.text(doc, "", "id", scene.id, 3, 32)) {
        if (!is_name(scene.id, 3, 32, "-")) r.fail("id", "a lower-case name: a letter, then letters, digits or -");
        else if (!bundled && reserved_id(scene.id)) r.fail("id", "'" + scene.id + "' belongs to a module that comes with the saver");
    }
    r.text(doc, "", "name", scene.name, 1, 40);
    r.text(doc, "", "description", scene.description, 1, 240);
    if (const Value* sky = doc.find("sky")) {
        if (parse_colour(*sky, scene.sky_top)) scene.sky_bottom = scene.sky_top;
        else if (!(sky->kind == Value::Kind::array && sky->items.size() == 2 && parse_colour(sky->items[0], scene.sky_top) &&
                   parse_colour(sky->items[1], scene.sky_bottom)))
            r.fail("sky", "a colour \"#rrggbb\", or [top, bottom] for a gradient");
    }

    const Value* pictures = doc.find("pictures");
    const std::size_t most_pictures = r.version >= 3 ? max_pictures : max_pictures_before_3;
    if (!pictures || pictures->kind != Value::Kind::array || pictures->items.empty() ||
        pictures->items.size() > most_pictures) {
        r.fail("pictures", "a list of 1 to " + std::to_string(most_pictures) + " pictures");
    } else {
        for (std::size_t i = 0; i < pictures->items.size(); ++i) {
            const Value& p = pictures->items[i];
            const std::string path = "pictures[" + std::to_string(i) + "]";
            if (!p.is_object()) {
                r.fail(path, "must be an object");
                continue;
            }
            r.known_keys(p, path, {"id", "file", "soft"});
            r.newer_keys(p, path, {"soft"}, 3);
            Picture picture;
            r.flag(p, path, "soft", picture.soft);
            if (r.text(p, path + ".", "id", picture.id, 1, 24) && !is_name(picture.id, 1, 24, "-"))
                r.fail(path + ".id", "a lower-case name: a letter, then letters, digits or -");
            if (r.text(p, path + ".", "file", picture.file, 5, 48)) {
                const std::string& f = picture.file;
                bool ok = f.size() > 4 && f.compare(f.size() - 4, 4, ".svg") == 0 && f[0] != '.';
                for (char c : f) ok = ok && word_char(c, true, "._-");
                if (!ok) r.fail(path + ".file", "a file name in the scene's folder: lower-case letters, digits, . _ -, ending in .svg");
            }
            for (const Picture& before : scene.pictures)
                if (before.id == picture.id) r.fail(path + ".id", "'" + picture.id + "' is taken");
            scene.pictures.push_back(picture);
        }
    }

    r.options_list(doc, scene.options);
    r.options = &scene.options;
    scene.speed_moves_only = r.speed_moves_only;

    const Value* groups = doc.find("groups");
    if (!groups || groups->kind != Value::Kind::array || groups->items.empty() || groups->items.size() > max_groups) {
        r.fail("groups", "a list of 1 to " + std::to_string(max_groups) + " groups");
    } else {
        int total = 0;
        std::size_t drawn = 0;
        for (std::size_t i = 0; i < groups->items.size(); ++i) {
            Group g;
            r.group(groups->items[i], "groups[" + std::to_string(i) + "]", scene, g);
            total += g.count;
            drawn += static_cast<std::size_t>(scene.drawn(g));
            scene.groups.push_back(std::move(g));
        }
        if (total > max_total_count)
            r.fail("groups", "at most " + std::to_string(max_total_count) + " things in all (there are " + std::to_string(total) + ")");
        else if (drawn > static_cast<std::size_t>(max_drawn))
            r.fail("groups", "at most " + std::to_string(max_drawn) + " pictures drawn in all (there can be " + std::to_string(drawn) +
                                 ": each group's most things, times its parts)");
    }
    return errors.empty();
}

bool set_picture(Picture& picture, const std::string& svg, std::vector<std::string>& errors) {
    const std::string where = "pictures/" + picture.file;
    if (svg.size() > max_picture_bytes) {
        errors.push_back(where + ": at most " + std::to_string(max_picture_bytes / 1024) + " KB");
        return false;
    }
    // Plain drawing only: nothing that runs, fetches or expands. The host checks every element and attribute against
    // a list before a draft is shown; this is a second, simpler fence for files put in place by hand.
    std::string lower = svg;
    for (char& c : lower)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    for (const char* name_space : {"http://www.w3.org/2000/svg", "http://www.w3.org/1999/xlink"}) // names, not fetched
        for (std::size_t at; (at = lower.find(name_space)) != std::string::npos;) lower.erase(at, std::strlen(name_space));
    for (const char* banned : {"<!doctype", "<!entity", "<script", "<foreignobject", "<image", "<use", "javascript:",
                               "http:", "https:", "file:", "data:"}) {
        if (lower.find(banned) != std::string::npos) {
            errors.push_back(where + ": '" + banned + "' is not allowed in a scene's pictures");
            return false;
        }
    }
    // The root element's viewBox: four numbers, separated by spaces or commas.
    const std::size_t root = svg.find("<svg");
    const std::size_t close = root == std::string::npos ? root : svg.find('>', root);
    const std::size_t at = root == std::string::npos ? root : svg.find("viewBox=", root);
    if (at == std::string::npos || at > close || at + 9 >= svg.size()) {
        errors.push_back(where + ": the <svg> element needs a viewBox");
        return false;
    }
    const char quote = svg[at + 8];
    const std::size_t end = svg.find(quote, at + 9);
    if ((quote != '"' && quote != '\'') || end == std::string::npos || end > close) {
        errors.push_back(where + ": the viewBox is not quoted");
        return false;
    }
    std::string numbers = svg.substr(at + 9, end - at - 9);
    for (char& c : numbers)
        if (c == ',') c = ' ';
    float v[4];
    const char* p = numbers.c_str();
    for (int i = 0; i < 4; ++i) {
        char* next = nullptr;
        v[i] = std::strtof(p, &next);
        if (next == p || !std::isfinite(v[i])) {
            errors.push_back(where + ": the viewBox must be four numbers");
            return false;
        }
        p = next;
    }
    while (*p == ' ') ++p;
    if (*p) {
        errors.push_back(where + ": the viewBox must be four numbers");
        return false;
    }
    if (v[2] <= 0 || v[3] <= 0 || v[2] > max_view_box || v[3] > max_view_box ||
        std::fabs(v[0]) > max_view_box || std::fabs(v[1]) > max_view_box) {
        errors.push_back(where + ": the viewBox width and height must be from 0 to " + format(max_view_box));
        return false;
    }
    for (int i = 0; i < 4; ++i) picture.view_box[i] = v[i];
    return true;
}

} // namespace fv::scene
