#include <adwaita.h>
#include <gtk/gtk.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Mpris.h"
#include "core/Core.h"
#include "core/Lyric.h"
#include "core/QrCode.h"

namespace {

struct AppState {
    AdwApplication* app = nullptr;
    GtkWidget* window = nullptr;

    GtkWidget* search = nullptr;
    GtkWidget* list = nullptr;
    GtkWidget* playPreviousButton = nullptr;
    GtkWidget* playButton = nullptr;
    GtkWidget* playNextButton = nullptr;
    GtkWidget* position = nullptr;
    GtkWidget* volume = nullptr;
    GtkWidget* timeLabel = nullptr;
    GtkWidget* nowPlaying = nullptr;
    GtkWidget* lyric = nullptr;
    GtkWidget* accountButton = nullptr;
    AdwToastOverlay* toasts = nullptr;

    AdwDialog* loginDialog = nullptr;
    GtkWidget* qrArea = nullptr;
    GtkWidget* qrStatus = nullptr;
    GtkWidget* phoneEntry = nullptr;
    GtkWidget* passwordEntry = nullptr;
    GtkWidget* cookieView = nullptr;

    std::vector<nmp::Song> songs;
    std::vector<nmp::LyricLine> lyricLines;
    nmp::QrMatrix qr;
    std::string qrKey;
    guint qrTimer = 0;

    nmp::Song currentSong;
    std::string currentSongId;
    std::string currentUrl;
    int currentIndex = -1;
    int lyricIndex = -1;
    bool songListMode = true;
    bool loggedIn = false;
    bool hasQr = false;
    bool updatingPosition = false;
    bool updatingVolume = false;

    nmp::gtk::MprisService* mpris = nullptr;
    nmp::PlaybackStatus lastMprisStatus = nmp::PlaybackStatus::Idle;
    int lastMprisVolume = -1;
};

AppState g;

nmp::IMusicService& music()
{
    return nmp::Core::instance().music();
}

nmp::IPlayerService& player()
{
    return nmp::Core::instance().player();
}

nmp::IConfigService& config()
{
    return nmp::Core::instance().config();
}

gboolean runOnMainLoop(gpointer data)
{
    auto* task = static_cast<std::function<void()>*>(data);
    (*task)();
    delete task;
    return G_SOURCE_REMOVE;
}

void postToMainLoop(std::function<void()> fn)
{
    auto* task = new std::function<void()>(std::move(fn));
    g_idle_add(&runOnMainLoop, task);
}

void toast(const std::string& text)
{
    if (g.toasts == nullptr) {
        return;
    }
    AdwToast* t = adw_toast_new(text.c_str());
    adw_toast_overlay_add_toast(g.toasts, t);
}

std::string formatTime(double seconds)
{
    if (seconds < 0.0) {
        seconds = 0.0;
    }
    const int total = static_cast<int>(seconds);
    char buffer[16];
    g_snprintf(buffer, sizeof(buffer), "%02d:%02d", total / 60, total % 60);
    return buffer;
}

// ---------------------------------------------------------------------------
// list helpers
// ---------------------------------------------------------------------------

void clearList()
{
    GtkWidget* child = gtk_widget_get_first_child(g.list);
    while (child != nullptr) {
        GtkWidget* next = gtk_widget_get_next_sibling(child);
        gtk_list_box_remove(GTK_LIST_BOX(g.list), child);
        child = next;
    }
}

GtkWidget* makeRow(const std::string& title, const std::string& subtitle, int kind, const std::string& id,
                   int durationSec)
{
    GtkWidget* row = adw_action_row_new();
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title.c_str());
    adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle.c_str());
    g_object_set_data(G_OBJECT(row), "nmp-kind", GINT_TO_POINTER(kind));
    if (!id.empty()) {
        g_object_set_data_full(G_OBJECT(row), "nmp-id", g_strdup(id.c_str()), g_free);
    }
    if (durationSec > 0) {
        GtkWidget* label = gtk_label_new(formatTime(durationSec).c_str());
        gtk_widget_add_css_class(label, "dim-label");
        gtk_widget_add_css_class(label, "numeric");
        adw_action_row_add_suffix(ADW_ACTION_ROW(row), label);
    }
    return row;
}

void showSongs(const std::vector<nmp::Song>& songs, const std::string& status)
{
    clearList();
    g.songs = songs;
    g.currentIndex = -1;
    g.songListMode = true;

    for (const auto& song : songs) {
        const int seconds = song.durationMs / 1000;
        GtkWidget* row = makeRow(song.name, song.artists, 0, song.id, seconds);
        gtk_list_box_append(GTK_LIST_BOX(g.list), row);
    }

    char* message = g_strdup_printf("%s（%d 首）", status.c_str(), static_cast<int>(songs.size()));
    toast(message);
    g_free(message);
}

void showPlaylists(const std::vector<nmp::Playlist>& playlists)
{
    clearList();
    g.songs.clear();
    g.currentIndex = -1;
    g.songListMode = false;

    for (const auto& playlist : playlists) {
        char subtitle[128];
        g_snprintf(subtitle, sizeof(subtitle), "%s · %d 首",
                   playlist.creator.c_str(), playlist.trackCount);
        gtk_list_box_append(GTK_LIST_BOX(g.list),
                            makeRow(playlist.name, subtitle, 1, playlist.id, 0));
    }

    char* message = g_strdup_printf("共 %d 个歌单，双击打开",
                                    static_cast<int>(playlists.size()));
    toast(message);
    g_free(message);
}

// ---------------------------------------------------------------------------
// playback
// ---------------------------------------------------------------------------

void updateLyric(double positionSec)
{
    if (g.lyric == nullptr) {
        return;
    }
    const int index = nmp::lyricIndexAt(g.lyricLines, positionSec);
    if (index == g.lyricIndex) {
        return;
    }
    g.lyricIndex = index;
    if (index < 0 || static_cast<std::size_t>(index) >= g.lyricLines.size()) {
        gtk_label_set_text(GTK_LABEL(g.lyric), "");
        return;
    }

    const nmp::LyricLine& line = g.lyricLines[static_cast<std::size_t>(index)];
    std::string text = line.text;
    if (!line.translation.empty() && line.translation != line.text) {
        text += "  ·  " + line.translation;
    }
    gtk_label_set_text(GTK_LABEL(g.lyric), text.c_str());
}

void updateTransport(const nmp::PlayerState& state)
{
    const char* icon = "media-playback-start-symbolic";
    switch (state.status) {
    case nmp::PlaybackStatus::Playing:
        icon = "media-playback-pause-symbolic";
        break;
    case nmp::PlaybackStatus::Loading:
        icon = "content-loading-symbolic";
        break;
    case nmp::PlaybackStatus::Error:
        toast("播放出错：" + state.error);
        break;
    default:
        break;
    }
    gtk_button_set_icon_name(GTK_BUTTON(g.playButton), icon);

    const std::string time = formatTime(state.positionSec) + " / " + formatTime(state.durationSec);
    gtk_label_set_text(GTK_LABEL(g.timeLabel), time.c_str());
    updateLyric(state.positionSec);

    if (g.mpris != nullptr
        && (state.status != g.lastMprisStatus || state.volume != g.lastMprisVolume)) {
        g.lastMprisStatus = state.status;
        g.lastMprisVolume = state.volume;
        g.mpris->notify();
    }

    if (state.durationSec > 0.5 && !g.updatingPosition) {
        GtkAdjustment* adjustment = gtk_range_get_adjustment(GTK_RANGE(g.position));
        const double value = state.positionSec > state.durationSec ? state.durationSec
                                                                   : state.positionSec;
        g.updatingPosition = true;
        gtk_adjustment_configure(adjustment, value, 0.0, state.durationSec, 1.0, 10.0, 0.0);
        g.updatingPosition = false;
    }
}

void playSong(const nmp::Song& song)
{
    std::string title = song.name;
    if (!song.artists.empty()) {
        title += " — " + song.artists;
    }
    gtk_label_set_text(GTK_LABEL(g.nowPlaying), title.c_str());
    gtk_label_set_text(GTK_LABEL(g.lyric), "");

    g.currentSong = song;
    g.currentSongId = song.id;
    g.currentUrl.clear();
    g.lyricLines.clear();
    g.lyricIndex = -1;
    if (g.mpris != nullptr) {
        g.mpris->notify();
    }

    const std::string level = config().getString("music.level", "exhigh");
    const std::string id = song.id;
    music().songUrl(id, level, [](const nmp::Result<nmp::SongUrl>& result) {
        if (!result.success) {
            toast("无法播放：" + result.message);
            return;
        }
        g.currentUrl = result.value.url;
        player().play(result.value.url);
    });

    music().lyric(id, [id](const nmp::Result<nmp::Lyric>& result) {
        if (!result.success || id != g.currentSongId) {
            return;
        }
        g.lyricLines = nmp::parseLyric(result.value.lrc, result.value.translatedLrc);
        g.lyricIndex = -1;
        updateLyric(player().state().positionSec);
    });
}

void playIndex(int index)
{
    if (index < 0 || static_cast<std::size_t>(index) >= g.songs.size()) {
        return;
    }
    g.currentIndex = index;
    playSong(g.songs[static_cast<std::size_t>(index)]);
}

void playNext()
{
    if (g.currentIndex >= 0 && static_cast<std::size_t>(g.currentIndex) + 1 < g.songs.size()) {
        playIndex(g.currentIndex + 1);
    }
}

void playPrevious()
{
    if (g.currentIndex > 0) {
        playIndex(g.currentIndex - 1);
        return;
    }
    player().seek(0.0);
}

void onPreviousClicked(GtkButton*, gpointer)
{
    playPrevious();
}

void onNextClicked(GtkButton*, gpointer)
{
    playNext();
}

void onPlayClicked(GtkButton*, gpointer);

nmp::gtk::MprisSnapshot mprisSnapshot()
{
    nmp::gtk::MprisSnapshot snapshot;
    const nmp::PlayerState state = player().state();
    switch (state.status) {
    case nmp::PlaybackStatus::Playing:
        snapshot.playbackStatus = "Playing";
        break;
    case nmp::PlaybackStatus::Paused:
        snapshot.playbackStatus = "Paused";
        break;
    default:
        snapshot.playbackStatus = "Stopped";
        break;
    }

    const nmp::Song& song = g.currentSong;
    snapshot.trackId = song.id;
    snapshot.title = song.name;
    snapshot.artists = song.artists;
    snapshot.album = song.album;
    snapshot.artUrl = song.coverUrl;
    snapshot.lengthUs = static_cast<long long>(song.durationMs) * 1000;
    snapshot.positionSec = state.positionSec;
    snapshot.volume = state.volume;
    snapshot.canPlay = !g.currentUrl.empty() || !song.id.empty();
    snapshot.canGoNext =
        g.currentIndex >= 0 && static_cast<std::size_t>(g.currentIndex) + 1 < g.songs.size();
    snapshot.canGoPrevious = g.currentIndex > 0;
    return snapshot;
}

nmp::gtk::MprisActions mprisActions()
{
    nmp::gtk::MprisActions actions;
    actions.play = [] {
        if (player().state().status != nmp::PlaybackStatus::Playing && !g.currentUrl.empty()) {
            player().play(g.currentUrl);
        }
    };
    actions.pause = [] { player().pause(); };
    actions.playPause = [] { onPlayClicked(nullptr, nullptr); };
    actions.stop = [] { player().stop(); };
    actions.next = [] { playNext(); };
    actions.previous = [] { playPrevious(); };
    actions.seekTo = [](double seconds) {
        const double duration = player().state().durationSec;
        player().seek(seconds < 0.0 ? 0.0 : (duration > 0.0 && seconds > duration ? duration : seconds));
    };
    actions.setVolume = [](int volume) {
        const int clamped = volume < 0 ? 0 : (volume > 100 ? 100 : volume);
        g.updatingVolume = true;
        gtk_range_set_value(GTK_RANGE(g.volume), clamped);
        g.updatingVolume = false;
        player().setVolume(clamped);
        config().setInt("playback.volume", clamped);
    };
    actions.raise = [] {
        if (g.window != nullptr) {
            gtk_window_present(GTK_WINDOW(g.window));
        }
    };
    actions.quit = [] { g_application_quit(G_APPLICATION(g.app)); };
    return actions;
}

void onPlayClicked(GtkButton*, gpointer)
{
    const nmp::PlayerState state = player().state();
    switch (state.status) {
    case nmp::PlaybackStatus::Playing:
        player().pause();
        break;
    case nmp::PlaybackStatus::Paused:
        player().resume();
        break;
    case nmp::PlaybackStatus::Stopped:
    case nmp::PlaybackStatus::Idle:
        if (!g.currentUrl.empty()) {
            player().play(g.currentUrl);
        }
        break;
    default:
        break;
    }
}

void onPositionChanged(GtkRange* range, gpointer)
{
    if (g.updatingPosition) {
        return;
    }
    player().seek(gtk_range_get_value(range));
}

void onVolumeChanged(GtkRange* range, gpointer)
{
    if (g.updatingVolume) {
        return;
    }
    player().setVolume(static_cast<int>(gtk_range_get_value(range)));
}

// ---------------------------------------------------------------------------
// browsing
// ---------------------------------------------------------------------------

void openPlaylist(const std::string& playlistId)
{
    music().playlistDetail(playlistId, [](const nmp::Result<nmp::PlaylistDetail>& result) {
        if (!result.success) {
            toast("加载歌单失败：" + result.message);
            return;
        }
        showSongs(result.value.songs, result.value.playlist.name);
    });
}

void onRowActivated(GtkListBox*, GtkListBoxRow* row, gpointer)
{
    if (row == nullptr) {
        return;
    }
    const int kind = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "nmp-kind"));
    if (kind == 1) {
        const auto* id = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "nmp-id"));
        if (id != nullptr) {
            openPlaylist(id);
        }
        return;
    }

    playIndex(gtk_list_box_row_get_index(row));
}

void startSearch()
{
    const char* text = gtk_editable_get_text(GTK_EDITABLE(g.search));
    const std::string keywords = text != nullptr ? text : "";
    if (keywords.empty()) {
        return;
    }
    music().search(keywords, 0, 50, [](const nmp::Result<nmp::SearchPage>& result) {
        if (!result.success) {
            toast("搜索失败：" + result.message);
            return;
        }
        showSongs(result.value.songs, "搜索结果");
    });
}

void onSearchActivate(GtkSearchEntry*, gpointer)
{
    startSearch();
}

void loadDaily()
{
    music().dailySongs([](const nmp::Result<std::vector<nmp::Song>>& result) {
        if (!result.success) {
            toast("获取每日推荐失败：" + result.message);
            return;
        }
        showSongs(result.value, "每日推荐");
    });
}

void loadPlaylists()
{
    music().userPlaylists([](const nmp::Result<std::vector<nmp::Playlist>>& result) {
        if (!result.success) {
            if (result.code == 401) {
                toast("请先登录");
                return;
            }
            toast("获取歌单失败：" + result.message);
            return;
        }
        showPlaylists(result.value);
    });
}

// ---------------------------------------------------------------------------
// login
// ---------------------------------------------------------------------------

void refreshAccount();

void stopQrPolling()
{
    if (g.qrTimer != 0) {
        g_source_remove(g.qrTimer);
        g.qrTimer = 0;
    }
}

void closeLoginDialog()
{
    stopQrPolling();
    if (g.loginDialog != nullptr) {
        adw_dialog_close(g.loginDialog);
        g.loginDialog = nullptr;
    }
}

void loginSucceeded()
{
    g.loggedIn = true;
    closeLoginDialog();
    toast("登录成功");
    refreshAccount();
}

gboolean pollQr(gpointer)
{
    if (g.qrKey.empty()) {
        return G_SOURCE_REMOVE;
    }
    const std::string key = g.qrKey;
    music().qrLoginCheck(key, [](const nmp::Result<nmp::QrLoginStatus>& result) {
        if (!result.success) {
            stopQrPolling();
            if (g.qrStatus != nullptr) {
                gtk_label_set_text(GTK_LABEL(g.qrStatus), result.message.c_str());
            }
            return;
        }
        if (g.qrStatus != nullptr) {
            gtk_label_set_text(GTK_LABEL(g.qrStatus), result.value.message.c_str());
        }
        switch (result.value.state) {
        case nmp::QrLoginState::Confirmed:
            loginSucceeded();
            break;
        case nmp::QrLoginState::Expired:
            stopQrPolling();
            break;
        default:
            break;
        }
    });
    return G_SOURCE_CONTINUE;
}

void drawQr(GtkDrawingArea*, cairo_t* cr, int width, int height, gpointer)
{
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);
    if (!g.hasQr || g.qr.size <= 0) {
        return;
    }

    const double modules = g.qr.size + 8.0;
    const double module = (width < height ? width : height) / modules;
    const double offsetX = (width - module * modules) / 2.0 + module * 4.0;
    const double offsetY = (height - module * modules) / 2.0 + module * 4.0;

    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    for (int y = 0; y < g.qr.size; ++y) {
        for (int x = 0; x < g.qr.size; ++x) {
            if (!g.qr.dark(x, y)) {
                continue;
            }
            cairo_rectangle(cr,
                            offsetX + x * module,
                            offsetY + y * module,
                            module,
                            module);
        }
    }
    cairo_fill(cr);
}

void startQrLogin()
{
    stopQrPolling();
    g.qrKey.clear();
    g.hasQr = false;
    if (g.qrStatus != nullptr) {
        gtk_label_set_text(GTK_LABEL(g.qrStatus), "正在获取二维码…");
    }
    if (g.qrArea != nullptr) {
        gtk_widget_queue_draw(g.qrArea);
    }

    music().qrLoginCreate([](const nmp::Result<nmp::QrLoginSession>& result) {
        if (!result.success) {
            if (g.qrStatus != nullptr) {
                gtk_label_set_text(GTK_LABEL(g.qrStatus), ("获取二维码失败：" + result.message).c_str());
            }
            return;
        }
        g.qrKey = result.value.key;
        const auto matrix = nmp::makeQrMatrix(result.value.url);
        if (!matrix.success) {
            if (g.qrStatus != nullptr) {
                gtk_label_set_text(GTK_LABEL(g.qrStatus), ("生成二维码失败：" + matrix.message).c_str());
            }
            return;
        }
        g.qr = matrix.value;
        g.hasQr = true;
        if (g.qrArea != nullptr) {
            gtk_widget_queue_draw(g.qrArea);
        }
        if (g.qrStatus != nullptr) {
            gtk_label_set_text(GTK_LABEL(g.qrStatus), "用网易云音乐 App 扫码登录");
        }
        g.qrTimer = g_timeout_add(2000, pollQr, nullptr);
    });
}

void onQrRefresh(GtkButton*, gpointer)
{
    startQrLogin();
}

void onPhoneLogin(GtkButton*, gpointer)
{
    const char* phone = gtk_editable_get_text(GTK_EDITABLE(g.phoneEntry));
    const char* password = gtk_editable_get_text(GTK_EDITABLE(g.passwordEntry));
    if (phone == nullptr || password == nullptr || *phone == '\0' || *password == '\0') {
        toast("请输入手机号和密码");
        return;
    }

    music().loginCellphone(phone, password, [](const nmp::Result<nmp::LoginStatus>& result) {
        if (!result.success) {
            toast("登录失败：" + result.message);
            return;
        }
        loginSucceeded();
    });
}

void onCookieLogin(GtkButton*, gpointer)
{
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g.cookieView));
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    gchar* text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
    const std::string cookie = text != nullptr ? text : "";
    g_free(text);

    if (cookie.empty()) {
        toast("请先粘贴 Cookie");
        return;
    }

    music().loginWithCookie(cookie, [](const nmp::Result<nmp::LoginStatus>& result) {
        if (!result.success) {
            toast("Cookie 无效：" + result.message);
            return;
        }
        loginSucceeded();
    });
}

GtkWidget* buildQrPage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(box, 18);
    gtk_widget_set_margin_end(box, 18);
    gtk_widget_set_margin_top(box, 18);
    gtk_widget_set_margin_bottom(box, 18);

    g.qrArea = gtk_drawing_area_new();
    gtk_widget_set_size_request(g.qrArea, 260, 260);
    gtk_widget_set_halign(g.qrArea, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(g.qrArea, "card");
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(g.qrArea), drawQr, nullptr, nullptr);

    g.qrStatus = gtk_label_new("正在获取二维码…");
    gtk_widget_add_css_class(g.qrStatus, "dim-label");

    GtkWidget* refresh = gtk_button_new_with_label("刷新二维码");
    gtk_widget_set_halign(refresh, GTK_ALIGN_CENTER);
    g_signal_connect(refresh, "clicked", G_CALLBACK(onQrRefresh), nullptr);

    GtkWidget* hint = gtk_label_new(
        "若手机提示「设备环境异常，本次操作已拦截」，这是网易的风控提示。"
        "请改用「Cookie」页：网页登录后导入 Cookie，最稳定。");
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(hint), 34);
    gtk_widget_add_css_class(hint, "dim-label");
    gtk_widget_set_halign(hint, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(hint, 6);

    gtk_box_append(GTK_BOX(box), g.qrArea);
    gtk_box_append(GTK_BOX(box), g.qrStatus);
    gtk_box_append(GTK_BOX(box), refresh);
    gtk_box_append(GTK_BOX(box), hint);
    return box;
}

GtkWidget* buildPhonePage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(box, 18);
    gtk_widget_set_margin_end(box, 18);
    gtk_widget_set_margin_top(box, 18);
    gtk_widget_set_margin_bottom(box, 18);

    GtkWidget* group = adw_preferences_group_new();

    g.phoneEntry = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g.phoneEntry), "手机号");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), g.phoneEntry);

    GtkWidget* passwordRow = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(passwordRow), "密码");
    g.passwordEntry = gtk_password_entry_new();
    gtk_widget_set_size_request(g.passwordEntry, 240, -1);
    adw_action_row_add_suffix(ADW_ACTION_ROW(passwordRow), g.passwordEntry);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), passwordRow);

    GtkWidget* button = gtk_button_new_with_label("登录");
    gtk_widget_add_css_class(button, "suggested-action");
    gtk_widget_set_halign(button, GTK_ALIGN_END);
    g_signal_connect(button, "clicked", G_CALLBACK(onPhoneLogin), nullptr);

    gtk_box_append(GTK_BOX(box), group);
    gtk_box_append(GTK_BOX(box), button);
    return box;
}

GtkWidget* buildCookiePage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(box, 18);
    gtk_widget_set_margin_end(box, 18);
    gtk_widget_set_margin_top(box, 18);
    gtk_widget_set_margin_bottom(box, 18);

    GtkWidget* hint = gtk_label_new(
        "1. 点下方按钮在浏览器打开 music.163.com 并登录；\n"
        "2. 开发者工具 → Application/存储 → Cookies → music.163.com，"
        "复制含 MUSIC_U 的整行 Cookie；\n"
        "3. 粘贴到下框，点「导入 Cookie」。");
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_widget_add_css_class(hint, "dim-label");
    gtk_widget_set_halign(hint, GTK_ALIGN_START);

    GtkWidget* scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller),
                                   GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroller, TRUE);

    g.cookieView = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(g.cookieView), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(g.cookieView), TRUE);
    gtk_widget_add_css_class(g.cookieView, "card");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), g.cookieView);

    GtkWidget* buttonRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(buttonRow, GTK_ALIGN_END);

    GtkWidget* openWeb = gtk_button_new_with_label("打开网页登录");
    g_signal_connect(openWeb, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) {
        GtkUriLauncher* launcher = gtk_uri_launcher_new("https://music.163.com/#/login");
        gtk_uri_launcher_launch(launcher, GTK_WINDOW(g.window), nullptr, nullptr, nullptr);
        g_object_unref(launcher);
    }), nullptr);
    gtk_box_append(GTK_BOX(buttonRow), openWeb);

    GtkWidget* button = gtk_button_new_with_label("导入 Cookie");
    gtk_widget_add_css_class(button, "suggested-action");
    g_signal_connect(button, "clicked", G_CALLBACK(onCookieLogin), nullptr);
    gtk_box_append(GTK_BOX(buttonRow), button);

    gtk_box_append(GTK_BOX(box), hint);
    gtk_box_append(GTK_BOX(box), scroller);
    gtk_box_append(GTK_BOX(box), buttonRow);
    return box;
}

void openLoginDialog()
{
    if (g.loginDialog != nullptr) {
        return;
    }

    AdwDialog* dialog = ADW_DIALOG(adw_dialog_new());
    adw_dialog_set_title(dialog, "登录 Simple NE Music");
    adw_dialog_set_content_width(dialog, 420);
    adw_dialog_set_content_height(dialog, 520);

    GtkWidget* toolbar = adw_toolbar_view_new();

    GtkWidget* stack = adw_view_stack_new();
    adw_view_stack_add_titled(ADW_VIEW_STACK(stack), buildQrPage(), "qr", "二维码");
    adw_view_stack_add_titled(ADW_VIEW_STACK(stack), buildPhonePage(), "phone", "手机号");
    adw_view_stack_add_titled(ADW_VIEW_STACK(stack), buildCookiePage(), "cookie", "Cookie");

    GtkWidget* switcher = adw_view_switcher_new();
    adw_view_switcher_set_stack(ADW_VIEW_SWITCHER(switcher), ADW_VIEW_STACK(stack));

    // An AdwHeaderBar inside an AdwDialog shows the dialog close button, so
    // the login dialog can always be dismissed (Esc works too).
    GtkWidget* header = adw_header_bar_new();
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), switcher);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), header);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), stack);

    adw_dialog_set_child(dialog, toolbar);
    g.loginDialog = dialog;

    g_signal_connect(dialog, "closed", G_CALLBACK(+[](AdwDialog*, gpointer) {
        stopQrPolling();
        g.loginDialog = nullptr;
        g.qrArea = nullptr;
        g.qrStatus = nullptr;
        g.phoneEntry = nullptr;
        g.passwordEntry = nullptr;
        g.cookieView = nullptr;
    }), nullptr);

    startQrLogin();
    adw_dialog_present(dialog, g.window);
}

void updateAccountMenu(bool loggedIn)
{
    if (g.accountButton == nullptr) {
        return;
    }
    GMenu* menu = g_menu_new();
    if (loggedIn) {
        g_menu_append(menu, "退出登录", "app.logout");
    } else {
        g_menu_append(menu, "登录", "app.login");
    }
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(g.accountButton), G_MENU_MODEL(menu));
    g_object_unref(menu);
}

void refreshAccount()
{
    music().loginStatus([](const nmp::Result<nmp::LoginStatus>& result) {
        const bool loggedIn = result.success && result.value.loggedIn;
        g.loggedIn = loggedIn;
        if (g.accountButton == nullptr) {
            return;
        }
        gtk_menu_button_set_label(GTK_MENU_BUTTON(g.accountButton),
                                  loggedIn && !result.value.nickname.empty()
                                      ? result.value.nickname.c_str()
                                      : (loggedIn ? "已登录" : "登录"));
        updateAccountMenu(loggedIn);
    });
}

void doLogout()
{
    music().logout([](const nmp::Result<nmp::LoginStatus>&) {
        g.loggedIn = false;
        gtk_menu_button_set_label(GTK_MENU_BUTTON(g.accountButton), "登录");
        updateAccountMenu(false);
        clearList();
        g.songs.clear();
        g.currentIndex = -1;
        toast("已退出登录");
    });
}

void onActionLogin(GSimpleAction*, GVariant*, gpointer)
{
    if (g.loggedIn) {
        toast("已登录");
        return;
    }
    openLoginDialog();
}

void onActionLogout(GSimpleAction*, GVariant*, gpointer)
{
    if (!g.loggedIn) {
        toast("尚未登录");
        return;
    }
    doLogout();
}

void addActions(AdwApplication* app)
{
    GSimpleAction* login = g_simple_action_new("login", nullptr);
    g_signal_connect(login, "activate", G_CALLBACK(onActionLogin), nullptr);
    g_action_map_add_action(G_ACTION_MAP(app), G_ACTION(login));

    GSimpleAction* logout = g_simple_action_new("logout", nullptr);
    g_signal_connect(logout, "activate", G_CALLBACK(onActionLogout), nullptr);
    g_action_map_add_action(G_ACTION_MAP(app), G_ACTION(logout));

    GSimpleAction* daily = g_simple_action_new("daily", nullptr);
    g_signal_connect(daily, "activate", G_CALLBACK(+[](GSimpleAction*, GVariant*, gpointer) { loadDaily(); }),
                     nullptr);
    g_action_map_add_action(G_ACTION_MAP(app), G_ACTION(daily));

    GSimpleAction* playlists = g_simple_action_new("playlists", nullptr);
    g_signal_connect(playlists, "activate",
                     G_CALLBACK(+[](GSimpleAction*, GVariant*, gpointer) { loadPlaylists(); }), nullptr);
    g_action_map_add_action(G_ACTION_MAP(app), G_ACTION(playlists));
}

// ---------------------------------------------------------------------------
// window
// ---------------------------------------------------------------------------

void buildWindow(AdwApplication* app)
{
    GtkWidget* window = adw_application_window_new(GTK_APPLICATION(app));
    g.window = window;
    gtk_window_set_title(GTK_WINDOW(window), "Simple NE Music");
    gtk_window_set_default_size(GTK_WINDOW(window), 900, 640);

    GtkWidget* toolbar = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();

    g.search = gtk_search_entry_new();
    gtk_widget_set_size_request(g.search, 320, -1);
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(g.search), "搜索歌曲");
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), g.search);

    GtkWidget* dailyButton = gtk_button_new_with_label("每日推荐");
    gtk_widget_add_css_class(dailyButton, "flat");
    g_signal_connect(dailyButton, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { loadDaily(); }),
                     nullptr);
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), dailyButton);

    GtkWidget* playlistsButton = gtk_button_new_with_label("我的歌单");
    gtk_widget_add_css_class(playlistsButton, "flat");
    g_signal_connect(playlistsButton, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer) { loadPlaylists(); }), nullptr);
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), playlistsButton);

    g.accountButton = gtk_menu_button_new();
    gtk_menu_button_set_label(GTK_MENU_BUTTON(g.accountButton), "登录");
    updateAccountMenu(false);
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), g.accountButton);

    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), header);

    // --- content ------------------------------------------------------------
    GtkWidget* scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller),
                                   GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroller, TRUE);

    g.list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g.list), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(g.list, "boxed-list");
    gtk_widget_set_margin_start(g.list, 12);
    gtk_widget_set_margin_end(g.list, 12);
    gtk_widget_set_margin_top(g.list, 12);
    gtk_widget_set_margin_bottom(g.list, 12);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), g.list);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), scroller);

    // --- transport bar ------------------------------------------------------
    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(bar, 12);
    gtk_widget_set_margin_end(bar, 12);
    gtk_widget_set_margin_top(bar, 6);
    gtk_widget_set_margin_bottom(bar, 6);

    g.playPreviousButton = gtk_button_new_from_icon_name("media-skip-backward-symbolic");
    gtk_widget_add_css_class(g.playPreviousButton, "circular");
    gtk_widget_add_css_class(g.playPreviousButton, "flat");
    gtk_widget_set_tooltip_text(g.playPreviousButton, "上一曲");
    g_signal_connect(g.playPreviousButton, "clicked", G_CALLBACK(onPreviousClicked), nullptr);
    gtk_box_append(GTK_BOX(bar), g.playPreviousButton);

    g.playButton = gtk_button_new_from_icon_name("media-playback-start-symbolic");
    gtk_widget_add_css_class(g.playButton, "circular");
    gtk_widget_add_css_class(g.playButton, "flat");
    gtk_widget_set_tooltip_text(g.playButton, "播放 / 暂停");
    g_signal_connect(g.playButton, "clicked", G_CALLBACK(onPlayClicked), nullptr);
    gtk_box_append(GTK_BOX(bar), g.playButton);

    g.playNextButton = gtk_button_new_from_icon_name("media-skip-forward-symbolic");
    gtk_widget_add_css_class(g.playNextButton, "circular");
    gtk_widget_add_css_class(g.playNextButton, "flat");
    gtk_widget_set_tooltip_text(g.playNextButton, "下一曲");
    g_signal_connect(g.playNextButton, "clicked", G_CALLBACK(onNextClicked), nullptr);
    gtk_box_append(GTK_BOX(bar), g.playNextButton);

    GtkWidget* info = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_size_request(info, 220, -1);

    g.nowPlaying = gtk_label_new("未在播放");
    gtk_label_set_ellipsize(GTK_LABEL(g.nowPlaying), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(g.nowPlaying), 0.0f);
    gtk_widget_set_size_request(g.nowPlaying, 220, -1);
    gtk_box_append(GTK_BOX(info), g.nowPlaying);

    g.lyric = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(g.lyric), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(g.lyric), 0.0f);
    gtk_widget_add_css_class(g.lyric, "dim-label");
    gtk_widget_set_size_request(g.lyric, 220, -1);
    gtk_box_append(GTK_BOX(info), g.lyric);

    gtk_box_append(GTK_BOX(bar), info);

    g.position = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 0, 1);
    gtk_scale_set_draw_value(GTK_SCALE(g.position), FALSE);
    gtk_widget_set_hexpand(g.position, TRUE);
    gtk_widget_set_valign(g.position, GTK_ALIGN_CENTER);
    g_signal_connect(g.position, "value-changed", G_CALLBACK(onPositionChanged), nullptr);
    gtk_box_append(GTK_BOX(bar), g.position);

    g.timeLabel = gtk_label_new("00:00 / 00:00");
    gtk_widget_add_css_class(g.timeLabel, "dim-label");
    gtk_widget_add_css_class(g.timeLabel, "numeric");
    gtk_box_append(GTK_BOX(bar), g.timeLabel);

    g.volume = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
    gtk_scale_set_draw_value(GTK_SCALE(g.volume), FALSE);
    gtk_widget_set_size_request(g.volume, 110, -1);
    gtk_widget_set_tooltip_text(g.volume, "音量");
    gtk_box_append(GTK_BOX(bar), g.volume);

    adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(toolbar), bar);

    g.toasts = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
    adw_toast_overlay_set_child(g.toasts, toolbar);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(window), GTK_WIDGET(g.toasts));

    // --- signals ------------------------------------------------------------
    g_signal_connect(g.search, "activate", G_CALLBACK(onSearchActivate), nullptr);
    g_signal_connect(g.list, "row-activated", G_CALLBACK(onRowActivated), nullptr);

    // --- volume + player ----------------------------------------------------
    g.updatingVolume = true;
    const int volume = config().getInt("playback.volume", 80);
    gtk_range_set_value(GTK_RANGE(g.volume), volume < 0 ? 0 : (volume > 100 ? 100 : volume));
    g.updatingVolume = false;
    g_signal_connect(g.volume, "value-changed", G_CALLBACK(onVolumeChanged), nullptr);

    player().setVolume(volume);

    player().setStateCallback([](const nmp::PlayerState& state) { updateTransport(state); });
    player().setPositionCallback([](const nmp::PlayerState& state) { updateTransport(state); });

    std::string error;
    if (!player().init(&error)) {
        toast("播放后端初始化失败：" + error);
    }

    g.mpris = new nmp::gtk::MprisService(mprisSnapshot, mprisActions());
    g.mpris->start("org.mpris.MediaPlayer2.simplene.gtk",
                   "io.github.jianyin.SimpleNeMusic.Gtk");

    refreshAccount();
    gtk_window_present(GTK_WINDOW(window));
}

void onActivate(GtkApplication* app, gpointer)
{
    auto& core = nmp::Core::instance();
    if (!core.initialized()) {
        if (!core.init(0, nullptr)) {
            g_warning("core init failed: %s", core.lastError().c_str());
            return;
        }
        core.setCallbackDispatcher(&postToMainLoop);
    }
    buildWindow(ADW_APPLICATION(app));
}

void onShutdown(GtkApplication*, gpointer)
{
    player().setStateCallback(nullptr);
    player().setPositionCallback(nullptr);
    stopQrPolling();
    delete g.mpris;
    g.mpris = nullptr;
}

} // namespace

int main(int argc, char** argv)
{
    AdwApplication* app = adw_application_new("io.github.jianyin.SimpleNeMusic.Gtk",
                                              G_APPLICATION_DEFAULT_FLAGS);
    g.app = app;

    g_signal_connect(app, "activate", G_CALLBACK(onActivate), nullptr);
    g_signal_connect(app, "shutdown", G_CALLBACK(onShutdown), nullptr);

    addActions(app);

    const int status = g_application_run(G_APPLICATION(app), argc, argv);

    nmp::Core::instance().shutdown();
    g_object_unref(app);
    return status;
}
