#include "MainWindow.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QStyle>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <utility>

#include "LoginDialog.h"
#ifdef NMP_HAS_MPRIS
#include "Mpris.h"
#endif
#include "core/IConfigService.h"
#include "core/IMusicService.h"
#include "core/IPlayerService.h"

namespace {

constexpr int kKindRole = Qt::UserRole;      // 0 = song, 1 = playlist
constexpr int kIdRole = Qt::UserRole + 1;

enum ItemKind { SongItem = 0, PlaylistItem = 1 };

QString toQString(const std::string& value)
{
    return QString::fromStdString(value);
}

} // namespace

MainWindow::MainWindow(nmp::IMusicService& music,
                       nmp::IPlayerService& player,
                       nmp::IConfigService& config,
                       QWidget* parent)
    : QMainWindow(parent)
    , music_(music)
    , player_(player)
    , config_(config)
{
    setWindowTitle(QStringLiteral("Simple NE Music"));
    resize(900, 640);

    auto* toolbar = addToolBar(QStringLiteral("导航"));
    toolbar->setMovable(false);
    accountButton_ = new QPushButton(QStringLiteral("登录"), this);
    dailyButton_ = new QPushButton(QStringLiteral("每日推荐"), this);
    playlistsButton_ = new QPushButton(QStringLiteral("我的歌单"), this);
    toolbar->addWidget(accountButton_);
    toolbar->addWidget(dailyButton_);
    toolbar->addWidget(playlistsButton_);

    auto* central = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(12, 12, 12, 8);
    rootLayout->setSpacing(8);

    // --- search row ---------------------------------------------------------
    auto* searchRow = new QHBoxLayout;
    searchEdit_ = new QLineEdit(central);
    searchEdit_->setMinimumWidth(260);
    searchEdit_->setPlaceholderText(QStringLiteral("搜索歌曲，回车开始"));
    searchEdit_->setClearButtonEnabled(true);
    searchButton_ = new QPushButton(QStringLiteral("搜索"), central);
    searchButton_->setDefault(true);
    searchRow->addWidget(searchEdit_, 1);
    searchRow->addWidget(searchButton_);
    rootLayout->addLayout(searchRow);

    // --- results ------------------------------------------------------------
    resultList_ = new QListWidget(central);
    resultList_->setAlternatingRowColors(true);
    resultList_->setUniformItemSizes(true);
    rootLayout->addWidget(resultList_, 1);

    // --- transport bar ------------------------------------------------------
    auto* transport = new QHBoxLayout;
    transport->setSpacing(10);

    playPreviousButton_ = new QPushButton(central);
    playPreviousButton_->setIcon(style()->standardIcon(QStyle::SP_MediaSkipBackward));
    playPreviousButton_->setToolTip(QStringLiteral("上一曲"));
    playPreviousButton_->setFixedWidth(32);
    transport->addWidget(playPreviousButton_);

    playPauseButton_ = new QPushButton(QStringLiteral("播放"), central);
    playPauseButton_->setFixedWidth(72);
    transport->addWidget(playPauseButton_);

    playNextButton_ = new QPushButton(central);
    playNextButton_->setIcon(style()->standardIcon(QStyle::SP_MediaSkipForward));
    playNextButton_->setToolTip(QStringLiteral("下一曲"));
    playNextButton_->setFixedWidth(32);
    transport->addWidget(playNextButton_);

    auto* infoBox = new QVBoxLayout;
    infoBox->setSpacing(2);

    nowPlayingLabel_ = new QLabel(QStringLiteral("未在播放"), central);
    nowPlayingLabel_->setMinimumWidth(180);
    nowPlayingLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoBox->addWidget(nowPlayingLabel_);

    lyricLabel_ = new QLabel(central);
    lyricLabel_->setWordWrap(false);
    lyricLabel_->setStyleSheet(QStringLiteral("color: palette(mid);"));
    lyricLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoBox->addWidget(lyricLabel_);

    transport->addLayout(infoBox, 1);

    positionSlider_ = new QSlider(Qt::Horizontal, central);
    positionSlider_->setRange(0, 0);
    positionSlider_->setSingleStep(1);
    positionSlider_->setPageStep(10);
    transport->addWidget(positionSlider_, 2);

    timeLabel_ = new QLabel(QStringLiteral("00:00 / 00:00"), central);
    timeLabel_->setMinimumWidth(96);
    timeLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    transport->addWidget(timeLabel_);

    volumeSlider_ = new QSlider(Qt::Horizontal, central);
    volumeSlider_->setRange(0, 100);
    volumeSlider_->setFixedWidth(120);
    volumeSlider_->setToolTip(QStringLiteral("音量"));
    transport->addWidget(volumeSlider_);

    rootLayout->addLayout(transport);
    setCentralWidget(central);

    // --- wiring -------------------------------------------------------------
    connect(searchButton_, &QPushButton::clicked, this, &MainWindow::startSearch);
    connect(searchEdit_, &QLineEdit::returnPressed, this, &MainWindow::startSearch);
    connect(resultList_, &QListWidget::itemDoubleClicked, this, &MainWindow::onItemActivated);
    connect(playPreviousButton_, &QPushButton::clicked, this, &MainWindow::playPrevious);
    connect(playPauseButton_, &QPushButton::clicked, this, &MainWindow::togglePlayPause);
    connect(playNextButton_, &QPushButton::clicked, this, &MainWindow::playNext);
    connect(positionSlider_, &QSlider::sliderReleased, this, &MainWindow::onSeekRequested);
    connect(volumeSlider_, &QSlider::valueChanged, this, &MainWindow::onVolumeChanged);
    connect(volumeSlider_, &QSlider::sliderReleased, this, &MainWindow::onVolumeReleased);
    connect(accountButton_, &QPushButton::clicked, this, &MainWindow::onAccountClicked);
    connect(dailyButton_, &QPushButton::clicked, this, &MainWindow::onDailyClicked);
    connect(playlistsButton_, &QPushButton::clicked, this, &MainWindow::onPlaylistsClicked);

    // Scoped to the results list so typing spaces in the search box works;
    // keyPressEvent() below covers the remaining widgets.
    auto* spaceShortcut = new QShortcut(QKeySequence(Qt::Key_Space), resultList_);
    spaceShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(spaceShortcut, &QShortcut::activated, this, &MainWindow::togglePlayPause);

    const int volume = std::clamp(config_.getInt("playback.volume", 80), 0, 100);
    volumeSlider_->setValue(volume);
    player_.setVolume(volume);

    player_.setStateCallback([this](const nmp::PlayerState& state) { applyState(state); });
    player_.setPositionCallback([this](const nmp::PlayerState& state) { applyPosition(state); });

    std::string error;
    if (!player_.init(&error)) {
        setStatusMessage(QStringLiteral("播放后端初始化失败：%1").arg(toQString(error)));
    } else {
        setStatusMessage(QStringLiteral("就绪"));
    }

#ifdef NMP_HAS_MPRIS
    mpris_ = new MprisService(this, this);
#endif

    searchEdit_->setFocus();
    refreshAccount();
}

MainWindow::~MainWindow()
{
    player_.setStateCallback(nullptr);
    player_.setPositionCallback(nullptr);
    config_.setInt("playback.volume", volumeSlider_->value());
}

void MainWindow::startSearch()
{
    const QString keywords = searchEdit_->text().trimmed();
    if (keywords.isEmpty()) {
        return;
    }

    setStatusMessage(QStringLiteral("搜索中…"));
    music_.search(keywords.toStdString(), 0, 50, [this](const nmp::Result<nmp::SearchPage>& result) {
        if (!result.success) {
            setStatusMessage(QStringLiteral("搜索失败：%1").arg(toQString(result.message)));
            return;
        }
        showSongs(result.value.songs,
                  QStringLiteral("找到 %1 首歌曲").arg(static_cast<int>(result.value.songs.size())));
    });
}

void MainWindow::showSongs(const std::vector<nmp::Song>& songs, const QString& statusText)
{
    resultList_->clear();
    songs_ = songs;
    songListMode_ = true;
    currentIndex_ = -1;

    for (const auto& song : songs_) {
        auto* item = new QListWidgetItem(displayTitle(song), resultList_);
        item->setData(kKindRole, SongItem);
        item->setData(kIdRole, toQString(song.id));
    }
    setStatusMessage(statusText);
}

void MainWindow::showPlaylists(const std::vector<nmp::Playlist>& playlists)
{
    resultList_->clear();
    songs_.clear();
    songListMode_ = false;
    currentIndex_ = -1;

    for (const auto& playlist : playlists) {
        auto* item = new QListWidgetItem(
            QStringLiteral("%1  ·  %2 首").arg(toQString(playlist.name)).arg(playlist.trackCount),
            resultList_);
        item->setData(kKindRole, PlaylistItem);
        item->setData(kIdRole, toQString(playlist.id));
    }
    setStatusMessage(QStringLiteral("共 %1 个歌单，双击打开")
                         .arg(static_cast<int>(playlists.size())));
}

void MainWindow::onItemActivated(QListWidgetItem* item)
{
    if (item == nullptr) {
        return;
    }

    const int kind = item->data(kKindRole).toInt();
    if (kind == PlaylistItem) {
        openPlaylist(item->data(kIdRole).toString());
        return;
    }

    playIndex(resultList_->row(item));
}

void MainWindow::playIndex(int index)
{
    if (index < 0 || static_cast<std::size_t>(index) >= songs_.size()) {
        return;
    }
    currentIndex_ = index;
    playSong(songs_[static_cast<std::size_t>(index)]);
}

void MainWindow::playNext()
{
    if (canGoNext()) {
        playIndex(currentIndex_ + 1);
    }
}

void MainWindow::playPrevious()
{
    if (currentIndex_ > 0) {
        playIndex(currentIndex_ - 1);
        return;
    }
    player_.seek(0.0);
}

void MainWindow::openPlaylist(const QString& playlistId)
{
    setStatusMessage(QStringLiteral("加载歌单…"));
    music_.playlistDetail(playlistId.toStdString(),
                          [this](const nmp::Result<nmp::PlaylistDetail>& result) {
                              if (!result.success) {
                                  setStatusMessage(QStringLiteral("加载歌单失败：%1")
                                                       .arg(toQString(result.message)));
                                  return;
                              }
                              showSongs(result.value.songs,
                                        QStringLiteral("%1 · %2 首")
                                            .arg(toQString(result.value.playlist.name))
                                            .arg(static_cast<int>(result.value.songs.size())));
                          });
}

void MainWindow::playSong(const nmp::Song& song)
{
    const std::string level = config_.getString("music.level", "exhigh");
    setStatusMessage(QStringLiteral("获取播放地址…"));

    currentSongId_ = song.id;
    currentSong_ = song;
    currentUrl_.clear();
    lyricLines_.clear();
    lyricIndex_ = -1;
    lyricLabel_->clear();
#ifdef NMP_HAS_MPRIS
    if (mpris_ != nullptr) {
        mpris_->notifyPlayerState();
    }
#endif

    music_.songUrl(song.id,
                   level,
                   [this, song](const nmp::Result<nmp::SongUrl>& result) {
                       if (!result.success) {
                           setStatusMessage(QStringLiteral("无法播放：%1")
                                                .arg(toQString(result.message)));
                           return;
                       }
                       nowPlayingLabel_->setText(displayTitle(song));
                       currentUrl_ = result.value.url;
                       player_.play(result.value.url);
                       setStatusMessage(QStringLiteral("正在播放"));
                   });

    const std::string songId = song.id;
    music_.lyric(songId, [this, songId](const nmp::Result<nmp::Lyric>& result) {
        if (!result.success || songId != currentSongId_) {
            return;
        }
        lyricLines_ = nmp::parseLyric(result.value.lrc, result.value.translatedLrc);
        lyricIndex_ = -1;
        updateLyric(player_.state().positionSec);
    });
}

void MainWindow::togglePlayPause()
{
    const nmp::PlayerState state = player_.state();
    switch (state.status) {
    case nmp::PlaybackStatus::Playing:
        player_.pause();
        break;
    case nmp::PlaybackStatus::Paused:
    case nmp::PlaybackStatus::Stopped:
    case nmp::PlaybackStatus::Idle:
        player_.resume();
        break;
    default:
        break;
    }
}

void MainWindow::applyState(const nmp::PlayerState& state)
{
    switch (state.status) {
    case nmp::PlaybackStatus::Playing:
        playPauseButton_->setText(QStringLiteral("暂停"));
        break;
    case nmp::PlaybackStatus::Paused:
        playPauseButton_->setText(QStringLiteral("继续"));
        break;
    case nmp::PlaybackStatus::Loading:
        playPauseButton_->setText(QStringLiteral("加载中"));
        break;
    case nmp::PlaybackStatus::Error:
        playPauseButton_->setText(QStringLiteral("播放"));
        setStatusMessage(QStringLiteral("播放出错：%1").arg(toQString(state.error)));
        break;
    default:
        playPauseButton_->setText(QStringLiteral("播放"));
        break;
    }

    if (state.durationSec > 0.5) {
        positionSlider_->setRange(0, static_cast<int>(state.durationSec));
    }
    timeLabel_->setText(QStringLiteral("%1 / %2")
                            .arg(formatTime(state.positionSec), formatTime(state.durationSec)));

#ifdef NMP_HAS_MPRIS
    if (mpris_ != nullptr) {
        mpris_->notifyPlayerState();
    }
#endif
}

void MainWindow::applyPosition(const nmp::PlayerState& state)
{
    if (!positionSlider_->isSliderDown() && state.durationSec > 0.5) {
        positionSlider_->setValue(static_cast<int>(state.positionSec));
    }
    timeLabel_->setText(QStringLiteral("%1 / %2")
                            .arg(formatTime(state.positionSec), formatTime(state.durationSec)));
    updateLyric(state.positionSec);
}

void MainWindow::updateLyric(double positionSec)
{
    const int index = nmp::lyricIndexAt(lyricLines_, positionSec);
    if (index == lyricIndex_) {
        return;
    }
    lyricIndex_ = index;
    if (index < 0 || static_cast<std::size_t>(index) >= lyricLines_.size()) {
        lyricLabel_->clear();
        return;
    }

    const nmp::LyricLine& line = lyricLines_[static_cast<std::size_t>(index)];
    QString text = toQString(line.text);
    if (!line.translation.empty() && line.translation != line.text) {
        text += QStringLiteral("  ·  ") + toQString(line.translation);
    }
    lyricLabel_->setText(text);
}

void MainWindow::onSeekRequested()
{
    player_.seek(static_cast<double>(positionSlider_->value()));
}

void MainWindow::onVolumeChanged(int value)
{
    player_.setVolume(value);
}

void MainWindow::onVolumeReleased()
{
    config_.setInt("playback.volume", volumeSlider_->value());
}

void MainWindow::onAccountClicked()
{
    if (!loggedIn_) {
        auto* dialog = new LoginDialog(music_, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &LoginDialog::loggedIn, this, [this] {
            refreshAccount();
            setStatusMessage(QStringLiteral("登录成功"));
        });
        dialog->open();
        return;
    }

    const auto answer = QMessageBox::question(this,
                                              QStringLiteral("退出登录"),
                                              QStringLiteral("确定要退出当前账号吗？"));
    if (answer != QMessageBox::Yes) {
        return;
    }

    music_.logout([this](const nmp::Result<nmp::LoginStatus>&) {
        updateAccountButton(false, {});
        resultList_->clear();
        songs_.clear();
        setStatusMessage(QStringLiteral("已退出登录"));
    });
}

void MainWindow::onDailyClicked()
{
    setStatusMessage(QStringLiteral("获取每日推荐…"));
    music_.dailySongs([this](const nmp::Result<std::vector<nmp::Song>>& result) {
        if (!result.success) {
            setStatusMessage(QStringLiteral("获取每日推荐失败：%1").arg(toQString(result.message)));
            return;
        }
        showSongs(result.value,
                  QStringLiteral("每日推荐 · %1 首").arg(static_cast<int>(result.value.size())));
    });
}

void MainWindow::onPlaylistsClicked()
{
    setStatusMessage(QStringLiteral("获取我的歌单…"));
    music_.userPlaylists([this](const nmp::Result<std::vector<nmp::Playlist>>& result) {
        if (!result.success) {
            if (result.code == 401) {
                setStatusMessage(QStringLiteral("请先登录"));
                return;
            }
            setStatusMessage(QStringLiteral("获取歌单失败：%1").arg(toQString(result.message)));
            return;
        }
        showPlaylists(result.value);
    });
}

void MainWindow::refreshAccount()
{
    music_.loginStatus([this](const nmp::Result<nmp::LoginStatus>& result) {
        if (result.success && result.value.loggedIn) {
            updateAccountButton(true, result.value.nickname);
        } else {
            updateAccountButton(false, {});
        }
    });
}

void MainWindow::updateAccountButton(bool loggedIn, const std::string& nickname)
{
    loggedIn_ = loggedIn;
    if (!loggedIn) {
        accountButton_->setText(QStringLiteral("登录"));
        return;
    }
    accountButton_->setText(QStringLiteral("%1 · 退出")
                                .arg(nickname.empty() ? QStringLiteral("已登录")
                                                      : toQString(nickname)));
}

void MainWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Space
        && qobject_cast<QLineEdit*>(QApplication::focusWidget()) == nullptr) {
        togglePlayPause();
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::setStatusMessage(const QString& text)
{
    statusBar()->showMessage(text);
}

nmp::PlayerState MainWindow::mprisState() const
{
    return player_.state();
}

nmp::Song MainWindow::currentSong() const
{
    return currentSong_;
}

bool MainWindow::canGoNext() const
{
    return currentIndex_ >= 0
        && currentIndex_ + 1 < static_cast<int>(songs_.size());
}

bool MainWindow::canGoPrevious() const
{
    return currentIndex_ > 0;
}

void MainWindow::mprisPlay()
{
    const nmp::PlayerState state = player_.state();
    if (state.status == nmp::PlaybackStatus::Paused) {
        player_.resume();
    } else if ((state.status == nmp::PlaybackStatus::Stopped
                || state.status == nmp::PlaybackStatus::Idle)
               && !currentUrl_.empty()) {
        player_.play(currentUrl_);
    }
}

void MainWindow::mprisPause()
{
    player_.pause();
}

void MainWindow::mprisPlayPause()
{
    togglePlayPause();
}

void MainWindow::mprisStop()
{
    player_.stop();
}

void MainWindow::mprisNext()
{
    playNext();
}

void MainWindow::mprisPrevious()
{
    playPrevious();
}

void MainWindow::mprisSeekTo(double seconds)
{
    const double duration = player_.state().durationSec;
    player_.seek(std::clamp(seconds, 0.0, duration > 0.0 ? duration : seconds));
}

void MainWindow::mprisSetVolume(int volume)
{
    volumeSlider_->setValue(std::clamp(volume, 0, 100));
    config_.setInt("playback.volume", volumeSlider_->value());
}

void MainWindow::mprisRaise()
{
    show();
    raise();
    activateWindow();
}

QString MainWindow::formatTime(double seconds)
{
    if (seconds < 0.0) {
        seconds = 0.0;
    }
    const int total = static_cast<int>(seconds);
    return QStringLiteral("%1:%2")
        .arg(total / 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

QString MainWindow::displayTitle(const nmp::Song& song)
{
    if (song.artists.empty()) {
        return toQString(song.name);
    }
    return QStringLiteral("%1 — %2").arg(toQString(song.name), toQString(song.artists));
}
