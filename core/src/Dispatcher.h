#pragma once

#include <functional>
#include <mutex>

#include "core/Core.h" // nmp::PostFn

namespace nmp::detail {

/// Thread-safe holder for the frontend's UI-thread dispatcher.
///
/// Services capture the box, not the current function, so a frontend can
/// install (or replace) its dispatcher after Core::init() and still have
/// already-queued results delivered on the right thread.
class Dispatcher {
public:
    void set(PostFn fn)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        fn_ = std::move(fn);
    }

    bool installed() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return static_cast<bool>(fn_);
    }

    /// Never throws; exceptions from the callback are swallowed.
    void post(std::function<void()> fn) const
    {
        PostFn dispatcher;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            dispatcher = fn_;
        }
        if (!dispatcher) {
            try {
                fn();
            } catch (...) {
            }
            return;
        }
        try {
            dispatcher(std::move(fn));
        } catch (...) {
        }
    }

private:
    mutable std::mutex mutex_;
    PostFn fn_;
};

} // namespace nmp::detail
