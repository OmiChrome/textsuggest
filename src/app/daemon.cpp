#include "app/daemon.h"

#include "app/cli.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QStandardPaths>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>

#include <unistd.h>

namespace ts {
namespace {

// A full path inside the per-user runtime dir ($XDG_RUNTIME_DIR, mode 0700, owned by us).
// A bare name would resolve under the shared /tmp, where another user could bind it first
// and receive the words we send. Empty when no private runtime dir is available.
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
    return dir + QStringLiteral("/textsuggest.sock");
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

bool Daemon::listen()
{
    if (serverName().isEmpty())
        return false;
    // Check first: with UserAccessOption, Qt binds in a private directory and then
    // renames the socket into place, which would silently replace a live daemon.
    if (isRunning())
        return false;
    // Nothing accepted a connection, so any socket file is left over from a crash.
    QLocalServer::removeServer(serverName());
    return m_server.listen(serverName());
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
        m_launcher->show(cmd.options);
        break;
    case Command::Mode::Quit:
        QCoreApplication::quit();
        break;
    default:
        break;
    }
}

} // namespace ts
