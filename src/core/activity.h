// Activity rules: when other work is running (a benchmark, a build), the saver goes quiet. Portable C++20, no OS
// headers, no file I/O: the platform reads the rules file and answers the questions a rule asks (does this file
// exist, what does it hold, is a task running), through Probe.
//
//   { "quietMode": "black", "holdMinutes": 10, "onError": "animate",
//     "rules": [ { "name": "build running", "type": "fileExists", "path": "C:\\state\\busy.flag" }, ... ] }
//
// Rule types:
//   fileExists       path exists.
//   jsonEquals       the JSON file at path has field (dots for nested fields: "a.b") equal to value.
//   futureTimestamp  the file at path holds an ISO 8601 time that is still ahead. Without a zone it is local time.
//   taskRunning      a scheduled task in folder whose name contains nameContains (any case) is running.
//
// A rule that can't be checked (unreadable JSON, a Task Scheduler error) counts as not matching; any rule that does
// match still makes the saver go quiet. While any rule matches, and for holdMinutes after the last match clears, the
// saver drops to quietMode (low or black). Keys this program does not know are kept, so a settings window can edit
// the rules and write them back.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "json.h"

namespace fv::activity {

enum class Mode { full, low, black };
const char* mode_name(Mode mode); // "full", "low", "black"
bool parse_mode(const std::string& text, Mode& mode);

enum class RuleType { file_exists, json_equals, future_timestamp, task_running };

struct Rule {
    std::string name;
    RuleType type = RuleType::file_exists;
    std::string path;          // fileExists, jsonEquals, futureTimestamp
    std::string field;         // jsonEquals
    json::Value value;         // jsonEquals
    std::string folder;        // taskRunning, e.g. "\\Example\\"
    std::string name_contains; // taskRunning
    json::Value source;        // the rule as it was read, with any keys this program does not know
};

struct Rules {
    Mode quiet = Mode::black;
    int hold_minutes = 10;
    std::vector<Rule> rules;
    std::vector<std::string> problems; // what was skipped while reading, for the log and the settings window
};

// Reads the rules from a parsed file. Rules that are incomplete are skipped and named in problems.
Rules read_rules(const json::Value& doc);
// Writes the rules back into doc, keeping keys it does not know (top level and in each rule).
void write_rules(json::Value& doc, const Rules& rules);

// A time of day on the calendar, counted in seconds from 1970-01-01 00:00 in the same zone.
int64_t civil_seconds(int year, int month, int day, int hour, int minute, int second);
// Reads "2026-12-13", "2026-12-13T07:00", "2026-12-13T07:00:00.5", "... Z" or "... +01:00". Sets utc when the text
// names a zone (then seconds is UTC). Returns false if it is not such a time.
bool parse_iso_time(const std::string& text, int64_t& seconds, bool& utc);

enum class Answer { no, yes, unknown };

// The platform's side: reads files and asks the system. Paths are as written in the rules (UTF-8).
struct Probe {
    virtual ~Probe() = default;
    virtual Answer file_exists(const std::string& path) = 0;
    // The file's text as UTF-8. no: the file is not there; unknown: it is there but could not be read.
    virtual Answer read_text(const std::string& path, std::string& text) = 0;
    virtual Answer task_running(const std::string& folder, const std::string& name_contains) = 0;
    virtual int64_t now_local() = 0; // civil_seconds of the local time now
    virtual int64_t now_utc() = 0;   // civil_seconds of UTC now
};

struct RuleResult {
    Answer answer = Answer::no;
    std::string note; // why, in a few words, when it is not a plain no
};

struct Check {
    std::vector<RuleResult> results; // one per rule, in order
    int matched = -1;                // the first rule that matched, or -1
};

Check check(const Rules& rules, Probe& probe);

// Remembers the last match, so the quiet mode lasts holdMinutes after the rules clear.
class Monitor {
public:
    // seconds: any clock that only moves forward. Returns the mode to use now.
    Mode update(const Rules& rules, const Check& check, double seconds);
    Mode mode() const { return mode_; }
    // Why: "" when full, otherwise the rule's name, or "<name> (held)" during the hold.
    const std::string& reason() const { return reason_; }

private:
    Mode mode_ = Mode::full;
    std::string reason_;
    std::string last_rule_;
    double last_match_ = 0;
    bool matched_once_ = false;
};

} // namespace fv::activity
