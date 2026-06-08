#include "rtf/core/thread_pool.hpp"

namespace rtf {

ThreadPool::ThreadPool(size_t threads) {
    if (threads == 0) threads = 1;
    workers_.reserve(threads);
    for (size_t i = 0; i < threads; ++i) {
        workers_.emplace_back([this](std::stop_token st) {
            worker_loop(st);
        });
    }
}

ThreadPool::~ThreadPool() {
    stop();
}

void ThreadPool::stop() {
    stop_.store(true, std::memory_order_release);
    cv_.notify_all();
    // std::jthread destructors will request_stop() + join()
    workers_.clear();
}

void ThreadPool::worker_loop(std::stop_token st) {
    while (true) {
        std::function<void()> task;

        {
            std::unique_lock lk(mutex_);

            // Wait until there is a task OR we are asked to stop.
            cv_.wait(lk, st, [this] {
                return !tasks_.empty() || stop_.load(std::memory_order_acquire);
            });

            // Drain remaining tasks even after stop_ is set.
            if (tasks_.empty()) {
                if (stop_.load(std::memory_order_acquire) || st.stop_requested())
                    return;
                continue;
            }

            task = std::move(tasks_.front());
            tasks_.pop();
        }

        task();
    }
}

} // namespace rtf
