#include "app/daemon.h"

#include "app/cli.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QStandardPaths>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QThread>

#include <unistd.h>

namespace ts {
namespace {

// A full path inside the per-user runtime dir ($XDG_RUNTIME_DIR, mode 0700, owned by us).
// A bare name would resolve under the shared /tmp, where another user could bind it first
// and receive the words we send. The display is part of the name, so two desktop sessions
// of the same user each get their own daemon. Empty when no private runtime dir exists.
QString serverName()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty())
        return {};
    const QFileInfo info(dir);
    if (!info.isDir() || info.ownerId() != ::getuid() ||
        (info.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup |
                               QFile::ReadOther | QFile::WriteOther | QFile::ExeOther)))
        return {};

    QString display = qEnvironmentVariable("WAYLAND_DISPLAY");
    if (display.isEmpty())
        display = QStringLiteral("x11") + qEnvironmentVariable("DISPLAY");
    // A readable prefix plus a hash of the exact display string: two displays whose
    // names sanitize or truncate to the same text still get different sockets.
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(display.toUtf8(), QCryptographicHash::Sha256).toHex().left(12));
    QString readable = display;
    for (QChar &c : readable) {
        if (!c.isLetterOrNumber() && c != QLatin1Char('-') && c != QLatin1Char('.'))
            c = QLatin1Char('_');
    }
    return dir + QStringLiteral("/textsuggest-") + readable.left(24) + QLatin1Char('-') + hash + QStringLiteral(".sock");
}

} // namespace

Daemon::Daemon(Launcher *launcher, QObject *parent) : QObject(parent), m_launcher(launcher)
{
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        QLocalSocket *socket = m_server.nextPendingConnection();
        if (!socket)
            return;
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
            while (socket->canReadLine())
                handleLine(socket->readLine());
        });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    });
}

Daemon::ListenResult Daemon::listen(QString *error)
{
    const QString name = serverName();
    if (name.isEmpty()) {
        if (error)
            *error = QStringLiteral("no private runtime directory ($XDG_RUNTIME_DIR) for the socket");
        return ListenResult::Failed;
    }

    // The lock serializes startup: probing, removing a stale socket and publishing ours
    // happen while we own it, so two daemons starting at once cannot both win. It is held
    // for the daemon's lifetime; a crashed holder's lock is detected as stale by PID.
    m_lock = std::make_unique<QLockFile>(name + QStringLiteral(".lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        if (m_lock->error() == QLockFile::LockFailedError)
            return ListenResult::AlreadyRunning;
        if (error)
            *error = QStringLiteral("cannot create %1.lock").arg(name);
        return ListenResult::Failed;
    }

    QLocalServer::removeServer(name);  // we hold the lock, so any socket file is stale
    if (!m_server.listen(name)) {
        if (error)
            *error = m_server.errorString();
        return ListenResult::Failed;
    }
    return ListenResult::Listening;
}

bool Daemon::isRunning()
{
    if (serverName().isEmpty())
        return false;
    QLocalSocket socket;
    socket.connectToServer(serverName());
    return socket.waitForConnected(300);
}

bool Daemon::forward(const QStringList &args)
{
    if (serverName().isEmpty())
        return false;
    QLocalSocket socket;
    socket.connectToServer(serverName());
    if (!socket.waitForConnected(300))
        return false;

    QJsonArray array;
    for (const QString &arg : args)
        array.append(arg);
    const QByteArray message = QJsonDocument(array).toJson(QJsonDocument::Compact) + '\n';
    if (socket.write(message) != message.size())
        return false;
    // The daemon may act (or quit) and close the connection as soon as it has the line,
    // so success means "everything was handed over", not "the peer is still there".
    while (socket.bytesToWrite() > 0) {
        if (!socket.waitForBytesWritten(1000))
            return false;
    }
    socket.disconnectFromServer();
    return true;
}

void Daemon::handleLine(const QByteArray &line)
{
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed());
    if (!doc.isArray())
        return;

    QStringList args;
    for (const QJsonValue &v : doc.array()) {
        if (v.isString())
            args << v.toString();
    }

    const Command cmd = parseCommandLine(args);
    switch (cmd.mode) {
    case Command::Mode::Show:
        // --stdout runs in the caller's own process (main never forwards it); a socket
        // request carrying it must not make the daemon expand text with no popup.
        if (cmd.options.printOnly)
            break;
        // Text accepted from the previous popup is about to be typed into the window
        // that had focus; a new popup now would steal it.
        if (!m_launcher->busy())
            m_launcher->show(cmd.options);
        break;
    case Command::Mode::Quit:
        // Accepted text still waiting to be typed would be lost: finish it first.
        if (m_launcher->busy())
            connect(m_launcher, &Launcher::done, qApp, &QCoreApplication::quit, Qt::SingleShotConnection);
        else
            QCoreApplication::quit();
        break;
    default:
        break;
    }
}

} // namespace ts

namespace ts {

bool Daemon::stop()
{
    if (!forward({QStringLiteral("--quit")}))
        return false;
    for (int i = 0; i < 60; ++i) {  // up to 3 s for it to exit and release the socket
        if (!isRunning())
            return true;
        QThread::msleep(50);
    }
    return false;
}

} // namespace ts
