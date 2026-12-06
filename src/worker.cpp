#include "worker.h"

#include <QCoreApplication>
#include <QFile>
#include <QMetaObject>
#include <QThread>

#include <algorithm>
#include <cstring>

namespace {

QString processName(qint64 pid) {
    QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
    if (comm.open(QIODevice::ReadOnly)) {
        const QString name = QString::fromUtf8(comm.readAll()).trimmed();
        if (!name.isEmpty())
            return name;
    }
    return QStringLiteral("PID %1").arg(pid);
}

} // namespace

ScanWorker::ScanWorker(QObject *parent) : QObject(parent) {}

ScanWorker::~ScanWorker() = default;

void ScanWorker::registerTypes() {
    qRegisterMetaType<MemoryRegion>("MemoryRegion");
    qRegisterMetaType<QVector<MemoryRegion>>("QVector<MemoryRegion>");
    qRegisterMetaType<ScanSnapshot>("ScanSnapshot");
    qRegisterMetaType<QVector<quint64>>("QVector<quint64>");
    qRegisterMetaType<FreezeWrite>("FreezeWrite");
    qRegisterMetaType<QVector<FreezeWrite>>("QVector<FreezeWrite>");
}

void ScanWorker::start() {
    // Created here, on the worker thread, so they belong to it. A QTimer made
    // in the constructor would stay on the GUI thread and refuse to start.
    m_freezeTimer = new QTimer(this);
    m_freezeTimer->setInterval(60);
    connect(m_freezeTimer, &QTimer::timeout, this, &ScanWorker::tickFreeze);
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setInterval(1500);
    connect(m_refreshTimer, &QTimer::timeout, this, &ScanWorker::refreshValues);
    registerTypes();
    m_local = std::make_unique<LocalMemoryAccess>();
    m_helper = std::make_unique<HelperClient>();
    if (qEnvironmentVariableIsSet("KOOK_DISABLE_HELPER")) {
        m_helperError = QStringLiteral("The helper is disabled.");
        emit helperStatus(false, false, {}, m_helperError);
        return;
    }
    restartHelper();
}

bool ScanWorker::restartHelper() {
    m_helperAttempted = true;
    m_helperFound = false;
    m_helperPrivileged = false;
    m_helperError.clear();
    m_helperPath = m_helper->helperPath();
    QString error;
    if (!m_helper->start(&error)) {
        m_helperError = error;
        m_helperPath = m_helper->helperPath();
        emit helperStatus(false, false, m_helperPath, m_helperError);
        return false;
    }
    m_helperFound = true;
    m_helperPath = m_helper->helperPath();
    m_helperPrivileged = m_helper->isPrivileged();
    if (!m_helperPrivileged)
        m_helperError = tr("kook-helper is running without CAP_SYS_PTRACE.");
    emit helperStatus(m_helperFound, m_helperPrivileged, m_helperPath, m_helperError);
    return m_helperPrivileged;
}

bool ScanWorker::ensureHelper() {
    if (m_helper && m_helperFound && m_helper->isStarted())
        return m_helperPrivileged;
    if (qEnvironmentVariableIsSet("KOOK_DISABLE_HELPER"))
        return false;
    return restartHelper();
}

MemoryAccess *ScanWorker::access() const {
    return m_active;
}

void ScanWorker::openProcess(qint64 pid) {
    if (m_scanning) {
        emit processOpenFailed(QStringLiteral("A scan is running. Wait for it to finish."), false, m_helperPath);
        return;
    }
    closeProcess();
    if (pid <= 0) {
        emit processOpenFailed(QStringLiteral("Not a valid process id."), false, m_helperPath);
        return;
    }
    const QString name = processName(pid);
    QString localError;
    bool viaHelper = false;
    if (!m_local)
        m_local = std::make_unique<LocalMemoryAccess>();
    if (m_local->open(pid, &localError)) {
        m_active = m_local.get();
    } else {
        const bool helperReady = ensureHelper() && m_helper;
        QString helperError;
        if (helperReady && m_helper->open(pid, &helperError)) {
            m_active = m_helper.get();
            viaHelper = true;
        } else {
            QString message = QStringLiteral("Kook cannot read %1 (PID %2): %3").arg(name).arg(pid).arg(localError);
            if (helperReady)
                message += QStringLiteral("\nThe helper could not either: %1").arg(helperError);
            else if (!m_helperPath.isEmpty())
                message += QStringLiteral("\nFull access needs the kook-helper setup.");
            emit processOpenFailed(message, true, m_helperPath);
            return;
        }
    }
    QString mapsError;
    QVector<MemoryRegion> regions = m_active->maps(&mapsError);
    if (regions.isEmpty()) {
        m_active->close();
        m_active = nullptr;
        emit processOpenFailed(QStringLiteral("Kook cannot read %1's memory map: %2").arg(name, mapsError), true,
                               m_helperPath);
        return;
    }
    m_pid = pid;
    m_name = name;
    m_regions = regions;
    m_usingHelper = viaHelper;
    m_results.clear();
    ++m_generation;
    emit processOpened(pid, name, regions, viaHelper);
}

void ScanWorker::closeProcess() {
    m_cancel = true;
    if (m_local)
        m_local->close();
    if (m_helper)
        m_helper->close();
    m_active = nullptr;
    m_usingHelper = false;
    m_pid = -1;
    m_name.clear();
    m_regions.clear();
    m_results.clear();
    ++m_generation;
    m_frozen.clear();
    if (m_freezeTimer)
        m_freezeTimer->stop();
    if (m_refreshTimer)
        m_refreshTimer->stop();
    emit processClosed();
}

QVector<MemoryRegion> ScanWorker::filteredRegions(int scope, const QString &module) const {
    QVector<MemoryRegion> regions;
    for (const MemoryRegion &region : m_regions) {
        if (regionInScope(region, static_cast<ScanScope>(scope), module))
            regions.append(region);
    }
    return regions;
}

bool ScanWorker::progress(qint64 done, qint64 total) {
    if (m_cancel.load())
        return false;
    if (!m_progressTimer.isValid() || m_progressTimer.elapsed() >= 60) {
        emit scanProgress(done, total);
        m_progressTimer.restart();
    }
    return true;
}

void ScanWorker::firstScan(int type, int alignment, int scope, const QString &module, bool unknown,
                           quint64 value) {
    if (m_scanning)
        return;
    if (!m_active || m_pid <= 0) {
        emit scanFailed(QStringLiteral("Choose a process first."));
        return;
    }
    const ValueType valueType = static_cast<ValueType>(std::clamp(type, 0, kValueTypeCount - 1));
    const QVector<MemoryRegion> regions = filteredRegions(scope, module);
    if (regions.isEmpty()) {
        emit scanFailed(QStringLiteral("There is no memory to scan in that scope."));
        return;
    }
    FirstScanOptions options;
    options.type = valueType;
    options.alignment = std::clamp(alignment, 1, 8);
    options.unknown = unknown;
    options.value = value;
    m_scanning = true;
    m_cancel = false;
    m_scanTimer.start();
    m_progressTimer.start();
    ScanStats stats;
    QString error;
    const QVector<ScanResult> results =
        Scanner::firstScan(m_active, regions, options, &stats,
                           [this](qint64 done, qint64 total) { return progress(done, total); }, &error);
    m_resultType = valueType;
    m_scanning = false;
    if (!m_frozen.isEmpty() && m_freezeTimer)
        m_freezeTimer->start();
    if (stats.cancelled) {
        emit scanFinished({}, stats.truncated, true, stats.elapsedMs, {});
        return;
    }
    if (results.isEmpty() && !stats.lastError.isEmpty() && stats.bytesRead == 0) {
        emit scanFailed(QStringLiteral("The scan could not read memory: %1").arg(stats.lastError));
        return;
    }
    m_results = results;
    ++m_generation;
    emit scanFinished({valueType, results}, stats.truncated, false, stats.elapsedMs, stats.lastError);
    updateRefreshTimer();
}

void ScanWorker::nextScan(int comparison, quint64 operand) {
    if (m_scanning)
        return;
    if (!m_active || m_pid <= 0 || m_results.isEmpty()) {
        emit scanFailed(QStringLiteral("There are no results to scan again."));
        return;
    }
    m_scanning = true;
    m_cancel = false;
    m_scanTimer.start();
    m_progressTimer.start();
    if (m_refreshTimer)
        m_refreshTimer->stop();
    NextScanOptions options;
    options.comparison = static_cast<ScanComparison>(std::clamp(comparison, 0, 6));
    options.operand = operand;
    ScanStats stats;
    QString error;
    const QVector<ScanResult> results =
        Scanner::nextScan(m_active, m_regions, m_results, m_resultType, options, &stats,
                          [this](qint64 done, qint64 total) { return progress(done, total); }, &error);
    m_scanning = false;
    if (stats.cancelled) {
        emit scanFinished({}, stats.truncated, true, stats.elapsedMs, {});
        updateRefreshTimer();
        return;
    }
    m_results = results;
    ++m_generation;
    emit scanFinished({m_resultType, results}, false, false, stats.elapsedMs, stats.lastError);
    updateRefreshTimer();
}

void ScanWorker::cancelScan() {
    m_cancel = true;
}

void ScanWorker::refreshValues() {
    if (m_scanning || !m_active || m_results.isEmpty())
        return;
    // A refresh is manual through the helper, and automatic only for direct
    // access; either way it reads each page once instead of each address, so a
    // dense result list costs a few requests, not thousands.
    const int size = valueSize(m_resultType);
    if (m_results.size() > 5000) {
        if (m_refreshTimer)
            m_refreshTimer->stop();
        return;
    }
    QVector<quint64> values;
    values.reserve(m_results.size());
    for (qsizetype i = 0; i < m_results.size();) {
        const quint64 page = m_results.at(i).address & ~quint64(4095);
        qsizetype end = i + 1;
        while (end < m_results.size() && (m_results.at(end).address & ~quint64(4095)) == page)
            ++end;

        quint64 start = page;
        quint64 finish = page + 4096;
        auto region = std::upper_bound(m_regions.begin(), m_regions.end(), m_results.at(i).address,
                                       [](quint64 address, const MemoryRegion &candidate) {
                                           return address < candidate.start;
                                       });
        if (region != m_regions.begin()) {
            --region;
            if (m_results.at(i).address >= region->start && m_results.at(i).address < region->end) {
                start = std::max(page, region->start);
                finish = std::min(page + 4096, region->end);
            }
        }
        QString error;
        const QByteArray data = finish > start ? m_active->read(start, int(finish - start), &error) : QByteArray();
        for (qsizetype k = i; k < end; ++k) {
            const ScanResult &result = m_results.at(k);
            quint64 value = result.value;
            const qint64 offset = qint64(result.address - start);
            if (!data.isEmpty() && offset >= 0 && offset + size <= data.size()) {
                value = 0;
                std::memcpy(&value, data.constData() + offset, size_t(size));
            } else {
                QString readError;
                const QByteArray one = m_active->read(result.address, size, &readError);
                if (one.size() >= size) {
                    value = 0;
                    std::memcpy(&value, one.constData(), size_t(size));
                }
            }
            values.append(value);
        }
        i = end;
    }
    emit valuesRefreshed(values);
}

void ScanWorker::setFrozen(const QVector<FreezeWrite> &entries) {
    m_frozen = entries;
    m_lastFreezeError.clear();
    if (m_frozen.isEmpty() || !m_active || m_pid <= 0 || !m_freezeTimer) {
        if (m_freezeTimer)
            m_freezeTimer->stop();
    } else {
        m_freezeTimer->start();
    }
}

QByteArray ScanWorker::valueBytes(ValueType type, quint64 value) const {
    QByteArray data(valueSize(type), Qt::Uninitialized);
    std::memcpy(data.data(), &value, size_t(valueSize(type)));
    return data;
}

void ScanWorker::tickFreeze() {
    if (!m_active || m_pid <= 0 || m_frozen.isEmpty()) {
        if (m_freezeTimer)
            m_freezeTimer->stop();
        return;
    }
    QVector<WriteRequest> writes;
    writes.reserve(m_frozen.size());
    for (const FreezeWrite &entry : m_frozen)
        writes.append({entry.address, valueBytes(entry.type, entry.value)});
    QString error;
    if (!m_active->writeMany(writes, &error)) {
        if (error != m_lastFreezeError) {
            m_lastFreezeError = error;
            emit freezeFailed(error);
        }
    } else {
        m_lastFreezeError.clear();
    }
}

void ScanWorker::readMemory(quint64 address, int size) {
    if (!m_active || m_pid <= 0) {
        emit memoryRead(address, {}, QStringLiteral("Choose a process first."));
        return;
    }
    if (size <= 0 || size > 64 * 1024) {
        emit memoryRead(address, {}, QStringLiteral("The read size is not valid."));
        return;
    }
    QString error;
    QByteArray data = m_active->read(address, size, &error);
    if (data.isEmpty() && error.isEmpty())
        error = QStringLiteral("That address is not readable.");
    emit memoryRead(address, data, data.isEmpty() ? error : QString());
}

void ScanWorker::writeMemory(quint64 address, const QByteArray &data) {
    if (!m_active || m_pid <= 0) {
        emit memoryWritten(false, QStringLiteral("Choose a process first."));
        return;
    }
    QString error;
    emit memoryWritten(m_active->write(address, data, &error), error);
}

void ScanWorker::updateRefreshTimer() {
    if (!m_refreshTimer)
        return;
    if (m_autoRefresh && !m_usingHelper && !m_results.isEmpty() && m_results.size() <= 5000)
        m_refreshTimer->start();
    else
        m_refreshTimer->stop();
}

void ScanWorker::setAutoRefresh(bool enabled) {
    m_autoRefresh = enabled;
    updateRefreshTimer();
}

void ScanWorker::checkAccess() {
    // Restarting the helper breaks its open process, so only do it when nothing
    // is attached; the UI disables the button then too.
    if (m_scanning || m_pid > 0)
        return;
    m_helper.reset();
    m_helper = std::make_unique<HelperClient>();
    restartHelper();
}

void ScanWorker::shutdown() {
    m_cancel = true;
    if (m_freezeTimer) {
        m_freezeTimer->stop();
        delete m_freezeTimer;
        m_freezeTimer = nullptr;
    }
    if (m_refreshTimer) {
        m_refreshTimer->stop();
        delete m_refreshTimer;
        m_refreshTimer = nullptr;
    }
    if (m_local)
        m_local->close();
    m_active = nullptr;
    m_helper.reset();
}