#include "activity_watch.h"

#include <oleauto.h>
#include <taskschd.h>
#include <wrl/client.h>

#include <cwctype>
#include <iterator>

#include "log.h"
#include "settings.h"
#include "text.h"

namespace fv::win {
namespace {

using activity::Answer;
using Microsoft::WRL::ComPtr;

constexpr DWORD check_every_ms = 10000;
constexpr LONGLONG largest_file = 1 << 20;

std::wstring expanded(const std::string& path) {
    const std::wstring raw = wide(path);
    wchar_t buffer[MAX_PATH * 2];
    const DWORD n = ExpandEnvironmentStringsW(raw.c_str(), buffer, static_cast<DWORD>(std::size(buffer)));
    return n > 0 && n <= std::size(buffer) ? std::wstring(buffer) : raw;
}

bool not_there(DWORD error) {
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND || error == ERROR_INVALID_NAME ||
           error == ERROR_BAD_NETPATH || error == ERROR_BAD_NET_NAME;
}

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

int64_t seconds_of(const SYSTEMTIME& t) {
    return activity::civil_seconds(t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

// Answers the rules on this machine. Lives for one check, so Task Scheduler is asked at most once per check.
class WindowsProbe : public activity::Probe {
public:
    ~WindowsProbe() override {
        service_.Reset();
        if (com_ok_) CoUninitialize();
    }

    Answer file_exists(const std::string& path) override {
        if (GetFileAttributesW(expanded(path).c_str()) != INVALID_FILE_ATTRIBUTES) return Answer::yes;
        return not_there(GetLastError()) ? Answer::no : Answer::unknown;
    }

    Answer read_text(const std::string& path, std::string& text) override {
        HANDLE file = CreateFileW(expanded(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return not_there(GetLastError()) ? Answer::no : Answer::unknown;
        LARGE_INTEGER size{};
        bool ok = GetFileSizeEx(file, &size) && size.QuadPart <= largest_file;
        std::string bytes;
        if (ok) {
            bytes.resize(static_cast<size_t>(size.QuadPart));
            DWORD read = 0;
            ok = bytes.empty() || ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
            bytes.resize(read);
        }
        CloseHandle(file);
        if (!ok) return Answer::unknown;
        // Windows PowerShell 5 writes UTF-16 with a byte-order mark; everything else here is UTF-8.
        if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF && static_cast<unsigned char>(bytes[1]) == 0xFE)
            text = utf8(std::wstring(reinterpret_cast<const wchar_t*>(bytes.data() + 2), (bytes.size() - 2) / 2));
        else
            text = std::move(bytes);
        return Answer::yes;
    }

    Answer task_running(const std::string& folder_name, const std::string& name_contains) override {
        if (!connect()) return Answer::unknown;
        std::wstring path = wide(folder_name);
        while (path.size() > 1 && path.back() == L'\\') path.pop_back(); // "\Example\" names the folder "\Example"
        BSTR bpath = SysAllocString(path.c_str());
        ComPtr<ITaskFolder> folder;
        const HRESULT hr = service_->GetFolder(bpath, &folder);
        SysFreeString(bpath);
        if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) return Answer::no;
        ComPtr<IRegisteredTaskCollection> tasks;
        LONG count = 0;
        if (FAILED(hr) || FAILED(folder->GetTasks(TASK_ENUM_HIDDEN, &tasks)) || FAILED(tasks->get_Count(&count)))
            return Answer::unknown;
        const std::wstring wanted = lower(wide(name_contains));
        for (LONG i = 1; i <= count; ++i) {
            VARIANT index;
            VariantInit(&index);
            index.vt = VT_I4;
            index.lVal = i;
            ComPtr<IRegisteredTask> task;
            BSTR name = nullptr;
            TASK_STATE state = TASK_STATE_UNKNOWN;
            if (FAILED(tasks->get_Item(index, &task)) || FAILED(task->get_Name(&name))) continue;
            const bool match = name && lower(name).find(wanted) != std::wstring::npos;
            SysFreeString(name);
            if (match && SUCCEEDED(task->get_State(&state)) && state == TASK_STATE_RUNNING) return Answer::yes;
        }
        return Answer::no;
    }

    int64_t now_local() override {
        SYSTEMTIME t;
        GetLocalTime(&t);
        return seconds_of(t);
    }

    int64_t now_utc() override {
        SYSTEMTIME t;
        GetSystemTime(&t);
        return seconds_of(t);
    }

private:
    bool connect() {
        if (tried_) return service_ != nullptr;
        tried_ = true;
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        com_ok_ = SUCCEEDED(init);
        if (FAILED(init) && init != RPC_E_CHANGED_MODE) return false;
        VARIANT empty;
        VariantInit(&empty);
        if (FAILED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&service_))) ||
            FAILED(service_->Connect(empty, empty, empty, empty))) {
            service_.Reset();
            return false;
        }
        return true;
    }

    ComPtr<ITaskService> service_;
    bool tried_ = false;
    bool com_ok_ = false;
};

ActivityReport run_check(const std::wstring& rules_path, activity::Monitor* monitor, double seconds) {
    ActivityReport report;
    report.checked = true;
    json::Value doc;
    report.have_rules_file = load_json_file(rules_path, doc);
    if (!report.have_rules_file) {
        if (GetFileAttributesW(rules_path.c_str()) != INVALID_FILE_ATTRIBUTES)
            report.problems.push_back("the rules file is not valid JSON");
        return report; // no rules: animate
    }
    const activity::Rules rules = activity::read_rules(doc);
    report.problems = rules.problems;
    WindowsProbe probe;
    const activity::Check check = activity::check(rules, probe);
    for (size_t i = 0; i < rules.rules.size(); ++i)
        report.rules.push_back({rules.rules[i].name, check.results[i].answer, check.results[i].note});
    if (monitor) {
        report.mode = monitor->update(rules, check, seconds);
        report.reason = monitor->reason();
    } else if (check.matched >= 0) {
        report.mode = rules.quiet;
        report.reason = rules.rules[check.matched].name;
    }
    return report;
}

} // namespace

std::wstring activity_rules_path() {
    const std::wstring folder = settings_folder();
    return folder.empty() ? std::wstring() : folder + L"\\activity-rules.json";
}

ActivityReport check_activity_now(const std::wstring& rules_path) { return run_check(rules_path, nullptr, 0); }

bool ActivityWatch::start(const std::wstring& rules_path, HWND window, UINT message) {
    stop();
    path_ = rules_path;
    window_ = window;
    message_ = message;
    stopping_ = false;
    timer_ = CreateThreadpoolTimer(tick, this, nullptr);
    if (!timer_) return false;
    FILETIME now{}; // a zero due time: at once
    SetThreadpoolTimer(timer_, &now, 0, 0);
    return true;
}

void ActivityWatch::stop() {
    if (!timer_) return;
    stopping_ = true;
    // A callback that was already running may have set the timer again: clear it twice.
    for (int i = 0; i < 2; ++i) {
        SetThreadpoolTimer(timer_, nullptr, 0, 0);
        WaitForThreadpoolTimerCallbacks(timer_, TRUE);
    }
    CloseThreadpoolTimer(timer_);
    timer_ = nullptr;
}

ActivityReport ActivityWatch::report() const {
    std::lock_guard<std::mutex> guard(lock_);
    return report_;
}

void CALLBACK ActivityWatch::tick(PTP_CALLBACK_INSTANCE, void* self, PTP_TIMER) {
    static_cast<ActivityWatch*>(self)->run();
}

void ActivityWatch::run() {
    if (stopping_) return;
    ActivityReport next = run_check(path_, &monitor_, GetTickCount64() / 1000.0);

    std::string problems;
    for (const auto& p : next.problems) problems += p + "; ";
    if (problems != last_problems_ && !problems.empty()) log_line(L"activity rules: %hs", problems.c_str());
    last_problems_ = problems;

    activity::Mode before;
    {
        std::lock_guard<std::mutex> guard(lock_);
        before = report_.mode;
        report_ = next;
    }
    if (next.mode != before && window_) PostMessageW(window_, message_, static_cast<WPARAM>(next.mode), 0);

    if (stopping_) return;
    ULARGE_INTEGER due;
    due.QuadPart = static_cast<ULONGLONG>(-static_cast<LONGLONG>(check_every_ms) * 10000); // relative, in 100 ns
    FILETIME when{due.LowPart, due.HighPart};
    SetThreadpoolTimer(timer_, &when, 0, 0);
}

} // namespace fv::win
