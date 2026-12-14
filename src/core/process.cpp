#include "core/process.h"

#include <QProcess>

#include <atomic>
#include <csignal>
#include <mutex>
#include <pthread.h>
#include <sys/types.h>
#include <unistd.h>

namespace ts {

namespace {

// The child runs in its own process group (so a timeout can stop all of it), which
// also means a terminal's Ctrl-C does not reach it. Forward the signal ourselves.
std::atomic<pid_t> g_runningGroup{0};

extern "C" void stopRunningGroupAndExit(int sig)
{
    const pid_t group = g_runningGroup.load();
    if (group > 0)
        ::kill(-group, SIGKILL);
    ::signal(sig, SIG_DFL);  // then die of the same signal, as without this handler
    ::raise(sig);
}

void installSignalForwarding()
{
    static std::once_flag once;
    std::call_once(once, [] {
        for (int sig : {SIGINT, SIGTERM}) {
            struct sigaction current {};
            if (::sigaction(sig, nullptr, &current) != 0 || current.sa_handler != SIG_DFL)
                continue;  // someone else handles it (or ignores it): leave that alone
            struct sigaction action {};
            action.sa_handler = stopRunningGroupAndExit;
            sigemptyset(&action.sa_mask);
            ::sigaction(sig, &action, nullptr);
        }
    });
}

} // namespace

ProcessResult runProcess(const QString &program, const QStringList &args, int timeoutMs,
                         const QString &workingDir, const QByteArray *input)
{
    installSignalForwarding();
    ProcessResult result;
    QProcess proc;
    if (!input)
        proc.setStandardInputFile(QProcess::nullDevice());
    if (!workingDir.isEmpty())
        proc.setWorkingDirectory(workingDir);
    // Own process group, so a timeout can stop the shell *and* everything it started.
    // SIGINT/SIGTERM stay blocked from before the child exists until its group is
    // recorded, so the handler can never run in between and miss it. Pending signals
    // are delivered on unblock. The child gets the original mask back before exec.
    sigset_t stopSignals, previous;
    sigemptyset(&stopSignals);
    sigaddset(&stopSignals, SIGINT);
    sigaddset(&stopSignals, SIGTERM);
    ::pthread_sigmask(SIG_BLOCK, &stopSignals, &previous);
    proc.setChildProcessModifier([previous] {
        ::setpgid(0, 0);
        ::sigprocmask(SIG_SETMASK, &previous, nullptr);
    });

    proc.start(program, args);
    if (!proc.waitForStarted(2000)) {
        ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
        result.error = proc.errorString();
        return result;
    }
    result.started = true;
    g_runningGroup.store(static_cast<pid_t>(proc.processId()));
    ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    if (input) {
        proc.write(*input);
        proc.closeWriteChannel();
    }

    if (!proc.waitForFinished(timeoutMs)) {
        const qint64 pid = proc.processId();
        if (pid > 0)
            ::kill(-static_cast<pid_t>(pid), SIGKILL);
        proc.kill();
        proc.waitForFinished(1000);
        result.timedOut = true;
    }
    g_runningGroup.store(0);

    result.exitCode = proc.exitCode();
    result.rawOutput = proc.readAllStandardOutput();
    result.output = QString::fromUtf8(result.rawOutput);
    result.error = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    return result;
}

} // namespace ts
