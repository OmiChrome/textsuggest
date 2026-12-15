#include <QtTest>

#include "app/cli.h"
#include "core/data.h"
#include "core/expansion.h"
#include "core/fuzzy.h"
#include "core/lexicon.h"
#include "core/mathexpr.h"
#include "core/process.h"
#include "core/suggester.h"
#include "platform/desktop.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLockFile>
#include <QMimeData>
#include <QTemporaryDir>

#include <future>
#include <thread>

using namespace ts;

namespace {

void writeFile(const QString &path, const QByteArray &content, bool executable = false)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(content);
    f.close();
    if (executable)
        QVERIFY(QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner | QFile::ExeGroup));
}

Paths pathsIn(const QString &root)
{
    Paths p;
    p.configDir = root + "/config";
    p.customWordsFile = p.configDir + "/custom-words.json";
    p.historyFile = p.configDir + "/history.json";
    p.ignoreFile = p.configDir + "/ignore.json";
    p.processorDirs = {p.configDir + "/processors"};
    p.dictionaryDirs = {root + "/dict"};
    return p;
}

// A fake clipboard (wl-copy / wl-paste keeping state in files) and a fake ydotool.
struct FakeClipboard {
    QTemporaryDir tmp;
    QByteArray oldPath = qgetenv("PATH");
    QString state() const { return tmp.path() + "/state"; }
    FakeClipboard()
    {
        QDir().mkpath(state());
        const QString s = state();
        writeFile(tmp.path() + "/bin/wl-paste",
                  ("#!/bin/sh\nS='" + s + "'\n"
                   "empty() { if [ -f \"$S/empty-message\" ]; then cat \"$S/empty-message\" >&2; else echo 'Nothing is copied' >&2; fi; exit 1; }\n"
                   "if [ \"$1\" = --list-types ]; then [ -f \"$S/type\" ] || empty; cat \"$S/type\"; echo; exit 0; fi\n"
                   "if [ -f \"$S/probe-fails\" ] && [ -f \"$S/pasted\" ]; then echo 'Failed to connect to a Wayland server' >&2; exit 1; fi\n"
                   "[ -f \"$S/data\" ] || empty\ncat \"$S/data\"\n").toUtf8(), true);
        writeFile(tmp.path() + "/bin/wl-copy",
                  ("#!/bin/sh\nS='" + s + "'\n"
                   "if [ \"$1\" = --clear ]; then rm -f \"$S/type\" \"$S/data\"; exit 0; fi\n"
                   "if [ \"$1\" = --type ]; then printf '%s' \"$2\" > \"$S/type\"; cat > \"$S/data\"; touch \"$S/pasted\"; exit 0; fi\n"
                   "printf 'text/plain;charset=utf-8' > \"$S/type\"; printf '%s' \"$2\" > \"$S/data\"; touch \"$S/pasted\"\n").toUtf8(), true);
        writeFile(tmp.path() + "/bin/ydotool",
                  ("#!/bin/sh\nS='" + s + "'\necho \"$*\" >> \"$S/ydotool.log\"\n"
                   // clear-on-paste: the app (or the user) clears the clipboard right after Ctrl+V
                   "if [ \"$1\" = key ] && [ -f \"$S/clear-on-paste\" ]; then rm -f \"$S/type\" \"$S/data\"; fi\n"
                   "[ -f \"$S/ydotool-fails\" ] && exit 1\nexit 0\n").toUtf8(), true);
        qputenv("PATH", (tmp.path() + "/bin:" + oldPath).toUtf8());
    }
    ~FakeClipboard() { qputenv("PATH", oldPath); }
    void set(const QByteArray &type, const QByteArray &data)
    {
        writeFile(state() + "/type", type);
        writeFile(state() + "/data", data);
    }
    // What the popup would capture: one offer with every listed type and its data.
    desktop::SavedClipboard snapshot() const
    {
        QMimeData mime;
        const QByteArray types = read("type"), data = read("data");
        if (types != "<missing>")
            for (const QByteArray &t : types.split('\n'))
                if (!t.isEmpty())
                    mime.setData(QString::fromUtf8(t), data);
        return desktop::snapshotClipboard(&mime);
    }
    QByteArray read(const QString &name) const
    {
        QFile f(state() + "/" + name);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
    }
    static desktop::Backend backend()
    {
        desktop::Backend b;
        b.session = desktop::Session::Wayland;
        b.typer = desktop::Typer::Ydotool;
        b.canPaste = true;
        b.canReadSelection = true;
        return b;
    }
};

} // namespace

class TstCore : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    // ---- fuzzy matching -------------------------------------------------

    void fuzzy_emptyPatternMatchesEverything()
    {
        QCOMPARE(fuzzyScore(QString(), QStringLiteral("anything")).value_or(-1), 0);
    }

    void fuzzy_subsequenceOnly()
    {
        QVERIFY(fuzzyScore(QStringLiteral("inting"), QStringLiteral("interesting")).has_value());
        QVERIFY(!fuzzyScore(QStringLiteral("xyz"), QStringLiteral("interesting")).has_value());
        QVERIFY(!fuzzyScore(QStringLiteral("tt"), QStringLiteral("t")).has_value());
    }

    void fuzzy_isCaseInsensitive()
    {
        QVERIFY(fuzzyScore(QStringLiteral("HELLO"), QStringLiteral("hello")).has_value());
        QVERIFY(fuzzyScore(QStringLiteral("ünïcode"), QStringLiteral("ÜNÏCODE")).has_value());
    }

    void fuzzy_prefixAndConsecutiveRankHigher()
    {
        const int prefix = fuzzyScore(QStringLiteral("cat"), QStringLiteral("catalog")).value();
        const int scattered = fuzzyScore(QStringLiteral("cat"), QStringLiteral("concatenate")).value();
        QVERIFY(prefix > scattered);
    }

    void fuzzy_handlesNonLatinText()
    {
        QVERIFY(fuzzyScore(QStringLiteral("বা"), QStringLiteral("বাংলা")).has_value());
    }

    // ---- math -------------------------------------------------------------

    void math_basicsAndPrecedence()
    {
        QCOMPARE(math::format(math::evaluate("2 + 3 * 4").value), QStringLiteral("14"));
        QCOMPARE(math::format(math::evaluate("(2 + 3) * 4").value), QStringLiteral("20"));
        QCOMPARE(math::format(math::evaluate("10 % 4").value), QStringLiteral("2"));
        QCOMPARE(math::format(math::evaluate("7 / 2").value), QStringLiteral("3.5"));
    }

    void math_powerRules()
    {
        QCOMPARE(math::format(math::evaluate("2^3^2").value), QStringLiteral("512"));
        QCOMPARE(math::format(math::evaluate("2**3").value), QStringLiteral("8"));
        QCOMPARE(math::format(math::evaluate("-2^2").value), QStringLiteral("-4"));
    }

    void math_functionsAndConstants()
    {
        QCOMPARE(math::format(math::evaluate("sqrt(25)").value), QStringLiteral("5"));
        QCOMPARE(math::format(math::evaluate("min(3, 1, 2)").value), QStringLiteral("1"));
        QCOMPARE(math::format(math::evaluate("max(3,1,2)").value), QStringLiteral("3"));
        QCOMPARE(math::format(math::evaluate("2e3").value), QStringLiteral("2000"));
        QVERIFY(qAbs(math::evaluate("pi").value - 3.14159265358979) < 1e-12);
    }

    void math_errorsAreReported()
    {
        QVERIFY(!math::evaluate("").ok);
        QVERIFY(!math::evaluate("1 / 0").ok);
        QVERIFY(!math::evaluate("sqrt(-1)").ok);
        QVERIFY(!math::evaluate("(1 + 2").ok);
        QVERIFY(!math::evaluate("1.2.3").ok);
        QVERIFY(!math::evaluate("foo").ok);
        QVERIFY(!math::evaluate("sqrt()").ok);
        QVERIFY(!math::evaluate("1 +").ok);
        QVERIFY(!math::evaluate("1; import os").ok);

        // Undefined values must not be hidden by min/max, whichever side they are on.
        QVERIFY(!math::evaluate("(-1)^0.5").ok);
        QVERIFY(!math::evaluate("min(1, (-1)^0.5)").ok);
        QVERIFY(!math::evaluate("min((-1)^0.5, 1)").ok);
        QVERIFY(!math::evaluate("max(1, 1e308*10 - 1e308*10)").ok);
        QVERIFY(!math::evaluate("max(1e308*10 - 1e308*10, 1)").ok);
        QVERIFY(math::evaluate("(-8)^3").ok);
    }

    void math_deepNestingDoesNotCrash()
    {
        QString deep;
        for (int i = 0; i < 300; ++i)
            deep += '(';
        deep += '1';
        for (int i = 0; i < 300; ++i)
            deep += ')';
        const math::Result r = math::evaluate(deep);
        QVERIFY(!r.ok);
        QVERIFY(r.error.contains("nested"));
    }

    void math_formatting()
    {
        QCOMPARE(math::format(-0.0), QStringLiteral("0"));
        QCOMPARE(math::format(0.1 + 0.2), QStringLiteral("0.3"));
        QCOMPARE(math::format(1e20), QStringLiteral("1e+20"));
    }

    // ---- data files -------------------------------------------------------

    void data_roundTripsAndKeepsOriginalFormat()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Data d(pathsIn(tmp.path()));
        d.load();
        QVERIFY(d.lastError().isEmpty());
        QCOMPARE(d.customWords().size(), 0);

        writeFile(pathsIn(tmp.path()).customWordsFile.toUtf8(), R"({"brb": "be right back"})");
        d.load();
        QCOMPARE(d.expansionFor("brb"), QStringLiteral("be right back"));
        QCOMPARE(d.expansionFor("other"), QStringLiteral("other"));

        d.recordUse("hello");
        d.recordUse("hello");
        d.ignore("spam");
        QVERIFY(d.save());

        Data reloaded(pathsIn(tmp.path()));
        reloaded.load();
        QCOMPARE(reloaded.historyCount("hello"), 2);
        QVERIFY(reloaded.isIgnored("spam"));
        QCOMPARE(reloaded.expansionFor("brb"), QStringLiteral("be right back"));
    }

    void data_corruptFileIsQuarantined()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        writeFile(p.historyFile.toUtf8(), "{not json");

        Data d(p);
        d.load();
        QVERIFY(!d.lastError().isEmpty());
        QCOMPARE(d.historyCount("anything"), 0);
        QVERIFY(!QFile::exists(p.historyFile));
        QVERIFY(!QDir(p.configDir).entryList({"history.json.broken-*"}).isEmpty());
    }

    void data_wrongShapeIsIgnoredSafely()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        writeFile(p.customWordsFile.toUtf8(), R"({"ok": "yes", "bad": 42, "": "empty key"})");
        writeFile(p.ignoreFile.toUtf8(), R"(["a", 1, null, "b"])");

        Data d(p);
        d.load();
        QCOMPARE(d.customWords().size(), 1);
        QVERIFY(d.isIgnored("a"));
        QVERIFY(d.isIgnored("b"));
        QVERIFY(!d.isIgnored("1"));
    }

    // ---- dictionaries and suggestions ----------------------------------

    void lexicon_loadsDedupedWordsAndIgnoresComments()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        writeFile(p.dictionaryDirs.first() + "/English.txt", "apple\n\n  apple  \n# comment\nbanana\r\n");

        Lexicon lex(p.dictionaryDirs);
        QCOMPARE(lex.canonical("ENGLISH"), QStringLiteral("English"));
        QCOMPARE(lex.canonical("Klingon"), QString());
        QCOMPARE(lex.words("English"), (QStringList{"apple", "banana"}));
        QCOMPARE(lex.words("Missing").size(), 0);
    }

    void suggest_rankingPrefersCustomAndHistory()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        writeFile(p.dictionaryDirs.first() + "/English.txt", "interesting\nintegral\n");
        writeFile(p.customWordsFile.toUtf8(), R"({"inte": "international"})");

        Data d(p);
        d.load();
        Lexicon lex(p.dictionaryDirs);

        SuggestRequest req;
        req.query = "inte";
        req.languages = {"English"};
        const QList<Suggestion> s = suggest(d, lex, req);
        QVERIFY(s.size() >= 3);
        QCOMPARE(s.first().word, QStringLiteral("inte"));
        QVERIFY(s.first().custom);
        QCOMPARE(s.first().expansion, QStringLiteral("international"));

        d.recordUse("integral");
        d.recordUse("integral");
        const QList<Suggestion> withHistory = suggest(d, lex, req);
        QCOMPARE(withHistory.at(1).word, QStringLiteral("integral"));
    }

    void suggest_ignoredAndCustomOnlyAndEmptyQuery()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        writeFile(p.dictionaryDirs.first() + "/English.txt", "alpha\nbeta\ngamma\n");
        writeFile(p.customWordsFile.toUtf8(), R"({"sig": "Regards"})");

        Data d(p);
        d.load();
        d.ignore("beta");
        Lexicon lex(p.dictionaryDirs);

        SuggestRequest req;
        req.languages = {"English"};
        QStringList words;
        for (const Suggestion &s : suggest(d, lex, req))
            words << s.word;
        QVERIFY(!words.contains("beta"));
        QCOMPARE(words.first(), QStringLiteral("sig"));  // custom words come first

        // With nothing typed, usage decides: a word used often beats an unused custom word.
        for (int i = 0; i < 5; ++i)
            d.recordUse("gamma");
        d.recordUse("alpha");
        QStringList byUse;
        for (const Suggestion &s : suggest(d, lex, req))
            byUse << s.word;
        QCOMPARE(byUse, (QStringList{"gamma", "alpha", "sig"}));

        // Equal final scores: the custom word wins the tie (not the alphabet).
        const Paths tp = pathsIn(tmp.path() + "/tie");
        writeFile(tp.dictionaryDirs.first() + "/English.txt", "aa\n");
        writeFile(tp.customWordsFile, R"({"abcd": "x"})");
        Data tie(tp);
        tie.load();
        for (int i = 0; i < 8; ++i)
            tie.recordUse("aa");
        Lexicon tieLex(tp.dictionaryDirs);
        SuggestRequest tq;
        tq.query = "a";
        tq.languages = {"English"};
        const QList<Suggestion> tied = suggest(tie, tieLex, tq);
        QCOMPARE(tied.size(), 2);
        QCOMPARE(tied.at(0).score, tied.at(1).score);
        QCOMPARE(tied.at(0).word, QStringLiteral("abcd"));

        req.customOnly = true;
        req.query = "a";
        for (const Suggestion &s : suggest(d, lex, req))
            QVERIFY(s.custom);
    }

    void suggest_emptyQueryWithoutDictionaryIsEmptyNotCrash()
    {
        QTemporaryDir tmp;
        Data d(pathsIn(tmp.path()));
        d.load();
        Lexicon lex({tmp.path() + "/nope"});
        SuggestRequest req;
        req.languages = {"English"};
        QCOMPARE(suggest(d, lex, req).size(), 0);
    }

    void suggest_isFastEnoughForFullDictionary()
    {
        const QString dict = QStringLiteral(TEXTSUGGEST_TEST_DATA_DIR) + "/dictionaries";
        Lexicon lex({dict});
        QVERIFY(!lex.words("English").isEmpty());

        QTemporaryDir tmp;
        Data d(pathsIn(tmp.path()));
        d.load();

        SuggestRequest req;
        req.query = "inting";
        req.languages = {"English"};
        QElapsedTimer timer;
        timer.start();
        const QList<Suggestion> s = suggest(d, lex, req);
        const qint64 ms = timer.elapsed();
        QVERIFY(!s.isEmpty());
        QVERIFY2(ms < 200, qPrintable(QStringLiteral("suggest took %1 ms").arg(ms)));
        qInfo("suggest over %lld words: %lld ms", static_cast<long long>(lex.words("English").size()),
              static_cast<long long>(ms));
    }

    // ---- expansion -------------------------------------------------------

    void expansion_mathCommandAndLiteral()
    {
        ExpandOptions eo;
        eo.processorDirs = {};
        QCOMPARE(expandText("= 2 + 3", eo).text, QStringLiteral("5"));
        QCOMPARE(expandText("  = sqrt(16) ", eo).text, QStringLiteral("4"));
        QCOMPARE(expandText("$ printf hello", eo).text, QStringLiteral("hello"));
        QCOMPARE(expandText("plain text", eo).text, QStringLiteral("plain text"));
        QVERIFY(!expandText("= 1/0", eo).ok);
    }

    void expansion_commandFailureAndTimeoutAreErrors()
    {
        ExpandOptions eo;
        const Expansion failed = expandText("$ exit 3", eo);
        QVERIFY(!failed.ok);
        QVERIFY(failed.error.contains("failed"));
        QVERIFY(expandText("$ printf ''", eo).ok);
        QCOMPARE(expandText("$ printf ''", eo).text, QString());
    }

    void expansion_processingOffIsLiteral()
    {
        ExpandOptions eo;
        eo.processing = false;
        QCOMPARE(expandText("= 2 + 3", eo).text, QStringLiteral("= 2 + 3"));
        QCOMPARE(expandText("$ echo no", eo).text, QStringLiteral("$ echo no"));
    }

    void expansion_previewDoesNotRunCommands()
    {
        ExpandOptions eo;
        eo.mode = ExpandMode::Preview;
        const Expansion e = expandText("$ touch /should/not/exist", eo);
        QCOMPARE(e.kind, Expansion::Kind::Deferred);
        QCOMPARE(expandText("= 6*7", eo).text, QStringLiteral("42"));
    }

    void expansion_externalProcessorProtocol()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/processors";
        // matches -> exit 0 only for "shout:" prefixes; process -> uppercases the rest.
        writeFile(dir + "/shout",
                  R"(#!/bin/sh
if [ "$1" = matches ]; then case "$2" in shout:*) exit 0;; *) exit 1;; esac; fi
printf '%s\n' "$2" | sed 's/^shout://' | tr a-z A-Z
)",
                  true);
        ExpandOptions eo;
        eo.processorDirs = {dir};
        const Expansion e = expandText("shout:quiet", eo);
        QCOMPARE(e.kind, Expansion::Kind::Processor);
        QCOMPARE(e.text, QStringLiteral("QUIET"));
        QCOMPARE(expandText("nothing", eo).text, QStringLiteral("nothing"));
    }

    void expansion_processorsChainInNameOrder()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/processors";
        // 10-wrap runs first and adds brackets; 20-upper then sees its output.
        writeFile(dir + "/10-wrap", "#!/bin/sh\n[ \"$1\" = matches ] && exit 0\nprintf '[%s]' \"$2\"\n", true);
        writeFile(dir + "/20-upper", "#!/bin/sh\n[ \"$1\" = matches ] && exit 0\nprintf '%s' \"$2\" | tr a-z A-Z\n", true);
        ExpandOptions eo;
        eo.processorDirs = {dir};
        const Expansion e = expandText("hi", eo);
        QCOMPARE(e.kind, Expansion::Kind::Processor);
        QCOMPARE(e.text, QStringLiteral("[HI]"));
    }

    void expansion_v4BuiltinProcessorsAreSkippedInSystemDirs()
    {
        QTemporaryDir tmp;
        // The exact names v4's install.sh copied into /usr/share/textsuggest/processors.
        writeFile(tmp.path() + "/system/command", "#!/bin/sh\nexit 0\n", true);
        writeFile(tmp.path() + "/system/math_expression", "#!/bin/sh\nexit 0\n", true);
        writeFile(tmp.path() + "/system/other", "#!/bin/sh\nexit 0\n", true);
        writeFile(tmp.path() + "/user/command", "#!/bin/sh\nexit 0\n", true);
        const QMap<QString, QString> found = findProcessors({tmp.path() + "/user", tmp.path() + "/system"});
        QCOMPARE(found.keys(), (QStringList{"command", "other"}));
        QVERIFY(found.value("command").startsWith(tmp.path() + "/user/"));  // the user's own is allowed

        // Without a user-owned one, the system copies are excluded outright.
        const QMap<QString, QString> systemOnly = findProcessors({tmp.path() + "/nouser", tmp.path() + "/system"});
        QCOMPARE(systemOnly.keys(), QStringList{"other"});
    }

    void expansion_findProcessorsFirstDirWins()
    {
        QTemporaryDir tmp;
        writeFile(tmp.path() + "/a/tool", "x", true);
        writeFile(tmp.path() + "/b/tool", "y", true);
        writeFile(tmp.path() + "/b/notexec", "z", false);
        const QMap<QString, QString> found = findProcessors({tmp.path() + "/a", tmp.path() + "/b"});
        QCOMPARE(found.size(), 1);
        QVERIFY(found.value("tool").startsWith(tmp.path() + "/a/"));
    }

    void process_timeoutKillsWholeProcessGroup()
    {
        // The shell backgrounds a child that would write a marker after the timeout.
        QTemporaryDir tmp;
        const QString marker = tmp.path() + "/late";
        const ProcessResult r = runProcess("/bin/sh", {"-c", "(sleep 1; touch '" + marker + "') & wait"}, 200);
        QVERIFY(r.timedOut);
        QTest::qWait(1500);
        QVERIFY2(!QFile::exists(marker), "a child of the timed-out command kept running");
    }

    void data_saveNeverRewritesCustomWords()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        writeFile(p.customWordsFile, R"({"a": "one"})");
        Data d(p);
        d.load();
        // The user edits the file while the popup is open...
        writeFile(p.customWordsFile, R"({"a": "one", "b": "two"})");
        d.recordUse("a");
        d.ignore("x");
        d.forget("y");
        QVERIFY(d.save());
        QFile f(p.customWordsFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().contains("\"b\""));
    }

    void data_saveKeepsChangesFromAnotherInstance()
    {
        // Two copies of TextSuggest load the same files; each records its own use.
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        Data first(p), second(p);
        first.load();
        second.load();
        first.recordUse("alpha");
        first.ignore("noise");
        QVERIFY(first.save());
        second.recordUse("beta");
        second.recordUse("alpha");
        QVERIFY(second.save());

        Data check(p);
        check.load();
        QCOMPARE(check.historyCount("alpha"), 2);  // both uses counted
        QCOMPARE(check.historyCount("beta"), 1);
        QVERIFY(check.isIgnored("noise"));          // not lost by the second save
    }

    void data_unsavedChangesSurviveReloadAndCommitPerFile()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        QDir().mkpath(p.configDir);
        Data d(p);
        d.load();
        d.recordUse("alpha");
        d.ignore("noise");

        QVERIFY(QDir().mkpath(p.ignoreFile));  // a directory there: the ignore write fails
        QVERIFY(!d.save());
        d.load();  // a new popup reloads: the queued ignore must not be lost
        QVERIFY(d.isIgnored("noise"));
        QCOMPARE(d.historyCount("alpha"), 1);  // committed once, and not counted again

        QDir(p.ignoreFile).removeRecursively();  // (load() may already have moved it aside)
        QVERIFY(!QFileInfo::exists(p.ignoreFile));
        QVERIFY(d.save());
        Data check(p);
        check.load();
        QCOMPARE(check.historyCount("alpha"), 1);  // the written use was not replayed
        QVERIFY(check.isIgnored("noise"));
    }

    void data_partialCommitKeepsOnlyUnwrittenChanges()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        QDir().mkpath(p.configDir);
        Data d(p);
        d.load();
        d.recordUse("alpha");
        d.ignore("noise");

        testing::failWritesTo(p.ignoreFile);  // history writes, then the ignore write fails
        QString error;
        QVERIFY(!d.save(&error));
        QVERIFY(!error.isEmpty());
        {
            Data disk(p);  // the history write happened before the ignore write failed
            disk.load();
            QCOMPARE(disk.historyCount("alpha"), 1);
        }
        QVERIFY(d.isIgnored("noise"));

        testing::failWritesTo({});
        QVERIFY(d.save());  // retries only the ignore
        Data check(p);
        check.load();
        QCOMPARE(check.historyCount("alpha"), 1);  // the committed use was not replayed
        QVERIFY(check.isIgnored("noise"));
    }

    void data_retriedSaveDoesNotForgetANewerUse()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        QDir().mkpath(p.configDir);
        Data d(p);
        d.load();
        d.forget("alpha");  // not in history: nothing to write, already satisfied
        d.ignore("noise");
        testing::failWritesTo(p.ignoreFile);
        QVERIFY(!d.save());
        testing::failWritesTo({});

        Data other(p);  // another TextSuggest uses "alpha" afterwards
        other.load();
        other.recordUse("alpha");
        QVERIFY(other.save());

        QVERIFY(d.save());  // the retry writes the ignore only
        Data check(p);
        check.load();
        QCOMPARE(check.historyCount("alpha"), 1);  // the newer use survives
        QVERIFY(check.isIgnored("noise"));
    }

    void data_corruptFileFixedByAnotherInstanceIsNotMovedAside()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        writeFile(p.ignoreFile, "{ broken");

        // Another TextSuggest holds the save lock and writes a valid file meanwhile.
        std::promise<void> locked;
        bool otherGotLock = false;
        std::thread other([&] {
            QLockFile lock(p.configDir + "/.save.lock");
            otherGotLock = lock.tryLock(0);
            locked.set_value();
            QThread::msleep(300);
            writeFile(p.ignoreFile, "[\"noise\"]");
        });
        locked.get_future().wait();

        Data d(p);
        d.load();  // reads the broken file, waits for the lock, reads again
        other.join();
        QVERIFY(otherGotLock);
        QVERIFY(d.isIgnored("noise"));
        QVERIFY(d.lastError().isEmpty());
        QVERIFY(QFileInfo::exists(p.ignoreFile));  // still in use, not moved aside
        QCOMPARE(QDir(p.configDir).entryList({"ignore.json.broken-*"}).size(), 0);

        writeFile(p.ignoreFile, "{ broken");  // still corrupt under the lock: moved aside
        Data again(p);
        again.load();
        QVERIFY(!again.lastError().isEmpty());
        QCOMPARE(QDir(p.configDir).entryList({"ignore.json.broken-*"}).size(), 1);
    }

    void data_brokenIgnoreFileDoesNotHoldUpForget()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        writeFile(p.historyFile, "{\"alpha\": 3, \"beta\": 1}");
        Data d(p);
        d.load();
        writeFile(p.ignoreFile, "{ broken");  // after the popup loaded
        d.forget("alpha");
        QString error;
        QVERIFY2(d.save(&error), qPrintable(error));
        QCOMPARE(d.historyCount("beta"), 1);  // in-memory history kept
        Data check(p);
        check.load();
        QCOMPARE(check.historyCount("alpha"), 0);
        QCOMPARE(check.historyCount("beta"), 1);
    }

    void data_saveWaitsForOtherSaverAndKeepsChanges()
    {
        QTemporaryDir tmp;
        const Paths p = pathsIn(tmp.path());
        QDir().mkpath(p.configDir);
        Data d(p);
        d.load();
        d.recordUse("alpha");

        QLockFile other(p.configDir + "/.save.lock");  // another TextSuggest mid-save
        QVERIFY(other.tryLock(0));
        QString error;
        QVERIFY(!d.save(&error));
        QVERIFY(!error.isEmpty());
        other.unlock();

        QVERIFY(d.save());  // the change was kept and is written now
        Data check(p);
        check.load();
        QCOMPARE(check.historyCount("alpha"), 1);
    }

    // ---- desktop backend --------------------------------------------------

    void desktop_typeInvocationsForWtype()
    {
        desktop::Backend b;
        b.session = desktop::Session::Wayland;
        b.typer = desktop::Typer::Wtype;

        const auto steps = desktop::typeInvocations(b, "one\n-two\n");
        QCOMPARE(steps.size(), 4);  // "one", Return, "-two", Return? (last line empty -> skipped)
        QCOMPARE(steps.at(0).program, QStringLiteral("wtype"));
        QCOMPARE(steps.at(0).args, (QStringList{"-"}));  // the text is read from stdin
        QCOMPARE(steps.at(0).input, QByteArray("one"));
        QCOMPARE(steps.at(1).args, (QStringList{"-k", "Return"}));
        QVERIFY(steps.at(1).input.isNull());
        QCOMPARE(steps.at(2).args, (QStringList{"-"}));
        QCOMPARE(steps.at(2).input, QByteArray("-two"));
        QCOMPARE(steps.at(3).args, (QStringList{"-k", "Return"}));
    }

    void desktop_typeInvocationsEdgeCases()
    {
        desktop::Backend none;
        QVERIFY(desktop::typeInvocations(none, "anything").isEmpty());

        desktop::Backend b;
        b.typer = desktop::Typer::Xdotool;
        QVERIFY(desktop::typeInvocations(b, "").isEmpty());

        const auto crlf = desktop::typeInvocations(b, "a\r\nb");
        QCOMPARE(crlf.size(), 3);
        QCOMPARE(crlf.at(0).args, (QStringList{"type", "--clearmodifiers", "--file", "-"}));
        QCOMPARE(crlf.at(0).input, QByteArray("a"));
    }

    void desktop_ydotoolPastesNonAscii()
    {
        desktop::Backend b;
        b.session = desktop::Session::Wayland;
        b.typer = desktop::Typer::Ydotool;
        b.canPaste = true;

        QVERIFY(!desktop::needsPaste(b, "plain ascii\nline two"));
        const auto hello = desktop::typeInvocations(b, "hello").first();
        QVERIFY(hello.args.contains("--escape=0"));  // a literal "\n" in the text stays literal
        QCOMPARE(hello.args.mid(hello.args.size() - 2), (QStringList{"--file", "-"}));
        QCOMPARE(hello.input, QByteArray("hello"));
        QVERIFY(!hello.args.contains("hello"));  // never in argv, where anyone could read it
        const auto plain = desktop::typeInvocations(b, QStringLiteral("a\\nb")).first();
        QCOMPARE(plain.input, QByteArray("a\\nb"));

        // The timeout grows with the text, so long expansions are not cut off.
        const desktop::Invocation shortStep{"ydotool", {"type", "--", "hi"}};
        const desktop::Invocation longStep{"ydotool", {"type", "--file", "-"}, QByteArray(2000, 'a')};
        QVERIFY(desktop::stepTimeoutMs(longStep) > desktop::stepTimeoutMs(shortStep) + 2000 * 20);

        QVERIFY(desktop::needsPaste(b, QStringLiteral("café")));
        const auto steps = desktop::typeInvocations(b, QStringLiteral("café 🙂"));
        QCOMPARE(steps.size(), 2);
        QCOMPARE(steps.at(0).program, QStringLiteral("wl-copy"));
        QCOMPARE(steps.at(0).args, (QStringList{"--type", "text/plain;charset=utf-8"}));
        QCOMPARE(steps.at(0).input, QStringLiteral("café 🙂").toUtf8());
        QCOMPARE(steps.at(1).args, (QStringList{"key", "29:1", "47:1", "47:0", "29:0"}));  // Ctrl+V

        b.canPaste = false;  // no wl-clipboard: refuse instead of typing a mangled prefix
        QVERIFY(desktop::typeInvocations(b, QStringLiteral("café")).isEmpty());

        desktop::Backend wt;
        wt.typer = desktop::Typer::Wtype;
        QVERIFY(!desktop::needsPaste(wt, QStringLiteral("café")));  // wtype handles Unicode itself
    }

    void desktop_parseTyper()
    {
        desktop::Typer t = desktop::Typer::Wtype;
        QVERIFY(desktop::parseTyper("", &t));
        QCOMPARE(t, desktop::Typer::None);
        QVERIFY(desktop::parseTyper("YDOTOOL", &t));
        QCOMPARE(t, desktop::Typer::Ydotool);
        QVERIFY(!desktop::parseTyper("xdg", &t));
    }

    void desktop_selectionCommands()
    {
        desktop::Backend wl;
        wl.session = desktop::Session::Wayland;
        wl.canReadSelection = true;
        QCOMPARE(desktop::readSelectionInvocation(wl).program, QStringLiteral("wl-paste"));
        QVERIFY(desktop::readSelectionInvocation(wl).args.contains("--primary"));

        desktop::Backend x11;
        x11.session = desktop::Session::X11;
        x11.canReadSelection = true;
        QCOMPARE(desktop::readSelectionInvocation(x11).program, QStringLiteral("xclip"));

        desktop::Backend nothing;
        QVERIFY(desktop::readSelectionInvocation(nothing).program.isEmpty());
        QVERIFY(desktop::selectPreviousWordInvocation(nothing).program.isEmpty());
    }

    void desktop_sanitizeSelection()
    {
        QCOMPARE(desktop::sanitizeSelection("  hello  \nsecond"), QStringLiteral("hello"));
        QCOMPARE(desktop::sanitizeSelection("\n\n  \n"), QString());
        QCOMPARE(desktop::sanitizeSelection(QString(500, QLatin1Char('x'))).size(), 200);
    }

    void desktop_layoutsToLanguages()
    {
        QCOMPARE(desktop::languagesForLayouts({"us", "bd", "us", "xx"}),
                 (QStringList{"English", "Bangla"}));
        QVERIFY(desktop::languagesForLayouts({}).isEmpty());
    }

    void desktop_runExecutesFakeWtypeWithExactArguments()
    {
        // A fake wtype on PATH records its argv, which proves the whole path:
        // builder -> QProcess -> program.
        QTemporaryDir tmp;
        const QString log = tmp.path() + "/argv.log";
        writeFile(tmp.path() + "/bin/wtype",
                  ("#!/bin/sh\nfor a in \"$@\"; do printf '%s\\n' \"$a\"; done >> " + log +
                   "\nif [ \"$1\" = - ]; then printf 'stdin:' >> " + log + "; cat >> " + log + "; echo >> " + log + "; fi"
                   "\necho ---- >> " + log + "\n")
                      .toUtf8(),
                  true);

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", (tmp.path() + "/bin:" + oldPath).toUtf8());

        desktop::Backend b;
        b.session = desktop::Session::Wayland;
        b.typer = desktop::Typer::Wtype;
        for (const auto &step : desktop::typeInvocations(b, "hi there\nnext")) {
            QVERIFY(desktop::run(step));
        }
        qputenv("PATH", oldPath);

        QFile f(log);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString recorded = QString::fromUtf8(f.readAll());
        QCOMPARE(recorded, QStringLiteral("-\nstdin:hi there\n----\n-k\nReturn\n----\n-\nstdin:next\n----\n"));
    }

    void desktop_pasteRestoresImageClipboard()
    {
        FakeClipboard cb;
        const QByteArray png("\x89PNG\r\n\x1a\n\0\x01binary", 16);
        cb.set("image/png", png);
        QString error;
        QVERIFY2(desktop::typeText(FakeClipboard::backend(), QStringLiteral("café"), cb.snapshot(), &error), qPrintable(error));
        QVERIFY(cb.read("ydotool.log").contains("key 29:1 47:1 47:0 29:0"));
        QCOMPARE(cb.read("type"), QByteArray("image/png"));
        QCOMPARE(cb.read("data"), png);  // byte for byte, NULs included
    }

    void desktop_pastePrefersTextAndClearsEmptyClipboard()
    {
        {
            FakeClipboard cb;
            cb.set("text/html\ntext/plain;charset=utf-8", "old text");
            QVERIFY(desktop::typeText(FakeClipboard::backend(), QStringLiteral("naïve"), cb.snapshot(), nullptr));
            QCOMPARE(cb.read("type"), QByteArray("text/plain;charset=utf-8"));
            QCOMPARE(cb.read("data"), QByteArray("old text"));
        }
        {
            FakeClipboard cb;  // nothing copied before: nothing left behind after
            QVERIFY(desktop::typeText(FakeClipboard::backend(), QStringLiteral("über"), cb.snapshot(), nullptr));
            QCOMPARE(cb.read("data"), QByteArray("<missing>"));
        }
    }

    void desktop_pasteFailureStillRestoresClipboard()
    {
        FakeClipboard cb;
        cb.set("text/plain", "keep me");
        writeFile(cb.state() + "/ydotool-fails", "");
        QString error;
        QVERIFY(!desktop::typeText(FakeClipboard::backend(), QStringLiteral("café"), cb.snapshot(), &error));
        QVERIFY(error.contains("ydotool failed"));
        QCOMPARE(cb.read("data"), QByteArray("keep me"));
    }

    void desktop_pasteRefusedWhenClipboardStateUnknownOrSecret()
    {
        {
            FakeClipboard cb;  // the popup could not read the clipboard (no focus, say)
            cb.set("text/plain", "unsaved work");
            QString error;
            QVERIFY(!desktop::typeText(FakeClipboard::backend(), QStringLiteral("café"), desktop::SavedClipboard{}, &error));
            QVERIFY(error.contains("Could not read your clipboard"));
            QCOMPARE(cb.read("data"), QByteArray("unsaved work"));
            QCOMPARE(cb.read("ydotool.log"), QByteArray("<missing>"));  // nothing pasted
            QVERIFY(!desktop::snapshotClipboard(nullptr).readable);
        }
        {
            FakeClipboard cb;  // a password manager's secret
            cb.set("text/plain;charset=utf-8\nx-kde-passwordManagerHint", "hunter2");
            QString error;
            QVERIFY(!desktop::typeText(FakeClipboard::backend(), QStringLiteral("café"), cb.snapshot(), &error));
            QVERIFY(error.contains("password"));
            QCOMPARE(cb.read("data"), QByteArray("hunter2"));
            QCOMPARE(cb.read("ydotool.log"), QByteArray("<missing>"));
        }
    }

    void desktop_snapshotReadsBytesFromTheCheckedOffer()
    {
        // One clipboard offer, as QClipboard gives it: the formats checked for the secret
        // mark and the bytes saved must come from this same object, and a marked
        // secret's bytes must not be read at all.
        struct Offer : QMimeData {
            QStringList types;
            mutable QStringList reads;
            QStringList formats() const override { return types; }
            QVariant retrieveData(const QString &type, QMetaType) const override
            {
                reads << type;
                return QByteArray("bytes of " + type.toUtf8());
            }
        };
        Offer plain;
        plain.types = {"text/html", "text/plain;charset=utf-8", "image/png"};
        const desktop::SavedClipboard kept = desktop::snapshotClipboard(&plain);
        QVERIFY(kept.readable && !kept.sensitive && !kept.empty);
        QCOMPARE(kept.type, QStringLiteral("text/plain;charset=utf-8"));
        QCOMPARE(kept.data, QByteArray("bytes of text/plain;charset=utf-8"));
        QCOMPARE(plain.reads, QStringList{"text/plain;charset=utf-8"});

        Offer secret;
        secret.types = {"text/plain;charset=utf-8", "x-kde-passwordManagerHint"};
        const desktop::SavedClipboard refused = desktop::snapshotClipboard(&secret);
        QVERIFY(refused.sensitive);
        QVERIFY(refused.data.isEmpty());
        QVERIFY(secret.reads.isEmpty());  // the password was never read

        Offer none;
        const desktop::SavedClipboard empty = desktop::snapshotClipboard(&none);
        QVERIFY(empty.readable && empty.empty);
    }

    void desktop_restoreKeepsClipboardClearedAfterPaste()
    {
        // Someone clears the clipboard right after our Ctrl+V; wl-paste 2.1 then says
        // "No selection" (2.2: "Nothing is copied"). That newer state is kept.
        for (const QByteArray msg : {QByteArray("No selection\n"), QByteArray("Nothing is copied\n")}) {
            FakeClipboard clip;
            clip.set("text/plain;charset=utf-8", "notes");
            const desktop::SavedClipboard saved = clip.snapshot();
            writeFile(clip.state() + "/empty-message", msg);
            writeFile(clip.state() + "/clear-on-paste", "");
            QString error;
            QVERIFY2(desktop::typeText(FakeClipboard::backend(), QStringLiteral("café"), saved, &error), qPrintable(error));
            QCOMPARE(clip.read("type"), QByteArray("<missing>"));  // still cleared, not "notes"
        }
    }

    void desktop_pasteReportsUnverifiedRestore()
    {
        FakeClipboard clip;
        clip.set("text/plain;charset=utf-8", "notes");
        writeFile(clip.state() + "/probe-fails", "");  // the check after pasting fails
        QString error;
        QVERIFY(!desktop::typeText(FakeClipboard::backend(), QStringLiteral("café"), clip.snapshot(), &error));
        QVERIFY2(error.startsWith("The text was pasted.") && error.contains("Could not check"), qPrintable(error));
        QVERIFY(clip.read("ydotool.log").contains("key"));       // pasted once
        QCOMPARE(clip.read("ydotool.log").count("key"), 1);       // and not repeated
        QCOMPARE(clip.read("data"), QByteArray("café"));          // not overwritten blindly
    }

    void desktop_forcedTyperOnX11()
    {
        FakeClipboard cb;  // provides a fake ydotool on PATH
        const QByteArray wl = qgetenv("WAYLAND_DISPLAY"), dpy = qgetenv("DISPLAY");
        qunsetenv("WAYLAND_DISPLAY");
        qputenv("DISPLAY", ":99");
        const desktop::Backend y = desktop::Backend::detect("ydotool");
        const desktop::Backend w = desktop::Backend::detect("wtype");
        if (wl.isNull()) qunsetenv("WAYLAND_DISPLAY"); else qputenv("WAYLAND_DISPLAY", wl);
        if (dpy.isNull()) qunsetenv("DISPLAY"); else qputenv("DISPLAY", dpy);

        QCOMPARE(y.typer, desktop::Typer::Ydotool);  // honoured, not silently replaced by xdotool
        QCOMPARE(w.typer, desktop::Typer::None);     // refused, with a reason
        QVERIFY(w.note.contains("Wayland"));
        QString error;
        QVERIFY(!desktop::typeText(w, "x", desktop::SavedClipboard{}, &error));
        QCOMPARE(error, w.note);
    }

    // ---- command line -----------------------------------------------------

    void cli_parsesOptions()
    {
        const Command c = parseCommandLine({"--word", "hel", "--language=English", "-l", "Bangla",
                                            "--no-history", "--no-processing", "--stdout"});
        QCOMPARE(c.mode, Command::Mode::Show);
        QCOMPARE(c.options.word, QStringLiteral("hel"));
        QCOMPARE(c.options.languages, (QStringList{"English", "Bangla"}));
        QVERIFY(!c.options.history);
        QVERIFY(!c.options.processing);
        QVERIFY(c.options.printOnly);
    }

    void cli_positionalWordAndModes()
    {
        QCOMPARE(parseCommandLine({"hel"}).options.word, QStringLiteral("hel"));
        QCOMPARE(parseCommandLine({"--daemon"}).mode, Command::Mode::Daemon);
        QCOMPARE(parseCommandLine({"--quit"}).mode, Command::Mode::Quit);
        QCOMPARE(parseCommandLine({"--install-autostart"}).mode, Command::Mode::InstallAutostart);
        QCOMPARE(parseCommandLine({"--help"}).mode, Command::Mode::Help);
        QCOMPARE(parseCommandLine({"--version"}).mode, Command::Mode::Version);
    }

    void cli_typerOption()
    {
        QCOMPARE(parseCommandLine({"--typer", "ydotool"}).options.typer, QStringLiteral("ydotool"));
        QCOMPARE(parseCommandLine({"--typer", "nope"}).mode, Command::Mode::Error);
    }

    void cli_rejectsUnknownOptions()
    {
        const Command c = parseCommandLine({"--definitely-not-an-option"});
        QCOMPARE(c.mode, Command::Mode::Error);
        QVERIFY(!c.text.isEmpty());
    }

    void cli_argsForDaemonCarryEnvTyper()
    {
        // Inserted before "--", so the daemon parses it as an option, not as a word.
        const QStringList forwarded = argsForDaemon({"--", "hello"}, "", "ydotool");
        QCOMPARE(forwarded, (QStringList{"--typer=ydotool", "--", "hello"}));
        const Command c = parseCommandLine(forwarded);
        QCOMPARE(c.options.typer, QStringLiteral("ydotool"));
        QCOMPARE(c.options.word, QStringLiteral("hello"));

        QCOMPARE(argsForDaemon({"--word", "x"}, "", " YDOTOOL "), (QStringList{"--typer=ydotool", "--word", "x"}));

        // "--" as an option's value must stay that value.
        const Command dashWord = parseCommandLine(argsForDaemon({"--word", "--"}, "", "ydotool"));
        QCOMPARE(dashWord.options.word, QStringLiteral("--"));
        QCOMPARE(dashWord.options.typer, QStringLiteral("ydotool"));
        QCOMPARE(argsForDaemon({"--typer", "wtype"}, "wtype", "ydotool"), (QStringList{"--typer", "wtype"}));  // explicit wins
        QCOMPARE(argsForDaemon({"x"}, "", "bogus"), QStringList{"x"});  // invalid: not passed on
        QCOMPARE(argsForDaemon({"x"}, "", ""), QStringList{"x"});
    }

    void cli_desktopExecQuoting()
    {
        QCOMPARE(desktopExecQuote("/usr/bin/textsuggest"), QStringLiteral("\"/usr/bin/textsuggest\""));
        QCOMPARE(desktopExecQuote("/opt/my apps/ts"), QStringLiteral("\"/opt/my apps/ts\""));
        QCOMPARE(desktopExecQuote("/a/100%/ts"), QStringLiteral("\"/a/100%%/ts\""));
        QCOMPARE(desktopExecQuote("/a/$x/ts"), QStringLiteral("\"/a/\\\\$x/ts\""));
        QCOMPARE(desktopExecQuote("/a/\"q\"/ts"), QStringLiteral("\"/a/\\\\\"q\\\\\"/ts\""));
        QCOMPARE(desktopExecQuote("/a/b\\c"), QStringLiteral("\"/a/b\\\\\\\\c\""));
    }

    void cli_autostartHonoursXdgConfigHome()
    {
        QTemporaryDir tmp;
        const QByteArray old = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
        QString error;
        const bool ok = installAutostart("/opt/100% ts/textsuggest", &error);
        const QString path = autostartFilePath();
        if (old.isNull())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", old);

        QVERIFY2(ok, qPrintable(error));
        QCOMPARE(path, tmp.path() + "/autostart/textsuggest.desktop");
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().contains("Exec=\"/opt/100%% ts/textsuggest\" --daemon\n"));
    }
};

QTEST_APPLESS_MAIN(TstCore)
#include "tst_core.moc"
