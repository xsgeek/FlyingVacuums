// A small timing log: the debugger output, and a file when /log was given.
#pragma once

#include <string>

namespace fv::win {

void log_open(const std::wstring& path);
void log_line(const wchar_t* format, ...);

} // namespace fv::win
