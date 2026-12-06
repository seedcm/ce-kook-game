#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVector>

#include "values.h"

struct CheatEntry {
    quint64 address = 0;
    ValueType type = ValueType::Int32;
    quint64 value = 0;
    QString description;
    bool frozen = false;
};

// The addresses the user keeps: named, typed, editable, and optionally frozen
// to a value. Saved as a small JSON file, one per table.
class TableModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { AddressRole = Qt::UserRole + 1, ValueRole, PreviousRole, DescriptionRole, FrozenRole, TypeRole };

    explicit TableModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;

    int addEntry(const CheatEntry &entry);
    bool updateEntry(int row, const QString &description, quint64 value);
    bool setFrozen(int row, bool frozen);
    bool removeEntry(int row);
    void setEntries(const QVector<CheatEntry> &entries);
    void clear();
    const QVector<CheatEntry> &entries() const { return m_entries; }
    QVector<CheatEntry> frozenEntries() const;

signals:
    void entriesChanged();

private:
    QVector<CheatEntry> m_entries;
};
