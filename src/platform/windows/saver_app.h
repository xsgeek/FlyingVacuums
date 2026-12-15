// Runs the screen saver: its windows (one per monitor, the Settings preview, or a development window), the frame
// loop, input, and the off-screen snapshot.
#pragma once

#include "command_line.h"

namespace fv::win {

int run_saver(const SaverCommand& command);

} // namespace fv::win
