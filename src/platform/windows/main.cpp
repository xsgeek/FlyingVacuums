// Before Light Flying Vacuums: the Windows screen-saver program (.scr).
// F0: reads the command line only. Drawing comes in F2.

#include <windows.h>

#include "command_line.h"
#include "core/version.h"

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR command_line, _In_ int) {
    const fv::win::SaverCommand command = fv::win::parse_command_line(command_line);

    switch (command.mode) {
    case fv::win::SaverMode::Configure:
        MessageBoxW(reinterpret_cast<HWND>(command.parent),
                    L"Before Light Flying Vacuums is still being built. Settings will come in a later version.",
                    L"Before Light Flying Vacuums", MB_OK | MB_ICONINFORMATION);
        return 0;
    case fv::win::SaverMode::Fullscreen:
    case fv::win::SaverMode::Preview:
        return 0;
    }
    return 0;
}
