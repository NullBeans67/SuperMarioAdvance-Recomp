#pragma once
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <atomic>
#include <utility>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gbarecomp {
// Runs one job on a second thread while the owner draws a finished picture.
// The two never share work: the owner starts a job, touches only the window,
// and calls finish() before it uses the match or the simulation again. So the
// guest still sees one thread at a time and its results cannot change.
class GbaNetplayOverlap {
public:
    GbaNetplayOverlap() = default;
    ~GbaNetplayOverlap() {
        if (!thread_.joinable()) return;
        { std::unique_lock guard(lock_); drawn_=true; wake_.wait(guard,[&]{ return !busy_; }); quit_=true; }
        wake_.notify_all(); thread_.join();
    }
    GbaNetplayOverlap(const GbaNetplayOverlap&) = delete;
    GbaNetplayOverlap& operator=(const GbaNetplayOverlap&) = delete;
    // True once the owner has finished drawing: an idle job should return.
    bool drawn() const { return drawn_.load(std::memory_order_acquire); }
    void start(std::function<void()> job) {
        if (!thread_.joinable()) {
#if defined(_WIN32)
            const int priority=GetThreadPriority(GetCurrentThread());
            thread_=std::thread([this,priority] { SetThreadPriority(GetCurrentThread(),priority); loop(); });
#else
            thread_=std::thread([this] { loop(); });
#endif
        }
        { std::lock_guard guard(lock_); job_=std::move(job); busy_=true; drawn_=false; }
        wake_.notify_all();
    }
    // Waits for the job and rethrows what it threw.
    void finish() {
        drawn_.store(true,std::memory_order_release);
        std::unique_lock guard(lock_);
        wake_.wait(guard,[&]{ return !busy_; });
        if (auto error=std::exchange(error_,nullptr)) std::rethrow_exception(error);
    }
private:
    void loop() {
        std::unique_lock guard(lock_);
        while (true) {
            wake_.wait(guard,[&]{ return busy_ || quit_; });
            if (quit_) return;
            guard.unlock();
            std::exception_ptr error;
            try { job_(); } catch (...) { error=std::current_exception(); }
            guard.lock();
            error_=error; busy_=false;
            wake_.notify_all();
        }
    }
    std::mutex lock_;
    std::condition_variable wake_;
    std::function<void()> job_;
    std::exception_ptr error_;
    std::atomic<bool> drawn_{true};
    bool busy_=false, quit_=false;
    std::thread thread_;
};
}
