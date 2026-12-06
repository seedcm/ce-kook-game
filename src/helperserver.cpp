#include "helperserver.h"

#include <QDataStream>
#include <QFile>
#include <QLocalSocket>
#include <QTimer>

#include <sys/socket.h>
#include <unistd.h>

namespace {

bool processUid(qint64 pid, quint32 *uid, QString *error) {
    QFile status(QStringLiteral("/proc/%1/status").arg(pid));
    if (!status.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Cannot inspect process %1.").arg(pid);
        return false;
    }
    for (const QByteArray &line : status.readAll().split('\n')) {
        if (!line.startsWith("Uid:"))
            continue;
        const QList<QByteArray> fields = line.mid(4).simplified().split(' ');
        if (fields.size() < 2 || !fields[0].toUInt() || !fields[1].toUInt())
            return false;
        if (error)
            *error = {};
        if (uid)
            *uid = fields[0].toUInt();
        if (fields[0] != fields[1])
            return false; // setuid or otherwise special: leave it alone
        return true;
    }
    if (error)
        *error = QStringLiteral("Cannot read process %1's owner.").arg(pid);
    return false;
}

} // namespace

HelperServer::HelperServer(const QString &socketPath, const QString &nonce, QObject *parent)
    : QObject(parent), m_nonce(nonce), m_capable(HelperProtocol::effectiveCapSysPtrace()) {
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    m_socketPath = socketPath;
    m_connectTimeout.setSingleShot(true);
    m_connectTimeout.setInterval(15000);
    connect(&m_connectTimeout, &QTimer::timeout, this, [this] {
        if (!m_authenticated)
            stop();
    });
    connect(&m_server, &QLocalServer::newConnection, this, &HelperServer::acceptConnection);
}

HelperServer::~HelperServer() {
    if (m_client) {
        m_client->disconnect(this);
        m_client->abort();
    }
    m_server.close();
}

bool HelperServer::listen(QString *error) {
    if (!m_server.listen(m_socketPath)) {
        if (error)
            *error = QStringLiteral("Cannot listen on %1: %2").arg(m_server.fullServerName(), m_server.errorString());
        return false;
    }
    m_connectTimeout.start();
    return true;
}

void HelperServer::stop() {
    m_connectTimeout.stop();
    m_server.close();
    if (m_client) {
        m_client->disconnect(this);
        m_client->disconnectFromServer();
    }
    emit finished();
}

void HelperServer::acceptConnection() {
    while (m_server.hasPendingConnections()) {
        QLocalSocket *socket = m_server.nextPendingConnection();
        if (m_client || m_authenticated) {
            socket->disconnectFromServer();
            socket->deleteLater();
            continue;
        }
        // Only a process of this user may command the helper. The socket is
        // already user-only, and this checks the kernel's view of the peer.
        struct ucred credentials {};
        socklen_t length = sizeof credentials;
        if (getsockopt(socket->socketDescriptor(), SOL_SOCKET, SO_PEERCRED, &credentials, &length) != 0
            || credentials.uid != ::getuid()) {
            socket->disconnectFromServer();
            socket->deleteLater();
            continue;
        }
        m_client = socket;
        connect(m_client, &QLocalSocket::readyRead, this, &HelperServer::readClient);
        connect(m_client, &QLocalSocket::disconnected, this, &HelperServer::stop);
        readClient();
    }
}

void HelperServer::readClient() {
    if (!m_client)
        return;
    const QByteArray bytes = m_client->readAll();
    if (!m_authenticated) {
        m_handshake += bytes;
        if (m_handshake.size() > 256) {
            stop();
            return;
        }
        if (!m_handshake.contains('\n'))
            return;
        const int newline = m_handshake.indexOf('\n');
        const QByteArray line = m_handshake.left(newline).trimmed();
        m_handshake.remove(0, newline + 1);
        const QByteArray expected = "KOOK/1 " + m_nonce.toUtf8();
        if (line != expected) {
            stop();
            return;
        }
        m_authenticated = true;
        m_connectTimeout.stop();
        // One client, one session: no one else can connect from here on.
        m_server.close();
        const QByteArray answer = "OK " + QByteArray::number(qint64(::getuid())) + ' '
                                  + (m_capable ? '1' : '0') + '\n';
        m_client->write(answer);
        m_client->flush();
        if (!m_handshake.isEmpty())
            readClient();
        return;
    }
    m_frames.append(bytes);
    forever {
        quint8 op = 0;
        QByteArray payload;
        QString parseError;
        if (!m_frames.take(&op, &payload, &parseError)) {
            if (!parseError.isEmpty()) {
                reply(HelperProtocol::Failed, parseError.toUtf8());
                stop();
            }
            return;
        }
        handleFrame(op, payload);
        if (!m_client)
            return;
    }
}

bool HelperServer::targetBelongsToUser(qint64 pid, QString *error) {
    if (pid <= 0) {
        if (error)
            *error = QStringLiteral("Not a valid process id.");
        return false;
    }
    quint32 uid = 0;
    QString why;
    if (!processUid(pid, &uid, &why)) {
        if (error)
            *error = why.isEmpty() ? QStringLiteral("That process is not available.") : why;
        return false;
    }
    if (uid != ::getuid()) {
        if (error)
            *error = QStringLiteral("That process belongs to another user.");
        return false;
    }
    return true;
}

QByteArray HelperServer::readMaps(qint64 pid, QString *error) {
    QFile maps(QStringLiteral("/proc/%1/maps").arg(pid));
    if (!maps.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Cannot read the process's memory map.");
        return {};
    }
    return maps.readAll();
}

void HelperServer::reply(HelperProtocol::Status status, const QByteArray &body) {
    if (!m_client)
        return;
    QString error;
    if (!HelperProtocol::writeFrame(m_client, quint8(status), body, &error))
        stop();
}

void HelperServer::handleFrame(quint8 op, const QByteArray &payload) {
    QDataStream in(payload);
    in.setVersion(QDataStream::Qt_6_0);
    QString error;
    switch (op) {
    case HelperProtocol::OpenProcess: {
        // This helper exists for the capability. Without it, a same-user read
        // would only work under a looser ptrace scope, and Kook's own local
        // access already covers that case.
        if (!m_capable) {
            reply(HelperProtocol::Failed, "kook-helper has no CAP_SYS_PTRACE.");
            return;
        }
        qint64 pid = -1;
        in >> pid;
        if (in.status() != QDataStream::Ok || !targetBelongsToUser(pid, &error)) {
            reply(HelperProtocol::Failed, error.toUtf8());
            return;
        }
        if (!m_memory.open(pid, &error))
            reply(HelperProtocol::Failed, error.toUtf8());
        else
            reply(HelperProtocol::Ok);
        return;
    }
    case HelperProtocol::ProcessMaps: {
        if (!m_memory.isOpen()) {
            reply(HelperProtocol::Failed, "No process is open.");
            return;
        }
        const QByteArray maps = readMaps(m_memory.pid(), &error);
        if (maps.isEmpty())
            reply(HelperProtocol::Failed, error.toUtf8());
        else
            reply(HelperProtocol::Ok, maps);
        return;
    }
    case HelperProtocol::ReadMemory: {
        quint64 address = 0;
        quint32 size = 0;
        in >> address >> size;
        if (in.status() != QDataStream::Ok || size == 0 || size > 16u * 1024u * 1024u) {
            reply(HelperProtocol::Failed, "Invalid read size.");
            return;
        }
        if (!m_memory.isOpen()) {
            reply(HelperProtocol::Failed, "No process is open.");
            return;
        }
        const QByteArray data = m_memory.read(address, int(size), &error);
        if (data.isEmpty())
            reply(HelperProtocol::Failed, error.toUtf8());
        else
            reply(HelperProtocol::Ok, data);
        return;
    }
    case HelperProtocol::WriteMemory: {
        quint64 address = 0;
        QByteArray data;
        in >> address >> data;
        if (in.status() != QDataStream::Ok || data.isEmpty() || data.size() > 16 * 1024 * 1024) {
            reply(HelperProtocol::Failed, "Invalid write.");
            return;
        }
        if (!m_memory.isOpen()) {
            reply(HelperProtocol::Failed, "No process is open.");
            return;
        }
        reply(m_memory.write(address, data, &error) ? HelperProtocol::Ok : HelperProtocol::Failed,
              error.toUtf8());
        return;
    }
    case HelperProtocol::WriteMany: {
        quint32 count = 0;
        in >> count;
        if (in.status() != QDataStream::Ok || count == 0 || count > 4096) {
            reply(HelperProtocol::Failed, "Invalid write batch.");
            return;
        }
        QVector<WriteRequest> writes;
        writes.reserve(int(count));
        qint64 total = 0;
        for (quint32 i = 0; i < count; ++i) {
            quint64 address = 0;
            QByteArray data;
            in >> address >> data;
            total += data.size();
            if (in.status() != QDataStream::Ok || data.isEmpty() || total > 16 * 1024 * 1024) {
                reply(HelperProtocol::Failed, "Invalid write batch.");
                return;
            }
            writes.append({address, data});
        }
        if (!m_memory.isOpen()) {
            reply(HelperProtocol::Failed, "No process is open.");
            return;
        }
        reply(m_memory.writeMany(writes, &error) ? HelperProtocol::Ok : HelperProtocol::Failed,
              error.toUtf8());
        return;
    }
    default:
        reply(HelperProtocol::Failed, "Unknown request.");
        return;
    }
}