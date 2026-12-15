#pragma once

#include <QHash>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

namespace ts {

struct Paths {
    QString configDir;
    QString customWordsFile;
    QString historyFile;
    QString ignoreFile;
    QStringList processorDirs;   // highest priority first
    QStringList dictionaryDirs;  // highest priority first

    static Paths standard();
};

// User data: custom words, usage history and the ignore list.
// The JSON layout matches the original TextSuggest, so existing
// ~/.config/textsuggest files keep working.
class Data {
public:
    explicit Data(Paths paths);

    // Missing files count as empty. A file that cannot be parsed is moved aside
    // (name.broken-<time>) and reported through lastError().
    void load();
    // Applies this session's history and ignore changes to the files as they are on
    // disk now, writing only the files that changed. custom-words.json is only ever read.
    bool save(QString *error = nullptr);

    const QMap<QString, QString> &customWords() const { return m_custom; }
    bool isCustom(const QString &word) const { return m_custom.contains(word); }
    // Custom expansion for a word, or the word itself when it has none.
    QString expansionFor(const QString &word) const;

    int historyCount(const QString &word) const { return m_history.value(word, 0); }
    void recordUse(const QString &word);
    void forget(const QString &word);

    bool isIgnored(const QString &word) const { return m_ignored.contains(word); }
    void ignore(const QString &word);

    const Paths &paths() const { return m_paths; }
    const QString &lastError() const { return m_lastError; }

private:
    struct Change {
        enum Kind { Use, Forget, Ignore } kind;
        QString word;
    };

    Paths m_paths;
    QList<Change> m_pending;
    QMap<QString, QString> m_custom;
    QHash<QString, int> m_history;
    QSet<QString> m_ignored;
    QString m_lastError;
};

namespace testing {
// Makes every write of this exact path fail (empty: none), to test partial saves.
// Permissions cannot do it reliably: tests may run as root.
void failWritesTo(const QString &path);
} // namespace testing

} // namespace ts
