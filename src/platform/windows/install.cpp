#include "install.h"

#include <windows.h>
#include <commctrl.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <string>
#include <vector>

#include "core/version.h"
#include "log.h"
#include "settings.h"
#include "windows_saver.h"

namespace fv::win {
namespace {

using Microsoft::WRL::ComPtr;

constexpr wchar_t product[] = L"Before Light Flying Vacuums";
constexpr wchar_t program_name[] = L"FlyingVacuums.scr";
// The same program under an .exe name, for the Start menu entry: Windows opens every .scr with '"%1" /S', which
// drops a shortcut's own arguments, so a shortcut to the .scr always starts the saver instead of its settings.
constexpr wchar_t settings_name[] = L"FlyingVacuums.exe";
// The tray host that serves MCP (src/Host). Optional: a build without it installs the screen saver alone.
constexpr wchar_t host_name[] = L"FlyingVacuums.Host.exe";
constexpr wchar_t host_run_value[] = L"Before Light Flying Vacuums host";
constexpr wchar_t run_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t host_exit_event[] = L"Local\\FlyingVacuums.Host.Exit"; // the host closes when this is set
constexpr wchar_t host_mutex[] = L"Local\\FlyingVacuums.Host";           // held while a host runs
constexpr wchar_t shortcut_name[] = L"Before Light Flying Vacuums settings.lnk";
constexpr wchar_t uninstall_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FlyingVacuums";
constexpr wchar_t repo_url[] = L"https://github.com/xsgeek/FlyingVacuums";

// Everything that is installed, from the folder the installing program is in.
const wchar_t* const program_files[] = {program_name, settings_name, host_name};

std::wstring known_folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

std::wstring folder_of(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring shortcut_path() {
    const std::wstring programs = known_folder(FOLDERID_Programs);
    return programs.empty() ? std::wstring() : programs + L"\\" + shortcut_name;
}

std::wstring temp_path(const wchar_t* name) {
    wchar_t temp[MAX_PATH + 1];
    const DWORD n = GetTempPathW(MAX_PATH + 1, temp);
    return n ? std::wstring(temp, n) + name : std::wstring();
}

void say(const SaverCommand& command, const std::wstring& text, UINT icon) {
    log_line(L"%ls", text.c_str());
    if (!command.quiet) MessageBoxW(nullptr, text.c_str(), product, MB_OK | icon);
}

// Copies one file in. A running copy can't be overwritten, but it can be moved: it goes to %TEMP% first.
bool copy_in(const std::wstring& from, const std::wstring& to, const wchar_t* name) {
    if (same_file_path(from, to)) return true;
    if (!CopyFileW(from.c_str(), to.c_str(), FALSE)) {
        const std::wstring aside = temp_path((std::wstring(L"FlyingVacuums-replaced-") + name).c_str());
        DeleteFileW(aside.c_str());
        if (!MoveFileExW(to.c_str(), aside.c_str(), MOVEFILE_REPLACE_EXISTING) || !CopyFileW(from.c_str(), to.c_str(), FALSE))
            return false;
    }
    // A copy of a download keeps the "came from the internet" mark, which would ask for permission at every start.
    DeleteFileW((to + L":Zone.Identifier").c_str());
    return true;
}

// Asks a running host to close (it holds its program file open), and waits up to 5 seconds for it.
void close_host() {
    HANDLE exit = OpenEventW(EVENT_MODIFY_STATE, FALSE, host_exit_event);
    if (!exit) return;
    SetEvent(exit);
    CloseHandle(exit);
    for (int i = 0; i < 50; ++i) {
        HANDLE running = OpenMutexW(SYNCHRONIZE, FALSE, host_mutex);
        if (!running) return;
        CloseHandle(running);
        Sleep(100);
    }
    log_line(L"the host did not close");
}

bool start_program(const std::wstring& program, const wchar_t* arguments) {
    std::wstring line = L"\"" + program + L"\"" + arguments;
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, folder_of(program).c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool make_shortcut(const std::wstring& program) {
    const std::wstring path = shortcut_path();
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    if (path.empty() || FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))))
        return false;
    link->SetPath(program.c_str());
    link->SetArguments(L"/c");
    link->SetWorkingDirectory(folder_of(program).c_str());
    link->SetIconLocation(program.c_str(), 0);
    link->SetDescription(L"Choose the scene and settings for the Before Light Flying Vacuums screen saver");
    return SUCCEEDED(link.As(&file)) && SUCCEEDED(file->Save(path.c_str(), TRUE));
}

bool set_string(HKEY key, const wchar_t* name, const std::wstring& value) {
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                          static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool set_number(HKEY key, const wchar_t* name, DWORD value) {
    return RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof value) == ERROR_SUCCESS;
}

// The entry in Settings > Apps, for this user only.
bool register_uninstall(const std::wstring& folder, const std::wstring& program) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, uninstall_key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    wchar_t version[32];
    swprintf_s(version, L"%d.%d.%d", fv::version_major, fv::version_minor, fv::version_patch);
    ULONGLONG bytes = 0;
    for (const wchar_t* name : program_files) {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (GetFileAttributesExW((folder + L"\\" + name).c_str(), GetFileExInfoStandard, &data))
            bytes += (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    }
    const std::wstring quoted = L"\"" + program + L"\"";
    bool ok = set_string(key, L"DisplayName", product) && set_string(key, L"DisplayVersion", version) &&
              set_string(key, L"Publisher", L"xsgeek") && set_string(key, L"DisplayIcon", program + L",0") &&
              set_string(key, L"InstallLocation", folder) && set_string(key, L"UninstallString", quoted + L" /uninstall") &&
              set_string(key, L"QuietUninstallString", quoted + L" /uninstall /quiet") &&
              set_string(key, L"URLInfoAbout", repo_url) && set_string(key, L"HelpLink", repo_url) &&
              set_number(key, L"NoModify", 1) && set_number(key, L"NoRepair", 1) &&
              set_number(key, L"EstimatedSize", static_cast<DWORD>((bytes + 1023) / 1024));
    RegCloseKey(key);
    return ok;
}

// Deletes a folder and everything in it. A link inside (a junction or symbolic link) is removed itself; what it
// points to is never entered.
void delete_tree(const std::wstring& path) {
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileExW((path + L"\\*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, 0);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = found.cFileName;
            if (name == L"." || name == L"..") continue;
            const std::wstring child = path + L"\\" + name;
            const DWORD a = found.dwFileAttributes;
            if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(child.c_str(), a & ~FILE_ATTRIBUTE_READONLY);
            if ((a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT)) delete_tree(child);
            else if (a & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(child.c_str());
            else DeleteFileW(child.c_str());
        } while (FindNextFileW(find, &found));
        FindClose(find);
    }
    RemoveDirectoryW(path.c_str());
}

bool ask_to_uninstall(bool& remove_settings) {
    TASKDIALOGCONFIG config{sizeof config};
    config.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW;
    config.dwCommonButtons = TDCBF_YES_BUTTON | TDCBF_NO_BUTTON;
    config.pszWindowTitle = product;
    config.pszMainIcon = MAKEINTRESOURCEW(1);
    config.hInstance = GetModuleHandleW(nullptr);
    config.pszMainInstruction = L"Remove Before Light Flying Vacuums?";
    config.pszContent = L"This removes the screen saver, its Start menu entry and its entry in Settings > Apps.";
    config.pszVerificationText = L"Also remove my settings and my scenes";
    config.nDefaultButton = IDNO;
    int button = IDNO;
    BOOL checked = FALSE;
    if (FAILED(TaskDialogIndirect(&config, &button, nullptr, &checked))) return false;
    remove_settings = checked != FALSE;
    return button == IDYES;
}

} // namespace

std::wstring install_folder() {
    const std::wstring programs = known_folder(FOLDERID_UserProgramFiles); // %LOCALAPPDATA%\Programs
    return programs.empty() ? std::wstring() : programs + L"\\FlyingVacuums";
}

int run_install(const SaverCommand& command) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const std::wstring self = this_program_path(), source = folder_of(self), folder = install_folder();
    const std::wstring program = folder + L"\\" + program_name;
    int result = 0;
    if (folder.empty() || (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)) {
        say(command, L"The install folder could not be made.", MB_ICONERROR);
        result = 3;
    }
    const std::wstring host = folder + L"\\" + host_name;
    const bool have_host = GetFileAttributesW((source + L"\\" + host_name).c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!result && have_host) close_host();
    for (const wchar_t* name : program_files) {
        if (result) break;
        // The program itself may have any name (a download, a build); everything else keeps its own.
        const bool is_this_program = name == program_name || name == settings_name;
        const std::wstring from = is_this_program ? self : source + L"\\" + name;
        if (name == host_name && !have_host) {
            log_line(L"no %ls next to this program: installing the screen saver without it", host_name);
            continue;
        }
        if (!copy_in(from, folder + L"\\" + name, name)) {
            say(command, std::wstring(L"Could not copy ") + name + L". Is the screen saver running?", MB_ICONERROR);
            result = 3;
        }
    }
    if (!result && !register_uninstall(folder, program)) {
        say(command, L"Could not add the entry in Settings > Apps.", MB_ICONERROR);
        result = 3;
    }
    if (!result && !make_shortcut(folder + L"\\" + settings_name)) log_line(L"could not make the Start menu shortcut"); // not fatal
    // The host starts at sign-in, and now.
    if (!result && have_host) {
        HKEY run = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, run_key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &run, nullptr) == ERROR_SUCCESS) {
            if (!set_string(run, host_run_value, L"\"" + host + L"\"")) log_line(L"could not make the host start at sign-in");
            RegCloseKey(run);
        }
        if (!start_program(host, L"")) log_line(L"could not start the host");
    }
    if (!result && command.set_default) {
        WindowsSaver before = read_windows_saver(program), after = before;
        after.ours = true;
        if (before.saver_locked || !write_windows_saver(before, after, program))
            log_line(L"could not make it the screen saver");
    }
    if (!result) {
        log_line(L"installed in %ls", folder.c_str());
        if (!command.quiet &&
            MessageBoxW(nullptr,
                        L"Before Light Flying Vacuums is installed. You will find its settings in the Start menu.\n\n"
                        L"Open the settings now?",
                        product, MB_YESNO | MB_ICONINFORMATION) == IDYES) {
            start_program(program, L" /c");
        }
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}

int run_uninstall(const SaverCommand& command) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    bool remove_settings = false;
    if (!command.quiet && !ask_to_uninstall(remove_settings)) {
        if (SUCCEEDED(com)) CoUninitialize();
        return 1;
    }
    const std::wstring self = this_program_path(), folder = install_folder();
    const std::wstring program = folder + L"\\" + program_name;

    close_host();
    RegDeleteKeyValueW(HKEY_CURRENT_USER, run_key, host_run_value);
    stop_being_the_saver(program);
    stop_being_the_saver(folder + L"\\" + settings_name); // set by an older settings window run from the Start menu
    stop_being_the_saver(self);
    const std::wstring shortcut = shortcut_path();
    if (!shortcut.empty()) DeleteFileW(shortcut.c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, uninstall_key);
    if (remove_settings) {
        DeleteFileW(settings_path().c_str());
        DeleteFileW((settings_folder() + L"\\token").c_str());    // the host's MCP token
        DeleteFileW((settings_folder() + L"\\host.log").c_str());
        DeleteFileW((settings_folder() + L"\\cycle.json").c_str()); // where Cycle stopped
        if (!settings_folder().empty()) {
            delete_tree(settings_folder() + L"\\drafts");  // scenes an AI sent, not yet approved
            delete_tree(settings_folder() + L"\\modules"); // scenes you approved (the bundled ones stay in the program)
            delete_tree(settings_folder() + L"\\imported"); // the zips they came from
            DeleteFileW((settings_folder() + L"\\approved.json").c_str());
        }
        RemoveDirectoryW(settings_folder().c_str()); // only if nothing else is in it
    }

    // The files. This program can't delete itself while it runs, but it can move: to %TEMP%, where Windows' own
    // clean-up removes it. One at most is ever left there.
    bool ok = true;
    if (!folder.empty()) {
        for (const wchar_t* name : program_files) {
            const std::wstring path = folder + L"\\" + name;
            if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
            if (same_file_path(path, self)) {
                const std::wstring aside = temp_path(L"FlyingVacuums-uninstalled.scr");
                DeleteFileW(aside.c_str());
                ok = MoveFileExW(path.c_str(), aside.c_str(), MOVEFILE_REPLACE_EXISTING) && ok;
            } else {
                ok = DeleteFileW(path.c_str()) && ok;
            }
        }
        RemoveDirectoryW(folder.c_str()); // only if nothing else is in it
    }
    log_line(L"uninstalled%ls", ok ? L"" : L" (some files are still in use)");
    if (!command.quiet)
        MessageBoxW(nullptr,
                    ok ? L"Before Light Flying Vacuums has been removed."
                       : L"Before Light Flying Vacuums has been removed, but some files were in use. Sign out and back in, "
                         L"then delete the FlyingVacuums folder in %LOCALAPPDATA%\\Programs.",
                    product, MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONWARNING));
    if (SUCCEEDED(com)) CoUninitialize();
    return ok ? 0 : 3;
}

} // namespace fv::win
