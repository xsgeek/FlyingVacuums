#include "windows_saver.h"

#include <cwctype>
#include <vector>

namespace fv::win {
namespace {

constexpr wchar_t desktop_key[] = L"Control Panel\\Desktop";
constexpr wchar_t policy_key[] = L"Software\\Policies\\Microsoft\\Windows\\Control Panel\\Desktop";
constexpr UINT spi_flags = SPIF_UPDATEINIFILE | SPIF_SENDCHANGE;

std::wstring read_string(HKEY root, const wchar_t* key, const wchar_t* name) {
    DWORD bytes = 0;
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS ||
        bytes < sizeof(wchar_t))
        return {};
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, value.data(), &bytes) != ERROR_SUCCESS)
        return {};
    value.resize(wcsnlen(value.c_str(), value.size()));
    return value;
}

bool policy_sets(const wchar_t* name) {
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE})
        if (RegGetValueW(root, policy_key, name, RRF_RT_ANY, nullptr, nullptr, nullptr) == ERROR_SUCCESS) return true;
    return false;
}

std::wstring long_lower(const std::wstring& path) {
    std::wstring full = path;
    if (!full.empty() && full.front() == L'"') full = full.substr(1, full.find(L'"', 1) - 1);
    std::vector<wchar_t> buffer(32768);
    const DWORD n = GetLongPathNameW(full.c_str(), buffer.data(), static_cast<DWORD>(buffer.size()));
    if (n > 0 && n < buffer.size()) full.assign(buffer.data(), n);
    for (auto& c : full) c = static_cast<wchar_t>(std::towlower(c));
    return full;
}

// Windows starts the saver from this value. A path with spaces is stored in its short form, as the Screen Saver
// Settings dialog does, when the drive keeps short names.
std::wstring path_for_registry(const std::wstring& program) {
    if (program.find(L' ') == std::wstring::npos) return program;
    std::vector<wchar_t> buffer(32768);
    const DWORD n = GetShortPathNameW(program.c_str(), buffer.data(), static_cast<DWORD>(buffer.size()));
    return n > 0 && n < buffer.size() ? std::wstring(buffer.data(), n) : program;
}

} // namespace

std::wstring this_program_path() {
    std::vector<wchar_t> buffer(32768);
    const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    return std::wstring(buffer.data(), n);
}

std::wstring saver_program_path() {
    const std::wstring self = this_program_path();
    const size_t dot = self.find_last_of(L".\\");
    if (dot == std::wstring::npos || self[dot] != L'.' || _wcsicmp(self.c_str() + dot, L".scr") == 0) return self;
    const std::wstring scr = self.substr(0, dot) + L".scr";
    return GetFileAttributesW(scr.c_str()) != INVALID_FILE_ATTRIBUTES ? scr : self;
}

bool same_file_path(const std::wstring& a, const std::wstring& b) {
    return !a.empty() && !b.empty() && long_lower(a) == long_lower(b);
}

WindowsSaver read_windows_saver(const std::wstring& program) {
    WindowsSaver s;
    BOOL active = FALSE, secure = FALSE;
    UINT seconds = 600;
    SystemParametersInfoW(SPI_GETSCREENSAVEACTIVE, 0, &active, 0);
    SystemParametersInfoW(SPI_GETSCREENSAVETIMEOUT, 0, &seconds, 0);
    SystemParametersInfoW(SPI_GETSCREENSAVESECURE, 0, &secure, 0);
    s.ours = active && same_file_path(read_string(HKEY_CURRENT_USER, desktop_key, L"SCRNSAVE.EXE"), program);
    s.wait_minutes = seconds >= 60 ? (seconds + 30) / 60 : 1;
    s.secure = secure != FALSE;
    s.saver_locked = policy_sets(L"SCRNSAVE.EXE") || policy_sets(L"ScreenSaveActive");
    s.wait_locked = policy_sets(L"ScreenSaveTimeOut");
    s.secure_locked = policy_sets(L"ScreenSaverIsSecure");
    return s;
}

bool write_windows_saver(const WindowsSaver& before, const WindowsSaver& after, const std::wstring& program) {
    bool ok = true;
    if (after.ours != before.ours && !before.saver_locked) {
        if (after.ours) {
            const std::wstring value = path_for_registry(program);
            ok = RegSetKeyValueW(HKEY_CURRENT_USER, desktop_key, L"SCRNSAVE.EXE", REG_SZ, value.c_str(),
                                 static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
            ok = SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, nullptr, spi_flags) && ok;
        } else {
            stop_being_the_saver(program);
        }
    }
    if (after.wait_minutes != before.wait_minutes && !before.wait_locked)
        ok = SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, after.wait_minutes * 60, nullptr, spi_flags) && ok;
    if (after.secure != before.secure && !before.secure_locked)
        ok = SystemParametersInfoW(SPI_SETSCREENSAVESECURE, after.secure ? TRUE : FALSE, nullptr, spi_flags) && ok;
    return ok;
}

void stop_being_the_saver(const std::wstring& program) {
    if (!same_file_path(read_string(HKEY_CURRENT_USER, desktop_key, L"SCRNSAVE.EXE"), program)) return;
    // "(None)" in the Screen Saver Settings dialog: no program, and the saver off.
    RegDeleteKeyValueW(HKEY_CURRENT_USER, desktop_key, L"SCRNSAVE.EXE");
    SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, FALSE, nullptr, spi_flags);
}

} // namespace fv::win
