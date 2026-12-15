#include "database/SchemaManager.h"
#include "database/SqlScriptRunner.h"
#include "database/GraphRepository.h"
#include "services/graph/GraphManager.h"
#include <QThreadPool>
#include <QTimer>

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

void testGraphProjection();

class GraphSchemaTest final : public QObject
{
    Q_OBJECT

private slots:
    void projection() { testGraphProjection(); }
    void scheduledBatches();
    void recovery_data();
    void recovery();
    void readsProductionSchema_data();
    void readsProductionSchema();
};

void GraphSchemaTest::recovery_data()
{
    QTest::addColumn<bool>("full");
    QTest::addColumn<bool>("supersede");
    QTest::newRow("patch") << false << false;
    QTest::newRow("full") << true << false;
    QTest::newRow("obsolete failure") << false << true;
}

void GraphSchemaTest::recovery()
{
    using namespace darkeye::graph;
    QFETCH(bool, full);
    QFETCH(bool, supersede);
    QTemporaryDir dir;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(dir.filePath("recovery.db"), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    auto db = connection.database();
    QSqlQuery sql(db);
    QVERIFY(sql.exec("INSERT INTO work(work_id,serial_number) VALUES(1,'A'),(2,'B'),(3,'C')"));
    const auto breakReads = "ALTER TABLE work_actress_relation RENAME TO missing_relation";
    const auto repair = "ALTER TABLE missing_relation RENAME TO work_actress_relation";
    GraphManager manager(db);
    QSignalSpy changed(&manager, &GraphManager::graphChanged);
    QSignalSpy failed(&manager, &GraphManager::loadFailed);
    QSignalSpy initialized(&manager, &GraphManager::initialized);
    QVERIFY(sql.exec(breakReads));
    manager.scheduleInitialize();
    QVERIFY(failed.wait(5000));
    QVERIFY(!manager.isInitialized());
    QVERIFY(manager.isStale());
    QVERIFY(!manager.lastError().isEmpty());
    if (full) QVERIFY(!failed.wait(1100));
    QCOMPARE(failed.size(), 1);
    QCOMPARE(initialized.size(), 0);
    QCOMPARE(changed.size(), 0);
    QVERIFY(sql.exec(repair));
    manager.scheduleFullRefresh();
    QVERIFY(changed.wait(5000));
    QCOMPARE(initialized.size(), 1);
    QVERIFY(!manager.isStale());
    const auto oldNodes = manager.store().nodes();
    const auto oldEdges = manager.store().edges();
    QVERIFY(sql.exec("UPDATE work SET serial_number='X', notes='[[C]]' WHERE work_id=1"));
    QVERIFY(sql.exec(breakReads));
    if (full) manager.scheduleFullRefresh();
    else manager.scheduleRefreshWork(1);
    QCoreApplication::sendPostedEvents(&manager, QEvent::MetaCall);
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    // Add a request before the failed snapshot has been delivered.
    QVERIFY(sql.exec("UPDATE work SET is_deleted=1 WHERE work_id=2"));
    manager.scheduleRefreshWork(2);
    QVERIFY(manager.isStale());
    if (supersede) manager.scheduleFullRefresh();
    QVERIFY(sql.exec(repair));
    const auto checkFailure = connect(&manager, &GraphManager::loadFailed, this, [&] {
        QCOMPARE(manager.store().nodes(), oldNodes);
        QCOMPARE(manager.store().edges(), oldEdges);
        QCOMPARE(changed.size(), 1);
    });
    QVERIFY(changed.wait(5000));
    QVERIFY(!manager.isStale());
    QVERIFY(manager.lastError().isEmpty());
    disconnect(checkFailure);
    QCOMPARE(failed.size(), supersede ? 1 : 2);
    QCOMPARE(changed.size(), 2);
    GraphStore expected;
    QVERIFY(GraphRepository(db).load(expected, &error));
    QCOMPARE(manager.store().nodes(), expected.nodes());
    QCOMPARE(manager.store().edges(), expected.edges());
    if (!full) return;

    // A dormant full failure must stay full when a single ID wakes it. A
    // request arriving after that recovery snapshot still needs another batch.
    QVERIFY(sql.exec("INSERT INTO actress(actress_id) VALUES(81)"));
    QVERIFY(sql.exec(breakReads));
    manager.scheduleFullRefresh();
    QVERIFY(failed.wait(5000));
    QVERIFY(manager.isStale());
    QVERIFY(sql.exec(repair));
    QList<bool> stale;
    connect(&manager, &GraphManager::graphChanged, this, [&] { stale.append(manager.isStale()); });
    manager.scheduleRefreshWork(1);
    QCoreApplication::sendPostedEvents(&manager, QEvent::MetaCall);
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    QVERIFY(sql.exec("UPDATE work SET is_deleted=1 WHERE work_id=3"));
    manager.scheduleRefreshWork(3);
    QTRY_COMPARE(stale.size(), 2);
    QCOMPARE(stale, QList<bool>({true, false}));
    QVERIFY(manager.store().containsNode("a81"));
    QVERIFY(!manager.store().containsNode("w3"));
    QVERIFY(GraphRepository(db).load(expected, &error));
    QCOMPARE(manager.store().nodes(), expected.nodes());
    QCOMPARE(manager.store().edges(), expected.edges());
}

void GraphSchemaTest::scheduledBatches()
{
    using namespace darkeye::graph;
    QTemporaryDir dir;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(dir.filePath("graph.db"), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    auto db = connection.database();
    QSqlQuery sql(db);
    QVERIFY2(sql.exec("WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<50000) "
                      "INSERT INTO work(work_id,serial_number) SELECT i, 'GRAPH-'||i FROM n"),
             qPrintable(sql.lastError().text()));
    GraphManager manager(db);
    QSignalSpy changed(&manager, &GraphManager::graphChanged);
    QSignalSpy failed(&manager, &GraphManager::loadFailed);
    QTimer heartbeat;
    int beats = 0;
    connect(&heartbeat, &QTimer::timeout, this, [&] { ++beats; });
    heartbeat.start(1);
    QElapsedTimer clock;
    clock.start();
    for (int i = 0; i < 100; ++i) manager.scheduleFullRefresh();
    QVERIFY(changed.wait(10000));
    heartbeat.stop();
    qInfo() << "50000 works, full ms" << clock.elapsed() << "heartbeats" << beats;
    QVERIFY(beats > 0);
    QCOMPARE(manager.store().nodes().size(), 50000);

    // Barrier between reading the snapshot and delivering it to the owner.
    auto drainWorker = [&] {
        QCoreApplication::sendPostedEvents(&manager, QEvent::MetaCall);
        return QThreadPool::globalInstance()->waitForDone(10000);
    };
    manager.scheduleRefreshWork(1);
    QVERIFY(drainWorker());
    QVERIFY(sql.exec("UPDATE work SET is_deleted=1 WHERE work_id=2"));
    manager.scheduleFullRefresh();
    QVERIFY(changed.wait(10000));
    QCOMPARE(changed.size(), 2);
    QVERIFY(!manager.store().containsNode("w2"));

    manager.scheduleFullRefresh();
    QVERIFY(drainWorker());
    QVERIFY(sql.exec("UPDATE work SET is_deleted=1 WHERE work_id IN (3,4)"));
    QList<bool> stale;
    connect(&manager, &GraphManager::graphChanged, this, [&] { stale.append(manager.isStale()); });
    for (auto id : {3, 4, 3}) manager.scheduleRefreshWork(id);
    QTRY_COMPARE(changed.size(), 4);
    QCOMPARE(stale, QList<bool>({true, false}));
    QVERIFY(!manager.store().containsNode("w3"));
    QVERIFY(!manager.store().containsNode("w4"));
    GraphStore full;
    QVERIFY(GraphRepository(db).load(full, &error));
    QCOMPARE(manager.store().nodes(), full.nodes());
    QCOMPARE(manager.store().edges(), full.edges());

    QVERIFY(manager.upsertRuntimeNode({"tmp", "temporary", {}}));
    manager.scheduleRefreshWork(1);
    QVERIFY(changed.wait(10000));
    QVERIFY(manager.store().containsNode("tmp"));
    QVERIFY(sql.exec("ALTER TABLE work_actress_relation RENAME TO missing_relation"));
    manager.scheduleFullRefresh();
    QVERIFY(failed.wait(10000));
    QVERIFY(manager.store().containsNode("tmp"));
    QCOMPARE(changed.size(), 6);
    QVERIFY(sql.exec("ALTER TABLE missing_relation RENAME TO work_actress_relation"));
    manager.scheduleFullRefresh();
    QVERIFY(changed.wait(10000));
    QVERIFY(!manager.store().containsNode("tmp"));
    {
        GraphManager closing(db);
        closing.scheduleFullRefresh();
        QCoreApplication::sendPostedEvents(&closing, QEvent::MetaCall);
    }
    QVERIFY(QThreadPool::globalInstance()->waitForDone(10000));
}

void GraphSchemaTest::readsProductionSchema_data()
{
    QTest::addColumn<bool>("migrateLegacy");
    QTest::newRow("fresh") << false;
    QTest::newRow("migrated") << true;
}

void GraphSchemaTest::readsProductionSchema()
{
    QFETCH(bool, migrateLegacy);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QString error;
    QVERIFY2(publicConnection.open(directory.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(privateConnection.open(directory.filePath(QStringLiteral("private.db")), false, &error),
             qPrintable(error));

    if (migrateLegacy)
    {
        QVERIFY2(darkeye::SqlScriptRunner::executeResource(
                     publicConnection.database(), QStringLiteral(":/sql/fixtures/initPublicTable-v1.0.sql"),
                     &error), qPrintable(error));
        QVERIFY2(darkeye::SqlScriptRunner::executeResource(
                     privateConnection.database(), QStringLiteral(":/sql/fixtures/initPrivateTable-v1.0.sql"),
                     &error), qPrintable(error));
    }
    else
    {
        QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                     publicConnection, darkeye::DatabaseKind::Public, &error), qPrintable(error));
        QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                     privateConnection, darkeye::DatabaseKind::Private, &error), qPrintable(error));
    }

    QSqlQuery publicQuery(publicConnection.database());
    for (const QString &statement : {
             QStringLiteral("INSERT INTO actress(actress_id) VALUES(8)"),
             QStringLiteral("INSERT INTO actress_name(actress_id, cn) VALUES(8, '演员')"),
             QStringLiteral("INSERT INTO work(work_id, serial_number, image_url) "
                            "VALUES(42, 'GRAPH-1', 'cover.png')"),
             QStringLiteral("INSERT INTO work_actress_relation(work_id, actress_id) VALUES(42, 8)")})
    {
        QVERIFY2(publicQuery.exec(statement), qPrintable(publicQuery.lastError().text()));
    }
    QSqlQuery privateQuery(privateConnection.database());
    QVERIFY2(privateQuery.exec(QStringLiteral("INSERT INTO favorite_work(work_id, serial_number) "
                                              "VALUES(42, 'GRAPH-1')")),
             qPrintable(privateQuery.lastError().text()));

    if (migrateLegacy)
    {
        QVERIFY2(darkeye::SchemaManager::migrateToCurrent(
                     publicConnection, darkeye::DatabaseKind::Public, &error), qPrintable(error));
        QVERIFY2(darkeye::SchemaManager::migrateToCurrent(
                     privateConnection, darkeye::DatabaseKind::Private, &error), qPrintable(error));
    }

    const darkeye::graph::GraphRepository repository(publicConnection.database(),
                                                    privateConnection.database());
    darkeye::graph::GraphStore store;
    QVERIFY2(repository.load(store, &error), qPrintable(error));
    QVERIFY(store.containsNode(QStringLiteral("a8")));
    QVERIFY(store.containsNode(QStringLiteral("w42")));
    QVERIFY(store.edges().contains({QStringLiteral("w42"), QStringLiteral("a8"), QStringLiteral("cast")}));
    QCOMPARE(repository.imagePathForNode(QStringLiteral("w42")), QStringLiteral("cover.png"));
    QCOMPARE(repository.favoriteWorkNodeIds(&error), QSet<QString>{QStringLiteral("w42")});
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

QTEST_GUILESS_MAIN(GraphSchemaTest)
#include "GraphSchemaTest.moc"
