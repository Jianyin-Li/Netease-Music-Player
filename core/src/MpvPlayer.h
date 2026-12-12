#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "core/IPlayerService.h"

struct mpv_handle;
struct mpv_event;

namespace nmp::detail {
class Dispatcher;
}

namespace nmp {

/// libmpv-backed player.
///
/// libmpv brings its own ffmpeg build and audio output (PulseAudio / PipeWire /
/// ALSA / WASAPI), so playback behaviour does not depend on which GStreamer
/// plugins the user happens to have. The GTK frontend uses the same backend.
class MpvPlayer final : public IPlayerService {
public:
    explicit MpvPlayer(std::shared_ptr<detail::Dispatcher> dispatcher);
    ~MpvPlayer() override;

    bool init(std::string* error) override;

    void play(const std::string& url) override;
    void pause() override;
    void resume() override;
    void stop() override;
    void seek(double seconds) override;
    void setVolume(int volume0to100) override;

    PlayerState state() const override;

    void setPositionCallback(StateCallback callback) override;
    void setStateCallback(StateCallback callback) override;

private:
    bool ensureInitialized(std::string* error);
    void startEventThread();
    void stopEventThread();
    void eventLoop();
    void handleEvent(const mpv_event* event);

    void setStatus(PlaybackStatus status, const std::string& error = {});
    void emitState();
    void emitPosition(bool force);

    void command(const char* name,
                 const char* arg1 = nullptr,
                 const char* arg2 = nullptr,
                 const char* arg3 = nullptr);

    static void onWakeup(void* ctx);

    std::shared_ptr<detail::Dispatcher> dispatcher_;
    mpv_handle* mpv_ = nullptr;
    std::thread eventThread_;

    std::atomic<bool> quit_{ false };
    std::mutex wakeMutex_;
    std::condition_variable wakeCv_;
    bool wakePending_ = false;

    mutable std::mutex stateMutex_;
    PlayerState state_;
    StateCallback stateCallback_;
    StateCallback positionCallback_;

    std::chrono::steady_clock::time_point lastPositionEmit_{};
};

} // namespace nmp
