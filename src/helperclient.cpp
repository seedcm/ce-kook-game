#include "helperclient.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QThread>

#include <unistd.h>

namespace {

QString randomToken() {
    const quint64 a = QRandomGenerator::system()->generate64();
    const quint64 b = QRandomGenerator::system()->generate64();
    return QStringLiteral("%1%2").arg(a, 16, 16, QLatin1Char('0')).arg(b, 16, 16, QLatin1Char('0'));
}

QByteArray writePayload(quint64 address, const QByteArray &data) {
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << address << data;
    return payload;
}

} // namespace

HelperClient::~HelperClient() {
    stopHelper();
}

void HelperClient::stopHelper() {
    m_started = false;
    m_privileged = false;
    m_pid = -1;
    if (m_socket.state() != QLocalSocket::UnconnectedState) {
        m_socket.disconnectFromServer();
        m_socket.abort();
    }
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    if (!m_socketPath.isEmpty()) {
        QFile::remove(m_socketPath);
        m_socketPath.clear();
    }
}

QString HelperClient::findHelper() const {
    const QString fromEnvironment = qEnvironmentVariable("KOOK_HELPER");
    if (!fromEnvironment.isEmpty() && QFileInfo(fromEnvironment).isExecutable())
        return fromEnvironment;
    const QString beside = QCoreApplication::applicationDirPath() + QStringLiteral("/kook-helper");
    if (QFileInfo(beside).isExecutable())
        return beside;
    return QStandardPaths::findExecutable(QStringLiteral("kook-helper"));
}

bool HelperClient::start(QString *error) {
    if (m_started)
        return true;
    stopHelper();
    m_helperPath = findHelper();
    if (m_helperPath.isEmpty()) {
        m_startupError = QStringLiteral("kook-helper was not found beside kook or in PATH.");
        if (error)
            *error = m_startupError;
        return false;
    }
    m_nonce = randomToken();
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        runtime = QDir::tempPath();
    m_socketPath = runtime + QStringLiteral("/kook-helper-%1-%2.sock")
                                  .arg(QCoreApplication::applicationPid())
                                  .arg(m_nonce.left(12));
    QFile::remove(m_socketPath);

    m_process.setProgram(m_helperPath);
    m_process.setArguments({QStringLiteral("--socket"), m_socketPath, QStringLiteral("--nonce"), m_nonce});
    m_process.start();
    if (!m_process.waitForStarted(5000)) {
        m_startupError = QStringLiteral("Cannot start kook-helper: %1").arg(m_process.errorString());
        if (error)
            *error = m_startupError;
        stopHelper();
        return false;
    }

    // The helper has to link Qt and open the socket; that is quick, but a cold
    // start on a loaded machine can take a moment. Retry rather than sleep a
    // fixed second.
    bool connected = false;
    for (int attempt = 0; attempt < 200 && !connected; ++attempt) {
        if (m_process.state() == QProcess::NotRunning)
            break;
        m_socket.connectToServer(m_socketPath);
        connected = m_socket.waitForConnected(50);
        if (!connected) {
            m_socket.abort();
            QThread::msleep(15);
        }
    }
    if (!connected) {
        const QByteArray diagnost = m_process.readAllStandardError();
        m_startupError = QStringLiteral("Cannot connect to kook-helper: %1").arg(m_socket.errorString());
        if (!diagnost.isEmpty())
            m_startupError += QStringLiteral(" (%1)").arg(QString::fromUtf8(diagnost).trimmed());
        if (error)
            *error = m_startupError;
        stopHelper();
        return false;
    }

    if (!handshake(error)) {
        m_startupError = error ? *error : QStringLiteral("kook-helper did not answer.");
        stopHelper();
        return false;
    }
    m_started = true;
    m_startupError.clear();
    return true;
}

bool HelperClient::handshake(QString *error) {
    const QByteArray hello = "KOOK/1 " + m_nonce.toUtf8() + '\n';
    if (m_socket.write(hello) != hello.size() || !m_socket.waitForBytesWritten(3000)) {
        if (error)
            *error = QStringLiteral("Cannot greet kook-helper.");
        return false;
    }
    QByteArray line;
    qint64 elapsed = 0;
    while (!line.contains('\n')) {
        if (m_socket.bytesAvailable() == 0 && !m_socket.waitForReadyRead(HelperProtocol::HandshakeTimeoutMs)) {
            if (error)
                *error = QStringLiteral("kook-helper did not answer the greeting.");
            return false;
        }
        elapsed += HelperProtocol::HandshakeTimeoutMs;
        if (elapsed > 10000) {
            if (error)
                *error = QStringLiteral("kook-helper did not answer the greeting.");
            return false;
        }
        line += m_socket.readAll();
        if (line.size() > 4096) {
            if (error)
                *error = QStringLiteral("kook-helper sent an unexpected greeting.");
            return false;
        }
    }
    const QByteArray greeting = line.left(line.indexOf('\n')).trimmed();
    if (greeting.startsWith("ERR ")) {
        if (error)
            *error = QString::fromUtf8(greeting.mid(4));
        return false;
    }
    if (!greeting.startsWith("OK ")) {
        if (error)
            *error = QStringLiteral("kook-helper sent an unexpected greeting.");
        return false;
    }
    const QList<QByteArray> parts = greeting.mid(3).split(' ');
    if (parts.size() < 2) {
        if (error)
            *error = QStringLiteral("kook-helper sent an incomplete greeting.");
        return false;
    }
    m_privileged = parts[1] == "1";
    return true;
}

bool HelperClient::request(quint8 op, const QByteArray &payload, QByteArray *body, QString *error) {
    if (!m_started || m_socket.state() != QLocalSocket::ConnectedState) {
        if (error)
            *error = QStringLiteral("kook-helper is not running.");
        return false;
    }
    if (!HelperProtocol::writeFrame(&m_socket, op, payload, error))
        return false;
    quint8 status = 0;
    QByteArray answer;
    if (!HelperProtocol::readFrame(&m_socket, &m_frames, &status, &answer, error, 15000))
        return false;
    if (status != HelperProtocol::Ok) {
        if (error)
            *error = QString::fromUtf8(answer);
        return false;
    }
    if (body)
        *body = answer;
    return true;
}

bool HelperClient::open(qint64 pid, QString *error) {
    m_pid = -1;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << pid;
    if (!request(HelperProtocol::OpenProcess, payload, nullptr, error))
        return false;
    m_pid = pid;
    return true;
}

void HelperClient::close() {
    m_pid = -1;
}

QVector<MemoryRegion> HelperClient::maps(QString *error) {
    QByteArray body;
    if (!request(HelperProtocol::ProcessMaps, {}, &body, error))
        return {};
    return parseMaps(body);
}

QByteArray HelperClient::read(quint64 address, int size, QString *error) {
    if (size <= 0)
        return {};
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << address << quint32(size);
    QByteArray body;
    if (!request(HelperProtocol::ReadMemory, payload, &body, error))
        return {};
    return body;
}

bool HelperClient::write(quint64 address, const QByteArray &data, QString *error) {
    return request(HelperProtocol::WriteMemory, writePayload(address, data), nullptr, error);
}

bool HelperClient::writeMany(const QVector<WriteRequest> &writes, QString *error) {
    if (writes.isEmpty())
        return true;
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << quint32(writes.size());
    for (const WriteRequest &write : writes)
        out << write.address << write.data;
    return request(HelperProtocol::WriteMany, payload, nullptr, error);
}
