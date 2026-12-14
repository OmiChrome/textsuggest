#include "core/data.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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

bool writeJson(const QString &path, const QJsonValue &value, QString &error)
{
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
    dataDirs << QStringLiteral(TEXTSUGGEST_DATA_DIR);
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

void Data::load()
{
    m_custom.clear();
    m_history.clear();
    m_ignored.clear();
    m_lastError.clear();

    QJsonDocument doc;
    QString error;

    if (!readJson(m_paths.customWordsFile, doc, error)) {
        quarantine(m_paths.customWordsFile);
        m_lastError = error;
    } else if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            if (!it.key().isEmpty() && it.value().isString())
                m_custom.insert(it.key(), it.value().toString());
        }
    }

    doc = {};
    if (!readJson(m_paths.historyFile, doc, error)) {
        quarantine(m_paths.historyFile);
        m_lastError = error;
    } else if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            if (it.value().isDouble() && it.value().toInt() > 0)
                m_history.insert(it.key(), it.value().toInt());
        }
    }

    doc = {};
    if (!readJson(m_paths.ignoreFile, doc, error)) {
        quarantine(m_paths.ignoreFile);
        m_lastError = error;
    } else if (doc.isArray()) {
        for (const QJsonValue &v : doc.array()) {
            if (v.isString())
                m_ignored.insert(v.toString());
        }
    }
}

bool Data::save(QString *error)
{
    QDir().mkpath(m_paths.configDir);

    QJsonObject custom;
    for (auto it = m_custom.cbegin(); it != m_custom.cend(); ++it)
        custom.insert(it.key(), it.value());

    QJsonObject history;
    for (auto it = m_history.cbegin(); it != m_history.cend(); ++it)
        history.insert(it.key(), it.value());

    QStringList ignored = QStringList(m_ignored.cbegin(), m_ignored.cend());
    ignored.sort();
    QJsonArray ignoredArray;
    for (const QString &w : std::as_const(ignored))
        ignoredArray.append(w);

    QString err;
    const bool ok = writeJson(m_paths.customWordsFile, custom, err) &&
                    writeJson(m_paths.historyFile, history, err) &&
                    writeJson(m_paths.ignoreFile, ignoredArray, err);
    if (!ok && error)
        *error = err;
    return ok;
}

QString Data::expansionFor(const QString &word) const
{
    return m_custom.value(word, word);
}

} // namespace ts
