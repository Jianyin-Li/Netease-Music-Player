#pragma once

#include <functional>
#include <string>

#include "core/Result.h"
#include "core/Types.h"

namespace nmp {

/// Read-side music data. All calls are asynchronous: work is queued on the
/// core I/O thread and the callback is delivered through the frontend's
/// dispatcher (Qt main thread / GLib idle / TUI queue).
class IMusicService {
public:
    using SearchCallback = std::function<void(const Result<SearchPage>&)>;
    using SongUrlCallback = std::function<void(const Result<SongUrl>&)>;
    using PlaylistCallback = std::function<void(const Result<PlaylistDetail>&)>;
    using LyricCallback = std::function<void(const Result<Lyric>&)>;
    using LoginCallback = std::function<void(const Result<LoginStatus>&)>;

    virtual ~IMusicService() = default;

    virtual void search(const std::string& keywords,
                        int offset,
                        int limit,
                        SearchCallback callback) = 0;

    /// level: "standard" | "higher" | "exhigh" | "lossless" | "hires"
    virtual void songUrl(const std::string& songId,
                         const std::string& level,
                         SongUrlCallback callback) = 0;

    virtual void playlistDetail(const std::string& playlistId,
                                PlaylistCallback callback) = 0;

    virtual void lyric(const std::string& songId, LyricCallback callback) = 0;

    virtual void loginStatus(LoginCallback callback) = 0;

    /// Persist an exported cookie string; empty clears the session.
    virtual void setCookie(const std::string& cookie) = 0;

    virtual std::string cookie() const = 0;
};

} // namespace nmp
