#include "backend.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMetaObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>

#include "tablefile.h"
#include "values.h"

namespace {

QString shellQuote(const QString &value) {
    QString escaped = value;
    escaped.replace("\'", "\'\\\'\'");
    return "\'" + escaped + "\'";
}

QString valueTypeNameForError(int type) {
    switch (static_cast<ValueType>(std::clamp(type, 0, kValueTypeCount - 1))) {
    case ValueType::Byte: return QStringLiteral("Byte");
    case ValueType::Int16: return QStringLiteral("2 Bytes");
    case ValueType::Int32: return QStringLiteral("4 Bytes");
    case ValueType::Int64: return QStringLiteral("8 Bytes");
    case ValueType::Float: return QStringLiteral("Float");
    case ValueType::Double: return QStringLiteral("Double");
    }
    return {};
}

} // namespace

Backend::Backend(const QString &tableDirectory, QObject *parent)
    : QObject(parent),
      m_tableDirectory(tableDirectory.isEmpty()
                           ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/tables"
                           : tableDirectory) {
    ScanWorker::registerTypes();
    QDir().mkpath(m_tableDirectory);
    m_canRunSetup = !QStandardPaths::findExecutable("xdg-terminal-exec").isEmpty();

    connect(&m_tableModel, &TableModel::entriesChanged, this, &Backend::onTableEntriesChanged);

    m_worker = new ScanWorker;
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::started, m_worker, &ScanWorker::start);
    connect(m_worker, &ScanWorker::helperStatus, this, &Backend::onHelperStatus);
    connect(m_worker, &ScanWorker::processOpened, this, &Backend::onProcessOpened);
    connect(m_worker, &ScanWorker::processOpenFailed, this, &Backend::onProcessOpenFailed);
    connect(m_worker, &ScanWorker::processClosed, this, &Backend::onProcessClosed);
    connect(m_worker, &ScanWorker::scanFinished, this, &Backend::onScanFinished);
    connect(m_worker, &ScanWorker::scanFailed, this, &Backend::onScanFailed);
    connect(m_worker, &ScanWorker::valuesRefreshed, this, &Backend::onValuesRefreshed);
    connect(m_worker, &ScanWorker::freezeFailed, this, &Backend::onFreezeFailed);
    connect(m_worker, &ScanWorker::memoryRead, this, &Backend::onMemoryRead);
    connect(m_worker, &ScanWorker::memoryWritten, this, &Backend::onMemoryWritten);
    connect(m_worker, &ScanWorker::scanProgress, this,
            [this](qint64 done, qint64 total) {
                m_scanProgress = total > 0 ? double(done) / double(total) : 0;
                emit scanProgressChanged();
            });

    m_processTimer.setInterval(4000);
    connect(&m_processTimer, &QTimer::timeout, this, &Backend::refreshProcessListIfActive);
    m_processTimer.start();
    m_noticeTimer.setSingleShot(true);
    m_noticeTimer.setInterval(8000);
    connect(&m_noticeTimer, &QTimer::timeout, this, &Backend::refreshNotice);

    m_processModel.refresh();
    refreshTableList();
    m_workerThread.setObjectName("kook scan worker");
    m_workerThread.start();
}

Backend::~Backend() {
    m_processTimer.stop();
    m_noticeTimer.stop();
    if (!m_worker)
        return;
    m_worker->requestStop();
    if (m_workerThread.isRunning()) {
        // The scan notices the stop flag at its next chunk; then shutdown runs
        // on the worker thread and kills the helper before the thread ends.
        QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
        m_workerThread.quit();
        m_workerThread.wait(5000);
    }
    delete m_worker;
    m_worker = nullptr;
}

void Backend::setProcessFilter(const QString &filter) {
    if (m_processFilter == filter)
        return;
    m_processFilter = filter;
    m_processModel.setFilter(filter);
    emit processFilterChanged();
}

QString Backend::accessLabel() const {
    if (helperReady())
        return tr("Full access");
    if (!m_helperChecked)
        return tr("Checking access…");
    return tr("Limited access");
}

QString Backend::accessDetail() const {
    if (helperReady())
        return tr("Kook can attach to any process of yours, including a running game.");
    if (!m_helperFound)
        return tr("kook-helper was not found. Kook can only read processes it launches.");
    return tr("Give kook-helper the CAP_SYS_PTRACE capability once to attach to a running game.");
}

QString Backend::setupCommand() const {
    if (m_helperPath.isEmpty())
        return {};
    return QStringLiteral("sudo setcap cap_sys_ptrace=ep %1").arg(shellQuote(m_helperPath));
}

void Backend::setModule(const QString &module) {
    if (m_module == module)
        return;
    m_module = module;
    emit scanSettingsChanged();
}

void Backend::setValueType(int type) {
    type = std::clamp(type, 0, kValueTypeCount - 1);
    if (m_valueType == type)
        return;
    const auto oldType = static_cast<ValueType>(m_valueType);
    const auto newType = static_cast<ValueType>(type);
    // The alignment follows the width when it was still the old default, and
    // stays put when the user picked one on purpose.
    if (m_alignment == valueSize(oldType) || m_alignment == 0)
        m_alignment = valueSize(newType);
    m_valueType = type;
    emit scanSettingsChanged();
}

void Backend::setAlignment(int alignment) {
    alignment = std::clamp(alignment, 1, 8);
    if (alignment != 1 && alignment != 2 && alignment != 4 && alignment != 8)
        alignment = 4;
    if (m_alignment == alignment)
        return;
    m_alignment = alignment;
    emit scanSettingsChanged();
}

void Backend::setScope(int scope) {
    scope = std::clamp(scope, 0, 3);
    if (m_scope == scope)
        return;
    m_scope = scope;
    emit scanSettingsChanged();
}

void Backend::refreshProcesses() {
    m_processModel.refresh();
}

void Backend::refreshProcessListIfActive() {
    if (qEnvironmentVariableIsSet("KOOK_DISABLE_PROCESS_POLL"))
        return;
    if (QGuiApplication::applicationState() != Qt::ApplicationActive)
        return;
    if (m_scanning)
        return;
    m_processModel.refresh();
}

void Backend::attach(qint64 pid) {
    if (m_scanning) {
        showNotice(tr("Wait for the scan to finish."));
        return;
    }
    m_attaching = true;
    m_attachmentError.clear();
    m_attachmentNeedsHelper = false;
    emit attachingChanged();
    emit attachmentErrorChanged();
    QMetaObject::invokeMethod(m_worker, "openProcess", Qt::QueuedConnection, Q_ARG(qint64, pid));
}

void Backend::detach() {
    if (m_attachedPid < 0 && !m_attaching)
        return;
    QMetaObject::invokeMethod(m_worker, "closeProcess", Qt::QueuedConnection);
}

void Backend::clearAttachmentError() {
    if (m_attachmentError.isEmpty())
        return;
    m_attachmentError.clear();
    emit attachmentErrorChanged();
}

void Backend::onHelperStatus(bool found, bool privileged, const QString &path, const QString &error) {
    m_helperChecked = true;
    m_helperFound = found;
    m_helperPrivileged = privileged;
    m_helperPath = path;
    m_helperError = error;
    emit helperChanged();
}

void Backend::onProcessOpened(qint64 pid, const QString &name, const QVector<MemoryRegion> &regions, bool viaHelper) {
    Q_UNUSED(viaHelper)
    m_attaching = false;
    m_attachedPid = pid;
    m_attachedName = name;
    m_attachmentError.clear();
    m_attachmentNeedsHelper = false;
    m_modules = mapModules(regions);
    m_module.clear();
    m_resultsModel.clear();
    m_resultCount = 0;
    m_truncated = false;
    m_resultsInfo.clear();
    m_scanError.clear();
    m_processModel.setAttachedPid(pid);
    // Freezing belonged to the process that was attached before; a stale
    // address written into a new process can corrupt it.
    unfreezeAll(true);
    syncFrozen();
    m_memoryText.clear();
    m_memoryBase = 0;
    m_memorySize = 0;
    m_memoryError.clear();
    m_memoryStatus.clear();
    emit attachingChanged();
    emit attachedChanged();
    emit modulesChanged();
    emit scanSettingsChanged();
    emit resultsChanged();
    emit resultsInfoChanged();
    emit scanErrorChanged();
    emit attachmentErrorChanged();
    emit memoryChanged();
    showNotice(tr("Attached to %1 (PID %2).").arg(name).arg(pid));
}

void Backend::onProcessOpenFailed(const QString &message, bool needsHelper, const QString &helperPath) {
    m_attaching = false;
    m_attachedPid = -1;
    m_attachedName.clear();
    m_processModel.setAttachedPid(-1);
    m_attachmentError = message;
    m_attachmentNeedsHelper = needsHelper;
    if (!helperPath.isEmpty()) {
        m_helperPath = helperPath;
        emit helperChanged();
    }
    emit attachingChanged();
    emit attachedChanged();
    emit attachmentErrorChanged();
    emit scanErrorChanged();
}

void Backend::onProcessClosed() {
    m_attachedPid = -1;
    m_attachedName.clear();
    m_modules.clear();
    m_module.clear();
    m_resultsModel.clear();
    m_resultCount = 0;
    m_truncated = false;
    m_resultsInfo.clear();
    m_processModel.setAttachedPid(-1);
    unfreezeAll(true);
    syncFrozen();
    m_memoryText.clear();
    m_memoryBase = 0;
    m_memorySize = 0;
    m_memoryError.clear();
    m_memoryStatus.clear();
    emit attachedChanged();
    emit modulesChanged();
    emit scanSettingsChanged();
    emit resultsChanged();
    emit resultsInfoChanged();
    emit memoryChanged();
}

void Backend::firstScan(const QString &value, bool unknown) {
    if (m_scanning)
        return;
    if (m_attachedPid <= 0) {
        m_scanError = tr("Choose a process first.");
        emit scanErrorChanged();
        return;
    }
    quint64 bits = 0;
    if (!unknown) {
        bool ok = false;
        bits = parseValue(static_cast<ValueType>(m_valueType), value, &ok);
        if (!ok) {
            m_scanError = tr("That is not a valid %1 value.").arg(valueTypeNameForError(m_valueType));
            emit scanErrorChanged();
            return;
        }
    }
    m_scanError.clear();
    m_scanning = true;
    m_scanProgress = 0;
    m_truncated = false;
    m_freezeFailed = false;
    emit scanErrorChanged();
    emit scanStateChanged();
    emit scanProgressChanged();
    emit freezeChanged();
    QMetaObject::invokeMethod(m_worker, "firstScan", Qt::QueuedConnection,
                              Q_ARG(int, m_valueType), Q_ARG(int, m_alignment), Q_ARG(int, m_scope),
                              Q_ARG(QString, m_module), Q_ARG(bool, unknown), Q_ARG(quint64, bits));
}

void Backend::nextScan(int comparison, const QString &value) {
    if (m_scanning)
        return;
    if (m_attachedPid <= 0) {
        m_scanError = tr("Choose a process first.");
        emit scanErrorChanged();
        return;
    }
    if (m_resultCount == 0) {
        m_scanError = tr("There are no results to scan again.");
        emit scanErrorChanged();
        return;
    }
    quint64 operand = 0;
    if (comparison == int(ScanComparison::Exact) || comparison == int(ScanComparison::IncreasedBy)
        || comparison == int(ScanComparison::DecreasedBy)) {
        bool ok = false;
        operand = parseValue(static_cast<ValueType>(m_valueType), value, &ok);
        if (!ok) {
            m_scanError = tr("That is not a valid %1 value.").arg(valueTypeNameForError(m_valueType));
            emit scanErrorChanged();
            return;
        }
    }
    m_scanError.clear();
    m_scanning = true;
    m_scanProgress = 0;
    m_freezeFailed = false;
    emit scanErrorChanged();
    emit scanStateChanged();
    emit scanProgressChanged();
    emit freezeChanged();
    QMetaObject::invokeMethod(m_worker, "nextScan", Qt::QueuedConnection, Q_ARG(int, comparison),
                              Q_ARG(quint64, operand));
}

void Backend::cancelScan() {
    if (!m_scanning)
        return;
    QMetaObject::invokeMethod(m_worker, "cancelScan", Qt::QueuedConnection);
}

void Backend::refreshResults() {
    if (m_scanning || m_resultCount == 0)
        return;
    QMetaObject::invokeMethod(m_worker, "refreshValues", Qt::QueuedConnection);
}

void Backend::onScanFinished(const ScanSnapshot &snapshot, bool truncated, bool cancelled, qint64 elapsedMs,
                             const QString &note) {
    Q_UNUSED(note)
    m_scanning = false;
    m_scanProgress = 0;
    if (cancelled) {
        m_resultsInfo = tr("Scan cancelled.");
    } else {
        m_resultsModel.setSnapshot(snapshot);
        m_resultCount = snapshot.results.size();
        m_truncated = truncated;
        if (m_resultCount == 0) {
            m_resultsInfo = tr("No matches.");
        } else {
            m_resultsInfo = tr("%Ln matches", "", m_resultCount) + QStringLiteral(" · ")
                             + tr("%1 s").arg(elapsedMs / 1000.0, 0, 'f', 2);
            if (truncated)
                m_resultsInfo += QStringLiteral(" · ") + tr("the list is capped; narrow the scope");
        }
    }
    emit scanStateChanged();
    emit scanProgressChanged();
    emit resultsChanged();
    emit resultsInfoChanged();
    emit scanErrorChanged();
}

void Backend::onScanFailed(const QString &message) {
    m_scanning = false;
    m_scanProgress = 0;
    m_scanError = message;
    emit scanStateChanged();
    emit scanProgressChanged();
    emit scanErrorChanged();
}

void Backend::onValuesRefreshed(const QVector<quint64> &values) {
    m_resultsModel.updateValues(values);
}

void Backend::onFreezeFailed(const QString &message) {
    m_freezeFailed = true;
    emit freezeChanged();
    showNotice(tr("Freezing failed: %1").arg(message));
}

bool Backend::addResult(int row) {
    if (row < 0 || row >= m_resultCount)
        return false;
    const ScanResult result = m_resultsModel.resultAt(row);
    CheatEntry entry;
    entry.address = result.address;
    entry.type = m_resultsModel.snapshot().type;
    entry.value = result.value;
    entry.description = tr("Address %1").arg(formatAddress(result.address));
    m_tableModel.addEntry(entry);
    showNotice(tr("Added %1 to the table.").arg(formatAddress(result.address)));
    return true;
}

bool Backend::addEntry(const QString &address, int type, const QString &value, const QString &description) {
    bool ok = false;
    const quint64 parsedAddress = parseAddress(address, &ok);
    if (!ok) {
        m_tableNotice = tr("That is not a valid address.");
        emit tableNoticeChanged();
        return false;
    }
    const ValueType parsedType = static_cast<ValueType>(std::clamp(type, 0, kValueTypeCount - 1));
    const quint64 parsedValue = parseValue(parsedType, value, &ok);
    if (!ok) {
        m_tableNotice = tr("That is not a valid %1 value.").arg(valueTypeNameForError(type));
        emit tableNoticeChanged();
        return false;
    }
    CheatEntry entry;
    entry.address = parsedAddress;
    entry.type = parsedType;
    entry.value = parsedValue;
    entry.description = description.trimmed();
    m_tableModel.addEntry(entry);
    m_tableNotice = tr("Added %1.").arg(formatAddress(parsedAddress));
    emit tableNoticeChanged();
    return true;
}

bool Backend::updateEntry(int row, const QString &description, const QString &value) {
    const QVector<CheatEntry> entries = m_tableModel.entries();
    if (row < 0 || row >= entries.size())
        return false;
    bool ok = false;
    const quint64 parsedValue = parseValue(entries.at(row).type, value, &ok);
    if (!ok) {
        m_tableNotice = tr("That is not a valid value for %1.").arg(formatAddress(entries.at(row).address));
        emit tableNoticeChanged();
        return false;
    }
    return m_tableModel.updateEntry(row, description.trimmed(), parsedValue);
}

bool Backend::removeEntry(int row) {
    return m_tableModel.removeEntry(row);
}

bool Backend::setEntryFrozen(int row, bool frozen) {
    if (!m_tableModel.setFrozen(row, frozen))
        return false;
    m_freezeFailed = false;
    emit freezeChanged();
    return true;
}

bool Backend::toggleFrozen(int row) {
    const QVector<CheatEntry> entries = m_tableModel.entries();
    if (row < 0 || row >= entries.size())
        return false;
    return setEntryFrozen(row, !entries.at(row).frozen);
}

QVariantMap Backend::entryInfo(int row) const {
    const QVector<CheatEntry> entries = m_tableModel.entries();
    if (row < 0 || row >= entries.size())
        return {};
    const CheatEntry &entry = entries.at(row);
    QVariantMap info;
    info.insert("address", formatAddress(entry.address));
    info.insert("type", int(entry.type));
    info.insert("value", formatValue(entry.type, entry.value));
    info.insert("description", entry.description);
    info.insert("frozen", entry.frozen);
    return info;
}

bool Backend::viewResultInMemory(int row) {
    if (row < 0 || row >= m_resultCount)
        return false;
    const quint64 address = m_resultsModel.resultAt(row).address;
    readMemory(formatAddress(address), 512);
    return true;
}

void Backend::clearTable() {
    m_tableModel.clear();
}

void Backend::onTableEntriesChanged() {
    if (!m_suppressDirty && !m_tableDirty) {
        m_tableDirty = true;
        emit tableStateChanged();
    }
    syncFrozen();
}

void Backend::unfreezeAll(bool suppressDirty) {
    const bool wasSuppressed = m_suppressDirty;
    m_suppressDirty = suppressDirty || m_suppressDirty;
    for (int row = 0; row < m_tableModel.rowCount(); ++row)
        m_tableModel.setFrozen(row, false);
    m_suppressDirty = wasSuppressed;
}

void Backend::syncFrozen() {
    QVector<FreezeWrite> writes;
    for (const CheatEntry &entry : m_tableModel.frozenEntries())
        writes.append({entry.address, entry.type, entry.value});
    if (!m_worker)
        return;
    QMetaObject::invokeMethod(m_worker, "setFrozen", Qt::QueuedConnection,
                              Q_ARG(QVector<FreezeWrite>, writes));
}

void Backend::setTableDirty(bool dirty) {
    if (m_tableDirty == dirty)
        return;
    m_tableDirty = dirty;
    emit tableStateChanged();
}

void Backend::refreshTableList() {
    const QStringList filters{QStringLiteral("*.json")};
    QStringList names;
    const QStringList files = QDir(m_tableDirectory).entryList(filters, QDir::Files, QDir::Name);
    for (const QString &file : files)
        names.append(QFileInfo(file).completeBaseName());
    if (names == m_tableNames)
        return;
    m_tableNames = names;
    emit tableNamesChanged();
}

QString Backend::tablePath(const QString &name) const {
    return m_tableDirectory + '/' + name + ".json";
}

bool Backend::saveTable(const QString &name) {
    const QString safe = TableFile::safeName(name);
    if (safe.isEmpty()) {
        m_tableNotice = tr("Give the table a name without slashes, up to 64 characters.");
        emit tableNoticeChanged();
        return false;
    }
    if (!QDir().mkpath(m_tableDirectory)) {
        m_tableNotice = tr("Cannot create the tables folder %1.").arg(m_tableDirectory);
        emit tableNoticeChanged();
        return false;
    }
    QString error;
    if (!TableFile::save(tablePath(safe), m_attachedName, m_tableModel.entries(), &error)) {
        m_tableNotice = error;
        emit tableNoticeChanged();
        return false;
    }
    m_tableName = safe;
    m_tableNotice = tr("Saved table “%1”.").arg(safe);
    emit tableNoticeChanged();
    setTableDirty(false);
    refreshTableList();
    return true;
}

bool Backend::loadTable(const QString &name) {
    const QString safe = TableFile::safeName(name);
    if (safe.isEmpty() || !QFileInfo::exists(tablePath(safe))) {
        m_tableNotice = tr("That table does not exist.");
        emit tableNoticeChanged();
        return false;
    }
    QString process;
    QVector<CheatEntry> entries;
    QString error;
    if (!TableFile::load(tablePath(safe), &process, &entries, &error)) {
        m_tableNotice = error;
        emit tableNoticeChanged();
        return false;
    }
    m_suppressDirty = true;
    m_tableModel.setEntries(entries);
    m_suppressDirty = false;
    m_tableName = safe;
    setTableDirty(false);
    syncFrozen();
    m_tableNotice = tr("Loaded table “%1”.").arg(safe);
    if (!process.isEmpty()) {
        if (m_attachedName.isEmpty())
            m_tableNotice += QStringLiteral(" ") + tr("It was made for %1.").arg(process);
        else if (process != m_attachedName)
            m_tableNotice += QStringLiteral(" ") + tr("Addresses may differ: it was made for %1, not %2.")
                                                 .arg(process, m_attachedName);
    }
    emit tableNoticeChanged();
    return true;
}

void Backend::newTable() {
    m_suppressDirty = true;
    m_tableModel.clear();
    m_suppressDirty = false;
    m_tableName.clear();
    m_tableNotice.clear();
    setTableDirty(false);
    syncFrozen();
    emit tableNoticeChanged();
}

bool Backend::deleteTable(const QString &name) {
    const QString safe = TableFile::safeName(name);
    if (safe.isEmpty())
        return false;
    if (!QFile::remove(tablePath(safe)))
        return false;
    if (m_tableName == safe) {
        m_tableName.clear();
        m_suppressDirty = true;
        m_tableModel.clear();
        m_suppressDirty = false;
        setTableDirty(false);
        syncFrozen();
    }
    refreshTableList();
    return true;
}

void Backend::showNotice(const QString &text) {
    m_notice = text;
    emit noticeChanged();
    if (!text.isEmpty())
        m_noticeTimer.start();
}

void Backend::refreshNotice() {
    if (m_notice.isEmpty())
        return;
    m_notice.clear();
    emit noticeChanged();
}

void Backend::checkAccess() {
    if (m_attachedPid > 0) {
        showNotice(tr("Detach first: restarting the helper would break the attachment."));
        return;
    }
    QMetaObject::invokeMethod(m_worker, "checkAccess", Qt::QueuedConnection);
    showNotice(tr("Checking access…"));
}

void Backend::runSetup() {
    if (m_helperPath.isEmpty() || !m_canRunSetup)
        return;
    const QString command = QStringLiteral("sudo setcap cap_sys_ptrace=ep %1; printf '\\nDone. Press Enter to close...'; read _")
                                .arg(shellQuote(m_helperPath));
    if (!QProcess::startDetached(QStringLiteral("xdg-terminal-exec"),
                                 {QStringLiteral("sh"), QStringLiteral("-c"), command})) {
        showNotice(tr("Cannot open a terminal. Run the command above yourself."));
        return;
    }
    showNotice(tr("Finish the setup in the terminal, then press Check again."));
}

void Backend::copyText(const QString &text) {
    QGuiApplication::clipboard()->setText(text);
    showNotice(tr("Copied."));
}

QByteArray Backend::parseHexBytes(const QString &text, bool *ok) {
    if (ok)
        *ok = false;
    QString body = text;
    body.remove("0x", Qt::CaseInsensitive);
    body.remove(QRegularExpression(QStringLiteral("[\\s,;:]")));
    if (body.isEmpty() || body.size() % 2 != 0)
        return {};
    QByteArray bytes;
    bytes.reserve(body.size() / 2);
    for (int i = 0; i < body.size(); i += 2) {
        bool good = false;
        const int value = body.mid(i, 2).toInt(&good, 16);
        if (!good)
            return {};
        bytes.append(char(value));
    }
    if (ok)
        *ok = true;
    return bytes;
}

QString Backend::hexDump(quint64 base, const QByteArray &data) {
    QString text;
    for (int offset = 0; offset < data.size(); offset += 16) {
        const int count = std::min(16, int(data.size()) - offset);
        text += QStringLiteral("0x%1  ").arg(base + quint64(offset), 16, 16, QLatin1Char('0'));
        for (int i = 0; i < 16; ++i) {
            if (i < count)
                text += QStringLiteral("%1 ").arg(quint8(data.at(offset + i)), 2, 16, QLatin1Char('0')).toUpper();
            else
                text += QStringLiteral("   ");
            if (i == 7)
                text += QLatin1Char(' ');
        }
        text += QStringLiteral(" |");
        for (int i = 0; i < count; ++i) {
            const uchar byte = uchar(data.at(offset + i));
            text += byte >= 32 && byte < 127 ? QChar(byte) : QLatin1Char('.');
        }
        text += QStringLiteral("|\n");
    }
    return text;
}
void Backend::readMemory(const QString &address, int size) {
    bool ok = false;
    const quint64 parsedAddress = parseAddress(address, &ok);
    if (!ok) {
        m_memoryError = tr("That is not a valid address.");
        emit memoryChanged();
        return;
    }
    size = std::clamp(size, 16, 65536);
    m_memoryBase = parsedAddress;
    m_memorySize = size;
    m_memoryError.clear();
    m_memoryStatus = tr("Reading…");
    emit memoryChanged();
    QMetaObject::invokeMethod(m_worker, "readMemory", Qt::QueuedConnection, Q_ARG(quint64, parsedAddress),
                              Q_ARG(int, size));
}

void Backend::onMemoryRead(quint64 address, const QByteArray &data, const QString &error) {
    if (address != m_memoryBase)
        return;
    if (data.isEmpty()) {
        m_memoryError = error.isEmpty() ? tr("That memory is not readable.") : error;
        m_memoryText.clear();
        m_memoryStatus.clear();
    } else {
        m_memoryText = hexDump(address, data);
        m_memoryError.clear();
        m_memoryStatus = tr("%1 bytes").arg(data.size());
    }
    emit memoryChanged();
}

void Backend::writeMemory(const QString &address, const QString &bytes) {
    if (m_attachedPid <= 0) {
        m_memoryError = tr("Choose a process first.");
        emit memoryChanged();
        return;
    }
    bool ok = false;
    const quint64 parsedAddress = parseAddress(address, &ok);
    if (!ok) {
        m_memoryError = tr("That is not a valid address.");
        emit memoryChanged();
        return;
    }
    const QByteArray data = parseHexBytes(bytes, &ok);
    if (!ok || data.isEmpty()) {
        m_memoryError = tr("Write bytes as pairs of hex digits, like 01 ff 2a.");
        emit memoryChanged();
        return;
    }
    m_writeAddress = parsedAddress;
    m_writeSize = data.size();
    m_memoryError.clear();
    m_memoryStatus = tr("Writing…");
    emit memoryChanged();
    QMetaObject::invokeMethod(m_worker, "writeMemory", Qt::QueuedConnection, Q_ARG(quint64, parsedAddress),
                              Q_ARG(QByteArray, data));
}

void Backend::onMemoryWritten(bool ok, const QString &error) {
    if (!ok) {
        m_memoryError = error;
        m_memoryStatus.clear();
        emit memoryChanged();
        return;
    }
    m_memoryError.clear();
    m_memoryStatus = tr("Written %1 bytes.").arg(m_writeSize);
    emit memoryChanged();
    // Show what actually landed, not what was sent.
    QMetaObject::invokeMethod(this, [this] {
        if (m_writeAddress)
            readMemory(formatAddress(m_writeAddress), 1024);
    }, Qt::QueuedConnection);
}

void Backend::launchProgram(const QString &command) {
    const QStringList parts = QProcess::splitCommand(command.trimmed());
    if (parts.isEmpty()) {
        showNotice(tr("Type a program to launch."));
        return;
    }
    // Deliberately no parent: kook must not take the game down with it when the
    // window closes, and a QProcess destroys its child. A finished process is
    // deleted; one still running when kook exits is left for the OS to reap.
    auto *process = new QProcess;
    process->setProgram(parts.first());
    process->setArguments(parts.mid(1));
    process->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(process, &QProcess::started, this, [this, process, parts] {
        const qint64 pid = process->processId();
        const QString name = parts.first();
        showNotice(tr("Started %1 (PID %2). Pick it, or a game it starts, from the list.")
                       .arg(name)
                       .arg(pid));
        refreshProcesses();
        QTimer::singleShot(1200, this, &Backend::refreshProcesses);
        QTimer::singleShot(3000, this, &Backend::refreshProcesses);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, parts](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            showNotice(tr("Could not start %1: %2").arg(parts.first(), process->errorString()));
            process->deleteLater();
        }
    });
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    process->start();
}