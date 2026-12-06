#pragma once

#include <QElapsedTimer>
#include <QMetaType>
#include <QString>
#include <QVector>
#include <functional>

#include "memoryaccess.h"
#include "values.h"

struct ScanResult {
    quint64 address = 0;
    // The value now, and the value at the previous scan, both as bits.
    quint64 value = 0;
    quint64 previous = 0;
};

struct FirstScanOptions {
    ValueType type = ValueType::Int32;
    int alignment = 4;
    bool unknown = false;
    quint64 value = 0;
    quint64 maxResults = 2000000;
};

enum class ScanComparison : int { Exact = 0, Changed, Unchanged, Increased, Decreased, IncreasedBy, DecreasedBy };

struct NextScanOptions {
    ScanComparison comparison = ScanComparison::Exact;
    quint64 operand = 0;
};

// A finished scan, as one value so the GUI can swap it in atomically.
struct ScanSnapshot {
    ValueType type = ValueType::Int32;
    QVector<ScanResult> results;
};

struct ScanStats {
    qint64 bytesRead = 0;
    qint64 elapsedMs = 0;
    bool truncated = false;
    bool cancelled = false;
    int failedRegions = 0;
    QString lastError;
};

// Walks the regions kook was given, so a scan is the same code for direct
// access and the helper. It does not filter by scope: the caller does, once.
class Scanner {
public:
    // Return false to stop a scan early (a cancel); the partial result is
    // discarded by the caller.
    using Progress = std::function<bool(qint64 done, qint64 total)>;

    static QVector<ScanResult> firstScan(MemoryAccess *access, const QVector<MemoryRegion> &regions,
                                         const FirstScanOptions &options, ScanStats *stats,
                                         const Progress &progress, QString *error);
    static QVector<ScanResult> nextScan(MemoryAccess *access, const QVector<MemoryRegion> &regions,
                                        const QVector<ScanResult> &previous, ValueType type,
                                        const NextScanOptions &options, ScanStats *stats,
                                        const Progress &progress, QString *error);
};

Q_DECLARE_METATYPE(ScanSnapshot)
Q_DECLARE_METATYPE(QVector<quint64>)

