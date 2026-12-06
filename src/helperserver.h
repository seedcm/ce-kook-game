#pragma once

#include <QLocalServer>
#include <QObject>
#include <QTimer>

#include "helperprotocol.h"
#include "localmemory.h"

class QLocalSocket;

// Runs beside kook with CAP_SYS_PTRACE, serving one client for one session. It
// only opens processes of the user who started it, so the capability cannot be
// pointed at another user's or a system process.
class HelperServer : public QObject {
    Q_OBJECT

public:
    HelperServer(const QString &socketPath, const QString &nonce, QObject *parent = nullptr);
    ~HelperServer() override;

    bool listen(QString *error);

signals:
    void finished();

private:
    void acceptConnection();
    void readClient();
    void handshake();
    void handleFrame(quint8 op, const QByteArray &payload);
    void reply(HelperProtocol::Status status, const QByteArray &body = {});
    void stop();

    bool targetBelongsToUser(qint64 pid, QString *error);
    QByteArray readMaps(qint64 pid, QString *error);

    QLocalServer m_server;
    QLocalSocket *m_client = nullptr;
    LocalMemoryAccess m_memory;
    HelperProtocol::FrameReader m_frames;
    QByteArray m_handshake;
    QString m_nonce;
    QString m_socketPath;
    bool m_authenticated = false;
    bool m_capable = false;
    QTimer m_connectTimeout;
};