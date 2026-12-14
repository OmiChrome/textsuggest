#include "platform/desktop.h"

#include "core/process.h"

#include <QFile>
#include <QMap>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QStringConverter>
#include <QDir>

namespace ts::desktop {
namespace {

constexpr int kMaxSelectionChars = 200;

// Evdev key codes, used by ydotool which speaks raw key events.
constexpr int kKeyLeftCtrl = 29;
constexpr int kKeyLeftShift = 42;
constexpr int kKeyLeft = 105;
constexpr int kKeyReturn = 28;

bool hasProgram(const char *name)
{
    return !QStandardPaths::findExecutable(QLatin1String(name)).isEmpty();
}

} // namespace

Backend Backend::detect()
{
    Backend b;
    if (!qEnvironmentVariable("WAYLAND_DISPLAY").isEmpty()) {
        b.session = Session::Wayland;
        if (hasProgram("wtype"))
            b.typer = Typer::Wtype;
        else if (hasProgram("ydotool"))
            b.typer = Typer::Ydotool;
        b.canReadSelection = hasProgram("wl-paste");
    } else if (!qEnvironmentVariable("DISPLAY").isEmpty()) {
        b.session = Session::X11;
        if (hasProgram("xdotool"))
            b.typer = Typer::Xdotool;
        b.canReadSelection = hasProgram("xclip");
    }
    return b;
}

QList<Invocation> typeInvocations(const Backend &backend, const QString &text)
{
    QList<Invocation> steps;
    if (backend.typer == Typer::None || text.isEmpty())
        return steps;

    // Newlines become Return key presses; everything else is typed as text.
    // The "--" stops option parsing, so text beginning with "-" is typed too.
    const QStringList lines = QString(text).replace(QLatin1String("\r\n"), QLatin1String("\n"))
                                  .split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            switch (backend.typer) {
            case Typer::Wtype:
                steps.append({QStringLiteral("wtype"), {QStringLiteral("-k"), QStringLiteral("Return")}});
                break;
            case Typer::Ydotool:
                steps.append({QStringLiteral("ydotool"),
                              {QStringLiteral("key"), QStringLiteral("%1:1").arg(kKeyReturn),
                               QStringLiteral("%1:0").arg(kKeyReturn)}});
                break;
            case Typer::Xdotool:
                steps.append({QStringLiteral("xdotool"),
                              {QStringLiteral("key"), QStringLiteral("--clearmodifiers"), QStringLiteral("Return")}});
                break;
            case Typer::None:
                break;
            }
        }
        if (lines.at(i).isEmpty())
            continue;

        switch (backend.typer) {
        case Typer::Wtype:
            steps.append({QStringLiteral("wtype"), {QStringLiteral("--"), lines.at(i)}});
            break;
        case Typer::Ydotool:
            steps.append({QStringLiteral("ydotool"), {QStringLiteral("type"), QStringLiteral("--"), lines.at(i)}});
            break;
        case Typer::Xdotool:
            steps.append({QStringLiteral("xdotool"),
                          {QStringLiteral("type"), QStringLiteral("--clearmodifiers"), QStringLiteral("--"),
                           lines.at(i)}});
            break;
        case Typer::None:
            break;
        }
    }
    return steps;
}

Invocation selectPreviousWordInvocation(const Backend &backend)
{
    switch (backend.typer) {
    case Typer::Wtype:
        return {QStringLiteral("wtype"),
                {QStringLiteral("-M"), QStringLiteral("ctrl"), QStringLiteral("-M"), QStringLiteral("shift"),
                 QStringLiteral("-k"), QStringLiteral("Left"),
                 QStringLiteral("-m"), QStringLiteral("shift"), QStringLiteral("-m"), QStringLiteral("ctrl")}};
    case Typer::Ydotool:
        return {QStringLiteral("ydotool"),
                {QStringLiteral("key"),
                 QStringLiteral("%1:1").arg(kKeyLeftCtrl), QStringLiteral("%1:1").arg(kKeyLeftShift),
                 QStringLiteral("%1:1").arg(kKeyLeft), QStringLiteral("%1:0").arg(kKeyLeft),
                 QStringLiteral("%1:0").arg(kKeyLeftShift), QStringLiteral("%1:0").arg(kKeyLeftCtrl)}};
    case Typer::Xdotool:
        return {QStringLiteral("xdotool"),
                {QStringLiteral("key"), QStringLiteral("--clearmodifiers"), QStringLiteral("ctrl+shift+Left")}};
    case Typer::None:
        break;
    }
    return {};
}

Invocation readSelectionInvocation(const Backend &backend)
{
    if (!backend.canReadSelection)
        return {};
    if (backend.session == Session::Wayland)
        return {QStringLiteral("wl-paste"),
                {QStringLiteral("--primary"), QStringLiteral("--no-newline"),
                 QStringLiteral("--type"), QStringLiteral("text/plain")}};
    if (backend.session == Session::X11)
        return {QStringLiteral("xclip"), {QStringLiteral("-o"), QStringLiteral("-selection"), QStringLiteral("primary")}};
    return {};
}

bool run(const Invocation &invocation, int timeoutMs)
{
    if (invocation.program.isEmpty())
        return false;
    return runProcess(invocation.program, invocation.args, timeoutMs).ok();
}

QString readPrimarySelection(const Backend &backend)
{
    const Invocation inv = readSelectionInvocation(backend);
    if (inv.program.isEmpty())
        return {};
    const ProcessResult r = runProcess(inv.program, inv.args, 1000);
    return r.ok() ? r.output : QString();
}

QString sanitizeSelection(const QString &raw)
{
    for (const QString &line : QString(raw).split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            return trimmed.left(kMaxSelectionChars);
    }
    return {};
}

QStringList keyboardLayouts()
{
    // KDE stores the configured layouts in kxkbrc under [Layout] LayoutList=us,bd,...
    QFile file(QDir::homePath() + QStringLiteral("/.config/kxkbrc"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    bool inLayout = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inLayout = (line == QLatin1String("[Layout]"));
        } else if (inLayout && line.startsWith(QLatin1String("LayoutList="))) {
            QStringList layouts;
            for (const QString &item : line.mid(11).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                // "us(dvorak)" -> "us"
                layouts << item.section(QLatin1Char('('), 0, 0).trimmed().toLower();
            }
            return layouts;
        }
    }
    return {};
}

QStringList languagesForLayouts(const QStringList &layouts)
{
    static const QMap<QString, QString> kLayoutToLanguage = {
        {QStringLiteral("bd"), QStringLiteral("Bangla")},
        {QStringLiteral("us"), QStringLiteral("English")},
        {QStringLiteral("uk"), QStringLiteral("English")},
        {QStringLiteral("gb"), QStringLiteral("English")},
        {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("cn"), QStringLiteral("Chinese")},
        {QStringLiteral("tw"), QStringLiteral("Chinese")},
        {QStringLiteral("ara"), QStringLiteral("Arabic")},
        {QStringLiteral("ar"), QStringLiteral("Arabic")},
        {QStringLiteral("de"), QStringLiteral("German")},
        {QStringLiteral("jp"), QStringLiteral("Japanese")},
        {QStringLiteral("ru"), QStringLiteral("Russian")},
        {QStringLiteral("es"), QStringLiteral("Spanish")},
        {QStringLiteral("se"), QStringLiteral("Swedish")},
        {QStringLiteral("fi"), QStringLiteral("Finnish")},
        {QStringLiteral("kr"), QStringLiteral("Korean")},
        {QStringLiteral("pk"), QStringLiteral("Urdu")},
        {QStringLiteral("fr"), QStringLiteral("French")},
        {QStringLiteral("gr"), QStringLiteral("Greek")},
        {QStringLiteral("ua"), QStringLiteral("Ukrainian")},
    };

    QStringList languages;
    QSet<QString> seen;
    for (const QString &layout : layouts) {
        const QString language = kLayoutToLanguage.value(layout.toLower());
        if (!language.isEmpty() && !seen.contains(language)) {
            seen.insert(language);
            languages << language;
        }
    }
    return languages;
}

void notify(const QString &title, const QString &body)
{
    if (hasProgram("notify-send")) {
        QProcess::startDetached(QStringLiteral("notify-send"),
                                {QStringLiteral("--app-name=TextSuggest"), title, body});
    }
}

} // namespace ts::desktop
