#include "core/suggester.h"

#include "core/fuzzy.h"

#include <algorithm>

#include <QSet>

namespace ts {

QList<Suggestion> suggest(const Data &data, Lexicon &lexicon, const SuggestRequest &request)
{
    const QString query = request.query.trimmed();
    QList<Suggestion> out;
    QSet<QString> seen;

    auto consider = [&](const QString &word, bool custom) {
        if (word.isEmpty() || seen.contains(word) || data.isIgnored(word))
            return;

        int base = 0;
        if (!query.isEmpty()) {
            const std::optional<int> score = fuzzyScore(query, word);
            if (!score)
                return;
            base = *score;
        }

        seen.insert(word);
        Suggestion s;
        s.word = word;
        s.custom = custom;
        s.uses = request.useHistory ? data.historyCount(word) : 0;
        s.score = base + (custom ? 25 : 0) + std::min(s.uses, 100) * 3;
        if (custom)
            s.expansion = data.customWords().value(word);
        out.append(s);
    };

    for (auto it = data.customWords().cbegin(); it != data.customWords().cend(); ++it)
        consider(it.key(), true);

    if (!request.customOnly) {
        for (const QString &language : request.languages) {
            for (const QString &word : lexicon.words(language))
                consider(word, false);
        }
    }

    // With nothing typed there is no match quality to rank by: the words used
    // most come first, then custom words, then the alphabet.
    const bool byUse = query.isEmpty();
    std::stable_sort(out.begin(), out.end(), [byUse](const Suggestion &a, const Suggestion &b) {
        if (byUse && a.uses != b.uses)
            return a.uses > b.uses;
        if (a.score != b.score)
            return a.score > b.score;
        if (a.custom != b.custom)
            return a.custom;
        return a.word < b.word;
    });

    if (out.size() > request.limit)
        out.resize(request.limit);
    return out;
}

} // namespace ts
