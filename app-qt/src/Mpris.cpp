#include "Mpris.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QString>

#include <algorithm>
#include <cmath>

#include "MainWindow.h"
#include "core/IPlayerService.h"
#include "core/Types.h"

namespace {

QString trackPath(const std::string& songId)
{
    QString id = QString::fromStdString(songId);
    if (id.isEmpty()) {
        return QStringLiteral("/io/github/jianyin/simplene/track/none");
    }
    for (const QChar c : id) {
        if (!c.isLetterOrNumber() && c != QLatin1Char('_')) {
            id = QStringLiteral("none");
            break;
        }
    }
    return QStringLiteral("/io/github/jianyin/simplene/track/") + id;
}

QVariantMap metadataOf(const nmp::Song& song)
{
    QVariantMap metadata;
    metadata.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(trackPath(song.id))));
    metadata.insert(QStringLiteral("mpris:length"), static_cast<qlonglong>(song.durationMs) * 1000);
    metadata.insert(QStringLiteral("xesam:title"), QString::fromStdString(song.name));
    metadata.insert(QStringLiteral("xesam:album"), QString::fromStdString(song.album));

    if (!song.artists.empty()) {
        QStringList artists;
        for (const QString& name : QString::fromStdString(song.artists).split(QStringLiteral(" / "))) {
            artists.push_back(name);
        }
        metadata.insert(QStringLiteral("xesam:artist"), artists);
    }
    if (!song.coverUrl.empty()) {
        metadata.insert(QStringLiteral("mpris:artUrl"), QString::fromStdString(song.coverUrl));
    }
    return metadata;
}

} // namespace

MprisRootAdaptor::MprisRootAdaptor(MainWindow* window, QObject* parent)
    : QDBusAbstractAdaptor(parent)
    , window_(window)
{
}

QString MprisRootAdaptor::identity() const
{
    return QStringLiteral("Simple NE Music");
}

void MprisRootAdaptor::Raise()
{
    window_->mprisRaise();
}

void MprisRootAdaptor::Quit()
{
    QCoreApplication::quit();
}

MprisPlayerAdaptor::MprisPlayerAdaptor(MainWindow* window, QObject* parent)
    : QDBusAbstractAdaptor(parent)
    , window_(window)
{
}

QString MprisPlayerAdaptor::playbackStatus() const
{
    switch (window_->mprisState().status) {
    case nmp::PlaybackStatus::Playing:
        return QStringLiteral("Playing");
    case nmp::PlaybackStatus::Paused:
        return QStringLiteral("Paused");
    default:
        return QStringLiteral("Stopped");
    }
}

QVariantMap MprisPlayerAdaptor::metadata() const
{
    return metadataOf(window_->currentSong());
}

double MprisPlayerAdaptor::volume() const
{
    return static_cast<double>(window_->mprisState().volume) / 100.0;
}

void MprisPlayerAdaptor::setVolume(double volume)
{
    window_->mprisSetVolume(static_cast<int>(std::lround(std::clamp(volume, 0.0, 1.0) * 100.0)));
}

qlonglong MprisPlayerAdaptor::position() const
{
    return static_cast<qlonglong>(window_->mprisState().positionSec * 1000000.0);
}

bool MprisPlayerAdaptor::canGoNext() const
{
    return window_->canGoNext();
}

bool MprisPlayerAdaptor::canGoPrevious() const
{
    return window_->canGoPrevious();
}

bool MprisPlayerAdaptor::canPlay() const
{
    return !window_->currentSong().id.empty();
}

void MprisPlayerAdaptor::Play()
{
    window_->mprisPlay();
}

void MprisPlayerAdaptor::Pause()
{
    window_->mprisPause();
}

void MprisPlayerAdaptor::PlayPause()
{
    window_->mprisPlayPause();
}

void MprisPlayerAdaptor::Stop()
{
    window_->mprisStop();
}

void MprisPlayerAdaptor::Next()
{
    window_->mprisNext();
}

void MprisPlayerAdaptor::Previous()
{
    window_->mprisPrevious();
}

void MprisPlayerAdaptor::Seek(qlonglong offset)
{
    const nmp::PlayerState state = window_->mprisState();
    const double target = std::clamp(state.positionSec + static_cast<double>(offset) / 1000000.0,
                                     0.0,
                                     state.durationSec > 0.0 ? state.durationSec : 1e9);
    window_->mprisSeekTo(target);
    emit Seeked(static_cast<qlonglong>(target * 1000000.0));
}

void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath& trackId, qlonglong position)
{
    if (trackId.path() != trackPath(window_->currentSong().id)) {
        return;
    }
    const double target = std::max(0.0, static_cast<double>(position) / 1000000.0);
    window_->mprisSeekTo(target);
    emit Seeked(static_cast<qlonglong>(target * 1000000.0));
}

void MprisPlayerAdaptor::OpenUri(const QString&)
{
    // Local playback only; MPRIS clients calling this expect a URI queue.
}

MprisService::MprisService(MainWindow* window, QObject* parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }

    object_ = new QObject(this);
    new MprisRootAdaptor(window, object_);
    player_ = new MprisPlayerAdaptor(window, object_);

    if (!bus.registerObject(QStringLiteral("/org/mpris/MediaPlayer2"),
                            object_,
                            QDBusConnection::ExportAdaptors)) {
        return;
    }
    registered_ = bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.simplene"));
    if (!registered_) {
        bus.unregisterObject(QStringLiteral("/org/mpris/MediaPlayer2"));
    }
}

MprisService::~MprisService()
{
    if (registered_) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        bus.unregisterService(QStringLiteral("org.mpris.MediaPlayer2.simplene"));
        bus.unregisterObject(QStringLiteral("/org/mpris/MediaPlayer2"));
    }
}

void MprisService::notifyPlayerState()
{
    if (!registered_ || player_ == nullptr) {
        return;
    }

    QVariantMap changed;
    changed.insert(QStringLiteral("PlaybackStatus"), player_->playbackStatus());
    changed.insert(QStringLiteral("Metadata"), player_->metadata());
    changed.insert(QStringLiteral("Volume"), player_->volume());
    changed.insert(QStringLiteral("CanGoNext"), player_->canGoNext());
    changed.insert(QStringLiteral("CanGoPrevious"), player_->canGoPrevious());
    changed.insert(QStringLiteral("CanPlay"), player_->canPlay());
    changed.insert(QStringLiteral("CanPause"), player_->canPause());
    changed.insert(QStringLiteral("CanSeek"), player_->canSeek());
    changed.insert(QStringLiteral("CanControl"), player_->canControl());

    QDBusMessage signal = QDBusMessage::createSignal(
        QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    signal << QStringLiteral("org.mpris.MediaPlayer2.Player") << changed << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

void MprisService::notifySeeked(qlonglong positionUs)
{
    if (!registered_ || player_ == nullptr) {
        return;
    }
    emit player_->Seeked(positionUs);
}
