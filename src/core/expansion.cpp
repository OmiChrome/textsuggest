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

// Like v4: every processor whose "matches" accepts the current text transforms it,
// in name order, so processors can be chained.
Expansion runExternal(const QStringList &dirs, Expansion current)
{
    const QMap<QString, QString> processors = findProcessors(dirs);
    for (auto it = processors.cbegin(); it != processors.cend(); ++it) {
        const ProcessResult matches =
            runProcess(it.value(), {QStringLiteral("matches"), current.text}, kProcessorTimeoutMs);
        if (!matches.ok())
            continue;

        const ProcessResult result =
            runProcess(it.value(), {QStringLiteral("process"), current.text}, kProcessorTimeoutMs);
        if (!result.ok())
            return failure(Expansion::Kind::Processor, QStringLiteral("processor %1 failed").arg(it.key()));
        current.kind = Expansion::Kind::Processor;
        current.text = withoutTrailingNewline(result.output);
    }
    return current;
}

} // namespace

Expansion expandText(const QString &value, const ExpandOptions &options)
{
    if (!options.processing)
        return literal(value);

    const QString trimmed = value.trimmed();
    const bool preview = options.mode == ExpandMode::Preview;

    Expansion e = literal(value);
    if (trimmed.startsWith(QLatin1Char('='))) {
        e = runMath(trimmed.mid(1));
    } else if (trimmed.startsWith(QLatin1Char('$'))) {
        if (preview) {
            e.kind = Expansion::Kind::Deferred;
            return e;
        }
        e = runCommand(trimmed.mid(1).trimmed());
    }
    if (!e.ok)
        return e;

    if (preview) {
        // Processors are not run for a preview, so say the text may still change.
        e.processorsMayChange = !findProcessors(options.processorDirs).isEmpty();
        return e;
    }
    return runExternal(options.processorDirs, e);
}

QMap<QString, QString> findProcessors(const QStringList &dirs)
{
    QMap<QString, QString> found;
    for (int i = 0; i < dirs.size(); ++i) {
        const QFileInfoList entries = QDir(dirs.at(i)).entryInfoList(QDir::Files | QDir::Executable);
        for (const QFileInfo &fi : entries) {
            // Version 4's installer copied "command" and "math_expression" into the
            // system directory, and upgrading does not delete them. Both are built in
            // now; running the old ones after the built-ins would run command output as
            // shell code (command) or Python (math_expression). Only the user's own
            // directory (the first) may define processors with these names.
            if (i > 0 && (fi.fileName() == QLatin1String("command") ||
                          fi.fileName() == QLatin1String("math_expression")))
                continue;
            if (!found.contains(fi.fileName()))  // first dir wins
                found.insert(fi.fileName(), fi.absoluteFilePath());
        }
    }
    return found;
}

} // namespace ts
