#pragma once

#include <QElapsedTimer>
#include <QMetaType>
#include <QObject>
#include <QTimer>
#include <QVector>

#include <atomic>
#include <memory>

#include "helperclient.h"
#include "localmemory.h"
#include "scanner.h"

struct FreezeWrite {
    quint64 address = 0;
    ValueType type = ValueType::Int32;
    quint64 value = 0;
};

// Owns every blocking memory operation, on its own thread: attaching, the
// scan itself, the freeze loop, and the helper process. The GUI only sees
// finished results and progress.
class ScanWorker : public QObject {
    Q_OBJECT

public:
    explicit ScanWorker(QObject *parent = nullptr);
    ~ScanWorker() override;

    static void registerTypes();
    // Called from the GUI thread while a scan may be running.
    void requestStop() { m_cancel = true; }

public slots:
    void start();
    void openProcess(qint64 pid);
    void closeProcess();
    void firstScan(int type, int alignment, int scope, const QString &module, bool unknown, quint64 value);
    void nextScan(int comparison, quint64 operand);
    void cancelScan();
    void refreshValues();
    void setFrozen(const QVector<FreezeWrite> &entries);
    void readMemory(quint64 address, int size);
    void writeMemory(quint64 address, const QByteArray &data);
    void checkAccess();
    void setAutoRefresh(bool enabled);
    void shutdown();

signals:
    void helperStatus(bool found, bool privileged, const QString &path, const QString &error);
    void processOpened(qint64 pid, const QString &name, const QVector<MemoryRegion> &regions, bool viaHelper);
    void processOpenFailed(const QString &message, bool needsHelper, const QString &helperPath);
    void processClosed();
    void scanProgress(qint64 done, qint64 total);
    void scanFinished(ScanSnapshot snapshot, bool truncated, bool cancelled, qint64 elapsedMs,
                      const QString &note);
    void scanFailed(const QString &message);
    void valuesRefreshed(const QVector<quint64> &values);
    void freezeFailed(const QString &message);
    void memoryRead(quint64 address, const QByteArray &data, const QString &error);
    void memoryWritten(bool ok, const QString &error);

private:
    bool restartHelper();
    bool ensureHelper();
    MemoryAccess *access() const;
    QVector<MemoryRegion> filteredRegions(int scope, const QString &module) const;
    bool progress(qint64 done, qint64 total);
    void tickFreeze();
    void updateRefreshTimer();
    QByteArray valueBytes(ValueType type, quint64 value) const;

    std::unique_ptr<LocalMemoryAccess> m_local;
    std::unique_ptr<HelperClient> m_helper;
    MemoryAccess *m_active = nullptr;
    bool m_usingHelper = false;
    bool m_helperFound = false;
    bool m_helperPrivileged = false;
    QString m_helperPath;
    QString m_helperError;
    bool m_helperAttempted = false;

    qint64 m_pid = -1;
    QString m_name;
    QVector<MemoryRegion> m_regions;
    QVector<ScanResult> m_results;
    ValueType m_resultType = ValueType::Int32;

    std::atomic_bool m_cancel;
    bool m_scanning = false;
    QElapsedTimer m_progressTimer;
    QElapsedTimer m_scanTimer;
    QTimer *m_freezeTimer = nullptr;
    QTimer *m_refreshTimer = nullptr;
    QVector<FreezeWrite> m_frozen;
    QString m_lastFreezeError;
    bool m_autoRefresh = true;
    // The GUI applying a refresh by index needs the rows not to have changed.
    quint64 m_generation = 0;
};

Q_DECLARE_METATYPE(FreezeWrite)
Q_DECLARE_METATYPE(QVector<FreezeWrite>)