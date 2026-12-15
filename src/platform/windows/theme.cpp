#include "theme.h"

#include <dwmapi.h>
#include <uxtheme.h>

#include <string>

namespace fv::win {
namespace {

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
constexpr DWORD backdrop_main_window = 2; // DWMSBT_MAINWINDOW: Mica

// uxtheme exports these by number only. They are what Windows' own Win32 apps use for dark controls; they are
// looked up at run time, and only on builds where the numbers are known to mean these functions.
enum class AppMode { normal = 0, allow_dark = 1, force_dark = 2, force_light = 3 };
using SetPreferredAppModeFn = AppMode(WINAPI*)(AppMode);
using AllowDarkModeForWindowFn = BOOL(WINAPI*)(HWND, BOOL);
using RefreshImmersiveColorPolicyStateFn = void(WINAPI*)();

AllowDarkModeForWindowFn g_allow_dark_for_window = nullptr;
bool g_dark_controls = false; // the dark control themes are there

DWORD windows_build() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW v{sizeof v};
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
        if (auto get = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))) get(&v);
    return v.dwBuildNumber;
}

} // namespace

Palette palette_for(bool dark) {
    // Windows 11 (Fluent) surfaces and text, with the tartan red as the accent.
    if (dark) return {true, RGB(0x20, 0x20, 0x20), RGB(0xFF, 0xFF, 0xFF), RGB(0xC5, 0xC5, 0xC5), RGB(0x3A, 0x3A, 0x3A),
                      RGB(0x2D, 0x2D, 0x2D), RGB(0xEE, 0x6E, 0x72), RGB(0x1A, 0x1A, 0x1A)};
    return {false, RGB(0xF3, 0xF3, 0xF3), RGB(0x1A, 0x1A, 0x1A), RGB(0x5C, 0x5C, 0x5C), RGB(0xE0, 0xE0, 0xE0),
            RGB(0xFF, 0xFF, 0xFF), RGB(0xB3, 0x26, 0x2B), RGB(0xFF, 0xFF, 0xFF)};
}

bool system_prefers_dark() {
    DWORD light = 1, size = sizeof light;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) != ERROR_SUCCESS)
        return false;
    return light == 0;
}

void theme_init(ThemeChoice choice) {
    if (windows_build() < 18362) return; // Windows 10 1903 and later
    HMODULE uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!uxtheme) return;
    auto set_mode = reinterpret_cast<SetPreferredAppModeFn>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
    auto refresh = reinterpret_cast<RefreshImmersiveColorPolicyStateFn>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(104)));
    g_allow_dark_for_window = reinterpret_cast<AllowDarkModeForWindowFn>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(133)));
    if (!set_mode || !g_allow_dark_for_window) {
        g_allow_dark_for_window = nullptr;
        return;
    }
    set_mode(choice == ThemeChoice::dark ? AppMode::force_dark
             : choice == ThemeChoice::light ? AppMode::force_light
                                            : AppMode::allow_dark);
    if (refresh) refresh();
    g_dark_controls = true;
}

void theme_title_bar(HWND window, bool dark) {
    const BOOL on = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &on, sizeof on);
    DwmSetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop_main_window, sizeof backdrop_main_window);
}

void theme_control(HWND control, bool dark, const wchar_t* kind) {
    const bool use_dark = dark && g_dark_controls;
    if (g_allow_dark_for_window) g_allow_dark_for_window(control, use_dark ? TRUE : FALSE);
    const std::wstring name = std::wstring(use_dark ? L"DarkMode_" : L"") + kind;
    SetWindowTheme(control, name.c_str(), nullptr);
    SendMessageW(control, WM_THEMECHANGED, 0, 0);
}

} // namespace fv::win
