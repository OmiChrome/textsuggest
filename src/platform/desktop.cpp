#include "platform/desktop.h"

#include "core/process.h"

#include <QFile>
#include <QMap>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QStringConverter>
#include <QDir>
#include <QThread>

#include <optional>

namespace ts::desktop {
namespace {

constexpr int kMaxSelectionChars = 200;

constexpr int kYdotoolKeyDelayMs = 12;
constexpr int kYdotoolKeyHoldMs = 8;

// Evdev key codes, used by ydotool which speaks raw key events.
constexpr int kKeyLeftCtrl = 29;
constexpr int kKeyLeftShift = 42;
constexpr int kKeyLeft = 105;
constexpr int kKeyReturn = 28;
constexpr int kKeyV = 47;

bool hasProgram(const char *name)
{
    return !QStandardPaths::findExecutable(QLatin1String(name)).isEmpty();
}

} // namespace

// wtype parses its arguments, connects, and checks for zwp_virtual_keyboard_manager_v1
// before running anything, so "sleep 1 ms" types nothing but fails on compositors
// without the protocol. KWin (KDE Plasma) is one of them.
static bool wtypeWorks()
{
    static int cached = -1;
    if (cached < 0)
        cached = runProcess(QStringLiteral("wtype"), {QStringLiteral("-s"), QStringLiteral("1")}, 1500).ok() ? 1 : 0;
    return cached == 1;
}

QString typerName(Typer t)
{
    switch (t) {
    case Typer::Wtype: return QStringLiteral("wtype");
    case Typer::Ydotool: return QStringLiteral("ydotool");
    case Typer::Xdotool: return QStringLiteral("xdotool");
    case Typer::None: break;
    }
    return QStringLiteral("none");
}

bool parseTyper(const QString &name, Typer *out)
{
    const QString n = name.trimmed().toLower();
    if (n.isEmpty() || n == QLatin1String("auto")) *out = Typer::None;
    else if (n == QLatin1String("wtype")) *out = Typer::Wtype;
    else if (n == QLatin1String("ydotool")) *out = Typer::Ydotool;
    else if (n == QLatin1String("xdotool")) *out = Typer::Xdotool;
    else return false;
    return true;
}

Backend Backend::detect(const QString &preferredTyper)
{
    Backend b;
    Typer forced = Typer::None;
    parseTyper(preferredTyper.isEmpty() ? qEnvironmentVariable("TEXTSUGGEST_TYPER") : preferredTyper, &forced);

    if (!qEnvironmentVariable("WAYLAND_DISPLAY").isEmpty()) {
        b.session = Session::Wayland;
        b.canReadSelection = hasProgram("wl-paste");
        b.canPaste = hasProgram("wl-copy") && b.canReadSelection;
        if (forced != Typer::None) {
            if (hasProgram(forced == Typer::Wtype ? "wtype" : forced == Typer::Ydotool ? "ydotool" : "xdotool"))
                b.typer = forced;
        } else if (hasProgram("wtype") && wtypeWorks()) {
            b.typer = Typer::Wtype;
        } else if (hasProgram("ydotool")) {
            b.typer = Typer::Ydotool;
        }
    } else if (!qEnvironmentVariable("DISPLAY").isEmpty()) {
        b.session = Session::X11;
        b.canReadSelection = hasProgram("xclip");
        if (forced == Typer::Wtype) {
            b.note = QStringLiteral("wtype only works on Wayland; this is an X11 session.");
        } else if (forced == Typer::Ydotool) {
            if (hasProgram("ydotool"))
                b.typer = Typer::Ydotool;  // uinput works under X11 too
        } else if (hasProgram("xdotool")) {
            b.typer = Typer::Xdotool;
        }
    }
    if (b.typer == Typer::None && forced != Typer::None && b.note.isEmpty())
        b.note = QStringLiteral("The requested typing tool (%1) is not installed.").arg(typerName(forced));
    return b;
}

bool needsPaste(const Backend &backend, const QString &text)
{
    // ydotool maps bytes onto a US key table: anything outside printable ASCII
    // (é, ü, emoji, CJK...) cannot be typed with it, so it goes through the clipboard.
    if (backend.typer != Typer::Ydotool)
        return false;
    for (const QChar c : text) {
        const ushort u = c.unicode();
        if ((u < 0x20 && u != '\n' && u != '\t' && u != '\r') || u > 0x7E)
            return true;
    }
    return false;
}

int stepTimeoutMs(const Invocation &step)
{
    // A fixed limit would cut long text off half-way: allow the time the tool
    // needs per character on top of a base for start-up.
    qsizetype chars = QString::fromUtf8(step.input).size();
    for (const QString &a : step.args)
        chars += a.size();
    return 5000 + int(qMin<qsizetype>(chars, 100000)) * (kYdotoolKeyDelayMs + kYdotoolKeyHoldMs + 10);
}

QList<Invocation> typeInvocations(const Backend &backend, const QString &text)
{
    QList<Invocation> steps;
    if (backend.typer == Typer::None || text.isEmpty())
        return steps;

    if (needsPaste(backend, text)) {
        if (!backend.canPaste)
            return steps;  // refuse rather than type a mangled prefix
        steps.append({QStringLiteral("wl-copy"), {QStringLiteral("--type"), QStringLiteral("text/plain;charset=utf-8")},
                      text.toUtf8()});
        steps.append({QStringLiteral("ydotool"),
                      {QStringLiteral("key"), QStringLiteral("%1:1").arg(kKeyLeftCtrl), QStringLiteral("%1:1").arg(kKeyV),
                       QStringLiteral("%1:0").arg(kKeyV), QStringLiteral("%1:0").arg(kKeyLeftCtrl)}});
        return steps;
    }

    // Newlines become Return key presses; everything else is typed as text, read
    // from stdin (so text beginning with "-" is typed too, and stays out of argv).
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
            steps.append({QStringLiteral("wtype"), {QStringLiteral("-")}, lines.at(i).toUtf8()});
            break;
        case Typer::Ydotool:
            // --escape=0: type "\n" or "\x41" literally instead of interpreting them.
            // Explicit timing, so typeText's timeout below matches what ydotool does.
            steps.append({QStringLiteral("ydotool"),
                          {QStringLiteral("type"), QStringLiteral("--key-delay=%1").arg(kYdotoolKeyDelayMs),
                           QStringLiteral("--key-hold=%1").arg(kYdotoolKeyHoldMs), QStringLiteral("--escape=0"),
                           QStringLiteral("--file"), QStringLiteral("-")},
                          lines.at(i).toUtf8()});
            break;
        case Typer::Xdotool:
            steps.append({QStringLiteral("xdotool"),
                          {QStringLiteral("type"), QStringLiteral("--clearmodifiers"), QStringLiteral("--file"),
                           QStringLiteral("-")},
                          lines.at(i).toUtf8()});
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

namespace {

// What was on the clipboard before we pasted, to put it back afterwards.
// wl-copy can offer only one format, so one is kept: plain text when there is any
// (what every app can paste), otherwise the first format offered (an image, say).
struct SavedClipboard {
    bool readable = false;  // false: unknown state, so we must not replace it
    bool empty = false;
    bool sensitive = false;  // holds a password manager's secret
    QString type;
    QByteArray data;
};

// wl-paste's own words for an empty clipboard: 2.2 and later, then 2.1.
bool saysEmpty(const ProcessResult &r)
{
    return r.error.contains(QLatin1String("Nothing is copied")) || r.error.contains(QLatin1String("No selection"));
}

// The formats offered now, or nullopt if that cannot be told (an empty list is empty).
std::optional<QStringList> offeredTypes()
{
    const ProcessResult types = runProcess(QStringLiteral("wl-paste"), {QStringLiteral("--list-types")}, 1000);
    if (!types.started || types.timedOut)
        return std::nullopt;
    if (types.exitCode != 0)
        return saysEmpty(types) ? std::optional<QStringList>(QStringList()) : std::nullopt;
    return types.output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

SavedClipboard saveClipboard()
{
    SavedClipboard saved;
    const std::optional<QStringList> offered = offeredTypes();
    if (!offered)
        return saved;  // unknown state: saved stays unreadable and nothing is replaced
    if (offered->isEmpty()) {
        saved.readable = true;
        saved.empty = true;
        return saved;
    }
    // A password manager marked this as secret. Restoring it would drop that mark,
    // and clipboard history (Klipper) would then keep the password: don't touch it.
    const QLatin1String secretHint("x-kde-passwordManagerHint");
    if (offered->contains(secretHint)) {
        saved.sensitive = true;
        return saved;
    }
    for (const char *t : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "STRING", "TEXT"}) {
        if (offered->contains(QLatin1String(t))) {
            saved.type = QLatin1String(t);
            break;
        }
    }
    if (saved.type.isEmpty())
        saved.type = offered->first();
    const ProcessResult data = runProcess(QStringLiteral("wl-paste"),
                                          {QStringLiteral("--no-newline"), QStringLiteral("--type"), saved.type}, 2000);
    if (!data.ok())
        return saved;
    // Each wl-paste call sees the clipboard as it is then. If anything was copied
    // between the listing and the read, the bytes may belong to another offer, maybe
    // a secret: list again and keep them only if nothing changed.
    const std::optional<QStringList> after = offeredTypes();
    if (!after || *after != *offered) {
        if (after && after->contains(secretHint))
            saved.sensitive = true;
        return saved;
    }
    saved.readable = true;
    saved.data = data.rawOutput;
    return saved;
}

enum class Restore { Done, KeptNewer, Unverified, Failed };

// Puts the saved clipboard back, unless something newer than our paste was copied.
Restore restoreClipboard(const SavedClipboard &saved, const QString &pasted)
{
    const ProcessResult now = runProcess(QStringLiteral("wl-paste"), {QStringLiteral("--no-newline"), QStringLiteral("--type"),
                                                                      QStringLiteral("text/plain")}, 1000);
    if (!now.started || now.timedOut)
        return Restore::Unverified;  // cannot tell whose it is: leave it, but say so
    if (now.exitCode != 0) {
        // Empty, or no text (an image, say): someone copied after us. Anything else: unknown.
        if (saysEmpty(now) || now.error.contains(QLatin1String("No suitable type")))
            return Restore::KeptNewer;
        return Restore::Unverified;
    }
    if (now.output != pasted)
        return Restore::KeptNewer;
    const bool ok = saved.empty
        ? runProcess(QStringLiteral("wl-copy"), {QStringLiteral("--clear")}, 1000).ok()
        : runProcess(QStringLiteral("wl-copy"), {QStringLiteral("--type"), saved.type}, 2000, {}, &saved.data).ok();
    return ok ? Restore::Done : Restore::Failed;
}

} // namespace

bool typeText(const Backend &backend, const QString &text, QString *error)
{
    auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (backend.typer == Typer::None)
        return fail(!backend.note.isEmpty()
                        ? backend.note
                        : QStringLiteral("No typing tool found. On KDE Plasma install ydotool and start ydotoold; "
                                         "on other Wayland desktops wtype; on X11 xdotool."));

    const QList<Invocation> steps = typeInvocations(backend, text);
    if (steps.isEmpty())
        return fail(QStringLiteral("This text has non-ASCII characters and needs wl-clipboard to be pasted."));

    const bool paste = needsPaste(backend, text);
    SavedClipboard saved;
    if (paste) {
        saved = saveClipboard();
        if (saved.sensitive)
            return fail(QStringLiteral("Your clipboard holds a password, so the text was not pasted "
                                       "(it has non-ASCII characters, which ydotool cannot type)."));
        if (!saved.readable)
            return fail(QStringLiteral("Could not read your clipboard, so the text was not pasted "
                                       "(it has non-ASCII characters, which ydotool cannot type)."));
    }

    QString why;
    for (const Invocation &step : steps) {
        const ProcessResult r = runProcess(step.program, step.args, stepTimeoutMs(step), {},
                                           step.input.isNull() ? nullptr : &step.input);
        if (!r.ok()) {
            why = QStringLiteral("%1 failed").arg(step.program);
            if (!r.error.isEmpty())
                why += QStringLiteral(": ") + r.error;
            if (step.program == QLatin1String("ydotool"))
                why += QStringLiteral(" (is ydotoold running? systemctl --user enable --now ydotool)");
            break;
        }
    }

    if (paste) {
        // Give the app time to read the clipboard before putting the old content back.
        if (why.isEmpty())
            QThread::msleep(400);
        const Restore restored = restoreClipboard(saved, text);
        if (restored == Restore::Failed || restored == Restore::Unverified) {
            const QString lost = restored == Restore::Failed
                ? QStringLiteral("Your previous clipboard content could not be restored.")
                : QStringLiteral("Could not check your clipboard afterwards, so your previous content was not "
                                 "restored (it may still hold the pasted text).");
            return fail(why.isEmpty() ? QStringLiteral("The text was pasted. ") + lost : why + QStringLiteral(". ") + lost);
        }
    }
    return why.isEmpty() ? true : fail(why);
}

bool run(const Invocation &invocation, int timeoutMs)
{
    if (invocation.program.isEmpty())
        return false;
    return runProcess(invocation.program, invocation.args, timeoutMs, {},
                      invocation.input.isNull() ? nullptr : &invocation.input).ok();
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
