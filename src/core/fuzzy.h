#pragma once

#include <QString>

#include <optional>

namespace ts {

// Case-insensitive subsequence match. Returns a score (higher is better) when
// every character of `pattern` occurs in `candidate` in order, otherwise nullopt.
// Greedy left-to-right alignment: linear time, no recursion.
std::optional<int> fuzzyScore(const QString &pattern, const QString &candidate);

} // namespace ts
