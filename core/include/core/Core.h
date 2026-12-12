#pragma once

#include <functional>
#include <memory>
#include <string>

#include "core/IConfigService.h"
#include "core/IMusicService.h"
#include "core/IPlayerService.h"

namespace nmp {

/// Marshals a callback onto the frontend's UI thread.
///
/// Qt:    [](std::function<void()> f) {
///            QMetaObject::invokeMethod(qApp, f, Qt::QueuedConnection);
///        }
/// GTK:   g_idle_add(...);
/// FTXUI: push into the main loop's task queue.
using PostFn = std::function<void(std::function<void()>)>;

/// Owns every backend object, the I/O thread and the optional QCoreApplication.
///
/// QCloudMusicApi's Request performs a blocking call driven by a local event
/// loop, so it needs a QCoreApplication instance and must not run on a UI
/// thread. Core hides both details: init() creates the application object when
/// the frontend did not (GTK, FTXUI), and all API work runs on a dedicated I/O
/// thread.
class Core {
public:
    static Core& instance();

    /// Call once, on the main thread, after the frontend's own application
    /// object exists (QApplication for the Qt frontend, Gtk::Application for
    /// GTK). Safe to call before setCallbackDispatcher().
    bool init(int argc, char** argv);

    /// Stops the player, joins the I/O thread. Called from the destructor.
    void shutdown();

    bool initialized() const;

    /// Install the UI-thread dispatcher. Must be set before the first async
    /// call if callbacks are consumed by a GUI.
    void setCallbackDispatcher(PostFn post);

    IMusicService& music();
    IPlayerService& player();
    IConfigService& config();

    /// Human-readable reason for the last init() failure.
    const std::string& lastError() const;

private:
    Core();
    ~Core();
    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;

    struct Impl;
    std::unique_ptr<Impl> d_;
};

} // namespace nmp
