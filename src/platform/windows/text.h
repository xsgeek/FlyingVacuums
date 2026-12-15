// Converting between the UTF-16 of Windows and the UTF-8 of the portable code.
#pragma once

#include <string>

namespace fv::win {

std::string utf8(const std::wstring& text);
std::wstring wide(const std::string& text);

} // namespace fv::win
