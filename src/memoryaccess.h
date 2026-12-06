#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include "memorymap.h"

struct WriteRequest {
    quint64 address = 0;
    QByteArray data;
};

// Reads and writes another process's memory. The local implementation needs
// ptrace permission (the process is a descendant, or kook runs privileged);
// the helper gets that permission from a file capability.
class MemoryAccess {
public:
    virtual ~MemoryAccess() = default;

    virtual bool open(qint64 pid, QString *error) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    virtual qint64 pid() const = 0;

    virtual QVector<MemoryRegion> maps(QString *error) = 0;
    virtual QByteArray read(quint64 address, int size, QString *error) = 0;
    virtual bool write(quint64 address, const QByteArray &data, QString *error) = 0;
    virtual bool writeMany(const QVector<WriteRequest> &writes, QString *error);
};
