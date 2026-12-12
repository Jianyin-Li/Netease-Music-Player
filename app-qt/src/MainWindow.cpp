#include "MainWindow.h"

#include <QKeySequence>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <utility>

#include "core/IConfigService.h"
#include "core/IMusicService.h"
#include "core/IPlayerService.h"

namespace {

constexpr int kTrackIdRole = Qt::UserRole + 1;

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
    setWindowTitle(QStringLiteral("网易云音乐"));
    resize(900, 620);

    auto* central = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(12, 12, 12, 8);
    rootLayout->setSpacing(8);

    // --- search row ---------------------------------------------------------
    auto* searchRow = new QHBoxLayout;
    searchEdit_ = new QLineEdit(central);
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

    playPauseButton_ = new QPushButton(QStringLiteral("播放"), central);
    playPauseButton_->setFixedWidth(72);
    transport->addWidget(playPauseButton_);

    nowPlayingLabel_ = new QLabel(QStringLiteral("未在播放"), central);
    nowPlayingLabel_->setMinimumWidth(180);
    nowPlayingLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    transport->addWidget(nowPlayingLabel_, 1);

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
    connect(resultList_, &QListWidget::itemDoubleClicked, this, &MainWindow::playSelected);
    connect(playPauseButton_, &QPushButton::clicked, this, &MainWindow::togglePlayPause);
    connect(positionSlider_, &QSlider::sliderReleased, this, &MainWindow::onSeekRequested);
    connect(volumeSlider_, &QSlider::valueChanged, this, &MainWindow::onVolumeChanged);
    connect(volumeSlider_, &QSlider::sliderReleased, this, &MainWindow::onVolumeReleased);

    auto* spaceShortcut = new QShortcut(QKeySequence(Qt::Key_Space), this);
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

    searchEdit_->setFocus();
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
    resultList_->clear();

    music_.search(keywords.toStdString(), 0, 50, [this](const nmp::Result<nmp::SearchPage>& result) {
        if (!result.success) {
            setStatusMessage(QStringLiteral("搜索失败：%1").arg(toQString(result.message)));
            return;
        }
        showSearchResult(result.value);
    });
}

void MainWindow::showSearchResult(const nmp::SearchPage& page)
{
    for (const auto& song : page.songs) {
        auto* item = new QListWidgetItem(displayTitle(song), resultList_);
        item->setData(kTrackIdRole, toQString(song.id));
    }
    setStatusMessage(QStringLiteral("找到 %1 首歌曲").arg(static_cast<int>(page.songs.size())));
}

void MainWindow::playSelected(QListWidgetItem* item)
{
    if (item == nullptr) {
        return;
    }

    nmp::Song song;
    song.id = item->data(kTrackIdRole).toString().toStdString();
    song.name = item->text().toStdString();
    nowPlayingLabel_->setText(item->text());
    playSong(song);
}

void MainWindow::playSong(const nmp::Song& song)
{
    const std::string level = config_.getString("music.level", "exhigh");
    setStatusMessage(QStringLiteral("获取播放地址…"));

    music_.songUrl(song.id,
                   level,
                   [this, song](const nmp::Result<nmp::SongUrl>& result) {
                       if (!result.success) {
                           setStatusMessage(QStringLiteral("无法播放：%1")
                                                .arg(toQString(result.message)));
                           return;
                       }
                       nowPlayingLabel_->setText(displayTitle(song));
                       player_.play(result.value.url);
                       setStatusMessage(QStringLiteral("正在播放"));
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
}

void MainWindow::applyPosition(const nmp::PlayerState& state)
{
    if (!positionSlider_->isSliderDown() && state.durationSec > 0.5) {
        positionSlider_->setValue(static_cast<int>(state.positionSec));
    }
    timeLabel_->setText(QStringLiteral("%1 / %2")
                            .arg(formatTime(state.positionSec), formatTime(state.durationSec)));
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

void MainWindow::setStatusMessage(const QString& text)
{
    statusBar()->showMessage(text);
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
