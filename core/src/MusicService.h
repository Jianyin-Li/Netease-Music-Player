#pragma once

#include <memory>
#include <string>

#include "core/IConfigService.h"
#include "core/IMusicService.h"

namespace nmp::detail {
class IoExecutor;
class Dispatcher;
} // namespace nmp::detail

namespace nmp {

/// QCloudMusicApi-backed implementation of IMusicService.
///
/// All Qt objects (ApiHelper, QVariantMap results) stay on the I/O thread; only
/// the plain structs from Types.h cross the thread boundary.
class MusicService final : public IMusicService {
public:
    MusicService(detail::IoExecutor& io,
                 std::shared_ptr<detail::Dispatcher> dispatcher,
                 IConfigService& config);

    void search(const std::string& keywords,
                int offset,
                int limit,
                SearchCallback callback) override;

    void songUrl(const std::string& songId,
                 const std::string& level,
                 SongUrlCallback callback) override;

    void playlistDetail(const std::string& playlistId,
                        PlaylistCallback callback) override;

    void lyric(const std::string& songId, LyricCallback callback) override;

    void loginStatus(LoginCallback callback) override;

    void qrLoginCreate(QrSessionCallback callback) override;
    void qrLoginCheck(const std::string& key, QrStatusCallback callback) override;
    void loginCellphone(const std::string& phone,
                        const std::string& password,
                        LoginCallback callback) override;
    void loginWithCookie(const std::string& cookie, LoginCallback callback) override;
    void logout(LoginCallback callback) override;
    void userPlaylists(PlaylistsCallback callback) override;
    void dailySongs(SongListCallback callback) override;

    void setCookie(const std::string& cookie) override;
    std::string cookie() const override;

private:
    detail::IoExecutor& io_;
    std::shared_ptr<detail::Dispatcher> dispatcher_;
    IConfigService& config_;
};

} // namespace nmp
