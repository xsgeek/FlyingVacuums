#include "settings.h"

#include <windows.h>
#include <shlobj.h>

#include <string>

#include "log.h"

namespace fv::win {

std::wstring settings_folder() {
    PWSTR local = nullptr;
    std::wstring folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) folder = std::wstring(local) + L"\\FlyingVacuums";
    CoTaskMemFree(local);
    return folder;
}

std::wstring settings_path() {
    const std::wstring folder = settings_folder();
    return folder.empty() ? std::wstring() : folder + L"\\settings.json";
}

bool load_json_file(const std::wstring& path, json::Value& doc) {
    HANDLE file = path.empty() ? INVALID_HANDLE_VALUE
                               : CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    std::string text;
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < (1 << 20)) {
        text.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        if (!ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr)) read = 0;
        text.resize(read);
    }
    CloseHandle(file);
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3); // a byte-order mark, as Notepad may write
    return json::parse(text, doc);
}

json::Value load_settings() {
    const std::wstring path = settings_path();
    json::Value doc;
    if (load_json_file(path, doc) && doc.is_object()) return doc;
    if (!path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        log_line(L"settings.json could not be read; using the defaults");
    return json::Value::object();
}

bool save_settings(const json::Value& doc) { return save_json_file(settings_path(), doc); }

bool save_json_file(const std::wstring& path, const json::Value& doc) {
    if (path.empty()) return false;
    const std::wstring folder = path.substr(0, path.find_last_of(L'\\'));
    CreateDirectoryW(folder.c_str(), nullptr);
    const std::wstring temp = path + L".new";
    const std::string text = json::dump(doc);
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size() &&
                    FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        log_line(L"could not save %ls", path.c_str());
        return false;
    }
    return true;
}

} // namespace fv::win
