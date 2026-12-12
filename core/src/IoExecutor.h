#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace nmp::detail {

/// Single background thread that serialises all QCloudMusicApi traffic.
///
/// A single thread (instead of a pool) is deliberate: ApiHelper keeps mutable
/// state (cookie, proxy) and its Request helper runs a nested event loop, so
/// concurrent invocations buy little and cost a lot of reasoning. Everything
/// here is queue-based and therefore cancellable at task granularity.
class IoExecutor {
public:
    IoExecutor() = default;
    ~IoExecutor();

    IoExecutor(const IoExecutor&) = delete;
    IoExecutor& operator=(const IoExecutor&) = delete;

    void start();
    void stop();

    void submit(std::function<void()> task);

    bool onIoThread() const;

private:
    void run();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> tasks_;
    bool running_ = false;
    std::thread thread_;
    std::thread::id threadId_;
};

} // namespace nmp::detail
