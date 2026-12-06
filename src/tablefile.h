#pragma once

#include <QString>

#include "tablemodel.h"

// One table is one JSON file: the process it was made for, and its entries.
// Loading never turns freezing on, because a stale address would be written
// into whatever process is attached now.
namespace TableFile {

bool save(const QString &path, const QString &process, const QVector<CheatEntry> &entries, QString *error);
bool load(const QString &path, QString *process, QVector<CheatEntry> *entries, QString *error);
// A name that is safe as a file name under the tables directory, or empty.
QString safeName(const QString &name);

} // namespace TableFile
