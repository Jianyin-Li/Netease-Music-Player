#pragma once

#include <QMainWindow>

#include <functional>
#include <string>

#include "core/Types.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSlider;

namespace nmp {
class IConfigService;
class IMusicService;
class IPlayerService;
struct PlayerState;
} // namespace nmp

/// Qt frontend, MVP surface: search -> pick a track -> resolve URL -> play.
///
/// The window is deliberately thin: it owns no music logic, only widgets and
/// the marshalling of Core callbacks (which Core already delivered on the Qt
/// main thread through the dispatcher installed in main.cpp).
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(nmp::IMusicService& music,
               nmp::IPlayerService& player,
               nmp::IConfigService& config,
               QWidget* parent = nullptr);
    ~MainWindow() override;

private slots:
    void startSearch();
    void playSelected(QListWidgetItem* item);
    void togglePlayPause();
    void onVolumeChanged(int value);
    void onVolumeReleased();
    void onSeekRequested();

private:
    void playSong(const nmp::Song& song);
    void showSearchResult(const nmp::SearchPage& page);
    void applyState(const nmp::PlayerState& state);
    void applyPosition(const nmp::PlayerState& state);
    void setStatusMessage(const QString& text);

    static QString formatTime(double seconds);
    static QString displayTitle(const nmp::Song& song);

    nmp::IMusicService& music_;
    nmp::IPlayerService& player_;
    nmp::IConfigService& config_;

    QLineEdit* searchEdit_ = nullptr;
    QPushButton* searchButton_ = nullptr;
    QListWidget* resultList_ = nullptr;

    QPushButton* playPauseButton_ = nullptr;
    QLabel* nowPlayingLabel_ = nullptr;
    QSlider* positionSlider_ = nullptr;
    QLabel* timeLabel_ = nullptr;
    QSlider* volumeSlider_ = nullptr;
};
