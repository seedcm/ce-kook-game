#pragma once

#include <QString>
#include <QVector>

#include "memoryaccess.h"

// The process's own access, through process_vm_readv/writev with /proc/pid/mem
// as a fallback. The kernel only allows it when kook is the process's ancestor
// (or runs with CAP_SYS_PTRACE).
class LocalMemoryAccess : public MemoryAccess {
public:
    LocalMemoryAccess() = default;
    ~LocalMemoryAccess() override;

    bool open(qint64 pid, QString *error) override;
    void close() override;
    bool isOpen() const override { return m_pid > 0; }
    qint64 pid() const override { return m_pid; }

    QVector<MemoryRegion> maps(QString *error) override;
    QByteArray read(quint64 address, int size, QString *error) override;
    bool write(quint64 address, const QByteArray &data, QString *error) override;

private:
    QByteArray mapsText(QString *error);
    bool openMemFd(bool writing, QString *error);

    qint64 m_pid = -1;
    QVector<MemoryRegion> m_regions;
    int m_readFd = -1;
    int m_writeFd = -1;
};
