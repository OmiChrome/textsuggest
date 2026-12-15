#pragma once

#include <QHash>
#include <QStringList>

namespace ts {

// Word lists loaded from <name>.txt files (one word per line) in the dictionary dirs.
// The first directory that provides a language wins. Files load on first use.
class Lexicon {
public:
    explicit Lexicon(const QStringList &dictionaryDirs);

    QStringList languages() const;
    // Installed name for a language, matched case-insensitively. Empty if missing.
    QString canonical(const QString &language) const;
    const QStringList &words(const QString &language);

private:
    QHash<QString, QString> m_files;      // lower-case name -> path
    QHash<QString, QString> m_names;      // lower-case name -> display name
    QHash<QString, QStringList> m_words;  // lower-case name -> loaded words
};

} // namespace ts
