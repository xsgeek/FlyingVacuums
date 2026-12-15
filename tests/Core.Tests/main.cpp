// Core tests: the command line, the style interface rules, and a recorded frame compared with an approved snapshot.
// Run: CoreTests.exe (from the build output). A mismatch writes tests/snapshots/<name>.received.svg.

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/svg_recorder.h"
#include "platform/windows/command_line.h"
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

void style_tests() {
    const fv_style_api* api = fv::styles::vacuums();
    const fv_style_info* info = api->describe();
    check(api->abi == FV_STYLE_ABI, "the vacuums style uses this ABI");
    check(info->sprite_count > 0 && info->max_instances > 0, "the vacuums style describes its sprites");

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
    check(fits, "every frame fits in max_instances");
    check(finite, "every matrix is finite");
    check(known, "every sprite is one the style described");

    const std::string recorded = fv::record_svg(frame, *info);
    frame.count = 0;
    api->emit(b, &frame);
    check(fv::record_svg(frame, *info) == recorded, "the same seed gives the same frame");
    api->destroy(a);
    api->destroy(b);

    const std::wstring dir = snapshot_dir();
    std::ifstream approved(dir + L"vacuums.approved.svg", std::ios::binary);
    std::stringstream text;
    text << approved.rdbuf();
    std::string expected = text.str();
    for (size_t at; (at = expected.find('\r')) != std::string::npos;) expected.erase(at, 1);
    const bool same = approved && expected == recorded;
    check(same, "frame 300 matches tests/snapshots/vacuums.approved.svg");
    if (!same) std::ofstream(dir + L"vacuums.received.svg", std::ios::binary) << recorded;
}

} // namespace

int main() {
    command_line_tests();
    settings_tests();
    style_tests();
    std::printf("%s: %d failure(s)\n", g_failures ? "FAILED" : "ok", g_failures);
    return g_failures ? 1 : 0;
}
