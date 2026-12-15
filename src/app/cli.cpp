#include "app/cli.h"

#include "platform/desktop.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace ts {

Command parseCommandLine(const QStringList &args)
{
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral(
        "TextSuggest: universal autocomplete for Wayland (KDE Plasma) and X11.\n"
        "Suggests words for the text selected in the focused window and types the chosen one."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("word"), QStringLiteral("Word to suggest for (optional)."),
                                 QStringLiteral("[word]"));

    parser.addOptions({
        {{QStringLiteral("w"), QStringLiteral("word")},
         QStringLiteral("Suggest for WORD instead of the selected text."), QStringLiteral("word")},
        {QStringLiteral("no-selection"), QStringLiteral("Do not read the selected text.")},
        {QStringLiteral("select-previous-word"),
         QStringLiteral("Select the word before the cursor (Ctrl+Shift+Left) and suggest for it.")},
        {{QStringLiteral("l"), QStringLiteral("language")},
         QStringLiteral("Language to use; repeat for several. Default: English."), QStringLiteral("name")},
        {QStringLiteral("auto-detect-language"),
         QStringLiteral("Use the languages of the KDE keyboard layouts (kxkbrc).")},
        {QStringLiteral("no-history"), QStringLiteral("Do not record usage or rank by it.")},
        {QStringLiteral("custom-words-only"), QStringLiteral("Only suggest custom words.")},
        {QStringLiteral("no-processing"),
         QStringLiteral("Type expansions literally: no '=' math, '$' commands or processors.")},
        {QStringLiteral("typer"),
         QStringLiteral("Typing tool: auto, ydotool (KDE Plasma), wtype (wlroots compositors) or xdotool (X11)."),
         QStringLiteral("tool")},
        {QStringLiteral("system-theme"),
         QStringLiteral("Use your desktop colours instead of the built-in dark theme.")},
        {QStringLiteral("stdout"),QStringLiteral("Print the text instead of typing it (for scripts and tests).")},
        {QStringLiteral("daemon"),
         QStringLiteral("Stay running in the background so later calls appear instantly.")},
        {QStringLiteral("quit"), QStringLiteral("Stop the background daemon.")},
        {QStringLiteral("setup"),
         QStringLiteral("Check and finish the setup: typing tool, its service, autostart and the daemon.")},
        {QStringLiteral("install-autostart"),
         QStringLiteral("Start the daemon at login (writes $XDG_CONFIG_HOME/autostart/textsuggest.desktop).")},
    });

    QStringList full;
    full << QStringLiteral("textsuggest") << args;
    Command cmd;
    if (!parser.parse(full)) {
        cmd.mode = Command::Mode::Error;
        cmd.text = parser.errorText() + QStringLiteral("\n\n") + parser.helpText();
        return cmd;
    }
    if (parser.isSet(QStringLiteral("help"))) {
        cmd.mode = Command::Mode::Help;
        cmd.text = parser.helpText();
        return cmd;
    }
    if (parser.isSet(QStringLiteral("version"))) {
        cmd.mode = Command::Mode::Version;
        cmd.text = QStringLiteral("TextSuggest %1\nLicensed under GPL-3.0-or-later.").arg(
            QStringLiteral(TEXTSUGGEST_VERSION));
        return cmd;
    }

    if (parser.isSet(QStringLiteral("setup"))) {
        cmd.mode = Command::Mode::Setup;
        return cmd;
    }
    if (parser.isSet(QStringLiteral("install-autostart"))) {
        cmd.mode = Command::Mode::InstallAutostart;
        return cmd;
    }
    if (parser.isSet(QStringLiteral("quit"))) {
        cmd.mode = Command::Mode::Quit;
        return cmd;
    }
    if (parser.isSet(QStringLiteral("daemon"))) {
        cmd.mode = Command::Mode::Daemon;
    }

    Options &o = cmd.options;
    const QStringList positional = parser.positionalArguments();
    if (parser.isSet(QStringLiteral("word")))
        o.word = parser.value(QStringLiteral("word")).trimmed();
    else if (!positional.isEmpty())
        o.word = positional.first().trimmed();
    o.useSelection = !parser.isSet(QStringLiteral("no-selection"));
    o.selectPreviousWord = parser.isSet(QStringLiteral("select-previous-word"));
    o.languages = parser.values(QStringLiteral("language"));
    o.autoDetectLanguage = parser.isSet(QStringLiteral("auto-detect-language"));
    o.history = !parser.isSet(QStringLiteral("no-history"));
    o.customOnly = parser.isSet(QStringLiteral("custom-words-only"));
    o.processing = !parser.isSet(QStringLiteral("no-processing"));
    o.printOnly = parser.isSet(QStringLiteral("stdout"));
    o.systemTheme = parser.isSet(QStringLiteral("system-theme"));
    o.typer = parser.value(QStringLiteral("typer"));
    desktop::Typer ignored;
    if (!desktop::parseTyper(o.typer, &ignored)) {
        cmd.mode = Command::Mode::Error;
        cmd.text = QStringLiteral("Unknown --typer '%1': use auto, ydotool, wtype or xdotool.").arg(o.typer);
    }
    return cmd;
}

QStringList argsForDaemon(const QStringList &args, const QString &explicitTyper, const QString &envTyper)
{
    desktop::Typer parsed;
    if (!explicitTyper.isEmpty() || envTyper.trimmed().isEmpty() || !desktop::parseTyper(envTyper, &parsed))
        return args;
    // First, not before "--": "--" may itself be an option's value (--word --).
    QStringList out = args;
    out.prepend(QStringLiteral("--typer=") + envTyper.trimmed().toLower());
    return out;
}

QString desktopExecQuote(const QString &argument)
{
    // Desktop Entry spec, "The Exec key": inside double quotes the characters
    // double quote, backtick, dollar and backslash get a backslash first; the value
    // is then a string, which doubles every backslash once more; and % becomes %%.
    QString quoted;
    for (const QChar c : argument) {
        if (c == QLatin1Char('"') || c == QLatin1Char('`') || c == QLatin1Char('$') || c == QLatin1Char('\\'))
            quoted += QLatin1Char('\\');
        quoted += c;
    }
    quoted.replace(QLatin1String("\\"), QLatin1String("\\\\"));
    quoted.replace(QLatin1String("%"), QLatin1String("%%"));
    return QLatin1Char('"') + quoted + QLatin1Char('"');
}

QString autostartFilePath()
{
    // Honours $XDG_CONFIG_HOME, as the session's autostart reader does.
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           QStringLiteral("/autostart/textsuggest.desktop");
}

bool installAutostart(const QString &executable, QString *error)
{
    auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const QString path = autostartFilePath();
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir))
        return fail(QStringLiteral("cannot create %1").arg(dir));

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return fail(QStringLiteral("cannot write %1: %2").arg(path, file.errorString()));
    file.write(QStringLiteral(
                   "[Desktop Entry]\n"
                   "Type=Application\n"
                   "Name=TextSuggest\n"
                   "Comment=Universal autocomplete (background daemon)\n"
                   "Exec=%1 --daemon\n"
                   "NoDisplay=true\n"
                   "X-KDE-autostart-after=panel\n")
                   .arg(desktopExecQuote(executable))
                   .toUtf8());
    if (!file.commit())
        return fail(QStringLiteral("cannot write %1: %2").arg(path, file.errorString()));
    return true;
}

} // namespace ts
