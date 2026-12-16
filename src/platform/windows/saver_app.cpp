#include "saver_app.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "activity_watch.h"
#include "log.h"
#include "player.h"
#include "renderer.h"
#include "settings.h"
#include "text.h"

namespace fv::win {
namespace {

constexpr wchar_t window_class[] = L"FlyingVacuumsSaver";
constexpr LONG mouse_slack = 8; // pixels the mouse may drift before the saver ends
constexpr UINT activity_message = WM_APP + 1; // from the ActivityWatch: wParam is the mode the rules ask for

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
    Mode wanted = Mode::full; // what the activity rules (or /mode) ask for
    size_t primary = 0;       // the output on the primary monitor
    float scale = 1;          // the atlas scale
};

App* g_app = nullptr;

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
        if (g_app && wparam <= static_cast<WPARAM>(Mode::black)) g_app->wanted = static_cast<Mode>(wparam);
        return 0;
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

} // namespace

int run_saver(const SaverCommand& command) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    App app;
    g_app = &app;
    app.mode = command.mode;
    // The saved module and options (none for snapshots, which must not depend on this machine), then any /module
    // and /set given for development.
    const json::Value saved = command.mode == SaverMode::Snapshot ? json::Value::object() : load_settings();
    ModuleChoice choice = choose_module(saved, utf8(command.module));
    if (!choice.api) {
        log_line(L"there is no module called %ls", command.module.c_str());
        return 1;
    }
    app.api = choice.api;
    app.options = std::move(choice.options);
    for (const auto& [key, value] : command.options) app.options.emplace_back(utf8(key), utf8(value));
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
    } else if (command.mode == SaverMode::Windowed) {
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
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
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
    uint32_t seed = 1950;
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
            window = CreateWindowExW(0, window_class, L"Before Light Flying Vacuums", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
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

    // The activity rules: for the real saver, or for any mode given /rules. /mode sets the mode and skips the rules.
    // The first check is made here, so a quiet saver never shows a frame of the fleet.
    ActivityWatch watch;
    std::string why;
    if (!command.forced_mode.empty()) {
        if (activity::parse_mode(utf8(command.forced_mode), app.wanted)) why = "/mode";
        else log_line(L"/mode takes full, low or black, not %ls", command.forced_mode.c_str());
    } else if (command.mode == SaverMode::Fullscreen || !command.rules_path.empty()) {
        const std::wstring rules = command.rules_path.empty() ? activity_rules_path() : command.rules_path;
        const ActivityReport first = check_activity_now(rules);
        app.wanted = first.mode;
        why = first.reason;
        log_line(L"activity rules %ls: %hs", rules.c_str(),
                 first.have_rules_file ? activity::mode_name(first.mode) : "no file, so full");
        if (!watch.start(rules, app.outputs.front()->window(), activity_message))
            log_line(L"could not start checking the activity rules");
    }
    if (!set_mode(app, app.wanted, why.c_str())) {
        log_line(L"could not start in mode %hs", activity::mode_name(app.wanted));
        return 2;
    }

    // Frames from a high-resolution timer (30 a second in full); the thread sleeps in between.
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    pace(timer, app.quiet);

    LARGE_INTEGER start, last, now;
    QueryPerformanceCounter(&start);
    last = start;
    double report_at = 10.0, work_seconds = 0;
    double trim_at = 2.0; // once the first frames are drawn; again after the device comes back
    unsigned frames = 0, instances = 0;
    FILETIME created, ended, kernel0, user0, kernel1, user1;
    GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel0, &user0);
    auto ticks = [](const FILETIME& f) { return (static_cast<ULONGLONG>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };

    int result = 0;
    bool recovering = false, simulated_loss = false;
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
        if (app.wanted != app.quiet && !recovering) {
            const double since = (now.QuadPart - start.QuadPart) / static_cast<double>(freq.QuadPart);
            const std::string reason = command.forced_mode.empty() ? watch.report().reason : std::string("/mode");
            if (!set_mode(app, app.wanted, reason.c_str())) {
                log_line(L"the graphics device could not be made again");
                recovering = true;
                lost_at = retry_at = since;
            }
            pace(timer, app.quiet);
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
            kernel0 = kernel1;
            user0 = user1;
            frames = instances = 0;
            work_seconds = 0;
            report_at += 10.0;
        }
        if (command.exit_after_seconds > 0 && elapsed >= command.exit_after_seconds) quit();
    }

    watch.stop();
    CancelWaitableTimer(timer);
    CloseHandle(timer);
    for (auto& o : app.outputs) {
        o->stop(app.renderer);
        if (o->window() && IsWindow(o->window())) DestroyWindow(o->window());
    }
    if (command.mode == SaverMode::Fullscreen) ShowCursor(TRUE);
    g_app = nullptr;
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}

} // namespace fv::win
