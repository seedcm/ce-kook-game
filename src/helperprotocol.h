#pragma once

#include <QByteArray>
#include <QIODevice>
#include <QString>
#include <QtGlobal>

// The small protocol between kook and kook-helper: a handshake line, then
// length-prefixed frames, so a multi-megabyte scan chunk is one memcpy and not
// a base64 string in JSON. The helper holds the ptrace capability; kook holds
// the scan logic.
namespace HelperProtocol {

constexpr quint32 MaxFrame = 64u * 1024u * 1024u;
constexpr int HandshakeTimeoutMs = 5000;

enum Op : quint8 {
    OpenProcess = 1,
    ReadMemory = 2,
    WriteMemory = 3,
    WriteMany = 4,
    ProcessMaps = 5,
};

enum Status : quint8 { Ok = 0, Failed = 1 };

QByteArray frame(quint8 op, const QByteArray &payload);
bool writeFrame(QIODevice *device, quint8 op, const QByteArray &payload, QString *error);
bool effectiveCapSysPtrace();

// Parses complete frames out of bytes as they arrive. A reader that blocks on
// a device appends what it gets; the helper's event loop appends in readyRead.
class FrameReader {
public:
    void append(const QByteArray &bytes) { m_buffer.append(bytes); }
    bool take(quint8 *op, QByteArray *payload, QString *error);

private:
    QByteArray m_buffer;
};

bool readFrame(QIODevice *device, FrameReader *reader, quint8 *op, QByteArray *payload, QString *error,
               int timeoutMs);

} // namespace HelperProtocol
