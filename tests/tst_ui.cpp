#include <QtTest>

#include "app/launcher.h"
#include "app/setup.h"
#include "ui/popup.h"

#include <QApplication>
#include <QDir>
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
        // Some tests accept a suggestion, which types it. Run in a developer's desktop
        // session, that would type into whatever window has focus: hide the session so
        // no typing tool is chosen (typing then fails harmlessly).
        qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("DISPLAY");
        qunsetenv("TEXTSUGGEST_TYPER");
        QCOMPARE(desktop::Backend::detect().typer, desktop::Typer::None);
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

    void launcher_unmatchedQueryReachesExternalProcessor()
    {
        // Processor that accepts "up:..." and upper-cases it.
        const QString dir = m_config->path() + "/textsuggest/processors";
        QDir().mkpath(dir);
        QFile f(dir + "/upper");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\nif [ \"$1\" = matches ]; then case \"$2\" in up:*) exit 0;; esac; exit 1; fi\n"
                "printf '%s' \"${2#up:}\" | tr a-z A-Z\n");
        f.close();
        f.setPermissions(f.permissions() | QFile::ExeOwner);

        auto findPopup = [] {
            for (QWidget *w : QApplication::topLevelWidgets())
                if (auto *p = qobject_cast<Popup *>(w))
                    return p;
            return static_cast<Popup *>(nullptr);
        };

        // No suggestion and no processor: Enter must not close or type.
        {
            Launcher launcher;
            QSignalSpy done(&launcher, &Launcher::done);
            Options o;
            o.word = QStringLiteral("zzqqxxj");
            launcher.show(o);
            Popup *popup = findPopup();
            QVERIFY(popup && popup->isVisible());
            QVERIFY(popup->highlightedWord().isEmpty());
            QTest::keyClick(popup->findChild<QLineEdit *>(), Qt::Key_Return);
            QTest::qWait(300);
            QCOMPARE(done.count(), 0);
            QVERIFY(popup->isVisible());
            popup->dismiss();
        }

        // A processor accepts it: Enter proceeds to typing (which fails here: no display tools).
        {
            Launcher launcher;
            QSignalSpy done(&launcher, &Launcher::done);
            Options o;
            o.word = QStringLiteral("up:abc");
            launcher.show(o);
            Popup *popup = findPopup();
            QVERIFY(popup && popup->highlightedWord().isEmpty());
            QTest::keyClick(popup->findChild<QLineEdit *>(), Qt::Key_Return);
            QVERIFY(done.wait(2000));
            QVERIFY(!popup->isVisible());
        }
    }

    void launcher_altEnterTypesRawWordAndIsBusyMeanwhile()
    {
        // Alt+Enter types exactly what is in the box, even with nothing to match it.
        Launcher launcher;
        QSignalSpy done(&launcher, &Launcher::done);
        Options o;
        o.word = QStringLiteral("zzqqxxj");
        launcher.show(o);
        Popup *popup = nullptr;
        for (QWidget *w : QApplication::topLevelWidgets())
            if (auto *p = qobject_cast<Popup *>(w))
                if (p->isVisible())
                    popup = p;
        QVERIFY(popup);
        QVERIFY(!launcher.busy());
        QTest::keyClick(popup->findChild<QLineEdit *>(), Qt::Key_Return, Qt::AltModifier);
        // Between closing the popup and typing, the daemon must not open a new one.
        QVERIFY(launcher.busy());
        QVERIFY(done.wait(2000));
        QVERIFY(!launcher.busy());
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

        // A "$" command is only run when the word was given explicitly, never
        // from an implicit selection (which could be any text on screen).
        Options cmd;
        cmd.word = QStringLiteral("$ echo hi");
        cmd.printOnly = true;
        Launcher cmdLauncher;
        cmdLauncher.show(cmd);
        QCOMPARE(cmdLauncher.exitCode(), 0);
    }

    void setup_fixesWhatItCanAndSaysHowForTheRest()
    {
        QTemporaryDir tmp;
        const QString bin = tmp.filePath("bin"), runtime = tmp.filePath("run");
        QDir().mkpath(bin);
        QDir().mkpath(runtime);
        auto script = [&](const QString &name, const QByteArray &body) {
            QFile f(bin + "/" + name);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#!/bin/sh\n" + body);
            f.close();
            f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        };
        script("ydotool", "exit 0\n");
        // systemctl --user enable --now ydotool: the service comes up and makes its socket
        script("systemctl", "echo \"$*\" >> '" + tmp.filePath("systemctl.log").toUtf8() + "'\n"
                            "[ -f '" + tmp.filePath("fail").toUtf8() + "' ] && { echo 'Unit ydotool.service not found.' >&2; exit 5; }\n"
                            "touch '" + runtime.toUtf8() + "/.ydotool_socket'\n");
        QFile uinput(tmp.filePath("uinput"));
        QVERIFY(uinput.open(QIODevice::WriteOnly));
        uinput.close();

        const QByteArray oldPath = qgetenv("PATH"), oldConfig = qgetenv("XDG_CONFIG_HOME");
        qputenv("PATH", (bin + ":" + oldPath).toUtf8());
        qputenv("XDG_CONFIG_HOME", tmp.filePath("config").toUtf8());
        qputenv("WAYLAND_DISPLAY", "ts-test");
        qputenv("TEXTSUGGEST_TYPER", "ydotool");
        SetupEnvironment env;
        env.executable = "/usr/bin/textsuggest";
        env.uinputPath = uinput.fileName();
        env.runtimeDir = runtime;
        env.serviceWaitMs = 1000;
        env.startDaemon = false;

        const SetupReport good = runSetup(env);
        QVERIFY2(good.ok(), qPrintable(good.text()));
        QVERIFY(good.text().contains("All set"));
        QVERIFY(good.text().contains("Meta+Shift+Space"));
        QVERIFY(QFile::exists(tmp.filePath("config/autostart/textsuggest.desktop")));
        QVERIFY(QFile::exists(tmp.filePath("systemctl.log")));  // it enabled and started the service

        // No access to /dev/uinput: say how to fix it, and don't try the service.
        QFile::remove(runtime + "/.ydotool_socket");
        QFile::remove(tmp.filePath("systemctl.log"));
        env.uinputPath = tmp.filePath("missing-uinput");
        const SetupReport noAccess = runSetup(env);
        QVERIFY(!noAccess.ok());
        QVERIFY(noAccess.text().contains("Log out and back in"));
        QVERIFY(!QFile::exists(tmp.filePath("systemctl.log")));

        // The service cannot start: show systemctl's reason and the command to retry.
        env.uinputPath = uinput.fileName();
        QFile marker(tmp.filePath("fail"));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        marker.close();
        const SetupReport noService = runSetup(env);
        QVERIFY(!noService.ok());
        QVERIFY2(noService.text().contains("Unit ydotool.service not found"), qPrintable(noService.text()));
        QVERIFY(noService.text().contains("systemctl --user enable --now ydotool"));

        qputenv("PATH", oldPath);
        if (oldConfig.isNull()) qunsetenv("XDG_CONFIG_HOME"); else qputenv("XDG_CONFIG_HOME", oldConfig);
        qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("TEXTSUGGEST_TYPER");
    }

private:
    std::unique_ptr<QTemporaryDir> m_config;
};

QTEST_MAIN(TstUi)
#include "tst_ui.moc"
