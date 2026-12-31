// Before Light Flying Vacuums: the Windows screen-saver program (.scr).

#include <windows.h>

#include "command_line.h"
#include "install.h"
#include "core/version.h"
#include "log.h"
#include "saver_app.h"
#include "scene_library.h"
#include "settings_window.h"
#include "styles/registry.h"

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR command_line, _In_ int) {
    const fv::win::SaverCommand command = fv::win::parse_command_line(command_line);
    fv::win::log_open(command.log_path);

    using fv::win::SaverMode;
    if (command.mode == SaverMode::Install) return fv::win::run_install(command);
    if (command.mode == SaverMode::Uninstall) return fv::win::run_uninstall(command);
    // Approved scenes join the module list. A scene being tested or previewed is loaded on its own.
    if (command.mode == SaverMode::TestScene) return fv::win::run_test_scene(command);
    if (command.mode != SaverMode::PreviewScene) {
        fv::win::load_installed_scenes();
        if (!fv::styles::default_style()) return 1; // not one module could be read: there is nothing to show
    }
    if (command.mode == SaverMode::Configure) return fv::win::run_settings(command);
    if (command.mode == fv::win::SaverMode::ListModules) return fv::win::run_list_modules();
    return fv::win::run_saver(command);
}
