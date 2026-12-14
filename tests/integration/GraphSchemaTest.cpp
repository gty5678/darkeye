#include "database/SchemaManager.h"
#include "database/SqlScriptRunner.h"
#include "database/GraphRepository.h"
#include "services/GraphManager.h"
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
    void readsProductionSchema_data();
    void readsProductionSchema();
};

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
    for (auto id : {3, 4, 3}) manager.scheduleRefreshWork(id);
    QTRY_COMPARE(changed.size(), 4);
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
