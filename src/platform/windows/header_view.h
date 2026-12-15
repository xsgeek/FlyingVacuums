// The banner across the top of the settings window, drawn with Direct2D: a night sky with 1950s starbursts and an
// atom, the app icon, the name in chrome, and a tartan edge. It looks the same in light and dark.
#pragma once

#include <windows.h>

namespace fv::win {

// Registers the window class (once) and makes the banner as a child of parent.
HWND create_header_view(HWND parent, int id);

} // namespace fv::win
