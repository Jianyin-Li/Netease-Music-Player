#include "MpvPlayer.h"

#include <mpv/client.h>

#include <clocale>
#include <cstring>
#include <utility>

#include "Dispatcher.h"

namespace nmp {
namespace {

std::string mpvError(int code)
{
    const char* text = mpv_error_string(code);
    return text != nullptr ? std::string(text) : std::string("mpv error");
}

} // namespace

MpvPlayer::MpvPlayer(std::shared_ptr<detail::Dispatcher> dispatcher)
    : dispatcher_(std::move(dispatcher))
{
}

MpvPlayer::~MpvPlayer()
{
    stopEventThread();
}

bool MpvPlayer::init(std::string* error)
{
    return ensureInitialized(error);
}

bool MpvPlayer::ensureInitialized(std::string* error)
{
    // libmpv refuses to create a core unless LC_NUMERIC is "C"; both frontends
    // (and the user's environment) may have set it to a locale with commas.
    std::setlocale(LC_NUMERIC, "C");

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        if (mpv_ != nullptr) {
            return true;
        }
    }

    mpv_handle* handle = mpv_create();
    if (handle == nullptr) {
        if (error) {
            *error = "mpv_create() failed (is libmpv installed?)";
        }
        return false;
    }

    mpv_set_option_string(handle, "idle", "yes");
    mpv_set_option_string(handle, "vid", "no");
    mpv_set_option_string(handle, "terminal", "no");
    mpv_set_option_string(handle, "input-default-bindings", "no");
    mpv_set_option_string(handle, "osc", "no");
    mpv_set_option_string(handle, "load-scripts", "no");
    mpv_set_option_string(handle, "gapless-audio", "weak");

    const int rc = mpv_initialize(handle);
    if (rc < 0) {
        if (error) {
            *error = "mpv_initialize() failed: " + mpvError(rc);
        }
        mpv_destroy(handle);
        return false;
    }

    mpv_observe_property(handle, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle, 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(handle, 0, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(handle, 0, "volume", MPV_FORMAT_DOUBLE);

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        mpv_ = handle;
        state_.status = PlaybackStatus::Idle;
    }

    quit_ = false;
    mpv_set_wakeup_callback(handle, &MpvPlayer::onWakeup, this);
    startEventThread();
    return true;
}

void MpvPlayer::onWakeup(void* ctx)
{
    auto* self = static_cast<MpvPlayer*>(ctx);
    {
        std::lock_guard<std::mutex> lock(self->wakeMutex_);
        self->wakePending_ = true;
    }
    self->wakeCv_.notify_one();
}

void MpvPlayer::startEventThread()
{
    if (eventThread_.joinable()) {
        return;
    }
    eventThread_ = std::thread(&MpvPlayer::eventLoop, this);
}

void MpvPlayer::stopEventThread()
{
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        quit_ = true;
        wakePending_ = true;
    }
    wakeCv_.notify_all();

    if (eventThread_.joinable()) {
        eventThread_.join();
    }

    std::lock_guard<std::mutex> lock(stateMutex_);
    if (mpv_ != nullptr) {
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
    }
}

void MpvPlayer::eventLoop()
{
    while (!quit_) {
        {
            std::unique_lock<std::mutex> lock(wakeMutex_);
            wakeCv_.wait_for(lock, std::chrono::milliseconds(200), [this] {
                return wakePending_ || quit_.load();
            });
            wakePending_ = false;
        }
        if (quit_) {
            break;
        }

        for (;;) {
            mpv_event* event = mpv_wait_event(mpv_, 0);
            if (event == nullptr || event->event_id == MPV_EVENT_NONE) {
                break;
            }
            handleEvent(event);
            if (event->event_id == MPV_EVENT_SHUTDOWN) {
                quit_ = true;
                break;
            }
        }
    }
}

void MpvPlayer::handleEvent(const mpv_event* event)
{
    switch (event->event_id) {
    case MPV_EVENT_PROPERTY_CHANGE: {
        const auto* property = static_cast<const mpv_event_property*>(event->data);
        if (property == nullptr || property->data == nullptr || property->name == nullptr) {
            break;
        }
        const std::string name = property->name;

        if (name == "time-pos" && property->format == MPV_FORMAT_DOUBLE) {
            const double position = *static_cast<double*>(property->data);
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                state_.positionSec = position;
            }
            emitPosition(false);
        } else if (name == "duration" && property->format == MPV_FORMAT_DOUBLE) {
            const double duration = *static_cast<double*>(property->data);
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                state_.durationSec = duration;
            }
            emitState();
        } else if (name == "pause" && property->format == MPV_FORMAT_FLAG) {
            const bool paused = *static_cast<int*>(property->data) != 0;
            bool changed = false;
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                if (paused && state_.status == PlaybackStatus::Playing) {
                    state_.status = PlaybackStatus::Paused;
                    changed = true;
                } else if (!paused && state_.status == PlaybackStatus::Paused) {
                    state_.status = PlaybackStatus::Playing;
                    changed = true;
                }
            }
            if (changed) {
                emitState();
            }
        } else if (name == "volume" && property->format == MPV_FORMAT_DOUBLE) {
            const int volume = static_cast<int>(*static_cast<double*>(property->data) + 0.5);
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                state_.volume = volume;
            }
            emitState();
        }
        break;
    }
    case MPV_EVENT_FILE_LOADED:
        setStatus(PlaybackStatus::Playing);
        break;
    case MPV_EVENT_END_FILE: {
        const auto* end = static_cast<const mpv_event_end_file*>(event->data);
        PlaybackStatus current = PlaybackStatus::Idle;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            current = state_.status;
        }
        // Replacing the current track ends it with STOP; the following
        // FILE_LOADED event reports the real status, so do not flash Stopped.
        if (end != nullptr && end->reason == MPV_END_FILE_REASON_STOP
            && current == PlaybackStatus::Loading) {
            break;
        }
        if (end != nullptr && end->reason == MPV_END_FILE_REASON_ERROR) {
            setStatus(PlaybackStatus::Error, mpvError(end->error));
        } else {
            setStatus(PlaybackStatus::Stopped);
        }
        break;
    }
    case MPV_EVENT_SHUTDOWN:
        break;
    default:
        break;
    }
}

void MpvPlayer::setStatus(PlaybackStatus status, const std::string& error)
{
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        state_.status = status;
        state_.error = error;
        if (status == PlaybackStatus::Stopped || status == PlaybackStatus::Idle
            || status == PlaybackStatus::Loading) {
            state_.positionSec = 0.0;
            if (status != PlaybackStatus::Loading) {
                state_.durationSec = 0.0;
            }
        }
    }
    emitState();
    emitPosition(true);
}

void MpvPlayer::emitState()
{
    StateCallback callback;
    PlayerState snapshot;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        callback = stateCallback_;
        snapshot = state_;
    }
    if (!callback) {
        return;
    }
    dispatcher_->post([callback, snapshot] { callback(snapshot); });
}

void MpvPlayer::emitPosition(bool force)
{
    const auto now = std::chrono::steady_clock::now();
    if (!force && now - lastPositionEmit_ < std::chrono::seconds(1)) {
        return;
    }
    lastPositionEmit_ = now;

    StateCallback callback;
    PlayerState snapshot;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        callback = positionCallback_;
        snapshot = state_;
    }
    if (!callback) {
        return;
    }
    dispatcher_->post([callback, snapshot] { callback(snapshot); });
}

void MpvPlayer::play(const std::string& url)
{
    std::string error;
    if (!ensureInitialized(&error)) {
        setStatus(PlaybackStatus::Error, error);
        return;
    }
    setStatus(PlaybackStatus::Loading);
    command("loadfile", url.c_str(), "replace");
    command("set", "pause", "no");
}

void MpvPlayer::pause()
{
    command("set", "pause", "yes");
}

void MpvPlayer::resume()
{
    command("set", "pause", "no");
}

void MpvPlayer::stop()
{
    command("stop");
}

void MpvPlayer::seek(double seconds)
{
    const std::string value = std::to_string(seconds);
    command("seek", value.c_str(), "absolute");
}

void MpvPlayer::setVolume(int volume0to100)
{
    const int clamped = volume0to100 < 0 ? 0 : (volume0to100 > 100 ? 100 : volume0to100);
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        state_.volume = clamped;
    }
    if (mpv_ != nullptr) {
        double value = clamped;
        mpv_set_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &value);
    }
    emitState();
}

PlayerState MpvPlayer::state() const
{
    std::lock_guard<std::mutex> lock(stateMutex_);
    return state_;
}

void MpvPlayer::setPositionCallback(StateCallback callback)
{
    std::lock_guard<std::mutex> lock(stateMutex_);
    positionCallback_ = std::move(callback);
}

void MpvPlayer::setStateCallback(StateCallback callback)
{
    std::lock_guard<std::mutex> lock(stateMutex_);
    stateCallback_ = std::move(callback);
}

void MpvPlayer::command(const char* name,
                        const char* arg1,
                        const char* arg2,
                        const char* arg3)
{
    if (mpv_ == nullptr) {
        return;
    }
    const char* args[4] = { name, arg1, arg2, arg3 };
    mpv_command(mpv_, args);
}

} // namespace nmp
