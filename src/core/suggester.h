#pragma once

#include "core/data.h"
#include "core/lexicon.h"

#include <QList>
#include <QStringList>

namespace ts {

struct Suggestion {
    QString word;
    QString expansion;  // custom words only
    bool custom = false;
    int score = 0;
    int uses = 0;  // history count, 0 when history is off
};

struct SuggestRequest {
    QString query;
    QStringList languages;
    bool customOnly = false;
    bool useHistory = true;
    int limit = 50;
};

// Ranked matches for a query. An empty query lists the most used words first.
// Custom words outrank dictionary words with the same score, and ignored words never appear.
QList<Suggestion> suggest(const Data &data, Lexicon &lexicon, const SuggestRequest &request);

} // namespace ts
