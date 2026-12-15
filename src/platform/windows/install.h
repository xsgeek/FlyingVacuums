// Installing for the signed-in user only (no admin rights, ever): "/install [/set-default] [/quiet]" and
// "/uninstall [/quiet]". Every way of shipping (the scripts, a setup program, winget, the Store) calls these, so
// what gets installed is decided here, once.
#pragma once

#include <string>

#include "command_line.h"

namespace fv::win {

std::wstring install_folder(); // %LOCALAPPDATA%\Programs\FlyingVacuums
int run_install(const SaverCommand& command);
int run_uninstall(const SaverCommand& command);

} // namespace fv::win
