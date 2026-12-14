#pragma once

#include "app/launcher.h"

#include <QLocalServer>
#include <QObject>

namespace ts {

// Keeps the app resident so a shortcut shows the popup without starting Qt.
// Clients send their own argument list over a per-user local socket, and
// the daemon handles them exactly as if they had been started directly.
class Daemon : public QObject {
    Q_OBJECT

public:
    explicit Daemon(Launcher *launcher, QObject *parent = nullptr);

    // False if another daemon already owns the socket.
    bool listen();

    // Sends `args` to a running daemon. False if none is running.
    static bool forward(const QStringList &args);

private:
    static bool isRunning();
    void handleLine(const QByteArray &line);

    Launcher *m_launcher;
    QLocalServer m_server;
};

} // namespace ts
