#pragma once

#include <QMainWindow>

#include <string>
#include <vector>

#include "core/IPlayerService.h"
#include "core/Lyric.h"
#include "core/Types.h"

class QKeyEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSlider;

class MprisService;

namespace nmp {
class IConfigService;
class IMusicService;
class IPlayerService;
struct PlayerState;
} // namespace nmp

/// Qt frontend. The window owns widgets and the authenticated browsing state
/// (song list vs playlist list); all music logic stays in Core.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(nmp::IMusicService& music,
               nmp::IPlayerService& player,
               nmp::IConfigService& config,
               QWidget* parent = nullptr);
    ~MainWindow() override;

    /// MPRIS adaptor surface (org.mpris.MediaPlayer2.Player).
    nmp::PlayerState mprisState() const;
    nmp::Song currentSong() const;
    bool canGoNext() const;
    bool canGoPrevious() const;
    void mprisPlay();
    void mprisPause();
    void mprisPlayPause();
    void mprisStop();
    void mprisNext();
    void mprisPrevious();
    void mprisSeekTo(double seconds);
    void mprisSetVolume(int volume);
    void mprisRaise();

private slots:
    void startSearch();
    void onItemActivated(QListWidgetItem* item);
    void togglePlayPause();
    void onVolumeChanged(int value);
    void onVolumeReleased();
    void onSeekRequested();
    void onAccountClicked();
    void onDailyClicked();
    void onPlaylistsClicked();
    void refreshAccount();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void playSong(const nmp::Song& song);
    void playIndex(int index);
    void playNext();
    void playPrevious();
    void showSongs(const std::vector<nmp::Song>& songs, const QString& statusText);
    void showPlaylists(const std::vector<nmp::Playlist>& playlists);
    void openPlaylist(const QString& playlistId);
    void applyState(const nmp::PlayerState& state);
    void applyPosition(const nmp::PlayerState& state);
    void updateLyric(double positionSec);
    void setStatusMessage(const QString& text);
    void updateAccountButton(bool loggedIn, const std::string& nickname);

    static QString formatTime(double seconds);
    static QString displayTitle(const nmp::Song& song);

    nmp::IMusicService& music_;
    nmp::IPlayerService& player_;
    nmp::IConfigService& config_;

    QLineEdit* searchEdit_ = nullptr;
    QPushButton* searchButton_ = nullptr;
    QPushButton* accountButton_ = nullptr;
    QPushButton* dailyButton_ = nullptr;
    QPushButton* playlistsButton_ = nullptr;
    QListWidget* resultList_ = nullptr;

    QPushButton* playPreviousButton_ = nullptr;
    QPushButton* playPauseButton_ = nullptr;
    QPushButton* playNextButton_ = nullptr;
    QLabel* nowPlayingLabel_ = nullptr;
    QLabel* lyricLabel_ = nullptr;
    QSlider* positionSlider_ = nullptr;
    QLabel* timeLabel_ = nullptr;
    QSlider* volumeSlider_ = nullptr;

    std::vector<nmp::Song> songs_;
    std::vector<nmp::LyricLine> lyricLines_;
    nmp::Song currentSong_;
    std::string currentSongId_;
    std::string currentUrl_;
    int currentIndex_ = -1;
    int lyricIndex_ = -1;
    bool songListMode_ = true;
    bool loggedIn_ = false;

#ifdef NMP_HAS_MPRIS
    MprisService* mpris_ = nullptr;
#endif
};
