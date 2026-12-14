#pragma once

#include <QList>
#include <QString>
#include <QStringList>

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

    static Backend detect();
};

struct Invocation {
    QString program;  // empty means "not supported by this backend"
    QStringList args;
};

// Pure builders, so the exact commands can be tested without a display.
QList<Invocation> typeInvocations(const Backend &backend, const QString &text);
Invocation selectPreviousWordInvocation(const Backend &backend);
Invocation readSelectionInvocation(const Backend &backend);

bool run(const Invocation &invocation, int timeoutMs = 3000);
QString readPrimarySelection(const Backend &backend);

// First non-empty line, trimmed and capped in length. Empty if nothing usable.
QString sanitizeSelection(const QString &raw);

QStringList keyboardLayouts();
QStringList languagesForLayouts(const QStringList &layouts);

void notify(const QString &title, const QString &body);

} // namespace ts::desktop
