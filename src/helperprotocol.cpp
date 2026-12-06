#include "helperprotocol.h"

#include <QDataStream>
#include <QFile>
#include <cstring>
#include <QElapsedTimer>
#include <QThread>

namespace HelperProtocol {

QByteArray frame(quint8 op, const QByteArray &payload) {
    const quint32 length = quint32(1 + payload.size());
    QByteArray block;
    block.resize(int(4 + length));
    block[0] = char((length >> 24) & 0xff);
    block[1] = char((length >> 16) & 0xff);
    block[2] = char((length >> 8) & 0xff);
    block[3] = char(length & 0xff);
    block[4] = char(op);
    if (!payload.isEmpty())
        std::memcpy(block.data() + 5, payload.constData(), size_t(payload.size()));
    return block;
}

bool writeFrame(QIODevice *device, quint8 op, const QByteArray &payload, QString *error) {
    if (!device || !device->isOpen()) {
        if (error)
            *error = QStringLiteral("The helper connection is closed.");
        return false;
    }
    const QByteArray block = frame(op, payload);
    if (device->write(block) != block.size()) {
        if (error)
            *error = QStringLiteral("Cannot send to the helper: %1").arg(device->errorString());
        return false;
    }
    if (!device->waitForBytesWritten(5000)) {
        if (error)
            *error = QStringLiteral("The helper did not take the request: %1").arg(device->errorString());
        return false;
    }
    return true;
}

// How a capability looks when it runs without one: read it, rather than
// getting a permission error only after a game is picked.
bool effectiveCapSysPtrace() {
    QFile status(QStringLiteral("/proc/self/status"));
    if (!status.open(QIODevice::ReadOnly))
        return false;
    for (const QByteArray &line : status.readAll().split('\n')) {
        if (!line.startsWith("CapEff:"))
            continue;
        bool ok = false;
        const quint64 caps = line.mid(7).trimmed().toULongLong(&ok, 16);
        return ok && (caps & (1ULL << 19));
    }
    return false;
}

bool FrameReader::take(quint8 *op, QByteArray *payload, QString *error) {
    if (m_buffer.size() < 4)
        return false;
    const quint32 length = (quint32(quint8(m_buffer[0])) << 24) | (quint32(quint8(m_buffer[1])) << 16)
                           | (quint32(quint8(m_buffer[2])) << 8) | quint32(quint8(m_buffer[3]));
    if (length == 0 || length > MaxFrame) {
        if (error)
            *error = QStringLiteral("The helper sent a frame that is too large or empty.");
        m_buffer.clear();
        return false;
    }
    if (quint32(m_buffer.size()) < 4 + length)
        return false;
    if (op)
        *op = quint8(m_buffer[4]);
    if (payload)
        *payload = m_buffer.mid(5, int(length) - 1);
    m_buffer.remove(0, int(4 + length));
    return true;
}

bool readFrame(QIODevice *device, FrameReader *reader, quint8 *op, QByteArray *payload, QString *error,
               int timeoutMs) {
    QElapsedTimer timer;
    timer.start();
    forever {
        QString takeError;
        if (reader->take(op, payload, &takeError))
            return true;
        if (!takeError.isEmpty()) {
            if (error)
                *error = takeError;
            return false;
        }
        const int remaining = timeoutMs - int(timer.elapsed());
        if (remaining <= 0) {
            if (error)
                *error = QStringLiteral("The helper did not answer in time.");
            return false;
        }
        if (!device->waitForReadyRead(remaining)) {
            if (device->bytesAvailable() == 0) {
                if (error)
                    *error = QStringLiteral("The helper stopped answering: %1").arg(device->errorString());
                return false;
            }
        }
        reader->append(device->readAll());
    }
}

} // namespace HelperProtocol
