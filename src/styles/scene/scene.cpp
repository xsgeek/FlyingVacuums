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

    // Keys that came with format 2.
    void newer_keys(const Value& object, const std::string& path, std::initializer_list<const char*> keys) {
        if (version >= 2) return;
        for (const char* k : keys)
            if (object.find(k)) fail(path.empty() ? k : path + "." + k, "needs \"format\": 2");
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
            if (options)
                for (std::size_t i = 0; i < options->size(); ++i)
                    if ((*options)[i].key == name) found = static_cast<int>(i);
            if (found < 0) return fail(where, "there is no option '" + name + "'");
            const Option& o = (*options)[static_cast<std::size_t>(found)];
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
        known_keys(*v, path, {"min", "max", "step", "default"});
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
        own_range(doc.find("density"), "density", out[1], 0.05f, max_density);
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
            known_keys(o, path, {"key", "label", "min", "max", "step", "default"});
            Option option;
            if (text(o, path + ".", "key", option.key, 1, 16) && !is_name(option.key, 1, 16, "_"))
                fail(path + ".key", "a lower-case name: a letter, then letters, digits or _");
            for (const Option& before : out)
                if (before.key == option.key) fail(path + ".key", "'" + option.key + "' is taken");
            text(o, path + ".", "label", option.label, 1, 24);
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

    void motion(const Value* v, const std::string& path, Group& g) {
        if (!v || !v->is_object()) return fail(path, v ? "must be an object" : "missing");
        std::string type;
        if (!text(*v, path + ".", "type", type, 1, 16)) return;
        static const char* const names[] = {"still", "drift", "fall", "orbit", "wander", "path", "radiate"};
        int found = -1;
        for (int i = 0; i < 7; ++i)
            if (type == names[i]) found = i;
        if (found < 0) return fail(path + ".type", "one of still, drift, fall, orbit, wander, path, radiate");
        g.motion = static_cast<Motion>(found);
        switch (g.motion) {
        case Motion::still: known_keys(*v, path, {"type"}); break;
        case Motion::drift:
            known_keys(*v, path, {"type", "speed", "angle"});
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

    void animation(const Value& v, const std::string& path, Animate& a) {
        if (!v.is_object()) return fail(path, "must be an object");
        std::string type;
        if (!text(v, path + ".", "type", type, 1, 16)) return;
        static const char* const names[] = {"spin", "pulse", "fade", "twinkle", "bend", "flap"};
        int found = -1;
        for (int i = 0; i < 6; ++i)
            if (type == names[i]) found = i;
        if (found < 0) return fail(path + ".type", "one of spin, pulse, fade, twinkle, bend, flap");
        a.type = static_cast<Animation>(found);
        if (a.type == Animation::spin) {
            known_keys(v, path, {"type", "speed"});
            number(v, path, "speed", a.speed, -720, 720, true);
            return;
        }
        const bool bends = a.type == Animation::bend || a.type == Animation::flap;
        if (bends) known_keys(v, path, {"type", "rate", "depth", "waves"});
        else known_keys(v, path, {"type", "rate", "depth"});
        number(v, path, "rate", a.rate, 0, 10, true);
        number(v, path, "depth", a.depth, 0, a.type == Animation::pulse ? 0.9f : 1, true);
        a.waves = {0.5f, 0.5f, -1};
        if (bends) number(v, path, "waves", a.waves, 0, 3, false);
    }

    int picture(const Value& v, const std::string& path, const Scene& scene) {
        std::string name;
        if (!text(v, path + ".", "picture", name, 1, 24)) return 0;
        for (std::size_t i = 0; i < scene.pictures.size(); ++i)
            if (scene.pictures[i].id == name) return static_cast<int>(i);
        fail(path + ".picture", "there is no picture '" + name + "'");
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

    void part(const Value& v, const std::string& path, const Scene& scene, Part& p) {
        if (!v.is_object()) return fail(path, "must be an object");
        known_keys(v, path, {"picture", "at", "scale", "angle", "opacity", "streak"});
        p.picture = picture(v, path, scene);
        if (const Value* at = v.find("at"); at && !two_numbers(*at, -10, 10, p.at))
            fail(path + ".at", "[x, y], each from -10 to 10");
        plain(v, path, "scale", p.scale, 0.01f, 10);
        plain(v, path, "angle", p.angle, -360, 360);
        plain(v, path, "opacity", p.opacity, 0, 1);
        if (const Value* streak = v.find("streak")) {
            p.streak = true;
            if (!two_numbers(*streak, 0, 2, p.length)) fail(path + ".streak", "[length at the centre, length at the end], each from 0 to 2");
            if (v.find("angle")) fail(path + ".angle", "not with streak, which turns the picture itself");
        }
    }

    void group(const Value& v, const std::string& path, const Scene& scene, Group& g) {
        if (!v.is_object()) return fail(path, "must be an object");
        known_keys(v, path, {"picture", "parts", "count", "count_by", "max_count", "size", "size_by", "opacity", "depth", "tint",
                             "additive", "motion", "animations"});
        newer_keys(v, path, {"parts", "count_by", "max_count", "size_by"});
        if (const Value* list = v.find("parts")) {
            if (v.find("picture")) fail(path, "give picture or parts, not both");
            if (list->kind != Value::Kind::array || list->items.empty() || list->items.size() > max_parts)
                fail(path + ".parts", "a list of 1 to " + std::to_string(max_parts) + " parts");
            else
                for (std::size_t i = 0; i < list->items.size(); ++i)
                    part(list->items[i], path + ".parts[" + std::to_string(i) + "]", scene, g.parts.emplace_back());
        } else {
            g.parts.emplace_back().picture = picture(v, path, scene);
        }
        Number count;
        number(v, path, "count", count, 1, static_cast<float>(max_count), true, false);
        g.count = static_cast<int>(count.low);
        if (static_cast<float>(g.count) != count.low) fail(path + ".count", "must be a whole number");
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
        if (const Value* additive = v.find("additive")) {
            if (additive->kind != Value::Kind::boolean) fail(path + ".additive", "true or false");
            else g.additive = additive->boolean;
        }
        motion(v.find("motion"), path + ".motion", g);
        for (std::size_t i = 0; i < g.parts.size(); ++i)
            if (g.parts[i].streak && g.motion != Motion::radiate)
                fail(path + ".parts[" + std::to_string(i) + "].streak", "only with the radiate motion");
        if (const Value* list = v.find("animations")) {
            if (list->kind != Value::Kind::array || list->items.size() > max_animations) {
                fail(path + ".animations", "a list of at most " + std::to_string(max_animations));
                return;
            }
            int bends = 0;
            for (std::size_t i = 0; i < list->items.size(); ++i) {
                Animate a;
                animation(list->items[i], path + ".animations[" + std::to_string(i) + "]", a);
                bends += a.type == Animation::bend || a.type == Animation::flap;
                g.animations.push_back(a);
            }
            if (bends > 1) fail(path + ".animations", "one bend or flap at most");
        }
    }
};

} // namespace

int Scene::capacity(const Group& g) const {
    if (g.most > 0) return g.most;
    return static_cast<int>(std::ceil(static_cast<float>(g.count) * (options.size() > 1 ? options[1].max : usual_density)));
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
    scene.bundled = bundled;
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
    r.known_keys(doc, "", {"format", "id", "name", "description", "sky", "pictures", "speed", "density", "options", "groups"});
    const Value* format = doc.find("format");
    if (!format || format->kind != Value::Kind::number || (format->number != 1 && format->number != format_version))
        r.fail("format", "must be 1 or " + std::to_string(format_version));
    else
        r.version = static_cast<int>(format->number);
    r.newer_keys(doc, "", {"speed", "density"});
    if (r.text(doc, "", "id", scene.id, 3, 32)) {
        if (!is_name(scene.id, 3, 32, "-")) r.fail("id", "a lower-case name: a letter, then letters, digits or -");
        else if (!bundled && reserved_id(scene.id)) r.fail("id", "'" + scene.id + "' belongs to a built-in module");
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
    if (!pictures || pictures->kind != Value::Kind::array || pictures->items.empty() ||
        pictures->items.size() > max_pictures) {
        r.fail("pictures", "a list of 1 to " + std::to_string(max_pictures) + " pictures");
    } else {
        for (std::size_t i = 0; i < pictures->items.size(); ++i) {
            const Value& p = pictures->items[i];
            const std::string path = "pictures[" + std::to_string(i) + "]";
            if (!p.is_object()) {
                r.fail(path, "must be an object");
                continue;
            }
            r.known_keys(p, path, {"id", "file"});
            Picture picture;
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
            drawn += static_cast<std::size_t>(scene.capacity(g)) * g.parts.size();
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
