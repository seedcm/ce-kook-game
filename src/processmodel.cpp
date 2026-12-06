#include "processmodel.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <unistd.h>

ProcessModel::ProcessModel(QObject *parent) : QAbstractListModel(parent) {}

int ProcessModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_visible.size());
}

QVariant ProcessModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visible.size())
        return {};
    const ProcessInfo &process = m_visible.at(index.row());
    switch (role) {
    case PidRole: return QVariant::fromValue(process.pid);
    case NameRole: return process.name;
    case AttachedRole: return process.pid == m_attachedPid;
    }
    return {};
}

QHash<int, QByteArray> ProcessModel::roleNames() const {
    return {{PidRole, "pid"}, {NameRole, "name"}, {AttachedRole, "attached"}};
}

void ProcessModel::refresh() {
    const uid_t uid = ::getuid();
    const qint64 self = QCoreApplication::applicationPid();
    QVector<ProcessInfo> all;
    const QStringList entries = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    all.reserve(entries.size());
    for (const QString &entry : entries) {
        bool ok = false;
        const qint64 pid = entry.toLongLong(&ok);
        if (!ok || pid <= 0 || pid == self)
            continue;
        // The owner of /proc/<pid> is its real uid, so this is one stat rather
        // than reading a status file per process.
        const QFileInfo directory(QStringLiteral("/proc/%1").arg(pid));
        if (uid != 0 && directory.ownerId() != uid)
            continue;
        QString name;
        QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
        if (comm.open(QIODevice::ReadOnly))
            name = QString::fromUtf8(comm.readAll()).trimmed();
        if (name.isEmpty())
            name = QStringLiteral("PID %1").arg(pid);
        if (name == QLatin1String("kook-helper"))
            continue;
        all.append({pid, name});
    }
    std::sort(all.begin(), all.end(), [](const ProcessInfo &a, const ProcessInfo &b) {
        const int order = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.pid < b.pid;
    });
    // A timer runs this every few seconds; a reset would throw away the
    // selection and scroll position when nothing changed.
    if (all == m_all) {
        applyFilter();
        return;
    }
    m_all = all;
    applyFilter();
    emit refreshed();
}

void ProcessModel::applyFilter() {
    QVector<ProcessInfo> visible;
    visible.reserve(m_all.size());
    const QString filter = m_filter.trimmed();
    for (const ProcessInfo &process : m_all) {
        if (filter.isEmpty() || process.name.contains(filter, Qt::CaseInsensitive)
            || QString::number(process.pid).startsWith(filter))
            visible.append(process);
    }
    if (visible == m_visible)
        return;
    beginResetModel();
    m_visible = visible;
    endResetModel();
}

void ProcessModel::setFilter(const QString &filter) {
    if (m_filter == filter)
        return;
    m_filter = filter;
    applyFilter();
}

void ProcessModel::setAttachedPid(qint64 pid) {
    if (m_attachedPid == pid)
        return;
    m_attachedPid = pid;
    if (!m_visible.isEmpty())
        emit dataChanged(index(0), index(int(m_visible.size()) - 1), {AttachedRole});
}
