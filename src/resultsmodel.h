#pragma once

#include <QAbstractListModel>

#include "scanner.h"

// The matches of the last scan, shown as they are; rows are replaced whole on
// every scan and their current values patched in between.
class ResultsModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { AddressRole = Qt::UserRole + 1, ValueRole, PreviousRole, TypeRole };

    explicit ResultsModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setSnapshot(const ScanSnapshot &snapshot);
    void updateValues(const QVector<quint64> &values);
    void clear();
    const ScanSnapshot &snapshot() const { return m_snapshot; }
    ScanResult resultAt(int row) const;

private:
    ScanSnapshot m_snapshot;
};
