#pragma once

#include "app/options.h"

#include <QString>
#include <QStringList>

namespace ts {

struct Command {
    enum class Mode { Show, Daemon, Quit, InstallAutostart, Setup, Help, Version, Error };

    Mode mode = Mode::Show;
    Options options;
    QString text;  // help, version or error message
};

// `args` excludes the program name.
Command parseCommandLine(const QStringList &args);

// Writes ~/.config/autostart/textsuggest.desktop so the daemon starts at login.
// One argument of a .desktop Exec line, quoted and escaped per the Desktop Entry spec.
// The arguments to send to a running daemon. The daemon reads its own environment,
// so a valid $TEXTSUGGEST_TYPER (passed in envTyper) is added as --typer, first in the
// list so it is always parsed as an option. An explicit --typer in args wins.
QStringList argsForDaemon(const QStringList &args, const QString &explicitTyper, const QString &envTyper);
QString desktopExecQuote(const QString &argument);
QString autostartFilePath();
bool installAutostart(const QString &executable, QString *error);

} // namespace ts
