#include "saver_app.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "log.h"
#include "renderer.h"
#include "core/settings_model.h"
#include "settings.h"
#include "styles/registry.h"

namespace fv::win {
namespace {

constexpr wchar_t window_class[] = L"FlyingVacuumsSaver";
constexpr LONG mouse_slack = 8; // pixels the mouse may drift before the saver ends

struct Output {
    HWND window = nullptr;
    Renderer::Target target;
    void* style = nullptr;
    std::vector<fv_instance> items;
    fv_frame frame{};
    bool resized = false;
};

struct App {
    SaverMode mode = SaverMode::Fullscreen;
    const fv_style_api* api = nullptr;
    std::vector<std::pair<std::string, std::string>> options; // from /set, given to every output's style
    Renderer renderer;
    std::vector<std::unique_ptr<Output>> outputs;
    POINT first_mouse{};
    bool quitting = false;
};

App* g_app = nullptr;

std::string utf8(const std::wstring& text) {
    std::string out;
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (n > 0) {
        out.resize(static_cast<size_t>(n));
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    }
    return out;
}

// After the GPU resets or its driver changes, everything made with the old device is gone: make it all again for
// the same windows. The styles keep their state, so the flight carries on where it was.
bool recover(App& app, float scale) {
    for (auto& o : app.outputs) app.renderer.release(o->target);
    app.renderer.reset();
    if (!app.renderer.create() || !app.renderer.bake(*app.api->describe(), scale)) return false;
    for (auto& o : app.outputs) {
        RECT r;
        GetClientRect(o->window, &r);
        if (!app.renderer.attach(o->target, o->window, static_cast<UINT>(std::max(1L, r.right)),
                                 static_cast<UINT>(std::max(1L, r.bottom))))
            return false;
        o->resized = true;
    }
    return true;
}

Output* output_for(HWND window) {
    for (auto& o : g_app->outputs)
        if (o->window == window) return o.get();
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
            if (Output* o = output_for(window)) o->resized = true;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        ValidateRect(window, nullptr);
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
    auto o = std::make_unique<Output>();
    o->window = window;
    const fv_style_info* info = app.api->describe();
    o->items.resize(info->max_instances);
    o->frame = {o->items.data(), 0, info->max_instances, static_cast<float>(width), static_cast<float>(height)};
    o->style = app.api->create(seed);
    if (!o->style) return false;
    app.api->resize(o->style, static_cast<float>(width), static_cast<float>(height));
    for (const auto& [key, value] : app.options)
        if (!app.api->apply(o->style, key.c_str(), value.c_str()))
            log_line(L"%hs does not take %hs=%hs", info->id, key.c_str(), value.c_str());
    if (window ? !app.renderer.attach(o->target, window, width, height)
               : !app.renderer.create_offscreen(o->target, width, height))
        return false;
    app.outputs.push_back(std::move(o));
    return true;
}

void render(App& app, Output& o) {
    o.frame.count = 0;
    app.api->emit(o.style, &o.frame);
    app.renderer.wait(o.target);
    app.renderer.draw(o.target, o.frame);
}

int snapshot(App& app, const SaverCommand& command) {
    if (!add_output(app, nullptr, 1600, 900, 1950)) return 3;
    Output& o = *app.outputs.front();
    const int steps = std::max(1, static_cast<int>(command.snapshot_seconds * 30));
    for (int i = 0; i < steps; ++i) app.api->update(o.style, 1.0f / 30);
    render(app, o);
    const bool saved = app.renderer.save_png(o.target, command.snapshot_path.c_str());
    log_line(L"snapshot %ls: %u instances, %s", command.snapshot_path.c_str(), o.frame.count, saved ? L"saved" : L"failed");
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
    std::vector<std::string> ids;
    std::size_t module_count = 0;
    const fv_style_api* const* modules = fv::styles::all(module_count);
    for (std::size_t i = 0; i < module_count; ++i) ids.push_back(modules[i]->describe()->id);
    const std::string id = command.module.empty()
                               ? settings::module_id(saved, ids, fv::styles::default_style()->describe()->id)
                               : utf8(command.module);
    app.api = fv::styles::find(id.c_str());
    if (!app.api) {
        log_line(L"there is no module called %hs", id.c_str());
        return 1;
    }
    app.options = settings::options_for(saved, *app.api->describe());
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
    for (const RECT& r : places) tallest = std::max(tallest, r.bottom - r.top);
    const float scale = std::clamp(info->bake_scale_per_height * static_cast<float>(tallest), 0.1f, 1.0f);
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
        if (!app.outputs.empty()) SetForegroundWindow(app.outputs.front()->window);
    }

    // 30 frames a second from a high-resolution timer; the thread sleeps in between.
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    LARGE_INTEGER due;
    due.QuadPart = -333333;
    SetWaitableTimer(timer, &due, 33, nullptr, nullptr, FALSE);

    LARGE_INTEGER start, last, now;
    QueryPerformanceCounter(&start);
    last = start;
    double report_at = 10.0, work_seconds = 0;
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
        if (app.quitting || woke != WAIT_OBJECT_0) continue;

        QueryPerformanceCounter(&now);
        if (recovering) {
            const double since = (now.QuadPart - start.QuadPart) / static_cast<double>(freq.QuadPart);
            if (since < retry_at) continue;
            if (recover(app, scale)) {
                log_line(L"the graphics device is back after %.1f s", since - lost_at);
                recovering = false;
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
        const float dt = std::min(0.1f, static_cast<float>((now.QuadPart - last.QuadPart) / static_cast<double>(freq.QuadPart)));
        last = now;
        for (auto& o : app.outputs) {
            if (o->resized) {
                RECT r;
                GetClientRect(o->window, &r);
                const UINT w = static_cast<UINT>(std::max(1L, r.right)), h = static_cast<UINT>(std::max(1L, r.bottom));
                if (w != o->target.width || h != o->target.height) {
                    app.renderer.resize(o->target, w, h);
                    app.api->resize(o->style, static_cast<float>(w), static_cast<float>(h));
                    o->frame.width = static_cast<float>(w);
                    o->frame.height = static_cast<float>(h);
                }
                o->resized = false;
            }
            app.api->update(o->style, dt);
            render(app, *o);
            instances += o->frame.count;
        }
        LARGE_INTEGER done;
        QueryPerformanceCounter(&done);
        work_seconds += (done.QuadPart - now.QuadPart) / static_cast<double>(freq.QuadPart);
        bool lost = false;
        for (auto& o : app.outputs) lost = lost || !app.renderer.present(o->target);
        ++frames;

        const double elapsed = (done.QuadPart - start.QuadPart) / static_cast<double>(freq.QuadPart);
        if (!simulated_loss && command.lose_device_after_seconds > 0 && elapsed >= command.lose_device_after_seconds) {
            simulated_loss = lost = true;
            log_line(L"acting as if the graphics device was lost (/lose-device)");
        }
        if (lost) {
            recovering = true;
            lost_at = retry_at = elapsed;
            continue;
        }
        if (elapsed >= report_at) {
            GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel1, &user1);
            const double cpu = ((ticks(kernel1) - ticks(kernel0)) + (ticks(user1) - ticks(user0))) / 1e4; // ms
            log_line(L"%.1f fps, frame work %.3f ms, processor %.3f ms a frame, %u instances a frame, %zu output(s)",
                     frames / 10.0, work_seconds * 1000.0 / std::max(1u, frames), cpu / std::max(1u, frames),
                     instances / std::max(1u, frames), app.outputs.size());
            kernel0 = kernel1;
            user0 = user1;
            frames = instances = 0;
            work_seconds = 0;
            report_at += 10.0;
        }
        if (command.exit_after_seconds > 0 && elapsed >= command.exit_after_seconds) quit();
    }

    CancelWaitableTimer(timer);
    CloseHandle(timer);
    for (auto& o : app.outputs) {
        app.api->destroy(o->style);
        app.renderer.release(o->target);
        if (o->window && IsWindow(o->window)) DestroyWindow(o->window);
    }
    if (command.mode == SaverMode::Fullscreen) ShowCursor(TRUE);
    g_app = nullptr;
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}

} // namespace fv::win
