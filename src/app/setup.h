#pragma once

#include <QString>
#include <QStringList>

namespace ts {

// One line of `textsuggest --setup`: a check, whether it passed, and what to do if not.
struct SetupStep {
    QString what;
    bool ok = false;
    QString detail;  // shown after the check: what was done, or how to fix it
};

struct SetupReport {
    QList<SetupStep> steps;
    bool ok() const;
    QString text() const;  // the report as shown to the user
};

// Where the checks look; the defaults are the real system, tests point them elsewhere.
struct SetupEnvironment {
    QString executable;                       // this program, for autostart and the daemon
    QString uinputPath = QStringLiteral("/dev/uinput");
    QString runtimeDir;                       // $XDG_RUNTIME_DIR when empty
    int serviceWaitMs = 4000;                 // how long to wait for ydotoold's socket
    bool startDaemon = true;
};

// Checks what TextSuggest needs and fixes what it can without root: enables the
// ydotool user service, turns on autostart and starts the background daemon.
// Anything it cannot fix comes with one command or click to fix it.
SetupReport runSetup(const SetupEnvironment &env);

} // namespace ts
