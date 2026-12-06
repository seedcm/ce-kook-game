#include "memorymap.h"

#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

QString MemoryRegion::name() const {
    if (path.isEmpty())
        return QStringLiteral("anonymous");
    if (path.startsWith('['))
        return QString::fromUtf8(path); // [heap], [stack], [vdso]
    return QFileInfo(QString::fromUtf8(path)).fileName();
}

// 5622a2c00000-5622a2e00000 r--p 00000000 00:20 1234  /path/to/file
// The path can hold spaces, so only the first five fields are split off.
QVector<MemoryRegion> parseMaps(const QByteArray &contents) {
    QVector<MemoryRegion> regions;
    const QList<QByteArray> lines = contents.split('\n');
    regions.reserve(lines.size());
    static const QRegularExpression range("^([0-9a-fA-F]+)-([0-9a-fA-F]+)$");
    for (const QByteArray &raw : lines) {
        const QByteArray line = raw.trimmed();
        if (line.isEmpty())
            continue;
        // Break off five leading fields, then take the rest as the path.
        QList<QByteArray> fields;
        qsizetype position = 0;
        for (int i = 0; i < 5; ++i) {
            while (position < line.size() && line[position] == ' ')
                ++position;
            const qsizetype start = position;
            while (position < line.size() && line[position] != ' ')
                ++position;
            if (start == position)
                break;
            fields.append(line.mid(start, position - start));
        }
        if (fields.size() < 5)
            continue;
        const QRegularExpressionMatch match = range.match(QString::fromLatin1(fields[0]));
        if (!match.hasMatch())
            continue;
        MemoryRegion region;
        region.start = match.captured(1).toULongLong(nullptr, 16);
        region.end = match.captured(2).toULongLong(nullptr, 16);
        const QByteArray permissions = fields[1];
        if (permissions.size() < 4)
            continue;
        region.readable = permissions[0] == 'r';
        region.writable = permissions[1] == 'w';
        region.executable = permissions[2] == 'x';
        region.shared = permissions[3] == 's';
        while (position < line.size() && line[position] == ' ')
            ++position;
        if (position < line.size())
            region.path = line.mid(position);
        if (region.size() > 0)
            regions.append(region);
    }
    std::sort(regions.begin(), regions.end(), [](const MemoryRegion &a, const MemoryRegion &b) {
        return a.start < b.start;
    });
    return regions;
}

bool regionInScope(const MemoryRegion &region, ScanScope scope, const QString &module) {
    if (!region.readable || region.size() == 0)
        return false;
    if (!module.isEmpty()) {
        const QString path = QString::fromUtf8(region.path);
        const QString name = region.name();
        if (name != module && path != module && QFileInfo(path).fileName() != module)
            return false;
    }
    switch (scope) {
    case ScanScope::WritablePrivate:
        if (!region.writable || region.shared)
            return false;
        break;
    case ScanScope::Writable:
        if (!region.writable)
            return false;
        break;
    case ScanScope::Readable:
        break;
    case ScanScope::Images:
        if (!region.fileBacked())
            return false;
        break;
    }
    // These mappings are readable on paper but reading them often fails, and
    // nothing a trainer wants lives there.
    const QString name = region.name();
    if (name == QLatin1String("[vvar]") || name == QLatin1String("[vdso]")
        || name == QLatin1String("[vsyscall]"))
        return false;
    return true;
}

QStringList mapModules(const QVector<MemoryRegion> &regions) {
    QStringList modules;
    for (const MemoryRegion &region : regions) {
        if (!region.fileBacked())
            continue;
        const QString name = region.name();
        if (!name.isEmpty() && !modules.contains(name))
            modules.append(name);
    }
    modules.sort(Qt::CaseInsensitive);
    return modules;
}
