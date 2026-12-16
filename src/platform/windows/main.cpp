// Before Light Flying Vacuums: the Windows screen-saver program (.scr).

#include <windows.h>

#include "command_line.h"
#include "install.h"
#include "core/version.h"
#include "log.h"
#include "saver_app.h"
#include "settings_window.h"

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR command_line, _In_ int) {
    const fv::win::SaverCommand command = fv::win::parse_command_line(command_line);
    fv::win::log_open(command.log_path);

    if (command.mode == fv::win::SaverMode::Configure) return fv::win::run_settings(command);
    if (command.mode == fv::win::SaverMode::Install) return fv::win::run_install(command);
    if (command.mode == fv::win::SaverMode::Uninstall) return fv::win::run_uninstall(command);
    if (command.mode == fv::win::SaverMode::ListModules) return fv::win::run_list_modules();
    return fv::win::run_saver(command);
}
