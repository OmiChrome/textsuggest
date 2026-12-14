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

// While a child is being started and its group recorded, a SIGINT/SIGTERM taken by
// any thread (Qt has more than one, e.g. the Wayland event thread) must not exit
// before the group can be killed. The handler then only records the signal, and the
// starting thread acts on it once the group is known. One atomic word, so this is
// async-signal-safe and race-free: whichever side moves it off Registering first wins.
constexpr int Idle = 0;
constexpr int Registering = -1;
std::atomic<int> g_state{Idle};  // Idle, Registering, or the deferred signal number
static_assert(std::atomic<int>::is_always_lock_free);
static_assert(std::atomic<pid_t>::is_always_lock_free);

[[noreturn]] void stopGroupAndDie(int sig)
{
    const pid_t group = g_runningGroup.load();
    if (group > 0)
        ::kill(-group, SIGKILL);
    ::signal(sig, SIG_DFL);  // then die of the same signal, as without this handler
    sigset_t self;           // (inside the handler it is blocked: raise would only queue it)
    sigemptyset(&self);
    sigaddset(&self, sig);
    ::pthread_sigmask(SIG_UNBLOCK, &self, nullptr);
    ::raise(sig);
    ::_exit(128 + sig);  // only if the signal is blocked in this thread
}

extern "C" void stopRunningGroupAndExit(int sig)
{
    int expected = Registering;
    if (g_state.compare_exchange_strong(expected, sig) || expected > 0)
        return;  // a child is being registered: its starter will finish the job
    stopGroupAndDie(sig);
}

void (*g_registrationHook)() = nullptr;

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

namespace testing {
void setRegistrationHook(void (*hook)())
{
    g_registrationHook = hook;
}
} // namespace testing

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
    // This thread blocks SIGINT/SIGTERM from before the child exists until its group
    // is recorded; other threads defer to it through g_state. The child gets the
    // original mask back before exec. runProcess is called from one thread at a time.
    sigset_t stopSignals, previous;
    sigemptyset(&stopSignals);
    sigaddset(&stopSignals, SIGINT);
    sigaddset(&stopSignals, SIGTERM);
    ::pthread_sigmask(SIG_BLOCK, &stopSignals, &previous);
    proc.setChildProcessModifier([previous] {
        ::setpgid(0, 0);
        ::sigprocmask(SIG_SETMASK, &previous, nullptr);
    });

    g_state.store(Registering);
    proc.start(program, args);
    const bool started = proc.waitForStarted(2000);
    if (g_registrationHook)
        g_registrationHook();
    if (started)
        g_runningGroup.store(static_cast<pid_t>(proc.processId()));
    int expected = Registering;
    if (!g_state.compare_exchange_strong(expected, Idle)) {
        // Another thread got SIGINT/SIGTERM meanwhile and left it to us.
        g_state.store(Idle);
        ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
        stopGroupAndDie(expected);
    }
    ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    if (!started) {
        result.error = proc.errorString();
        return result;
    }
    result.started = true;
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
