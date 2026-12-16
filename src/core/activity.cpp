#include "activity.h"

#include <cctype>
#include <cmath>

namespace fv::activity {
namespace {

struct TypeName {
    RuleType type;
    const char* name;
};
constexpr TypeName type_names[] = {
    {RuleType::file_exists, "fileExists"},
    {RuleType::json_equals, "jsonEquals"},
    {RuleType::future_timestamp, "futureTimestamp"},
    {RuleType::task_running, "taskRunning"},
};

const char* type_name(RuleType type) {
    for (const TypeName& t : type_names)
        if (t.type == type) return t.name;
    return "";
}

std::string text_of(const json::Value& object, const char* key) {
    const json::Value* v = object.find(key);
    return v && v->kind == json::Value::Kind::string ? v->text : std::string();
}

bool same(const json::Value& a, const json::Value& b) {
    using Kind = json::Value::Kind;
    if (a.kind != b.kind) return false;
    switch (a.kind) {
    case Kind::null: return true;
    case Kind::boolean: return a.boolean == b.boolean;
    case Kind::number: return a.number == b.number;
    case Kind::string: return a.text == b.text;
    case Kind::array:
        if (a.items.size() != b.items.size()) return false;
        for (size_t i = 0; i < a.items.size(); ++i)
            if (!same(a.items[i], b.items[i])) return false;
        return true;
    case Kind::object:
        if (a.members.size() != b.members.size()) return false;
        for (const auto& [key, value] : a.members) {
            const json::Value* other = b.find(key);
            if (!other || !same(value, *other)) return false;
        }
        return true;
    }
    return false;
}

// "a.b.c" inside a parsed file; nullptr if any step is missing.
const json::Value* field_of(const json::Value& doc, const std::string& field) {
    const json::Value* at = &doc;
    size_t start = 0;
    for (;;) {
        const size_t dot = field.find('.', start);
        at = at->find(field.substr(start, dot == std::string::npos ? std::string::npos : dot - start));
        if (!at || dot == std::string::npos) return at;
        start = dot + 1;
    }
}

// Without a byte-order mark and the spaces and line breaks around it.
std::string trimmed(const std::string& text) {
    size_t begin = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

bool digits(const std::string& s, size_t at, size_t count, int& value) {
    if (at + count > s.size()) return false;
    value = 0;
    for (size_t i = at; i < at + count; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        value = value * 10 + (s[i] - '0');
    }
    return true;
}

int days_in_month(int year, int month) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : days[month - 1];
}

} // namespace

const char* mode_name(Mode mode) {
    switch (mode) {
    case Mode::low: return "low";
    case Mode::black: return "black";
    default: return "full";
    }
}

bool parse_mode(const std::string& text, Mode& mode) {
    if (text == "full") mode = Mode::full;
    else if (text == "low") mode = Mode::low;
    else if (text == "black") mode = Mode::black;
    else return false;
    return true;
}

Rules read_rules(const json::Value& doc) {
    Rules rules;
    if (!doc.is_object()) {
        rules.problems.push_back("the rules file is not a JSON object");
        return rules;
    }
    if (const json::Value* quiet = doc.find("quietMode")) {
        Mode mode = Mode::black;
        if (quiet->kind == json::Value::Kind::string && parse_mode(quiet->text, mode) && mode != Mode::full)
            rules.quiet = mode;
        else
            rules.problems.push_back("quietMode must be \"low\" or \"black\"; using black");
    }
    if (const json::Value* hold = doc.find("holdMinutes")) {
        if (hold->kind == json::Value::Kind::number && hold->number >= 0 && hold->number <= 1440)
            rules.hold_minutes = static_cast<int>(std::lround(hold->number));
        else
            rules.problems.push_back("holdMinutes must be a number from 0 to 1440; using 10");
    }
    const json::Value* list = doc.find("rules");
    if (!list) return rules;
    if (list->kind != json::Value::Kind::array) {
        rules.problems.push_back("rules must be a list");
        return rules;
    }
    for (size_t i = 0; i < list->items.size(); ++i) {
        const json::Value& item = list->items[i];
        Rule rule;
        rule.source = item;
        rule.name = text_of(item, "name");
        if (rule.name.empty()) rule.name = "rule " + std::to_string(i + 1);
        if (!item.is_object()) {
            rules.problems.push_back(rule.name + ": not an object");
            continue;
        }
        const std::string type = text_of(item, "type");
        bool known = false;
        for (const TypeName& t : type_names)
            if (type == t.name) {
                rule.type = t.type;
                known = true;
            }
        if (!known) {
            rules.problems.push_back(rule.name + ": unknown type \"" + type + "\"");
            continue;
        }
        rule.path = text_of(item, "path");
        rule.field = text_of(item, "field");
        rule.folder = text_of(item, "folder");
        rule.name_contains = text_of(item, "nameContains");
        if (const json::Value* value = item.find("value")) rule.value = *value;
        std::string missing;
        if (rule.type != RuleType::task_running && rule.path.empty()) missing = "path";
        else if (rule.type == RuleType::json_equals && rule.field.empty()) missing = "field";
        else if (rule.type == RuleType::json_equals && !item.find("value")) missing = "value";
        else if (rule.type == RuleType::task_running && rule.name_contains.empty()) missing = "nameContains";
        if (!missing.empty()) {
            rules.problems.push_back(rule.name + ": needs " + missing);
            continue;
        }
        if (rule.type == RuleType::task_running && rule.folder.empty()) rule.folder = "\\";
        rules.rules.push_back(std::move(rule));
    }
    return rules;
}

void write_rules(json::Value& doc, const Rules& rules) {
    if (!doc.is_object()) doc = json::Value::object();
    doc.at("quietMode") = json::Value::of(std::string(mode_name(rules.quiet)));
    doc.at("holdMinutes") = json::Value::of(static_cast<double>(rules.hold_minutes));
    json::Value list;
    list.kind = json::Value::Kind::array;
    for (const Rule& rule : rules.rules) {
        json::Value item = rule.source.is_object() ? rule.source : json::Value::object();
        item.at("name") = json::Value::of(rule.name);
        item.at("type") = json::Value::of(std::string(type_name(rule.type)));
        if (rule.type == RuleType::task_running) {
            item.at("folder") = json::Value::of(rule.folder);
            item.at("nameContains") = json::Value::of(rule.name_contains);
        } else {
            item.at("path") = json::Value::of(rule.path);
        }
        if (rule.type == RuleType::json_equals) {
            item.at("field") = json::Value::of(rule.field);
            item.at("value") = rule.value;
        }
        list.items.push_back(std::move(item));
    }
    doc.at("rules") = std::move(list);
}

int64_t civil_seconds(int year, int month, int day, int hour, int minute, int second) {
    // Days from 1970-01-01 in the proleptic Gregorian calendar (H. Hinnant's days_from_civil).
    const int y = year - (month <= 2 ? 1 : 0);
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = static_cast<int64_t>(era) * 146097 + doe - 719468;
    return days * 86400 + hour * 3600 + minute * 60 + second;
}

bool parse_iso_time(const std::string& raw, int64_t& seconds, bool& utc) {
    const std::string s = trimmed(raw);
    int year, month, day, hour = 0, minute = 0, second = 0;
    if (!digits(s, 0, 4, year) || s.size() < 10 || s[4] != '-' || !digits(s, 5, 2, month) || s[7] != '-' ||
        !digits(s, 8, 2, day))
        return false;
    if (month < 1 || month > 12 || day < 1 || day > days_in_month(year, month)) return false;
    size_t at = 10;
    if (at < s.size() && (s[at] == 'T' || s[at] == 't' || s[at] == ' ')) {
        if (!digits(s, at + 1, 2, hour) || at + 3 >= s.size() || s[at + 3] != ':' || !digits(s, at + 4, 2, minute))
            return false;
        at += 6;
        if (at < s.size() && s[at] == ':') {
            if (!digits(s, at + 1, 2, second)) return false;
            at += 3;
            if (at < s.size() && (s[at] == '.' || s[at] == ',')) {
                ++at;
                const size_t start = at;
                while (at < s.size() && s[at] >= '0' && s[at] <= '9') ++at;
                if (at == start) return false;
            }
        }
        if (hour > 23 || minute > 59 || second > 60) return false;
    }
    int offset = 0;
    utc = false;
    if (at < s.size() && (s[at] == 'Z' || s[at] == 'z')) {
        utc = true;
        ++at;
    } else if (at < s.size() && (s[at] == '+' || s[at] == '-')) {
        const int sign = s[at] == '-' ? -1 : 1;
        int oh, om;
        if (!digits(s, at + 1, 2, oh)) return false;
        at += 3;
        if (at < s.size() && s[at] == ':') ++at;
        if (!digits(s, at, 2, om) || oh > 23 || om > 59) return false;
        at += 2;
        offset = sign * (oh * 3600 + om * 60);
        utc = true;
    }
    if (at != s.size()) return false;
    seconds = civil_seconds(year, month, day, hour, minute, second) - offset;
    return true;
}

Check check(const Rules& rules, Probe& probe) {
    Check result;
    for (size_t i = 0; i < rules.rules.size(); ++i) {
        const Rule& rule = rules.rules[i];
        RuleResult r;
        std::string text;
        switch (rule.type) {
        case RuleType::file_exists:
            r.answer = probe.file_exists(rule.path);
            if (r.answer == Answer::unknown) r.note = "could not look for the file";
            break;
        case RuleType::json_equals: {
            const Answer read = probe.read_text(rule.path, text);
            if (read != Answer::yes) {
                r.answer = read;
                r.note = read == Answer::no ? "no such file" : "could not read the file";
                break;
            }
            json::Value doc;
            if (!json::parse(trimmed(text), doc)) {
                r.answer = Answer::unknown;
                r.note = "the file is not JSON";
                break;
            }
            const json::Value* field = field_of(doc, rule.field);
            r.answer = field && same(*field, rule.value) ? Answer::yes : Answer::no;
            if (!field) r.note = "no such field";
            break;
        }
        case RuleType::future_timestamp: {
            const Answer read = probe.read_text(rule.path, text);
            if (read != Answer::yes) {
                r.answer = read;
                r.note = read == Answer::no ? "no such file" : "could not read the file";
                break;
            }
            int64_t when = 0;
            bool utc = false;
            if (!parse_iso_time(text, when, utc)) {
                r.answer = Answer::unknown;
                r.note = "the file does not hold a time";
                break;
            }
            r.answer = when > (utc ? probe.now_utc() : probe.now_local()) ? Answer::yes : Answer::no;
            if (r.answer == Answer::no) r.note = "the time has passed";
            break;
        }
        case RuleType::task_running:
            r.answer = probe.task_running(rule.folder, rule.name_contains);
            if (r.answer == Answer::unknown) r.note = "could not ask Task Scheduler";
            break;
        }
        if (r.answer == Answer::yes && result.matched < 0) result.matched = static_cast<int>(i);
        result.results.push_back(std::move(r));
    }
    return result;
}

Mode Monitor::update(const Rules& rules, const Check& check, double seconds) {
    if (check.matched >= 0 && check.matched < static_cast<int>(rules.rules.size())) {
        mode_ = rules.quiet;
        last_rule_ = rules.rules[check.matched].name;
        reason_ = last_rule_;
        last_match_ = seconds;
        matched_once_ = true;
    } else if (matched_once_ && seconds - last_match_ < rules.hold_minutes * 60.0) {
        mode_ = rules.quiet;
        reason_ = last_rule_ + " (held)";
    } else {
        mode_ = Mode::full;
        reason_.clear();
    }
    return mode_;
}

} // namespace fv::activity
