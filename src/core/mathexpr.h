#pragma once

#include <QString>

namespace ts::math {

struct Result {
    bool ok = false;
    double value = 0;
    QString error;
};

// Evaluates an arithmetic expression such as "2 + 3 * sqrt(16)".
// Supports + - * / % ^ (or **), parentheses, unary minus, the functions
// sqrt abs sin cos tan asin acos atan log log10 log2 exp floor ceil round
// min max, and the constants pi, e, tau. Never executes code.
Result evaluate(const QString &expression);

// Integers print without a decimal point; other values use 12 significant digits.
QString format(double value);

} // namespace ts::math
