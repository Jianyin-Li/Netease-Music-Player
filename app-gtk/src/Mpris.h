#pragma once

#include <functional>
#include <string>

namespace nmp::gtk {

/// Immutable view of the player, produced on the GTK main thread for D-Bus.
struct MprisSnapshot {
    std::string playbackStatus; // "Playing" | "Paused" | "Stopped"
    std::string trackId;
    std::string title;
    std::string artists; // "A / B"
    std::string album;
    std::string artUrl;
    long long lengthUs = 0;
    double positionSec = 0.0;
    int volume = 0; // 0..100
    bool canPlay = false;
    bool canGoNext = false;
    bool canGoPrevious = false;
};

struct MprisActions {
    std::function<void()> play;
    std::function<void()> pause;
    std::function<void()> playPause;
    std::function<void()> stop;
    std::function<void()> next;
    std::function<void()> previous;
    std::function<void(double)> seekTo;
    std::function<void(int)> setVolume;
    std::function<void()> raise;
    std::function<void()> quit;
};

/// MPRIS v2 service for the GTK frontend (org.mpris.MediaPlayer2.Player).
///
/// D-Bus calls are delivered through the GTK main loop, so the actions and the
/// snapshot run on the UI thread.
class MprisService {
public:
    MprisService(std::function<MprisSnapshot()> snapshot, MprisActions actions);
    ~MprisService();

    MprisService(const MprisService&) = delete;
    MprisService& operator=(const MprisService&) = delete;

    bool start(const char* busName, const char* desktopEntry);
    void notify();

    struct Impl;

private:
    Impl* impl_;
};

} // namespace nmp::gtk
