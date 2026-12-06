#include "scanner.h"

#include <QElapsedTimer>
#include <QFileInfo>

#include <algorithm>
#include <cstring>

namespace {

constexpr int ChunkSize = 4 * 1024 * 1024;
constexpr quint64 PageSize = 4096;

quint64 valueAt(const QByteArray &data, int offset, int size) {
    quint64 value = 0;
    std::memcpy(&value, data.constData() + offset, size_t(size));
    return value;
}

const MemoryRegion *regionFor(const QVector<MemoryRegion> &regions, quint64 address) {
    auto it = std::upper_bound(regions.begin(), regions.end(), address,
                               [](quint64 value, const MemoryRegion &region) { return value < region.start; });
    if (it == regions.begin())
        return nullptr;
    --it;
    return address >= it->start && address < it->end ? &*it : nullptr;
}

bool matches(ValueType type, quint64 previous, quint64 current, const NextScanOptions &options) {
    switch (options.comparison) {
    case ScanComparison::Exact:
        return current == options.operand;
    case ScanComparison::Changed:
        return current != previous;
    case ScanComparison::Unchanged:
        return current == previous;
    case ScanComparison::Increased:
        return compareValues(type, current, previous) > 0;
    case ScanComparison::Decreased:
        return compareValues(type, current, previous) < 0;
    case ScanComparison::IncreasedBy:
        return changedBy(type, previous, current, options.operand);
    case ScanComparison::DecreasedBy:
        return changedBy(type, current, previous, options.operand);
    }
    return false;
}

} // namespace

QVector<ScanResult> Scanner::firstScan(MemoryAccess *access, const QVector<MemoryRegion> &regions,
                                       const FirstScanOptions &options, ScanStats *stats,
                                       const Progress &progress, QString *error) {
    QElapsedTimer timer;
    timer.start();
    ScanStats local;
    ScanStats *out = stats ? stats : &local;
    *out = {};
    QVector<ScanResult> results;
    if (!access || !access->isOpen()) {
        if (error)
            *error = QStringLiteral("No process is open.");
        return results;
    }
    const int size = valueSize(options.type);
    if (size <= 0 || options.alignment <= 0) {
        if (error)
            *error = QStringLiteral("The scan settings are not valid.");
        return results;
    }
    qint64 total = 0;
    for (const MemoryRegion &region : regions)
        total += qint64(region.size());
    if (total == 0) {
        if (error)
            *error = QStringLiteral("There is no memory to scan in that scope.");
        return results;
    }

    bool stopped = false;
    for (const MemoryRegion &region : regions) {
        if (stopped)
            break;
        quint64 address = region.start + ((quint64(options.alignment) - region.start % quint64(options.alignment))
                                          % quint64(options.alignment));
        while (!stopped && address + quint64(size) <= region.end) {
            const int want = int(std::min<qint64>(ChunkSize, qint64(region.end - address)));
            QString readError;
            const QByteArray data = access->read(address, want, &readError);
            if (data.isEmpty()) {
                ++out->failedRegions;
                out->lastError = readError;
                address += quint64(want);
                continue;
            }
            out->bytesRead += data.size();
            const int limit = data.size() - size;
            for (int offset = 0; offset <= limit; offset += options.alignment) {
                const quint64 value = valueAt(data, offset, size);
                if (!options.unknown && value != options.value)
                    continue;
                const quint64 resultAddress = address + quint64(offset);
                results.append({resultAddress, value, value});
                if (quint64(results.size()) >= options.maxResults) {
                    out->truncated = true;
                    stopped = true;
                    break;
                }
            }
            if (progress && !progress(out->bytesRead, total)) {
                out->cancelled = true;
                stopped = true;
                if (error)
                    *error = QStringLiteral("The scan was cancelled.");
                break;
            }
            address += quint64(want);
        }
    }
    out->elapsedMs = timer.elapsed();
    return results;
}

QVector<ScanResult> Scanner::nextScan(MemoryAccess *access, const QVector<MemoryRegion> &regions,
                                      const QVector<ScanResult> &previous, ValueType type,
                                      const NextScanOptions &options, ScanStats *stats,
                                      const Progress &progress, QString *error) {
    QElapsedTimer timer;
    timer.start();
    ScanStats local;
    ScanStats *out = stats ? stats : &local;
    *out = {};
    QVector<ScanResult> results;
    results.reserve(previous.size());
    if (!access || !access->isOpen()) {
        if (error)
            *error = QStringLiteral("No process is open.");
        return results;
    }
    const int size = valueSize(type);
    const qint64 total = qint64(previous.size());
    qint64 processed = 0;

    for (qsizetype i = 0; i < previous.size();) {
        const quint64 address = previous.at(i).address;
        const quint64 page = address & ~(PageSize - 1);
        qsizetype end = i + 1;
        while (end < previous.size() && (previous.at(end).address & ~(PageSize - 1)) == page)
            ++end;

        // One read for the page, when the addresses on it are still mapped the
        // way they were. Every address the page covers is served from it; the
        // ones at a region edge fall back to their own read.
        QByteArray pageData;
        quint64 pageStart = page;
        quint64 pageEnd = page + PageSize;
        if (const MemoryRegion *region = regionFor(regions, address)) {
            pageStart = std::max(page, region->start);
            pageEnd = std::min(page + PageSize, region->end);
        }
        QString pageError;
        if (pageEnd > pageStart)
            pageData = access->read(pageStart, int(pageEnd - pageStart), &pageError);
        out->bytesRead += pageData.size();

        for (qsizetype k = i; k < end; ++k) {
            const ScanResult &old = previous.at(k);
            quint64 current = 0;
            bool haveValue = false;
            const qint64 offset = qint64(old.address - pageStart);
            if (!pageData.isEmpty() && offset >= 0 && offset + size <= pageData.size()) {
                current = valueAt(pageData, int(offset), size);
                haveValue = true;
            } else {
                QString readError;
                const QByteArray data = access->read(old.address, size, &readError);
                if (data.size() >= size) {
                    current = valueAt(data, 0, size);
                    haveValue = true;
                    out->bytesRead += data.size();
                } else if (!readError.isEmpty()) {
                    out->lastError = readError;
                }
            }
            if (!haveValue)
                continue;
            // The value this scan saw is the "previous" the next one compares
            // with, and the one the results table shows beside the new value.
            if (matches(type, old.value, current, options))
                results.append({old.address, current, old.value});
        }
        processed += end - i;
        i = end;
        if (progress && !progress(processed, total)) {
            out->cancelled = true;
            if (error)
                *error = QStringLiteral("The scan was cancelled.");
            break;
        }
    }
    out->elapsedMs = timer.elapsed();
    return results;
}
