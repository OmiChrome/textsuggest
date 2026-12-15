#include "core/mathexpr.h"

#include <cmath>
#include <limits>
#include <QList>

namespace ts::math {
namespace {

constexpr int kMaxDepth = 200;
constexpr double kPi = 3.14159265358979323846;
constexpr double kTau = 2 * kPi;
constexpr double kE = 2.71828182845904523536;

class Parser {
public:
    explicit Parser(const QString &text) : m_s(text) {}

    Result run()
    {
        Result r;
        skipSpace();
        if (atEnd()) {
            r.error = QStringLiteral("empty expression");
            return r;
        }
        double v = 0;
        if (!expr(v, 0)) {
            r.error = m_error;
            return r;
        }
        skipSpace();
        if (!atEnd()) {
            r.error = QStringLiteral("unexpected '%1'").arg(m_s.at(m_pos));
            return r;
        }
        if (!std::isfinite(v)) {
            r.error = QStringLiteral("result is not a finite number");
            return r;
        }
        r.ok = true;
        r.value = v;
        return r;
    }

private:
    bool atEnd() const { return m_pos >= m_s.size(); }

    void skipSpace()
    {
        while (!atEnd() && m_s.at(m_pos).isSpace())
            ++m_pos;
    }

    bool accept(QChar c)
    {
        skipSpace();
        if (!atEnd() && m_s.at(m_pos) == c) {
            ++m_pos;
            return true;
        }
        return false;
    }

    bool acceptPair(const char *pair)
    {
        skipSpace();
        if (m_pos + 1 < m_s.size() && m_s.at(m_pos) == QLatin1Char(pair[0]) &&
            m_s.at(m_pos + 1) == QLatin1Char(pair[1])) {
            m_pos += 2;
            return true;
        }
        return false;
    }

    bool fail(const QString &message)
    {
        m_error = message;
        return false;
    }

    bool expr(double &out, int depth)
    {
        if (depth > kMaxDepth)
            return fail(QStringLiteral("expression is nested too deeply"));
        if (!term(out, depth))
            return false;
        for (;;) {
            if (accept('+')) {
                double r = 0;
                if (!term(r, depth + 1))
                    return false;
                out += r;
            } else if (accept('-')) {
                double r = 0;
                if (!term(r, depth + 1))
                    return false;
                out -= r;
            } else {
                return true;
            }
        }
    }

    bool term(double &out, int depth)
    {
        if (!unary(out, depth))
            return false;
        for (;;) {
            if (accept('*')) {
                double r = 0;
                if (!unary(r, depth + 1))
                    return false;
                out *= r;
            } else if (accept('/') || accept('%')) {
                const bool modulo = m_s.at(m_pos - 1) == '%';
                double r = 0;
                if (!unary(r, depth + 1))
                    return false;
                if (r == 0)
                    return fail(QStringLiteral("division by zero"));
                out = modulo ? std::fmod(out, r) : out / r;
            } else {
                return true;
            }
        }
    }

    bool unary(double &out, int depth)
    {
        if (depth > kMaxDepth)
            return fail(QStringLiteral("expression is nested too deeply"));
        if (accept('-')) {
            if (!unary(out, depth + 1))
                return false;
            out = -out;
            return true;
        }
        if (accept('+'))
            return unary(out, depth + 1);
        return power(out, depth);
    }

    // Right-associative, and binds tighter than unary minus: -2^2 == -4.
    bool power(double &out, int depth)
    {
        if (!primary(out, depth))
            return false;
        if (accept('^') || acceptPair("**")) {
            double e = 0;
            if (!unary(e, depth + 1))
                return false;
            const double base = out;
            out = std::pow(base, e);
            if (std::isnan(out))  // e.g. (-1)^0.5: no real result
                return fail(QStringLiteral("(%1)^%2 has no real value").arg(QString::number(base), QString::number(e)));
        }
        return true;
    }

    bool primary(double &out, int depth)
    {
        skipSpace();
        if (atEnd())
            return fail(QStringLiteral("unexpected end of expression"));
        const QChar c = m_s.at(m_pos);
        if (c == '(') {
            ++m_pos;
            if (!expr(out, depth + 1))
                return false;
            if (!accept(')'))
                return fail(QStringLiteral("missing ')'"));
            return true;
        }
        if (c.isDigit() || c == '.')
            return number(out);
        if (c.isLetter() || c == '_')
            return identifier(out, depth);
        return fail(QStringLiteral("unexpected '%1'").arg(c));
    }

    bool number(double &out)
    {
        const int start = m_pos;
        while (!atEnd() && (m_s.at(m_pos).isDigit() || m_s.at(m_pos) == '.'))
            ++m_pos;
        // An exponent needs digits after it, so "2e" still means 2 * e.
        if (!atEnd() && (m_s.at(m_pos) == 'e' || m_s.at(m_pos) == 'E')) {
            int p = m_pos + 1;
            if (p < m_s.size() && (m_s.at(p) == '+' || m_s.at(p) == '-'))
                ++p;
            if (p < m_s.size() && m_s.at(p).isDigit()) {
                m_pos = p;
                while (!atEnd() && m_s.at(m_pos).isDigit())
                    ++m_pos;
            }
        }
        bool ok = false;
        out = m_s.mid(start, m_pos - start).toDouble(&ok);
        return ok || fail(QStringLiteral("invalid number"));
    }

    bool identifier(double &out, int depth)
    {
        const int start = m_pos;
        while (!atEnd() && (m_s.at(m_pos).isLetterOrNumber() || m_s.at(m_pos) == '_'))
            ++m_pos;
        const QString name = m_s.mid(start, m_pos - start).toLower();

        skipSpace();
        if (!accept('('))
            return constant(name, out) || fail(QStringLiteral("unknown name '%1'").arg(name));

        QList<double> args;
        if (!accept(')')) {
            for (;;) {
                double v = 0;
                if (!expr(v, depth + 1))
                    return false;
                args.append(v);
                if (accept(')'))
                    break;
                if (!accept(','))
                    return fail(QStringLiteral("missing ')' after arguments to %1").arg(name));
            }
        }
        return call(name, args, out);
    }

    bool constant(const QString &name, double &out)
    {
        if (name == QLatin1String("pi")) out = kPi;
        else if (name == QLatin1String("e")) out = kE;
        else if (name == QLatin1String("tau")) out = kTau;
        else return false;
        return true;
    }

    bool call(const QString &name, const QList<double> &a, double &out)
    {
        const bool variadic = (name == QLatin1String("min") || name == QLatin1String("max"));
        if (variadic) {
            if (a.isEmpty())
                return fail(QStringLiteral("%1() needs at least one argument").arg(name));
            for (double v : a)
                if (std::isnan(v))  // std::min/max would silently drop a NaN depending on order
                    return fail(QStringLiteral("%1() got an undefined argument").arg(name));
            out = a.first();
            for (double v : a)
                out = name == QLatin1String("min") ? std::min(out, v) : std::max(out, v);
            return true;
        }

        if (a.size() != 1)
            return fail(QStringLiteral("%1() takes exactly one argument").arg(name));
        const double x = a.first();

        if (name == QLatin1String("sqrt")) out = std::sqrt(x);
        else if (name == QLatin1String("abs")) out = std::fabs(x);
        else if (name == QLatin1String("sin")) out = std::sin(x);
        else if (name == QLatin1String("cos")) out = std::cos(x);
        else if (name == QLatin1String("tan")) out = std::tan(x);
        else if (name == QLatin1String("asin")) out = std::asin(x);
        else if (name == QLatin1String("acos")) out = std::acos(x);
        else if (name == QLatin1String("atan")) out = std::atan(x);
        else if (name == QLatin1String("log")) out = std::log(x);
        else if (name == QLatin1String("log10")) out = std::log10(x);
        else if (name == QLatin1String("log2")) out = std::log2(x);
        else if (name == QLatin1String("exp")) out = std::exp(x);
        else if (name == QLatin1String("floor")) out = std::floor(x);
        else if (name == QLatin1String("ceil")) out = std::ceil(x);
        else if (name == QLatin1String("round")) out = std::round(x);
        else return fail(QStringLiteral("unknown function '%1'").arg(name));

        if (std::isnan(out))
            return fail(QStringLiteral("%1() is undefined for %2").arg(name, QString::number(x)));
        return true;
    }

    const QString &m_s;
    int m_pos = 0;
    QString m_error;
};

} // namespace

Result evaluate(const QString &expression)
{
    return Parser(expression).run();
}

QString format(double value)
{
    if (value == 0)
        return QStringLiteral("0");
    if (std::floor(value) == value && std::fabs(value) < 1e15)
        return QString::number(value, 'f', 0);
    return QString::number(value, 'g', 12);
}

} // namespace ts::math
