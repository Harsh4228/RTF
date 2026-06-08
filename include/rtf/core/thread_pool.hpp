#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

namespace rtf {

/// Fixed-size thread pool.  Tasks posted via enqueue() are executed by worker
/// threads.  stop() (or the destructor) drains in-flight work and joins all
/// workers cleanly using std::jthread / std::stop_token.
class ThreadPool {
public:
    explicit ThreadPool(size_t threads = std::thread::hardware_concurrency());
    ~ThreadPool();

    /// Post a callable to the pool.  Safe to call from any thread.
    template<typename F>
    void enqueue(F&& task);

    /// Signal all workers to finish their current task and exit.
    void stop();

private:
    std::vector<std::jthread>          workers_;
    std::queue<std::function<void()>>  tasks_;
    std::mutex                         mutex_;
    std::condition_variable_any        cv_;
    std::atomic<bool>                  stop_{false};

    void worker_loop(std::stop_token st);
};

// ── Template definition ───────────────────────────────────────────────────────

template<typename F>
void ThreadPool::enqueue(F&& task) {
    {
        std::lock_guard lk(mutex_);
        tasks_.emplace(std::forward<F>(task));
    }
    cv_.notify_one();
}

} // namespace rtf
