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

} // namespace nmp
