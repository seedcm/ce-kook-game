#include "localmemory.h"

#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/uio.h>
#include <unistd.h>

namespace {

QString osError(const QString &action, int code) {
    return QStringLiteral("%1: %2").arg(action, QString::fromLocal8Bit(std::strerror(code)));
}

} // namespace

LocalMemoryAccess::~LocalMemoryAccess() {
    close();
}

void LocalMemoryAccess::close() {
    if (m_readFd >= 0)
        ::close(m_readFd);
    if (m_writeFd >= 0)
        ::close(m_writeFd);
    m_readFd = m_writeFd = -1;
    m_pid = -1;
    m_regions.clear();
}

bool LocalMemoryAccess::open(qint64 pid, QString *error) {
    close();
    if (pid <= 0) {
        if (error)
            *error = QStringLiteral("Not a valid process id.");
        return false;
    }
    if (!QFileInfo::exists(QStringLiteral("/proc/%1").arg(pid))) {
        if (error)
            *error = QStringLiteral("Process %1 is not running.").arg(pid);
        return false;
    }
    m_pid = pid;
    QString mapsError;
    const QByteArray text = mapsText(&mapsError);
    if (text.isEmpty()) {
        close();
        if (error)
            *error = mapsError.isEmpty() ? QStringLiteral("The process has no readable memory.") : mapsError;
        return false;
    }
    m_regions = parseMaps(text);
    if (m_regions.isEmpty()) {
        close();
        if (error)
            *error = QStringLiteral("The process has no readable memory.");
        return false;
    }

    // Read one byte from the first ordinary readable region, so a permission
    // problem is reported now instead of as an empty scan.
    bool found = false;
    for (const MemoryRegion &region : m_regions) {
        if (!region.readable || region.name() == QLatin1String("[vvar]")
            || region.name() == QLatin1String("[vsyscall]"))
            continue;
        QString readError;
        if (!read(region.start, 1, &readError).isEmpty()) {
            found = true;
            break;
        }
        if (readError.contains(QLatin1String("Permission denied"), Qt::CaseInsensitive)) {
            close();
            if (error)
                *error = readError;
            return false;
        }
    }
    if (!found) {
        // A process whose only readable regions are the kernel's special ones.
        // Nothing a trainer can use lives there.
        close();
        if (error)
            *error = QStringLiteral("The process has no memory kook can read.");
        return false;
    }
    return true;
}

QByteArray LocalMemoryAccess::mapsText(QString *error) {
    QFile maps(QStringLiteral("/proc/%1/maps").arg(m_pid));
    if (!maps.open(QIODevice::ReadOnly)) {
        const int code = errno;
        if (error)
            *error = code == EACCES || code == EPERM
                         ? QStringLiteral("Permission denied reading the process's memory map.")
                         : osError(QStringLiteral("Cannot read the process's memory map"), code);
        return {};
    }
    return maps.readAll();
}

QVector<MemoryRegion> LocalMemoryAccess::maps(QString *error) {
    if (m_pid <= 0) {
        if (error)
            *error = QStringLiteral("No process is open.");
        return {};
    }
    QString mapsError;
    const QByteArray text = mapsText(&mapsError);
    if (text.isEmpty()) {
        if (error)
            *error = mapsError;
        return m_regions;
    }
    m_regions = parseMaps(text);
    return m_regions;
}

bool LocalMemoryAccess::openMemFd(bool writing, QString *error) {
    int *fd = writing ? &m_writeFd : &m_readFd;
    if (*fd >= 0)
        return true;
    const QByteArray path = QFile::encodeName(QStringLiteral("/proc/%1/mem").arg(m_pid));
    const int flags = (writing ? O_RDWR : O_RDONLY) | O_CLOEXEC;
    *fd = ::open(path.constData(), flags);
    if (*fd < 0) {
        const int code = errno;
        if (error)
            *error = osError(writing ? QStringLiteral("Cannot open the process for writing")
                                     : QStringLiteral("Cannot read the process's memory"), code);
        return false;
    }
    return true;
}

QByteArray LocalMemoryAccess::read(quint64 address, int size, QString *error) {
    if (m_pid <= 0 || size <= 0) {
        if (error)
            *error = QStringLiteral("No process is open.");
        return {};
    }
    QByteArray data(size, Qt::Uninitialized);
    struct iovec local { data.data(), size_t(size) };
    struct iovec remote { reinterpret_cast<void *>(quintptr(address)), size_t(size) };
    const ssize_t count = ::process_vm_readv(pid_t(m_pid), &local, 1, &remote, 1, 0);
    if (count >= 0)
        return data.left(int(count));

    const int vmError = errno;
    if (openMemFd(false, nullptr)) {
        const ssize_t got = ::pread(m_readFd, data.data(), size_t(size), off_t(address));
        if (got >= 0)
            return data.left(int(got));
    }
    if (error) {
        const int code = errno ? errno : vmError;
        *error = osError(QStringLiteral("Cannot read memory at 0x%1").arg(address, 0, 16), code);
    }
    return {};
}

bool LocalMemoryAccess::write(quint64 address, const QByteArray &data, QString *error) {
    if (m_pid <= 0 || data.isEmpty()) {
        if (error && m_pid <= 0)
            *error = QStringLiteral("No process is open.");
        return m_pid > 0;
    }
    struct iovec local { const_cast<char *>(data.constData()), size_t(data.size()) };
    struct iovec remote { reinterpret_cast<void *>(quintptr(address)), size_t(data.size()) };
    const ssize_t count = ::process_vm_writev(pid_t(m_pid), &local, 1, &remote, 1, 0);
    if (count == data.size())
        return true;

    const int vmError = errno;
    if (openMemFd(true, nullptr)) {
        const ssize_t wrote = ::pwrite(m_writeFd, data.constData(), size_t(data.size()), off_t(address));
        if (wrote == data.size())
            return true;
    }
    if (error) {
        const int code = errno ? errno : vmError;
        *error = osError(QStringLiteral("Cannot write memory at 0x%1").arg(address, 0, 16), code);
    }
    return false;
}
