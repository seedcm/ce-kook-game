#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QTimer>

#include "processmodel.h"
#include "resultsmodel.h"
#include "tablemodel.h"
#include "worker.h"

// The window's state and actions. Everything slow (attach, scan, freeze,
// memory reads) goes through ScanWorker on its own thread; this object only
// hands the worker requests and folds its answers into properties and models.
class Backend : public QObject {
    Q_OBJECT

    Q_PROPERTY(QAbstractListModel *processes READ processes CONSTANT)
    Q_PROPERTY(QAbstractListModel *results READ results CONSTANT)
    Q_PROPERTY(QAbstractListModel *table READ table CONSTANT)
    Q_PROPERTY(QString processFilter READ processFilter WRITE setProcessFilter NOTIFY processFilterChanged)
    Q_PROPERTY(bool attaching READ attaching NOTIFY attachingChanged)
    Q_PROPERTY(qint64 attachedPid READ attachedPid NOTIFY attachedChanged)
    Q_PROPERTY(QString attachedName READ attachedName NOTIFY attachedChanged)
    Q_PROPERTY(QString attachmentError READ attachmentError NOTIFY attachmentErrorChanged)
    Q_PROPERTY(bool attachmentNeedsHelper READ attachmentNeedsHelper NOTIFY attachmentErrorChanged)
    Q_PROPERTY(QString accessLabel READ accessLabel NOTIFY helperChanged)
    Q_PROPERTY(QString accessDetail READ accessDetail NOTIFY helperChanged)
    Q_PROPERTY(bool helperFound READ helperFound NOTIFY helperChanged)
    Q_PROPERTY(bool helperReady READ helperReady NOTIFY helperChanged)
    Q_PROPERTY(bool helperChecked READ helperChecked NOTIFY helperChanged)
    Q_PROPERTY(QString helperPath READ helperPath NOTIFY helperChanged)
    Q_PROPERTY(QString helperError READ helperError NOTIFY helperChanged)
    Q_PROPERTY(QString setupCommand READ setupCommand NOTIFY helperChanged)
    Q_PROPERTY(bool canRunSetup READ canRunSetup CONSTANT)
    Q_PROPERTY(QStringList modules READ modules NOTIFY modulesChanged)
    Q_PROPERTY(QString module READ module WRITE setModule NOTIFY scanSettingsChanged)
    Q_PROPERTY(int valueType READ valueType WRITE setValueType NOTIFY scanSettingsChanged)
    Q_PROPERTY(int alignment READ alignment WRITE setAlignment NOTIFY scanSettingsChanged)
    Q_PROPERTY(int scope READ scope WRITE setScope NOTIFY scanSettingsChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanStateChanged)
    Q_PROPERTY(double scanProgress READ scanProgress NOTIFY scanProgressChanged)
    Q_PROPERTY(QString resultsInfo READ resultsInfo NOTIFY resultsInfoChanged)
    Q_PROPERTY(QString scanError READ scanError NOTIFY scanErrorChanged)
    Q_PROPERTY(int resultCount READ resultCount NOTIFY resultsChanged)
    Q_PROPERTY(bool hasResults READ hasResults NOTIFY resultsChanged)
    Q_PROPERTY(bool truncated READ truncated NOTIFY resultsChanged)
    Q_PROPERTY(QString tableName READ tableName NOTIFY tableStateChanged)
    Q_PROPERTY(QStringList tableNames READ tableNames NOTIFY tableNamesChanged)
    Q_PROPERTY(bool tableDirty READ tableDirty NOTIFY tableStateChanged)
    Q_PROPERTY(QString tableNotice READ tableNotice NOTIFY tableNoticeChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(QString memoryText READ memoryText NOTIFY memoryChanged)
    Q_PROPERTY(QString memoryBase READ memoryBase NOTIFY memoryChanged)
    Q_PROPERTY(QString memoryError READ memoryError NOTIFY memoryChanged)
    Q_PROPERTY(QString memoryStatus READ memoryStatus NOTIFY memoryChanged)
    Q_PROPERTY(bool freezeFailed READ freezeFailed NOTIFY freezeChanged)

public:
    explicit Backend(const QString &tableDirectory = {}, QObject *parent = nullptr);
    ~Backend() override;

    QAbstractListModel *processes() { return &m_processModel; }
    QAbstractListModel *results() { return &m_resultsModel; }
    QAbstractListModel *table() { return &m_tableModel; }

    QString processFilter() const { return m_processFilter; }
    void setProcessFilter(const QString &filter);

    bool attaching() const { return m_attaching; }
    qint64 attachedPid() const { return m_attachedPid; }
    QString attachedName() const { return m_attachedName; }
    QString attachmentError() const { return m_attachmentError; }
    bool attachmentNeedsHelper() const { return m_attachmentNeedsHelper; }

    QString accessLabel() const;
    QString accessDetail() const;
    bool helperFound() const { return m_helperFound; }
    bool helperReady() const { return m_helperFound && m_helperPrivileged; }
    bool helperChecked() const { return m_helperChecked; }
    QString helperPath() const { return m_helperPath; }
    QString helperError() const { return m_helperError; }
    QString setupCommand() const;
    bool canRunSetup() const { return m_canRunSetup; }

    QStringList modules() const { return m_modules; }
    QString module() const { return m_module; }
    void setModule(const QString &module);
    int valueType() const { return m_valueType; }
    void setValueType(int type);
    int alignment() const { return m_alignment; }
    void setAlignment(int alignment);
    int scope() const { return m_scope; }
    void setScope(int scope);

    bool scanning() const { return m_scanning; }
    double scanProgress() const { return m_scanProgress; }
    QString resultsInfo() const { return m_resultsInfo; }
    QString scanError() const { return m_scanError; }
    int resultCount() const { return m_resultCount; }
    bool hasResults() const { return m_resultCount > 0; }
    bool truncated() const { return m_truncated; }

    QString tableName() const { return m_tableName; }
    QStringList tableNames() const { return m_tableNames; }
    bool tableDirty() const { return m_tableDirty; }
    QString tableNotice() const { return m_tableNotice; }
    QString notice() const { return m_notice; }

    QString memoryText() const { return m_memoryText; }
    QString memoryBase() const { return formatAddress(m_memoryBase); }
    QString memoryError() const { return m_memoryError; }
    QString memoryStatus() const { return m_memoryStatus; }
    bool freezeFailed() const { return m_freezeFailed; }

    Q_INVOKABLE void refreshProcesses();
    Q_INVOKABLE void attach(qint64 pid);
    Q_INVOKABLE void detach();
    Q_INVOKABLE void clearAttachmentError();

    Q_INVOKABLE void firstScan(const QString &value, bool unknown);
    Q_INVOKABLE void nextScan(int comparison, const QString &value);
    Q_INVOKABLE void cancelScan();
    Q_INVOKABLE void refreshResults();

    Q_INVOKABLE bool addResult(int row);
    Q_INVOKABLE bool addEntry(const QString &address, int type, const QString &value, const QString &description);
    Q_INVOKABLE bool updateEntry(int row, const QString &description, const QString &value);
    Q_INVOKABLE bool removeEntry(int row);
    Q_INVOKABLE bool setEntryFrozen(int row, bool frozen);
    Q_INVOKABLE bool toggleFrozen(int row);
    Q_INVOKABLE QVariantMap entryInfo(int row) const;
    Q_INVOKABLE bool viewResultInMemory(int row);
    Q_INVOKABLE void clearTable();
    Q_INVOKABLE bool saveTable(const QString &name);
    Q_INVOKABLE bool loadTable(const QString &name);
    Q_INVOKABLE void newTable();
    Q_INVOKABLE bool deleteTable(const QString &name);
    Q_INVOKABLE void refreshTableList();

    Q_INVOKABLE void readMemory(const QString &address, int size);
    Q_INVOKABLE void writeMemory(const QString &address, const QString &bytes);

    Q_INVOKABLE void checkAccess();
    Q_INVOKABLE void runSetup();
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void launchProgram(const QString &command);

    static QByteArray parseHexBytes(const QString &text, bool *ok);
    static QString hexDump(quint64 base, const QByteArray &data);

signals:
    void processFilterChanged();
    void attachingChanged();
    void attachedChanged();
    void attachmentErrorChanged();
    void helperChanged();
    void modulesChanged();
    void scanSettingsChanged();
    void scanStateChanged();
    void scanProgressChanged();
    void resultsInfoChanged();
    void scanErrorChanged();
    void resultsChanged();
    void tableStateChanged();
    void tableNamesChanged();
    void tableNoticeChanged();
    void noticeChanged();
    void memoryChanged();
    void freezeChanged();

private slots:
    void onHelperStatus(bool found, bool privileged, const QString &path, const QString &error);
    void onProcessOpened(qint64 pid, const QString &name, const QVector<MemoryRegion> &regions, bool viaHelper);
    void onProcessOpenFailed(const QString &message, bool needsHelper, const QString &helperPath);
    void onProcessClosed();
    void onScanFinished(const ScanSnapshot &snapshot, bool truncated, bool cancelled, qint64 elapsedMs,
                        const QString &note);
    void onScanFailed(const QString &message);
    void onValuesRefreshed(const QVector<quint64> &values);
    void onFreezeFailed(const QString &message);
    void onMemoryRead(quint64 address, const QByteArray &data, const QString &error);
    void onMemoryWritten(bool ok, const QString &error);
    void onTableEntriesChanged();
    void refreshNotice();
    void refreshProcessListIfActive();

private:
    void showNotice(const QString &text);
    void setTableDirty(bool dirty);
    void unfreezeAll(bool suppressDirty);
    void syncFrozen();
    QString tablePath(const QString &name) const;
    void updateAccess();

    ProcessModel m_processModel;
    ResultsModel m_resultsModel;
    TableModel m_tableModel;
    ScanWorker *m_worker = nullptr;
    QThread m_workerThread;
    QTimer m_processTimer;
    QTimer m_noticeTimer;

    QString m_processFilter;
    bool m_attaching = false;
    qint64 m_attachedPid = -1;
    QString m_attachedName;
    QString m_attachmentError;
    bool m_attachmentNeedsHelper = false;

    bool m_helperFound = false;
    bool m_helperPrivileged = false;
    bool m_helperChecked = false;
    QString m_helperPath;
    QString m_helperError;
    bool m_canRunSetup = false;

    QStringList m_modules;
    QString m_module;
    int m_valueType = 2;
    int m_alignment = 4;
    int m_scope = 0;

    bool m_scanning = false;
    double m_scanProgress = 0;
    QString m_resultsInfo;
    QString m_scanError;
    int m_resultCount = 0;
    bool m_truncated = false;

    QString m_tableDirectory;
    QString m_tableName;
    QStringList m_tableNames;
    bool m_tableDirty = false;
    QString m_tableNotice;
    bool m_suppressDirty = false;

    QString m_notice;

    quint64 m_memoryBase = 0;
    int m_memorySize = 0;
    QString m_memoryText;
    QString m_memoryError;
    QString m_memoryStatus;
    bool m_memoryPending = false;

    bool m_freezeFailed = false;
    quint64 m_writeAddress = 0;
    int m_writeSize = 0;
};