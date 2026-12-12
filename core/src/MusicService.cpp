#include "MusicService.h"

#include <QString>
#include <QVariant>
#include <QVariantMap>

#include <memory>
#include <utility>

#include <apihelper.h>

#include "Dispatcher.h"
#include "IoExecutor.h"

namespace nmp {
namespace {

struct ApiFailure {
    int code = -1;
    std::string message;
};

/// ApiHelper is a QObject and keeps mutable state, so one instance per I/O
/// thread, created lazily, destroyed when that thread exits.
ApiHelper& apiHelper()
{
    static thread_local std::unique_ptr<ApiHelper> helper;
    if (!helper) {
        helper = std::make_unique<ApiHelper>();
    }
    return *helper;
}

void applyCookie(const std::string& cookie)
{
    const QString value = QString::fromStdString(cookie);
    if (apiHelper().cookie() != value) {
        apiHelper().set_cookie(value);
    }
}

/// QCloudMusicApi returns {"status": <http>, "body": {...}}; the body usually
/// carries its own "code". Collapse both into one failure value.
bool unwrap(const QVariantMap& ret, QVariantMap& body, ApiFailure& failure)
{
    body = ret.value(QStringLiteral("body")).toMap();
    const int status = ret.value(QStringLiteral("status")).toInt();
    const int code = body.value(QStringLiteral("code")).toInt();

    if (status == 200 && !body.isEmpty() && (code == 0 || code == 200)) {
        return true;
    }

    failure.code = code != 0 ? code : (status != 0 ? status : -1);
    failure.message = body.value(QStringLiteral("message")).toString().toStdString();
    if (failure.message.empty()) {
        failure.message = "API request failed (code " + std::to_string(failure.code) + ")";
    }
    return false;
}

bool callApi(const char* member, const QVariantMap& args, QVariantMap& body, ApiFailure& failure)
{
    const QString name = QString::fromLatin1(member);
    if (!apiHelper().memberList().contains(name)) {
        failure.code = -1;
        failure.message = "unknown API member: " + std::string(member);
        return false;
    }
    return unwrap(apiHelper().invoke(name, args), body, failure);
}

std::string joinArtists(const QVariant& list)
{
    const auto artists = list.toList();
    std::string joined;
    for (const auto& artist : artists) {
        const auto name = artist.toMap().value(QStringLiteral("name")).toString().toStdString();
        if (name.empty()) {
            continue;
        }
        if (!joined.empty()) {
            joined += " / ";
        }
        joined += name;
    }
    return joined;
}

std::string idOf(const QVariant& value)
{
    switch (static_cast<QMetaType::Type>(value.typeId())) {
    case QMetaType::Int:
    case QMetaType::LongLong:
    case QMetaType::UInt:
    case QMetaType::ULongLong:
    case QMetaType::Double:
        return std::to_string(value.toLongLong());
    default:
        return value.toString().toStdString();
    }
}

Song songFromMap(const QVariantMap& map)
{
    Song song;
    song.id = idOf(map.value(QStringLiteral("id")));
    song.name = map.value(QStringLiteral("name")).toString().toStdString();
    song.artists = joinArtists(map.value(QStringLiteral("ar")));
    song.album = map.value(QStringLiteral("al")).toMap().value(QStringLiteral("name")).toString().toStdString();
    song.durationMs = map.value(QStringLiteral("dt")).toInt();
    song.coverUrl = map.value(QStringLiteral("al"))
                        .toMap()
                        .value(QStringLiteral("picUrl"))
                        .toString()
                        .toStdString();
    return song;
}

std::vector<Song> songsFromList(const QVariant& list)
{
    std::vector<Song> songs;
    const auto values = list.toList();
    songs.reserve(static_cast<std::size_t>(values.size()));
    for (const auto& value : values) {
        songs.push_back(songFromMap(value.toMap()));
    }
    return songs;
}

Playlist playlistFromMap(const QVariantMap& map)
{
    Playlist playlist;
    playlist.id = idOf(map.value(QStringLiteral("id")));
    playlist.name = map.value(QStringLiteral("name")).toString().toStdString();
    playlist.coverUrl = map.value(QStringLiteral("coverImgUrl")).toString().toStdString();
    playlist.creator = map.value(QStringLiteral("creator"))
                           .toMap()
                           .value(QStringLiteral("nickname"))
                           .toString()
                           .toStdString();
    playlist.trackCount = map.value(QStringLiteral("trackCount")).toInt();
    return playlist;
}

LoginStatus parseLoginStatus(const QVariantMap& body)
{
    const auto profile = body.value(QStringLiteral("data"))
                             .toMap()
                             .value(QStringLiteral("profile"))
                             .toMap();
    LoginStatus status;
    status.loggedIn = !profile.isEmpty();
    status.userId = idOf(profile.value(QStringLiteral("userId")));
    status.nickname = profile.value(QStringLiteral("nickname")).toString().toStdString();
    status.avatarUrl = profile.value(QStringLiteral("avatarUrl")).toString().toStdString();
    return status;
}

/// login_status answers 301 when nobody is logged in; treat that as an empty
/// account instead of a transport failure.
LoginStatus currentLoginStatus(ApiFailure& failure)
{
    QVariantMap body;
    if (!callApi("login_status", {}, body, failure)) {
        if (failure.code == 301 || failure.code == -462) {
            failure = {};
            return {};
        }
        return {};
    }
    return parseLoginStatus(body);
}

} // namespace

MusicService::MusicService(detail::IoExecutor& io,
                           std::shared_ptr<detail::Dispatcher> dispatcher,
                           IConfigService& config)
    : io_(io)
    , dispatcher_(std::move(dispatcher))
    , config_(config)
{
}

void MusicService::search(const std::string& keywords,
                          int offset,
                          int limit,
                          SearchCallback callback)
{
    io_.submit([this, keywords, offset, limit, callback] {
        applyCookie(config_.getString("music.cookie"));

        QVariantMap args{
            { QStringLiteral("keywords"), QString::fromStdString(keywords) },
            { QStringLiteral("offset"), offset },
            { QStringLiteral("limit"), limit },
            { QStringLiteral("type"), 1 },
        };

        Result<SearchPage> result;
        QVariantMap body;
        ApiFailure failure;
        if (!callApi("cloudsearch", args, body, failure)) {
            result = Result<SearchPage>::fail(failure.code, failure.message);
        } else {
            const QVariantMap payload = body.value(QStringLiteral("result")).toMap();
            SearchPage page;
            page.songs = songsFromList(payload.value(QStringLiteral("songs")));
            page.total = payload.value(QStringLiteral("songCount")).toInt();
            page.hasMore = payload.value(QStringLiteral("hasMore")).toBool();
            result = Result<SearchPage>::ok(std::move(page));
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::songUrl(const std::string& songId,
                           const std::string& level,
                           SongUrlCallback callback)
{
    io_.submit([this, songId, level, callback] {
        applyCookie(config_.getString("music.cookie"));

        QVariantMap args{
            { QStringLiteral("id"), QString::fromStdString(songId) },
            { QStringLiteral("level"), QString::fromStdString(level.empty() ? "exhigh" : level) },
        };

        Result<SongUrl> result;
        QVariantMap body;
        ApiFailure failure;
        if (!callApi("song_url_v1", args, body, failure)) {
            result = Result<SongUrl>::fail(failure.code, failure.message);
        } else {
            const auto data = body.value(QStringLiteral("data")).toList();
            if (data.isEmpty()) {
                result = Result<SongUrl>::fail(404, "no url in response");
            } else {
                const auto item = data.first().toMap();
                SongUrl url;
                url.url = item.value(QStringLiteral("url")).toString().toStdString();
                url.bitrate = item.value(QStringLiteral("br")).toInt();
                url.size = item.value(QStringLiteral("size")).toInt();
                url.type = item.value(QStringLiteral("type")).toString().toStdString();
                if (url.url.empty()) {
                    result = Result<SongUrl>::fail(404, "track is not playable (VIP or region locked)");
                } else {
                    result = Result<SongUrl>::ok(std::move(url));
                }
            }
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::playlistDetail(const std::string& playlistId,
                                  PlaylistCallback callback)
{
    io_.submit([this, playlistId, callback] {
        applyCookie(config_.getString("music.cookie"));

        QVariantMap args{ { QStringLiteral("id"), QString::fromStdString(playlistId) } };

        Result<PlaylistDetail> result;
        QVariantMap body;
        ApiFailure failure;
        if (!callApi("playlist_detail", args, body, failure)) {
            result = Result<PlaylistDetail>::fail(failure.code, failure.message);
        } else {
            const auto map = body.value(QStringLiteral("playlist")).toMap();
            PlaylistDetail detail;
            detail.playlist.id = idOf(map.value(QStringLiteral("id")));
            detail.playlist.name = map.value(QStringLiteral("name")).toString().toStdString();
            detail.playlist.coverUrl = map.value(QStringLiteral("coverImgUrl")).toString().toStdString();
            detail.playlist.creator = map.value(QStringLiteral("creator"))
                                          .toMap()
                                          .value(QStringLiteral("nickname"))
                                          .toString()
                                          .toStdString();
            detail.playlist.trackCount = map.value(QStringLiteral("trackCount")).toInt();
            detail.songs = songsFromList(body.value(QStringLiteral("songs")));
            result = Result<PlaylistDetail>::ok(std::move(detail));
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::lyric(const std::string& songId, LyricCallback callback)
{
    io_.submit([this, songId, callback] {
        applyCookie(config_.getString("music.cookie"));

        QVariantMap args{ { QStringLiteral("id"), QString::fromStdString(songId) } };

        Result<Lyric> result;
        QVariantMap body;
        ApiFailure failure;
        if (!callApi("lyric", args, body, failure)) {
            result = Result<Lyric>::fail(failure.code, failure.message);
        } else {
            Lyric lyric;
            lyric.lrc = body.value(QStringLiteral("lrc"))
                            .toMap()
                            .value(QStringLiteral("lyric"))
                            .toString()
                            .toStdString();
            lyric.translatedLrc = body.value(QStringLiteral("tlyric"))
                                      .toMap()
                                      .value(QStringLiteral("lyric"))
                                      .toString()
                                      .toStdString();
            result = Result<Lyric>::ok(std::move(lyric));
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::loginStatus(LoginCallback callback)
{
    io_.submit([this, callback] {
        applyCookie(config_.getString("music.cookie"));

        Result<LoginStatus> result;
        QVariantMap body;
        ApiFailure failure;
        if (!callApi("login_status", {}, body, failure)) {
            // 301 is "not logged in", not a transport error.
            if (failure.code == 301 || failure.code == -462) {
                result = Result<LoginStatus>::ok(LoginStatus{});
            } else {
                result = Result<LoginStatus>::fail(failure.code, failure.message);
            }
        } else {
            result = Result<LoginStatus>::ok(parseLoginStatus(body));
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::setCookie(const std::string& cookie)
{
    config_.setString("music.cookie", cookie);
    io_.submit([cookie] { applyCookie(cookie); });
}

std::string MusicService::cookie() const
{
    return config_.getString("music.cookie");
}

void MusicService::qrLoginCreate(QrSessionCallback callback)
{
    io_.submit([this, callback] {
        applyCookie(config_.getString("music.cookie"));

        Result<QrLoginSession> result;
        QVariantMap body;
        ApiFailure failure;

        if (!callApi("login_qr_key", {}, body, failure)) {
            result = Result<QrLoginSession>::fail(failure.code, failure.message);
        } else {
            const QString key = body.value(QStringLiteral("data"))
                                    .toMap()
                                    .value(QStringLiteral("unikey"))
                                    .toString();
            if (key.isEmpty()) {
                result = Result<QrLoginSession>::fail(-1, "QR key is empty");
            } else {
                const QVariantMap args{ { QStringLiteral("key"), key } };
                if (!callApi("login_qr_create", args, body, failure)) {
                    result = Result<QrLoginSession>::fail(failure.code, failure.message);
                } else {
                    QrLoginSession session;
                    session.key = key.toStdString();
                    session.url = body.value(QStringLiteral("data"))
                                      .toMap()
                                      .value(QStringLiteral("qrurl"))
                                      .toString()
                                      .toStdString();
                    result = Result<QrLoginSession>::ok(std::move(session));
                }
            }
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::qrLoginCheck(const std::string& key, QrStatusCallback callback)
{
    io_.submit([this, key, callback] {
        applyCookie(config_.getString("music.cookie"));

        const QVariantMap args{ { QStringLiteral("key"), QString::fromStdString(key) } };
        const QVariantMap ret = apiHelper().invoke(QStringLiteral("login_qr_check"), args);
        const QVariantMap body = ret.value(QStringLiteral("body")).toMap();
        const int code = body.value(QStringLiteral("code")).toInt();

        Result<QrLoginStatus> result;
        QrLoginStatus status;
        bool known = true;
        switch (code) {
        case 800:
            status.state = QrLoginState::Expired;
            status.message = "二维码已过期";
            break;
        case 801:
            status.state = QrLoginState::Waiting;
            status.message = "等待扫码";
            break;
        case 802:
            status.state = QrLoginState::Scanned;
            status.message = "已扫码，请在手机上确认";
            break;
        case 803:
            status.state = QrLoginState::Confirmed;
            status.message = "登录成功";
            config_.setString("music.cookie", apiHelper().cookie().toStdString());
            break;
        default:
            known = false;
            break;
        }

        if (known) {
            result = Result<QrLoginStatus>::ok(status);
        } else {
            std::string message = body.value(QStringLiteral("message")).toString().toStdString();
            if (message.empty()) {
                message = "二维码登录失败 (" + std::to_string(code) + ")";
            }
            result = Result<QrLoginStatus>::fail(code != 0 ? code : -1, std::move(message));
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::loginCellphone(const std::string& phone,
                                  const std::string& password,
                                  LoginCallback callback)
{
    io_.submit([this, phone, password, callback] {
        applyCookie(config_.getString("music.cookie"));

        const QVariantMap args{
            { QStringLiteral("phone"), QString::fromStdString(phone) },
            { QStringLiteral("password"), QString::fromStdString(password) },
        };

        Result<LoginStatus> result;
        QVariantMap body;
        ApiFailure failure;
        if (!callApi("login_cellphone", args, body, failure)) {
            result = Result<LoginStatus>::fail(failure.code, failure.message);
        } else {
            config_.setString("music.cookie", apiHelper().cookie().toStdString());
            ApiFailure statusFailure;
            const LoginStatus status = currentLoginStatus(statusFailure);
            if (!status.loggedIn) {
                result = Result<LoginStatus>::fail(401,
                                                   statusFailure.message.empty()
                                                       ? "登录失败，请检查手机号或密码"
                                                       : statusFailure.message);
            } else {
                result = Result<LoginStatus>::ok(status);
            }
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::loginWithCookie(const std::string& cookie, LoginCallback callback)
{
    io_.submit([this, cookie, callback] {
        applyCookie(cookie);

        Result<LoginStatus> result;
        ApiFailure failure;
        const LoginStatus status = currentLoginStatus(failure);
        if (!status.loggedIn) {
            result = Result<LoginStatus>::fail(401,
                                               failure.message.empty() ? "Cookie 无效或已过期"
                                                                       : failure.message);
        } else {
            config_.setString("music.cookie", apiHelper().cookie().toStdString());
            result = Result<LoginStatus>::ok(status);
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::logout(LoginCallback callback)
{
    io_.submit([this, callback] {
        QVariantMap body;
        ApiFailure failure;
        callApi("logout", {}, body, failure); // best effort

        config_.setString("music.cookie", "");
        applyCookie("");

        const Result<LoginStatus> result = Result<LoginStatus>::ok(LoginStatus{});
        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::userPlaylists(PlaylistsCallback callback)
{
    io_.submit([this, callback] {
        applyCookie(config_.getString("music.cookie"));

        Result<std::vector<Playlist>> result;
        ApiFailure failure;
        const LoginStatus status = currentLoginStatus(failure);
        if (!status.loggedIn) {
            result = Result<std::vector<Playlist>>::fail(401, "未登录");
        } else {
            const QVariantMap args{
                { QStringLiteral("uid"), QString::fromStdString(status.userId) },
                { QStringLiteral("limit"), 100 },
                { QStringLiteral("offset"), 0 },
            };
            QVariantMap body;
            if (!callApi("user_playlist", args, body, failure)) {
                result = Result<std::vector<Playlist>>::fail(failure.code, failure.message);
            } else {
                std::vector<Playlist> playlists;
                const auto values = body.value(QStringLiteral("playlist")).toList();
                playlists.reserve(static_cast<std::size_t>(values.size()));
                for (const auto& value : values) {
                    playlists.push_back(playlistFromMap(value.toMap()));
                }
                result = Result<std::vector<Playlist>>::ok(std::move(playlists));
            }
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

void MusicService::dailySongs(SongListCallback callback)
{
    io_.submit([this, callback] {
        applyCookie(config_.getString("music.cookie"));

        Result<std::vector<Song>> result;
        QVariantMap body;
        ApiFailure failure;
        if (!callApi("recommend_songs", {}, body, failure)) {
            result = Result<std::vector<Song>>::fail(failure.code, failure.message);
        } else {
            result = Result<std::vector<Song>>::ok(songsFromList(
                body.value(QStringLiteral("data")).toMap().value(QStringLiteral("dailySongs"))));
        }

        dispatcher_->post([callback, result] {
            if (callback) {
                callback(result);
            }
        });
    });
}

} // namespace nmp
