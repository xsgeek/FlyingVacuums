#include "command_line.h"

#include <cwctype>

namespace fv::win {
namespace {

const wchar_t* skip_spaces(const wchar_t* p) {
    while (*p == L' ' || *p == L'\t') ++p;
    return p;
}

std::uintptr_t read_number(const wchar_t* p) {
    std::uintptr_t value = 0;
    while (*p >= L'0' && *p <= L'9') {
        value = value * 10 + static_cast<std::uintptr_t>(*p - L'0');
        ++p;
    }
    return value;
}

// Reads a word (or a "quoted string") and moves p past it.
std::wstring read_word(const wchar_t*& p) {
    p = skip_spaces(p);
    std::wstring word;
    if (*p == L'"') {
        for (++p; *p && *p != L'"'; ++p) word += *p;
        if (*p == L'"') ++p;
        return word;
    }
    while (*p && *p != L' ' && *p != L'\t') word += *p++;
    return word;
}

float to_float(const std::wstring& s) {
    try {
        return std::stof(s);
    } catch (...) {
        return 0;
    }
}

bool is_switch(const std::wstring& word, const wchar_t* name) {
    if (word.size() < 2 || (word[0] != L'/' && word[0] != L'-')) return false;
    std::wstring w;
    for (size_t i = 1; i < word.size(); ++i) w += static_cast<wchar_t>(std::towlower(word[i]));
    return w == name;
}

void read_options(const wchar_t* p, SaverCommand& command) {
    for (;;) {
        const std::wstring word = read_word(p);
        if (word.empty()) return;
        if (is_switch(word, L"exit-after")) {
            command.exit_after_seconds = to_float(read_word(p));
        } else if (is_switch(word, L"module")) {
            command.module = read_word(p);
        } else if (is_switch(word, L"set")) {
            const std::wstring pair = read_word(p);
            const size_t equals = pair.find(L'=');
            if (equals != std::wstring::npos && equals > 0)
                command.options.emplace_back(pair.substr(0, equals), pair.substr(equals + 1));
        } else if (is_switch(word, L"quiet")) {
            command.quiet = true;
        } else if (is_switch(word, L"set-default")) {
            command.set_default = true;
        } else if (is_switch(word, L"theme")) {
            std::wstring theme = read_word(p);
            for (auto& c : theme) c = static_cast<wchar_t>(std::towlower(c));
            if (theme == L"light" || theme == L"dark") command.theme = theme;
        } else if (is_switch(word, L"rules")) {
            command.rules_path = read_word(p);
        } else if (is_switch(word, L"mode")) {
            command.forced_mode = read_word(p);
            for (auto& c : command.forced_mode) c = static_cast<wchar_t>(std::towlower(c));
        } else if (is_switch(word, L"for")) {
            command.forced_minutes = to_float(read_word(p));
        } else if (is_switch(word, L"lose-device")) {
            command.lose_device_after_seconds = to_float(read_word(p));
        } else if (is_switch(word, L"log")) {
            std::wstring rest = skip_spaces(p);
            while (!rest.empty() && (rest.back() == L' ' || rest.back() == L'\t')) rest.pop_back();
            if (rest.size() >= 2 && rest.front() == L'"' && rest.back() == L'"') rest = rest.substr(1, rest.size() - 2);
            command.log_path = rest;
            return;
        }
    }
}

} // namespace

SaverCommand parse_command_line(const wchar_t* command_line) {
    SaverCommand command;
    if (!command_line) return command;

    const wchar_t* p = skip_spaces(command_line);
    const wchar_t* start = p;
    const std::wstring first = read_word(p);
    if (is_switch(first, L"snapshot")) {
        command.mode = SaverMode::Snapshot;
        command.snapshot_path = read_word(p);
        const wchar_t* before = p;
        const std::wstring seconds = read_word(p);
        if (!seconds.empty() && seconds[0] != L'/' && seconds[0] != L'-') command.snapshot_seconds = to_float(seconds);
        else p = before;
        if (command.snapshot_path.empty()) command.mode = SaverMode::Configure;
        read_options(p, command);
        return command;
    }
    if (is_switch(first, L"install") || is_switch(first, L"uninstall")) {
        command.mode = is_switch(first, L"install") ? SaverMode::Install : SaverMode::Uninstall;
        read_options(p, command);
        return command;
    }
    if (is_switch(first, L"test-scene") || is_switch(first, L"preview-scene")) {
        command.mode = is_switch(first, L"test-scene") ? SaverMode::TestScene : SaverMode::PreviewScene;
        command.scene_folder = read_word(p);
        if (command.mode == SaverMode::TestScene) {
            const wchar_t* before = p;
            const std::wstring png = read_word(p);
            if (!png.empty() && png[0] != L'/' && png[0] != L'-') command.snapshot_path = png;
            else p = before;
        }
        if (command.scene_folder.empty()) command.mode = SaverMode::Configure;
        read_options(p, command);
        return command;
    }
    if (is_switch(first, L"list-modules")) {
        command.mode = SaverMode::ListModules;
        return command;
    }
    if (is_switch(first, L"w")) {
        command.mode = SaverMode::Windowed;
        read_options(p, command);
        return command;
    }

    p = start;
    if (*p != L'/' && *p != L'-') return command;
    ++p;

    const wchar_t letter = static_cast<wchar_t>(std::towlower(*p));
    if (letter == L's') {
        command.mode = SaverMode::Fullscreen;
        read_options(p + 1, command);
        return command;
    }
    if (letter != L'p' && letter != L'c') return command;

    command.mode = letter == L'p' ? SaverMode::Preview : SaverMode::Configure;
    ++p;
    if (*p == L':') ++p;
    p = skip_spaces(p);
    command.parent = read_number(p);
    while (*p >= L'0' && *p <= L'9') ++p;
    read_options(p, command);

    // A preview with no window to draw in has nothing to do: treat it as Configure.
    if (command.mode == SaverMode::Preview && command.parent == 0) command.mode = SaverMode::Configure;
    return command;
}

} // namespace fv::win
