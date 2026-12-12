#include <QApplication>
#include <QMetaObject>

#include <cstdio>
#include <cstring>
#include <functional>
#include <utility>

#include "MainWindow.h"
#include "core/Core.h"

namespace {

/// Headless smoke test used by CI: exercises Core init, config I/O and the
/// libmpv backend without needing a display or network access.
int runSelfTest(int argc, char** argv)
{
    auto& core = nmp::Core::instance();
    if (!core.init(argc, argv)) {
        std::fprintf(stderr, "self-test: core init failed: %s\n", core.lastError().c_str());
        return 2;
    }

    std::printf("config:  %s\n", core.config().filePath().c_str());
    std::printf("cache:   %s\n", core.config().cacheDir().c_str());
    std::printf("backend: %s\n", core.config().playerBackend().c_str());

    std::string error;
    if (!core.player().init(&error)) {
        std::fprintf(stderr, "self-test: player init failed: %s\n", error.c_str());
        core.shutdown();
        return 3;
    }
    core.player().setVolume(42);
    std::printf("volume:  %d\n", core.player().state().volume);

    core.shutdown();
    std::printf("self-test: ok\n");
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc > 1 && std::strcmp(argv[1], "--self-test") == 0) {
        return runSelfTest(argc, argv);
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("网易云音乐"));
    QApplication::setOrganizationName(QStringLiteral("nmp"));
    QApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.nmp.NeteaseMusicPlayer"));

    auto& core = nmp::Core::instance();
    if (!core.init(argc, argv)) {
        return 1;
    }

    // QCloudMusicApi work happens on Core's I/O thread; deliver results back to
    // the Qt main thread.
    core.setCallbackDispatcher([](std::function<void()> fn) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), std::move(fn), Qt::QueuedConnection);
    });

    MainWindow window(core.music(), core.player(), core.config());
    window.show();

    const int code = app.exec();
    core.shutdown();
    return code;
}
