#pragma once

#include <functional>
#include <string>
#include <vector>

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
    using QrSessionCallback = std::function<void(const Result<QrLoginSession>&)>;
    using QrStatusCallback = std::function<void(const Result<QrLoginStatus>&)>;
    using PlaylistsCallback = std::function<void(const Result<std::vector<Playlist>>&)>;
    using SongListCallback = std::function<void(const Result<std::vector<Song>>&)>;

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

    /// Start the QR flow: returns the URL to render plus the polling key.
    virtual void qrLoginCreate(QrSessionCallback callback) = 0;

    /// Poll once; the frontend drives the 2 s timer.
    virtual void qrLoginCheck(const std::string& key, QrStatusCallback callback) = 0;

    /// Password login (password is md5-hashed inside the API layer).
    virtual void loginCellphone(const std::string& phone,
                                const std::string& password,
                                LoginCallback callback) = 0;

    /// Import a cookie exported from a browser / another client, then verify it.
    virtual void loginWithCookie(const std::string& cookie, LoginCallback callback) = 0;

    virtual void logout(LoginCallback callback) = 0;

    /// Playlists of the logged-in user (first entry is usually 我喜欢的音乐).
    virtual void userPlaylists(PlaylistsCallback callback) = 0;

    /// Daily recommendation list ("每日推荐").
    virtual void dailySongs(SongListCallback callback) = 0;

    /// Persist an exported cookie string; empty clears the session.
    virtual void setCookie(const std::string& cookie) = 0;

    virtual std::string cookie() const = 0;
};

} // namespace nmp
