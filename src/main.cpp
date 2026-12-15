#include "app/cli.h"
#include "app/daemon.h"
#include "app/launcher.h"
#include "app/setup.h"
#include "platform/desktop.h"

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
        printText(QStringLiteral("Autostart enabled (%1). TextSuggest will start its daemon at login.").arg(ts::autostartFilePath()), stdout);
        return 0;
    }
    case ts::Command::Mode::Setup: {
        QCoreApplication app(argc, argv);
        ts::SetupEnvironment env;
        env.executable = QCoreApplication::applicationFilePath();
        const ts::SetupReport report = ts::runSetup(env);
        printText(report.text(), stdout);
        return report.ok() ? 0 : 1;
    }
    case ts::Command::Mode::Quit: {
        QCoreApplication app(argc, argv);
        if (ts::Daemon::stop())
            return 0;
        printText(ts::Daemon::isRunning() ? QStringLiteral("The TextSuggest daemon did not exit.")
                                          : QStringLiteral("No TextSuggest daemon is running."),
                  stderr);
        return 1;
    }
    case ts::Command::Mode::Show:
    case ts::Command::Mode::Daemon:
        break;
    }

    // --stdout never opens a window: without any display (SSH, a TTY, a script)
    // run headless instead of aborting in the platform plugin.
    if (cmd.mode == ts::Command::Mode::Show && cmd.options.printOnly && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") &&
        qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("DISPLAY"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("textsuggest"));
    QApplication::setApplicationVersion(QStringLiteral(TEXTSUGGEST_VERSION));
    // Wayland compositors (KWin) use this as the app id, so window rules can target "textsuggest".
    QGuiApplication::setDesktopFileName(QStringLiteral("textsuggest"));
    QApplication::setQuitOnLastWindowClosed(false);

    // A running daemon answers instantly; typed-out results need the same process as the selection read,
    // so a printing run always stays local.
    if (cmd.mode == ts::Command::Mode::Show && !cmd.options.printOnly) {
        // The daemon reads its own environment, not ours: pass $TEXTSUGGEST_TYPER along
        // explicitly (an explicit --typer already wins and travels in args).
        if (ts::Daemon::forward(ts::argsForDaemon(args, cmd.options.typer, qEnvironmentVariable("TEXTSUGGEST_TYPER"))))
            return 0;
    }

    ts::Launcher launcher;

    if (cmd.mode == ts::Command::Mode::Daemon) {
        ts::Daemon daemon(&launcher);
        QString error;
        switch (daemon.listen(&error)) {
        case ts::Daemon::ListenResult::Listening:
            printText(QStringLiteral("TextSuggest daemon listening on %1").arg(daemon.socketPath()), stderr);
            return app.exec();
        case ts::Daemon::ListenResult::AlreadyRunning:
            printText(QStringLiteral("TextSuggest daemon is already running."), stderr);
            return 0;
        case ts::Daemon::ListenResult::Failed:
            printText(QStringLiteral("textsuggest: cannot start the daemon: %1").arg(error), stderr);
            return 1;
        }
    }

    QObject::connect(&launcher, &ts::Launcher::done, &app, &QCoreApplication::quit);
    QTimer::singleShot(0, &launcher, [&launcher, options = cmd.options] { launcher.show(options); });
    app.exec();
    return launcher.exitCode();
}
