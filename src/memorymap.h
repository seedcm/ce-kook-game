#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVector>

// One line of /proc/<pid>/maps, the regions a scan can walk.
struct MemoryRegion {
    quint64 start = 0;
    quint64 end = 0;
    bool readable = false;
    bool writable = false;
    bool executable = false;
    bool shared = false;
    QByteArray path;

    quint64 size() const { return end > start ? end - start : 0; }
    bool fileBacked() const { return path.startsWith('/'); }
    // A file's basename, "heap" for [heap], "anonymous" for no path.
    QString name() const;
};

QVector<MemoryRegion> parseMaps(const QByteArray &contents);

// The order is the order the scan scope combo shows.
enum class ScanScope : int { WritablePrivate = 0, Writable, Readable, Images };
bool regionInScope(const MemoryRegion &region, ScanScope scope, const QString &module);
// Unique module names in mapping order, for the module filter.
QStringList mapModules(const QVector<MemoryRegion> &regions);

Q_DECLARE_METATYPE(MemoryRegion)
Q_DECLARE_METATYPE(QVector<MemoryRegion>)
