#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

class QMimeData;

namespace ts::desktop {

enum class Session { Wayland, X11, Unknown };
enum class Typer { None, Wtype, Ydotool, Xdotool };

// Which helper programs this session can use. Wayland has no
// general-purpose "read selection" or "type text" API, so these are
// external tools: wl-clipboard + wtype (or ydotool), or xclip + xdotool on X11.
struct Backend {
    Session session = Session::Unknown;
    Typer typer = Typer::None;
    bool canReadSelection = false;
    bool canPaste = false;  // wl-copy + wl-paste, used for non-ASCII text with ydotool
    QString note;           // why no typer was chosen, when a forced one cannot be used

    // Picks the first tool that works here. `preferredTyper` (or $TEXTSUGGEST_TYPER) may
    // force "wtype", "ydotool" or "xdotool"; empty or "auto" detects. On Wayland, wtype is
    // only chosen when the compositor supports its protocol (KWin does not).
    static Backend detect(const QString &preferredTyper = {});
};

struct Invocation {
    QString program;  // empty means "not supported by this backend"
    QStringList args;
    // The text, given on stdin and never as an argument: arguments are visible to
    // anyone on the machine in /proc/<pid>/cmdline, and expansions can be private.
    QByteArray input = {};
};

// Pure builders, so the exact commands can be tested without a display.
QString typerName(Typer t);
QList<Invocation> typeInvocations(const Backend &backend, const QString &text);
// How long one typing step may run before it is treated as hung.
int stepTimeoutMs(const Invocation &step);
Invocation selectPreviousWordInvocation(const Backend &backend);
Invocation readSelectionInvocation(const Backend &backend);

// "auto"/"" -> None (detect); false for an unknown name.
bool parseTyper(const QString &name, Typer *out);
// True when the text must be pasted instead of typed with this backend.
bool needsPaste(const Backend &backend, const QString &text);
// What was on the clipboard before we pasted, to put it back afterwards.
// wl-copy can offer only one format, so one is kept: plain text when there is any
// (what every app can paste), otherwise the first format offered (an image, say).
struct SavedClipboard {
    bool readable = false;   // false: unknown state, so we must not replace it
    bool empty = false;
    bool sensitive = false;  // holds a password manager's secret
    QString type;
    QByteArray data;
};

// Takes the snapshot from one clipboard offer, as QClipboard hands it over: its list
// of formats and the bytes read come from that same offer, so the secret check and
// the saved bytes cannot belong to two different copies. Null means unknown.
SavedClipboard snapshotClipboard(const QMimeData *mime);

// Types the text into the focused window, pasting via the clipboard when needed, and
// then puts `saved` back. Pasting is refused unless `saved` is readable and not
// sensitive. Never types a partial fallback.
bool typeText(const Backend &backend, const QString &text, const SavedClipboard &saved, QString *error);

bool run(const Invocation &invocation, int timeoutMs = 3000);
QString readPrimarySelection(const Backend &backend);

// First non-empty line, trimmed and capped in length. Empty if nothing usable.
QString sanitizeSelection(const QString &raw);

QStringList keyboardLayouts();
QStringList languagesForLayouts(const QStringList &layouts);

void notify(const QString &title, const QString &body);

} // namespace ts::desktop
