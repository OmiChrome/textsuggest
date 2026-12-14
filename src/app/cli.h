#pragma once

#include "app/options.h"

#include <QString>
#include <QStringList>

namespace ts {

struct Command {
    enum class Mode { Show, Daemon, Quit, InstallAutostart, Help, Version, Error };

    Mode mode = Mode::Show;
    Options options;
    QString text;  // help, version or error message
};

// `args` excludes the program name.
Command parseCommandLine(const QStringList &args);

// Writes ~/.config/autostart/textsuggest.desktop so the daemon starts at login.
// One argument of a .desktop Exec line, quoted and escaped per the Desktop Entry spec.
QString desktopExecQuote(const QString &argument);
QString autostartFilePath();
bool installAutostart(const QString &executable, QString *error);

} // namespace ts
