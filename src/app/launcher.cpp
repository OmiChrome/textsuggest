#include "app/launcher.h"

#include "core/suggester.h"

#include <QSet>
#include <QClipboard>
#include <QGuiApplication>
#include <QTimer>

#include <cstdio>

namespace ts {
namespace {

// Gives the previous window time to take focus back before typing into it.
constexpr int kFocusReturnDelayMs = 150;
constexpr int kMaxDetailChars = 60;

QString elide(const QString &s, int max)
{
    return s.size() <= max ? s : s.left(max - 1) + QStringLiteral("…");
}

} // namespace

Launcher::Launcher(QObject *parent)
    : QObject(parent), m_data(Paths::standard()), m_lexicon(m_data.paths().dictionaryDirs)
{
    connect(&m_popup, &Popup::queryEdited, this, &Launcher::refresh);
    connect(&m_popup, &Popup::highlightChanged, this, &Launcher::updatePreview);
    connect(&m_popup, &Popup::acceptRequested, this, &Launcher::accept);
    connect(&m_popup, &Popup::forgetRequested, this, [this](const QString &word) {
        m_data.forget(word);
        persist();
        refresh(m_popup.query());
    });
    connect(&m_popup, &Popup::ignoreRequested, this, [this](const QString &word) {
        m_data.ignore(word);
        persist();
        refresh(m_popup.query());
    });
    connect(&m_popup, &Popup::cancelled, this, [this] {
        m_popup.dismiss();
        emit done();
    });
}

void Launcher::show(const Options &options)
{
    m_options = options;
    m_backend = desktop::Backend::detect(options.typer);
    m_data.load();
    m_languages = resolveLanguages(options);

    QString notice = m_startNotice;
    if (!m_data.lastError().isEmpty()) {
        notice = m_data.lastError();
        desktop::notify(QStringLiteral("TextSuggest"), notice);
    }

    QString query = options.word;
    if (query.isEmpty() && options.useSelection) {
        if (options.selectPreviousWord) {
            desktop::run(desktop::selectPreviousWordInvocation(m_backend));
        }
        query = desktop::sanitizeSelection(desktop::readPrimarySelection(m_backend));
    }

    if (options.printOnly) {
        runPrintOnly(query, !options.word.isEmpty());
        emit done();
        return;
    }

    m_popup.setDarkTheme(!options.systemTheme);
    m_popup.setQuery(query);
    refresh(query);
    if (m_backend.typer == desktop::Typer::None)
        notice = QStringLiteral("No typing tool: on KDE Plasma install ydotool and run ydotoold "
                                "(systemctl --user enable --now ydotool).");
    m_popup.setNotice(notice);
    m_popup.present();
}

QStringList Launcher::resolveLanguages(const Options &options)
{
    QStringList wanted = options.languages;
    if (options.autoDetectLanguage)
        wanted += desktop::languagesForLayouts(desktop::keyboardLayouts());
    if (wanted.isEmpty())
        wanted << QStringLiteral("English");

    QStringList resolved;
    QStringList missing;
    for (const QString &name : std::as_const(wanted)) {
        const QString canonical = m_lexicon.canonical(name);
        if (canonical.isEmpty())
            missing << name;
        else if (!resolved.contains(canonical))
            resolved << canonical;
    }

    m_startNotice.clear();
    if (!missing.isEmpty()) {
        m_startNotice = QStringLiteral("No dictionary for %1 — put %2.txt in ~/.config/textsuggest/dictionaries.")
                            .arg(missing.join(QStringLiteral(", ")), missing.first());
    }
    return resolved;
}

ExpandOptions Launcher::expandOptions(bool processing, ExpandMode mode) const
{
    ExpandOptions eo;
    eo.processing = processing;
    eo.mode = mode;
    eo.processorDirs = m_data.paths().processorDirs;
    return eo;
}

void Launcher::refresh(const QString &query)
{
    SuggestRequest req;
    req.query = query;
    req.languages = m_languages;
    req.customOnly = m_options.customOnly;
    req.useHistory = m_options.history;

    QList<Row> rows;
    for (const Suggestion &s : suggest(m_data, m_lexicon, req)) {
        Row row;
        row.word = s.word;
        if (s.custom) {
            row.detail = QStringLiteral("→ ") + elide(s.expansion, kMaxDetailChars);
        } else if (const int uses = m_data.historyCount(s.word)) {
            row.detail = QStringLiteral("·  used %1×").arg(uses);
        }
        rows << row;
    }
    m_popup.setRows(rows);

    if (rows.isEmpty()) {
        m_popup.setNotice(query.trimmed().isEmpty()
                              ? QStringLiteral("Select a word in your app, or type to search.")
                              : QStringLiteral("No matches for “%1”.").arg(query.trimmed()));
    } else if (!m_startNotice.isEmpty()) {
        m_popup.setNotice(m_startNotice);
    } else {
        m_popup.setNotice(QString());
    }
    updatePreview();
}

void Launcher::updatePreview()
{
    const QString highlighted = m_popup.highlightedWord();
    const QString text = highlighted.isEmpty() ? m_popup.query() : highlighted;
    if (text.trimmed().isEmpty() || !m_options.processing) {
        m_popup.setPreview(QString());
        return;
    }

    const Expansion ex = expandText(m_data.expansionFor(text), expandOptions(true, ExpandMode::Preview));
    if (ex.kind == Expansion::Kind::Deferred)
        m_popup.setPreview(QStringLiteral("Runs a command when you press Enter."));
    else if (!ex.ok)
        m_popup.setPreview(ex.error, true);
    else if (ex.text != text)
        m_popup.setPreview(QStringLiteral("→ ") + ex.text +
                           (ex.processorsMayChange ? QStringLiteral("  (before your processors)") : QString()));
    else if (ex.processorsMayChange)
        m_popup.setPreview(QStringLiteral("Your processors run on this when you press Enter."));
    else
        m_popup.setPreview(QString());
}

void Launcher::accept(const QString &word, bool raw)
{
    if (word.trimmed().isEmpty())
        return;

    const bool unmatched = m_popup.highlightedWord().isEmpty();
    // Alt+Enter sends exactly the word: no custom expansion, no processing.
    const Expansion ex = expandText(raw ? word : m_data.expansionFor(word),
                                    expandOptions(m_options.processing && !raw, ExpandMode::Full));
    // A typed query with no suggestion is only worth typing if something processed it
    // ('=' math, '$' command or an external processor); otherwise it is already in the app.
    // Alt+Enter is an explicit "type this as written", so it is never refused here.
    if (unmatched && !raw && ex.ok && ex.kind == Expansion::Kind::Literal) {
        m_popup.setNotice(QStringLiteral("Nothing to type: pick a suggestion first."));
        return;
    }
    if (!ex.ok) {
        m_popup.setNotice(ex.error);
        return;
    }
    if (ex.text.isEmpty()) {
        m_popup.setNotice(QStringLiteral("The expansion is empty, so there is nothing to type."));
        return;
    }

    if (m_options.history) {
        m_data.recordUse(word);
        persist();
    }

    const QString text = ex.text;
    // Read the clipboard now, while the popup has keyboard focus: on Wayland only the
    // focused window is told what is on it, and then as one offer whose formats and
    // bytes belong together. Once the popup closes, that is no longer possible.
    const desktop::SavedClipboard saved =
        desktop::needsPaste(m_backend, text) ? captureClipboard() : desktop::SavedClipboard{};

    m_popup.dismiss();
    m_typing = true;
    QTimer::singleShot(kFocusReturnDelayMs, this, [this, text, saved] {
        typeOut(text, saved);
        m_typing = false;
        emit done();
    });
}

desktop::SavedClipboard Launcher::captureClipboard() const
{
    // Without keyboard focus a Wayland client may hold a stale offer or none, which
    // would look empty: treat that as unknown, so nothing is pasted or overwritten.
    if (QGuiApplication::platformName() == QLatin1String("wayland") && !QGuiApplication::focusWindow())
        return {};
    return desktop::snapshotClipboard(QGuiApplication::clipboard()->mimeData(QClipboard::Clipboard));
}

void Launcher::typeOut(const QString &text, const desktop::SavedClipboard &saved)
{
    QString error;
    if (!desktop::typeText(m_backend, text, saved, &error)) {
        desktop::notify(QStringLiteral("TextSuggest"), error);
        std::fprintf(stderr, "textsuggest: %s\n", qPrintable(error));
        m_exitCode = 1;
    }
}

void Launcher::persist()
{
    QString error;
    if (!m_data.save(&error))
        desktop::notify(QStringLiteral("TextSuggest"), error);
}

void Launcher::runPrintOnly(const QString &query, bool explicitWord)
{
    if (query.trimmed().isEmpty()) {
        std::fputs("textsuggest: no text given (use --word or select text)\n", stderr);
        m_exitCode = 1;
        return;
    }

    SuggestRequest req;
    req.query = query;
    req.languages = m_languages;
    req.customOnly = m_options.customOnly;
    req.useHistory = m_options.history;
    const QList<Suggestion> suggestions = suggest(m_data, m_lexicon, req);
    const QString word = suggestions.isEmpty() ? query : suggestions.first().word;

    // Text taken implicitly from the selection may come from anywhere (a web page, a
    // chat), so it only gets side-effect-free processing. Commands and processors run
    // only for a word the caller passed explicitly.
    const Expansion ex = expandText(m_data.expansionFor(word),
                                    expandOptions(m_options.processing,
                                                  explicitWord ? ExpandMode::Full : ExpandMode::Preview));
    if (ex.kind == Expansion::Kind::Deferred) {
        std::fputs("textsuggest: not running a command from the selected text; pass it with --word\n", stderr);
        m_exitCode = 1;
        return;
    }
    if (!ex.ok) {
        std::fprintf(stderr, "textsuggest: %s\n", qPrintable(ex.error));
        m_exitCode = 1;
        return;
    }
    std::fputs(qPrintable(ex.text + QLatin1Char('\n')), stdout);
}

} // namespace ts
