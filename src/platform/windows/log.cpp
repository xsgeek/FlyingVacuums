#include "log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>

namespace fv::win {
namespace {
HANDLE g_file = INVALID_HANDLE_VALUE;
}

void log_open(const std::wstring& path) {
    if (path.empty()) return;
    g_file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

void log_line(const wchar_t* format, ...) {
    wchar_t text[512];
    va_list args;
    va_start(args, format);
    const int n = _vsnwprintf_s(text, _TRUNCATE, format, args);
    va_end(args);
    if (n < 0) return;
    OutputDebugStringW(L"FlyingVacuums: ");
    OutputDebugStringW(text);
    OutputDebugStringW(L"\n");
    if (g_file != INVALID_HANDLE_VALUE) {
        char utf8[1024];
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof utf8 - 2, nullptr, nullptr);
        if (bytes > 1) {
            utf8[bytes - 1] = '\r';
            utf8[bytes] = '\n';
            DWORD written = 0;
            WriteFile(g_file, utf8, static_cast<DWORD>(bytes + 1), &written, nullptr);
        }
    }
}

} // namespace fv::win
