// Before Light Flying Vacuums: the Windows screen-saver program (.scr).

#include <windows.h>

#include "command_line.h"
#include "core/version.h"
#include "log.h"
#include "saver_app.h"

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR command_line, _In_ int) {
    const fv::win::SaverCommand command = fv::win::parse_command_line(command_line);
    fv::win::log_open(command.log_path);

    if (command.mode == fv::win::SaverMode::Configure) {
        MessageBoxW(reinterpret_cast<HWND>(command.parent),
                    L"Before Light Flying Vacuums is still being built. Settings will come in a later version.",
                    L"Before Light Flying Vacuums", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    return fv::win::run_saver(command);
}
