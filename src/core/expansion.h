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
};

// Turns a word or expansion into the text to type.
//   "= 2 + 3"   -> "5"              (math, built in)
//   "$ date"    -> output of the shell command (built in)
//   other text  -> the first external processor whose "matches" call succeeds
//                  (executables in processorDirs, same protocol as the original TextSuggest)
// Anything else is typed literally.
Expansion expandText(const QString &value, const ExpandOptions &options);

// Executables in the processor dirs: file name -> path. Earlier dirs win.
QMap<QString, QString> findProcessors(const QStringList &dirs);

} // namespace ts
