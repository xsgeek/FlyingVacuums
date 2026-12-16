#include "host_link.h"

#include "log.h"

namespace fv::win {
namespace {

constexpr wchar_t pipe_name[] = L"\\\\.\\pipe\\FlyingVacuums";
constexpr DWORD retry_ms = 5000;
constexpr size_t longest_line = 64 * 1024; // commands are short; a longer line means something is wrong

} // namespace

bool HostLink::start(HWND window, UINT message, std::string hello) {
    window_ = window;
    message_ = message;
    hello_ = std::move(hello);
    wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!wake_) return false;
    thread_ = std::thread([this] { run(); });
    return true;
}

void HostLink::stop() {
    if (!thread_.joinable()) return;
    stopping_ = true;
    SetEvent(wake_);
    thread_.join();
    CloseHandle(wake_);
    wake_ = nullptr;
}

void HostLink::send(std::string line) {
    if (!connected_) return;
    {
        std::lock_guard<std::mutex> hold(lock_);
        outbox_.push_back(std::move(line));
    }
    SetEvent(wake_);
}

void HostLink::set_hello(std::string hello) {
    std::lock_guard<std::mutex> hold(lock_);
    hello_ = std::move(hello);
}

void HostLink::run() {
    bool announced = false;
    while (!stopping_) {
        // SECURITY_IDENTIFICATION: the host may learn who we are, but may not act as us.
        HANDLE pipe = CreateFileW(pipe_name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) {
            log_line(L"connected to the host");
            announced = false;
            {
                std::lock_guard<std::mutex> hold(lock_);
                outbox_.clear();
                outbox_.push_back(hello_);
            }
            connected_ = true;
            serve(pipe);
            connected_ = false;
            CancelIoEx(pipe, nullptr);
            CloseHandle(pipe);
            if (!stopping_) log_line(L"the host went away");
        } else if (!announced) {
            announced = true; // say it once, not every few seconds
            log_line(L"no host to connect to; trying again every %u s", retry_ms / 1000);
        }
        WaitForSingleObject(wake_, retry_ms);
    }
}

// Reads and writes until the pipe breaks or stop() is called.
bool HostLink::serve(HANDLE pipe) {
    HANDLE read_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE write_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!read_done || !write_done) {
        if (read_done) CloseHandle(read_done);
        if (write_done) CloseHandle(write_done);
        return false;
    }
    char buffer[4096];
    std::string line;
    OVERLAPPED reading{};
    reading.hEvent = read_done;
    bool ok = true, pending = false;
    SetEvent(wake_); // send the hello at once
    while (ok && !stopping_) {
        if (!pending) {
            ResetEvent(read_done);
            if (!ReadFile(pipe, buffer, sizeof buffer, nullptr, &reading) && GetLastError() != ERROR_IO_PENDING) break;
            pending = true;
        }
        HANDLE waits[] = {read_done, wake_};
        const DWORD woke = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (woke == WAIT_OBJECT_0) {
            pending = false;
            DWORD got = 0;
            if (!GetOverlappedResult(pipe, &reading, &got, FALSE)) break;
            for (DWORD i = 0; i < got; ++i) {
                if (buffer[i] == '\n') {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    auto* text = new std::string(std::move(line));
                    if (!PostMessageW(window_, message_, 0, reinterpret_cast<LPARAM>(text))) delete text;
                    line.clear();
                } else if (line.size() < longest_line) {
                    line += buffer[i];
                } else {
                    log_line(L"a line from the host was too long");
                    ok = false;
                    break;
                }
            }
        } else if (woke == WAIT_OBJECT_0 + 1) {
            std::deque<std::string> lines;
            {
                std::lock_guard<std::mutex> hold(lock_);
                lines.swap(outbox_);
            }
            for (std::string& out : lines) {
                out += '\n';
                OVERLAPPED writing{};
                writing.hEvent = write_done;
                ResetEvent(write_done);
                DWORD wrote = 0;
                if (!WriteFile(pipe, out.data(), static_cast<DWORD>(out.size()), nullptr, &writing) &&
                    GetLastError() != ERROR_IO_PENDING) {
                    ok = false;
                    break;
                }
                if (!GetOverlappedResult(pipe, &writing, &wrote, TRUE) || wrote != out.size()) {
                    ok = false;
                    break;
                }
            }
        } else {
            break;
        }
    }
    if (pending) {
        CancelIoEx(pipe, &reading);
        DWORD ignored;
        GetOverlappedResult(pipe, &reading, &ignored, TRUE);
    }
    CloseHandle(read_done);
    CloseHandle(write_done);
    return ok;
}

} // namespace fv::win
