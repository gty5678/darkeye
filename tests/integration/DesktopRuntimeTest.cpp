#include "services/collection/ReferenceBatchService.h"
#include "services/graph/GraphManager.h"
#include "services/media/WorkCoverStorage.h"
#include "services/collection/WorkEditingService.h"
#include "database/ResourceJournal.h"
#include <QImage>
#include <QProcess>
#include <QScopeGuard>
#include "../../libs/ui/pages/CoverSourceDraft.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include "CaptureCoordinator.h"
#include "database/SchemaManager.h"
#include "database/DatabaseMaintenanceService.h"
#include "database/SqliteConnection.h"
#include "database/repositories/WorkRepository.h"
#include "http/LocalApiServer.h"

#include "database/Transaction.h"
#include "database/repositories/PrivateRepository.h"
#include <QThreadPool>
#include <QTimer>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>

#include <QtTest>

using namespace darkeye;

class DesktopRuntimeTest final : public QObject
{
    Q_OBJECT
private slots:
    void coverSourceDraftPreservesLocalRemoval()
    {
        CoverSourceDraft draft;
        draft.load({"a", "b"});
        draft.urls.removeAll("a");
        draft.mergeCommitted({"a", "c"}, "a");
        QCOMPARE(draft.urls, QStringList({"b", "c"}));
        QVERIFY(draft.edited());
        draft.stage({"d", "d"}, "d");
        QCOMPARE(draft.pending, QStringList{"d"});
        draft.load({"e"});
        QVERIFY(!draft.dirty());
        QVERIFY(draft.priority.isEmpty());
    }

    void coverOwnershipAcrossProcesses()
    {
        const auto root = qEnvironmentVariable("DARKEYE_TEST_COVER_CHILD");
        if (!root.isEmpty()) {
            QImage image(8, 8, QImage::Format_RGB32);
            image.fill(Qt::red);
            const auto source = QDir(root).filePath("input.png");
            QVERIFY(image.save(source));
            for (const auto &name : {QStringLiteral("owned"), QStringLiteral("changed")}) {
                QString saved, error;
                QVERIFY2(importJpeg(root, source, name, "test", &saved, &error, true), qPrintable(error));
            }
            return;
        }
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto previous = qgetenv("DARKEYE_DATA_DIR");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("DARKEYE_DATA_DIR");
            else qputenv("DARKEYE_DATA_DIR", previous);
        });
        qputenv("DARKEYE_DATA_DIR", dir.path().toUtf8());
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("DARKEYE_TEST_COVER_CHILD", dir.path());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"coverOwnershipAcrossProcesses"});
        QVERIFY(child.waitForFinished());
        QCOMPARE(child.exitCode(), 0);
        QImage replacement(8, 8, QImage::Format_RGB32);
        replacement.fill(Qt::blue);
        QVERIFY(replacement.save(dir.filePath("changed.jpg")));
        SqliteConnection db;
        QString error;
        QVERIFY(db.open(dir.filePath("public.db"), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        WorkEditRequest request;
        request.coverDirectory = dir.path();
        request.work.serialNumber = "OWN-1";
        request.work.imageUrl = "owned.jpg";
        request.work.image2Url = "changed.jpg";
        const auto id = WorkRepository(db.database()).insertComplete(request.work, {}, {}, {}, &error);
        QVERIFY2(id, qPrintable(error));
        request.work.id = *id;
        request.originalCover = QString();
        request.alternateCover = QString();
        const auto saved = saveWorkEdit(db.database(), request);
        QVERIFY2(saved.committed, qPrintable(saved.error));
        QVERIFY(!QFileInfo::exists(dir.filePath("owned.jpg")));
        QVERIFY(QFileInfo::exists(dir.filePath("changed.jpg")));
        QVERIFY(saved.warnings.join(' ').contains("changed.jpg"));
    }

    void unknownCoverOwnershipSurvivesClear()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QString error;
        WorkEditRequest request;
        request.databasePath = dir.filePath("public.db");
        request.coverDirectory = dir.path();
        QVERIFY(db.open(request.databasePath, false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        request.work.serialNumber = "KEEP-1";
        request.work.image2Url = "cover-0123456789abcdef0123456789abcdef.jpg";
        const auto path = dir.filePath(request.work.image2Url);
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(path));
        const auto id = WorkRepository(db.database()).insertComplete(request.work, {}, {}, {}, &error);
        QVERIFY2(id, qPrintable(error));
        request.work.id = *id;
        request.alternateCover = QString();
        const auto result = saveWorkEdit(request);
        QVERIFY2(result.committed, qPrintable(result.error));
        QVERIFY(result.work.image2Url.isEmpty());
        QVERIFY(result.warnings.join(' ').contains(path));
        QVERIFY(QFileInfo::exists(path));
    }

    void replacesOriginalCoverInPlace()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QString error;
        WorkEditRequest request;
        request.databasePath = dir.filePath("public.db");
        request.coverDirectory = dir.filePath("covers");
        request.work.serialNumber = "EDIT-1";
        request.originalCover = dir.filePath("input.png");
        QVERIFY(db.open(request.databasePath, false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        QImage image(12, 12, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(*request.originalCover));
        auto saved = saveWorkEdit(request);
        QVERIFY2(saved.committed, qPrintable(saved.error));
        request.work = saved.work;
        request.expectedSerial = saved.work.serialNumber;
        const QDir covers(request.coverDirectory);
        const auto path = covers.filePath("EDIT-1.jpg");
        image.fill(Qt::blue);
        QVERIFY(image.save(*request.originalCover));
        request.tagIds = {-99};
        QVERIFY(!saveWorkEdit(request).committed);
        QVERIFY(QImage(path).pixelColor(0, 0).red() > 240);
        request.tagIds.clear();
        QVERIFY(db.open(request.databasePath, false, &error, true));
        saved = saveWorkEdit(db.database(), request);
        QVERIFY2(saved.committed, qPrintable(saved.error));
        QCOMPARE(saved.work.imageUrl, QStringLiteral("EDIT-1.jpg"));
        QCOMPARE(covers.entryList(QDir::Files | QDir::Hidden), QStringList{"EDIT-1.jpg"});
        QVERIFY(QImage(path).pixelColor(0, 0).blue() > 240);
        Work shared;
        shared.serialNumber = "SHARED";
        shared.imageUrl = "./EDIT-1.jpg";
        QVERIFY(WorkRepository(db.database()).insertComplete(shared, {}, {}, {}, &error));
        image.fill(Qt::green);
        QVERIFY(image.save(*request.originalCover));
        QVERIFY(!saveWorkEdit(request).committed);
        QVERIFY(QImage(path).pixelColor(0, 0).blue() > 240);
    }

    void editsWorkWithoutWidgets()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QString error;
        WorkEditRequest request;
        request.databasePath = dir.filePath("public.db");
        request.coverDirectory = dir.filePath("covers");
        request.fanartDirectory = dir.filePath("fanart");
        request.work.serialNumber = "EDIT-1";
        request.pendingSources = {"https://example.invalid/2", "https://example.invalid/1"};
        request.prioritySource = request.pendingSources.last();
        request.originalCover = dir.filePath("input.png");
        QVERIFY(db.open(request.databasePath, false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
        QVERIFY(!saveWorkEdit(request).committed);
        QCOMPARE(commits.size(), 0);
        QImage image(12, 12, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(*request.originalCover));
        auto saved = saveWorkEdit(request);
        QVERIFY2(saved.committed, qPrintable(saved.error));
        QCOMPARE(saved.coverSources.first(), request.prioritySource);
        QCOMPARE(commits.size(), 1);
        request.work = saved.work;
        request.expectedSerial = saved.work.serialNumber;
        WorkRepository works(db.database());
        Work shared;
        shared.serialNumber = "SHARED";
        shared.imageUrl = "./" + request.work.imageUrl;
        QVERIFY(works.insertComplete(shared, {}, {}, {}, &error));
        commits.clear();
        image.fill(Qt::blue);
        QVERIFY(image.save(*request.originalCover));
        request.work.serialNumber = "EDIT-2";
        request.tagIds = {-99};
        const auto before = QDir(request.coverDirectory).entryList(QDir::Files);
        QVERIFY(!saveWorkEdit(request).committed);
        QCOMPARE(commits.size(), 0);
        QCOMPARE(QDir(request.coverDirectory).entryList(QDir::Files), before);
        request.tagIds.clear();
        saved = saveWorkEdit(request);
        QVERIFY2(saved.committed, qPrintable(saved.error));
        QCOMPARE(commits.size(), 1);
        QCOMPARE(works.findById(request.work.id)->serialNumber, request.work.serialNumber);
        QVERIFY(QImage(QDir(request.coverDirectory).filePath(shared.imageUrl)).pixelColor(0, 0).red() > 240);
        QVERIFY(QImage(QDir(request.coverDirectory).filePath(saved.work.imageUrl)).pixelColor(0, 0).blue() > 240);
        QVERIFY(!saveAlternateCover(request.databasePath, request.coverDirectory, saved.work,
                                    "../escaped.png", image, &error));
        QVERIFY(!QFileInfo::exists(dir.filePath("escaped.png")));
    }

#ifdef Q_OS_WIN
    void lockedAlternateCoverReportsCleanupAfterCommit()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QString error;
        WorkEditRequest request;
        request.databasePath = dir.filePath("public.db");
        request.coverDirectory = dir.filePath("covers");
        request.work.serialNumber = "LOCK-1";
        QVERIFY(db.open(request.databasePath, false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::red);
        request.alternateCover = dir.filePath("input.png");
        QVERIFY(image.save(*request.alternateCover));
        const auto inserted = saveWorkEdit(request);
        QVERIFY2(inserted.committed, qPrintable(inserted.error));
        const QString path = QDir(request.coverDirectory).filePath(inserted.work.image2Url);
        const HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(handle != INVALID_HANDLE_VALUE);
        const auto close = qScopeGuard([handle] { CloseHandle(handle); });
        request.work = inserted.work;
        request.alternateCover = QString();
        const auto cleared = saveWorkEdit(request);
        QVERIFY2(cleared.committed, qPrintable(cleared.error));
        QVERIFY(cleared.warnings.join(' ').contains(path));
        QVERIFY(QFileInfo::exists(path));
        QVERIFY(WorkRepository(db.database()).findById(request.work.id)->image2Url.isEmpty());
    }
#endif

    void interruptedRestoreIsReadOnlyUntilRepair()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QString error;
        QVERIFY(db.open(dir.filePath("public.db"), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        const ResourceDirectories roots{{"workcovers", dir.filePath("covers")}};
        QVERIFY(QDir().mkpath(roots.value("workcovers")));
        Work work;
        work.serialNumber = "REC-1";
        work.imageUrl = "cover.jpg";
        QVERIFY(WorkRepository(db.database()).insertComplete(work, {}, {}, {}, &error));
        const auto target = QDir(roots.value("workcovers")).filePath(work.imageUrl);
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(target));
        {
            ResourceJournal journal(db.database());
            QVERIFY(journal.isValid());
            image.fill(Qt::blue);
            QVERIFY(image.save(journal.filePath("0"), "PNG"));
            QVERIFY(journal.add("workcovers", work.imageUrl, target, journal.filePath("0"), &error));
            QVERIFY(journal.prepare(&error));
            QVERIFY(QFile::rename(target, journal.filePath("0.old")));
            journal.preserve();
        }
        const QString orphan = QDir(roots.value("workcovers")).filePath("unlisted.jpg");
        QVERIFY(image.save(orphan));
        const auto audit = DatabaseMaintenanceService::inspectLibraryImages(
            db.database(), roots.value("workcovers"), {}, {}, {});
        QVERIFY2(audit.succeeded, qPrintable(audit.message));
        QCOMPARE(audit.extraFiles, 1);
        QCOMPARE(audit.missingFiles, 1);
        QVERIFY(audit.message.contains(orphan));
        QVERIFY(QFileInfo::exists(orphan));
        const auto report = ResourceJournal::inspect(db.database(), roots);
        QVERIFY(report.contains(target));
        QCOMPARE(ResourceJournal::inspect(db.database(), roots), report);
        QVERIFY(!QFileInfo::exists(target));
        ResourceJournal::inspect(db.database(), roots, true);
        QVERIFY(QImage(target).pixelColor(0, 0).red() > 240);
        // A user-supplied replacement remains intact on subsequent repairs.
        QVERIFY(image.save(target));
        ResourceJournal::inspect(db.database(), roots, true);
        QVERIFY(QImage(target).pixelColor(0, 0).blue() > 240);
    }

    void graphReadsCommittedSnapshotWhileWriterIsActive()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QVERIFY(db.open(dir.filePath("public.db"), false));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public));
        QVERIFY(WorkRepository(db.database()).insertSerial("VISIBLE"));
        graph::GraphManager manager(db.database());
        QSignalSpy loaded(&manager, &graph::GraphManager::graphChanged);
        Transaction writer(db.database(), Transaction::Mode::Immediate);
        QVERIFY(writer.isActive());
        QVERIFY(QSqlQuery(db.database()).exec("INSERT INTO work(serial_number) VALUES('PENDING')"));
        const auto connections = QSqlDatabase::connectionNames();
        manager.scheduleInitialize();
        QVERIFY(loaded.wait(5000));
        QCOMPARE(manager.store().nodes().size(), 1);
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
        QVERIFY(writer.commit());
        manager.scheduleFullRefresh();
        QVERIFY(loaded.wait(5000));
        QCOMPARE(manager.store().nodes().size(), 2);
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
    }

    void graphDeliveryStopsWithRuntime()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QString error;
        QVERIFY(db.open(dir.filePath("shutdown.db"), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        settings::Paths paths(dir.path(), dir.filePath("data"));
        const auto connections = QSqlDatabase::connectionNames();
        int deliveries = 0;
        for (bool startWorker : {false, true}) {
            {
                DesktopRuntime runtime(db.database(), {}, paths);
                connect(&runtime.graph, &graph::GraphManager::graphChanged, this, [&] { ++deliveries; });
                runtime.graph.scheduleInitialize();
                if (startWorker)
                    QCoreApplication::sendPostedEvents(&runtime.graph, QEvent::MetaCall);
            }
            QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
            QCoreApplication::processEvents();
            QCOMPARE(deliveries, 0);
            QCOMPARE(QSqlDatabase::connectionNames(), connections);
        }
    }

    void failedGraphPatchRecoversOnNextCommit()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QString error;
        QVERIFY(db.open(dir.filePath("graph.db"), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        WorkRepository works(db.database());
        Work first;
        first.serialNumber = "REF-101";
        const auto id = works.insertComplete(first, {}, {}, {}, &error);
        QVERIFY(id);
        first.id = *id;
        QVERIFY(works.insertSerial("REF-102"));
        settings::Paths paths(dir.path(), dir.filePath(QStringLiteral("data")));
        DesktopRuntime runtime(db.database(), {}, paths);
        auto &graph = runtime.graph;
        QVERIFY(!graph.isInitialized());
        QSignalSpy changed(&graph, &graph::GraphManager::graphChanged);
        QSignalSpy failed(&graph, &graph::GraphManager::loadFailed);
        graph.scheduleInitialize();
        QVERIFY(changed.wait(5000));
        const auto oldNodes = graph.store().nodes();
        const auto oldEdges = graph.store().edges();
        first.notes = "[[REF-102]]";
        QVERIFY(works.updateDetails(first, &error));
        QSqlQuery sql(db.database());
        QVERIFY(sql.exec("ALTER TABLE work_actress_relation RENAME TO missing_relation"));
        QVERIFY(failed.wait(5000));
        QCOMPARE(changed.size(), 1);
        QVERIFY(graph.isStale());
        QCOMPARE(graph.store().nodes(), oldNodes);
        QCOMPARE(graph.store().edges(), oldEdges);
        QVERIFY(sql.exec("ALTER TABLE missing_relation RENAME TO work_actress_relation"));
        QVERIFY(works.insertSerial("REF-103"));
        QVERIFY(changed.wait(5000));
        QVERIFY(!graph.isStale());
        graph::GraphStore full;
        QVERIFY(graph::GraphRepository(db.database()).load(full, &error));
        QVERIFY(!full.edges().isEmpty());
        QCOMPARE(graph.store().nodes(), full.nodes());
        QCOMPARE(graph.store().edges(), full.edges());

        const auto backup = DatabaseMaintenanceService::createBackup(db.database(), dir.filePath("backups"), "graph");
        QVERIFY2(backup.succeeded, qPrintable(backup.message));
        QVERIFY(works.setDeleted(*id, true));
        QVERIFY(changed.wait(5000));
        QVERIFY(graph.store().edges().isEmpty());
        const auto restored = DatabaseMaintenanceService::restoreBackup(db.database(), backup.outputPath);
        QVERIFY2(restored.succeeded, qPrintable(restored.message));
        QVERIFY(changed.wait(5000));
        QCOMPARE(graph.store().nodes(), full.nodes());
        QCOMPARE(graph.store().edges(), full.edges());
        QCOMPARE(changed.size(), 4);
        changed.clear();

        QSignalSpy presentation(&graph, &graph::GraphManager::presentationChanged);
        const auto path = dir.filePath("cover.jpg");
        QImage image(64, 64, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(saveAlternateCover(db.database().databaseName(), dir.path(), first, "cover.jpg", image, &error));
        QTRY_COMPARE(presentation.size(), 1);
        QCOMPARE(changed.size(), 0);
        QVERIFY(!graph.isStale());
        QVERIFY(!QImage(path).isNull());
        first.image2Url = "cover.jpg";
        // A deferred constraint fails at COMMIT, after the file was replaced.
        QVERIFY(sql.exec("CREATE TABLE invalid(id INTEGER REFERENCES work(work_id) DEFERRABLE INITIALLY DEFERRED)"));
        QVERIFY(sql.exec("CREATE TRIGGER reject_cover AFTER UPDATE OF image2_url ON work "
                         "BEGIN INSERT INTO invalid VALUES(-1); END"));
        image.fill(Qt::blue);
        QVERIFY(!saveAlternateCover(db.database().databaseName(), dir.path(), first, "cover.jpg", image, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(QImage(path).pixelColor(0, 0).red() > 240);
        QCoreApplication::processEvents();
        QCOMPARE(presentation.size(), 1);
        QVERIFY(sql.exec("DROP TRIGGER reject_cover"));
        QVERIFY(saveAlternateCover(db.database().databaseName(), dir.path(), first, "cover.jpg", image, &error));
        QTRY_COMPARE(presentation.size(), 2);
        QVERIFY(QImage(path).pixelColor(0, 0).blue() > 240);
        QCOMPARE(changed.size(), 0);
        QVERIFY(!graph.isStale());
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    }

    void nestedRollbackAndFailedCommit()
    {
        QTemporaryDir dir;
        SqliteConnection db;
        QVERIFY(db.open(dir.filePath("data.db"), false));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public));
        WorkRepository works(db.database());
        QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
        Transaction outer(db.database());
        QVERIFY(outer.isActive());
        const auto id = works.insertSerial("KEEP-001");
        QVERIFY(id);
        {
            Transaction inner(db.database(), Transaction::Mode::Savepoint);
            QVERIFY(inner.isActive());
            QVERIFY(works.insertSerial("DROP-002"));
        }
        QVERIFY(outer.commit());
        QCOMPARE(commits.size(), 1);
        QCOMPARE(commits.first()[1].value<DataChangeSet>().workIds, QSet<qint64>{*id});
        QVERIFY(!works.findIdBySerial("DROP-002"));
        QSqlQuery sql(db.database());
        QVERIFY(sql.exec("CREATE TABLE invalid(id INTEGER REFERENCES work(work_id) DEFERRABLE INITIALLY DEFERRED)"));
        {
            Transaction failing(db.database());
            QVERIFY(failing.isActive());
            QVERIFY(works.insertSerial("FAIL-003"));
            QVERIFY(sql.exec("INSERT INTO invalid VALUES(-1)"));
            QVERIFY(!failing.commit());
            QVERIFY(!failing.errorString().isEmpty());
        }
        QVERIFY(!works.findIdBySerial("FAIL-003"));
        QCOMPARE(commits.size(), 1);
        QVERIFY(works.insertSerial("NEXT-004"));
        QCOMPARE(commits.size(), 2);
    }

    void attachedWritesAndLibraryIsolation()
    {
        QTemporaryDir dir;
        SqliteConnection db, personal, unrelated;
        const auto path = dir.filePath("private.db");
        QVERIFY(db.open(dir.filePath("public.db"), false));
        QVERIFY(personal.open(path, false));
        QVERIFY(unrelated.open(dir.filePath("unrelated.db"), false));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public));
        QVERIFY(SchemaManager::initializeEmptyDatabase(personal, DatabaseKind::Private));
        WorkRepository works(db.database());
        Work work;
        work.serialNumber = "OLD-101";
        const auto id = works.insertComplete(work, {}, {}, {});
        QVERIFY(id);
        work.id = *id;
        PrivateRepository records(personal.database());
        QVERIFY(records.addFavoriteWork(*id, work.serialNumber));
        QVERIFY(records.addMasturbationRecord(*id, work.serialNumber, "2026-01-01", {}, 3, {}));
        DataChangeNotifier main, other, shared;
        main.observe(db.database(), personal.database());
        shared.observe(db.database(), unrelated.database());
        other.observe(unrelated.database(), personal.database());
        QSignalSpy both(&main, &DataChangeNotifier::changed);
        QSignalSpy pub(&shared, &DataChangeNotifier::changed);
        QSignalSpy priv(&other, &DataChangeNotifier::changed);
        work.serialNumber = "NEW-101";
        QString error;
        QVERIFY2(works.updateComplete({work, {}, {}, {}, "OLD-101", path}, &error), qPrintable(error));
        QTRY_COMPARE(both.size(), 1);
        QCOMPARE(pub.size(), 1);
        QCOMPARE(priv.size(), 1);
        QCOMPARE(pub.first()[0].value<DataChangeSet>().flags, WorkspaceChanges(WorksChanged));
        const auto personalBatch = priv.first()[0].value<DataChangeSet>();
        QVERIFY(personalBatch.has(PersonalRecordsChanged) && personalBatch.has(WorkFavoritesChanged));
        QVERIFY(!personalBatch.workData());
        QCOMPARE(both.first()[0].value<DataChangeSet>().workIds, QSet<qint64>{*id});
        QVERIFY(works.insertSerial("NEW-102"));
        QVERIFY(!records.addFavoriteWork(1234, ""));
        QTRY_COMPARE(both.size(), 2);
        QCOMPARE(priv.size(), 1);
    }

#ifdef Q_OS_MACOS
    void symlinkedConnection()
    {
        QTemporaryDir dir;
        SqliteConnection db, link;
        const auto file = dir.filePath("library.db");
        const auto alias = dir.filePath("linked.db");
        QVERIFY(db.open(file, false));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public));
        QVERIFY(QFile::link(file, alias));
        QVERIFY(link.open(alias, false));
        DataChangeNotifier changes;
        changes.observe(db.database(), {});
        QSignalSpy batches(&changes, &DataChangeNotifier::changed);
        const auto id = WorkRepository(link.database()).insertSerial("ALIAS-001");
        QVERIFY(id);
        QVERIFY(WorkRepository(db.database()).findById(*id));
        QCoreApplication::processEvents();
        QCOMPARE(batches.size(), 1);
        QCOMPARE(batches.first()[0].value<DataChangeSet>().workIds, QSet<qint64>{*id});
    }
#endif

    void connectionLocalIdentities()
    {
        const auto one = QStringLiteral("memoryOne");
        const auto two = QStringLiteral("memoryTwo");
        {
            auto left = QSqlDatabase::addDatabase("QSQLITE", one);
            auto right = QSqlDatabase::addDatabase("QSQLITE", two);
            left.setDatabaseName(":memory:");
            right.setDatabaseName(":memory:");
            QVERIFY(left.open() && right.open());
            DataChangeNotifier changes;
            changes.observe(left, {});
            QSignalSpy batches(&changes, &DataChangeNotifier::changed);
            DatabaseChanges::record(right, WorksChanged, 1);
            DatabaseChanges::record(left, WorksChanged, 2);
            QTRY_COMPARE(batches.size(), 1);
            QCOMPARE(batches.first()[0].value<DataChangeSet>().workIds, QSet<qint64>{2});
        }
        QSqlDatabase::removeDatabase(one);
        QSqlDatabase::removeDatabase(two);
    }

    void independentScopes()
    {
        DataChangeSet all, exact;
        all.add(ResourcesChanged);
        exact.add(ResourcesChanged, 4);
        exact.add(WorksChanged, 5);
        auto reverse = exact;
        reverse.merge(all);
        all.merge(exact);
        for (auto batch : {all, reverse}) {
            batch.add(ResourcesChanged, 8);
            QVERIFY(batch.allResources && batch.resourceIds.isEmpty());
            QCOMPARE(batch.workIds, QSet<qint64>{5});
            QVERIFY(!batch.fullGraph());
        }
        exact.add(WorksChanged);
        QCOMPARE(exact.resourceIds, QSet<qint64>{4});
        QVERIFY(exact.fullGraph() && !exact.allResources);
        DataChangeSet metadata;
        metadata.add(WorkspaceChanges(ReferencesChanged) | ActorsChanged | ActressMetadataChanged);
        QVERIFY(!metadata.fullGraph());
        metadata.add(SeriesChanged);
        QVERIFY(metadata.fullGraph());
    }

    void workEditDoesNotTriggerExternalTagRefresh()
    {
        QTemporaryDir dir;
        SqliteConnection db, external;
        const auto path = dir.filePath("public.db");
        QVERIFY(db.open(path, false));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public));
        QVERIFY(external.open(path, false));
        WorkRepository works(db.database());
        const auto id = works.insertSerial("EDIT-101");
        QVERIFY(id);
        const auto original = works.findById(*id);
        QVERIFY(original);

        DataChangeNotifier changes;
        changes.observe(db.database(), {});
        QSignalSpy batches(&changes, &DataChangeNotifier::changed);
        auto *timer = changes.findChild<QTimer *>();
        QVERIFY(timer);
        timer->stop();

        WorkEditRequest request;
        request.work = *original;
        request.work.director = "Updated";
        const auto saved = saveWorkEdit(db.database(), request);
        QVERIFY2(saved.committed, qPrintable(saved.error));
        QTRY_COMPARE(batches.size(), 1);
        QCOMPARE(batches.first().first().value<DataChangeSet>().workIds, QSet<qint64>{*id});
        QVERIFY(QMetaObject::invokeMethod(timer, "timeout"));
        QCoreApplication::processEvents();
        QCOMPARE(batches.size(), 1);

        QSqlQuery query(external.database());
        QVERIFY(query.exec("INSERT INTO tag(tag_name) VALUES ('external-tag')"));
        QVERIFY(QMetaObject::invokeMethod(timer, "timeout"));
        QTRY_COMPARE(batches.size(), 2);
        QCOMPARE(batches.last().first().value<DataChangeSet>().flags, WorkspaceChanges(TagsChanged));
    }

    void committedWritesWithoutPages()
    {
        QTemporaryDir temp;
        SqliteConnection db, personal;
        QString error;
        const auto path = temp.filePath("public.db");
        QVERIFY(db.open(path, false, &error));
        QVERIFY(personal.open(temp.filePath("private.db"), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(personal, DatabaseKind::Private, &error));
        DataChangeNotifier changes;
        changes.observe(db.database(), personal.database());
        QSignalSpy applied(&changes, &DataChangeNotifier::pagesUpdated);
        QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
        WorkRepository works(db.database());
        Work first;
        first.serialNumber = "TEST-101";
        {
            Transaction outer(db.database());
            QVERIFY(works.insertComplete(first, {}, {}, {}, &error));
            QCOMPARE(commits.size(), 0);
        }
        QVERIFY(!works.findIdBySerial(first.serialNumber));
        QCOMPARE(commits.size(), 0);
        const auto id = works.insertComplete(first, {}, {}, {}, &error);
        QVERIFY(id);
        QVERIFY(!works.setDeletedMany({*id, 999999}, true, &error));
        QVERIFY(!works.findById(*id)->deleted);
        QVERIFY(works.setDeleted(*id, false));
        QCOMPARE(commits.size(), 1);
        PrivateRepository favorites(personal.database());
        QVERIFY(favorites.addFavoriteWork(*id, first.serialNumber));
        QVERIFY(favorites.addFavoriteWork(*id, first.serialNumber));
        QCOMPARE(commits.size(), 2);
        QTRY_COMPARE(applied.size(), 1);
        auto batch = applied.takeFirst().first().value<DataChangeSet>();
        QCOMPARE(batch.workIds, QSet<qint64>{*id});
        QVERIFY(batch.has(WorkFavoritesChanged) && !batch.fullGraph());

        QThread *delivery = nullptr;
        connect(&changes, &DataChangeNotifier::changed, &changes, [&] { delivery = QThread::currentThread(); });
        QThreadPool::globalInstance()->start([path] {
            SqliteConnection worker;
            if (worker.open(path, false))
                (void)WorkRepository(worker.database()).insertSerial("TEST-102");
        });
        QTRY_COMPARE(applied.size(), 1);
        QCOMPARE(delivery, changes.thread());
        const auto second = works.findIdBySerial("TEST-102");
        QVERIFY(second);
        QCOMPARE(applied.first().first().value<DataChangeSet>().workIds, QSet<qint64>{*second});
    }

    void failedBatchRollsBackEarlierRows()
    {
        QTemporaryDir temp;
        SqliteConnection db;
        QString error;
        QVERIFY(db.open(temp.filePath(QStringLiteral("public.db")), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public, &error));
        const ReferenceRecord first{.kind = ReferenceKind::Maker, .japaneseName = QStringLiteral("First")};
        ReferenceRepository references(db.database());
        const auto before = references.list(ReferenceKind::Maker).size();
        QVERIFY(!references.findByName(first.kind, first.japaneseName));
        ReferenceBatchService batch(db.database());
        QVERIFY(!batch.saveReferences(ReferenceKind::Maker, {}, {first, ReferenceRecord{}}, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(references.list(ReferenceKind::Maker).size(), before);
        QVERIFY(!references.findByName(first.kind, first.japaneseName));
        QVERIFY(batch.saveReferences(ReferenceKind::Maker, {}, {first}, &error));
        QVERIFY(references.findByName(first.kind, first.japaneseName));
    }

    void quickAddDoesNotCreateWorksOnCollectorFailure()
    {
        QTemporaryDir temp;
        settings::Paths paths(temp.path(), temp.filePath(QStringLiteral("data")));
        QVERIFY(paths.ensureRuntimeDirectories());
        SqliteConnection publicDb, privateDb;
        QString error;
        QVERIFY(publicDb.open(paths.publicDatabase(), false, &error));
        QVERIFY(privateDb.open(paths.privateDatabase(), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(publicDb, DatabaseKind::Public, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(privateDb, DatabaseKind::Private, &error));
        CrawlerSettings config;
        config.workApiBaseUrl = QUrl("http://127.0.0.1:0/api/v1/work");
        settings::saveCrawler(config, paths.settingsFile());
        DesktopRuntime runtime(publicDb.database(), privateDb.database(), paths);
        auto &scheduler = runtime.capture.scheduler();
        WorkRepository works(publicDb.database());
        QSignalSpy failed(&scheduler, &CrawlerScheduler::workFailed);
        scheduler.enqueue({" quick-001 ", "QUICK-001", "QUICK-002"});
        QVERIFY(!works.existsSerial("QUICK-001"));
        QVERIFY(!works.existsSerial("QUICK-002"));
        QTRY_VERIFY_WITH_TIMEOUT(!failed.isEmpty(), 5000);
        QVERIFY(!works.existsSerial("QUICK-001"));
        scheduler.enqueue({"DRAFT-001"}, true);
        QVERIFY(!works.existsSerial("DRAFT-001"));
    }

    void captureWithoutWindow()
    {
        QTemporaryDir temp;
        settings::Paths paths(temp.path(), temp.filePath(QStringLiteral("data")));
        QVERIFY(paths.ensureRuntimeDirectories());
        SqliteConnection publicDb, privateDb;
        QString error;
        QVERIFY(publicDb.open(paths.publicDatabase(), false, &error));
        QVERIFY(privateDb.open(paths.privateDatabase(), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(publicDb, DatabaseKind::Public, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(privateDb, DatabaseKind::Private, &error));

        QTcpServer collector;
        QVERIFY(collector.listen(QHostAddress::LocalHost));
        connect(&collector, &QTcpServer::newConnection, this, [&] {
            auto *socket = collector.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                if (!socket->peek(8192).contains("\r\n\r\n")) return;
                socket->readAll();
                const QByteArray body = R"({"ok":true,"data":{"cn_title":"Test"}})";
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
        CrawlerSettings config;
        config.workApiBaseUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/api/v1/work").arg(collector.serverPort()));
        settings::saveCrawler(config, paths.settingsFile());
        LocalApiServer api({});
        DesktopRuntime runtime(publicDb.database(), privateDb.database(), paths);
        runtime.capture.attach(api);
        QSignalSpy applied(&runtime.changes, &DataChangeNotifier::pagesUpdated);
        QSignalSpy failed(&runtime.capture, &CaptureCoordinator::persistenceFailed);
        const auto serial = QStringLiteral("TEST-001");
        emit api.captureOneReceived(serial);
        WorkRepository works(publicDb.database());
        QVERIFY(!works.existsSerial(serial));
        QTRY_VERIFY_WITH_TIMEOUT(runtime.capture.scheduler().pendingSerials().isEmpty(), 15000);
        QTRY_VERIFY(!applied.isEmpty());
        QCOMPARE(failed.size(), 0);
        QVERIFY(works.existsSerial(serial));
        const auto changesBeforeFailure = applied.size();
        QSqlQuery inject(publicDb.database());
        QVERIFY(inject.exec(QStringLiteral(
            "CREATE TRIGGER fail_work BEFORE INSERT ON work BEGIN SELECT RAISE(ABORT, 'injected'); END")));
        const auto rejected = QStringLiteral("TEST-003");
        runtime.capture.persistence().persist(rejected, {{QStringLiteral("cn_title"), QStringLiteral("Rejected")}},
                                              {QStringLiteral("cn_title")});
        QTRY_COMPARE(failed.size(), 1);
        QCoreApplication::processEvents();
        QCOMPARE(applied.size(), changesBeforeFailure);
        QVERIFY(!WorkRepository(publicDb.database()).findIdBySerial(rejected));

        runtime.capture.stop();
        emit api.captureOneReceived(QStringLiteral("TEST-002"));
        QVERIFY(runtime.capture.scheduler().isPaused());
        QVERIFY(runtime.capture.scheduler().pendingSerials().isEmpty());
    }

    void shutdownPreservesUnfinishedTasks()
    {
        QTemporaryDir temp;
        settings::Paths paths(temp.path(), temp.filePath(QStringLiteral("data")));
        QVERIFY(paths.ensureRuntimeDirectories());
        SqliteConnection db;
        QString error;
        QVERIFY(db.open(paths.privateDatabase(), false, &error));
        QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Private, &error));
        const QStringList pending{QStringLiteral("RESTORE-002"),
                                  QStringLiteral("RESTORE-001 · 旧任务缺少字段范围，请重新提交")};
        CrawlerSettings old;
        old.unfinishedSerials = {QStringLiteral("RESTORE-001")};
        settings::saveCrawler(old, paths.settingsFile());
        {
            DesktopRuntime runtime({}, db.database(), paths);
            QVERIFY(runtime.capture.scheduler().isPaused());
            runtime.capture.scheduler().enqueue({QStringLiteral("RESTORE-002")});
            runtime.capture.stop();
            QVERIFY(runtime.capture.scheduler().hasTaskStore());
            QCOMPARE(runtime.capture.scheduler().pendingSerials(), pending);
            QVERIFY(settings::crawler(paths.settingsFile()).unfinishedSerials.isEmpty());
        }
        DesktopRuntime reopened({}, db.database(), paths);
        reopened.capture.stop();
        QCOMPARE(reopened.capture.scheduler().pendingSerials(), pending);
    }

    void coalescesChangesAndDropsClosedSubscribers()
    {
        DataChangeNotifier changes;
        QSignalSpy applied(&changes, &DataChangeNotifier::pagesUpdated);
        QObject closing;
        int calls = 0;
        connect(&changes, &DataChangeNotifier::changed, &closing, [&] { ++calls; });
        changes.publish(WorksChanged, 11);
        changes.publish(WorksChanged, 11);
        changes.publish(WorksChanged, 12);
        changes.unsubscribe(&closing);
        QCOMPARE(applied.size(), 0);
        QTRY_COMPARE(applied.size(), 1);
        QCOMPARE(calls, 0);
        const auto batch = applied.takeFirst().first().value<DataChangeSet>();
        QCOMPARE(batch.workIds, (QSet<qint64>{11, 12}));
        QVERIFY(!batch.fullGraph());

        changes.publish(WorksChanged, 13);
        changes.publish(WorksChanged);
        changes.publish(WorksChanged, 14);
        changes.publish(TagsChanged);
        QTRY_COMPARE(applied.size(), 1);
        const auto all = applied.takeFirst().first().value<DataChangeSet>();
        QVERIFY(all.allWorks && all.fullGraph() && all.has(TagsChanged));
        QVERIFY(all.workIds.isEmpty());
    }

    void changesDuringDeliveryStartAnotherBatch()
    {
        DataChangeNotifier changes;
        QSignalSpy applied(&changes, &DataChangeNotifier::pagesUpdated);
        connect(&changes, &DataChangeNotifier::changed, this, [&](const DataChangeSet &batch) {
            if (batch.has(WorksChanged)) changes.publish(ActressFavoritesChanged);
        });
        changes.publish(WorksChanged, 42);
        QTRY_COMPARE(applied.size(), 2);
        QCOMPARE(applied.first().first().value<DataChangeSet>().workIds, QSet<qint64>{42});
        QVERIFY(!applied.last().first().value<DataChangeSet>().fullGraph());
        QVERIFY(applied.last().first().value<DataChangeSet>().has(ActressFavoritesChanged));
    }
};

QTEST_GUILESS_MAIN(DesktopRuntimeTest)
#include "DesktopRuntimeTest.moc"
