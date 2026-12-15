#include "core/lexicon.h"

#include <QDir>
#include <QFile>
#include <QSet>

namespace ts {

Lexicon::Lexicon(const QStringList &dictionaryDirs)
{
    for (const QString &dir : dictionaryDirs) {
        const QDir d(dir);
        const QFileInfoList files = d.entryInfoList({QStringLiteral("*.txt")}, QDir::Files | QDir::Readable);
        for (const QFileInfo &fi : files) {
            const QString key = fi.completeBaseName().toLower();
            if (!m_files.contains(key)) {
                m_files.insert(key, fi.absoluteFilePath());
                m_names.insert(key, fi.completeBaseName());
            }
        }
    }
}

QStringList Lexicon::languages() const
{
    QStringList names = m_names.values();
    names.sort();
    return names;
}

QString Lexicon::canonical(const QString &language) const
{
    return m_names.value(language.toLower());
}

const QStringList &Lexicon::words(const QString &language)
{
    static const QStringList kNone;
    const QString key = language.toLower();

    if (auto it = m_words.constFind(key); it != m_words.constEnd())
        return *it;

    const QString path = m_files.value(key);
    if (path.isEmpty())
        return kNone;

    QStringList loaded;
    QSet<QString> seen;
    QFile file(path);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
        for (const QString &raw : lines) {
            const QString word = raw.trimmed();
            if (word.isEmpty() || word.startsWith(QLatin1Char('#')) || seen.contains(word))
                continue;
            seen.insert(word);
            loaded.append(word);
        }
    }
    m_words.insert(key, loaded);
    return m_words[key];
}

} // namespace ts
