#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace ts {

struct ProcessResult {
    bool started = false;
    bool timedOut = false;
    int exitCode = -1;
    QString output;
    QByteArray rawOutput;  // stdout bytes as is, for binary data such as images
    QString error;

    bool ok() const { return started && !timedOut && exitCode == 0; }
};

// Runs a program without a shell and kills its whole process group after timeoutMs.
// stdin is closed unless input is given, in which case it is written and then closed.
// If TextSuggest gets SIGINT or SIGTERM meanwhile, the program's group is stopped too.
ProcessResult runProcess(const QString &program, const QStringList &args, int timeoutMs,
                         const QString &workingDir = {}, const QByteArray *input = nullptr);

namespace testing {
// Called by runProcess after the child starts and before its group is recorded,
// so a test can deliver a signal in exactly that window.
void setRegistrationHook(void (*hook)());
} // namespace testing

} // namespace ts
