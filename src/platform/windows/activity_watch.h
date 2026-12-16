// Watches the activity rules (core/activity.h) on Windows: reads the rules file, answers the rules from the file
// system and Task Scheduler (read only), and checks again every 10 seconds on a thread-pool timer, so a slow check
// never holds up a frame.
#pragma once

#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "core/activity.h"

namespace fv::win {

// %LOCALAPPDATA%\FlyingVacuums\activity-rules.json
std::wstring activity_rules_path();

// What the last check found, for the log, the settings window and (later) the host.
struct ActivityReport {
    bool checked = false;               // false until the first check is done
    activity::Mode mode = activity::Mode::full;
    std::string reason;                 // the matching rule, "<rule> (held)", or empty
    bool have_rules_file = false;
    std::vector<std::string> problems;  // from reading the rules file
    struct Line {
        std::string name;
        activity::Answer answer = activity::Answer::no;
        std::string note;
    };
    std::vector<Line> rules;
};

// One check now, with no hold: for the settings window.
ActivityReport check_activity_now(const std::wstring& rules_path);

class ActivityWatch {
public:
    ~ActivityWatch() { stop(); }

    // Checks at once and then every 10 seconds. When the mode changes, posts `message` to `window` (wParam: the new
    // activity::Mode). Returns false if the timer could not be made.
    bool start(const std::wstring& rules_path, HWND window, UINT message);
    void stop();

    ActivityReport report() const;

private:
    static void CALLBACK tick(PTP_CALLBACK_INSTANCE, void* self, PTP_TIMER);
    void run();

    std::wstring path_;
    HWND window_ = nullptr;
    UINT message_ = 0;
    PTP_TIMER timer_ = nullptr;
    std::atomic<bool> stopping_{false};
    activity::Monitor monitor_; // touched only by the timer's callbacks, which never overlap
    std::string last_problems_;
    mutable std::mutex lock_;
    ActivityReport report_;
};

} // namespace fv::win
