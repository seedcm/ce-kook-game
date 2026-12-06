#include "tablemodel.h"

#include "values.h"

TableModel::TableModel(QObject *parent) : QAbstractListModel(parent) {}

int TableModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant TableModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return {};
    const CheatEntry &entry = m_entries.at(index.row());
    switch (role) {
    case AddressRole: return formatAddress(entry.address);
    case ValueRole: return formatValue(entry.type, entry.value);
    case PreviousRole: return QString();
    case DescriptionRole: return entry.description;
    case FrozenRole: return entry.frozen;
    case TypeRole: return int(entry.type);
    }
    return {};
}

QHash<int, QByteArray> TableModel::roleNames() const {
    return {{AddressRole, "address"}, {ValueRole, "value"}, {PreviousRole, "previous"},
            {DescriptionRole, "description"}, {FrozenRole, "frozen"}, {TypeRole, "type"}};
}

bool TableModel::setData(const QModelIndex &index, const QVariant &value, int role) {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return false;
    if (role == FrozenRole)
        return setFrozen(index.row(), value.toBool());
    return false;
}

int TableModel::addEntry(const CheatEntry &entry) {
    int row = -1;
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).address == entry.address && m_entries.at(i).type == entry.type) {
            row = i;
            break;
        }
    }
    if (row >= 0) {
        CheatEntry &existing = m_entries[row];
        existing.value = entry.value;
        if (!entry.description.isEmpty())
            existing.description = entry.description;
        if (entry.frozen)
            existing.frozen = true;
        emit dataChanged(index(row), index(row));
    } else {
        row = int(m_entries.size());
        beginInsertRows({}, row, row);
        m_entries.append(entry);
        endInsertRows();
    }
    emit entriesChanged();
    return row;
}

bool TableModel::updateEntry(int row, const QString &description, quint64 value) {
    if (row < 0 || row >= m_entries.size())
        return false;
    m_entries[row].description = description;
    m_entries[row].value = value;
    emit dataChanged(index(row), index(row));
    emit entriesChanged();
    return true;
}

bool TableModel::setFrozen(int row, bool frozen) {
    if (row < 0 || row >= m_entries.size() || m_entries.at(row).frozen == frozen)
        return false;
    m_entries[row].frozen = frozen;
    emit dataChanged(index(row), index(row), {FrozenRole});
    emit entriesChanged();
    return true;
}

bool TableModel::removeEntry(int row) {
    if (row < 0 || row >= m_entries.size())
        return false;
    beginRemoveRows({}, row, row);
    m_entries.removeAt(row);
    endRemoveRows();
    emit entriesChanged();
    return true;
}

void TableModel::setEntries(const QVector<CheatEntry> &entries) {
    beginResetModel();
    m_entries = entries;
    endResetModel();
    emit entriesChanged();
}

void TableModel::clear() {
    if (m_entries.isEmpty())
        return;
    beginResetModel();
    m_entries.clear();
    endResetModel();
    emit entriesChanged();
}

QVector<CheatEntry> TableModel::frozenEntries() const {
    QVector<CheatEntry> frozen;
    for (const CheatEntry &entry : m_entries)
        if (entry.frozen)
            frozen.append(entry);
    return frozen;
}
