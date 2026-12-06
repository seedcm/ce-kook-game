#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVector>

struct ProcessInfo {
    qint64 pid = 0;
    QString name;
    bool operator==(const ProcessInfo &other) const { return pid == other.pid && name == other.name; }
};

// The processes of this user, refreshed on a timer (procfs has no event for a
// process coming or going). Shows kook's own processes out of the way.
class ProcessModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { PidRole = Qt::UserRole + 1, NameRole, AttachedRole };

    explicit ProcessModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void refresh();
    void setFilter(const QString &filter);
    void setAttachedPid(qint64 pid);
    qint64 attachedPid() const { return m_attachedPid; }

signals:
    void refreshed();

private:
    void applyFilter();
    QVector<ProcessInfo> m_all;
    QVector<ProcessInfo> m_visible;
    QString m_filter;
    qint64 m_attachedPid = -1;
};
