// How Windows starts a screen saver, read from its command line.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace fv::win {

enum class SaverMode {
    Configure,  // "/c" or "/c:<hwnd>", and no switch at all (double-clicked in Explorer)
    Fullscreen, // "/s"
    Preview,    // "/p <hwnd>" or "/p:<hwnd>": draw inside the Settings preview window
    Windowed,   // "/w": a normal window, for development
    Snapshot,   // "/snapshot <file.png> [seconds]": draw one frame off screen and save it
    Install,    // "/install [/set-default] [/quiet]": install for this user
    Uninstall,  // "/uninstall [/quiet]"
    ListModules, // "/list-modules": print the modules and their options as JSON, for the host
    TestScene,   // "/test-scene <folder> [<file.png>]": check a scene, play it off screen, print a report as JSON
    PreviewScene, // "/preview-scene <folder>": play a scene in a window with Approve and Reject (exit code 10 or 11)
};

struct SaverCommand {
    SaverMode mode = SaverMode::Configure;
    std::uintptr_t parent = 0;       // the window handle for Preview and Configure, 0 if none
    float exit_after_seconds = 0;    // "/exit-after <seconds>": stop by itself (testing); 0 means never
    std::wstring module;             // "/module <id>": which Saver Style Module to run; empty means the default
    std::vector<std::pair<std::wstring, std::wstring>> options; // "/set key=value", any number of times
    float lose_device_after_seconds = 0; // "/lose-device <seconds>": act as if the GPU reset then (testing)
    std::wstring log_path;           // "/log <file>": also write the timing log to this file (rest of the line)
    std::wstring snapshot_path;      // for Snapshot
    float snapshot_seconds = 3;      // how much flight to simulate before the snapshot
    bool quiet = false;              // "/quiet": install or uninstall with no questions or messages
    bool set_default = false;        // "/set-default": after installing, make it the screen saver
    std::wstring theme;              // "/theme light" or "/theme dark": the settings window's look (testing); empty follows Windows
    std::wstring rules_path;         // "/rules <file>": use these activity rules (also outside /s); empty means the usual file
    std::wstring forced_mode;        // "/mode full|low|black": draw in that mode and ignore the activity rules
    float forced_minutes = 0;        // "/for <minutes>": /mode lasts that long, then the rules decide; 0 means always
    std::wstring scene_folder;       // for TestScene and PreviewScene
};

// Accepts "/s", "-s", "/S", "/p 1234", "/p:1234", "/c", "/c:1234", "/w", "/snapshot out.png 2.5", "/install", "/uninstall", and after the
// mode "/module starfield", "/set speed=2", "/exit-after 10", "/lose-device 5", "/theme dark", "/rules <file>",
// "/mode black", "/for 30" and "/log <file>". "/list-modules" prints the modules; "/test-scene" and
// "/preview-scene" take a scene's folder. Anything unknown means Configure.
SaverCommand parse_command_line(const wchar_t* command_line);

} // namespace fv::win
