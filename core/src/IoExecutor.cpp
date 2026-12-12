#include "IoExecutor.h"

#include <utility>

namespace nmp::detail {

IoExecutor::~IoExecutor()
{
    stop();
}

void IoExecutor::start()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_) {
        return;
    }
    running_ = true;
    thread_ = std::thread(&IoExecutor::run, this);
}

void IoExecutor::stop()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) {
            return;
        }
        running_ = false;
        tasks_.clear();
    }
    cv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
    threadId_ = std::thread::id();
}

void IoExecutor::submit(std::function<void()> task)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) {
            return;
        }
        tasks_.push_back(std::move(task));
    }
    cv_.notify_one();
}

bool IoExecutor::onIoThread() const
{
    return threadId_ == std::this_thread::get_id();
}

void IoExecutor::run()
{
    threadId_ = std::this_thread::get_id();
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || !tasks_.empty(); });
            if (!running_) {
                return;
            }
            task = std::move(tasks_.front());
            tasks_.pop_front();
        }
        task();
    }
}

} // namespace nmp::detail
