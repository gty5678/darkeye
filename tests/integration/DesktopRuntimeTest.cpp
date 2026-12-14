#include "services/ReferenceBatchService.h"
#include "services/GraphManager.h"
#include "services/WorkCoverStorage.h"
#include <QImage>
#include "CaptureCoordinator.h"
#include "database/SchemaManager.h"
#include "database/DatabaseMaintenanceService.h"
#include "database/SqliteConnection.h"
#include "database/repositories/WorkRepository.h"
#include "http/LocalApiServer.h"

#include "database/Transaction.h"
#include "database/repositories/PrivateRepository.h"
#include <QThreadPool>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>

#include <QtTest>

using namespace darkeye;

class DesktopRuntimeTest final : public QObject
{
    Q_OBJECT
private slots:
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
        graph::GraphManager graph(db.database());
        DataChangeNotifier changes;
        changes.observe(db.database(), {});
        changes.connectGraph(&graph);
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
        QVERIFY2(works.updateComplete(work, {}, {}, {}, &error, "OLD-101", path), qPrintable(error));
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
        QTRY_COMPARE_WITH_TIMEOUT(applied.size(), 1, 15000);
        QCOMPARE(failed.size(), 0);
        QVERIFY(WorkRepository(publicDb.database()).findIdBySerial(serial));
        QVERIFY(runtime.capture.scheduler().pendingSerials().isEmpty());
        QSqlQuery inject(publicDb.database());
        QVERIFY(inject.exec(QStringLiteral(
            "CREATE TRIGGER fail_work BEFORE INSERT ON work BEGIN SELECT RAISE(ABORT, 'injected'); END")));
        const auto rejected = QStringLiteral("TEST-003");
        runtime.capture.persistence().persist(rejected, {{QStringLiteral("cn_title"), QStringLiteral("Rejected")}},
                                              {QStringLiteral("cn_title")});
        QTRY_COMPARE(failed.size(), 1);
        QCoreApplication::processEvents();
        QCOMPARE(applied.size(), 1);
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
