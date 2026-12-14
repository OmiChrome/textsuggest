#pragma once

#include <QString>
#include <QStringList>

namespace ts {

struct ProcessResult {
    bool started = false;
    bool timedOut = false;
    int exitCode = -1;
    QString output;
    QString error;

    bool ok() const { return started && !timedOut && exitCode == 0; }
};

// Runs a program without a shell, with stdin closed, and kills it after timeoutMs.
ProcessResult runProcess(const QString &program, const QStringList &args, int timeoutMs,
                         const QString &workingDir = {});

} // namespace ts
