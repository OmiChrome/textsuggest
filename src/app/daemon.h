#pragma once

#include "app/launcher.h"

#include <QLocalServer>
#include <QLockFile>

#include <memory>
#include <QObject>

namespace ts {

// Keeps the app resident so a shortcut shows the popup without starting Qt.
// Clients send their own argument list over a per-user local socket, and
// the daemon handles them exactly as if they had been started directly.
class Daemon : public QObject {
    Q_OBJECT

public:
    explicit Daemon(Launcher *launcher, QObject *parent = nullptr);

    enum class ListenResult { Listening, AlreadyRunning, Failed };
    QString socketPath() const { return m_server.fullServerName(); }
    ListenResult listen(QString *error);

    // Sends `args` to a running daemon. False if none is running.
    static bool forward(const QStringList &args);
    // Asks the daemon to quit and waits until it has. False if none answered or it did not exit.
    static bool stop();
    static bool isRunning();

private:
    void handleLine(const QByteArray &line);

    Launcher *m_launcher;
    // Declared before m_server so it is destroyed after it: the lock must be held until
    // the server has closed and removed its socket, or a new daemon could take the
    // name in between and then lose its fresh socket to our cleanup.
    std::unique_ptr<QLockFile> m_lock;
    QLocalServer m_server;
};

} // namespace ts
