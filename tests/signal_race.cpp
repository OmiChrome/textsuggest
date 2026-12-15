// TextSuggest must stop a running command when it gets SIGTERM, and then die of
// SIGTERM itself (not exit normally), in two cases:
//  - plain: the signal arrives while the command runs;
//  - race:  another thread takes it while the command's group is being recorded,
//           as Qt's Wayland event thread could.
// Each case runs in a forked child; the parent checks how it ended with waitpid.
#include "core/process.h"

#include <QFileInfo>
#include <QTemporaryDir>

#include <csignal>
#include <cstdio>
#include <pthread.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace {

void sendTermFromAnotherThread()
{
    // This thread has SIGTERM blocked here. A new thread inherits that, while Qt's
    // threads start before it, so lift it there first.
    std::thread([] {
        sigset_t term;
        sigemptyset(&term);
        sigaddset(&term, SIGTERM);
        ::pthread_sigmask(SIG_UNBLOCK, &term, nullptr);
        ::kill(::getpid(), SIGTERM);
    }).join();
    ::usleep(100 * 1000);  // give a wrongly exiting handler time to exit
}

[[noreturn]] void runCommand(const QString &started, const QString &late)
{
    ts::runProcess(QStringLiteral("sh"),
                   {QStringLiteral("-c"), QStringLiteral("touch \"$1\"; sleep 1; touch \"$2\""),
                    QStringLiteral("sh"), started, late},
                   10000);
    std::fprintf(stderr, "survived SIGTERM\n");
    ::_exit(1);
}

bool check(const char *name, bool race)
{
    QTemporaryDir dir;
    const QString started = dir.filePath(QStringLiteral("started"));
    const QString late = dir.filePath(QStringLiteral("late"));

    const pid_t child = ::fork();
    if (child == 0) {
        if (race)
            ts::testing::setRegistrationHook(sendTermFromAnotherThread);
        runCommand(started, late);
    }
    if (!race) {
        for (int i = 0; i < 200 && !QFileInfo::exists(started); ++i)
            ::usleep(10 * 1000);
        if (!QFileInfo::exists(started)) {
            std::printf("FAIL %s: the command never started\n", name);
            ::kill(child, SIGKILL);
            return false;
        }
        ::kill(child, SIGTERM);
    }

    int status = 0;
    ::waitpid(child, &status, 0);
    if (!WIFSIGNALED(status) || WTERMSIG(status) != SIGTERM) {
        std::printf("FAIL %s: expected death by SIGTERM, got %s %d\n", name,
                    WIFSIGNALED(status) ? "signal" : "exit",
                    WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
        return false;
    }
    ::sleep(2);  // the command would have touched `late` after 1 s
    if (QFileInfo::exists(late)) {
        std::printf("FAIL %s: the command outlived TextSuggest\n", name);
        return false;
    }
    std::printf("PASS %s\n", name);
    return true;
}

} // namespace

int main()
{
    const bool plain = check("SIGTERM while a command runs", false);
    const bool race = check("SIGTERM in another thread during registration", true);
    return plain && race ? 0 : 1;
}
