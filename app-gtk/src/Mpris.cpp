#include "Mpris.h"

#include <gio/gio.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace nmp::gtk {
namespace {

constexpr const char* kPath = "/org/mpris/MediaPlayer2";
constexpr const char* kPlayerInterface = "org.mpris.MediaPlayer2.Player";
constexpr const char* kRootInterface = "org.mpris.MediaPlayer2";

const char kInterfaceXml[] = R"xml(
<node>
  <interface name="org.mpris.MediaPlayer2">
    <method name="Raise"/>
    <method name="Quit"/>
    <property name="CanQuit" type="b" access="read"/>
    <property name="CanRaise" type="b" access="read"/>
    <property name="HasTrackList" type="b" access="read"/>
    <property name="Identity" type="s" access="read"/>
    <property name="DesktopEntry" type="s" access="read"/>
    <property name="SupportedUriSchemes" type="as" access="read"/>
    <property name="SupportedMimeTypes" type="as" access="read"/>
  </interface>
  <interface name="org.mpris.MediaPlayer2.Player">
    <method name="Next"/>
    <method name="Previous"/>
    <method name="Pause"/>
    <method name="PlayPause"/>
    <method name="Stop"/>
    <method name="Play"/>
    <method name="Seek">
      <arg name="Offset" type="x" direction="in"/>
    </method>
    <method name="SetPosition">
      <arg name="TrackId" type="o" direction="in"/>
      <arg name="Position" type="x" direction="in"/>
    </method>
    <method name="OpenUri">
      <arg name="Uri" type="s" direction="in"/>
    </method>
    <signal name="Seeked">
      <arg name="Position" type="x"/>
    </signal>
    <property name="PlaybackStatus" type="s" access="read"/>
    <property name="LoopStatus" type="s" access="readwrite"/>
    <property name="Rate" type="d" access="readwrite"/>
    <property name="Shuffle" type="b" access="readwrite"/>
    <property name="Metadata" type="a{sv}" access="read"/>
    <property name="Volume" type="d" access="readwrite"/>
    <property name="Position" type="x" access="read"/>
    <property name="MinimumRate" type="d" access="read"/>
    <property name="MaximumRate" type="d" access="read"/>
    <property name="CanGoNext" type="b" access="read"/>
    <property name="CanGoPrevious" type="b" access="read"/>
    <property name="CanPlay" type="b" access="read"/>
    <property name="CanPause" type="b" access="read"/>
    <property name="CanSeek" type="b" access="read"/>
    <property name="CanControl" type="b" access="read"/>
  </interface>
</node>
)xml";

std::string trackPath(const std::string& songId)
{
    std::string id = songId.empty() ? "none" : songId;
    for (const char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
            || (c >= '0' && c <= '9') || c == '_';
        if (!ok) {
            id = "none";
            break;
        }
    }
    return "/io/github/jianyin/simplene/track/" + id;
}

GVariant* buildMetadata(const MprisSnapshot& snapshot)
{
    GVariantBuilder metadata;
    g_variant_builder_init(&metadata, G_VARIANT_TYPE("a{sv}"));

    const std::string path = trackPath(snapshot.trackId);
    g_variant_builder_add(&metadata, "{sv}", "mpris:trackid",
                          g_variant_new_object_path(path.c_str()));
    g_variant_builder_add(&metadata, "{sv}", "mpris:length",
                          g_variant_new_int64(snapshot.lengthUs));
    if (!snapshot.title.empty()) {
        g_variant_builder_add(&metadata, "{sv}", "xesam:title",
                              g_variant_new_string(snapshot.title.c_str()));
    }
    if (!snapshot.album.empty()) {
        g_variant_builder_add(&metadata, "{sv}", "xesam:album",
                              g_variant_new_string(snapshot.album.c_str()));
    }
    if (!snapshot.artUrl.empty()) {
        g_variant_builder_add(&metadata, "{sv}", "mpris:artUrl",
                              g_variant_new_string(snapshot.artUrl.c_str()));
    }

    GVariantBuilder artists;
    g_variant_builder_init(&artists, G_VARIANT_TYPE("as"));
    if (!snapshot.artists.empty()) {
        std::size_t start = 0;
        const std::string separator = " / ";
        std::size_t found = snapshot.artists.find(separator);
        while (true) {
            const std::string name = found == std::string::npos
                ? snapshot.artists.substr(start)
                : snapshot.artists.substr(start, found - start);
            if (!name.empty()) {
                g_variant_builder_add(&artists, "s", name.c_str());
            }
            if (found == std::string::npos) {
                break;
            }
            start = found + separator.size();
            found = snapshot.artists.find(separator, start);
        }
    }
    g_variant_builder_add(&metadata, "{sv}", "xesam:artist", g_variant_builder_end(&artists));

    return g_variant_builder_end(&metadata);
}

} // namespace

struct MprisService::Impl {
    std::function<MprisSnapshot()> snapshot;
    MprisActions actions;
    std::string desktopEntry;
    GDBusNodeInfo* node = nullptr;
    GDBusConnection* connection = nullptr;
    guint ownerId = 0;
    guint rootRegistration = 0;
    guint playerRegistration = 0;

    MprisSnapshot read() const { return snapshot ? snapshot() : MprisSnapshot{}; }
};

namespace {

MprisService::Impl* implOf(gpointer userData)
{
    return static_cast<MprisService::Impl*>(userData);
}

void emitSeeked(MprisService::Impl* impl, gint64 positionUs)
{
    if (impl->connection == nullptr) {
        return;
    }
    g_dbus_connection_emit_signal(impl->connection,
                                  nullptr,
                                  kPath,
                                  kPlayerInterface,
                                  "Seeked",
                                  g_variant_new("(x)", positionUs),
                                  nullptr);
}

GVariant* propertyValue(MprisService::Impl* impl, const gchar* interfaceName,
                        const gchar* property)
{
    const MprisSnapshot snapshot = impl->read();

    if (g_strcmp0(interfaceName, kRootInterface) == 0) {
        if (g_strcmp0(property, "CanQuit") == 0 || g_strcmp0(property, "CanRaise") == 0) {
            return g_variant_new_boolean(TRUE);
        }
        if (g_strcmp0(property, "HasTrackList") == 0) {
            return g_variant_new_boolean(FALSE);
        }
        if (g_strcmp0(property, "Identity") == 0) {
            return g_variant_new_string("Simple NE Music");
        }
        if (g_strcmp0(property, "DesktopEntry") == 0) {
            return g_variant_new_string(impl->desktopEntry.c_str());
        }
        if (g_strcmp0(property, "SupportedUriSchemes") == 0
            || g_strcmp0(property, "SupportedMimeTypes") == 0) {
            return g_variant_new_strv(nullptr, 0);
        }
        return nullptr;
    }

    if (g_strcmp0(interfaceName, kPlayerInterface) != 0) {
        return nullptr;
    }

    if (g_strcmp0(property, "PlaybackStatus") == 0) {
        return g_variant_new_string(snapshot.playbackStatus.c_str());
    }
    if (g_strcmp0(property, "LoopStatus") == 0) {
        return g_variant_new_string("None");
    }
    if (g_strcmp0(property, "Rate") == 0 || g_strcmp0(property, "MinimumRate") == 0
        || g_strcmp0(property, "MaximumRate") == 0) {
        return g_variant_new_double(1.0);
    }
    if (g_strcmp0(property, "Shuffle") == 0) {
        return g_variant_new_boolean(FALSE);
    }
    if (g_strcmp0(property, "Metadata") == 0) {
        return buildMetadata(snapshot);
    }
    if (g_strcmp0(property, "Volume") == 0) {
        return g_variant_new_double(static_cast<double>(snapshot.volume) / 100.0);
    }
    if (g_strcmp0(property, "Position") == 0) {
        return g_variant_new_int64(static_cast<gint64>(snapshot.positionSec * 1000000.0));
    }
    if (g_strcmp0(property, "CanGoNext") == 0) {
        return g_variant_new_boolean(snapshot.canGoNext);
    }
    if (g_strcmp0(property, "CanGoPrevious") == 0) {
        return g_variant_new_boolean(snapshot.canGoPrevious);
    }
    if (g_strcmp0(property, "CanPlay") == 0) {
        return g_variant_new_boolean(snapshot.canPlay);
    }
    if (g_strcmp0(property, "CanPause") == 0 || g_strcmp0(property, "CanSeek") == 0
        || g_strcmp0(property, "CanControl") == 0) {
        return g_variant_new_boolean(TRUE);
    }
    return nullptr;
}

GVariant* onGetProperty(GDBusConnection*, const gchar*, const gchar* objectPath,
                        const gchar* interfaceName, const gchar* property,
                        GError** error, gpointer userData)
{
    (void)objectPath;
    GVariant* value = propertyValue(implOf(userData), interfaceName, property);
    if (value == nullptr) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                    "Unknown property %s.%s", interfaceName, property);
    }
    return value;
}

gboolean onSetProperty(GDBusConnection*, const gchar*, const gchar* objectPath,
                       const gchar* interfaceName, const gchar* property,
                       GVariant* value, GError** error, gpointer userData)
{
    (void)objectPath;
    (void)error;
    MprisService::Impl* impl = implOf(userData);

    if (g_strcmp0(interfaceName, kPlayerInterface) == 0) {
        if (g_strcmp0(property, "Volume") == 0) {
            double volume = 0.0;
            g_variant_get(value, "d", &volume);
            if (impl->actions.setVolume) {
                impl->actions.setVolume(static_cast<int>(
                    std::lround(std::clamp(volume, 0.0, 1.0) * 100.0)));
            }
            return TRUE;
        }
        if (g_strcmp0(property, "LoopStatus") == 0 || g_strcmp0(property, "Shuffle") == 0
            || g_strcmp0(property, "Rate") == 0) {
            return TRUE; // accepted but not implemented
        }
    }

    g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                "Property %s.%s is read-only", interfaceName, property);
    return FALSE;
}

void onMethodCall(GDBusConnection*, const gchar*, const gchar* objectPath,
                  const gchar* interfaceName, const gchar* methodName,
                  GVariant* parameters, GDBusMethodInvocation* invocation,
                  gpointer userData)
{
    (void)objectPath;
    MprisService::Impl* impl = implOf(userData);

    if (g_strcmp0(interfaceName, kRootInterface) == 0) {
        if (g_strcmp0(methodName, "Raise") == 0) {
            if (impl->actions.raise) {
                impl->actions.raise();
            }
        } else if (g_strcmp0(methodName, "Quit") == 0) {
            if (impl->actions.quit) {
                impl->actions.quit();
            }
        }
        g_dbus_method_invocation_return_value(invocation, nullptr);
        return;
    }

    if (g_strcmp0(interfaceName, kPlayerInterface) == 0) {
        if (g_strcmp0(methodName, "Play") == 0) {
            if (impl->actions.play) {
                impl->actions.play();
            }
        } else if (g_strcmp0(methodName, "Pause") == 0) {
            if (impl->actions.pause) {
                impl->actions.pause();
            }
        } else if (g_strcmp0(methodName, "PlayPause") == 0) {
            if (impl->actions.playPause) {
                impl->actions.playPause();
            }
        } else if (g_strcmp0(methodName, "Stop") == 0) {
            if (impl->actions.stop) {
                impl->actions.stop();
            }
        } else if (g_strcmp0(methodName, "Next") == 0) {
            if (impl->actions.next) {
                impl->actions.next();
            }
        } else if (g_strcmp0(methodName, "Previous") == 0) {
            if (impl->actions.previous) {
                impl->actions.previous();
            }
        } else if (g_strcmp0(methodName, "Seek") == 0) {
            gint64 offset = 0;
            g_variant_get(parameters, "(x)", &offset);
            const MprisSnapshot snapshot = impl->read();
            const double target = std::max(0.0, snapshot.positionSec + static_cast<double>(offset) / 1000000.0);
            if (impl->actions.seekTo) {
                impl->actions.seekTo(target);
            }
            emitSeeked(impl, static_cast<gint64>(target * 1000000.0));
        } else if (g_strcmp0(methodName, "SetPosition") == 0) {
            const gchar* track = nullptr;
            gint64 position = 0;
            g_variant_get(parameters, "(&ox)", &track, &position);
            const MprisSnapshot snapshot = impl->read();
            if (track != nullptr && trackPath(snapshot.trackId) == track) {
                const double target = std::max(0.0, static_cast<double>(position) / 1000000.0);
                if (impl->actions.seekTo) {
                    impl->actions.seekTo(target);
                }
                emitSeeked(impl, static_cast<gint64>(target * 1000000.0));
            }
        }
        // OpenUri is accepted but ignored: playback is driven by the UI queue.
        g_dbus_method_invocation_return_value(invocation, nullptr);
        return;
    }

    g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_INTERFACE,
                                          "Unknown interface %s", interfaceName);
}

const GDBusInterfaceVTable kInterfaceVTable = {
    onMethodCall,
    onGetProperty,
    onSetProperty,
    {},
};

void onBusAcquired(GDBusConnection* connection, const gchar* name, gpointer userData)
{
    (void)name;
    MprisService::Impl* impl = implOf(userData);
    impl->connection = static_cast<GDBusConnection*>(g_object_ref(connection));

    GError* error = nullptr;
    impl->rootRegistration = g_dbus_connection_register_object(
        connection, kPath, impl->node->interfaces[0], &kInterfaceVTable, impl, nullptr, &error);
    if (error != nullptr) {
        std::fprintf(stderr, "mpris: root interface: %s\n", error->message);
        g_clear_error(&error);
    }

    impl->playerRegistration = g_dbus_connection_register_object(
        connection, kPath, impl->node->interfaces[1], &kInterfaceVTable, impl, nullptr, &error);
    if (error != nullptr) {
        std::fprintf(stderr, "mpris: player interface: %s\n", error->message);
        g_clear_error(&error);
    }
}

} // namespace

MprisService::MprisService(std::function<MprisSnapshot()> snapshot, MprisActions actions)
    : impl_(new Impl)
{
    impl_->snapshot = std::move(snapshot);
    impl_->actions = std::move(actions);
}

MprisService::~MprisService()
{
    if (impl_->ownerId != 0) {
        g_bus_unown_name(impl_->ownerId);
    }
    if (impl_->connection != nullptr) {
        if (impl_->rootRegistration != 0) {
            g_dbus_connection_unregister_object(impl_->connection, impl_->rootRegistration);
        }
        if (impl_->playerRegistration != 0) {
            g_dbus_connection_unregister_object(impl_->connection, impl_->playerRegistration);
        }
        g_object_unref(impl_->connection);
    }
    if (impl_->node != nullptr) {
        g_dbus_node_info_unref(impl_->node);
    }
    delete impl_;
}

bool MprisService::start(const char* busName, const char* desktopEntry)
{
    impl_->desktopEntry = desktopEntry;

    GError* error = nullptr;
    impl_->node = g_dbus_node_info_new_for_xml(kInterfaceXml, &error);
    if (impl_->node == nullptr) {
        std::fprintf(stderr, "mpris: XML error: %s\n", error != nullptr ? error->message : "?");
        g_clear_error(&error);
        return false;
    }

    impl_->ownerId = g_bus_own_name(G_BUS_TYPE_SESSION,
                                    busName,
                                    G_BUS_NAME_OWNER_FLAGS_NONE,
                                    onBusAcquired,
                                    nullptr,
                                    nullptr,
                                    impl_,
                                    nullptr);
    return true;
}

void MprisService::notify()
{
    if (impl_->connection == nullptr) {
        return;
    }
    const MprisSnapshot snapshot = impl_->read();

    GVariantBuilder changed;
    g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&changed, "{sv}", "PlaybackStatus",
                          g_variant_new_string(snapshot.playbackStatus.c_str()));
    g_variant_builder_add(&changed, "{sv}", "Metadata", buildMetadata(snapshot));
    g_variant_builder_add(&changed, "{sv}", "Volume",
                          g_variant_new_double(static_cast<double>(snapshot.volume) / 100.0));
    g_variant_builder_add(&changed, "{sv}", "CanGoNext",
                          g_variant_new_boolean(snapshot.canGoNext));
    g_variant_builder_add(&changed, "{sv}", "CanGoPrevious",
                          g_variant_new_boolean(snapshot.canGoPrevious));
    g_variant_builder_add(&changed, "{sv}", "CanPlay", g_variant_new_boolean(snapshot.canPlay));

    g_dbus_connection_emit_signal(impl_->connection,
                                  nullptr,
                                  kPath,
                                  "org.freedesktop.DBus.Properties",
                                  "PropertiesChanged",
                                  g_variant_new("(sa{sv}as)", kPlayerInterface, &changed, nullptr),
                                  nullptr);
}

} // namespace nmp::gtk
