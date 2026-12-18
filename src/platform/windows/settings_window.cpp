#include "settings_window.h"

#include <windows.h>
#include <commctrl.h>
#include <d2d1.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <wrl/client.h>

#include <algorithm>
#include <initializer_list>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "activity_watch.h"
#include "core/settings_model.h"
#include "core/version.h"
#include "header_view.h"
#include "log.h"
#include "player.h"
#include "renderer.h"
#include "settings.h"
#include "styles/registry.h"
#include "styles/rotation.h"
#include "text.h"
#include "theme.h"
#include "windows_saver.h"

namespace fv::win {
namespace {

using Microsoft::WRL::ComPtr;

constexpr wchar_t window_class[] = L"FlyingVacuumsSettings";
constexpr wchar_t preview_class[] = L"FlyingVacuumsPreview";
constexpr wchar_t repo_url[] = L"https://github.com/xsgeek/FlyingVacuums";

enum Id : int {
    id_header = 100,
    id_preview,
    id_fullscreen,
    id_module_label,
    id_module,
    id_description,
    id_reset,
    id_windows_heading,
    id_use,
    id_wait_label,
    id_wait,
    id_wait_unit,
    id_secure,
    id_policy,
    id_activity_heading,
    id_activity,
    id_version,
    id_link,
    id_apply,
    id_option_base = 200, // three ids for each option: label, value, control
};

// The layout, in pixels at 100% scale.
constexpr int client_w = 880, client_h = 720, header_h = 96, margin = 24, top = header_h + 20;
constexpr int preview_w = 448, preview_h = 252;
constexpr int right_x = margin + preview_w + 32, right_w = client_w - right_x - margin;
constexpr int options_y = top + 112, row_h = 64;
constexpr int windows_y = 472, footer_y = 656;
constexpr int button_w = 96, button_h = 32;
constexpr int left_w = right_x - margin - 16; // the Windows section, beside the Activity section
constexpr UINT activity_message = WM_APP + 1;  // from the ActivityWatch: the mode changed

const UINT wait_choices[] = {1, 2, 3, 5, 10, 15, 20, 25, 30, 45, 60, 90, 120, 180, 240, 300};

struct OptionRow {
    const fv_option* option = nullptr;
    HWND label = nullptr, value = nullptr, control = nullptr;
    std::vector<std::string> choices;
    int steps = 0; // a number's slider positions
};

class SettingsWindow {
public:
    bool create(HWND owner, ThemeChoice theme, const std::wstring& rules_path);
    int run(float exit_after_seconds);
    LRESULT handle(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void preview_resized() { player_.resized(); }
    bool preview_playing() const { return playing_; }

private:
    int px(int v) const { return MulDiv(v, static_cast<int>(dpi_), 96); }
    HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex = 0);
    void make_fonts();
    void apply_theme();
    void theme_children();
    void layout();
    void place(HWND control, int x, int y, int w, int h);

    void fill_modules();
    void select_module(const fv_style_api* api);
    void build_rows();
    void show_row(OptionRow& row);
    void option_changed(OptionRow& row);
    void reset_options();
    void fill_windows();
    void set_dirty(bool dirty);
    bool save();
    void launch_fullscreen();

    void start_preview();
    void play(const fv_style_api* api); // bakes and starts one module in the preview
    const fv_style_api* playing() const { return rotation_.current() ? rotation_.current() : api_; }
    void tick();
    void show_activity();

    LRESULT draw_checkbox(const NMCUSTOMDRAW& cd);
    LRESULT draw_disabled_button(const NMCUSTOMDRAW& cd);
    LRESULT draw_slider(const NMCUSTOMDRAW& cd);
    void draw_link(const DRAWITEMSTRUCT& item);

    HWND window_ = nullptr, header_ = nullptr, preview_ = nullptr, fullscreen_ = nullptr, module_label_ = nullptr,
         module_ = nullptr, description_ = nullptr, reset_ = nullptr, windows_heading_ = nullptr, use_ = nullptr,
         wait_label_ = nullptr, wait_ = nullptr, wait_unit_ = nullptr, secure_ = nullptr, policy_ = nullptr,
         version_ = nullptr, link_ = nullptr, ok_ = nullptr, cancel_ = nullptr, apply_ = nullptr,
         activity_heading_ = nullptr, activity_ = nullptr;
    std::vector<OptionRow> rows_;
    ThemeChoice theme_ = ThemeChoice::system;
    Palette colors_ = palette_for(false);
    HBRUSH window_brush_ = nullptr, field_brush_ = nullptr;
    HFONT body_ = nullptr, heading_ = nullptr, small_ = nullptr;
    UINT dpi_ = 96;
    ComPtr<ID2D1Factory> d2d_;
    ComPtr<ID2D1DCRenderTarget> dc_target_;

    json::Value doc_;
    std::string saved_text_; // doc_ as last loaded or saved, to write the file only when it changed
    std::vector<const fv_style_api*> modules_;
    const fv_style_api* api_ = nullptr; // the choice: a module, or Cycle or Random
    fv::styles::Rotation rotation_;     // what the preview plays for api_
    std::wstring program_;
    WindowsSaver saved_windows_, windows_;

    Renderer renderer_;
    Player player_;
    bool playing_ = false, lost_ = false, minimized_ = false, dirty_ = false, done_ = false;
    LARGE_INTEGER freq_{}, last_{}, lost_at_{};
    HANDLE child_ = nullptr; // the full-screen preview while it runs

    ActivityWatch watch_;
    std::wstring activity_text_;
    LARGE_INTEGER activity_at_{};
};

// What the activity rules say now, in a few lines for the settings window.
std::wstring describe_activity(const ActivityReport& r) {
    if (!r.checked) return L"Checking the activity rules\x2026";
    if (!r.have_rules_file && r.problems.empty())
        return L"No activity rules, so it always plays in full. Rules go in "
               L"%LOCALAPPDATA%\\FlyingVacuums\\activity-rules.json.";
    std::wstring text;
    switch (r.mode) {
    case activity::Mode::full: text = L"Now: full."; break;
    case activity::Mode::low: text = L"Now: low (3 vacuums at 2 fps), because of " + wide(r.reason) + L"."; break;
    case activity::Mode::black: text = L"Now: black screen, because of " + wide(r.reason) + L"."; break;
    }
    constexpr size_t shown = 3;
    for (size_t i = 0; i < r.rules.size() && i < shown; ++i) {
        const auto& rule = r.rules[i];
        text += L"\n\x2022 " + wide(rule.name) + L": ";
        if (rule.answer == activity::Answer::yes) text += L"matches";
        else if (rule.answer == activity::Answer::no) text += L"no";
        else text += L"can't check (" + wide(rule.note) + L")";
    }
    if (r.rules.size() > shown) text += L"\n\x2022 and " + std::to_wstring(r.rules.size() - shown) + L" more";
    if (!r.problems.empty())
        text += L"\n\x2022 Skipped: " + wide(r.problems.front()) +
                (r.problems.size() > 1 ? L" (and " + std::to_wstring(r.problems.size() - 1) + L" more)" : L"");
    return text;
}

SettingsWindow* g_settings = nullptr;

LRESULT CALLBACK settings_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (g_settings) return g_settings->handle(window, message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT CALLBACK preview_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_SIZE:
        if (g_settings) g_settings->preview_resized();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(window, &ps);
        if (!g_settings || !g_settings->preview_playing()) FillRect(dc, &ps.rcPaint, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        EndPaint(window, &ps);
        return 0;
    }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

std::wstring window_text(HWND control) {
    std::wstring text(static_cast<size_t>(GetWindowTextLengthW(control)) + 1, L'\0');
    text.resize(static_cast<size_t>(GetWindowTextW(control, text.data(), static_cast<int>(text.size()))));
    return text;
}

bool SettingsWindow::create(HWND owner, ThemeChoice theme, const std::wstring& rules_path) {
    theme_ = theme;
    program_ = saver_program_path();
    doc_ = load_settings();
    saved_text_ = json::dump(doc_);
    saved_windows_ = windows_ = read_windows_saver(program_);
    std::size_t count = 0;
    const fv_style_api* const* list = fv::styles::choices(count);
    modules_.assign(list, list + count);
    api_ = choose_module(doc_).api;
    rotation_.start(api_, rotation_minutes(settings::options_for(doc_, *api_->describe())), GetTickCount() | 1u);
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf());
    QueryPerformanceFrequency(&freq_);

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = settings_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                             GetSystemMetrics(SM_CYICON), 0));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), 0));
    wc.lpszClassName = window_class;
    RegisterClassExW(&wc);
    WNDCLASSEXW pc{sizeof pc};
    pc.lpfnWndProc = preview_proc;
    pc.hInstance = instance;
    pc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    pc.lpszClassName = preview_class;
    RegisterClassExW(&pc);

    // Open on the monitor of the window that asked (Windows' Screen Saver Settings), or of the mouse, at its scale.
    if (owner && !IsWindow(owner)) owner = nullptr;
    POINT cursor;
    GetCursorPos(&cursor);
    HMONITOR monitor = owner ? MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    UINT dx = 96, dy = 96;
    if (SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dx, &dy))) dpi_ = dx;
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    const DWORD ex = WS_EX_CONTROLPARENT;
    RECT outer = {0, 0, px(client_w), px(client_h)};
    AdjustWindowRectExForDpi(&outer, style, FALSE, ex, dpi_);
    const int w = outer.right - outer.left, h = outer.bottom - outer.top;
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(monitor, &mi);
    RECT around = mi.rcWork;
    if (owner) GetWindowRect(owner, &around);
    int x = (around.left + around.right - w) / 2, y = (around.top + around.bottom - h) / 2;
    x = std::clamp(x, static_cast<int>(mi.rcWork.left), std::max(static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - w));
    y = std::clamp(y, static_cast<int>(mi.rcWork.top), std::max(static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom) - h));

    window_ = CreateWindowExW(ex, window_class, L"Before Light Flying Vacuums settings", style, x, y, w, h, owner, nullptr,
                              instance, nullptr);
    if (!window_) return false;
    dpi_ = GetDpiForWindow(window_);

    // In tab order.
    header_ = create_header_view(window_, id_header);
    preview_ = CreateWindowExW(0, preview_class, L"Preview", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, window_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id_preview)), instance, nullptr);
    module_label_ = make(WC_STATICW, L"&Module", 0, id_module_label);
    module_ = make(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, id_module);
    description_ = make(WC_STATICW, L"", SS_NOPREFIX, id_description);
    reset_ = make(WC_BUTTONW, L"&Reset to defaults", BS_PUSHBUTTON | WS_TABSTOP, id_reset);
    fullscreen_ = make(WC_BUTTONW, L"Preview &full screen", BS_PUSHBUTTON | WS_TABSTOP, id_fullscreen);
    windows_heading_ = make(WC_STATICW, L"Windows screen saver", SS_NOPREFIX, id_windows_heading);
    use_ = make(WC_BUTTONW, L"&Use Before Light Flying Vacuums as my screen saver", BS_AUTOCHECKBOX | WS_TABSTOP, id_use);
    wait_label_ = make(WC_STATICW, L"&Wait", 0, id_wait_label);
    wait_ = make(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, id_wait);
    wait_unit_ = make(WC_STATICW, L"minutes", SS_NOPREFIX, id_wait_unit);
    secure_ = make(WC_BUTTONW, L"On resume, &show the sign-in screen", BS_AUTOCHECKBOX | WS_TABSTOP, id_secure);
    policy_ = make(WC_STATICW, L"Some of these are set by your organization.", SS_NOPREFIX, id_policy);
    activity_heading_ = make(WC_STATICW, L"Activity", SS_NOPREFIX, id_activity_heading);
    activity_ = make(WC_STATICW, L"", SS_NOPREFIX, id_activity);
    wchar_t version[64];
    swprintf_s(version, L"Version %d.%d.%d \x00B7 MIT-0", fv::version_major, fv::version_minor, fv::version_patch);
    version_ = make(WC_STATICW, version, SS_NOPREFIX, id_version);
    link_ = make(WC_BUTTONW, L"Source on GitHub", BS_OWNERDRAW | WS_TABSTOP, id_link);
    ok_ = make(WC_BUTTONW, L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK);
    cancel_ = make(WC_BUTTONW, L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL);
    apply_ = make(WC_BUTTONW, L"&Apply", BS_PUSHBUTTON | WS_TABSTOP, id_apply);

    make_fonts();
    fill_modules();
    fill_windows();
    build_rows(); // also lays everything out
    apply_theme();
    set_dirty(false);
    ShowWindow(window_, SW_SHOW);
    SetFocus(module_);
    start_preview();
    show_activity();
    if (!watch_.start(rules_path.empty() ? activity_rules_path() : rules_path, window_, activity_message))
        log_line(L"could not check the activity rules");
    return true;
}

HWND SettingsWindow::make(const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex) {
    return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, window_,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
}

void SettingsWindow::make_fonts() {
    for (HFONT f : {body_, heading_, small_})
        if (f) DeleteObject(f);
    auto font = [&](int size, int weight, const wchar_t* face) {
        return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    };
    body_ = font(14, FW_NORMAL, L"Segoe UI Variable Text");
    heading_ = font(18, FW_SEMIBOLD, L"Segoe UI Variable Display");
    small_ = font(12, FW_NORMAL, L"Segoe UI Variable Text");
    EnumChildWindows(
        window_,
        [](HWND child, LPARAM self) {
            auto* w = reinterpret_cast<SettingsWindow*>(self);
            const int id = GetDlgCtrlID(child);
            const HFONT f = id == id_windows_heading || id == id_activity_heading ? w->heading_
                            : (id == id_description || id == id_version || id == id_policy) ? w->small_
                                                                                             : w->body_;
            SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(f), FALSE);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(this));
    for (HWND combo : {module_, wait_}) {
        SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), px(24));
        SendMessageW(combo, CB_SETITEMHEIGHT, 0, px(24));
    }
    for (auto& row : rows_)
        if (row.option->kind == FV_OPTION_CHOICE) {
            SendMessageW(row.control, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), px(24));
            SendMessageW(row.control, CB_SETITEMHEIGHT, 0, px(24));
        } else {
            SendMessageW(row.control, TBM_SETTHUMBLENGTH, px(20), 0);
        }
}

void SettingsWindow::apply_theme() {
    const bool dark = theme_ == ThemeChoice::dark || (theme_ == ThemeChoice::system && system_prefers_dark());
    colors_ = palette_for(dark);
    for (HBRUSH b : {window_brush_, field_brush_})
        if (b) DeleteObject(b);
    window_brush_ = CreateSolidBrush(colors_.window);
    field_brush_ = CreateSolidBrush(colors_.field);
    theme_title_bar(window_, dark);
    theme_children();
    RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void SettingsWindow::theme_children() {
    const bool dark = colors_.dark;
    auto combo = [&](HWND c) {
        theme_control(c, dark, L"CFD");
        COMBOBOXINFO info{sizeof info};
        if (GetComboBoxInfo(c, &info) && info.hwndList) theme_control(info.hwndList, dark, L"Explorer");
    };
    combo(module_);
    combo(wait_);
    for (HWND b : {reset_, fullscreen_, use_, secure_, ok_, cancel_, apply_}) theme_control(b, dark, L"Explorer");
    for (auto& row : rows_)
        if (row.option->kind == FV_OPTION_CHOICE) combo(row.control);
}

void SettingsWindow::place(HWND control, int x, int y, int w, int h) {
    SetWindowPos(control, nullptr, px(x), px(y), px(w), px(h), SWP_NOZORDER | SWP_NOACTIVATE);
}

void SettingsWindow::layout() {
    place(header_, 0, 0, client_w, header_h);
    place(preview_, margin, top, preview_w, preview_h);
    place(fullscreen_, margin, top + preview_h + 14, 180, button_h);

    place(module_label_, right_x, top, right_w, 20);
    place(module_, right_x, top + 22, right_w, 300);
    place(description_, right_x, top + 64, right_w, 40);
    int y = options_y;
    for (auto& row : rows_) {
        if (row.option->kind == FV_OPTION_NUMBER) {
            place(row.label, right_x, y, right_w - 80, 20);
            place(row.value, right_x + right_w - 80, y, 80, 20);
            place(row.control, right_x - 6, y + 22, right_w + 12, 32);
        } else {
            place(row.label, right_x, y, right_w, 20);
            place(row.control, right_x, y + 22, right_w, 300);
        }
        y += row_h;
    }
    place(reset_, right_x, y + 6, 160, button_h);

    place(windows_heading_, margin, windows_y + 16, 400, 26);
    place(use_, margin, windows_y + 54, left_w, 24);
    place(wait_label_, margin, windows_y + 96, 56, 20);
    place(wait_, margin + 60, windows_y + 90, 100, 300);
    place(wait_unit_, margin + 172, windows_y + 96, 120, 20);
    place(secure_, margin, windows_y + 132, left_w, 24);
    place(policy_, margin, windows_y + 160, left_w, 20);
    place(activity_heading_, right_x, windows_y + 16, right_w, 26);
    place(activity_, right_x, windows_y + 54, right_w, footer_y - windows_y - 62);

    const int by = footer_y + 16;
    place(version_, margin, by + 7, 150, 20);
    place(link_, margin + 150, by + 4, 130, 24);
    place(apply_, client_w - margin - button_w, by, button_w, button_h);
    place(cancel_, client_w - margin - 2 * button_w - 8, by, button_w, button_h);
    place(ok_, client_w - margin - 3 * button_w - 16, by, button_w, button_h);
}

void SettingsWindow::fill_modules() {
    SendMessageW(module_, CB_RESETCONTENT, 0, 0);
    for (std::size_t i = 0; i < modules_.size(); ++i) {
        SendMessageW(module_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(modules_[i]->describe()->name).c_str()));
        if (modules_[i] == api_) SendMessageW(module_, CB_SETCURSEL, i, 0);
    }
}

void SettingsWindow::select_module(const fv_style_api* api) {
    if (!api || api == api_) return;
    api_ = api;
    settings::set_module_id(doc_, api->describe()->id);
    rotation_.start(api, rotation_minutes(settings::options_for(doc_, *api->describe())), GetTickCount() | 1u);
    build_rows();
    if (playing_) play(playing());
    set_dirty(true);
}

void SettingsWindow::play(const fv_style_api* api) {
    RECT r;
    GetClientRect(preview_, &r);
    renderer_.bake(*api->describe(), bake_scale(*api->describe(), r.bottom));
    player_.restart(api, settings::options_for(doc_, *api->describe()), 1950);
}

void SettingsWindow::build_rows() {
    for (auto& row : rows_)
        for (HWND c : {row.label, row.value, row.control})
            if (c) DestroyWindow(c);
    rows_.clear();
    const fv_style_info& info = *api_->describe();
    SetWindowTextW(description_, wide(info.description).c_str());
    HWND after = description_; // keeps the tab order: module, its options, then Reset
    auto follow = [&](HWND c) {
        SetWindowPos(c, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        after = c;
    };
    for (uint32_t i = 0; i < info.option_count; ++i) {
        OptionRow row;
        row.option = &info.options[i];
        const int id = id_option_base + static_cast<int>(i) * 3;
        row.label = make(WC_STATICW, wide(row.option->label).c_str(), SS_NOPREFIX, id);
        follow(row.label);
        if (row.option->kind == FV_OPTION_CHOICE) {
            row.choices = settings::split_choices(row.option->choices);
            row.control = make(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, id + 2);
            for (const auto& label : settings::split_choices(row.option->choice_labels))
                SendMessageW(row.control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(label).c_str()));
        } else {
            row.value = make(WC_STATICW, L"", SS_RIGHT | SS_NOPREFIX, id + 1);
            follow(row.value);
            row.control = make(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | TBS_FIXEDLENGTH | WS_TABSTOP, id + 2);
            row.steps = std::max(1, static_cast<int>(std::lround((row.option->max - row.option->min) / row.option->step)));
            SendMessageW(row.control, TBM_SETRANGEMIN, FALSE, 0);
            SendMessageW(row.control, TBM_SETRANGEMAX, FALSE, row.steps);
            SendMessageW(row.control, TBM_SETPAGESIZE, 0, std::max(1, row.steps / 10));
            SendMessageW(row.control, TBM_SETLINESIZE, 0, 1);
        }
        follow(row.control);
        rows_.push_back(std::move(row));
    }
    SetWindowPos(reset_, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    make_fonts();
    theme_children();
    for (auto& row : rows_) show_row(row);
    layout();
    InvalidateRect(window_, nullptr, TRUE);
}

void SettingsWindow::show_row(OptionRow& row) {
    const std::string text = settings::option_text(doc_, api_->describe()->id, *row.option);
    if (row.option->kind == FV_OPTION_CHOICE) {
        const auto it = std::find(row.choices.begin(), row.choices.end(), text);
        SendMessageW(row.control, CB_SETCURSEL, it == row.choices.end() ? 0 : it - row.choices.begin(), 0);
    } else {
        const float value = std::strtof(text.c_str(), nullptr);
        SendMessageW(row.control, TBM_SETPOS, TRUE, std::lround((value - row.option->min) / row.option->step));
        SetWindowTextW(row.value, wide(text).c_str());
        InvalidateRect(row.control, nullptr, TRUE);
    }
}

void SettingsWindow::option_changed(OptionRow& row) {
    std::string text;
    if (row.option->kind == FV_OPTION_CHOICE) {
        const LRESULT i = SendMessageW(row.control, CB_GETCURSEL, 0, 0);
        if (i < 0 || static_cast<size_t>(i) >= row.choices.size()) return;
        text = row.choices[static_cast<size_t>(i)];
    } else {
        const LRESULT pos = SendMessageW(row.control, TBM_GETPOS, 0, 0);
        text = settings::format_number(settings::snap(*row.option, row.option->min + static_cast<float>(pos) * row.option->step));
        SetWindowTextW(row.value, wide(text).c_str());
        InvalidateRect(row.control, nullptr, TRUE);
    }
    if (settings::option_text(doc_, api_->describe()->id, *row.option) == text) return;
    settings::set_option(doc_, api_->describe()->id, *row.option, text);
    if (rotation_.rotating()) rotation_.set_minutes(text.c_str());
    else if (playing_) player_.apply(row.option->key, text);
    set_dirty(true);
}

void SettingsWindow::reset_options() {
    for (auto& row : rows_) {
        const std::string text = settings::default_text(*row.option);
        settings::set_option(doc_, api_->describe()->id, *row.option, text);
        if (rotation_.rotating()) rotation_.set_minutes(text.c_str());
        else if (playing_) player_.apply(row.option->key, text);
        show_row(row);
    }
    set_dirty(true);
}

void SettingsWindow::fill_windows() {
    SendMessageW(use_, BM_SETCHECK, windows_.ours ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(secure_, BM_SETCHECK, windows_.secure ? BST_CHECKED : BST_UNCHECKED, 0);
    std::vector<UINT> choices(std::begin(wait_choices), std::end(wait_choices));
    if (std::find(choices.begin(), choices.end(), windows_.wait_minutes) == choices.end()) {
        choices.push_back(windows_.wait_minutes);
        std::sort(choices.begin(), choices.end());
    }
    SendMessageW(wait_, CB_RESETCONTENT, 0, 0);
    for (UINT m : choices) {
        const LRESULT i = SendMessageW(wait_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(std::to_wstring(m).c_str()));
        SendMessageW(wait_, CB_SETITEMDATA, i, m);
        if (m == windows_.wait_minutes) SendMessageW(wait_, CB_SETCURSEL, i, 0);
    }
    EnableWindow(use_, !windows_.saver_locked);
    EnableWindow(wait_, !windows_.wait_locked);
    EnableWindow(wait_label_, !windows_.wait_locked);
    EnableWindow(secure_, !windows_.secure_locked);
    ShowWindow(policy_, windows_.saver_locked || windows_.wait_locked || windows_.secure_locked ? SW_SHOW : SW_HIDE);
}

void SettingsWindow::set_dirty(bool dirty) {
    dirty_ = dirty;
    EnableWindow(apply_, dirty);
    InvalidateRect(apply_, nullptr, TRUE);
}

bool SettingsWindow::save() {
    if (!dirty_) return true;
    const std::string text = json::dump(doc_);
    const bool saved = text == saved_text_ || save_settings(doc_);
    if (saved) saved_text_ = text;
    const bool windows_ok = write_windows_saver(saved_windows_, windows_, program_);
    saved_windows_ = windows_ = read_windows_saver(program_);
    fill_windows();
    if (!saved || !windows_ok) {
        MessageBoxW(window_,
                    !saved ? L"Your settings could not be saved." : L"Windows did not accept every screen saver setting.",
                    L"Before Light Flying Vacuums", MB_OK | MB_ICONWARNING);
        return false;
    }
    set_dirty(false);
    return true;
}

void SettingsWindow::launch_fullscreen() {
    if (child_) return;
    // The choices on screen, saved or not.
    std::wstring command = L"\"" + program_ + L"\" /s /module " + wide(api_->describe()->id);
    for (const auto& [key, value] : settings::options_for(doc_, *api_->describe())) command += L" /set " + wide(key) + L"=" + wide(value);
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(program_.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        log_line(L"could not start the full-screen preview");
        return;
    }
    CloseHandle(pi.hThread);
    child_ = pi.hProcess; // the live preview rests until it ends
}

void SettingsWindow::start_preview() {
    RECT r;
    GetClientRect(preview_, &r);
    const fv_style_info& info = *playing()->describe();
    playing_ = renderer_.create() && renderer_.bake(info, bake_scale(info, r.bottom)) &&
               player_.start(renderer_, playing(), settings::options_for(doc_, info), preview_, static_cast<UINT>(std::max(1L, r.right)),
                             static_cast<UINT>(std::max(1L, r.bottom)), 1950);
    if (!playing_) log_line(L"the preview could not start");
    QueryPerformanceCounter(&last_);
}

// Shows the latest check at most once a second, and at once when the mode changes.
void SettingsWindow::show_activity() {
    QueryPerformanceCounter(&activity_at_);
    const std::wstring text = describe_activity(watch_.report());
    if (text == activity_text_) return;
    activity_text_ = text;
    SetWindowTextW(activity_, text.c_str());
}

void SettingsWindow::tick() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    const float dt = std::min(0.1f, static_cast<float>((now.QuadPart - last_.QuadPart) / static_cast<double>(freq_.QuadPart)));
    last_ = now;
    if (!playing_ || minimized_ || child_) return;
    if (lost_) {
        if ((now.QuadPart - lost_at_.QuadPart) < freq_.QuadPart) return; // try again each second
        lost_at_ = now;
        player_.detach(renderer_);
        renderer_.reset();
        RECT r;
        GetClientRect(preview_, &r);
        lost_ = !(renderer_.create() && renderer_.bake(*playing()->describe(), bake_scale(*playing()->describe(), r.bottom)) &&
                  player_.reattach(renderer_));
        return;
    }
    if (rotation_.update(dt)) play(rotation_.current());
    player_.step(renderer_, dt);
    if (!player_.present(renderer_)) {
        lost_ = true;
        lost_at_.QuadPart = 0;
    }
}

int SettingsWindow::run(float exit_after_seconds) {
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    LARGE_INTEGER due;
    due.QuadPart = -333333;
    SetWaitableTimer(timer, &due, 33, nullptr, nullptr, FALSE);
    LARGE_INTEGER start;
    QueryPerformanceCounter(&start);
    while (!done_) {
        HANDLE handles[2] = {timer, child_};
        const DWORD woke = MsgWaitForMultipleObjectsEx(child_ ? 2 : 1, handles, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG msg;
        while (!done_ && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                done_ = true;
                break;
            }
            if (!IsDialogMessageW(window_, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        if (done_) break;
        if (child_ && woke == WAIT_OBJECT_0 + 1) {
            CloseHandle(child_);
            child_ = nullptr;
            QueryPerformanceCounter(&last_);
        }
        if (woke == WAIT_OBJECT_0) {
            tick();
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            if (now.QuadPart - activity_at_.QuadPart >= freq_.QuadPart) show_activity();
        }
        if (exit_after_seconds > 0) {
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            if ((now.QuadPart - start.QuadPart) / static_cast<double>(freq_.QuadPart) >= exit_after_seconds) done_ = true;
        }
    }
    watch_.stop();
    CancelWaitableTimer(timer);
    CloseHandle(timer);
    if (child_) CloseHandle(child_);
    player_.stop(renderer_);
    if (IsWindow(window_)) DestroyWindow(window_);
    for (HFONT f : {body_, heading_, small_})
        if (f) DeleteObject(f);
    for (HBRUSH b : {window_brush_, field_brush_})
        if (b) DeleteObject(b);
    return 0;
}

LRESULT SettingsWindow::draw_checkbox(const NMCUSTOMDRAW& cd) {
    if (cd.dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
    HWND button = cd.hdr.hwndFrom;
    HDC dc = cd.hdc;
    RECT rc = cd.rc;
    FillRect(dc, &rc, window_brush_);
    const bool checked = SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool disabled = !IsWindowEnabled(button), hot = (cd.uItemState & CDIS_HOT) != 0,
               pressed = (cd.uItemState & CDIS_SELECTED) != 0;
    const int state = checked ? (disabled ? CBS_CHECKEDDISABLED : pressed ? CBS_CHECKEDPRESSED : hot ? CBS_CHECKEDHOT : CBS_CHECKEDNORMAL)
                              : (disabled ? CBS_UNCHECKEDDISABLED : pressed ? CBS_UNCHECKEDPRESSED : hot ? CBS_UNCHECKEDHOT : CBS_UNCHECKEDNORMAL);
    HTHEME theme = OpenThemeDataForDpi(button, L"Button", dpi_);
    SIZE box = {px(16), px(16)};
    if (theme) GetThemePartSize(theme, dc, BP_CHECKBOX, state, nullptr, TS_DRAW, &box);
    RECT br = {rc.left, rc.top + (rc.bottom - rc.top - box.cy) / 2, rc.left + box.cx, 0};
    br.bottom = br.top + box.cy;
    if (theme) DrawThemeBackground(theme, dc, BP_CHECKBOX, state, &br, nullptr);
    else DrawFrameControl(dc, &br, DFC_BUTTON, DFCS_BUTTONCHECK | (checked ? DFCS_CHECKED : 0));
    if (theme) CloseThemeData(theme);

    const std::wstring text = window_text(button);
    const LRESULT ui = SendMessageW(button, WM_QUERYUISTATE, 0, 0);
    const UINT format = DT_SINGLELINE | DT_LEFT | ((ui & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0);
    HGDIOBJ old = SelectObject(dc, body_);
    RECT measure = {0, 0, 0, 0};
    DrawTextW(dc, text.c_str(), -1, &measure, format | DT_CALCRECT);
    RECT tr = {br.right + px(8), rc.top + (rc.bottom - rc.top - measure.bottom) / 2, rc.right, 0};
    tr.bottom = tr.top + measure.bottom;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? colors_.subtle : colors_.text);
    DrawTextW(dc, text.c_str(), -1, &tr, format);
    if ((cd.uItemState & CDIS_FOCUS) && !(ui & UISF_HIDEFOCUS)) {
        RECT fr = {tr.left - px(2), tr.top, tr.left + measure.right + px(2), tr.bottom};
        SetTextColor(dc, colors_.text);
        DrawFocusRect(dc, &fr);
    }
    SelectObject(dc, old);
    return CDRF_SKIPDEFAULT;
}

// The dark button theme draws a disabled button like an enabled one: draw its face, and its text dimmed.
LRESULT SettingsWindow::draw_disabled_button(const NMCUSTOMDRAW& cd) {
    if (cd.dwDrawStage != CDDS_PREPAINT || !colors_.dark || IsWindowEnabled(cd.hdr.hwndFrom)) return CDRF_DODEFAULT;
    HWND button = cd.hdr.hwndFrom;
    HDC dc = cd.hdc;
    RECT rc = cd.rc;
    FillRect(dc, &rc, window_brush_);
    if (HTHEME theme = OpenThemeDataForDpi(button, L"Button", dpi_)) {
        DrawThemeBackground(theme, dc, BP_PUSHBUTTON, PBS_DISABLED, &rc, nullptr);
        CloseThemeData(theme);
    }
    const std::wstring text = window_text(button);
    const LRESULT ui = SendMessageW(button, WM_QUERYUISTATE, 0, 0);
    HGDIOBJ old = SelectObject(dc, body_);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0x78, 0x78, 0x78));
    DrawTextW(dc, text.c_str(), -1, &rc, DT_SINGLELINE | DT_CENTER | DT_VCENTER | ((ui & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0));
    SelectObject(dc, old);
    return CDRF_SKIPDEFAULT;
}

LRESULT SettingsWindow::draw_slider(const NMCUSTOMDRAW& cd) {
    if (cd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if (cd.dwDrawStage != CDDS_ITEMPREPAINT) return CDRF_DODEFAULT;
    if (cd.dwItemSpec != TBCD_CHANNEL) return CDRF_SKIPDEFAULT; // the thumb is drawn with the channel
    HWND slider = cd.hdr.hwndFrom;
    RECT client, channel, thumb;
    GetClientRect(slider, &client);
    SendMessageW(slider, TBM_GETCHANNELRECT, 0, reinterpret_cast<LPARAM>(&channel));
    SendMessageW(slider, TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&thumb));
    if (!dc_target_ && d2d_) {
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        d2d_->CreateDCRenderTarget(&props, &dc_target_);
    }
    if (!dc_target_ || FAILED(dc_target_->BindDC(cd.hdc, &client))) return CDRF_DODEFAULT;
    auto color = [](COLORREF c, float a = 1) {
        return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, a);
    };
    const bool disabled = !IsWindowEnabled(slider);
    const float cy = (thumb.top + thumb.bottom) / 2.0f, cx = (thumb.left + thumb.right) / 2.0f;
    const float left = static_cast<float>(channel.left), right = static_cast<float>(channel.right);
    const float r = static_cast<float>(px(10)), track = static_cast<float>(px(4));
    ID2D1DCRenderTarget* t = dc_target_.Get();
    t->BeginDraw();
    t->Clear(color(colors_.window));
    ComPtr<ID2D1SolidColorBrush> brush;
    t->CreateSolidColorBrush(color(colors_.dark ? RGB(0x9E, 0x9E, 0x9E) : RGB(0x8A, 0x8A, 0x8A)), &brush);
    t->FillRoundedRectangle({{left, cy - track / 2, right, cy + track / 2}, track / 2, track / 2}, brush.Get());
    brush->SetColor(color(disabled ? colors_.subtle : colors_.accent));
    t->FillRoundedRectangle({{left, cy - track / 2, cx, cy + track / 2}, track / 2, track / 2}, brush.Get());
    brush->SetColor(color(colors_.dark ? RGB(0x45, 0x45, 0x45) : RGB(0xFF, 0xFF, 0xFF)));
    t->FillEllipse(D2D1::Ellipse({cx, cy}, r, r), brush.Get());
    brush->SetColor(color(colors_.dark ? RGB(0x5A, 0x5A, 0x5A) : RGB(0xD6, 0xD6, 0xD6)));
    t->DrawEllipse(D2D1::Ellipse({cx, cy}, r - 0.5f, r - 0.5f), brush.Get(), 1);
    const bool hot = (cd.uItemState & CDIS_HOT) != 0, pressed = (cd.uItemState & CDIS_SELECTED) != 0;
    const float inner = static_cast<float>(px(pressed ? 4 : hot ? 7 : 5));
    brush->SetColor(color(disabled ? colors_.subtle : colors_.accent));
    t->FillEllipse(D2D1::Ellipse({cx, cy}, inner, inner), brush.Get());
    const LRESULT ui = SendMessageW(slider, WM_QUERYUISTATE, 0, 0);
    if (GetFocus() == slider && !(ui & UISF_HIDEFOCUS)) {
        brush->SetColor(color(colors_.text));
        t->DrawEllipse(D2D1::Ellipse({cx, cy}, r + px(3), r + px(3)), brush.Get(), 1.5f);
    }
    t->EndDraw();
    return CDRF_SKIPDEFAULT;
}

void SettingsWindow::draw_link(const DRAWITEMSTRUCT& item) {
    HDC dc = item.hDC;
    RECT rc = item.rcItem;
    FillRect(dc, &rc, window_brush_);
    HGDIOBJ old = SelectObject(dc, small_);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, colors_.accent);
    const std::wstring text = window_text(item.hwndItem);
    DrawTextW(dc, text.c_str(), -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    if (item.itemState & ODS_FOCUS) {
        RECT measure = rc;
        DrawTextW(dc, text.c_str(), -1, &measure, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_CALCRECT);
        const int h = measure.bottom - measure.top;
        RECT fr = {rc.left, rc.top + (rc.bottom - rc.top - h) / 2 - 1, measure.right + 2, 0};
        fr.bottom = fr.top + h + 2;
        if (!(SendMessageW(item.hwndItem, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) DrawFocusRect(dc, &fr);
    }
    SelectObject(dc, old);
}

LRESULT SettingsWindow::handle(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (!window_) window_ = window; // messages come before CreateWindowEx returns
    if (window != window_) return DefWindowProcW(window, message, wparam, lparam);
    switch (message) {
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(window_, &r);
        FillRect(reinterpret_cast<HDC>(wparam), &r, window_brush_);
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(window_, &ps);
        HBRUSH line = CreateSolidBrush(colors_.separator);
        for (int y : {windows_y, footer_y}) {
            RECT r = {px(margin), px(y), px(client_w - margin), px(y) + std::max(1, px(1))};
            FillRect(dc, &r, line);
        }
        RECT frame;
        GetWindowRect(preview_, &frame);
        MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&frame), 2);
        InflateRect(&frame, 1, 1);
        FrameRect(dc, &frame, line);
        DeleteObject(line);
        EndPaint(window_, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wparam);
        const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lparam));
        const bool quiet = id == id_description || id == id_version || id == id_policy || id == id_wait_unit ||
                           (id >= id_option_base && (id - id_option_base) % 3 == 1);
        const bool disabled = !IsWindowEnabled(reinterpret_cast<HWND>(lparam));
        SetTextColor(dc, quiet || disabled ? colors_.subtle : colors_.text);
        SetBkColor(dc, colors_.window);
        return reinterpret_cast<LRESULT>(window_brush_);
    }
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetTextColor(dc, colors_.text);
        SetBkColor(dc, colors_.field);
        return reinterpret_cast<LRESULT>(field_brush_);
    }
    case WM_NOTIFY: {
        const auto* hdr = reinterpret_cast<const NMHDR*>(lparam);
        if (hdr->code == NM_CUSTOMDRAW) {
            const auto& cd = *reinterpret_cast<const NMCUSTOMDRAW*>(lparam);
            if (hdr->hwndFrom == use_ || hdr->hwndFrom == secure_) return draw_checkbox(cd);
            if (hdr->hwndFrom == apply_ || hdr->hwndFrom == ok_ || hdr->hwndFrom == cancel_ || hdr->hwndFrom == reset_ ||
                hdr->hwndFrom == fullscreen_)
                return draw_disabled_button(cd);
            for (auto& row : rows_)
                if (row.control == hdr->hwndFrom && row.option->kind == FV_OPTION_NUMBER) return draw_slider(cd);
        }
        break;
    }
    case WM_DRAWITEM:
        if (wparam == id_link) {
            draw_link(*reinterpret_cast<const DRAWITEMSTRUCT*>(lparam));
            return TRUE;
        }
        break;
    case WM_SETCURSOR:
        if (reinterpret_cast<HWND>(wparam) == link_) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_HSCROLL:
        for (auto& row : rows_)
            if (row.control == reinterpret_cast<HWND>(lparam)) option_changed(row);
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wparam), code = HIWORD(wparam);
        if (id == id_module && code == CBN_SELCHANGE) {
            const LRESULT i = SendMessageW(module_, CB_GETCURSEL, 0, 0);
            if (i >= 0 && static_cast<size_t>(i) < modules_.size()) select_module(modules_[static_cast<size_t>(i)]);
        } else if (id >= id_option_base && code == CBN_SELCHANGE) {
            for (auto& row : rows_)
                if (row.control == reinterpret_cast<HWND>(lparam)) option_changed(row);
        } else if (id == id_reset) {
            reset_options();
        } else if (id == id_fullscreen) {
            launch_fullscreen();
        } else if (id == id_use && code == BN_CLICKED) {
            windows_.ours = SendMessageW(use_, BM_GETCHECK, 0, 0) == BST_CHECKED;
            set_dirty(true);
        } else if (id == id_secure && code == BN_CLICKED) {
            windows_.secure = SendMessageW(secure_, BM_GETCHECK, 0, 0) == BST_CHECKED;
            set_dirty(true);
        } else if (id == id_wait && code == CBN_SELCHANGE) {
            const LRESULT i = SendMessageW(wait_, CB_GETCURSEL, 0, 0);
            if (i >= 0) windows_.wait_minutes = static_cast<UINT>(SendMessageW(wait_, CB_GETITEMDATA, i, 0));
            set_dirty(true);
        } else if (id == id_link) {
            ShellExecuteW(window_, L"open", repo_url, nullptr, nullptr, SW_SHOWNORMAL);
        } else if (id == id_apply) {
            save();
        } else if (id == IDOK) {
            if (save()) done_ = true;
        } else if (id == IDCANCEL) {
            done_ = true;
        }
        return 0;
    }
    case activity_message:
        show_activity();
        return 0;
    case DM_GETDEFID:
        return MAKELRESULT(IDOK, DC_HASDEFID);
    case WM_SIZE:
        minimized_ = wparam == SIZE_MINIMIZED;
        return 0;
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wparam);
        const RECT* r = reinterpret_cast<const RECT*>(lparam);
        SetWindowPos(window_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        make_fonts();
        layout();
        InvalidateRect(window_, nullptr, TRUE);
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (theme_ == ThemeChoice::system && lparam && lstrcmpiW(reinterpret_cast<const wchar_t*>(lparam), L"ImmersiveColorSet") == 0)
            apply_theme();
        break;
    case WM_CLOSE:
        done_ = true;
        return 0;
    }
    return DefWindowProcW(window_, message, wparam, lparam);
}

} // namespace

int run_settings(const SaverCommand& command) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    const ThemeChoice theme = command.theme == L"dark"    ? ThemeChoice::dark
                              : command.theme == L"light" ? ThemeChoice::light
                                                          : ThemeChoice::system;
    theme_init(theme);
    int result = 2;
    {
        auto window = std::make_unique<SettingsWindow>();
        g_settings = window.get();
        if (window->create(reinterpret_cast<HWND>(command.parent), theme, command.rules_path)) result = window->run(command.exit_after_seconds);
        g_settings = nullptr;
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}

} // namespace fv::win
