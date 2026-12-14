#include "services/ReferenceBatchService.h"
#include "CaptureCoordinator.h"
#include "database/SchemaManager.h"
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

        QThreadPool::globalInstance()->start([path] {
            SqliteConnection worker;
            if (worker.open(path, false))
                (void)WorkRepository(worker.database()).insertSerial("TEST-102");
        });
        QTRY_COMPARE(applied.size(), 1);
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
