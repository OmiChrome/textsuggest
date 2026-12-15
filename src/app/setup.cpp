#include "app/setup.h"

#include "app/cli.h"
#include "app/daemon.h"
#include "core/process.h"
#include "platform/desktop.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QThread>

#include <unistd.h>

namespace ts {

namespace {

bool isKde()
{
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"), Qt::CaseInsensitive);
}

bool waitForFile(const QString &path, int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (!QFileInfo::exists(path)) {
        if (timer.elapsed() > ms)
            return false;
        QThread::msleep(100);
    }
    return true;
}

} // namespace

bool SetupReport::ok() const
{
    for (const SetupStep &s : steps)
        if (!s.ok)
            return false;
    return true;
}

QString SetupReport::text() const
{
    QString out = QStringLiteral("TextSuggest setup\n\n");
    for (const SetupStep &s : steps) {
        out += (s.ok ? QStringLiteral("  ✓ ") : QStringLiteral("  ✗ ")) + s.what;
        if (!s.detail.isEmpty())
            out += QStringLiteral("\n      ") + QString(s.detail).replace(QLatin1Char('\n'), QStringLiteral("\n      "));
        out += QLatin1Char('\n');
    }
    if (ok()) {
        out += QStringLiteral(
            "\nAll set. Try it: in any text box (Kate, Firefox...) type  helo  , select it,\n"
            "press Meta+Shift+Space, pick \"hello\" with the arrow keys and press Enter.\n"
            "To use another key: System Settings → Keyboard → Shortcuts → TextSuggest.\n");
    } else {
        out += QStringLiteral("\nFix the ✗ items above, then run  textsuggest --setup  again.\n");
    }
    return out;
}

SetupReport runSetup(const SetupEnvironment &env)
{
    SetupReport report;
    const desktop::Backend backend = desktop::Backend::detect();

    SetupStep session{QStringLiteral("Desktop session"), backend.session != desktop::Session::Unknown, {}};
    switch (backend.session) {
    case desktop::Session::Wayland:
        session.detail = isKde() ? QStringLiteral("Wayland, KDE Plasma") : QStringLiteral("Wayland");
        break;
    case desktop::Session::X11:
        session.detail = QStringLiteral("X11");
        break;
    case desktop::Session::Unknown:
        session.detail = QStringLiteral("No graphical session found: run this from a terminal inside your desktop.");
        break;
    }
    report.steps << session;
    if (!session.ok)
        return report;

    SetupStep typer{QStringLiteral("Typing tool"), backend.typer != desktop::Typer::None, {}};
    typer.detail = typer.ok ? desktop::typerName(backend.typer)
                            : (backend.note.isEmpty() ? QStringLiteral("None found. On KDE Plasma: sudo pacman -S ydotool")
                                                      : backend.note);
    report.steps << typer;

    if (backend.typer == desktop::Typer::Ydotool) {
        const QByteArray path = env.uinputPath.toLocal8Bit();
        SetupStep uinput{QStringLiteral("Virtual keyboard access"), ::access(path.constData(), W_OK) == 0, {}};
        if (!uinput.ok)
            uinput.detail = QStringLiteral(
                "Your session cannot use %1 yet. Log out and back in once.\n"
                "If that does not help: sudo udevadm trigger --name-match=uinput").arg(env.uinputPath);
        report.steps << uinput;

        const QString runtime = env.runtimeDir.isEmpty() ? qEnvironmentVariable("XDG_RUNTIME_DIR") : env.runtimeDir;
        const QString socket = runtime + QStringLiteral("/.ydotool_socket");
        SetupStep service{QStringLiteral("ydotool service"), QFileInfo::exists(socket), {}};
        if (service.ok) {
            service.detail = QStringLiteral("running");
        } else if (uinput.ok) {
            const ProcessResult r = runProcess(QStringLiteral("systemctl"),
                                               {QStringLiteral("--user"), QStringLiteral("enable"), QStringLiteral("--now"),
                                                QStringLiteral("ydotool")}, 10000);
            service.ok = r.ok() && waitForFile(socket, env.serviceWaitMs);
            service.detail = service.ok ? QStringLiteral("started, and enabled at login")
                                        : QStringLiteral("Could not start it%1. Try: systemctl --user enable --now ydotool")
                                              .arg(r.error.isEmpty() ? QString() : QStringLiteral(" (") + r.error + QLatin1Char(')'));
        } else {
            service.detail = QStringLiteral("Starts once the virtual keyboard access above is fixed.");
        }
        report.steps << service;
    }

    QString error;
    SetupStep autostart{QStringLiteral("Starts at login"), installAutostart(env.executable, &error), {}};
    autostart.detail = autostart.ok ? QString() : error;
    report.steps << autostart;

    if (env.startDaemon) {
        SetupStep daemon{QStringLiteral("Background service"), Daemon::isRunning(), {}};
        if (daemon.ok) {
            daemon.detail = QStringLiteral("already running");
        } else {
            QProcess launch;  // detached, and quiet: its log would land in this report
            launch.setProgram(env.executable);
            launch.setArguments({QStringLiteral("--daemon")});
            launch.setStandardOutputFile(QProcess::nullDevice());
            launch.setStandardErrorFile(QProcess::nullDevice());
            daemon.ok = launch.startDetached();
            for (int i = 0; daemon.ok && i < 30 && !Daemon::isRunning(); ++i)
                QThread::msleep(100);
            daemon.ok = daemon.ok && Daemon::isRunning();
            daemon.detail = daemon.ok ? QStringLiteral("started") : QStringLiteral("Could not start: textsuggest --daemon");
        }
        report.steps << daemon;
    }
    return report;
}

} // namespace ts
