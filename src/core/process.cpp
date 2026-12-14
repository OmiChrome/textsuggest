#include "core/process.h"

#include <QProcess>

#include <csignal>
#include <sys/types.h>
#include <unistd.h>

namespace ts {

ProcessResult runProcess(const QString &program, const QStringList &args, int timeoutMs,
                         const QString &workingDir)
{
    ProcessResult result;
    QProcess proc;
    proc.setStandardInputFile(QProcess::nullDevice());
    if (!workingDir.isEmpty())
        proc.setWorkingDirectory(workingDir);
    // Own process group, so a timeout can stop the shell *and* everything it started.
    proc.setChildProcessModifier([] { ::setpgid(0, 0); });

    proc.start(program, args);
    if (!proc.waitForStarted(2000)) {
        result.error = proc.errorString();
        return result;
    }
    result.started = true;

    if (!proc.waitForFinished(timeoutMs)) {
        const qint64 pid = proc.processId();
        if (pid > 0)
            ::kill(-static_cast<pid_t>(pid), SIGKILL);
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
