#include "core/process.h"

#include <QProcess>

namespace ts {

ProcessResult runProcess(const QString &program, const QStringList &args, int timeoutMs,
                         const QString &workingDir)
{
    ProcessResult result;
    QProcess proc;
    proc.setStandardInputFile(QProcess::nullDevice());
    if (!workingDir.isEmpty())
        proc.setWorkingDirectory(workingDir);

    proc.start(program, args);
    if (!proc.waitForStarted(2000)) {
        result.error = proc.errorString();
        return result;
    }
    result.started = true;

    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(1000);
        result.timedOut = true;
    }

    result.exitCode = proc.exitCode();
    result.output = QString::fromUtf8(proc.readAllStandardOutput());
    result.error = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    return result;
}

} // namespace ts
