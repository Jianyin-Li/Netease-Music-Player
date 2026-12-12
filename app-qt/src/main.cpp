#include <QApplication>
#include <QMetaObject>

#include <functional>
#include <utility>

#include "MainWindow.h"
#include "core/Core.h"

int main(int argc, char** argv)
{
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
