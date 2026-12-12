#pragma once

#include <string>
#include <vector>

namespace nmp {

struct Song {
    std::string id;
    std::string name;
    std::string artists; // "Artist A / Artist B"
    std::string album;
    int durationMs = 0;
    std::string coverUrl;
};

struct SearchPage {
    std::vector<Song> songs;
    int total = 0;
    bool hasMore = false;
};

struct SongUrl {
    std::string url;
    int bitrate = 0;
    int size = 0;
    std::string type;
};

struct Playlist {
    std::string id;
    std::string name;
    std::string coverUrl;
    std::string creator;
    int trackCount = 0;
};

struct PlaylistDetail {
    Playlist playlist;
    std::vector<Song> songs;
};

struct Lyric {
    std::string lrc;
    std::string translatedLrc;
};

struct LoginStatus {
    bool loggedIn = false;
    std::string userId;
    std::string nickname;
    std::string avatarUrl;
};

/// QR login flow (same behaviour as the official client):
///   create -> poll check every ~2 s -> Confirmed when the phone taps 确认.
enum class QrLoginState {
    Waiting,   // 801: QR shown, not scanned yet
    Scanned,   // 802: scanned, waiting for confirmation
    Confirmed, // 803: login accepted, cookies persisted
    Expired,   // 800: QR expired, ask for a new one
    Error,
};

struct QrLoginSession {
    std::string key;
    std::string url;
};

struct QrLoginStatus {
    QrLoginState state = QrLoginState::Waiting;
    std::string message;
};

} // namespace nmp
