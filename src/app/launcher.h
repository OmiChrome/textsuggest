#pragma once

#include "app/options.h"
#include "core/data.h"
#include "core/expansion.h"
#include "core/lexicon.h"
#include "platform/desktop.h"
#include "ui/popup.h"

#include <QObject>

namespace ts {

// One lookup at a time: read the selection, show suggestions, type the choice.
class Launcher : public QObject {
    Q_OBJECT

public:
    explicit Launcher(QObject *parent = nullptr);

    void show(const Options &options);
    int exitCode() const { return m_exitCode; }
    // True between accepting a suggestion and finishing typing it.
    bool busy() const { return m_typing; }

signals:
    // The lookup ended: text typed, printed, or cancelled.
    void done();

private:
    QStringList resolveLanguages(const Options &options);
    ExpandOptions expandOptions(bool processing, ExpandMode mode) const;
    void refresh(const QString &query);
    void updatePreview();
    void accept(const QString &word, bool raw);
    desktop::SavedClipboard captureClipboard() const;
    void typeOut(const QString &text, const desktop::SavedClipboard &saved);
    void persist();
    void runPrintOnly(const QString &query, bool explicitWord);

    Data m_data;
    Lexicon m_lexicon;
    Popup m_popup;
    desktop::Backend m_backend;
    Options m_options;
    QStringList m_languages;
    QString m_startNotice;
    int m_exitCode = 0;
    bool m_typing = false;
};

} // namespace ts
