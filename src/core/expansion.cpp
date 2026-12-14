#include "core/expansion.h"

#include "core/mathexpr.h"
#include "core/process.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>

namespace ts {
namespace {

constexpr int kCommandTimeoutMs = 5000;
constexpr int kProcessorTimeoutMs = 3000;

// The shell adds one trailing newline to command output; the user did not ask for it.
QString withoutTrailingNewline(QString s)
{
    if (s.endsWith(QLatin1Char('\n')))
        s.chop(1);
    if (s.endsWith(QLatin1Char('\r')))
        s.chop(1);
    return s;
}

Expansion literal(const QString &text)
{
    Expansion e;
    e.text = text;
    return e;
}

Expansion failure(Expansion::Kind kind, const QString &error)
{
    Expansion e;
    e.kind = kind;
    e.ok = false;
    e.error = error;
    return e;
}

Expansion runMath(const QString &expression)
{
    const math::Result r = math::evaluate(expression);
    if (!r.ok)
        return failure(Expansion::Kind::Math, r.error);
    Expansion e;
    e.kind = Expansion::Kind::Math;
    e.text = math::format(r.value);
    return e;
}

Expansion runCommand(const QString &command)
{
    if (command.isEmpty())
        return failure(Expansion::Kind::Command, QStringLiteral("empty command"));

    const ProcessResult r = runProcess(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), command},
                                       kCommandTimeoutMs, QDir::homePath());
    if (!r.started)
        return failure(Expansion::Kind::Command, QStringLiteral("cannot start shell: %1").arg(r.error));
    if (r.timedOut)
        return failure(Expansion::Kind::Command, QStringLiteral("command timed out"));
    if (r.exitCode != 0) {
        const QString why = r.error.isEmpty() ? QStringLiteral("exit code %1").arg(r.exitCode) : r.error;
        return failure(Expansion::Kind::Command, QStringLiteral("command failed: %1").arg(why));
    }
    Expansion e;
    e.kind = Expansion::Kind::Command;
    e.text = withoutTrailingNewline(r.output);
    return e;
}

Expansion runExternal(const QStringList &dirs, const QString &value)
{
    const QMap<QString, QString> processors = findProcessors(dirs);
    for (auto it = processors.cbegin(); it != processors.cend(); ++it) {
        const ProcessResult matches =
            runProcess(it.value(), {QStringLiteral("matches"), value}, kProcessorTimeoutMs);
        if (!matches.ok())
            continue;

        const ProcessResult result =
            runProcess(it.value(), {QStringLiteral("process"), value}, kProcessorTimeoutMs);
        if (!result.ok())
            return failure(Expansion::Kind::Processor,
                           QStringLiteral("processor %1 failed").arg(it.key()));
        Expansion e;
        e.kind = Expansion::Kind::Processor;
        e.text = withoutTrailingNewline(result.output);
        return e;
    }
    return literal(value);
}

} // namespace

Expansion expandText(const QString &value, const ExpandOptions &options)
{
    if (!options.processing)
        return literal(value);

    const QString trimmed = value.trimmed();
    const bool preview = options.mode == ExpandMode::Preview;

    if (trimmed.startsWith(QLatin1Char('='))) {
        return runMath(trimmed.mid(1));
    }

    if (trimmed.startsWith(QLatin1Char('$'))) {
        if (preview) {
            Expansion e;
            e.kind = Expansion::Kind::Deferred;
            return e;
        }
        return runCommand(trimmed.mid(1).trimmed());
    }

    if (preview)
        return literal(value);
    return runExternal(options.processorDirs, value);
}

QMap<QString, QString> findProcessors(const QStringList &dirs)
{
    QMap<QString, QString> found;
    for (const QString &dir : dirs) {
        const QFileInfoList entries = QDir(dir).entryInfoList(QDir::Files | QDir::Executable);
        for (const QFileInfo &fi : entries) {
            if (!found.contains(fi.fileName()))  // first dir wins
                found.insert(fi.fileName(), fi.absoluteFilePath());
        }
    }
    return found;
}

} // namespace ts
