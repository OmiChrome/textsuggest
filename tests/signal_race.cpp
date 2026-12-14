// Sends SIGTERM from another thread at the worst moment: the child has started but
// its process group is not recorded yet. TextSuggest must still stop the child
// before dying. tests/signal_race.sh checks the outcome from outside.
#include "core/process.h"

#include <csignal>
#include <pthread.h>
#include <cstdio>
#include <thread>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s MARKER\n", argv[0]);
        return 2;
    }
    ts::testing::setRegistrationHook([] {
        // This thread has SIGTERM blocked here, so another thread must take it,
        // as Qt's Wayland event thread could. A new thread inherits the block, while
        // Qt's threads start before it, so lift it there first.
        std::thread([] {
            sigset_t term;
            sigemptyset(&term);
            sigaddset(&term, SIGTERM);
            ::pthread_sigmask(SIG_UNBLOCK, &term, nullptr);
            ::kill(::getpid(), SIGTERM);
        }).join();
        ::usleep(100 * 1000);  // give a wrongly exiting handler time to exit
    });
    ts::runProcess(QStringLiteral("sh"),
                   {QStringLiteral("-c"), QStringLiteral("sleep 1; touch \"$1\""),
                    QStringLiteral("sh"), QString::fromLocal8Bit(argv[1])},
                   10000);
    std::fprintf(stderr, "survived SIGTERM\n");
    return 1;
}
