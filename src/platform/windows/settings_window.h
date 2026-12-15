// The settings window ("/c"): the module and its options with a live preview, a full-screen preview, and Windows'
// own screen-saver timing. Saved to settings.json and to Windows on OK or Apply.
#pragma once

#include "command_line.h"

namespace fv::win {

int run_settings(const SaverCommand& command);

} // namespace fv::win
