// Runs the screen saver: its windows (one per monitor, the Settings preview, or a development window), the frame
// loop, input, and the off-screen snapshot.
#pragma once

#include "command_line.h"

namespace fv::win {

int run_saver(const SaverCommand& command);

// "/list-modules": writes the modules and their options as JSON to standard output.
int run_list_modules();

// "/test-scene <folder> [<file.png>]": checks a scene, plays a minute of it off screen, draws it once, and writes a
// report as JSON to standard output. 0 if it is sound, 1 if not.
int run_test_scene(const SaverCommand& command);

// The exit codes of "/preview-scene": the person chose Approve, or Reject (or closed the window).
inline constexpr int preview_approved = 10;
inline constexpr int preview_rejected = 11;

} // namespace fv::win
