// How Windows starts a screen saver, read from its command line.
#pragma once

#include <cstdint>

namespace fv::win {

enum class SaverMode {
    Configure, // "/c" or "/c:<hwnd>", and no switch at all (double-clicked in Explorer)
    Fullscreen, // "/s"
    Preview,    // "/p <hwnd>" or "/p:<hwnd>": draw inside the Settings preview window
};

struct SaverCommand {
    SaverMode mode = SaverMode::Configure;
    std::uintptr_t parent = 0; // the window handle for Preview and Configure, 0 if none
};

// Accepts "/s", "-s", "/S", "/p 1234", "/p:1234", "/c", "/c:1234". Anything unknown means Configure.
SaverCommand parse_command_line(const wchar_t* command_line);

} // namespace fv::win
