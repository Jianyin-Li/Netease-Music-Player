#include "MainWindow.h"

#include <pangomm.h>

#include <algorithm>
#include <utility>

#include "core/IConfigService.h"
#include "core/IMusicService.h"
#include "core/IPlayerService.h"

namespace {

std::string toStd(const Glib::ustring& value)
{
    return value.raw();
}

Glib::ustring toGlib(const std::string& value)
{
    return Glib::ustring(value);
}

} // namespace

MainWindow::MainWindow(nmp::IMusicService& music,
                       nmp::IPlayerService& player,
                       nmp::IConfigService& config)
    : music_(music)
    , player_(player)
    , config_(config)
    , searchButton_("搜索")
    , playPauseButton_("播放")
    , positionAdjustment_(Gtk::Adjustment::create(0.0, 0.0, 0.0, 1.0, 10.0, 0.0))
    , positionScale_(positionAdjustment_)
    , volumeAdjustment_(Gtk::Adjustment::create(80.0, 0.0, 100.0, 1.0, 10.0, 0.0))
    , volumeScale_(volumeAdjustment_)
{
    set_title("网易云音乐");
    set_default_size(900, 620);

    auto* root = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 8);
    root->set_margin(12);

    // --- search row ---------------------------------------------------------
    auto* searchRow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    searchEntry_.set_placeholder_text("搜索歌曲，回车开始");
    searchEntry_.set_hexpand(true);
    searchButton_.set_receives_default(true);
    searchRow->append(searchEntry_);
    searchRow->append(searchButton_);
    root->append(*searchRow);

    // --- results ------------------------------------------------------------
    resultList_.set_selection_mode(Gtk::SelectionMode::SINGLE);
    scroller_.set_child(resultList_);
    scroller_.set_vexpand(true);
    scroller_.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    root->append(scroller_);

    // --- transport bar ------------------------------------------------------
    auto* bar = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    playPauseButton_.set_size_request(72, -1);
    bar->append(playPauseButton_);

    nowPlayingLabel_.set_text("未在播放");
    nowPlayingLabel_.set_xalign(0.0f);
    nowPlayingLabel_.set_ellipsize(Pango::EllipsizeMode::END);
    nowPlayingLabel_.set_max_width_chars(24);
    nowPlayingLabel_.set_hexpand(true);
    bar->append(nowPlayingLabel_);

    positionScale_.set_draw_value(false);
    positionScale_.set_hexpand(true);
    bar->append(positionScale_);

    timeLabel_.set_text("00:00 / 00:00");
    timeLabel_.set_size_request(96, -1);
    timeLabel_.set_xalign(1.0f);
    bar->append(timeLabel_);

    volumeScale_.set_draw_value(false);
    volumeScale_.set_size_request(120, -1);
    volumeScale_.set_tooltip_text("音量");
    bar->append(volumeScale_);

    root->append(*bar);

    statusLabel_.set_xalign(0.0f);
    statusLabel_.set_text("就绪");
    root->append(statusLabel_);

    set_child(*root);

    // --- wiring -------------------------------------------------------------
    searchButton_.signal_clicked().connect([this] { startSearch(); });
    searchEntry_.signal_activate().connect([this] { startSearch(); });
    resultList_.signal_row_activated().connect(
        [this](Gtk::ListBoxRow* row) { onRowActivated(row); });
    playPauseButton_.signal_clicked().connect([this] { onPlayPause(); });
    positionScale_.signal_value_changed().connect([this] { onPositionChanged(); });
    volumeScale_.signal_value_changed().connect([this] { onVolumeChanged(); });

    const int volume = std::clamp(config_.getInt("playback.volume", 80), 0, 100);
    updatingVolume_ = true;
    volumeScale_.set_value(volume);
    updatingVolume_ = false;
    player_.setVolume(volume);

    player_.setStateCallback([this](const nmp::PlayerState& state) { applyState(state); });
    player_.setPositionCallback([this](const nmp::PlayerState& state) { applyPosition(state); });

    std::string error;
    if (!player_.init(&error)) {
        setStatus("播放后端初始化失败：" + error);
    }
}

MainWindow::~MainWindow()
{
    player_.setStateCallback(nullptr);
    player_.setPositionCallback(nullptr);
    config_.setInt("playback.volume", static_cast<int>(volumeScale_.get_value()));
}

void MainWindow::startSearch()
{
    const std::string keywords = toStd(searchEntry_.get_text());
    if (keywords.empty()) {
        return;
    }

    setStatus("搜索中…");
    while (auto* row = resultList_.get_row_at_index(0)) {
        resultList_.remove(*row);
    }
    songs_.clear();

    music_.search(keywords, 0, 50, [this](const nmp::Result<nmp::SearchPage>& result) {
        if (!result.success) {
            setStatus("搜索失败：" + result.message);
            return;
        }
        showSearchResult(result.value);
    });
}

void MainWindow::showSearchResult(const nmp::SearchPage& page)
{
    songs_ = page.songs;
    for (const auto& song : songs_) {
        auto* row = Gtk::make_managed<Gtk::ListBoxRow>();
        std::string title = song.name;
        if (!song.artists.empty()) {
            title += " — " + song.artists;
        }
        auto* label = Gtk::make_managed<Gtk::Label>(toGlib(title));
        label->set_xalign(0.0f);
        label->set_margin(6);
        row->set_child(*label);
        resultList_.append(*row);
    }
    setStatus("找到 " + std::to_string(songs_.size()) + " 首歌曲");
}

void MainWindow::onRowActivated(Gtk::ListBoxRow* row)
{
    if (row == nullptr) {
        return;
    }
    const int index = row->get_index();
    if (index < 0 || static_cast<std::size_t>(index) >= songs_.size()) {
        return;
    }
    playSong(songs_[static_cast<std::size_t>(index)]);
}

void MainWindow::playSong(const nmp::Song& song)
{
    std::string title = song.name;
    if (!song.artists.empty()) {
        title += " — " + song.artists;
    }
    nowPlayingLabel_.set_text(toGlib(title));
    setStatus("获取播放地址…");

    const std::string level = config_.getString("music.level", "exhigh");
    music_.songUrl(song.id, level, [this](const nmp::Result<nmp::SongUrl>& result) {
        if (!result.success) {
            setStatus("无法播放：" + result.message);
            return;
        }
        player_.play(result.value.url);
        setStatus("正在播放");
    });
}

void MainWindow::onPlayPause()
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
        playPauseButton_.set_label("暂停");
        break;
    case nmp::PlaybackStatus::Paused:
        playPauseButton_.set_label("继续");
        break;
    case nmp::PlaybackStatus::Loading:
        playPauseButton_.set_label("加载中");
        break;
    case nmp::PlaybackStatus::Error:
        playPauseButton_.set_label("播放");
        setStatus("播放出错：" + state.error);
        break;
    default:
        playPauseButton_.set_label("播放");
        break;
    }

    if (state.durationSec > 0.5) {
        positionScale_.get_adjustment()->set_upper(state.durationSec);
    }
    timeLabel_.set_text(formatTime(state.positionSec) + " / " + formatTime(state.durationSec));
}

void MainWindow::applyPosition(const nmp::PlayerState& state)
{
    if (!updatingPosition_ && state.durationSec > 0.5) {
        updatingPosition_ = true;
        positionScale_.set_value(state.positionSec);
        updatingPosition_ = false;
    }
    timeLabel_.set_text(formatTime(state.positionSec) + " / " + formatTime(state.durationSec));
}

void MainWindow::onPositionChanged()
{
    if (updatingPosition_) {
        return;
    }
    player_.seek(positionScale_.get_value());
}

void MainWindow::onVolumeChanged()
{
    if (updatingVolume_) {
        return;
    }
    player_.setVolume(static_cast<int>(volumeScale_.get_value()));
}

void MainWindow::setStatus(const std::string& text)
{
    statusLabel_.set_text(toGlib(text));
}

std::string MainWindow::formatTime(double seconds)
{
    if (seconds < 0.0) {
        seconds = 0.0;
    }
    const int total = static_cast<int>(seconds);
    char buffer[16];
    g_snprintf(buffer, sizeof(buffer), "%02d:%02d", total / 60, total % 60);
    return buffer;
}
