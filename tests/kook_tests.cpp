#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <csignal>

#include "backend.h"
#include "helperclient.h"
#include "localmemory.h"
#include "memorymap.h"
#include "scanner.h"
#include "theme.h"
#include "tablefile.h"
#include "translator.h"
#include "values.h"
#include "worker.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

qint64 parentProcessOf(qint64 pid) {
    QFile status(QStringLiteral("/proc/%1/status").arg(pid));
    if (!status.open(QIODevice::ReadOnly))
        return -1;
    for (const QByteArray &line : status.readAll().split('\n'))
        if (line.startsWith("PPid:"))
            return line.mid(5).trimmed().toLongLong();
    return -1;
}

QJsonObject readJsonLine(QProcess *process) {
    QByteArray line;
    while (!line.contains('\n')) {
        if (!process->waitForReadyRead(5000))
            return {};
        line += process->readAllStandardOutput();
    }
    const int newline = line.indexOf('\n');
    return QJsonDocument::fromJson(line.left(newline)).object();
}

bool resultHasAddress(const QVector<ScanResult> &results, quint64 address) {
    for (const ScanResult &result : results)
        if (result.address == address)
            return true;
    return false;
}

} // namespace

class KookTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        ScanWorker::registerTypes();
    }

    void valuesParseAndFormat() {
        bool ok = false;
        QCOMPARE(parseValue(ValueType::Int32, "-1", &ok), quint64(0xffffffff));
        QVERIFY(ok);
        QCOMPARE(parseValue(ValueType::Int32, "0xFFFFFFFF", &ok), quint64(0xffffffff));
        QVERIFY(ok);
        QCOMPARE(formatValue(ValueType::Int32, 0xffffffff), QString("-1"));
        QCOMPARE(parseValue(ValueType::Int32, "2147483648", &ok), quint64(0));
        QVERIFY(!ok);
        QCOMPARE(parseValue(ValueType::Int64, "-9223372036854775808", &ok), quint64(0x8000000000000000ULL));
        QVERIFY(ok);
        const quint64 oneAndAHalf = parseValue(ValueType::Float, "1.5", &ok);
        QVERIFY(ok);
        QCOMPARE(formatValue(ValueType::Float, oneAndAHalf), QString("1.5"));
        QCOMPARE(parseAddress("0x400000", &ok), quint64(0x400000));
        QVERIFY(ok);
        QCOMPARE(formatAddress(0x400000), QString("0x400000"));
        QCOMPARE(compareValues(ValueType::Int32, 0xffffffff, 1), -1);
        QVERIFY(changedBy(ValueType::Int32, 100, 105, 5));
        QVERIFY(!changedBy(ValueType::Int32, 100, 105, 4));
    }

    void mapsParseARealLine() {
        const QByteArray text =
            "55e6cac6d000-55e6cac6f000 r--p 00000000 00:20 1234 /usr/bin/game\n"
            "7f0000000000-7f0000001000 rw-p 00000000 00:00 0 [heap]\n"
            "7f1000000000-7f1000002000 --xp 00001000 08:01 9 /tmp/a file.so (deleted)\n";
        const QVector<MemoryRegion> regions = parseMaps(text);
        QCOMPARE(regions.size(), 3);
        QCOMPARE(regions[0].name(), QString("game"));
        QVERIFY(regions[0].fileBacked());
        QCOMPARE(regions[1].name(), QString("[heap]"));
        QVERIFY(!regions[1].shared);
        QCOMPARE(regions[2].name(), QString("a file.so (deleted)"));
        QVERIFY(regions[2].executable);
        QVERIFY(regionInScope(regions[1], ScanScope::WritablePrivate, {}));
        QVERIFY(!regionInScope(regions[0], ScanScope::WritablePrivate, {}));
        QVERIFY(mapModules(regions).contains("game"));
    }

    void findsAndChangesAChildsValues() {
        QProcess target;
        target.setProgram(QCoreApplication::applicationDirPath() + "/kook_target");
        target.start();
        QVERIFY(target.waitForStarted(5000));
        const QJsonObject info = readJsonLine(&target);
        QVERIFY2(!info.isEmpty(), "the target did not print its map");
        bool ok = false;
        const quint64 base = parseAddress(info.value("base").toString(), &ok);
        QVERIFY(ok);
        const quint64 i32Address = parseAddress(info.value("i32").toString(), &ok);
        QVERIFY(ok);
        const quint64 i64Address = parseAddress(info.value("i64").toString(), &ok);
        QVERIFY(ok);
        const quint64 floatAddress = parseAddress(info.value("f").toString(), &ok);
        QVERIFY(ok);
        const quint64 size = quint64(info.value("size").toDouble());
        QCOMPARE(size, quint64(1024 * 1024));

        LocalMemoryAccess access;
        QString error;
        QVERIFY2(access.open(target.processId(), &error), qPrintable(error));
        const QVector<MemoryRegion> maps = access.maps(&error);
        QVERIFY(maps.size() > 0);
        bool mapped = false;
        for (const MemoryRegion &region : maps)
            if (region.start <= base && region.end >= base + size)
                mapped = true;
        QVERIFY(mapped);
        // Scan exactly the block the target mapped. The kernel may merge a
        // neighbouring mapping into the same maps line, and the scan must not
        // depend on how much else that line happens to cover.
        MemoryRegion block;
        block.start = base;
        block.end = base + size;
        block.readable = true;
        block.writable = true;
        const QVector<MemoryRegion> one{block};

        FirstScanOptions first;
        first.type = ValueType::Int32;
        first.alignment = 4;
        first.value = 123456;
        ScanStats stats;
        const QVector<ScanResult> results =
            Scanner::firstScan(&access, one, first, &stats, {}, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(resultHasAddress(results, i32Address));
        QCOMPARE(stats.bytesRead, qint64(size));
        QVERIFY(!stats.truncated);

        // A value the type defines, and one that is only a byte pattern.
        FirstScanOptions unknown = first;
        unknown.unknown = true;
        unknown.value = 0;
        const QVector<ScanResult> all = Scanner::firstScan(&access, one, unknown, &stats, {}, &error);
        QCOMPARE(all.size(), int(size / 4));
        QVERIFY(stats.bytesRead >= qint64(size));

        QByteArray newValue(4, Qt::Uninitialized);
        const quint32 changed = 999999;
        std::memcpy(newValue.data(), &changed, 4);
        QVERIFY2(access.write(i32Address, newValue, &error), qPrintable(error));
        QByteArray readBack = access.read(i32Address, 4, &error);
        QCOMPARE(readBack, newValue);

        NextScanOptions next;
        next.comparison = ScanComparison::Changed;
        const QVector<ScanResult> changedResults =
            Scanner::nextScan(&access, one, all, ValueType::Int32, next, &stats, {}, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(changedResults.size(), 1);
        QCOMPARE(changedResults.first().address, i32Address);
        QCOMPARE(changedResults.first().value, quint64(999999));
        QCOMPARE(changedResults.first().previous, quint64(123456));

        next.comparison = ScanComparison::Exact;
        next.operand = 999999;
        const QVector<ScanResult> exact =
            Scanner::nextScan(&access, one, changedResults, ValueType::Int32, next, &stats, {}, &error);
        QCOMPARE(exact.size(), 1);
        QCOMPARE(exact.first().address, i32Address);

        // The target sees the write, so this is no copy-on-write illusion.
        target.write("get-i32\n");
        QVERIFY(target.waitForBytesWritten(2000));
        const QJsonObject answer = readJsonLine(&target);
        QCOMPARE(quint32(answer.value("i32").toInt()), 999999u);
        QVERIFY(resultHasAddress(
            Scanner::firstScan(&access, one,
                               [] {
                                   FirstScanOptions options;
                                   options.type = ValueType::Int64;
                                   options.alignment = 8;
                                   options.value = 0x1234567890LL;
                                   return options;
                               }(),
                               &stats, {}, &error),
            i64Address));
        const quint64 floatBits = parseValue(ValueType::Float, "1.5", &ok);
        FirstScanOptions floatScan;
        floatScan.type = ValueType::Float;
        floatScan.alignment = 4;
        floatScan.value = floatBits;
        QVERIFY(resultHasAddress(Scanner::firstScan(&access, one, floatScan, &stats, {}, &error), floatAddress));

        target.write("quit\n");
        target.waitForFinished(2000);
    }

    void helperStartsAndReportsItsCapability() {
        const QString helper = QCoreApplication::applicationDirPath() + "/kook-helper";
        QVERIFY2(QFileInfo::exists(helper), "build kook-helper beside the tests");
        HelperClient client;
        QString error;
        QVERIFY2(client.start(&error), qPrintable(error));
        QVERIFY(client.isStarted());
        QVERIFY(!client.helperPath().isEmpty());
        // Without the file capability the helper is honest about it, and can
        // only read its own descendants, which the test process is not.
        if (!client.isPrivileged()) {
            QVERIFY2(!client.open(QCoreApplication::applicationPid(), &error), "a helper without caps opened its parent");
        }
    }

    void windowShowsARealScan() {
        // The whole app against a real child process: attach, scan, add a
        // result, read its memory. Also the screenshots for the README.
        QTemporaryDir dir;
        const QString languageFile = dir.path() + "/language";
        if (const QString language = qEnvironmentVariable("KOOK_TEST_LANG"); !language.isEmpty())
            write(languageFile, language.toUtf8() + "\n");
        Translator translator(languageFile);
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.path() + "/tables");

        QProcess target;
        target.setProgram(QCoreApplication::applicationDirPath() + "/kook_target");
        target.start();
        QVERIFY(target.waitForStarted(5000));
        const QJsonObject info = readJsonLine(&target);
        QVERIFY2(!info.isEmpty(), "the target did not print its map");
        bool addressOk = false;
        const quint64 i32Address = parseAddress(info.value("i32").toString(), &addressOk);
        QVERIFY(addressOk);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QTRY_VERIFY_WITH_TIMEOUT(backend.helperChecked(), 5000);
        backend.attach(target.processId());
        QTRY_COMPARE_WITH_TIMEOUT(backend.attachedPid(), qint64(target.processId()), 5000);
        QVERIFY2(backend.attachmentError().isEmpty(), qPrintable(backend.attachmentError()));

        backend.setValueType(2);
        backend.setAlignment(4);
        backend.setScope(0);
        backend.setModule("");
        backend.firstScan("123456", false);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.scanning(), 15000);
        QVERIFY2(backend.scanError().isEmpty(), qPrintable(backend.scanError()));
        QVERIFY(backend.resultCount() > 0);
        QVERIFY(backend.addResult(0));

        // A table entry for the test's known value, frozen to a new one, and
        // the target itself confirms the write landed.
        backend.clearTable();
        QVERIFY(backend.addEntry(formatAddress(i32Address), 2, "777", "health"));
        QVERIFY(backend.setEntryFrozen(0, true));
        QTest::qWait(400);
        target.write("get-i32\n");
        QVERIFY(target.waitForBytesWritten(2000));
        const QJsonObject afterFreeze = readJsonLine(&target);
        QCOMPARE(quint32(afterFreeze.value("i32").toInt()), 777u);

        backend.refreshProcesses();
        QTest::qWait(100);
        if (auto *search = window->findChild<QObject *>("processSearch"))
            search->setProperty("text", "kook_target");
        if (auto *scanField = window->findChild<QObject *>("scanValue"))
            scanField->setProperty("text", "123456");
        QTest::qWait(100);
        if (auto *list = window->findChild<QObject *>("scanResults"))
            list->setProperty("currentIndex", 0);
        if (auto *list = window->findChild<QObject *>("tableList"))
            list->setProperty("currentIndex", 0);

        window->setProperty("tabIndex", 0);
        QTest::qWait(400);
        const QString scanShot = QDir::tempPath() + "/kook-look-scan.png";
        QVERIFY(window->grabWindow().save(scanShot));

        window->setProperty("tabIndex", 1);
        QTest::qWait(400);
        const QString tableShot = QDir::tempPath() + "/kook-look-table.png";
        QVERIFY(window->grabWindow().save(tableShot));

        QVERIFY(backend.viewResultInMemory(0));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.memoryText().isEmpty(), 5000);
        window->setProperty("tabIndex", 2);
        QTest::qWait(400);
        const QString memoryShot = QDir::tempPath() + "/kook-look-memory.png";
        QVERIFY(window->grabWindow().save(memoryShot));

        auto *access = window->findChild<QObject *>("accessDialog");
        QVERIFY(access);
        QMetaObject::invokeMethod(access, "open");
        QTest::qWait(300);
        const QString accessShot = QDir::tempPath() + "/kook-look-access.png";
        QVERIFY(window->grabWindow().save(accessShot));
        QMetaObject::invokeMethod(access, "close");
        QTest::qWait(200);

        auto *add = window->findChild<QObject *>("addDialog");
        QVERIFY(add);
        QMetaObject::invokeMethod(add, "open");
        QTest::qWait(300);
        const QString addShot = QDir::tempPath() + "/kook-look-add.png";
        QVERIFY(window->grabWindow().save(addShot));
        QMetaObject::invokeMethod(add, "close");
        QTest::qWait(200);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        qInfo() << "screenshots:" << scanShot << tableShot << memoryShot << accessShot << addShot;

        target.write("quit\n");
        target.waitForFinished(2000);
        QCoreApplication::removeTranslator(&translator);
    }

    void launchedProgramCanBeAttached() {
        // A game Kook starts is a descendant, so the kernel lets Kook read it
        // without the helper capability. That is the "launch it here" path.
        qputenv("KOOK_DISABLE_HELPER", "1");
        QTemporaryDir dir;
        Backend backend(dir.path() + "/tables");
        QTRY_VERIFY_WITH_TIMEOUT(backend.helperChecked(), 5000);
        backend.launchProgram(QStringLiteral("/usr/bin/sleep 10"));

        qint64 child = -1;
        QElapsedTimer timer;
        timer.start();
        while (child < 0 && timer.elapsed() < 5000) {
            const QStringList entries = QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QString &entry : entries) {
                bool ok = false;
                const qint64 pid = entry.toLongLong(&ok);
                if (!ok || pid <= 0 || parentProcessOf(pid) != QCoreApplication::applicationPid())
                    continue;
                QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
                if (comm.open(QIODevice::ReadOnly) && QString::fromUtf8(comm.readAll()).trimmed() == "sleep") {
                    child = pid;
                    break;
                }
            }
            if (child < 0)
                QTest::qWait(50);
        }
        QVERIFY2(child > 0, "the launched process did not appear as a child");
        backend.attach(child);
        QTRY_COMPARE_WITH_TIMEOUT(backend.attachedPid(), child, 5000);
        QVERIFY2(backend.attachmentError().isEmpty(), qPrintable(backend.attachmentError()));
        backend.detach();
        ::kill(pid_t(child), SIGTERM);
        qunsetenv("KOOK_DISABLE_HELPER");
    }

    void tableFilesRoundTrip() {
        QTemporaryDir dir;
        const QString path = dir.path() + "/health.json";
        CheatEntry entry;
        entry.address = 0x7f4fe3100100ULL;
        entry.type = ValueType::Int32;
        entry.value = 777;
        entry.description = "health";
        entry.frozen = true;
        bool floatOk = false;
        CheatEntry second;
        second.address = 0x7f4fe3100110ULL;
        second.type = ValueType::Double;
        second.value = parseValue(ValueType::Double, "2.25", &floatOk);
        QVERIFY(floatOk);
        QString error;
        QVERIFY2(TableFile::save(path, "kook_target", {entry, second}, &error), qPrintable(error));

        QString process;
        QVector<CheatEntry> loaded;
        QVERIFY2(TableFile::load(path, &process, &loaded, &error), qPrintable(error));
        QCOMPARE(process, QString("kook_target"));
        QCOMPARE(loaded.size(), 2);
        QCOMPARE(loaded[0].address, entry.address);
        QCOMPARE(loaded[0].type, ValueType::Int32);
        QCOMPARE(loaded[0].value, quint64(777));
        QCOMPARE(loaded[0].description, QString("health"));
        // Freezing never comes back on by itself: the address may be stale.
        QVERIFY(!loaded[0].frozen);
        QCOMPARE(formatValue(loaded[1].type, loaded[1].value), QString("2.25"));
        QVERIFY(TableFile::safeName("../escape").isEmpty());
        QVERIFY(TableFile::safeName("a/b").isEmpty());
        QCOMPARE(TableFile::safeName(" My game "), QString("My game"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

};

QTEST_MAIN(KookTests)
#include "kook_tests.moc"