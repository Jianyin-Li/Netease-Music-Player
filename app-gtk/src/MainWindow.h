#pragma once

#include <gtkmm.h>

#include <string>
#include <vector>

#include "core/Types.h"

namespace nmp {
class IConfigService;
class IMusicService;
class IPlayerService;
struct PlayerState;
} // namespace nmp

/// GTK4 frontend (gtkmm4). Same MVP surface as the Qt build: search, pick a
/// track, resolve the URL through Core, play it with libmpv.
///
/// Only GTK widgets live here. libadwaita widgets (AdwHeaderBar, AdwToast, ...)
/// are added through the C API in a follow-up; gtkmm4 already picks up the
/// Adwaita theme, so the MVP looks native on GNOME without mixing C++/C
/// ownership yet.
class MainWindow : public Gtk::ApplicationWindow {
public:
    MainWindow(nmp::IMusicService& music,
               nmp::IPlayerService& player,
               nmp::IConfigService& config);
    ~MainWindow() override;

private:
    void startSearch();
    void onRowActivated(Gtk::ListBoxRow* row);
    void onPlayPause();
    void onPositionChanged();
    void onVolumeChanged();

    void playSong(const nmp::Song& song);
    void showSearchResult(const nmp::SearchPage& page);
    void applyState(const nmp::PlayerState& state);
    void applyPosition(const nmp::PlayerState& state);
    void setStatus(const std::string& text);

    static std::string formatTime(double seconds);

    nmp::IMusicService& music_;
    nmp::IPlayerService& player_;
    nmp::IConfigService& config_;

    Gtk::SearchEntry searchEntry_;
    Gtk::Button searchButton_;
    Gtk::ListBox resultList_;
    Gtk::ScrolledWindow scroller_;

    Gtk::Button playPauseButton_;
    Gtk::Label nowPlayingLabel_;
    Glib::RefPtr<Gtk::Adjustment> positionAdjustment_;
    Gtk::Scale positionScale_;
    Gtk::Label timeLabel_;
    Glib::RefPtr<Gtk::Adjustment> volumeAdjustment_;
    Gtk::Scale volumeScale_;
    Gtk::Label statusLabel_;

    std::vector<nmp::Song> songs_;
    bool updatingPosition_ = false;
    bool updatingVolume_ = false;
};
