#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace sim {

// Lightweight persistent worker pool shared across simulation and rendering passes.
// Uses Workers background threads + the calling thread = TotalThreads concurrent lanes.
class ThreadPool {
public:
    static constexpr std::size_t Workers = 5;
    static constexpr std::size_t TotalThreads = Workers + 1;

    ThreadPool() {
        for (std::size_t w = 0; w < Workers; ++w) {
            threads_[w] = std::thread([this, w]() {
                std::uint64_t seen = 0;
                for (;;) {
                    std::unique_lock<std::mutex> lk(mtx_);
                    cvWork_.wait(lk, [&] { return stop_ || epoch_ != seen; });
                    if (stop_) return;
                    seen = epoch_;
                    const auto b = ranges_[w][0];
                    const auto e = ranges_[w][1];
                    auto fn = taskFn_;
                    void* ctx = taskCtx_;
                    lk.unlock();
                    if (b < e) fn(ctx, w, b, e);
                    lk.lock();
                    if (--pending_ == 0) cvDone_.notify_one();
                }
            });
        }
    }

    ~ThreadPool() {
        {
            std::lock_guard<std::mutex> lk(mtx_);
            stop_ = true;
        }
        cvWork_.notify_all();
        for (auto& t : threads_) {
            if (t.joinable()) t.join();
        }
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // Partition [0, count) across up to TotalThreads lanes.
    // `fn(std::size_t lane, std::size_t begin, std::size_t end)` runs concurrently.
    template <class F>
    void parallelFor(std::size_t count, F&& fn) {
        if (count == 0) return;
        if (count < 2) {
            fn(0, 0, count);
            return;
        }
        using Fn = std::remove_reference_t<F>;
        auto thunk = [](void* ctx, std::size_t lane, std::size_t b, std::size_t e) {
            (*static_cast<Fn*>(ctx))(lane, b, e);
        };
        const std::size_t chunk = (count + TotalThreads - 1) / TotalThreads;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            taskFn_ = thunk;
            taskCtx_ = &fn;
            for (std::size_t w = 0; w < TotalThreads; ++w) {
                const std::size_t b = std::min(count, w * chunk);
                const std::size_t e = (w + 1 == TotalThreads) ? count : std::min(count, b + chunk);
                ranges_[w][0] = b;
                ranges_[w][1] = e;
            }
            pending_ = Workers;
            ++epoch_;
        }
        cvWork_.notify_all();
        if (ranges_[Workers][0] < ranges_[Workers][1]) {
            fn(Workers, ranges_[Workers][0], ranges_[Workers][1]);
        }
        std::unique_lock<std::mutex> lk(mtx_);
        cvDone_.wait(lk, [&] { return pending_ == 0; });
    }

private:
    using Thunk = void (*)(void*, std::size_t, std::size_t, std::size_t);
    std::mutex mtx_;
    std::condition_variable cvWork_;
    std::condition_variable cvDone_;
    bool stop_ = false;
    std::uint64_t epoch_ = 0;
    std::size_t pending_ = 0;
    Thunk taskFn_ = nullptr;
    void* taskCtx_ = nullptr;
    std::size_t ranges_[TotalThreads][2]{};
    std::thread threads_[Workers];
};

inline ThreadPool& threadPool() {
    static ThreadPool pool;
    return pool;
}

} // namespace sim
