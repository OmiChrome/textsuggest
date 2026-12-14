#include <QtTest>

#include "app/launcher.h"
#include "ui/popup.h"

#include <QLineEdit>
#include <QPainter>
#include <QTemporaryDir>

using namespace ts;

class TstUi : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // The Launcher reads the real config and dictionaries, so point both at test data.
        m_config.reset(new QTemporaryDir);
        qputenv("XDG_CONFIG_HOME", m_config->path().toUtf8());
        qputenv("TEXTSUGGEST_DATA_DIR", QStringLiteral(TEXTSUGGEST_TEST_DATA_DIR).toUtf8());
    }

    void popup_enterAcceptsHighlightedRow()
    {
        Popup popup;
        popup.setRows({{"apple", ""}, {"apricot", "used 2×"}});
        QCOMPARE(popup.highlightedWord(), QStringLiteral("apple"));

        QSignalSpy accepted(&popup, &Popup::acceptRequested);
        QTest::keyClick(popup.findChild<QLineEdit *>(), Qt::Key_Down);
        QCOMPARE(popup.highlightedWord(), QStringLiteral("apricot"));
        QTest::keyClick(popup.findChild<QLineEdit *>(), Qt::Key_Return);

        QCOMPARE(accepted.count(), 1);
        QCOMPARE(accepted.first().at(0).toString(), QStringLiteral("apricot"));
        QCOMPARE(accepted.first().at(1).toBool(), false);
    }

    void popup_altEnterIsRaw()
    {
        Popup popup;
        popup.setRows({{"sig", ""}});
        QSignalSpy accepted(&popup, &Popup::acceptRequested);
        QTest::keyClick(popup.findChild<QLineEdit *>(), Qt::Key_Return, Qt::AltModifier);
        QCOMPARE(accepted.count(), 1);
        QCOMPARE(accepted.first().at(1).toBool(), true);
    }

    void popup_enterWithNoRowsSendsTypedQuery()
    {
        Popup popup;
        popup.setRows({});
        popup.setQuery("= 2+2");
        QSignalSpy accepted(&popup, &Popup::acceptRequested);
        QTest::keyClick(popup.findChild<QLineEdit *>(), Qt::Key_Return);
        QCOMPARE(accepted.first().at(0).toString(), QStringLiteral("= 2+2"));
    }

    void popup_shiftDeleteForgetsAndCtrlShiftDeleteIgnores()
    {
        Popup popup;
        popup.setRows({{"teh", ""}});
        QLineEdit *input = popup.findChild<QLineEdit *>();
        QSignalSpy forget(&popup, &Popup::forgetRequested);
        QSignalSpy ignore(&popup, &Popup::ignoreRequested);

        QTest::keyClick(input, Qt::Key_Delete, Qt::ShiftModifier);
        QTest::keyClick(input, Qt::Key_Delete, Qt::ShiftModifier | Qt::ControlModifier);
        QCOMPARE(forget.count(), 1);
        QCOMPARE(ignore.count(), 1);
        QCOMPARE(forget.first().at(0).toString(), QStringLiteral("teh"));
    }

    void popup_escapeCancels()
    {
        Popup popup;
        QSignalSpy cancelled(&popup, &Popup::cancelled);
        QTest::keyClick(popup.findChild<QLineEdit *>(), Qt::Key_Escape);
        QCOMPARE(cancelled.count(), 1);
    }

    void popup_queryEditEmitsButSetQueryDoesNot()
    {
        Popup popup;
        QSignalSpy edited(&popup, &Popup::queryEdited);
        popup.setQuery("abc");
        QCOMPARE(edited.count(), 0);
        QTest::keyClick(popup.findChild<QLineEdit *>(), Qt::Key_X);
        QCOMPARE(edited.count(), 1);
    }

    // Opt-in: TS_SNAPSHOT=/path/popup.png renders the popup for a visual check.
    void popup_snapshot()
    {
        const QString path = qEnvironmentVariable("TS_SNAPSHOT");
        if (path.isEmpty())
            QSKIP("set TS_SNAPSHOT to render the popup");
        Popup popup;
        popup.setQuery("inting");
        popup.setRows({{"painting", "·  used 3×"}, {"interesting", ""}, {"printing", ""},
                       {"pointing", ""}, {"inti", "→ International Telecommunication…"}});
        popup.setPreview("→ International Telecommunication Union");
        popup.present();
        QTest::qWait(50);
        // Composite over a desktop-like background so the translucent margin and shadow are visible.
        QImage canvas(popup.size(), QImage::Format_ARGB32);
        canvas.fill(QColor("#3b4252"));
        QPainter painter(&canvas);
        painter.drawPixmap(0, 0, popup.grab());
        painter.end();
        QVERIFY(canvas.save(path));
    }

    void launcher_printOnlyUsesDictionaryAndCustomWords()
    {
        // Printing mode never shows a window, so it is safe to test headless.
        Launcher launcher;
        QSignalSpy done(&launcher, &Launcher::done);

        Options o;
        o.word = QStringLiteral("= 6 * 7");
        o.printOnly = true;
        launcher.show(o);
        QCOMPARE(done.count(), 1);
        QCOMPARE(launcher.exitCode(), 0);

        Options empty;
        empty.word = QStringLiteral("  ");
        empty.printOnly = true;
        Launcher emptyLauncher;
        QSignalSpy emptyDone(&emptyLauncher, &Launcher::done);
        emptyLauncher.show(empty);
        QCOMPARE(emptyDone.count(), 1);
        QCOMPARE(emptyLauncher.exitCode(), 1);
    }

private:
    std::unique_ptr<QTemporaryDir> m_config;
};

QTEST_MAIN(TstUi)
#include "tst_ui.moc"
