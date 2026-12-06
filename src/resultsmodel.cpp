#include "resultsmodel.h"

#include "values.h"

ResultsModel::ResultsModel(QObject *parent) : QAbstractListModel(parent) {}

int ResultsModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_snapshot.results.size());
}

QVariant ResultsModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_snapshot.results.size())
        return {};
    const ScanResult &result = m_snapshot.results.at(index.row());
    switch (role) {
    case AddressRole: return formatAddress(result.address);
    case ValueRole: return formatValue(m_snapshot.type, result.value);
    case PreviousRole: return formatValue(m_snapshot.type, result.previous);
    case TypeRole: return int(m_snapshot.type);
    }
    return {};
}

QHash<int, QByteArray> ResultsModel::roleNames() const {
    return {{AddressRole, "address"}, {ValueRole, "value"}, {PreviousRole, "previous"}, {TypeRole, "type"}};
}

void ResultsModel::setSnapshot(const ScanSnapshot &snapshot) {
    beginResetModel();
    m_snapshot = snapshot;
    endResetModel();
}

void ResultsModel::updateValues(const QVector<quint64> &values) {
    if (values.size() != m_snapshot.results.size())
        return;
    bool changed = false;
    for (qsizetype i = 0; i < values.size(); ++i) {
        if (m_snapshot.results[i].value != values[i]) {
            m_snapshot.results[i].value = values[i];
            changed = true;
        }
    }
    if (changed && !m_snapshot.results.isEmpty())
        emit dataChanged(index(0), index(int(m_snapshot.results.size()) - 1), {ValueRole});
}

void ResultsModel::clear() {
    beginResetModel();
    m_snapshot = {};
    endResetModel();
}

ScanResult ResultsModel::resultAt(int row) const {
    if (row < 0 || row >= m_snapshot.results.size())
        return {};
    return m_snapshot.results.at(row);
}
