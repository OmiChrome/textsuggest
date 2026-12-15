#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

namespace ts {

enum class ExpandMode {
    Full,     // run everything, including commands and external processors
    Preview,  // cheap, side-effect free: math only; commands and processors are deferred
};

struct ExpandOptions {
    bool processing = true;
    ExpandMode mode = ExpandMode::Full;
    QStringList processorDirs;
};

struct Expansion {
    enum class Kind { Literal, Math, Command, Processor, Deferred };

    Kind kind = Kind::Literal;
    bool ok = true;
    QString text;   // what should be typed
    QString error;  // why it failed (ok == false)
    bool processorsMayChange = false;  // preview only: external processors were not run
};

// Turns a word or expansion into the text to type.
//   "= 2 + 3"   -> "5"              (math, built in)
//   "$ date"    -> output of the shell command (built in)
// Then every external processor whose "matches" accepts the text transforms it, in
// name order (executables in processorDirs, same protocol and chaining as v4).
// Anything else is typed literally. Preview mode never runs commands or processors.
Expansion expandText(const QString &value, const ExpandOptions &options);

// Executables in the processor dirs: file name -> path. Earlier dirs win.
// "command" and "math_expression" are skipped outside the first dir: v4 leftovers, now built in.
QMap<QString, QString> findProcessors(const QStringList &dirs);

} // namespace ts
