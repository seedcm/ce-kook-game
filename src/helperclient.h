#pragma once

#include <QLocalSocket>
#include <QProcess>
#include <QString>
#include <QVector>

#include "helperprotocol.h"
#include "memoryaccess.h"

// Starts kook-helper, hands it the socket path and nonce, then uses its
// capability. Everything is blocking: the client lives on the scan worker's
// thread, which keeps a request in step with its answer.
class HelperClient : public MemoryAccess {
public:
    HelperClient() = default;
    ~HelperClient() override;

    bool start(QString *error);
    bool isStarted() const { return m_started; }
    bool isPrivileged() const { return m_privileged; }
    QString helperPath() const { return m_helperPath; }
    QString startupError() const { return m_startupError; }

    bool open(qint64 pid, QString *error) override;
    void close() override;
    bool isOpen() const override { return m_pid > 0; }
    qint64 pid() const override { return m_pid; }

    QVector<MemoryRegion> maps(QString *error) override;
    QByteArray read(quint64 address, int size, QString *error) override;
    bool write(quint64 address, const QByteArray &data, QString *error) override;
    bool writeMany(const QVector<WriteRequest> &writes, QString *error) override;

private:
    QString findHelper() const;
    bool handshake(QString *error);
    bool request(quint8 op, const QByteArray &payload, QByteArray *body, QString *error);
    void stopHelper();

    QProcess m_process;
    QLocalSocket m_socket;
    HelperProtocol::FrameReader m_frames;
    QString m_nonce;
    QString m_socketPath;
    QString m_helperPath;
    QString m_startupError;
    qint64 m_pid = -1;
    bool m_started = false;
    bool m_privileged = false;
};
