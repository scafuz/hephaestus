#include "host_thread.hpp"

#include <objbase.h>
#include <windows.h>

#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace hep::asio::detail {
namespace {

class HostThread {
public:
    HostThread() : wake_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
        if (wake_ == nullptr) throw std::runtime_error("ASIO: cannot create the host thread event");
        thread_ = std::thread([this] { loop(); });
        id_ = thread_.get_id();
    }
    ~HostThread() {
        {
            std::lock_guard lock(mutex_);
            quit_ = true;
        }
        SetEvent(wake_);
        if (thread_.joinable()) thread_.join();
        CloseHandle(wake_);
    }
    HostThread(const HostThread&) = delete;
    HostThread& operator=(const HostThread&) = delete;

    void run(std::function<void()> task) {
        if (std::this_thread::get_id() == id_) {
            task();
            return;
        }
        std::packaged_task<void()> job(std::move(task));
        auto done = job.get_future();
        {
            std::lock_guard lock(mutex_);
            jobs_.push_back(std::move(job));
        }
        SetEvent(wake_);
        done.get(); // rethrows
    }

private:
    void loop() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        for (;;) {
            MsgWaitForMultipleObjects(1, &wake_, FALSE, INFINITE, QS_ALLINPUT);
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            std::deque<std::packaged_task<void()>> ready;
            bool quit = false;
            {
                std::lock_guard lock(mutex_);
                ready.swap(jobs_);
                quit = quit_;
            }
            for (auto& job : ready) job();
            if (quit) break;
        }
        CoUninitialize();
    }

    HANDLE wake_;
    std::mutex mutex_;
    std::deque<std::packaged_task<void()>> jobs_;
    bool quit_ = false;
    std::thread thread_;
    std::thread::id id_;
};

HostThread& hostThread() {
    static HostThread instance;
    return instance;
}

} // namespace

void runOnHostThread(std::function<void()> task) { hostThread().run(std::move(task)); }

} // namespace hep::asio::detail
