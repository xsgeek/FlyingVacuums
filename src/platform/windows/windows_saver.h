// Windows' own screen-saver settings for the signed-in user: which saver, the wait, and whether to sign in again on
// resume. A group policy may set any of them; those are shown but not changed.
#pragma once

#include <windows.h>

#include <string>

namespace fv::win {

struct WindowsSaver {
    bool ours = false;         // this .scr is the chosen screen saver
    UINT wait_minutes = 10;
    bool secure = false;       // on resume, show the sign-in screen
    bool saver_locked = false; // set by a policy
    bool wait_locked = false;
    bool secure_locked = false;
};

std::wstring this_program_path();
// The .scr to name in Windows' screen-saver setting: this program, or, when it runs under another name (the Start menu
// entry runs a FlyingVacuums.exe copy), the .scr beside it. Windows lists and starts only .scr files.
std::wstring saver_program_path();
// True when the two paths name the same file (long or short form, any case).
bool same_file_path(const std::wstring& a, const std::wstring& b);

WindowsSaver read_windows_saver(const std::wstring& program);
// Changes only what differs from `before` and is not locked. Returns false if Windows refused a change.
bool write_windows_saver(const WindowsSaver& before, const WindowsSaver& after, const std::wstring& program);
// If `program` is the chosen saver, chooses none. Used when uninstalling.
void stop_being_the_saver(const std::wstring& program);

} // namespace fv::win
