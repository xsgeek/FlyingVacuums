// The link to the host (FlyingVacuums.Host.exe), when it runs: the named pipe \\.\pipe\FlyingVacuums, one JSON
// object per line each way. The saver is the client. It connects in the background and tries again every few
// seconds, so the saver plays the same with or without a host.
#pragma once

#include <windows.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace fv::win {

class HostLink {
public:
    ~HostLink() { stop(); }

    // Each line from the host is posted to window as `message`, with lParam a new std::string* that the window
    // procedure takes over (and deletes). `hello` is sent first on every connection.
    bool start(HWND window, UINT message, std::string hello);
    void stop();
    // Thread-safe. Dropped when there is no host.
    void send(std::string line);
    void set_hello(std::string hello);
    bool connected() const { return connected_; }

private:
    void run();
    bool serve(HANDLE pipe);

    HWND window_ = nullptr;
    UINT message_ = 0;
    HANDLE wake_ = nullptr;  // something to send, or stop
    std::atomic<bool> stopping_{false};
    std::atomic<bool> connected_{false};
    std::mutex lock_;
    std::deque<std::string> outbox_;
    std::string hello_;
    std::thread thread_;
};

} // namespace fv::win
