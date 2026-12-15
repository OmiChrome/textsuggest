#include "core/data.h"

#include <algorithm>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>

#ifndef TEXTSUGGEST_DATA_DIR
#define TEXTSUGGEST_DATA_DIR "/usr/share/textsuggest"
#endif

namespace ts {
namespace {

// Reads a JSON file. Returns true with `doc` set when the file is absent
// (doc stays empty) or valid. Returns false when it exists but is corrupt.
bool readJson(const QString &path, QJsonDocument &doc, QString &error)
{
    QFile file(path);
    if (!file.exists())
        return true;
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("cannot read %1: %2").arg(path, file.errorString());
        return false;
    }
    QJsonParseError parseError;
    doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        error = QStringLiteral("%1 is not valid JSON: %2").arg(path, parseError.errorString());
        return false;
    }
    return true;
}

// Moves a corrupt file aside so the user keeps their data and the app can start.
void quarantine(const QString &path)
{
    const QString backup = path + QStringLiteral(".broken-") +
                           QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddHHmmss"));
    QFile::rename(path, backup);
}

QString &failingWritePath()
{
    static QString path;
    return path;
}

bool writeJson(const QString &path, const QJsonValue &value, QString &error)
{
    if (!failingWritePath().isEmpty() && path == failingWritePath()) {
        error = QStringLiteral("cannot write %1: injected failure").arg(path);
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    const QJsonDocument doc = value.isObject() ? QJsonDocument(value.toObject())
                                               : QJsonDocument(value.toArray());
    file.write(doc.toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        error = QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

} // namespace

Paths Paths::standard()
{
    QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (configHome.isEmpty())
        configHome = QDir::homePath() + QStringLiteral("/.config");

    Paths p;
    p.configDir = configHome + QStringLiteral("/textsuggest");
    p.customWordsFile = p.configDir + QStringLiteral("/custom-words.json");
    p.historyFile = p.configDir + QStringLiteral("/history.json");
    p.ignoreFile = p.configDir + QStringLiteral("/ignore.json");

    QStringList dataDirs;
    const QString override = qEnvironmentVariable("TEXTSUGGEST_DATA_DIR");
    if (!override.isEmpty())
        dataDirs << override;
    // Relative to the binary first, so `cmake --install --prefix /opt/x` works without
    // rebuilding; with the default prefix this is the same as the compiled-in path.
    if (QCoreApplication::instance())
        dataDirs << QDir::cleanPath(QCoreApplication::applicationDirPath() +
                                    QStringLiteral("/../share/textsuggest"));
    dataDirs << QDir::cleanPath(QStringLiteral(TEXTSUGGEST_DATA_DIR));
    dataDirs.removeDuplicates();

    p.processorDirs << p.configDir + QStringLiteral("/processors");
    p.dictionaryDirs << p.configDir + QStringLiteral("/dictionaries");
    for (const QString &dir : std::as_const(dataDirs)) {
        p.processorDirs << dir + QStringLiteral("/processors");
        p.dictionaryDirs << dir + QStringLiteral("/dictionaries");
    }
    return p;
}

Data::Data(Paths paths) : m_paths(std::move(paths)) {}

namespace {

// Each reader returns false only for a file that exists but cannot be parsed.
bool readHistory(const QString &path, QHash<QString, int> &out, QString &error)
{
    QJsonDocument doc;
    if (!readJson(path, doc, error))
        return false;
    const QJsonObject obj = doc.object();
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (it.value().isDouble() && it.value().toInt() > 0)
            out.insert(it.key(), it.value().toInt());
    }
    return true;
}

bool readIgnored(const QString &path, QSet<QString> &out, QString &error)
{
    QJsonDocument doc;
    if (!readJson(path, doc, error))
        return false;
    for (const QJsonValue &v : doc.array()) {
        if (v.isString())
            out.insert(v.toString());
    }
    return true;
}

} // namespace

void Data::load()
{
    m_custom.clear();
    m_history.clear();
    m_ignored.clear();
    m_lastError.clear();
    // m_pending is kept: changes a failed save could not write yet are replayed
    // onto the fresh state below and written by the next save.

    // Reads one file; a corrupt one is moved aside, but only under the save lock and
    // after reading it again there, so a valid file that another TextSuggest wrote
    // meanwhile (it saves under the same lock) is used, never moved away.
    const auto loadFile = [this](const QString &path, const auto &read) {
        QString error;
        if (read(error))
            return;
        QLockFile lock(m_paths.configDir + QStringLiteral("/.save.lock"));
        if (!lock.tryLock(3000)) {
            m_lastError = error;  // left in place; tried again on the next load
            return;
        }
        if (read(error))
            return;
        quarantine(path);
        m_lastError = error;
    };

    loadFile(m_paths.customWordsFile, [this](QString &error) {
        m_custom.clear();
        QJsonDocument doc;
        if (!readJson(m_paths.customWordsFile, doc, error))
            return false;
        const QJsonObject obj = doc.object();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            if (!it.key().isEmpty() && it.value().isString())
                m_custom.insert(it.key(), it.value().toString());
        }
        return true;
    });
    loadFile(m_paths.historyFile, [this](QString &error) {
        m_history.clear();
        return readHistory(m_paths.historyFile, m_history, error);
    });
    loadFile(m_paths.ignoreFile, [this](QString &error) {
        m_ignored.clear();
        return readIgnored(m_paths.ignoreFile, m_ignored, error);
    });
    for (const Change &c : std::as_const(m_pending)) {
        switch (c.kind) {
        case Change::Use: ++m_history[c.word]; break;
        case Change::Forget: m_history.remove(c.word); break;
        case Change::Ignore: m_ignored.insert(c.word); break;
        }
    }
}

void Data::recordUse(const QString &word)
{
    ++m_history[word];
    m_pending.append({Change::Use, word});
}

void Data::forget(const QString &word)
{
    m_history.remove(word);
    m_pending.append({Change::Forget, word});
}

void Data::ignore(const QString &word)
{
    m_ignored.insert(word);
    m_pending.append({Change::Ignore, word});
}

bool Data::save(QString *error)
{
    if (m_pending.isEmpty())
        return true;
    QDir().mkpath(m_paths.configDir);

    // One lock for the whole read-replay-write, shared by every TextSuggest of this user
    // (daemons on other displays too), so two saves cannot both read the old count.
    QLockFile lock(m_paths.configDir + QStringLiteral("/.save.lock"));
    if (!lock.tryLock(3000)) {
        if (error)
            *error = QStringLiteral("another TextSuggest is saving; will retry next time");
        return false;  // pending changes are kept for the next save
    }

    // Replay this session's changes onto what is on disk *now*, so another instance
    // (or the user's editor) that saved in the meantime is not overwritten with our
    // older snapshot. Only files we changed are written.
    // Each file is read only if changes to it are queued, so a broken ignore.json
    // cannot hold up a Forget, nor a broken history.json an Ignore.
    const bool historyQueued = std::any_of(m_pending.cbegin(), m_pending.cend(),
                                           [](const Change &c) { return c.kind != Change::Ignore; });
    const bool ignoreQueued = std::any_of(m_pending.cbegin(), m_pending.cend(),
                                          [](const Change &c) { return c.kind == Change::Ignore; });
    QHash<QString, int> history;
    QSet<QString> ignored;
    QString err;
    if ((historyQueued && !readHistory(m_paths.historyFile, history, err)) ||
        (ignoreQueued && !readIgnored(m_paths.ignoreFile, ignored, err))) {
        if (error)
            *error = err + QStringLiteral(" (not saved; fix or delete the file)");
        return false;
    }

    bool historyChanged = false;
    bool ignoreChanged = false;
    for (const Change &c : std::as_const(m_pending)) {
        switch (c.kind) {
        case Change::Use: ++history[c.word]; historyChanged = true; break;
        case Change::Forget: historyChanged |= history.remove(c.word) > 0; break;
        case Change::Ignore: ignored.insert(c.word); ignoreChanged = true; break;
        }
    }

    // Each file is committed on its own; drop from the queue exactly the changes
    // that reached disk, so a retry never replays an already-written use.
    if (historyChanged) {
        QJsonObject obj;
        for (auto it = history.cbegin(); it != history.cend(); ++it)
            obj.insert(it.key(), it.value());
        if (!writeJson(m_paths.historyFile, obj, err)) {
            if (error)
                *error = err;
            return false;  // nothing written yet: keep the whole queue
        }
    }
    // History is now as replayed (written, or already so: forgetting an absent word).
    // Drop those changes, so a retry cannot replay them over someone's newer use.
    m_pending.removeIf([](const Change &c) { return c.kind != Change::Ignore; });
    if (historyQueued)
        m_history = history;
    if (ignoreChanged) {
        QStringList sorted(ignored.cbegin(), ignored.cend());
        sorted.sort();
        QJsonArray array;
        for (const QString &w : std::as_const(sorted))
            array.append(w);
        if (!writeJson(m_paths.ignoreFile, array, err)) {
            if (error)
                *error = err;
            return false;  // history (if any) is committed and dropped; ignores stay queued
        }
        m_ignored = ignored;
    }
    m_pending.clear();
    return true;
}

namespace testing {
void failWritesTo(const QString &path)
{
    failingWritePath() = path;
}
} // namespace testing

QString Data::expansionFor(const QString &word) const
{
    return m_custom.value(word, word);
}

} // namespace ts
