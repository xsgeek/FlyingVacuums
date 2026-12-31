// Core tests: the command line, the style interface rules, and a recorded frame compared with an approved snapshot.
// Run: CoreTests.exe (from the build output). A mismatch writes tests/snapshots/<name>.received.svg.

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/activity.h"
#include "core/json.h"
#include "core/module_list.h"
#include "core/settings_model.h"
#include "core/svg_recorder.h"
#include "platform/windows/command_line.h"
#include "styles/registry.h"
#include "styles/rotation.h"
#include "styles/scene/scene_player.h"
#include "styles/scene/scene.h"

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
    const auto quiet = parse_command_line(L"/w /rules \"C:\\t\\my rules.json\" /mode Black /log x.log");
    check(quiet.mode == SaverMode::Windowed && quiet.rules_path == L"C:\\t\\my rules.json" && quiet.forced_mode == L"black" &&
              quiet.log_path == L"x.log",
          "/rules and /mode");
    const auto held = parse_command_line(L"/s /mode black /for 30");
    check(held.forced_mode == L"black" && held.forced_minutes == 30, "/mode black /for 30");
    check(parse_command_line(L"/list-modules").mode == SaverMode::ListModules, "/list-modules");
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
    check(fv::json::dump_line(v) == "{\"a\":[1,2.5,-300,true,false,null],\"b\":{\"c\":\"x\xc3\xa9\xf0\x9f\x98\x80\\n\"}}",
          "json: one line, no spaces");
    check(fv::json::dump_line(Value::of(std::nan(""))) == "null" && fv::json::dump_line(Value::of(HUGE_VAL)) == "null",
          "json: no infinity or NaN");

    std::size_t count = 0;
    const fv_style_api* const* modules = fv::styles::all(count);
    const Value list = fv::module_list(modules, count, "vacuums");
    const Value* first = list.find("modules") ? &list.find("modules")->items.front() : nullptr;
    const Value* option = first && first->find("options") ? &first->find("options")->items.front() : nullptr;
    Value reread;
    check(list.find("modules")->items.size() == count && first->find("id")->text == "vacuums" && option &&
              option->find("kind") && option->find("default") && fv::json::parse(fv::json::dump(list), reread),
          "module list: every module, with its options and defaults");
    check(fv::base64("") == "" && fv::base64("f") == "Zg==" && fv::base64("fo") == "Zm8=" && fv::base64("foo") == "Zm9v" &&
              fv::base64("foob") == "Zm9vYg==" && fv::base64(std::string("\xff\x00\x10", 3)) == "/wAQ",
          "base64");
    std::string deep(200, '[');
    check(!fv::json::parse(deep + std::string(200, ']'), v), "json: refuses nesting deeper than 64");
}

// A pretend machine for the activity rules: files in memory, tasks by name, and a fixed clock.
struct FakeProbe : fv::activity::Probe {
    using Answer = fv::activity::Answer;
    std::vector<std::pair<std::string, std::string>> files;
    std::vector<std::string> unreadable;
    std::vector<std::pair<std::string, std::string>> running; // folder, name
    bool scheduler_broken = false;
    int64_t local = fv::activity::civil_seconds(2026, 12, 12, 21, 0, 0);
    int64_t utc = fv::activity::civil_seconds(2026, 12, 13, 5, 0, 0);

    Answer file_exists(const std::string& path) override {
        for (const auto& u : unreadable)
            if (u == path) return Answer::yes;
        for (const auto& [name, text] : files)
            if (name == path) return Answer::yes;
        return Answer::no;
    }
    Answer read_text(const std::string& path, std::string& text) override {
        for (const auto& u : unreadable)
            if (u == path) return Answer::unknown;
        for (const auto& [name, contents] : files)
            if (name == path) {
                text = contents;
                return Answer::yes;
            }
        return Answer::no;
    }
    Answer task_running(const std::string& folder, const std::string& contains) override {
        if (scheduler_broken) return Answer::unknown;
        for (const auto& [f, name] : running)
            if (f == folder && name.find(contains) != std::string::npos) return Answer::yes;
        return Answer::no;
    }
    int64_t now_local() override { return local; }
    int64_t now_utc() override { return utc; }
};

void activity_tests() {
    using namespace fv::activity;
    using fv::json::Value;
    const char* sample = R"({
  "comment": "keep me",
  "quietMode": "black",
  "holdMinutes": 10,
  "onError": "animate",
  "rules": [
    { "name": "benchmark running", "type": "jsonEquals", "path": "C:\\s\\status.json", "field": "phase", "value": "benchmark" },
    { "name": "benchmark task", "type": "taskRunning", "folder": "\\Example\\", "nameContains": "benchmark", "note": "x" },
    { "name": "schedule held", "type": "futureTimestamp", "path": "C:\\s\\hold-until" },
    { "name": "build running", "type": "fileExists", "path": "C:\\s\\busy.flag" }
  ]
})";
    Value doc;
    check(fv::json::parse(sample, doc), "activity: the sample reads");
    const Rules rules = read_rules(doc);
    check(rules.rules.size() == 4 && rules.problems.empty() && rules.quiet == Mode::black && rules.hold_minutes == 10 &&
              rules.rules[1].type == RuleType::task_running && rules.rules[1].folder == "\\Example\\",
          "activity: every rule of the sample is understood");

    Value written = doc;
    write_rules(written, rules);
    Rules again = read_rules(written);
    check(written.find("comment") && written.find("onError") && written.find("rules")->items[1].find("note") &&
              again.rules.size() == 4 && again.rules[0].value.text == "benchmark",
          "activity: writing the rules back keeps the keys it does not know");

    Value bad;
    fv::json::parse(R"({"quietMode": "full", "holdMinutes": -1, "rules": [ {"type": "fileExists"},
        {"name": "x", "type": "guess", "path": "p"}, {"name": "y", "type": "jsonEquals", "path": "p", "field": "f"},
        {"name": "z", "type": "taskRunning", "folder": "\\A\\", "nameContains": "job"}, 7 ]})", bad);
    const Rules partial = read_rules(bad);
    check(partial.rules.size() == 1 && partial.rules[0].name == "z" && partial.problems.size() == 6 &&
              partial.quiet == Mode::black && partial.hold_minutes == 10,
          "activity: incomplete rules are skipped and named, bad settings fall back");
    check(read_rules(Value::of(3.0)).problems.size() == 1 && read_rules(Value::object()).rules.empty(),
          "activity: a file that is not an object, or has no rules, gives no rules");

    check(civil_seconds(1970, 1, 1, 0, 0, 0) == 0 && civil_seconds(2000, 3, 1, 0, 0, 0) == 951868800,
          "activity: calendar seconds");
    int64_t t = 0;
    bool utc = true;
    check(parse_iso_time("2026-12-13T07:00:00", t, utc) && !utc && t == civil_seconds(2026, 12, 13, 7, 0, 0),
          "activity: a local ISO time");
    check(parse_iso_time("\xEF\xBB\xBF" "2026-12-13T07:00:00.125\r\n", t, utc) && t == civil_seconds(2026, 12, 13, 7, 0, 0),
          "activity: a byte-order mark, fractions and a line break are fine");
    check(parse_iso_time("2026-12-13", t, utc) && t == civil_seconds(2026, 12, 13, 0, 0, 0), "activity: a date alone");
    check(parse_iso_time("2026-12-13T07:00Z", t, utc) && utc && t == civil_seconds(2026, 12, 13, 7, 0, 0),
          "activity: a UTC time");
    check(parse_iso_time("2026-12-13T07:00:00+01:00", t, utc) && utc && t == civil_seconds(2026, 12, 13, 6, 0, 0) &&
              parse_iso_time("2026-12-13T07:00:00-0130", t, utc) && t == civil_seconds(2026, 12, 13, 8, 30, 0),
          "activity: a time with an offset");
    bool refused = true;
    for (const char* text : {"", "tomorrow", "2026-02-30", "2026-12-13T25:00", "2026-12-13T07", "2026-12-13x",
                             "2026-12-13T07:00+5", "12/13/2026"})
        refused = refused && !parse_iso_time(text, t, utc);
    check(refused, "activity: things that are not ISO times are refused");

    FakeProbe probe;
    probe.files = {{"C:\\s\\status.json", R"({"phase": "day"})"}};
    Check c = check(rules, probe);
    check(c.matched < 0 && c.results.size() == 4 && c.results[0].answer == Answer::no, "activity: nothing running");

    probe.files = {{"C:\\s\\status.json", "\xEF\xBB\xBF{\"phase\": \"benchmark\"}"}};
    check(check(rules, probe).matched == 0, "activity: a JSON field match");
    probe.files = {{"C:\\s\\hold-until", "2026-12-13T07:00:00"}};
    check(check(rules, probe).matched == 2, "activity: a time still ahead matches");
    probe.files = {{"C:\\s\\hold-until", "2026-12-12T07:00:00"}};
    check(check(rules, probe).matched < 0, "activity: a time that has passed does not");
    probe.files = {{"C:\\s\\hold-until", "2026-12-13T04:00:00Z"}};
    check(check(rules, probe).matched < 0, "activity: a UTC time is compared with UTC");
    probe.files = {{"C:\\s\\busy.flag", ""}};
    check(check(rules, probe).matched == 3, "activity: a file that exists");
    probe.files.clear();
    probe.running = {{"\\Example\\", "nightly benchmark v3"}};
    check(check(rules, probe).matched == 1, "activity: a running task");

    probe.running.clear();
    probe.scheduler_broken = true;
    probe.files = {{"C:\\s\\status.json", "{not json"}, {"C:\\s\\hold-until", "soon"}};
    c = check(rules, probe);
    check(c.matched < 0 && c.results[0].answer == Answer::unknown && c.results[1].answer == Answer::unknown &&
              c.results[2].answer == Answer::unknown && !c.results[0].note.empty(),
          "activity: rules that can't be checked are unknown, not matches");
    probe.files.push_back({"C:\\s\\busy.flag", ""});
    check(check(rules, probe).matched == 3, "activity: a match wins over rules that can't be checked");

    Monitor monitor;
    Check none, first;
    first.matched = 0;
    check(monitor.update(rules, none, 0) == Mode::full && monitor.reason().empty(), "activity: full when nothing matches");
    check(monitor.update(rules, first, 10) == Mode::black && monitor.reason() == "benchmark running",
          "activity: quiet while a rule matches");
    check(monitor.update(rules, none, 20) == Mode::black && monitor.reason() == "benchmark running (held)" &&
              monitor.update(rules, none, 609) == Mode::black,
          "activity: still quiet during the hold");
    check(monitor.update(rules, none, 610) == Mode::full && monitor.reason().empty(), "activity: full after the hold");
    Rules low = rules;
    low.quiet = Mode::low;
    low.hold_minutes = 0;
    check(monitor.update(low, first, 700) == Mode::low && monitor.update(low, none, 701) == Mode::full,
          "activity: low mode, and no hold");
    Mode m = Mode::full;
    check(parse_mode("black", m) && m == Mode::black && !parse_mode("dark", m) && std::string(mode_name(Mode::low)) == "low",
          "activity: mode names");
}

void saved_settings_tests() {
    using fv::json::Value;
    const fv_style_info& vac = *fv::styles::find("vacuums")->describe();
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
    check(options.size() == 3 && options[0].second == "1" && options[1].second == "jets" && options[2].second == "11",
          "settings: good values are kept, bad ones fall back to defaults");
    fv::settings::set_option(doc, "vacuums", vac.options[0], "0.3");
    fv::settings::set_option(doc, "vacuums", vac.options[2], "7.4");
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
    const fv_style_api* api = fv::styles::find("vacuums");
    const fv_style_info* info = api->describe();
    std::vector<fv_instance> storage(info->max_instances);
    void* s = api->create(7);
    api->resize(s, 1600, 900);
    check(api->apply(s, "style", "jets") == 1 && api->apply(s, "count", "24") == 1 && api->apply(s, "speed", "3") == 1,
          "style, count and speed are accepted");
    check(frames_are_sound(api, s, storage, 120), "24 jets at full speed fit and stay finite");
    check(api->apply(s, "style", "rockets") == 0 && api->apply(s, "count", "0") == 0 && api->apply(s, "count", "25") == 0 &&
              api->apply(s, "count", "3x") == 0 && api->apply(s, "speed", "9") == 0 && api->apply(s, "density", "1") == 0 && api->apply(s, "colour", "red") == 0,
          "bad settings are refused");
    api->set_quality(s, FV_QUALITY_LOW);
    check(frames_are_sound(api, s, storage, 60), "low quality frames are sound");
    fv_frame frame{storage.data(), 0, info->max_instances, 1600, 900};
    api->update(s, 1.0f / 30);
    api->emit(s, &frame);
    int bodies = 0;
    for (uint32_t i = 0; i < frame.count; ++i)
        bodies += std::string(info->sprites[frame.items[i].sprite].resource).rfind("scene:vacuums:body", 0) == 0;
    check(bodies == 3, "low quality shows 3 vacuums");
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
    api->resize(a, 1600, 900);
    bool fits = true, finite = true, known = true;
    for (int i = 0; i < 300; ++i) { // ten seconds at 30 frames a second
        api->update(a, 1.0f / 30);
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
    api->destroy(a); // one after the other: screens that play together share what visits
    void* b = api->create(42);
    api->resize(b, 1600, 900);
    for (int i = 0; i < 300; ++i) api->update(b, 1.0f / 30);
    frame.count = 0;
    api->emit(b, &frame);
    check(fv::record_svg(frame, *info) == recorded, say("the same seed gives the same frame").c_str());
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

void starfield_tests(const fv_style_api* api) {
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

void warp_tests(const fv_style_api* api) {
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

std::string read_text(const std::wstring& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

// The first error for a scene made from a good one with one change, or "" if it parses.
std::string scene_error(const std::string& from, const std::string& to) {
    std::string text = R"({"format": 1, "id": "test-scene", "name": "Test", "description": "A test.",
        "sky": ["#000", "#123456"], "pictures": [{"id": "dot", "file": "dot.svg"}],
        "options": [{"key": "turn", "label": "Turn", "min": 0, "max": 90, "step": 1, "default": 10}],
        "groups": [{"picture": "dot", "count": 10, "size": [0.01, 0.02], "motion": {"type": "radiate", "speed": 0.2, "swirl": "$turn"}}]})";
    if (!from.empty()) {
        const size_t at = text.find(from);
        if (at == std::string::npos) return "(test error: '" + from + "' is not in the scene)";
        text.replace(at, from.size(), to);
    }
    fv::scene::Scene s;
    std::vector<std::string> errors;
    return fv::scene::parse(text, s, errors) ? std::string() : errors.front();
}

// The same for a format 2 scene that uses every key new in it.
std::string scene2_error(const std::string& from, const std::string& to) {
    std::string text = R"({"format": 2, "id": "test-scene", "name": "Test", "description": "A test.",
        "pictures": [{"id": "dot", "file": "dot.svg"}, {"id": "line", "file": "line.svg"}],
        "speed": {"min": 0.5, "max": 2}, "density": {"max": 3, "default": 2},
        "groups": [{"parts": [{"picture": "line", "scale": 0.5, "streak": [0.01, 0.2]},
                              {"picture": "dot", "at": [1, -1], "angle": 45, "opacity": 0.5}],
                    "count": 100, "count_by": "area", "max_count": 500, "size": 0.01, "size_by": "short_side",
                    "motion": {"type": "radiate", "speed": 0.2, "until": "edge", "tints": ["#fff", "#f00"]}}]})";
    if (!from.empty()) {
        const size_t at = text.find(from);
        if (at == std::string::npos) return "(test error: '" + from + "' is not in the scene)";
        text.replace(at, from.size(), to);
    }
    fv::scene::Scene s;
    std::vector<std::string> errors;
    return fv::scene::parse(text, s, errors) ? std::string() : errors.front();
}

void scene_format_2_tests() {
    auto starts = [](const std::string& text, const char* with) { return text.rfind(with, 0) == 0; };
    check(scene2_error("", "").empty(), "format 2: a good scene parses");

    // Each key is refused in a format 1 scene.
    const std::string size = "\"size\": [0.01, 0.02]", radiate = "\"type\": \"radiate\"", name = "\"name\": \"Test\"";
    const std::string picture = "\"picture\": \"dot\"";
    check(scene_error(picture, "\"parts\": [{\"picture\": \"dot\"}]") == "groups[0].parts: needs \"format\": 2" &&
              scene_error(size, size + ", \"size_by\": \"height\"") == "groups[0].size_by: needs \"format\": 2" &&
              scene_error(size, size + ", \"count_by\": \"area\", \"max_count\": 50") == "groups[0].count_by: needs \"format\": 2" &&
              scene_error(radiate, radiate + ", \"until\": \"edge\"") == "groups[0].motion.until: needs \"format\": 2" &&
              scene_error(radiate, radiate + ", \"tints\": [\"#fff\", \"#000\"]") == "groups[0].motion.tints: needs \"format\": 2" &&
              scene_error(name, name + ", \"speed\": {\"max\": 2}") == "speed: needs \"format\": 2" &&
              scene_error(name, name + ", \"density\": {\"max\": 2}") == "density: needs \"format\": 2",
          "format 2: its keys are refused in format 1");

    check(scene2_error("\"max\": 3", "\"max\": 5") == "density.max: must be from 0.05 to 4 (it is 5)" &&
              scene2_error("\"default\": 2", "\"default\": 4") == "density.default: must be from min to max" &&
              scene2_error("\"min\": 0.5", "\"min\": 3") == "speed: min must be less than max" &&
              starts(scene2_error("\"min\": 0.5", "\"mim\": 0.5"), "speed.mim: not a key here"),
          "format 2: speed and density ranges");
    check(scene2_error("\"scale\": 0.5", "\"scale\": 11") == "groups[0].parts[0].scale: must be from 0.01 to 10 (it is 11)" &&
              scene2_error("[1, -1]", "[1, -11]") == "groups[0].parts[1].at: [x, y], each from -10 to 10" &&
              scene2_error("\"angle\": 45", "\"angle\": 400") == "groups[0].parts[1].angle: must be from -360 to 360 (it is 400)" &&
              scene2_error("\"opacity\": 0.5", "\"opacity\": 2") == "groups[0].parts[1].opacity: must be from 0 to 1 (it is 2)" &&
              scene2_error("\"picture\": \"dot\"", "\"picture\": \"dog\"") == "groups[0].parts[1].picture: there is no picture 'dog'" &&
              starts(scene2_error("\"scale\"", "\"scael\""), "groups[0].parts[0].scael: not a key here") &&
              scene2_error("\"count\"", "\"picture\": \"dot\", \"count\"") == "groups[0]: give picture or parts, not both",
          "format 2: parts");
    check(starts(scene2_error("[0.01, 0.2]", "[0.01, 3]"), "groups[0].parts[0].streak: [length") &&
              starts(scene2_error("[0.01, 0.2]", "[0.01, 0.2], \"angle\": 5"), "groups[0].parts[0].angle: not with streak") &&
              scene2_error("{\"type\": \"radiate\", \"speed\": 0.2, \"until\": \"edge\", \"tints\": [\"#fff\", \"#f00\"]}", "{\"type\": \"still\"}") ==
                  "groups[0].parts[0].streak: only with the radiate motion",
          "format 2: streaks");
    check(scene2_error("\"area\"", "\"aera\"") == "groups[0].count_by: one of screen, area" &&
              scene2_error("\"max_count\": 500", "\"max_count\": 50") == "groups[0].max_count: must be at least the count" &&
              scene2_error("\"max_count\": 500, ", "") == "groups[0].max_count: missing" &&
              scene2_error("\"count_by\": \"area\", ", "") == "groups[0].max_count: only with \"count_by\": \"area\"" &&
              scene2_error("\"short_side\"", "\"width\"") == "groups[0].size_by: one of height, short_side",
          "format 2: counts and sizes by the screen");
    check(starts(scene2_error("[\"#fff\", \"#f00\"]", "[\"#fff\"]"), "groups[0].motion.tints: a list of 2 to 4") &&
              scene2_error("\"until\": \"edge\"", "\"until\": \"side\"") == "groups[0].motion.until: one of corner, edge",
          "format 2: the way out");
    check(starts(scene2_error("\"max_count\": 500", "\"max_count\": 2001"), "groups: at most 4000 pictures drawn in all (there can be 4002") &&
              starts(scene2_error("\"count\": 100, \"count_by\": \"area\", \"max_count\": 500", "\"count\": 700"),
                     "groups: at most 4000 pictures drawn in all (there can be 4200"),
          "format 2: the parts count towards the limit");
}

// Where parts are drawn: beside the thing in its sizes, and streaks along the way it moves, swirl and all.
void parts_tests() {
    fv::scene::Scene s;
    std::vector<std::string> errors;
    bool ok = fv::scene::parse(R"({"format": 2, "id": "parts-test", "name": "Test", "description": "A test.",
        "pictures": [{"id": "dot", "file": "dot.svg"}],
        "groups": [{"parts": [{"picture": "dot"}, {"picture": "dot", "at": [2, 0], "scale": 0.5, "angle": 90}], "count": 1, "size": 0.1,
                    "motion": {"type": "still"}},
                   {"parts": [{"picture": "dot", "streak": [0.1, 0.1]}], "count": 1, "size": 0.01,
                    "motion": {"type": "radiate", "speed": 0.1, "swirl": 90}}]})", s, errors) &&
              fv::scene::set_picture(s.pictures[0], R"(<svg viewBox="-8 -8 16 16"/>)", errors);
    const fv_style_api* api = ok ? fv::scene::add(std::move(s)) : nullptr;
    check(api != nullptr, "format 2: a scene with parts loads");
    if (!api) return;
    void* p = api->create(4);
    api->resize(p, 1600, 900);
    fv_instance items[16];
    fv_frame one{items, 0, 16, 1600, 900};
    api->emit(p, &one);
    auto same = [](float a, float b) { return std::fabs(a - b) < 0.02f; };
    const fv_instance a = items[0], b = items[1], c = items[2];
    check(same(b.m.e - a.m.e, 180) && same(b.m.f, a.m.f) && same(a.m.a * 16, 90) && same(b.m.b * 16, 45) && same(b.m.a, 0),
          "format 2: a part keeps its place, size and angle beside the thing");
    api->update(p, 0.001f);
    one.count = 0;
    api->emit(p, &one);
    const float dx = items[2].m.e - c.m.e, dy = items[2].m.f - c.m.f, gone = std::hypot(dx, dy), length = std::hypot(c.m.a, c.m.b);
    check(same(length * 16, 90) && gone > 0 && (dx * c.m.a + dy * c.m.b) / (gone * length) > 0.999f,
          "format 2: a streak has its length and points the way the thing moves");
    api->destroy(p);
    fv::scene::clear();
}

const fv_style_api* load_bundled(const std::wstring& folder) {
    fv::scene::Scene s;
    std::vector<std::string> errors;
    bool ok = fv::scene::parse(read_text(folder + L"\\scene.json"), s, errors, true);
    for (auto& p : s.pictures) ok = ok && fv::scene::set_picture(p, read_text(folder + L"\\" + std::wstring(p.file.begin(), p.file.end())), errors);
    for (const std::string& e : errors) std::printf("      %s\n", e.c_str());
    return ok ? fv::scene::add(std::move(s)) : nullptr;
}

// The star fields, from the repository. Their ids are reserved for them, and saved settings rely on their options.
// The first error for a scene that uses what the vacuums need, with one change, or "" if it parses.
std::string fleet_error(const std::string& from, const std::string& to) {
    std::string text = R"({"format": 2, "id": "test-scene", "name": "Test", "description": "A test.",
        "pictures": [{"id": "dot", "file": "dot.svg"}, {"id": "line", "file": "line.svg"}],
        "speed": {"max": 3, "affects": "motion"}, "density": false,
        "options": [{"key": "kind", "label": "Kind", "choices": [{"value": "one", "label": "One"}, {"value": "both", "label": "Both"}], "default": "both"},
                    {"key": "many", "label": "Many", "min": 1, "max": 20, "step": 1, "default": 5}],
        "groups": [{"count": "$many", "low": 3, "size": 0.2, "units": 100, "depth": [0.5, 1], "spread": "even", "light": [0.5, 1],
                    "motion": {"type": "cross", "speed": 0.2, "angle": 30},
                    "animations": [{"type": "bob", "rate": 1, "height": 0.01}],
                    "lineup_by": "$kind", "lineup": {"one": ["a"], "both": ["a", "b"]},
                    "variants": [
                        {"id": "a", "parts": [
                            {"picture": "dot", "at": [900, 0], "scale": [2, 1], "tint": "#808080", "plane": "floor", "low": false,
                             "animations": [{"type": "flicker", "rate": 5, "depth": 0.3, "phase": 0.5}]},
                            {"picture": "dot", "hinge": {"side": "near", "lift": 20, "beat": 40, "rate": 2}}]},
                        {"id": "b", "speed": 0.4, "parts": [
                            {"picture": "line", "cord": {"to": [-90, 0], "sag": 5, "wave": [1, 2], "waves": 1, "rate": 1, "end": "dot"}},
                            {"picture": "dot", "trail": {"count": 4, "rate": 1, "from": [0, 0], "to": [-50, 0]}}]}]}]})";
    if (!from.empty()) {
        const size_t at = text.find(from);
        if (at == std::string::npos) return "(test error: '" + from + "' is not in the scene)";
        text.replace(at, from.size(), to);
    }
    fv::scene::Scene s;
    std::vector<std::string> errors;
    return fv::scene::parse(text, s, errors) ? std::string() : errors.front();
}

void fleet_format_tests() {
    auto gives = [](const std::string& from, const std::string& to, const std::string& error) {
        const std::string got = fleet_error(from, to);
        const bool ok = error.empty() ? got.empty() : got.rfind(error, 0) == 0;
        if (!ok) std::printf("      %s -> %s\n      gave: %s\n", from.c_str(), to.c_str(), got.c_str());
        return ok;
    };
    const std::string g = "groups[0]", a0 = g + ".variants[0].parts[0]", a1 = g + ".variants[0].parts[1]", b0 = g + ".variants[1].parts[0]",
                      b1 = g + ".variants[1].parts[1]";
    check(gives("", "", ""), "fleet format: a good scene parses");
    check(gives("\"motion\"}", "\"most\"}", "speed.affects: one of all, motion") && gives("\"density\": false", "\"density\": true", "density: must be an object") &&
              gives("\"count\": \"$many\"", "\"count\": \"$density\"", g + ".count: there is no option 'density'"),
          "fleet format: speed.affects, and no density");
    check(gives("\"default\": \"both\"", "\"default\": \"all\"", "options[0].default: must be one of") &&
              gives("\"value\": \"both\"", "\"value\": \"one\"", "options[0].choices[1].value: 'one' is taken") &&
              gives(", {\"value\": \"both\", \"label\": \"Both\"}", "", "options[0].choices: a list of 2 to 8") &&
              gives("\"label\": \"Both\"", "\"label\": \"A|B\"", "options[0].choices[1].label: must not have a |") &&
              gives("\"choices\"", "\"min\": 1, \"choices\"", "options[0].min: not a key here") &&
              gives("\"size\": 0.2", "\"size\": \"$kind\"", g + ".size: option 'kind' is a drop-down"),
          "fleet format: drop-down options");
    check(gives("\"step\": 1", "\"step\": 0.5", g + ".count: option 'many' must have whole numbers") &&
              gives("\"low\": 3", "\"low\": 2.5", g + ".low: must be a whole number") && gives("\"units\": 100", "\"units\": 0", g + ".units: must be from 1 to 4096") &&
              gives("\"even\"", "\"odd\"", g + ".spread: one of random, even") &&
              gives("\"light\": [0.5, 1]", "\"light\": [0.5, 2]", g + ".light: two numbers"),
          "fleet format: count, low, units, spread and light");
    check(gives("\"$kind\"", "\"$many\"", g + ".lineup_by: \"$key\" of a drop-down") && gives("\"both\": [\"a\", \"b\"]", "\"both\": [\"c\"]", g + ".lineup.both: there is no variant 'c'") &&
              gives(", \"both\": [\"a\", \"b\"]", "", g + ".lineup.both: a list of 1 to 8") && gives("{\"one\": [\"a\"]", "{\"two\": [\"a\"], \"one\": [\"a\"]", g + ".lineup.two: not one of") &&
              gives("\"id\": \"b\"", "\"id\": \"a\"", g + ".variants[1].id: 'a' is taken") && gives("\"speed\": 0.4", "\"speed\": 4", g + ".variants[1].speed: must be from 0 to 2") &&
              gives("\"units\": 100", "\"units\": 100, \"picture\": \"dot\"", g + ": give picture, parts or variants"),
          "fleet format: variants and the lineup");
    check(gives("[900, 0]", "[1001, 0]", a0 + ".at: [x, y], each from -1000 to 1000") && gives("[2, 1]", "[2, 11]", a0 + ".scale: two numbers") &&
              gives("\"floor\"", "\"wall\"", a0 + ".plane: one of screen, floor") && gives("\"low\": false", "\"low\": 0", a0 + ".low: true or false") &&
              gives("\"plane\"", "\"hinge\": {\"side\": \"far\", \"lift\": 0}, \"plane\"", a0 + ": at most one of streak") &&
              gives("\"phase\": 0.5", "\"phase\": 2", a0 + ".animations[0].phase: must be from 0 to 1") &&
              gives("\"flicker\"", "\"bob\"", a0 + ".animations[0].type: bob is for groups") && gives("\"bob\"", "\"flicker\"", g + ".animations[0].type: flicker is for parts"),
          "fleet format: parts");
    check(gives("\"near\"", "\"left\"", a1 + ".hinge.side: one of near, far") && gives("\"beat\": 40", "\"beat\": 91", a1 + ".hinge.beat: must be from 0 to 90") &&
              gives("\"to\": [-90, 0], ", "", b0 + ".cord.to: missing") && gives("\"end\": \"dot\"", "\"end\": \"dog\"", b0 + ".cord.end: there is no picture 'dog'") &&
              gives("\"waves\": 1", "\"waves\": 4", b0 + ".cord.waves: must be from 0 to 3") && gives("\"count\": 4", "\"count\": 17", b1 + ".trail.count: must be from 1 to 16") &&
              gives("\"from\": [0, 0], ", "", b1 + ".trail.from: missing"),
          "fleet format: hinge, cord and trail");
    // The bigger variant draws 6 cord pieces, the end and 4 puffs.
    check(gives("\"max\": 20", "\"max\": 363", "") && gives("\"max\": 20", "\"max\": 364", "groups: at most 4000 pictures drawn in all (there can be 4004"),
          "fleet format: a cord counts as 6 pictures, its end as one, a trail as its puffs");
    const std::string radiate = "\"type\": \"radiate\"", count = "\"count\": 10";
    check(scene_error(count, count + ", \"units\": 10") == g + ".units: needs \"format\": 2" && scene_error(count, count + ", \"low\": 1") == g + ".low: needs \"format\": 2" &&
              scene_error(radiate, "\"type\": \"cross\"") == g + ".motion.type: cross needs \"format\": 2" &&
              scene_error("\"min\": 0, \"max\": 90, \"step\": 1, \"default\": 10", "\"choices\": [], \"default\": \"a\"").rfind("options[0].choices: needs \"format\": 2", 0) == 0,
          "fleet format: refused in format 1");
}

// The vacuums: what is drawn, how the parts move on their body, and the fleet.
void vacuums_tests(const fv_style_api* api) {
    const fv_style_info& info = *api->describe();
    std::vector<fv_instance> storage(info.max_instances);
    fv_frame frame{storage.data(), 0, info.max_instances, 1600, 900};
    auto art = [&](uint32_t i) { return std::string(info.sprites[storage[i].sprite].resource).substr(std::strlen("scene:vacuums:")); };
    auto start = [&](const char* style, const char* count, int quality) {
        void* s = api->create(5);
        api->resize(s, 1600, 900);
        api->apply(s, "style", style);
        api->apply(s, "count", count);
        api->set_quality(s, quality);
        return s;
    };
    auto emit = [&](void* s) {
        frame.count = 0;
        api->emit(s, &frame);
    };

    // What one vacuum is made of, back to front, after the stars.
    const std::string cord = "cord cord cord cord cord cord plug ", puffs = "puff puff puff puff puff puff puff puff ", rush = "rush rush rush rush ";
    const struct { const char* style; int quality; uint32_t stars; std::string parts; } made[] = {
        {"wings", FV_QUALITY_FULL, 150, cord + "wing body-wings beam wing "},
        {"wings", FV_QUALITY_LOW, 0, cord + "wing body-wings beam wing "},
        {"jets", FV_QUALITY_FULL, 150, puffs + rush + cord + "flame body-jets beam flame "},
        {"jets", FV_QUALITY_LOW, 0, rush + cord + "flame body-jets beam flame "},
    };
    bool whole = true;
    for (const auto& m : made) {
        void* s = start(m.style, "1", m.quality);
        emit(s);
        std::string parts;
        for (uint32_t i = m.stars; i < frame.count; ++i) parts += art(i) + " ";
        whole = whole && parts == m.parts && (m.stars == 0 || art(m.stars - 1) == "star");
        api->destroy(s);
    }
    check(whole, "vacuums: every part, in its order; no stars or smoke in low mode");

    // Ten seconds of one with wings, after the 150 stars and the cord's 6 pieces.
    constexpr uint32_t plug = 156, far_wing = 157, body_at = 158, near_wing = 160;
    void* s = start("wings", "1", FV_QUALITY_FULL);
    float low[2] = {99, 99}, high[2] = {-99, -99}, plug_low = 1e9f, plug_high = -1e9f;
    bool together = true, rooted = true;
    for (int step = 0; step < 600; ++step) {
        api->update(s, 1.0f / 60);
        emit(s);
        const fv_affine body = storage[body_at].m;
        float up[2];
        for (int k = 0; k < 2; ++k) { // each wing's lift in degrees, from where its tip points in the isometric view
            const fv_instance& wing = storage[k ? near_wing : far_wing];
            const float size = body.a * (k ? 1.0f : 0.95f), side = k ? 1.0f : -1.0f;
            const float out = side * wing.m.c / size / 0.7071f; // its cosine
            const float rise = (wing.m.d / size + side * out * 0.4083f) / 0.8165f; // its sine
            up[k] = std::atan2(rise, out) * 57.29578f;
            low[k] = std::min(low[k], up[k]);
            high[k] = std::max(high[k], up[k]);
        }
        together = together && std::fabs((up[1] - 18) - (up[0] - 30)) < 0.5f;
        rooted = rooted && std::fabs((storage[near_wing].m.e - body.e) / body.a + 184.38f) < 0.1f &&
                 std::fabs((storage[near_wing].m.f - body.f) / body.a + 208.65f) < 0.1f;
        plug_low = std::min(plug_low, (storage[plug].m.f - body.f) / body.a);
        plug_high = std::max(plug_high, (storage[plug].m.f - body.f) / body.a);
    }
    check(std::fabs(low[1] + 22) < 1 && std::fabs(high[1] - 58) < 1 && std::fabs(low[0] + 10) < 1 && std::fabs(high[0] - 70) < 1 && together && rooted,
          "vacuums: the wings beat together, 40 degrees each way about their own lift, on their hinges");
    check(plug_high - plug_low > 25 && plug_high - plug_low < 35, "vacuums: the plug swings on its cord");
    api->destroy(s);

    // The fleet for every style and count: far to near, every third one a jet in a mix, and always coming back.
    bool fleet = true, flying = true;
    for (const std::string style : {"wings", "jets", "mix"})
        for (const int many : {1, 2, 11, 24})
            for (const int quality : {FV_QUALITY_FULL, FV_QUALITY_LOW}) {
                s = start(style.c_str(), std::to_string(many).c_str(), quality);
                emit(s);
                int bodies = 0;
                float size = 0;
                for (uint32_t i = 0; i < frame.count; ++i) {
                    if (art(i).rfind("body", 0) != 0) continue;
                    const bool jet = style == "jets" || (style == "mix" && bodies % 3 == 2);
                    fleet = fleet && art(i) == (jet ? "body-jets" : "body-wings") && storage[i].m.a > size;
                    size = storage[i].m.a;
                    ++bodies;
                }
                fleet = fleet && bodies == (quality == FV_QUALITY_LOW ? std::min(many, 3) : many);
                int seen = 0;
                for (int step = 0; step < 600; ++step) {
                    api->update(s, 0.1f);
                    emit(s);
                    for (uint32_t i = 0; i < frame.count; ++i) {
                        if (art(i).rfind("body", 0) != 0) continue;
                        const float x = storage[i].m.e, y = storage[i].m.f;
                        flying = flying && x > -900 && x < 2100 && y > -900 && y < 1400;
                        seen += x > 0 && x < 1600 && y > 0 && y < 900;
                    }
                }
                flying = flying && seen > 100;
                api->destroy(s);
            }
    check(fleet, "vacuums: the right fleet for every style and count, far to near");
    check(flying, "vacuums: the fleet keeps coming back");
}

void star_scenes_tests(const std::wstring& root) {
    const fv_style_api* plain = load_bundled(root + L"scenes\\starfield");
    const fv_style_api* warp = load_bundled(root + L"scenes\\starfield-warp");
    check(plain && warp && fv::styles::find("starfield") == plain && fv::styles::find("starfield-warp") == warp &&
              !load_bundled(root + L"scenes\\starfield"),
          "star fields: they join the module list once");
    std::size_t count = 0;
    const fv_style_api* const* list = fv::styles::all(count);
    check(count == 2 && list[0] == plain && list[1] == warp && fv::styles::default_style() == plain,
          "star fields: in the order they were added, and the first is the default without the vacuums");
    if (!plain || !warp) return;
    for (const fv_style_api* api : {plain, warp}) {
        const fv_style_info& info = *api->describe();
        bool same = info.option_count == 2 && std::string(info.options[0].key) == "speed" && std::string(info.options[1].key) == "density";
        for (uint32_t i = 0; same && i < 2; ++i)
            same = info.options[i].min == 0.25f && info.options[i].max == 4 && info.options[i].initial == 1;
        check(same, (std::string(info.id) + ": speed and density go from 0.25 to 4").c_str());
        style_tests(api);
        // Stars by the screen's area: 400 on 1600 x 900, 1200 at most, 20 at least.
        const uint32_t parts = api == warp ? 2 : 1;
        std::vector<fv_instance> storage(info.max_instances);
        void* s = api->create(6);
        auto stars = [&](float width, float height) {
            fv_frame frame{storage.data(), 0, info.max_instances, width, height};
            api->resize(s, width, height);
            api->emit(s, &frame);
            return frame.count / parts;
        };
        check(stars(1600, 900) == 400 && stars(1080, 1920) == 576 && stars(3840, 2160) == 1200 && stars(152, 112) == 20,
              (std::string(info.id) + ": the number of stars suits the screen").c_str());
        api->destroy(s);
    }
    starfield_tests(plain);
    warp_tests(warp);
    fv::scene::clear();
}

// The Aquarium's diver, on two screens at once: format 4's visits and bursts.
void diver_tests(const fv_style_api* api) {
    const fv_style_info& info = *api->describe();
    std::vector<fv_instance> storage(info.max_instances);
    auto named = [&](const fv_instance& i, const char* name) { return std::strcmp(info.sprites[i.sprite].resource, name) == 0; };
    constexpr float dt = 0.1f, height = 900;
    void* screens[2] = {api->create(5), api->create(77)};
    for (void* s : screens) api->resize(s, 1600, height);
    int visits = 0, on[2] = {0, 0}, left_to_right = 0, bubbles_most = 0;
    bool one_at_a_time = true, rests = true, right_speed = true, faces_ahead = true, bobs = false, rises = true, first_soon = false;
    float shortest = 1e9f, longest = 0, alone = 0, last_x = 0, last_y = 0;
    int last_screen = -1;
    for (int step = 0; step < 72000; ++step) { // two hours
        int divers = 0, bubbles = 0, screen = -1;
        float x = 0, y = 0, way = 0;
        for (int k = 0; k < 2; ++k) {
            api->update(screens[k], dt);
            fv_frame f{storage.data(), 0, info.max_instances, 1600, height};
            api->emit(screens[k], &f);
            for (uint32_t i = 0; i < f.count; ++i) {
                if (named(storage[i], "scene:aquarium:bubble")) ++bubbles;
                if (!named(storage[i], "scene:aquarium:diver")) continue;
                ++divers;
                screen = k;
                x = storage[i].m.e, y = storage[i].m.f, way = storage[i].m.a;
            }
        }
        one_at_a_time = one_at_a_time && divers <= 1 && (divers == 1 || bubbles == 0);
        bubbles_most = std::max(bubbles_most, bubbles);
        if (divers == 0) {
            alone += dt;
        } else if (last_screen < 0) {
            if (visits == 0) first_soon = alone <= 61;
            else shortest = std::min(shortest, alone), longest = std::max(longest, alone);
            ++visits;
            ++on[screen];
            left_to_right += way > 0;
            alone = 0;
        } else {
            const float v = std::fabs(x - last_x) / height / dt;
            right_speed = right_speed && v > 0.1f && v < 0.11f;
            faces_ahead = faces_ahead && (x - last_x) * way > 0;
            bobs = bobs || std::fabs(y - last_y) > 0.5f;
        }
        rests = rests && alone < 181;
        last_screen = screen;
        last_x = x, last_y = y;
    }
    for (void* s : screens) api->destroy(s);
    check(one_at_a_time, "diver: one at a time, on all screens together, with the bubbles");
    check(visits > 40 && on[0] > 5 && on[1] > 5, "diver: comes again and again, on either screen");
    check(left_to_right > 5 && visits - left_to_right > 5 && faces_ahead, "diver: from either side, facing ahead");
    check(first_soon && rests && shortest >= 59 && longest <= 181 && longest - shortest > 60, "diver: 1 to 3 minutes between visits, and the first within one");
    check(right_speed, "diver: a little faster than the fastest fish");
    check(bobs, "diver: drifts up and down");

    // The kick: the lower legs turn about their knees, slowly, and one goes up as the other comes down.
    {
        void* k = api->create(5);
        api->resize(k, 1600, height);
        float apart_most = 0, apart_least = 0;
        int crossings = 0;
        float seen_for = 0, last = 0;
        for (int step = 0; step < 20000 && seen_for < 20; ++step) {
            api->update(k, 0.05f);
            fv_frame f{storage.data(), 0, info.max_instances, 1600, height};
            api->emit(k, &f);
            std::vector<float> angles;
            for (uint32_t i = 0; i < f.count; ++i)
                if (named(storage[i], "scene:aquarium:diver-shin"))
                    angles.push_back(std::atan2(storage[i].m.b, std::fabs(storage[i].m.a)) * 57.29578f * (storage[i].m.a < 0 ? -1.0f : 1.0f));
            if (angles.size() != 2) continue;
            const float apart = std::fabs(angles[0]) < 90 ? angles[0] - angles[1] : 0;
            if (seen_for > 0 && (apart > 0) != (last > 0)) ++crossings;
            last = apart;
            seen_for += 0.05f;
            apart_most = std::max(apart_most, apart), apart_least = std::min(apart_least, apart);
        }
        api->destroy(k);
        check(apart_most > 20 && apart_least < -20 && crossings >= 12 && crossings <= 20, "diver: the legs scissor slowly at the knees");
    }

    // Breathing: count the small new bubbles near the mouth, step by step.
    void* s = api->create(5);
    api->resize(s, 1600, height);
    int breaths = 0;
    float quiet = 0, seen = 0;
    for (int step = 0; step < 20000 && seen < 60; ++step) {
        api->update(s, 0.05f);
        fv_frame f{storage.data(), 0, info.max_instances, 1600, height};
        api->emit(s, &f);
        float mouth = -1;
        for (uint32_t i = 0; i < f.count; ++i)
            if (named(storage[i], "scene:aquarium:diver-head")) mouth = storage[i].m.f;
        if (mouth < 0) continue;
        seen += 0.05f;
        bool fresh = false;
        for (uint32_t i = 0; i < f.count; ++i)
            if (named(storage[i], "scene:aquarium:bubble")) {
                fresh = fresh || mouth - storage[i].m.f < 0.05f * height;
                rises = rises && storage[i].m.f < mouth;
            }
        if (fresh && quiet > 1) ++breaths;
        quiet = fresh ? 0 : quiet + 0.05f;
    }
    api->destroy(s);
    check(bubbles_most > 10 && rises, "diver: bubbles go up from the mouth");
    check(seen >= 59 && breaths >= 10 && breaths <= 17, "diver: 10 to 17 breaths a minute, with a pause between them");
}

// Format 3: the ground and its pan, both ways, shuffled lineups; and the Aquarium, which uses them all.
void aquarium_tests(const std::wstring& root) {
    const std::string radiate = "\"type\": \"radiate\"", count = "\"count\": 10";
    check(scene_error(radiate, "\"type\": \"ground\"") == "groups[0].motion.type: ground needs \"format\": 3" &&
              scene_error(count, count + ", \"band\": [0, 1]") == "groups[0].band: needs \"format\": 3" &&
              scene_error("\"file\": \"dot.svg\"", "\"file\": \"dot.svg\", \"soft\": true") == "pictures[0].soft: needs \"format\": 3",
          "format 3: its keys are refused in format 1");
    auto error = [](const std::string& ground, const std::string& group) {
        const std::string text = R"({"format": 3, "id": "test-scene", "name": "T", "description": "T", )" + ground +
                                 R"("pictures": [{"id": "dot", "file": "dot.svg"}], "groups": [{"count": 5, "size": 0.1, )" + group + "}]}";
        fv::scene::Scene s;
        std::vector<std::string> errors;
        return fv::scene::parse(text, s, errors) ? std::string() : errors.front();
    };
    const std::string floor = R"("ground": {"horizon": 0.75, "pan": 0.2, "pan_period": 60}, )", dot = R"("picture": "dot", )",
                      lies = R"("motion": {"type": "ground", "from": 0.8, "to": 1})", kinds = R"("variants": [{"id": "a", "parts": [{"picture": "dot"}]}, {"id": "b", "parts": [{"picture": "dot"}]}], )";
    check(error(floor, dot + lies).empty() && error("", dot + lies) == "groups[0].motion.type: ground needs the scene's \"ground\"" &&
              error(floor, dot + R"("motion": {"type": "ground", "from": 0.7, "to": 1})").rfind("groups[0].motion: from must be below", 0) == 0 &&
              error(floor, dot + R"("depth": 0.5, )" + lies).rfind("groups[0].depth: not with the ground motion", 0) == 0 &&
              error(R"("ground": {"horizon": 0.99}, )", dot + lies) == "ground.horizon: must be from 0 to 0.95 (it is 0.99)",
          "format 3: the ground");
    check(error("", kinds + R"("lineup": "shuffle", "motion": {"type": "cross", "speed": 0.1, "both_ways": true})").empty() &&
              error("", dot + R"("motion": {"type": "cross", "speed": 0.1, "both_ways": 1})") == "groups[0].motion.both_ways: true or false" &&
              error("", dot + R"("band": [0.5, 0.2], "motion": {"type": "still"})") == "groups[0].band: the top comes first",
          "format 3: shuffle, both_ways and band");
    auto error_4 = [](const std::string& group) {
        const std::string text = R"({"format": 4, "id": "test-scene", "name": "T", "description": "T", "pictures": [{"id": "dot", "file": "dot.svg"}], "groups": [{"size": 0.1, )" + group + "}]}";
        fv::scene::Scene s;
        std::vector<std::string> errors;
        return fv::scene::parse(text, s, errors) ? std::string() : errors.front();
    };
    const std::string trail = R"("count": 1, "motion": {"type": "still"}, "parts": [{"picture": "dot", "trail": {"count": 4, "rate": 1, "from": [0, 0], "to": [0, -1], )";
    check(error_4(R"("count": 1, "picture": "dot", "motion": {"type": "cross", "speed": 0.1, "rest": [60, 180]})").empty() &&
              error_4(R"("count": 2, "picture": "dot", "motion": {"type": "cross", "speed": 0.1, "rest": [60, 180]})") == "groups[0].motion.rest: only with \"count\": 1" &&
              error_4(R"("count": 1, "picture": "dot", "motion": {"type": "cross", "speed": 0.1, "rest": [180, 60]})") == "groups[0].motion.rest: the shorter comes first" &&
              error("", dot + R"("motion": {"type": "cross", "speed": 0.1, "rest": [60, 180]})") == "groups[0].motion.rest: needs \"format\": 4",
          "format 4: visits");
    check(error_4(trail + R"("bursts": {"every": 4, "lasts": 2}, "wobble": 0.1, "vary": 0.5}}])").empty() &&
              error_4(trail + R"("bursts": {"every": 2, "lasts": 4}}}])") == "groups[0].parts[0].trail.bursts: lasts must be at most every",
          "format 4: bursts, wobble and vary");
    const std::string swing = R"("count": 1, "motion": {"type": "still"}, "parts": [{"picture": "dot", "animations": [{"type": "swing", "rate": 0.4, "degrees": )";
    check(error_4(swing + "14}]}]").empty() && error_4(swing + "200}]}]") == "groups[0].parts[0].animations[0].degrees: must be from 0 to 180 (it is 200)" &&
              error("", R"("motion": {"type": "still"}, "parts": [{"picture": "dot", "animations": [{"type": "swing", "rate": 1, "degrees": 10}]}])") ==
                  "groups[0].parts[0].animations[0].type: swing needs \"format\": 4",
          "format 4: swing");

    const fv_style_api* api = load_bundled(root + L"scenes\\aquarium");
    check(api != nullptr, "aquarium: it loads");
    if (!api) return;
    style_tests(api);
    const fv_style_info& info = *api->describe();
    check(info.option_count == 2 && std::string(info.options[1].key) == "fish" && info.options[1].min == 5 && info.options[1].max == 50 &&
              info.options[1].initial == 10,
          "aquarium: 5 to 50 fish, 10 by default");
    std::vector<fv_instance> storage(info.max_instances), later(info.max_instances);
    auto art = [&](const fv_instance& i) { return std::string(info.sprites[i.sprite].resource).substr(std::strlen("scene:")); };
    std::vector<std::string> fish; // the body pictures: a fish's id is its body's
    for (const auto& g : fv::scene::scene_of(api)->groups)
        if (g.shuffled)
            for (const auto& v : g.variants) fish.push_back("aquarium:" + v.id);
    auto is_fish = [&](const fv_instance& i) { return i.sprite > 0 && std::find(fish.begin(), fish.end(), art(i)) != fish.end(); };
    check(fish.size() >= 25, "aquarium: at least 25 kinds of fish");

    bool right_count = true, all_differ = true, face_ahead = true, above_sand = true;
    std::vector<std::string> seen;
    for (const int many : {5, 10, 20, 50}) {
        void* s = api->create(11);
        api->resize(s, 1600, 900);
        api->apply(s, "fish", std::to_string(many).c_str());
        for (int step = 0; step < (many == 5 ? 9600 : 1200); ++step) { // 40 minutes, or 5
            fv_frame a{storage.data(), 0, info.max_instances, 1600, 900}, b{later.data(), 0, info.max_instances, 1600, 900};
            api->emit(s, &a);
            api->update(s, 0.25f);
            api->emit(s, &b);
            std::vector<std::string> now;
            for (uint32_t i = 0; i < a.count; ++i) {
                if (!is_fish(storage[i])) continue;
                now.push_back(art(storage[i]));
                const float moved = later[i].m.e - storage[i].m.e;
                const bool same = later[i].sprite == storage[i].sprite && later[i].m.a * storage[i].m.a > 0 && std::fabs(moved) < 100;
                if (same) face_ahead = face_ahead && moved * storage[i].m.a > 0; // if not, another came in
                above_sand = above_sand && storage[i].m.f < 900 * 0.97f;
            }
            right_count = right_count && now.size() == static_cast<size_t>(many);
            std::sort(now.begin(), now.end());
            now.erase(std::unique(now.begin(), now.end()), now.end());
            all_differ = all_differ && now.size() == std::min(static_cast<size_t>(many), fish.size());
            if (many == 5) seen.insert(seen.end(), now.begin(), now.end());
        }
        api->destroy(s);
    }
    std::sort(seen.begin(), seen.end());
    seen.erase(std::unique(seen.begin(), seen.end()), seen.end());
    check(right_count, "aquarium: as many fish as asked for");
    check(all_differ, "aquarium: no two fish alike while there are enough kinds, and every kind among 50");
    check(seen.size() == fish.size(), "aquarium: every kind turns up in time, even with 5 fish");
    check(face_ahead, "aquarium: fish face the way they swim");
    check(above_sand, "aquarium: fish stay off the bottom of the screen");

    diver_tests(api);

    // The pan: everything on the sand slides as one, further the nearer it is, and comes back after a period.
    void* s = api->create(3);
    api->resize(s, 1600, 900);
    auto on_sand = [&](const fv_instance& i) {
        const std::string a = i.sprite ? art(i) : "";
        return a.rfind("aquarium:pebbles", 0) == 0 || a == "aquarium:sand-mound" || a == "aquarium:starfish" || a == "aquarium:sand-dollar" || a == "aquarium:crab";
    };
    fv_frame a{storage.data(), 0, info.max_instances, 1600, 900}, b{later.data(), 0, info.max_instances, 1600, 900};
    api->emit(s, &a);
    for (int i = 0; i < 100; ++i) api->update(s, 0.25f); // a quarter of the period: as far as it goes
    api->emit(s, &b);
    bool as_one = true;
    int things = 0;
    for (uint32_t i = 0; i < a.count; ++i) {
        if (!on_sand(storage[i])) continue;
        ++things;
        const float near_by = (storage[i].m.f / 900 - 0.755f) / (1 - 0.755f);
        as_one = as_one && std::fabs(later[i].m.e - storage[i].m.e - 0.25f * 900 * near_by) < 1 && std::fabs(later[i].m.f - storage[i].m.f) < 0.01f;
    }
    for (int i = 0; i < 300; ++i) api->update(s, 0.25f);
    b.count = 0;
    api->emit(s, &b);
    bool back = true;
    for (uint32_t i = 0; i < a.count; ++i)
        if (on_sand(storage[i])) back = back && std::fabs(later[i].m.e - storage[i].m.e) < 1;
    check(things > 500 && as_one, "aquarium: the sand and what lies on it slide as one, further when nearer");
    check(back, "aquarium: and come back after a period");
    api->destroy(s);
    fv::scene::clear();
}

void scene_tests() {
    check(scene_error("", "").empty(), "scene: a good scene parses");
    check(scene_error("\"count\": 10", "\"count\": 1001") == "groups[0].count: must be from 1 to 1000 (it is 1001)",
          "scene: too many things, with the path");
    check(scene_error("\"radiate\"", "\"spiral\"") == "groups[0].motion.type: one of still, drift, fall, orbit, wander, path, radiate",
          "scene: an unknown motion");
    check(scene_error("\"$turn\"", "\"$spin\"") == "groups[0].motion.swirl: there is no option 'spin'",
          "scene: a missing option");
    check(scene_error("\"max\": 90", "\"max\": 900") ==
              "groups[0].motion.swirl: option 'turn' goes from 0 to 900, but this takes from -360 to 360",
          "scene: an option out of a value's range");
    check(scene_error("\"id\": \"test-scene\"", "\"id\": \"starfield\"") == "id: 'starfield' belongs to a module that comes with the saver",
          "scene: the id of a module that comes with the saver is refused");
    check(scene_error("\"size\"", "\"sise\"").rfind("groups[0].sise: not a key here", 0) == 0, "scene: a misspelt key");
    check(scene_error("\"file\": \"dot.svg\"", "\"file\": \"../dot.svg\"").rfind("pictures[0].file:", 0) == 0,
          "scene: a picture outside the folder is refused");
    check(scene_error("\"format\": 1", "\"format\": 5") == "format: must be 1, 2, 3 or 4", "scene: another format version");
    check(scene_error("\"format\": 1", "\"format\": 2").empty(), "scene: a format 1 scene is a format 2 scene too");
    scene_format_2_tests();

    std::vector<std::string> approved;
    check(fv::scene::parse_approved(R"({"version": 1, "modules": ["one", "two"]})", approved) &&
              approved == std::vector<std::string>{"one", "two"},
          "scene: the approved list is read");
    check(fv::scene::parse_approved(R"({"modules": []})", approved) && approved.empty(), "scene: an empty approved list");
    check(!fv::scene::parse_approved(R"({"modules": ["one", 2]})", approved) && approved.empty() &&
              !fv::scene::parse_approved("{", approved) && !fv::scene::parse_approved("{}", approved),
          "scene: an approved list that is not sound approves nothing");

    fv::scene::Picture picture{"dot", "dot.svg"};
    std::vector<std::string> errors;
    check(fv::scene::set_picture(picture, R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="-8,-8 16 16"></svg>)", errors) &&
              picture.view_box[0] == -8 && picture.view_box[3] == 16,
          "scene: a picture's viewBox is read");
    check(!fv::scene::set_picture(picture, R"(<svg viewBox="0 0 16 16"><script>x()</script></svg>)", errors) &&
              errors.back() == "pictures/dot.svg: '<script' is not allowed in a scene's pictures",
          "scene: a picture with a script is refused");
    check(!fv::scene::set_picture(picture, R"(<svg viewBox="0 0 16 16"><image href="https://example.com/a.png"/></svg>)", errors),
          "scene: a picture that fetches is refused");
    check(!fv::scene::set_picture(picture, R"(<svg width="16"></svg>)", errors) &&
              errors.back() == "pictures/dot.svg: the <svg> element needs a viewBox",
          "scene: a picture needs a viewBox");

    // Star Field II, from the repository: it parses, plays soundly, and its swirl turns the stars clockwise.
    std::wstring root = snapshot_dir();
    root = root.substr(0, root.size() - std::wstring(L"tests\\snapshots\\").size());
    parts_tests();
    fleet_format_tests();
    star_scenes_tests(root);
    aquarium_tests(root);
    const std::wstring folder = root + L"scenes\\star-field-ii\\";
    fv::scene::Scene s;
    errors.clear();
    bool ok = fv::scene::parse(read_text(folder + L"scene.json"), s, errors);
    for (auto& p : s.pictures) ok = ok && fv::scene::set_picture(p, read_text(folder + std::wstring(p.file.begin(), p.file.end())), errors);
    check(ok && s.id == "star-field-ii" && s.options.size() == 3, "scene: Star Field II parses");
    const fv_style_api* api = fv::scene::add(s);
    check(api && fv::styles::find("star-field-ii") == api && !fv::scene::add(s), "scene: it joins the module list once");
    if (!api) return;
    const fv_style_info& info = *api->describe();
    check(info.sprite_count == 2 && std::string(info.sprites[1].resource) == "scene:star-field-ii:star" &&
              info.option_count == 3 && std::string(info.options[2].key) == "swirl",
          "scene: its sprites and options");
    style_tests(api);

    // Swirl: with no outward speed, every star turns clockwise (y points down) at the swirl's rate.
    void* st = api->create(5);
    api->resize(st, 1600, 900);
    api->apply(st, "swirl", "90");
    std::vector<fv_instance> storage(info.max_instances);
    fv_frame a{storage.data(), 0, info.max_instances, 1600, 900};
    api->emit(st, &a);
    std::vector<fv_instance> before(storage.begin(), storage.begin() + a.count);
    api->update(st, 0.1f);
    fv_frame b{storage.data(), 0, info.max_instances, 1600, 900};
    api->emit(st, &b);
    int clockwise = 0, counted = 0;
    for (uint32_t i = 0; i < b.count && i < before.size(); ++i) {
        const float x0 = before[i].m.e - 800, y0 = before[i].m.f - 450, x1 = b.items[i].m.e - 800, y1 = b.items[i].m.f - 450;
        if (x0 * x0 + y0 * y0 < 100 || x1 * x1 + y1 * y1 > 1e6f) continue; // near the centre, or newly born
        ++counted;
        clockwise += x0 * y1 - y0 * x1 > 0; // the cross product is positive for a clockwise turn on screen
    }
    check(counted > 100 && clockwise > counted * 95 / 100, "star-field-ii: the swirl turns the stars clockwise");
    check(api->apply(st, "swirl", "91") == 0 && api->apply(st, "density", "2") == 1 && api->apply(st, "speed", "0.2") == 0,
          "star-field-ii: options keep to their ranges");
    api->destroy(st);

    // Quiet Snow, also from the repository: it parses, plays soundly, and the flakes fall.
    const std::wstring snow_folder = root + L"scenes\\quiet-snow\\";
    fv::scene::Scene snow;
    errors.clear();
    ok = fv::scene::parse(read_text(snow_folder + L"scene.json"), snow, errors);
    for (auto& p : snow.pictures)
        ok = ok && fv::scene::set_picture(p, read_text(snow_folder + std::wstring(p.file.begin(), p.file.end())), errors);
    check(ok && snow.id == "quiet-snow" && snow.options.size() == 3 && snow.sky_top != snow.sky_bottom,
          "scene: Quiet Snow parses, with a two-colour sky");
    const fv_style_api* snow_api = fv::scene::add(snow);
    check(snow_api && fv::styles::find("quiet-snow") == snow_api, "scene: Quiet Snow joins the module list");
    if (snow_api) {
        style_tests(snow_api);
        const fv_style_info& si = *snow_api->describe();
        void* q = snow_api->create(9);
        snow_api->resize(q, 1600, 900);
        std::vector<fv_instance> before_snow(si.max_instances), after_snow(si.max_instances);
        fv_frame f1{before_snow.data(), 0, si.max_instances, 1600, 900}, f2{after_snow.data(), 0, si.max_instances, 1600, 900};
        snow_api->emit(q, &f1);
        snow_api->update(q, 0.5f);
        snow_api->emit(q, &f2);
        int down = 0, flakes = 0;
        for (uint32_t i = 1; i < f1.count && i < f2.count; ++i) { // item 0 is the sky
            const float dy = f2.items[i].m.f - f1.items[i].m.f;
            if (dy < -100) continue; // fell off the bottom and started again at the top
            ++flakes;
            down += dy > 0;
        }
        check(flakes > 200 && down == flakes, "quiet-snow: every flake falls");
        snow_api->destroy(q);
    }
    fv::scene::clear();
    check(!fv::styles::find("star-field-ii"), "scene: clear() forgets the scenes");
}

void rotation_tests() {
    using fv::styles::Rotation;
    std::wstring root = snapshot_dir();
    root = root.substr(0, root.size() - std::wstring(L"tests\\snapshots\\").size());
    const fv_style_api* starfield = load_bundled(root + L"scenes\\starfield");
    const fv_style_api* warp = load_bundled(root + L"scenes\\starfield-warp");
    const fv_style_api* vacuums = load_bundled(root + L"scenes\\vacuums");
    const fv_style_api* snow = load_bundled(root + L"scenes\\quiet-snow");
    check(starfield && warp && vacuums && snow && fv::styles::default_style() == vacuums, "rotation: with four modules");
    std::size_t count = 0, modules = 0;
    const fv_style_api* const* list = fv::styles::choices(count);
    const fv_style_api* const* all = fv::styles::all(modules);
    check(count == modules + 2 && list[count - 2] == fv::styles::cycle() && list[count - 1] == fv::styles::random_order() &&
              fv::styles::find_choice("cycle") == fv::styles::cycle() && fv::styles::find_choice("random") == fv::styles::random_order() &&
              !fv::styles::find("cycle") && fv::styles::find_choice("vacuums") == vacuums,
          "rotation: Cycle and Random come after the modules, and are not modules");
    const fv_style_info& ci = *fv::styles::cycle()->describe();
    check(ci.option_count == 1 && std::string(ci.options[0].key) == "minutes" && ci.options[0].min == 1 &&
              ci.options[0].max == 120 && fv::settings::default_text(ci.options[0]) == "5",
          "rotation: one option, the time span in minutes, 1 to 120, 5 by default");
    check(fv::styles::cycle()->apply(nullptr, "minutes", "30") == 1 && fv::styles::cycle()->apply(nullptr, "minutes", "0") == 0 &&
              fv::styles::random_order()->apply(nullptr, "speed", "1") == 0,
          "rotation: its option keeps to its range");

    // Cycle: the modules in list order, each for the time span, then round again.
    Rotation cycle;
    cycle.start(fv::styles::cycle(), 2, 7);
    bool in_order = cycle.rotating() && cycle.current() == all[0];
    for (std::size_t i = 1; i <= modules; ++i) {
        in_order = in_order && !cycle.update(119) && cycle.current() == all[(i - 1) % modules]; // not yet: 2 minutes each
        in_order = in_order && cycle.update(1) && cycle.current() == all[i % modules];
    }
    check(in_order, "rotation: Cycle plays every module in list order, each for the time span, and starts again");
    cycle.set_minutes("1");
    check(cycle.update(60) && cycle.current() == all[1 % modules], "rotation: a new time span counts from the time played");

    // Random: never the same module twice in a row, and every module in time.
    Rotation random;
    random.start(fv::styles::random_order(), 1, 12345);
    std::vector<int> seen(modules, 0);
    bool never_twice = random.current() != nullptr;
    for (int i = 0; i < 400; ++i) {
        const fv_style_api* was = random.current();
        never_twice = never_twice && random.update(60) && random.current() != was;
        for (std::size_t k = 0; k < modules; ++k) seen[k] += random.current() == all[k];
    }
    bool every = true;
    for (int n : seen) every = every && n > 400 / static_cast<int>(modules) / 3;
    check(never_twice, "rotation: Random never plays the same module twice in a row");
    check(every, "rotation: Random plays every module, about as often");

    // Picking up where an earlier run stopped.
    Rotation resumed;
    resumed.start(fv::styles::cycle(), 2, 7);
    resumed.resume(all[2 % modules]->describe()->id, 100);
    const bool picks_up = resumed.current() == all[2 % modules] && resumed.played() == 100 && !resumed.update(19) &&
                          resumed.update(1) && resumed.current() == all[3 % modules];
    resumed.start(fv::styles::cycle(), 2, 7);
    resumed.resume(all[1]->describe()->id, 500); // its time was up: the next one plays
    const bool time_up = resumed.current() == all[2 % modules] && resumed.played() == 0;
    resumed.start(fv::styles::cycle(), 2, 7);
    resumed.resume("no-such-module", 30);
    const bool gone = resumed.current() == all[0] && resumed.played() == 0;
    check(picks_up && time_up && gone, "rotation: Cycle picks up at the module and time where it stopped");

    Rotation plain;
    plain.start(starfield, 1, 1);
    check(!plain.rotating() && plain.current() == starfield && !plain.update(1e6f),
          "rotation: a plain module plays on and never moves");

    // The saved choice: "cycle" is a known module id, and the module list for the host has both.
    fv::json::Value doc;
    fv::json::parse(R"({"version": 1, "module": "random", "modules": {"random": {"minutes": 12}}})", doc);
    std::vector<std::string> ids;
    for (std::size_t i = 0; i < count; ++i) ids.push_back(list[i]->describe()->id);
    check(fv::settings::module_id(doc, ids, "vacuums") == "random" &&
              fv::settings::options_for(doc, *fv::styles::random_order()->describe())[0].second == "12",
          "rotation: Random and its time span are saved like a module");
    const std::string listed = fv::json::dump(fv::module_list(list, count, "vacuums"));
    check(listed.find("\"id\": \"cycle\"") != std::string::npos && listed.find("\"id\": \"random\"") != std::string::npos,
          "rotation: the host's module list has Cycle and Random");
    fv::scene::clear();
}

} // namespace

int main() {
    command_line_tests();
    std::wstring root = snapshot_dir();
    root = root.substr(0, root.size() - std::wstring(L"tests\\snapshots\\").size());
    const fv_style_api* vacuums = load_bundled(root + L"scenes\\vacuums");
    check(vacuums && fv::styles::find("vacuums") == vacuums && fv::styles::default_style() == vacuums && !fv::styles::find("nope"), "the module list");
    if (vacuums) {
        json_tests();
        saved_settings_tests();
        settings_tests();
        style_tests(vacuums);
        vacuums_tests(vacuums);
        fv::scene::clear();
    }
    activity_tests();
    scene_tests();
    rotation_tests();
    std::printf("%s: %d failure(s)\n", g_failures ? "FAILED" : "ok", g_failures);
    return g_failures ? 1 : 0;
}
