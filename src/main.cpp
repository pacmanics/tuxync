// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app.h"
#include "update.h"
#include <signal.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <unistd.h>
int main(int argc, char **argv) {
    umask(0077);
    if (geteuid() == 0)
        return 1;
    if (argc == 5 && QByteArray(argv[1]) == "--apply-update") {
        QCoreApplication app(argc, argv);
        const auto args = app.arguments();
        return Update::apply(args.at(2), args.at(3), args.at(4));
    }
    const bool replacing = argc == 4 && QByteArray(argv[1]) == "--replace-service";
    if (!replacing && (argc != 2 || QByteArray(argv[1]) != "--service")) {
        QApplication app(argc, argv);
        app.setApplicationName("Tuxync");
        app.setWindowIcon(QIcon(":/packaging/tuxync.svg"));
        app.setQuitOnLastWindowClosed(false);
        return gui();
    }
    sigset_t signalsToWatch;
    sigemptyset(&signalsToWatch);
    sigaddset(&signalsToWatch, SIGTERM);
    sigaddset(&signalsToWatch, SIGINT);
    if (pthread_sigmask(SIG_BLOCK, &signalsToWatch, nullptr))
        return 1;
    int fd = signalfd(-1, &signalsToWatch, SFD_CLOEXEC | SFD_NONBLOCK);
    if (fd < 0)
        return 1;
    qputenv("QT_XCB_GL_INTEGRATION", "none");
    qputenv("QT_QPA_PLATFORMTHEME", "generic");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName("Tuxync");
    QSocketNotifier quit(fd, QSocketNotifier::Read);
    QObject::connect(&quit, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    if (!QDir().mkpath(config()))
        return 1;
    QLockFile lock(runtime() + ".lock");
    if (replacing && !Update::takeOver(argv[2], argv[3]))
        return 1;
    if (!lock.tryLock(replacing ? 3000 : 0))
        return 0;
    Service service;
    return app.exec();
}
