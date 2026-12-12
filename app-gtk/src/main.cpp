#include <gtkmm.h>

#include <functional>
#include <memory>
#include <utility>

#include "MainWindow.h"
#include "core/Core.h"

namespace {

/// g_idle_add is safe to call from any thread; the task then runs on the GTK
/// main loop.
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

std::unique_ptr<MainWindow> g_window;

} // namespace

int main(int argc, char** argv)
{
    auto app = Gtk::Application::create("org.nmp.NeteaseMusicPlayer.Gtk");

    app->signal_activate().connect([&app] {
        auto& core = nmp::Core::instance();
        if (!core.initialized()) {
            // GTK already consumed its own arguments; Qt does not need them.
            if (!core.init(0, nullptr)) {
                g_warning("core init failed: %s", core.lastError().c_str());
                app->quit();
                return;
            }
            // Results produced on Core's I/O thread hop back to the GTK loop.
            core.setCallbackDispatcher(&postToMainLoop);
        }

        g_window = std::make_unique<MainWindow>(core.music(), core.player(), core.config());
        g_window->set_application(app);
        g_window->present();
    });

    app->signal_shutdown().connect([] {
        g_window.reset();
        nmp::Core::instance().shutdown();
    });

    return app->run(argc, argv);
}
