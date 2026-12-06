#include "tablefile.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace TableFile {

QString safeName(const QString &name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 64 || trimmed.startsWith('.'))
        return {};
    for (const QChar c : trimmed)
        if (c == '/' || c == '\\' || c.unicode() < 0x20)
            return {};
    return trimmed;
}

bool save(const QString &path, const QString &process, const QVector<CheatEntry> &entries, QString *error) {
    QJsonArray array;
    for (const CheatEntry &entry : entries) {
        QJsonObject object;
        object.insert("address", formatAddress(entry.address));
        object.insert("type", valueTypeId(entry.type));
        object.insert("value", formatValue(entry.type, entry.value));
        object.insert("description", entry.description);
        object.insert("frozen", entry.frozen);
        array.append(object);
    }
    QJsonObject root;
    root.insert("format", QStringLiteral("kook-table"));
    root.insert("version", 1);
    root.insert("process", process);
    root.insert("entries", array);

    // QSaveFile writes beside the original and renames, so a full disk leaves
    // the old table in place instead of an empty one.
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("Cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error)
            *error = QStringLiteral("Cannot save %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

bool load(const QString &path, QString *process, QVector<CheatEntry> *entries, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Cannot read %1.").arg(path);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    const QJsonObject root = document.object();
    if (parseError.error != QJsonParseError::NoError || root.value("format").toString() != "kook-table") {
        if (error)
            *error = QStringLiteral("%1 is not a kook table.").arg(path);
        return false;
    }
    if (process)
        *process = root.value("process").toString();
    QVector<CheatEntry> loaded;
    for (const QJsonValue &value : root.value("entries").toArray()) {
        const QJsonObject object = value.toObject();
        bool ok = false;
        CheatEntry entry;
        entry.address = parseAddress(object.value("address").toString(), &ok);
        if (!ok)
            continue;
        if (!valueTypeFromId(object.value("type").toString(), &entry.type))
            continue;
        entry.value = parseValue(entry.type, object.value("value").toString(), &ok);
        if (!ok)
            continue;
        entry.description = object.value("description").toString();
        // Deliberately not object.value("frozen"): see tablefile.h.
        entry.frozen = false;
        loaded.append(entry);
    }
    if (entries)
        *entries = loaded;
    return true;
}

} // namespace TableFile
