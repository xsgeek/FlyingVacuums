// Light and dark for the settings window. The title bar uses documented DWM attributes. The standard controls use
// the dark theme names that Windows' own apps use (DarkMode_Explorer, DarkMode_CFD); where those are missing,
// everything stays light.
#pragma once

#include <windows.h>

namespace fv::win {

enum class ThemeChoice { system, light, dark };

struct Palette {
    bool dark = false;
    COLORREF window, text, subtle, separator, field, accent, accent_text;
};

Palette palette_for(bool dark);
bool system_prefers_dark(); // Windows' "app mode"

// Call once before making windows. forced: /theme light or dark, for testing both without changing Windows.
void theme_init(ThemeChoice choice);
// The title bar: dark or light, with the Mica backdrop on Windows 11.
void theme_title_bar(HWND window, bool dark);
// One standard control. kind: L"Explorer" (buttons, checkboxes, scroll bars, lists) or L"CFD" (combo boxes, edits).
void theme_control(HWND control, bool dark, const wchar_t* kind);

} // namespace fv::win
