#include "app/cli.h"
#include "app/daemon.h"
#include "app/launcher.h"

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QTimer>

#include <cstdio>

namespace {

QStringList argumentList(int argc, char **argv)
{
    QStringList args;
    for (int i = 1; i < argc; ++i)
        args << QString::fromLocal8Bit(argv[i]);
    return args;
}

void printText(const QString &text, FILE *stream)
{
    std::fputs(qPrintable(text + QLatin1Char('\n')), stream);
}

} // namespace

int main(int argc, char **argv)
{
    const QStringList args = argumentList(argc, argv);
    const ts::Command cmd = ts::parseCommandLine(args);

    switch (cmd.mode) {
    case ts::Command::Mode::Help:
    case ts::Command::Mode::Version:
        printText(cmd.text, stdout);
        return 0;
    case ts::Command::Mode::Error:
        printText(cmd.text, stderr);
        return 2;
    case ts::Command::Mode::InstallAutostart: {
        QCoreApplication app(argc, argv);
        QString error;
        if (!ts::installAutostart(QCoreApplication::applicationFilePath(), &error)) {
            printText(QStringLiteral("textsuggest: %1").arg(error), stderr);
            return 1;
        }
        printText(QStringLiteral("Autostart enabled. TextSuggest will start its daemon at login."), stdout);
        return 0;
    }
    case ts::Command::Mode::Quit: {
        QCoreApplication app(argc, argv);
        if (ts::Daemon::forward(args))
            return 0;
        printText(QStringLiteral("No TextSuggest daemon is running."), stderr);
        return 1;
    }
    case ts::Command::Mode::Show:
    case ts::Command::Mode::Daemon:
        break;
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("textsuggest"));
    QApplication::setApplicationVersion(QStringLiteral(TEXTSUGGEST_VERSION));
    // Wayland compositors (KWin) use this as the app id, so window rules can target "textsuggest".
    QGuiApplication::setDesktopFileName(QStringLiteral("textsuggest"));
    QApplication::setQuitOnLastWindowClosed(false);

    // A running daemon answers instantly; typed-out results need the same process as the selection read,
    // so a printing run always stays local.
    if (cmd.mode == ts::Command::Mode::Show && !cmd.options.printOnly && ts::Daemon::forward(args))
        return 0;

    ts::Launcher launcher;

    if (cmd.mode == ts::Command::Mode::Daemon) {
        ts::Daemon daemon(&launcher);
        if (!daemon.listen()) {
            printText(QStringLiteral("TextSuggest daemon is already running, or there is no private runtime "
                                     "directory ($XDG_RUNTIME_DIR) for its socket."), stderr);
            return 0;
        }
        return app.exec();
    }

    QObject::connect(&launcher, &ts::Launcher::done, &app, &QCoreApplication::quit);
    QTimer::singleShot(0, &launcher, [&launcher, options = cmd.options] { launcher.show(options); });
    app.exec();
    return launcher.exitCode();
}
