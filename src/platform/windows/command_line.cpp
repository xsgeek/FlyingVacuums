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

} // namespace

SaverCommand parse_command_line(const wchar_t* command_line) {
    SaverCommand command;
    if (!command_line) return command;

    const wchar_t* p = skip_spaces(command_line);
    if (*p != L'/' && *p != L'-') return command;
    ++p;

    const wchar_t letter = static_cast<wchar_t>(std::towlower(*p));
    if (letter == L's') {
        command.mode = SaverMode::Fullscreen;
        return command;
    }
    if (letter != L'p' && letter != L'c') return command;

    command.mode = letter == L'p' ? SaverMode::Preview : SaverMode::Configure;
    ++p;
    if (*p == L':') ++p;
    command.parent = read_number(skip_spaces(p));

    // A preview with no window to draw in has nothing to do: treat it as Configure.
    if (command.mode == SaverMode::Preview && command.parent == 0) command.mode = SaverMode::Configure;
    return command;
}

} // namespace fv::win
