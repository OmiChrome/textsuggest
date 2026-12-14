#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class QLabel;
class QLineEdit;
class QListWidget;

namespace ts {

struct Row {
    QString word;
    QString detail;
};

// The suggestion window: a filter line, a ranked list and a preview of what
// Enter will type. Holds no logic of its own; the Launcher reacts to its signals.
class Popup : public QWidget {
    Q_OBJECT

public:
    explicit Popup(QWidget *parent = nullptr);

    QString query() const;
    QString highlightedWord() const;

    void setQuery(const QString &text);  // silent: emits no queryEdited
    void setRows(const QList<Row> &rows);
    void setPreview(const QString &text, bool isError = false);
    void setNotice(const QString &text);

    // Built-in soft dark theme (default), or the desktop's own palette.
    void setDarkTheme(bool dark);

    void present();  // centers the window on the active screen and takes focus
    void dismiss();  // hides without emitting cancelled

signals:
    void queryEdited(const QString &query);
    void highlightChanged(const QString &word);
    void acceptRequested(const QString &word, bool raw);
    void forgetRequested(const QString &word);
    void ignoreRequested(const QString &word);
    void cancelled();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void moveHighlight(int delta);

    QLineEdit *m_input = nullptr;
    QListWidget *m_list = nullptr;
    QLabel *m_preview = nullptr;
    QLabel *m_notice = nullptr;
    bool m_armed = false;  // true once the window has been active; losing focus then cancels
};

} // namespace ts
