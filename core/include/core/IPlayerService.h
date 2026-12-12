#pragma once

#include <functional>
#include <string>

namespace nmp {

enum class PlaybackStatus {
    Idle,
    Loading,
    Playing,
    Paused,
    Stopped,
    Error,
};

struct PlayerState {
    PlaybackStatus status = PlaybackStatus::Idle;
    double positionSec = 0.0;
    double durationSec = 0.0;
    int volume = 100;
    std::string error;
};

/// Playback control. Commands are fire-and-forget and may be called from any
/// thread. State callbacks are delivered from the backend's event thread
/// unless the frontend installed a dispatcher on Core, in which case they are
/// already marshalled to the UI thread.
class IPlayerService {
public:
    using StateCallback = std::function<void(const PlayerState&)>;

    virtual ~IPlayerService() = default;

    virtual bool init(std::string* error) = 0;

    virtual void play(const std::string& url) = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop() = 0;
    virtual void seek(double seconds) = 0;
    virtual void setVolume(int volume0to100) = 0;

    virtual PlayerState state() const = 0;

    /// High-frequency progress updates (throttled, ~1 Hz).
    virtual void setPositionCallback(StateCallback callback) = 0;

    /// Status / volume / duration changes.
    virtual void setStateCallback(StateCallback callback) = 0;
};

} // namespace nmp
