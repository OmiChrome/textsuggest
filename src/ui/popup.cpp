#include "ui/popup.h"

#include <QCursor>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScreen>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace ts {
namespace {

constexpr int kVisibleRows = 8;
constexpr int kWidth = 500;
constexpr int kShadow = 16;  // transparent margin around the card for its shadow

// Soft dark palette: no pure black or white, low-glare accents.
const char *kDarkTheme = R"(
#card {
    background: #1d1f25;
    border: 1px solid #2e313b;
    border-radius: 14px;
}
QLineEdit {
    background: #262931;
    color: #e4e6eb;
    border: 1px solid #353946;
    border-radius: 9px;
    padding: 9px 12px;
    font-size: 11.5pt;
    selection-background-color: #3b5288;
    selection-color: #f2f4f8;
}
QLineEdit:focus { border: 1px solid #5d7cc4; }
QListWidget {
    background: transparent;
    color: #c5c9d3;
    border: none;
    outline: 0;
    font-size: 10.5pt;
}
QListWidget::item { padding: 7px 10px; border-radius: 7px; margin: 1px 0; }
QListWidget::item:hover { background: #252832; }
QListWidget::item:selected { background: #2d3a58; color: #eef1f7; }
QScrollBar:vertical { background: transparent; width: 6px; margin: 2px; }
QScrollBar::handle:vertical { background: #3a3e4a; border-radius: 3px; min-height: 24px; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; }
#preview { color: #8cc9b4; padding: 2px 4px; font-size: 10.5pt; }
#preview[error="true"] { color: #e08a8f; }
#notice { color: #d4b072; padding: 0 4px; }
#help { color: #6c7181; padding: 2px 4px 0 4px; font-size: 8.5pt; }
)";

// Follows the desktop (KDE) palette, only adding shape.
const char *kSystemTheme = R"(
#card {
    background: palette(window);
    border: 1px solid palette(mid);
    border-radius: 14px;
}
QLineEdit { border-radius: 9px; padding: 8px 12px; font-size: 11.5pt; }
QListWidget { background: transparent; border: none; outline: 0; }
QListWidget::item { padding: 6px 10px; border-radius: 7px; }
#preview[error="true"] { color: #d9534f; }
#help { font-size: 8.5pt; }
)";

} // namespace

Popup::Popup(QWidget *parent) : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
    setWindowTitle(QStringLiteral("TextSuggest"));
    setAttribute(Qt::WA_TranslucentBackground);  // rounded corners + shadow outside the card

    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("card"));
    card->setMinimumWidth(kWidth);
    auto *shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(28);
    shadow->setOffset(0, 6);
    shadow->setColor(QColor(0, 0, 0, 120));
    card->setGraphicsEffect(shadow);

    m_input = new QLineEdit(card);
    m_input->setPlaceholderText(QStringLiteral("Select a word in your app, or type to search"));
    m_input->installEventFilter(this);
    connect(m_input, &QLineEdit::textChanged, this, &Popup::queryEdited);

    m_list = new QListWidget(card);
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setUniformItemSizes(true);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_list, &QListWidget::currentRowChanged, this,
            [this] { emit highlightChanged(highlightedWord()); });

    m_preview = new QLabel(card);
    m_preview->setTextFormat(Qt::PlainText);  // expansions are user data, never markup
    m_preview->setObjectName(QStringLiteral("preview"));
    m_preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_preview->setWordWrap(true);
    m_preview->hide();

    m_notice = new QLabel(card);
    m_notice->setTextFormat(Qt::PlainText);
    m_notice->setObjectName(QStringLiteral("notice"));
    m_notice->setWordWrap(true);
    m_notice->hide();

    auto *help = new QLabel(QStringLiteral(
        "Enter type · Alt+Enter raw · Shift+Del forget · Ctrl+Shift+Del ignore · Esc close"), card);
    help->setObjectName(QStringLiteral("help"));
    help->setWordWrap(true);

    auto *inner = new QVBoxLayout(card);
    inner->setContentsMargins(12, 12, 12, 10);
    inner->setSpacing(8);
    inner->addWidget(m_input);
    inner->addWidget(m_list);
    inner->addWidget(m_preview);
    inner->addWidget(m_notice);
    inner->addWidget(help);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(kShadow, kShadow, kShadow, kShadow);
    outer->addWidget(card);

    setDarkTheme(true);
}

void Popup::setDarkTheme(bool dark)
{
    setStyleSheet(QString::fromUtf8(dark ? kDarkTheme : kSystemTheme));
}

QString Popup::query() const
{
    return m_input->text();
}

QString Popup::highlightedWord() const
{
    const QListWidgetItem *item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void Popup::setQuery(const QString &text)
{
    const QSignalBlocker block(m_input);
    m_input->setText(text);
}

void Popup::setRows(const QList<Row> &rows)
{
    ensurePolished();  // stylesheet padding must be applied before measuring rows
    m_list->clear();
    for (const Row &row : rows) {
        auto *item = new QListWidgetItem(row.detail.isEmpty() ? row.word
                                                              : row.word + QStringLiteral("   ") + row.detail);
        item->setData(Qt::UserRole, row.word);
        m_list->addItem(item);
    }
    if (!rows.isEmpty())
        m_list->setCurrentRow(0);
    const int rowHeight = m_list->sizeHintForRow(0) > 0 ? m_list->sizeHintForRow(0) : fontMetrics().height() + 16;
    m_list->setFixedHeight(rows.isEmpty() ? 0 : qMin<int>(rows.size(), kVisibleRows) * rowHeight + 6);
    m_list->setVisible(!rows.isEmpty());
    adjustSize();
    emit highlightChanged(highlightedWord());
}

void Popup::setPreview(const QString &text, bool isError)
{
    m_preview->setText(text);
    m_preview->setProperty("error", isError);
    m_preview->style()->unpolish(m_preview);  // re-apply the [error="true"] rule
    m_preview->style()->polish(m_preview);
    m_preview->setVisible(!text.isEmpty());
}

void Popup::setNotice(const QString &text)
{
    m_notice->setText(text);
    m_notice->setVisible(!text.isEmpty());
}

void Popup::present()
{
    m_armed = false;
    adjustSize();
    QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen) {
        const QRect area = screen->availableGeometry();
        move(area.center() - rect().center() - QPoint(0, area.height() / 6));
    }
    show();
    raise();
    activateWindow();
    m_input->setFocus();
    m_input->selectAll();
}

void Popup::dismiss()
{
    m_armed = false;
    hide();
}

void Popup::moveHighlight(int delta)
{
    const int count = m_list->count();
    if (count == 0)
        return;
    m_list->setCurrentRow(qBound(0, m_list->currentRow() + delta, count - 1));
}

bool Popup::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_input || event->type() != QEvent::KeyPress)
        return QWidget::eventFilter(watched, event);

    auto *key = static_cast<QKeyEvent *>(event);
    const Qt::KeyboardModifiers mods = key->modifiers();
    const bool shift = mods & Qt::ShiftModifier;
    const bool ctrl = mods & Qt::ControlModifier;

    switch (key->key()) {
    case Qt::Key_Up:
    case Qt::Key_Backtab:
        moveHighlight(-1);
        return true;
    case Qt::Key_Down:
    case Qt::Key_Tab:
        moveHighlight(1);
        return true;
    case Qt::Key_PageUp:
        moveHighlight(-kVisibleRows);
        return true;
    case Qt::Key_PageDown:
        moveHighlight(kVisibleRows);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter: {
        const QString word = highlightedWord();
        emit acceptRequested(word.isEmpty() ? query() : word, mods & Qt::AltModifier);
        return true;
    }
    case Qt::Key_Escape:
        emit cancelled();
        return true;
    case Qt::Key_Delete:
        if (shift && ctrl) {
            if (!highlightedWord().isEmpty())
                emit ignoreRequested(highlightedWord());
            return true;
        }
        if (shift) {
            if (!highlightedWord().isEmpty())
                emit forgetRequested(highlightedWord());
            return true;
        }
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void Popup::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::ActivationChange && isVisible()) {
        if (isActiveWindow()) {
            m_armed = true;
        } else if (m_armed) {
            m_armed = false;
            emit cancelled();  // clicked elsewhere
        }
    }
    QWidget::changeEvent(event);
}

} // namespace ts
