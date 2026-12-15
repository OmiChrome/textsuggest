#include "core/fuzzy.h"

#include <algorithm>

namespace ts {
namespace {

bool startsWord(const QString &s, int i)
{
    return i == 0 || !s.at(i - 1).isLetterOrNumber();
}

} // namespace

std::optional<int> fuzzyScore(const QString &pattern, const QString &candidate)
{
    if (pattern.isEmpty())
        return 0;

    const QString p = pattern.toCaseFolded();
    const QString c = candidate.toCaseFolded();

    int score = 0;
    int from = 0;
    int prev = -2;
    int first = -1;

    for (int i = 0; i < p.size(); ++i) {
        const int hit = c.indexOf(p.at(i), from);
        if (hit < 0)
            return std::nullopt;

        if (first < 0)
            first = hit;

        score += 10;
        if (hit == prev + 1)
            score += 15;                       // consecutive run
        if (startsWord(c, hit))
            score += 8;                        // start of a word
        if (prev >= 0 && hit > prev + 1)
            score -= std::min(hit - prev - 1, 5); // gap between matches

        prev = hit;
        from = hit + 1;
    }

    score -= std::min(first, 10);              // matches that start late rank lower
    if (c.startsWith(p))
        score += 30;
    if (c == p)
        score += 20;
    score -= std::min<int>(c.size() - p.size(), 20) / 2;
    return score;
}

} // namespace ts
