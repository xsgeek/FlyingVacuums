// Core tests: the command line, the style interface rules, and a recorded frame compared with an approved snapshot.
// Run: CoreTests.exe (from the build output). A mismatch writes tests/snapshots/<name>.received.svg.

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/json.h"
#include "core/settings_model.h"
#include "core/svg_recorder.h"
#include "platform/windows/command_line.h"
#include "styles/registry.h"
#include "styles/starfield/starfield.h"
#include "styles/vacuums/vacuums.h"

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++g_failures;
}

std::wstring snapshot_dir() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring p = path;
    for (int i = 0; i < 4; ++i) p = p.substr(0, p.find_last_of(L'\\')); // out\<platform>\<config>\CoreTests.exe
    return p + L"\\tests\\snapshots\\";
}

void command_line_tests() {
    using fv::win::SaverMode;
    using fv::win::parse_command_line;
    check(parse_command_line(L"/s").mode == SaverMode::Fullscreen, "/s is full screen");
    check(parse_command_line(L"-S").mode == SaverMode::Fullscreen, "-S is full screen");
    check(parse_command_line(L"/p 1234").parent == 1234, "/p 1234 reads the window");
    check(parse_command_line(L"/p:77").mode == SaverMode::Preview, "/p:77 is a preview");
    check(parse_command_line(L"/p").mode == SaverMode::Configure, "/p without a window is Configure");
    check(parse_command_line(L"").mode == SaverMode::Configure, "nothing is Configure");
    check(parse_command_line(L"/c:55").parent == 55, "/c:55 reads the window");
    const auto w = parse_command_line(L"/w /exit-after 3 /log C:\\t\\a b.log");
    check(w.mode == SaverMode::Windowed && w.exit_after_seconds == 3, "/w with /exit-after");
    check(w.log_path == L"C:\\t\\a b.log", "/log keeps the rest of the line");
    const auto snap = parse_command_line(L"/snapshot out.png 2.5");
    check(snap.mode == SaverMode::Snapshot && snap.snapshot_path == L"out.png" && snap.snapshot_seconds == 2.5f,
          "/snapshot path seconds");
    check(parse_command_line(L"/s /lose-device 5").lose_device_after_seconds == 5, "/lose-device seconds");
    check(parse_command_line(L"/c:42 /theme Dark").theme == L"dark" && parse_command_line(L"/c:42 /theme Dark").parent == 42,
          "/c with /theme dark");
    check(parse_command_line(L"/c /theme blue").theme.empty(), "/theme ignores anything but light and dark");
    {
        const fv::win::SaverCommand i = parse_command_line(L"/install /set-default /quiet");
        check(i.mode == fv::win::SaverMode::Install && i.set_default && i.quiet, "/install /set-default /quiet");
        const fv::win::SaverCommand u = parse_command_line(L"-UNINSTALL");
        check(u.mode == fv::win::SaverMode::Uninstall && !u.quiet, "/uninstall");
        check(parse_command_line(L"/i").mode == fv::win::SaverMode::Configure, "/i alone is not /install");
    }
    const auto m = parse_command_line(L"/w /module starfield-warp /set speed=2 /set density=0.5");
    check(m.module == L"starfield-warp" && m.options.size() == 2 && m.options[1].first == L"density" &&
              m.options[1].second == L"0.5",
          "/module and /set");
}

// Runs a style for a number of frames and checks every frame it sends.
bool frames_are_sound(const fv_style_api* api, void* style, std::vector<fv_instance>& storage, int frames) {
    const fv_style_info* info = api->describe();
    fv_frame frame{storage.data(), 0, static_cast<uint32_t>(storage.size()), 1600, 900};
    bool sound = true;
    for (int i = 0; i < frames; ++i) {
        api->update(style, 1.0f / 30);
        frame.count = 0;
        api->emit(style, &frame);
        sound = sound && frame.count < frame.capacity; // never full: nothing was dropped
        for (uint32_t k = 0; k < frame.count; ++k) {
            const fv_instance& n = frame.items[k];
            const float v[6] = {n.m.a, n.m.b, n.m.c, n.m.d, n.m.e, n.m.f};
            for (float x : v) sound = sound && std::isfinite(x);
            for (float x : n.shape) sound = sound && std::isfinite(x);
            sound = sound && n.sprite < info->sprite_count;
        }
    }
    return sound;
}

void json_tests() {
    using fv::json::Value;
    Value v;
    check(fv::json::parse("{\"a\": [1, 2.5, -3e2, true, false, null], \"b\": {\"c\": \"x\\u00e9\\ud83d\\ude00\\n\"}}", v) &&
              v.find("a")->items.size() == 6 && v.find("a")->items[2].number == -300 &&
              v.find("b")->find("c")->text == "x\xc3\xa9\xf0\x9f\x98\x80\n",
          "json: reads arrays, numbers, escapes and surrogate pairs");
    Value again;
    check(fv::json::parse(fv::json::dump(v), again) && fv::json::dump(again) == fv::json::dump(v), "json: writes what it reads");
    const char* bad[] = {"", "{", "{\"a\" 1}", "[1,]", "01", "\"\\x\"", "{} x", "tru", "1.", "\"\\udc00\""};
    bool refused = true;
    for (const char* text : bad) {
        Value w = Value::of(7.0);
        refused = refused && !fv::json::parse(text, w) && w.number == 7.0;
    }
    check(refused, "json: refuses broken text and leaves the value alone");
    std::string deep(200, '[');
    check(!fv::json::parse(deep + std::string(200, ']'), v), "json: refuses nesting deeper than 64");
}

void saved_settings_tests() {
    using fv::json::Value;
    const fv_style_info& vac = *fv::styles::vacuums()->describe();
    const std::vector<std::string> ids = {"vacuums", "starfield", "starfield-warp"};
    Value doc;
    check(fv::json::parse("{\"module\": \"starfield\", \"host\": {\"token\": \"keep\"}, \"modules\": {\"vacuums\": "
                          "{\"style\": \"jets\", \"count\": 99, \"speed\": \"fast\"}}}",
                          doc),
          "settings: a sample file reads");
    check(fv::settings::module_id(doc, ids, "vacuums") == "starfield", "settings: the saved module is used");
    Value unknown = doc;
    unknown.at("module") = Value::of(std::string("rockets"));
    check(fv::settings::module_id(unknown, ids, "vacuums") == "vacuums", "settings: an unknown module falls back");
    const auto options = fv::settings::options_for(doc, vac);
    check(options.size() == 3 && options[0].second == "jets" && options[1].second == "11" && options[2].second == "1",
          "settings: good values are kept, bad ones fall back to defaults");
    fv::settings::set_option(doc, "vacuums", vac.options[2], "0.3");
    fv::settings::set_option(doc, "vacuums", vac.options[1], "7.4");
    fv::settings::set_module_id(doc, "vacuums");
    const std::string text = fv::json::dump(doc);
    check(text.find("\"speed\": 0.3\n") != std::string::npos && text.find("\"count\": 7,\n") != std::string::npos,
          "settings: numbers are saved snapped and tidy");
    check(text.find("\"token\": \"keep\"") != std::string::npos, "settings: keys from other programs are kept");

    // Every module accepts its own defaults, and every choice.
    std::size_t count = 0;
    const fv_style_api* const* list = fv::styles::all(count);
    bool accepted = true;
    for (std::size_t i = 0; i < count; ++i) {
        const fv_style_info& info = *list[i]->describe();
        void* s = list[i]->create(1);
        accepted = accepted && info.option_count > 0;
        for (uint32_t k = 0; k < info.option_count; ++k) {
            const fv_option& o = info.options[k];
            accepted = accepted && list[i]->apply(s, o.key, fv::settings::default_text(o).c_str()) == 1;
            if (o.kind == FV_OPTION_CHOICE) {
                const auto choices = fv::settings::split_choices(o.choices);
                accepted = accepted && choices.size() == fv::settings::split_choices(o.choice_labels).size();
                for (const auto& c : choices) accepted = accepted && list[i]->apply(s, o.key, c.c_str()) == 1;
            } else {
                accepted = accepted && list[i]->apply(s, o.key, fv::settings::format_number(o.min).c_str()) == 1 &&
                           list[i]->apply(s, o.key, fv::settings::format_number(o.max).c_str()) == 1;
            }
        }
        list[i]->destroy(s);
    }
    check(accepted, "settings: every module accepts its defaults, its choices and its ranges");
}

void settings_tests() {
    const fv_style_api* api = fv::styles::vacuums();
    const fv_style_info* info = api->describe();
    std::vector<fv_instance> storage(info->max_instances);
    void* s = api->create(7);
    api->resize(s, 1600, 900);
    check(api->apply(s, "style", "jets") == 1 && api->apply(s, "count", "24") == 1 && api->apply(s, "speed", "3") == 1,
          "style, count and speed are accepted");
    check(frames_are_sound(api, s, storage, 120), "24 jets at full speed fit and stay finite");
    check(api->apply(s, "style", "rockets") == 0 && api->apply(s, "count", "0") == 0 && api->apply(s, "count", "25") == 0 &&
              api->apply(s, "count", "3x") == 0 && api->apply(s, "speed", "9") == 0 && api->apply(s, "colour", "red") == 0,
          "bad settings are refused");
    api->set_quality(s, FV_QUALITY_LOW);
    check(frames_are_sound(api, s, storage, 60), "low quality frames are sound");
    api->apply(s, "style", "wings");
    api->apply(s, "count", "1");
    api->set_quality(s, FV_QUALITY_FULL);
    check(frames_are_sound(api, s, storage, 60), "a single vacuum is sound");
    api->destroy(s);
}

// Every module: sound frames, the same seed gives the same frame, and frame 300 matches its approved snapshot.
void style_tests(const fv_style_api* api) {
    const fv_style_info* info = api->describe();
    const std::string id = info->id;
    auto say = [&](const char* what) { return id + ": " + what; };
    check(api->abi == FV_STYLE_ABI, say("uses this ABI").c_str());
    check(info->sprite_count > 0 && info->max_instances > 0 && info->name && info->description,
          say("describes itself and its sprites").c_str());

    std::vector<fv_instance> storage(info->max_instances);
    fv_frame frame{storage.data(), 0, static_cast<uint32_t>(storage.size()), 1600, 900};

    void* a = api->create(42);
    void* b = api->create(42);
    api->resize(a, 1600, 900);
    api->resize(b, 1600, 900);
    bool fits = true, finite = true, known = true;
    for (int i = 0; i < 300; ++i) { // ten seconds at 30 frames a second
        api->update(a, 1.0f / 30);
        api->update(b, 1.0f / 30);
        frame.count = 0;
        api->emit(a, &frame);
        fits = fits && frame.count < info->max_instances;
        for (uint32_t k = 0; k < frame.count; ++k) {
            const fv_instance& n = frame.items[k];
            const float v[6] = {n.m.a, n.m.b, n.m.c, n.m.d, n.m.e, n.m.f};
            for (float x : v) finite = finite && std::isfinite(x);
            for (float x : n.shape) finite = finite && std::isfinite(x);
            known = known && n.sprite < info->sprite_count;
        }
    }
    check(fits, say("every frame fits in max_instances").c_str());
    check(finite, say("every matrix is finite").c_str());
    check(known, say("every sprite is one the style described").c_str());

    const std::string recorded = fv::record_svg(frame, *info);
    frame.count = 0;
    api->emit(b, &frame);
    check(fv::record_svg(frame, *info) == recorded, say("the same seed gives the same frame").c_str());
    api->destroy(a);
    api->destroy(b);

    const std::wstring dir = snapshot_dir(), name(id.begin(), id.end());
    std::ifstream approved(dir + name + L".approved.svg", std::ios::binary);
    std::stringstream text;
    text << approved.rdbuf();
    std::string expected = text.str();
    for (size_t at; (at = expected.find('\r')) != std::string::npos;) expected.erase(at, 1);
    const bool same = approved && expected == recorded;
    check(same, say("frame 300 matches its approved snapshot in tests/snapshots").c_str());
    if (!same) std::ofstream(dir + name + L".received.svg", std::ios::binary) << recorded;
}

void starfield_tests() {
    const fv_style_api* api = fv::styles::starfield();
    std::vector<fv_instance> storage(api->describe()->max_instances);
    fv_frame frame{storage.data(), 0, static_cast<uint32_t>(storage.size()), 1600, 900};
    void* s = api->create(3);
    api->resize(s, 1600, 900);
    check(api->apply(s, "speed", "2") == 1 && api->apply(s, "density", "0.5") == 1, "starfield: speed and density are accepted");
    check(api->apply(s, "speed", "0") == 0 && api->apply(s, "density", "9") == 0 && api->apply(s, "count", "5") == 0,
          "starfield: bad settings are refused");
    api->apply(s, "speed", "1");

    // Follow each star: as it moves out it may grow, but never past a third more than when it was first seen.
    std::vector<float> first, last_r;
    bool capped = true, grows = true, outward = true;
    for (int i = 0; i < 400; ++i) {
        api->update(s, 1.0f / 30);
        frame.count = 0;
        api->emit(s, &frame);
        if (first.empty()) {
            first.assign(frame.count, 0);
            last_r.assign(frame.count, 0);
        }
        for (uint32_t k = 0; k < frame.count && k < first.size(); ++k) {
            const fv_instance& n = frame.items[k];
            const float across = n.m.a, r = std::hypot(n.m.e - 800, n.m.f - 450);
            if (first[k] == 0 || r < last_r[k]) first[k] = across; // new, or born again at the centre
            else {
                grows = grows && across >= first[k] * 0.9999f;
                outward = outward && r > last_r[k];
            }
            capped = capped && across <= first[k] * (4.0f / 3.0f) * 1.0001f;
            last_r[k] = r;
        }
    }
    check(outward, "starfield: stars only move outward");
    check(grows, "starfield: stars never shrink as they go");
    check(capped, "starfield: no star grows more than a third");
    api->destroy(s);
}

void warp_tests() {
    const fv_style_api* api = fv::styles::starfield_warp();
    std::vector<fv_instance> storage(api->describe()->max_instances);
    fv_frame frame{storage.data(), 0, static_cast<uint32_t>(storage.size()), 1600, 900};
    void* s = api->create(5);
    api->resize(s, 1600, 900);
    const float reach = 0.5f * std::hypot(1600.0f, 900.0f);
    std::vector<float> last_r, last_length;
    bool longer = true, blue_inside = true, red_outside = true;
    for (int i = 0; i < 300; ++i) {
        api->update(s, 1.0f / 30);
        frame.count = 0;
        api->emit(s, &frame);
        last_r.resize(frame.count, 0);
        last_length.resize(frame.count, 0);
        for (uint32_t k = 0; k + 1 < frame.count; k += 2) { // a streak, then its star
            const fv_instance& n = frame.items[k];
            const float r = std::hypot(n.m.e - 800, n.m.f - 450), length = std::hypot(n.m.a, n.m.b) * 100;
            if (r > last_r[k] && last_length[k] > 0) longer = longer && length >= last_length[k] * 0.9999f;
            if (n.tint[2] > n.tint[0] + 0.05f) blue_inside = blue_inside && r < 0.55f * reach;
            if (n.tint[0] > n.tint[2] + 0.05f) red_outside = red_outside && r > 0.2f * reach;
            last_r[k] = r;
            last_length[k] = length;
        }
    }
    check(longer, "starfield-warp: streaks get longer as they go out");
    check(blue_inside, "starfield-warp: blue streaks are near the centre");
    check(red_outside, "starfield-warp: red streaks are near the edges");
    api->destroy(s);
}

} // namespace

int main() {
    command_line_tests();
    json_tests();
    saved_settings_tests();
    settings_tests();
    starfield_tests();
    warp_tests();
    std::size_t count = 0;
    const fv_style_api* const* list = fv::styles::all(count);
    check(count == 3 && fv::styles::find("starfield-warp") && !fv::styles::find("nope"), "the module list");
    for (std::size_t i = 0; i < count; ++i) style_tests(list[i]);
    std::printf("%s: %d failure(s)\n", g_failures ? "FAILED" : "ok", g_failures);
    return g_failures ? 1 : 0;
}
