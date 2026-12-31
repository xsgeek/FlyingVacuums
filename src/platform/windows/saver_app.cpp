#include "saver_app.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "activity_watch.h"
#include "core/module_list.h"
#include "core/version.h"
#include "host_link.h"
#include "log.h"
#include "player.h"
#include "renderer.h"
#include "scene_library.h"
#include "settings.h"
#include "core/settings_model.h"
#include "styles/registry.h"
#include "styles/rotation.h"
#include "text.h"

namespace fv::win {
namespace {

constexpr wchar_t window_class[] = L"FlyingVacuumsSaver";
constexpr LONG mouse_slack = 8; // pixels the mouse may drift before the saver ends
constexpr UINT activity_message = WM_APP + 1; // from the ActivityWatch: wParam is the mode the rules ask for
constexpr UINT host_message = WM_APP + 2;     // from the HostLink: lParam is a std::string* holding one line

using activity::Mode;

struct App {
    SaverMode mode = SaverMode::Fullscreen;
    const fv_style_api* api = nullptr;
    Options options; // saved, then from /set; given to every output's style
    Renderer renderer;
    std::vector<std::unique_ptr<Player>> outputs;
    POINT first_mouse{};
    bool quitting = false;
    Mode quiet = Mode::full;  // what is drawn: full everywhere, low on the primary monitor, or black (no device)
    Mode rules = Mode::full;  // what the activity rules ask for
    // A mode held by /mode or by the host (start_saver, black_screen) wins over the rules, until held_until.
    bool held = false;
    Mode held_mode = Mode::full;
    double held_until = 0; // seconds since start; 0 means until the saver ends
    std::string held_why;
    size_t primary = 0;    // the output on the primary monitor
    float scale = 1;       // the atlas scale
    long tallest = 1;      // the tallest place, in pixels
    bool recovering = false;
    LARGE_INTEGER freq{}, start{};
    // The last timing report, for the host.
    double fps = 0, processor_ms = 0, working_set = 0;
    unsigned instances = 0;
    const ActivityWatch* watch = nullptr;
    HostLink* link = nullptr;
    int decision = 0; // /preview-scene: preview_approved or preview_rejected
    // Cycle or Random: which module plays now and when the next one starts. The saved settings give each its options.
    fv::styles::Rotation rotation;
    json::Value saved = json::Value::object();
};

// Where Cycle stopped, so the next run of the saver picks up there: %LOCALAPPDATA%\FlyingVacuums\cycle.json,
// {"module": id, "played": seconds}. Only the real saver (/s) reads and writes it; previews start from the top.
std::wstring cycle_place_path() {
    const std::wstring folder = settings_folder();
    return folder.empty() ? std::wstring() : folder + L"\\cycle.json";
}

bool keeps_cycle_place(const App& app, const fv::styles::Rotation& rotation) {
    return app.mode == SaverMode::Fullscreen && rotation.rotation() == fv::styles::cycle();
}

void resume_cycle(const App& app, fv::styles::Rotation& rotation) {
    json::Value place;
    if (!keeps_cycle_place(app, rotation) || !load_json_file(cycle_place_path(), place) || !place.is_object()) return;
    const json::Value* module = place.find("module");
    const json::Value* played = place.find("played");
    if (!module || module->kind != json::Value::Kind::string) return;
    rotation.resume(module->text.c_str(),
                    played && played->kind == json::Value::Kind::number ? static_cast<float>(played->number) : 0.0f);
    log_line(L"cycle picks up at %hs, %.0f s in", rotation.current()->describe()->id, rotation.played());
}

void save_cycle_place(const App& app) {
    if (!keeps_cycle_place(app, app.rotation) || !app.rotation.current()) return;
    json::Value place = json::Value::object();
    place.at("module") = json::Value::of(std::string(app.rotation.current()->describe()->id));
    place.at("played") = json::Value::of(std::floor(app.rotation.played()));
    save_json_file(cycle_place_path(), place);
}

uint32_t rotation_seed() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return static_cast<uint32_t>(now.QuadPart ^ (now.QuadPart >> 32)) | 1u;
}

App* g_app = nullptr;

double seconds_since_start(const App& app) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (now.QuadPart - app.start.QuadPart) / static_cast<double>(app.freq.QuadPart);
}

Mode wanted(const App& app) { return app.held ? app.held_mode : app.rules; }

double working_set_mb() {
    PROCESS_MEMORY_COUNTERS counters{sizeof counters};
    return GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters) ? counters.WorkingSetSize / 1048576.0 : 0;
}

// Start-up touches many pages once (the graphics driver, the bake, the settings) and never again. Handing them back
// to Windows takes the working set from about 58 MB to under 10 MB; the pages the frame loop uses come back at once.
void trim_working_set() {
    const double before = working_set_mb();
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    log_line(L"trimmed the working set from %.1f MB to %.1f MB", before, working_set_mb());
}

// Whether output i is drawn in the current mode. The others show plain black, painted by GDI.
bool lit(const App& app, size_t i) { return app.quiet == Mode::full || (app.quiet == Mode::low && i == app.primary); }

// After the GPU resets or its driver changes, everything made with the old device is gone: make it all again for
// the same windows. The styles keep their state, so the flight carries on where it was.
bool recover(App& app) {
    for (auto& o : app.outputs) o->detach(app.renderer);
    app.renderer.reset();
    if (!app.renderer.create() || !app.renderer.bake(*app.api->describe(), app.scale)) return false;
    for (size_t i = 0; i < app.outputs.size(); ++i)
        if (lit(app, i) && !app.outputs[i]->reattach(app.renderer)) return false;
    return true;
}

// Full: every monitor at 30 fps. Low: 3 vacuums at 2 fps on the primary monitor. Black: every monitor plain black
// and the graphics device let go, so the saver holds no GPU memory. Returns false if the device could not be made
// again (then recover() tries, as after a device loss).
bool set_mode(App& app, Mode next, const char* why) {
    const Mode before = app.quiet;
    if (next == before) return true;
    log_line(L"mode %hs%hs%hs", activity::mode_name(next), *why ? ": " : "", why);
    std::vector<bool> was(app.outputs.size());
    for (size_t i = 0; i < app.outputs.size(); ++i) was[i] = lit(app, i);
    app.quiet = next;
    for (size_t i = 0; i < app.outputs.size(); ++i)
        if (was[i] && !lit(app, i)) {
            app.outputs[i]->present_black(app.renderer);
            app.outputs[i]->detach(app.renderer);
        }
    for (auto& o : app.outputs) o->set_quality(next == Mode::low ? FV_QUALITY_LOW : FV_QUALITY_FULL);
    if (next == Mode::black) {
        app.renderer.reset();
        return true;
    }
    if (before == Mode::black && (!app.renderer.create() || !app.renderer.bake(*app.api->describe(), app.scale)))
        return false;
    for (size_t i = 0; i < app.outputs.size(); ++i)
        if (!was[i] && lit(app, i) && !app.outputs[i]->reattach(app.renderer)) return false;
    return true;
}

// The frame timer: 30 fps in full, 2 fps in low, and once a second in black (only to look after the clock).
void pace(HANDLE timer, Mode mode) {
    const LONG period = mode == Mode::full ? 33 : mode == Mode::low ? 500 : 1000;
    LARGE_INTEGER due;
    due.QuadPart = -10000LL * period;
    SetWaitableTimer(timer, &due, period, nullptr, nullptr, FALSE);
}

Player* output_for(HWND window) {
    for (auto& o : g_app->outputs)
        if (o->window() == window) return o.get();
    return nullptr;
}

void quit() {
    if (g_app && !g_app->quitting) {
        g_app->quitting = true;
        PostQuitMessage(0);
    }
}

std::string current_reason(const App& app) {
    if (app.held) return app.held_why;
    return app.watch ? app.watch->report().reason : std::string();
}

const char* answer_name(activity::Answer a) {
    return a == activity::Answer::yes ? "yes" : a == activity::Answer::no ? "no" : "unknown";
}

// What the host's get_status reports.
json::Value status(const App& app, const char* event) {
    using json::Value;
    Value s = Value::object();
    if (event) s.at("event") = Value::of(std::string(event));
    s.at("pid") = Value::of(static_cast<double>(GetCurrentProcessId()));
    s.at("version") = Value::of(std::to_string(version_major) + "." + std::to_string(version_minor) + "." +
                                std::to_string(version_patch));
    s.at("window") = Value::of(std::string(app.mode == SaverMode::Fullscreen ? "fullscreen" : "windowed"));
    s.at("module") = Value::of(std::string(app.api->describe()->id));
    if (app.rotation.rotating()) {
        s.at("rotation") = Value::of(std::string(app.rotation.rotation()->describe()->id));
        s.at("rotation_minutes") = Value::of(app.rotation.minutes());
    }
    Value& options = s.at("options") = Value::object();
    for (const auto& [key, value] : app.options) options.at(key) = Value::of(value);
    s.at("mode") = Value::of(std::string(activity::mode_name(app.quiet)));
    s.at("reason") = Value::of(current_reason(app));
    s.at("held") = Value::flag(app.held);
    if (app.held && app.held_until > 0)
        s.at("held_minutes_left") = Value::of(std::max(0.0, (app.held_until - seconds_since_start(app)) / 60));
    s.at("rules_mode") = Value::of(std::string(activity::mode_name(app.rules)));
    s.at("outputs") = Value::of(static_cast<double>(app.outputs.size()));
    s.at("fps") = Value::of(app.fps);
    s.at("processor_ms_per_frame") = Value::of(app.processor_ms);
    s.at("instances") = Value::of(static_cast<double>(app.instances));
    s.at("working_set_mb") = Value::of(app.working_set);
    s.at("running_seconds") = Value::of(std::floor(seconds_since_start(app)));
    if (app.watch) {
        const ActivityReport report = app.watch->report();
        Value& activity = s.at("activity") = Value::object();
        activity.at("rules_file") = Value::flag(report.have_rules_file);
        Value& rules = activity.at("rules") = Value::array();
        for (const auto& line : report.rules) {
            Value r = Value::object();
            r.at("name") = Value::of(line.name);
            r.at("matches") = Value::of(std::string(answer_name(line.answer)));
            if (!line.note.empty()) r.at("note") = Value::of(line.note);
            rules.items.push_back(std::move(r));
        }
        if (!report.problems.empty()) {
            Value& problems = activity.at("problems") = Value::array();
            for (const auto& p : report.problems) problems.items.push_back(Value::of(p));
        }
    }
    return s;
}

// Tells the host what changed at once, rather than at the next 10-second report.
void report_status(App& app) {
    if (!app.link) return;
    app.link->send(json::dump_line(status(app, "status")));
    app.link->set_hello(json::dump_line(status(app, "hello")));
}

// Holds a mode over the rules: for `minutes`, or until the saver ends if 0. The loop makes the change.
void hold(App& app, Mode mode, double minutes, std::string why) {
    app.held = true;
    app.held_mode = mode;
    app.held_until = minutes > 0 ? seconds_since_start(app) + minutes * 60 : 0;
    app.held_why = std::move(why);
    log_line(L"holding %hs (%hs)%hs", activity::mode_name(mode), app.held_why.c_str(), minutes > 0 ? " for a while" : "");
}

// Plays another module everywhere, keeping the windows and swap chains. The art is baked again first, unless the
// device is let go (Black) or being made again; then it is baked when the device comes back.
bool switch_module(App& app, const fv_style_api* api, const Options& options, const char* why) {
    const fv_style_info& info = *api->describe();
    const float scale = bake_scale(info, app.tallest);
    if (app.quiet != Mode::black && !app.recovering && !app.renderer.bake(info, scale)) return false;
    app.api = api;
    app.options = options;
    app.scale = scale;
    uint32_t seed = rotation_seed();
    bool ok = true;
    for (auto& o : app.outputs) {
        ok = o->restart(api, options, seed) && ok;
        o->set_quality(app.quiet == Mode::low ? FV_QUALITY_LOW : FV_QUALITY_FULL);
        seed = seed * 7919 + 17;
    }
    log_line(L"module %hs, %hs", info.id, why);
    return ok;
}

// The text apply() takes for a JSON value: strings as they are, numbers in their shortest form.
bool option_text(const json::Value& v, std::string& text) {
    if (v.kind == json::Value::Kind::string) text = v.text;
    else if (v.kind == json::Value::Kind::number && std::isfinite(v.number)) text = json::dump_line(v);
    else return false;
    return true;
}

// One command from the host: {"id": 7, "cmd": "status" | "stop" | "black" | "resume" | "module" | "snapshot", ...}.
// Every command gets a reply with the same id: {"id": 7, "ok": true, ...} or {"id": 7, "ok": false, "error": "..."}.
void on_host_line(App& app, const std::string& line) {
    using json::Value;
    Value message;
    if (!json::parse(line, message) || !message.is_object() || !app.link) return;
    Value reply = Value::object();
    const Value* id = message.find("id");
    reply.at("id") = id ? *id : Value{};
    reply.at("ok") = Value::flag(true);
    const Value* cmd = message.find("cmd");
    const std::string command = cmd && cmd->kind == Value::Kind::string ? cmd->text : std::string();
    auto fail = [&](std::string error) {
        reply.at("ok") = Value::flag(false);
        reply.at("error") = Value::of(std::move(error));
    };
    if (command == "status") {
        reply.at("status") = status(app, nullptr);
    } else if (command == "stop") {
        log_line(L"stopped by the host");
        app.link->send(json::dump_line(reply));
        quit();
        return;
    } else if (command == "black") {
        const Value* minutes = message.find("minutes");
        const double m = minutes && minutes->kind == Value::Kind::number && minutes->number > 0 ? minutes->number : 0;
        hold(app, Mode::black, m, "black_screen");
    } else if (command == "resume") {
        hold(app, Mode::full, 0, "start_saver");
    } else if (command == "module") {
        const Value* module = message.find("module");
        const std::string name = module && module->kind == Value::Kind::string ? module->text : std::string();
        const fv_style_api* api = fv::styles::find_choice(name.c_str());
        if (!api) {
            fail("there is no module called '" + name + "'");
        } else {
            app.saved = load_settings();
            ModuleChoice choice = choose_module(app.saved, name);
            const fv_style_info& info = *api->describe();
            if (const Value* given = message.find("options"); given && given->is_object()) {
                for (const auto& [key, value] : given->members) {
                    bool known = false;
                    for (uint32_t k = 0; k < info.option_count; ++k) known = known || key == info.options[k].key;
                    std::string text;
                    if (!known) fail("module '" + name + "' has no option '" + key + "'");
                    else if (!option_text(value, text)) fail("option '" + key + "' takes a string or a number");
                    else choice.options.emplace_back(key, text);
                }
            }
            // A plain module stops any rotation; Cycle or Random starts one, each module with its saved options.
            fv::styles::Rotation rotation;
            rotation.start(api, rotation_minutes(choice.options), rotation_seed());
            resume_cycle(app, rotation);
            const fv_style_api* play = rotation.current();
            const Options play_options =
                rotation.rotating() ? settings::options_for(app.saved, *play->describe()) : choice.options;
            if (reply.find("error")) {
                // nothing changes
            } else if (!play || !switch_module(app, play, play_options, "from the host")) {
                fail("could not start module '" + name + "'");
            } else {
                app.rotation = rotation;
                hold(app, Mode::full, 0, "start_saver");
            }
        }
    } else if (command == "snapshot") {
        std::string png;
        Player* shown = app.primary < app.outputs.size() ? app.outputs[app.primary].get() : nullptr;
        if (app.quiet == Mode::black || app.recovering || !shown) fail("the screen is black, so there is no picture");
        else if (!shown->snapshot_png(app.renderer, png)) fail("could not make the picture");
        else reply.at("png") = Value::of(base64(png));
    } else {
        fail("unknown command '" + command + "'");
    }
    app.link->send(json::dump_line(reply));
    if (command == "module") report_status(app);
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    const bool fullscreen = g_app && g_app->mode == SaverMode::Fullscreen;
    switch (message) {
    case WM_SETCURSOR:
        if (fullscreen) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (fullscreen) {
            POINT p;
            GetCursorPos(&p);
            if (std::abs(p.x - g_app->first_mouse.x) > mouse_slack || std::abs(p.y - g_app->first_mouse.y) > mouse_slack)
                quit();
        }
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (fullscreen || wparam == VK_ESCAPE) quit();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
        if (fullscreen) quit();
        return 0;
    case WM_ACTIVATEAPP:
        if (fullscreen && !wparam) quit();
        return 0;
    case WM_SYSCOMMAND:
        if ((wparam & 0xFFF0) == SC_SCREENSAVE || (fullscreen && (wparam & 0xFFF0) == SC_MONITORPOWER)) return 0;
        break;
    case WM_SIZE:
        if (g_app)
            if (Player* o = output_for(window)) o->resized();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(window, &ps);
        if (g_app)
            for (size_t i = 0; i < g_app->outputs.size(); ++i)
                if (g_app->outputs[i]->window() == window && !lit(*g_app, i))
                    FillRect(dc, &ps.rcPaint, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        EndPaint(window, &ps);
        return 0;
    }
    case activity_message:
        if (g_app && wparam <= static_cast<WPARAM>(Mode::black)) g_app->rules = static_cast<Mode>(wparam);
        return 0;
    case host_message: {
        const std::unique_ptr<std::string> line(reinterpret_cast<std::string*>(lparam));
        if (g_app && line) on_host_line(*g_app, *line);
        return 0;
    }
    case WM_CLOSE:
        quit();
        return 0;
    case WM_DESTROY:
        quit();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

BOOL CALLBACK add_monitor(HMONITOR, HDC, LPRECT rect, LPARAM list) {
    reinterpret_cast<std::vector<RECT>*>(list)->push_back(*rect);
    return TRUE;
}

bool add_output(App& app, HWND window, UINT width, UINT height, uint32_t seed) {
    auto o = std::make_unique<Player>();
    const bool ok = o->start(app.renderer, app.api, app.options, window, width, height, seed);
    app.outputs.push_back(std::move(o)); // kept even if it failed, so it is cleaned up with the rest
    return ok;
}

int snapshot(App& app, const SaverCommand& command) {
    if (!add_output(app, nullptr, 1600, 900, 1950)) return 3;
    Player& o = *app.outputs.front();
    // The same steps as before the Player: every step but the last only moves time on.
    const int steps = std::max(1, static_cast<int>(command.snapshot_seconds * 30));
    for (int i = 0; i < steps - 1; ++i) o.advance(1.0f / 30);
    o.step(app.renderer, 1.0f / 30);
    const bool saved = o.save_png(app.renderer, command.snapshot_path.c_str());
    log_line(L"snapshot %ls: %u instances, %s", command.snapshot_path.c_str(), o.instances(), saved ? L"saved" : L"failed");
    return saved ? 0 : 4;
}

bool write_stdout(const std::string& text) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD wrote = 0;
    return out && out != INVALID_HANDLE_VALUE && WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &wrote, nullptr);
}

// /preview-scene: a small window under the preview with Approve and Reject. Only a person can press them.
constexpr wchar_t decision_class[] = L"FlyingVacuumsDecision";
constexpr int approve_id = 1, reject_id = 2;

LRESULT CALLBACK decision_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_COMMAND:
        if (g_app && (LOWORD(wparam) == approve_id || LOWORD(wparam) == reject_id)) {
            g_app->decision = LOWORD(wparam) == approve_id ? preview_approved : preview_rejected;
            quit();
        }
        return 0;
    case WM_CLOSE:
        quit();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

HWND open_decision_bar(HWND preview, const char* scene_name) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = decision_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = decision_class;
    RegisterClassExW(&wc);
    const UINT dpi = GetDpiForWindow(preview);
    auto px = [&](int v) { return MulDiv(v, static_cast<int>(dpi), 96); };
    RECT r{};
    GetWindowRect(preview, &r);
    const std::wstring title = L"Before Light Flying Vacuums: add " + wide(scene_name) + L"?";
    RECT outer = {0, 0, px(420), px(64)};
    AdjustWindowRectExForDpi(&outer, WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_TOOLWINDOW, dpi);
    HWND bar = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, decision_class, title.c_str(), WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               r.left, r.bottom, outer.right - outer.left, outer.bottom - outer.top, preview, nullptr,
                               wc.hInstance, nullptr);
    if (!bar) return nullptr;
    NONCLIENTMETRICSW metrics{sizeof metrics};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, dpi);
    HFONT font = CreateFontIndirectW(&metrics.lfMessageFont);
    HWND approve = CreateWindowExW(0, L"BUTTON", L"Approve", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                   px(110), px(16), px(96), px(32), bar, reinterpret_cast<HMENU>(static_cast<INT_PTR>(approve_id)), wc.hInstance, nullptr);
    HWND reject = CreateWindowExW(0, L"BUTTON", L"Reject", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, px(216),
                                  px(16), px(96), px(32), bar, reinterpret_cast<HMENU>(static_cast<INT_PTR>(reject_id)), wc.hInstance, nullptr);
    for (HWND b : {approve, reject}) SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return bar;
}

} // namespace

int run_list_modules() {
    std::size_t count = 0;
    const fv_style_api* const* modules = fv::styles::choices(count);
    return write_stdout(json::dump(module_list(modules, count, fv::styles::default_style()->describe()->id))) ? 0 : 1;
}

int run_test_scene(const SaverCommand& command) {
    json::Value report = json::Value::object();
    json::Value errors = json::Value::array();
    std::vector<std::string> found;
    const fv_style_api* api = load_scene_folder(command.scene_folder, found);
    for (const std::string& e : found) errors.items.push_back(json::Value::of(e));
    if (api) {
        // A minute at 30 frames a second on a big screen, then on a small one at low quality: sound frames, and
        // how long the style's own work takes.
        const fv_style_info& info = *api->describe();
        report.at("id") = json::Value::of(std::string(info.id));
        report.at("name") = json::Value::of(std::string(info.name));
        std::vector<fv_instance> storage(info.max_instances);
        bool finite = true;
        uint32_t most = 0;
        double seconds = 0;
        int frames = 0;
        for (int pass = 0; pass < 2; ++pass) {
            void* s = api->create(1950 + pass);
            if (!s) {
                errors.items.push_back(json::Value::of(std::string("the scene could not be started")));
                break;
            }
            const float w = pass ? 800.0f : 1920.0f, h = pass ? 600.0f : 1080.0f;
            api->resize(s, w, h);
            if (pass) api->set_quality(s, FV_QUALITY_LOW);
            fv_frame frame{storage.data(), 0, info.max_instances, w, h};
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 1800; ++i) {
                api->update(s, 1.0f / 30);
                frame.count = 0;
                api->emit(s, &frame);
                most = std::max(most, frame.count);
                for (uint32_t k = 0; k < frame.count && finite; ++k) {
                    const fv_instance& n = frame.items[k];
                    for (float x : {n.m.a, n.m.b, n.m.c, n.m.d, n.m.e, n.m.f}) finite = finite && std::isfinite(x);
                }
            }
            seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            frames += 1800;
            api->destroy(s);
        }
        if (!finite) errors.items.push_back(json::Value::of(std::string("a frame had a position that is not a number")));
        report.at("frames") = json::Value::of(static_cast<double>(frames));
        report.at("ms_per_frame") = json::Value::of(std::round(seconds * 1000.0 / std::max(1, frames) * 1000.0) / 1000.0);
        report.at("most_instances") = json::Value::of(static_cast<double>(most));

        // Draw it once, as the real saver would: this bakes the pictures with Direct2D.
        SaverCommand draw;
        draw.mode = SaverMode::Snapshot;
        draw.module = wide(info.id);
        draw.snapshot_seconds = 5;
        wchar_t temp[MAX_PATH] = {};
        draw.snapshot_path = command.snapshot_path;
        if (draw.snapshot_path.empty() && GetTempPathW(MAX_PATH, temp)) draw.snapshot_path = std::wstring(temp) + L"fv-test-scene.png";
        const int drawn = run_saver(draw);
        if (drawn != 0) errors.items.push_back(json::Value::of("the scene could not be drawn (code " + std::to_string(drawn) + ")"));
        if (art_failures() > 0)
            errors.items.push_back(json::Value::of(std::to_string(art_failures()) + " picture(s) could not be read by Direct2D"));
        if (command.snapshot_path.empty()) DeleteFileW(draw.snapshot_path.c_str());
        else if (drawn == 0) report.at("snapshot") = json::Value::of(utf8(command.snapshot_path));
    }
    const bool ok = errors.items.empty();
    report.at("ok") = json::Value::flag(ok);
    report.at("errors") = std::move(errors);
    write_stdout(json::dump(report));
    return ok ? 0 : 1;
}

int run_saver(const SaverCommand& command) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    App app;
    g_app = &app;
    const bool preview = command.mode == SaverMode::PreviewScene;
    app.mode = preview ? SaverMode::Windowed : command.mode;
    SaverCommand scene_command;
    if (preview) {
        // The draft becomes the module to play; nothing else about this machine is used.
        std::vector<std::string> errors;
        const fv_style_api* api = load_scene_folder(command.scene_folder, errors);
        if (!api) {
            std::wstring text = L"This scene cannot be shown:\n";
            for (const std::string& e : errors) text += L"\n" + wide(e);
            MessageBoxW(nullptr, text.c_str(), L"Before Light Flying Vacuums", MB_OK | MB_ICONWARNING);
            return 2;
        }
        scene_command = command;
        scene_command.module = wide(api->describe()->id);
    }
    const SaverCommand& run = preview ? scene_command : command;
    // The saved module and options (none for snapshots, which must not depend on this machine), then any /module
    // and /set given for development.
    const json::Value saved = command.mode == SaverMode::Snapshot || preview ? json::Value::object() : load_settings();
    ModuleChoice choice = choose_module(saved, utf8(run.module));
    if (!choice.api) {
        log_line(L"there is no module called %ls", run.module.c_str());
        return 1;
    }
    app.api = choice.api;
    app.options = std::move(choice.options);
    for (const auto& [key, value] : command.options) app.options.emplace_back(utf8(key), utf8(value));
    // Cycle or Random: /set gives the time span; the module playing takes its own saved options.
    app.saved = saved;
    app.rotation.start(app.api, rotation_minutes(app.options), rotation_seed());
    resume_cycle(app, app.rotation);
    if (app.rotation.rotating()) {
        if (!app.rotation.current()) return 1;
        log_line(L"%hs every %.0f minutes", app.api->describe()->id, app.rotation.minutes());
        app.api = app.rotation.current();
        app.options = settings::options_for(saved, *app.api->describe());
    }
    const fv_style_info* info = app.api->describe();
    log_line(L"module %hs", info->id);
    if (!app.renderer.create()) {
        log_line(L"could not create a Direct3D 11 device");
        return 2;
    }

    // Where to draw, and how big the biggest place is (the art is baked once, at that size).
    std::vector<RECT> places;
    HWND parent = nullptr;
    if (command.mode == SaverMode::Fullscreen) {
        EnumDisplayMonitors(nullptr, nullptr, add_monitor, reinterpret_cast<LPARAM>(&places));
    } else if (command.mode == SaverMode::Preview) {
        parent = reinterpret_cast<HWND>(command.parent);
        RECT r{};
        if (!IsWindow(parent) || !GetClientRect(parent, &r)) return 0;
        places.push_back(r);
    } else if (command.mode == SaverMode::Windowed || preview) {
        places.push_back({0, 0, 1280, 720});
    } else {
        places.push_back({0, 0, 1600, 900});
    }
    LONG tallest = 1;
    for (size_t i = 0; i < places.size(); ++i) {
        tallest = std::max(tallest, places[i].bottom - places[i].top);
        if (command.mode == SaverMode::Fullscreen && places[i].left == 0 && places[i].top == 0) app.primary = i;
    }
    const float scale = bake_scale(*info, tallest);
    app.scale = scale;
    app.tallest = tallest;
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    app.freq = freq;
    app.start = t0;
    if (!app.renderer.bake(*info, scale)) {
        log_line(L"could not bake the art");
        return 2;
    }
    QueryPerformanceCounter(&t1);
    log_line(L"baked %u sprites at scale %.3f into %ux%u in %.1f ms", info->sprite_count, app.renderer.atlas_scale(),
             app.renderer.atlas_width(), app.renderer.atlas_height(), (t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart);

    if (command.mode == SaverMode::Snapshot) {
        const int result = snapshot(app, command);
        g_app = nullptr;
        if (SUCCEEDED(com)) CoUninitialize();
        return result;
    }

    WNDCLASSEXW wc{sizeof wc};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = window_class;
    RegisterClassExW(&wc);

    GetCursorPos(&app.first_mouse);
    // Different every time on the real screens; windows and snapshots always start the same, to compare them.
    uint32_t seed = command.mode == SaverMode::Fullscreen ? rotation_seed() : 1950u;
    for (const RECT& r : places) {
        const UINT w = static_cast<UINT>(r.right - r.left), h = static_cast<UINT>(r.bottom - r.top);
        HWND window = nullptr;
        if (command.mode == SaverMode::Fullscreen) {
            window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, window_class, L"Before Light Flying Vacuums",
                                     WS_POPUP | WS_VISIBLE, r.left, r.top, w, h, nullptr, nullptr, wc.hInstance, nullptr);
        } else if (command.mode == SaverMode::Preview) {
            window = CreateWindowExW(0, window_class, L"", WS_CHILD | WS_VISIBLE, 0, 0, w, h, parent, nullptr,
                                     wc.hInstance, nullptr);
        } else {
            RECT outer = {0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
            AdjustWindowRect(&outer, WS_OVERLAPPEDWINDOW, FALSE);
            const std::wstring title = preview ? L"Before Light Flying Vacuums: preview of " + wide(info->name)
                                               : L"Before Light Flying Vacuums";
            // A preview is opened by the host, in the background: keep it (and its Approve bar) above other windows.
            window = CreateWindowExW(preview ? WS_EX_TOPMOST : 0, window_class, title.c_str(), WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                     CW_USEDEFAULT, CW_USEDEFAULT, outer.right - outer.left, outer.bottom - outer.top,
                                     nullptr, nullptr, wc.hInstance, nullptr);
        }
        if (!window || !add_output(app, window, w, h, seed)) {
            log_line(L"could not open a window to draw in");
            return 2;
        }
        seed = seed * 7919 + 17;
    }
    if (command.mode == SaverMode::Fullscreen) {
        ShowCursor(FALSE);
        if (!app.outputs.empty()) SetForegroundWindow(app.outputs.front()->window());
    }
    HWND decision_bar = preview ? open_decision_bar(app.outputs.front()->window(), info->name) : nullptr;
    if (preview && !decision_bar) {
        log_line(L"could not open the Approve and Reject window");
        return 2;
    }

    // The activity rules: for the real saver, or for any mode given /rules. The first check is made here, so a quiet
    // saver never shows a frame of the fleet. /mode holds a mode over the rules (for /for minutes, or always).
    ActivityWatch watch;
    if (command.mode == SaverMode::Fullscreen || !command.rules_path.empty()) {
        const std::wstring rules = command.rules_path.empty() ? activity_rules_path() : command.rules_path;
        const ActivityReport first = check_activity_now(rules);
        app.rules = first.mode;
        log_line(L"activity rules %ls: %hs", rules.c_str(),
                 first.have_rules_file ? activity::mode_name(first.mode) : "no file, so full");
        if (watch.start(rules, app.outputs.front()->window(), activity_message)) app.watch = &watch;
        else log_line(L"could not start checking the activity rules");
    }
    if (!command.forced_mode.empty()) {
        Mode forced;
        if (activity::parse_mode(utf8(command.forced_mode), forced)) hold(app, forced, command.forced_minutes, "/mode");
        else log_line(L"/mode takes full, low or black, not %ls", command.forced_mode.c_str());
    }
    const std::string first_reason = app.held ? app.held_why : current_reason(app);
    if (!set_mode(app, wanted(app), first_reason.c_str())) {
        log_line(L"could not start in mode %hs", activity::mode_name(wanted(app)));
        return 2;
    }

    // The host, if it runs, may watch and steer the real saver and the development window.
    HostLink link;
    if (command.mode == SaverMode::Fullscreen || command.mode == SaverMode::Windowed) {
        if (link.start(app.outputs.front()->window(), host_message, json::dump_line(status(app, "hello"))))
            app.link = &link;
    }

    // Frames from a high-resolution timer (30 a second in full); the thread sleeps in between.
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    pace(timer, app.quiet);

    LARGE_INTEGER last, now;
    const LARGE_INTEGER start = app.start;
    QueryPerformanceCounter(&last);
    double report_at = 10.0, work_seconds = 0;
    double trim_at = 2.0; // once the first frames are drawn; again after the device comes back
    unsigned frames = 0, instances = 0;
    FILETIME created, ended, kernel0, user0, kernel1, user1;
    GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel0, &user0);
    auto ticks = [](const FILETIME& f) { return (static_cast<ULONGLONG>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };

    int result = 0;
    bool& recovering = app.recovering;
    bool simulated_loss = false;
    double lost_at = 0, retry_at = 0;
    while (!app.quitting) {
        const DWORD woke = MsgWaitForMultipleObjectsEx(1, &timer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) app.quitting = true;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (app.quitting) continue;

        QueryPerformanceCounter(&now);
        if (app.held && app.held_until > 0 &&
            (now.QuadPart - start.QuadPart) / static_cast<double>(freq.QuadPart) >= app.held_until) {
            log_line(L"the hold (%hs) is over: the activity rules decide again", app.held_why.c_str());
            app.held = false;
        }
        if (wanted(app) != app.quiet && !recovering) {
            const double since = (now.QuadPart - start.QuadPart) / static_cast<double>(freq.QuadPart);
            const std::string reason = current_reason(app);
            if (!set_mode(app, wanted(app), reason.c_str())) {
                log_line(L"the graphics device could not be made again");
                recovering = true;
                lost_at = retry_at = since;
            }
            pace(timer, app.quiet);
            report_status(app);
            trim_at = since + 2;
            last = now;
            // The timing log starts again in the new mode.
            report_at = since + 10;
            frames = instances = 0;
            work_seconds = 0;
            GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel0, &user0);
        }
        if (woke != WAIT_OBJECT_0) continue;

        if (recovering) {
            const double since = (now.QuadPart - start.QuadPart) / static_cast<double>(freq.QuadPart);
            if (since < retry_at) continue;
            if (recover(app)) {
                log_line(L"the graphics device is back after %.1f s", since - lost_at);
                recovering = false;
                trim_at = since + 2;
                QueryPerformanceCounter(&last);
            } else if (since - lost_at > 30) {
                log_line(L"the graphics device did not come back");
                result = 5;
                break;
            } else {
                retry_at = since + 1; // try again in a second
            }
            continue;
        }
        // Low draws only twice a second, so a step may be half a second long.
        const float longest = app.quiet == Mode::low ? 0.6f : 0.1f;
        const float dt = std::min(longest, static_cast<float>((now.QuadPart - last.QuadPart) / static_cast<double>(freq.QuadPart)));
        last = now;
        if (app.rotation.update(dt)) {
            const fv_style_api* next = app.rotation.current();
            if (!switch_module(app, next, settings::options_for(app.saved, *next->describe()), "next in the rotation"))
                log_line(L"could not start module %hs", next->describe()->id);
            save_cycle_place(app);
            report_status(app);
        }
        for (size_t i = 0; i < app.outputs.size(); ++i)
            if (lit(app, i)) {
                app.outputs[i]->step(app.renderer, dt);
                instances += app.outputs[i]->instances();
            }
        LARGE_INTEGER done;
        QueryPerformanceCounter(&done);
        work_seconds += (done.QuadPart - now.QuadPart) / static_cast<double>(freq.QuadPart);
        bool lost = false;
        for (size_t i = 0; i < app.outputs.size(); ++i)
            if (lit(app, i)) lost = !app.outputs[i]->present(app.renderer) || lost;
        if (app.quiet != Mode::black) ++frames;

        const double elapsed = (done.QuadPart - start.QuadPart) / static_cast<double>(freq.QuadPart);
        if (!simulated_loss && command.lose_device_after_seconds > 0 && elapsed >= command.lose_device_after_seconds &&
            app.quiet != Mode::black) {
            simulated_loss = lost = true;
            log_line(L"acting as if the graphics device was lost (/lose-device)");
        }
        if (lost) {
            recovering = true;
            lost_at = retry_at = elapsed;
            continue;
        }
        if (trim_at > 0 && elapsed >= trim_at) {
            trim_working_set();
            trim_at = 0;
        }
        if (elapsed >= report_at) {
            GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel1, &user1);
            const double cpu = ((ticks(kernel1) - ticks(kernel0)) + (ticks(user1) - ticks(user0))) / 1e4; // ms
            if (app.quiet == Mode::black)
                log_line(L"black: processor %.1f ms in 10 s, working set %.1f MB", cpu, working_set_mb());
            else
                log_line(L"%hs: %.1f fps, frame work %.3f ms, processor %.3f ms a frame, %u instances a frame, "
                         L"%zu output(s), working set %.1f MB",
                         activity::mode_name(app.quiet), frames / 10.0, work_seconds * 1000.0 / std::max(1u, frames),
                         cpu / std::max(1u, frames), instances / std::max(1u, frames), app.outputs.size(), working_set_mb());
            app.fps = app.quiet == Mode::black ? 0 : frames / 10.0;
            app.processor_ms = app.quiet == Mode::black ? 0 : cpu / std::max(1u, frames);
            app.instances = instances / std::max(1u, frames);
            app.working_set = working_set_mb();
            if (app.link) {
                app.link->send(json::dump_line(status(app, "status")));
                app.link->set_hello(json::dump_line(status(app, "hello")));
            }
            kernel0 = kernel1;
            user0 = user1;
            frames = instances = 0;
            work_seconds = 0;
            report_at += 10.0;
        }
        if (command.exit_after_seconds > 0 && elapsed >= command.exit_after_seconds) quit();
    }

    save_cycle_place(app);
    link.stop();
    app.link = nullptr;
    watch.stop();
    app.watch = nullptr;
    CancelWaitableTimer(timer);
    CloseHandle(timer);
    for (auto& o : app.outputs) {
        o->stop(app.renderer);
        if (o->window() && IsWindow(o->window())) DestroyWindow(o->window());
    }
    if (command.mode == SaverMode::Fullscreen) ShowCursor(TRUE);
    if (decision_bar && IsWindow(decision_bar)) DestroyWindow(decision_bar);
    if (preview && result == 0) result = app.decision == preview_approved ? preview_approved : preview_rejected;
    g_app = nullptr;
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}

} // namespace fv::win
