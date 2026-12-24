#include "settings/Paths.h"
#include "QtTestEntry.h"
#include "database/DataChangeSet.h"

#include "crawler/CollectorClient.h"
#include "crawler/CrawlerScheduler.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/PersonRepository.h"
#include "services/capture/ActressSyncService.h"
#include "services/capture/TopActressSyncService.h"
#include "services/capture/CrawlerPersistenceService.h"
#include "database/repositories/WorkRepository.h"
#include "settings/Settings.h"

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSqlQuery>
#include <QSqlError>
#include <cstdlib>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>
#include <functional>

namespace
{

class FakeCollector final : public QObject
{
public:
    explicit FakeCollector(QByteArray responseBody, int status = 200)
        : m_responseBody(std::move(responseBody)), m_status(status)
    {
        connect(&m_server, &QTcpServer::newConnection, this,
                [this]
                {
                    QTcpSocket *socket = m_server.nextPendingConnection();
                    connect(socket, &QTcpSocket::readyRead, this,
                            [this, socket]
                            {
                                m_request += socket->readAll();
                                if (!m_request.contains("\r\n\r\n"))
                                    return;
                                if (beforeReply)
                                    beforeReply();
                                const QByteArray reason = m_status == 200
                                                              ? QByteArrayLiteral("OK")
                                                              : QByteArrayLiteral("Error");
                                const QByteArray response =
                                    QByteArrayLiteral("HTTP/1.1 ") + QByteArray::number(m_status) +
                                    QByteArrayLiteral(" ") + reason +
                                    QByteArrayLiteral("\r\nContent-Type: application/json\r\n"
                                                      "Connection: close\r\nContent-Length: ") +
                                    QByteArray::number(m_responseBody.size()) +
                                    QByteArrayLiteral("\r\n\r\n") + m_responseBody;
                                socket->write(response);
                                socket->disconnectFromHost();
                            });
                });
        if (!m_server.listen(QHostAddress::LocalHost, 0))
            qFatal("Cannot start fake collector: %s", qPrintable(m_server.errorString()));
    }

    [[nodiscard]] QUrl url(const QString &path) const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path));
    }

    [[nodiscard]] QByteArray requestLine() const
    {
        return m_request.left(m_request.indexOf("\r\n"));
    }

    std::function<void()> beforeReply;

private:
    QTcpServer m_server;
    QByteArray m_responseBody;
    QByteArray m_request;
    int m_status = 200;
};

QByteArray json(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

class CollectorClientTest final : public QObject
{
    Q_OBJECT

private slots:
    void sharedQueue();
    void migrateQueue();
    void recoverCommittedWork();
    void encodesActressPathAndQuery();
    void exposesHttpDetailError();
    void restoresUnfinishedCrawlFromSettings();
    void restoresCapturedTaskFromSqlite_data();
    void restoresCapturedTaskFromSqlite();
    void holdsLegacyTasksForReviewAndClearsThem();
    void keepsWorkFieldsAliveAfterSynchronousCompletion();
    void syncsActressBirthplace();
    void respectsActressAvatarLock_data();
    void respectsActressAvatarLock();
    void syncsOnlyFirstFiftyPopularActresses();
};

void CollectorClientTest::sharedQueue()
{
    using namespace darkeye;
    QTemporaryDir root;
    settings::Paths paths(root.path(), root.filePath("data"));
    QVERIFY(paths.ensureRuntimeDirectories());
    SqliteConnection db;
    QVERIFY(db.open(paths.privateDatabase()));
    QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Private));
    const auto args = [&](QStringList command) {
        return QStringList{"--data-dir", paths.dataDirectory(), "crawl", "--json"} + command;
    };
    const auto result = [](QProcess &cli) {
        if (!cli.waitForFinished(10000)) return QJsonObject{};
        const auto json = QJsonDocument::fromJson(cli.readAllStandardOutput()).object();
        if ((cli.exitCode() == 0) != json["ok"].toBool()) return QJsonObject{};
        if (!json["ok"].toBool()) qInfo() << json;
        return json;
    };
    const auto run = [&](QStringList command) {
        QProcess cli;
        cli.start(DARKEYE_CLI, args(command));
        return result(cli);
    };
    QSqlQuery old(db.database());
    QVERIFY(old.exec("PRAGMA user_version=2"));
    QVERIFY(old.exec("DROP TABLE crawl_queue"));
    QCOMPARE(run({"list"})["code"].toString(), "QUEUE_NOT_READY");
    QVERIFY(SchemaManager::migrateToCurrent(db, DatabaseKind::Private));
    QVERIFY(run({"list"})["ok"].toBool());
    FakeCollector server(json({{"ok",true},{"data",QJsonObject{{"jp_title","test"}}}}));
    const auto url = server.url("/api/v1/work");
    {
        CrawlerScheduler scheduler(url, {}, nullptr, db.database());
        QVERIFY(scheduler.hasTaskStore());
        scheduler.pause();
        CrawlerScheduler second(url, {}, nullptr, db.database());
        QVERIFY(!second.hasTaskStore());
        QProcess first, duplicate;
        first.start(DARKEYE_CLI, args({"add","test-001","--fields","cover,jp_title"}));
        duplicate.start(DARKEYE_CLI, args({"add","TEST-001","--fields","jp_title,cover"}));
        const auto id = result(first)["task_id"].toString();
        QVERIFY(!id.isEmpty());
        QCOMPARE(result(duplicate)["task_id"].toString(), id);
        QCOMPARE(run({"add","TEST-001"})["code"].toString(), "CONFLICT");
        QCOMPARE(run({"add","TEST-001","--fields","cover,jp_title","--preview"})["code"].toString(), "CONFLICT");
        QCOMPARE(run({"add","TEST-002","--fields","invalid"})["code"].toString(), "INVALID_PARAMS");
        const auto another = run({"add","TEST-002","--preview"})["task_id"].toString();
        QVERIFY(!another.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.queuedCount(), 2, 5000);
        QVERIFY(server.requestLine().isEmpty());
        QVERIFY(scheduler.isPaused());
        QSignalSpy fetched(&scheduler, &CrawlerScheduler::workFetched);
        scheduler.resume();
        QTRY_COMPARE(fetched.size(), 1);
        QCOMPARE(fetched.first()[0].toString(), "TEST-001");
        QCOMPARE(run({"cancel",id})["code"].toString(), "CONFLICT");
        QCOMPARE(run({"status",id})["status"].toString(), "running");
        const auto late = run({"add","TEST-003"})["task_id"].toString();
        scheduler.complete("TEST-001", true);
        QCOMPARE(run({"status",id})["status"].toString(), "succeeded");
        QCOMPARE(run({"cancel",another})["status"].toString(), "cancelled");
        QCOMPARE(run({"status",late})["status"].toString(), "queued");
        QCOMPARE(run({"list"})["finished"].toArray().size(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.queuedCount(), 1, 5000);
        QCOMPARE(fetched.size(), 1);
        scheduler.pause(true);

        // A separate CLI process races the desktop for the same queued row.
        CrawlTaskRepository queue(db.database());
        QString error;
        CrawlTask race;
        race.serialNumber = "TEST-006";
        QVERIFY(queue.submit(race, false, false, error));
        QProcess cancel;
        cancel.start(DARKEYE_CLI, args({"cancel",race.taskId}));
        QVERIFY(cancel.waitForStarted());
        const bool claimed = queue.claim(race.taskId, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto answer = result(cancel);
        if (claimed) {
            QCOMPARE(answer["code"].toString(), "CONFLICT");
            race.status = "succeeded";
            QVERIFY(queue.checkpoint(race, error));
        } else {
            QCOMPARE(answer["status"].toString(), "cancelled");
        }
        QCOMPARE(run({"list"})["finished_limit"].toInt(), 50);
    }
    const auto offline = run({"add","TEST-004"})["task_id"].toString();
    QVERIFY(!offline.isEmpty());
    CrawlerScheduler reopened(url, {}, nullptr, db.database());
    QVERIFY(reopened.isPaused());
    QCOMPARE(reopened.pendingSerials(), QStringList{"TEST-004"});
    QCOMPARE(run({"cancel",offline})["status"].toString(), "cancelled");
    reopened.resume();
    QCOMPARE(reopened.queuedCount(), 0);
    QSignalSpy autoFetched(&reopened, &CrawlerScheduler::workFetched);
    const auto live = run({"add","TEST-005","--preview"})["task_id"].toString();
    QVERIFY(!live.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(autoFetched.size(), 1, 5000);
    QVERIFY(reopened.currentTask().confirmBeforeWrite);
    reopened.requireReview("TEST-005", "not approved");
    reopened.complete("TEST-005", false);
    QCOMPARE(run({"status",live})["status"].toString(), "review");
    QCOMPARE(run({"cancel",live})["code"].toString(), "CONFLICT");

    // History pruning must leave pending review tasks intact.
    QSqlQuery history(db.database());
    QVERIFY(history.exec("WITH RECURSIVE seq(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM seq WHERE n<501) "
                         "INSERT INTO crawl_queue(task_id,serial,position,descriptor,status) "
                         "SELECT 'old-'||n,'OLD-'||n,n,json_object('serial','OLD-'||n),'queued' FROM seq"));
    const auto pending = run({"list"})["pending"].toArray();
    QSet<QString> ids;
    for (const auto &task : pending)
        ids.insert(task.toObject()["task_id"].toString());
    QCOMPARE(ids.size(), pending.size());
    QVERIFY(ids.contains(live));
    for (int n = 1; n <= 501; ++n)
        QVERIFY(ids.contains("old-" + QString::number(n)));
    QVERIFY(history.exec("UPDATE crawl_queue SET status='cancelled' WHERE task_id LIKE 'old-%'"));
    QVERIFY(history.exec("SELECT count(*) FROM crawl_queue WHERE status IN ('succeeded','failed','cancelled')"));
    QVERIFY(history.next());
    QCOMPARE(history.value(0).toInt(), 500);
    QCOMPARE(run({"list"})["finished"].toArray().size(), 50);
    history.finish();
    QCOMPARE(run({"status",live})["status"].toString(), "review");
}

void CollectorClientTest::migrateQueue()
{
    using namespace darkeye;
    QTemporaryDir root;
    SqliteConnection db;
    QVERIFY(db.open(root.filePath("old.db")));
    QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Private));
    QSqlQuery q(db.database());
    QVERIFY(q.exec("PRAGMA user_version=2"));
    QVERIFY(q.exec("DROP TABLE crawl_queue"));
    QVERIFY(q.exec("CREATE TABLE crawl_task(task_id TEXT PRIMARY KEY,position INTEGER,descriptor TEXT)"));
    QVERIFY(q.exec(R"(INSERT INTO crawl_task VALUES
        ('second',2,'{"serial":"X-2","gui":true,"fields":["director"],"update_mode":"selected"}'),
        ('first',1,'{"serial":"X-1","gui":false,"fields":["cover"],"update_mode":"selected",
                     "retries":2,"cover_only":true,"payload":{"jp_title":"saved"}}'),
        ('third',3,'{"serial":"X-3"}'))"));
    QString error;
    QVERIFY2(SchemaManager::migrateToCurrent(db, DatabaseKind::Private, &error), qPrintable(error));
    QCOMPARE(db.schemaVersion(), QStringLiteral("3"));
    const auto rows = CrawlTaskRepository(db.database()).list(true, 0, error);
    QCOMPARE(rows.size(), 3);
    QCOMPARE(rows[0].taskId, "first");
    QCOMPARE(rows[0].retryCount, 2);
    QVERIFY(rows[0].coverOnly);
    QCOMPARE(rows[0].payload["jp_title"].toString(), "saved");
    QVERIFY(rows[1].withGui);
    QVERIFY(rows[1].selectedFields.contains("director"));
    QCOMPARE(rows[2].status, "review");
    const auto oldObjectsGone = [&] {
        if (!q.exec("SELECT count(*) FROM sqlite_master WHERE name IN ('crawl_task','crawl_task_legacy')")
            || !q.next()) return false;
        const bool gone = q.value(0).toInt() == 0;
        q.finish();
        return gone;
    };
    QVERIFY(oldObjectsGone());

    // Simulate the first P4 release, including an archived task no longer in the live queue.
    QVERIFY(q.exec("CREATE TABLE crawl_task_legacy(task_id TEXT PRIMARY KEY,position INTEGER,descriptor TEXT)"));
    QVERIFY(q.exec(R"(INSERT INTO crawl_task_legacy VALUES ('obsolete',0,'{"serial":"X-4"}'))"));
    QVERIFY(q.exec("CREATE VIEW crawl_task AS SELECT task_id,position,descriptor FROM crawl_queue WHERE 0"));
    CrawlTaskRepository queue(db.database());
    QVERIFY(q.exec("PRAGMA user_version=2"));
    QVERIFY2(SchemaManager::migrateToCurrent(db, DatabaseKind::Private, &error), qPrintable(error));
    QVERIFY(oldObjectsGone());
    QCOMPARE(queue.list(true, 0, error).size(), 3);
    QVERIFY2(SchemaManager::migrateToCurrent(db, DatabaseKind::Private, &error), qPrintable(error));
    QVERIFY(oldObjectsGone());

    // A failed import must roll back without dropping the source table.
    QVERIFY(q.exec("CREATE TABLE crawl_task(task_id TEXT PRIMARY KEY,position INTEGER,descriptor TEXT)"));
    QVERIFY(q.exec("INSERT INTO crawl_task VALUES ('broken',0,'{}')"));
    QVERIFY(q.exec("PRAGMA user_version=2"));
    QVERIFY(!SchemaManager::migrateToCurrent(db, DatabaseKind::Private, &error));
    QCOMPARE(db.schemaVersion(), QStringLiteral("2"));
    QVERIFY(q.exec("SELECT task_id FROM crawl_task"));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), "broken");
}

void CollectorClientTest::recoverCommittedWork()
{
    using namespace darkeye;
    const auto child = qEnvironmentVariable("DARKEYE_QUEUE_CRASH_TEST");
    if (!child.isEmpty()) {
        SqliteConnection db;
        QVERIFY(db.open(QDir(child).filePath("private.db")));
        CrawlTaskRepository queue(db.database());
        QString error;
        const auto rows = queue.list(true, 0, error);
        QCOMPARE(rows.size(), 1);
        auto task = rows.first();
        QVERIFY(queue.claim(task.taskId, error));
        task.status = "running";
        task.payload = {{"jp_title","original"},{"cover_url_list",QJsonArray{"https://example.test/cover.jpg"}}};
        QVERIFY(queue.checkpoint(task, error));
        CrawlerPersistenceService writer(QDir(child).filePath("public.db"), child, {}, TranslationSettings{});
        connect(&writer, &CrawlerPersistenceService::workPersisted, this, [] { std::_Exit(77); });
        writer.persistQueued(task);
        QFAIL("Expected exit immediately after public commit");
    }
    QTemporaryDir root;
    SqliteConnection db, works;
    QVERIFY(db.open(root.filePath("private.db")));
    QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Private));
    QVERIFY(works.open(root.filePath("public.db")));
    QVERIFY(SchemaManager::initializeEmptyDatabase(works, DatabaseKind::Public));
    CrawlTaskRepository queue(db.database());
    QString error;
    QVERIFY(queue.initialize({}, error));
    CrawlTask task{"CRASH-001", false, {"jp_title","cover"}};
    QVERIFY(queue.submit(task, false, false, error));
    QProcess worker;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("DARKEYE_QUEUE_CRASH_TEST", root.path());
    worker.setProcessEnvironment(env);
    worker.start(QCoreApplication::applicationFilePath(), {"CollectorClientTest","recoverCommittedWork"});
    QVERIFY(worker.waitForFinished(15000));
    QVERIFY2(worker.exitCode() == 77, worker.readAllStandardOutput().constData());
    QSqlQuery q(works.database());
    QVERIFY(q.exec("UPDATE work SET jp_title='manual'"));
    QCOMPARE(q.numRowsAffected(), 1);
    QByteArray png;
    QBuffer buffer(&png);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QImage image(48, 64, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QVERIFY(image.save(&buffer,"PNG"));
    FakeCollector proxy(json({{"success",true},{"image",QString::fromLatin1(png.toBase64())},
                              {"width",48},{"height",64}}));
    CrawlerScheduler scheduler({}, {}, nullptr, db.database());
    CrawlerPersistenceService writer(root.filePath("public.db"), root.path(),
                                      proxy.url("/api/v1/image"), TranslationSettings{});
    connect(&scheduler, &CrawlerScheduler::workFetched, this, [&] { writer.persistQueued(scheduler.currentTask()); });
    connect(&writer, &CrawlerPersistenceService::finished, &scheduler, &CrawlerScheduler::complete);
    QSignalSpy finished(&writer, &CrawlerPersistenceService::finished);
    scheduler.resume();
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
    QVERIFY2(finished.first()[1].toBool(), qPrintable(finished.first()[2].toString()));
    QCOMPARE(queue.find(task.taskId,error)->status, "succeeded");
    QVERIFY(q.exec("SELECT jp_title,image_url FROM work") && q.next());
    QCOMPARE(q.value(0).toString(), "manual");
    QVERIFY(!q.value(1).toString().isEmpty());
    QVERIFY(!q.next());
    QVERIFY(q.exec("SELECT cover_pending FROM crawl_receipt") && q.next());
    QCOMPARE(q.value(0).toInt(), 0);
}

void CollectorClientTest::encodesActressPathAndQuery()
{
    FakeCollector server(
        json({{QStringLiteral("ok"), true}, {QStringLiteral("data"), QJsonObject{}}}));
    darkeye::CollectorClient client({}, server.url(QStringLiteral("/api/v1/actress")), {});
    QSignalSpy finished(&client, &darkeye::CollectorClient::requestFinished);

    const quint64 requestId =
        client.fetchActress(QStringLiteral("葵 つかさ"), QStringLiteral("/detail?id=12"));
    QVERIFY(finished.wait(2000));
    QCOMPARE(finished.first().at(0).toULongLong(), requestId);
    QCOMPARE(finished.first().at(1).value<darkeye::CollectorRequestKind>(),
             darkeye::CollectorRequestKind::Actress);
    QVERIFY(finished.first().at(2).toBool());
    const QByteArray requestLine = server.requestLine();
    QVERIFY(requestLine.startsWith("GET /api/v1/actress/%E8%91%B5%20%E3%81%A4"));
    const QUrl requestUrl = QUrl::fromEncoded(requestLine.split(' ').value(1));
    QCOMPARE(QUrlQuery(requestUrl).queryItemValue(QStringLiteral("minnano_url"), QUrl::FullyDecoded),
             QStringLiteral("/detail?id=12"));
}

void CollectorClientTest::exposesHttpDetailError()
{
    FakeCollector server(json({{QStringLiteral("detail"), QJsonArray{QStringLiteral("字段无效")}}}),
                         422);
    darkeye::CollectorClient client({}, {}, server.url(QStringLiteral("/api/v1/top-actresses")));
    QSignalSpy finished(&client, &darkeye::CollectorClient::requestFinished);

    QVERIFY(client.fetchTopActresses() > 0);
    QVERIFY(finished.wait(2000));
    QVERIFY(!finished.first().at(2).toBool());
    QCOMPARE(finished.first().at(4).toString(), QStringLiteral("[\"字段无效\"]"));
    QCOMPARE(finished.first().at(5).toInt(), 422);
}

void CollectorClientTest::keepsWorkFieldsAliveAfterSynchronousCompletion()
{
    const QString serial = QStringLiteral("TEST-001");
    const QString field = QStringLiteral("director");
    const QJsonObject avbase{
        {QStringLiteral("fanza_video_ids"), QJsonArray{QStringLiteral("1start00237")}},
        {QStringLiteral("mgs_ids"), QJsonArray{QStringLiteral("older-id")}}};
    FakeCollector server(json({
        {QStringLiteral("ok"), true},
        {QStringLiteral("data"), QJsonObject{{field, QStringLiteral("Test")},
                                            {QStringLiteral("mgs_id"), QStringLiteral("107START-237")}}},
        {QStringLiteral("per_site"), QJsonObject{{QStringLiteral("avbase"), avbase}}}}));
    darkeye::CrawlerScheduler scheduler(server.url(QStringLiteral("/api/v1/work")));
    bool received = false;
    connect(&scheduler, &darkeye::CrawlerScheduler::workFetched, this,
            [&scheduler](const QString &finishedSerial) { scheduler.complete(finishedSerial, true); });
    connect(&scheduler, &darkeye::CrawlerScheduler::workFetched, this,
            [&](const QString &finishedSerial, const QJsonObject &data, const QSet<QString> &fields,
                bool withGui)
            {
                received = true;
                QVERIFY(scheduler.activeTasks().isEmpty());
                QCOMPARE(finishedSerial, serial);
                QVERIFY(withGui);
                QVERIFY(fields.contains(field));
                QCOMPARE(fields.size(), 1);
                QCOMPARE(data.value(QStringLiteral("fanza_video_id")).toString(),
                         QStringLiteral("1start00237"));
                QCOMPARE(data.value(QStringLiteral("mgs_id")).toString(), QStringLiteral("107START-237"));
            });
    scheduler.enqueue({serial}, true, {field}, true);
    QTRY_VERIFY(received);
}

void CollectorClientTest::restoresCapturedTaskFromSqlite_data()
{
    QTest::addColumn<bool>("withGui");
    QTest::addColumn<bool>("coverOnly");
    QTest::newRow("background-write-failed") << false << false;
    QTest::newRow("editor-fields") << true << false;
    QTest::newRow("cover-write-failed") << false << true;
}

void CollectorClientTest::restoresCapturedTaskFromSqlite()
{
    using namespace darkeye;
    QFETCH(bool, withGui);
    QFETCH(bool, coverOnly);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("private.db"));
    const QString serial = QStringLiteral("TEST-001");
    const QSet<QString> fields{QStringLiteral("cover")};
    const QJsonObject captured{{QStringLiteral("cover_url_list"),
                                QJsonArray{QStringLiteral("https://example.test/cover.jpg")}}};
    const QString endpoint = QStringLiteral("/api/v1/work");
    {
        SqliteConnection connection;
        QVERIFY(connection.open(path, false));
        QVERIFY(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Private));
        FakeCollector server(json({{QStringLiteral("ok"), true}, {QStringLiteral("data"), captured}}));
        CrawlerScheduler scheduler(server.url(endpoint), {}, nullptr, connection.database());
        QVERIFY(scheduler.hasTaskStore());
        QSignalSpy results(&scheduler, &CrawlerScheduler::workFetched);
        auto *collector = scheduler.findChild<CollectorClient *>();
        QVERIFY(collector);
        server.beforeReply = [&] {
            emit collector->requestFinished(999, CollectorRequestKind::Work, true,
                                           {{QStringLiteral("ok"), true},
                                            {QStringLiteral("data"), QJsonObject{{QStringLiteral("wrong"), true}}}},
                                           {}, 200);
            QVERIFY(results.isEmpty());
        };
        connect(&scheduler, &CrawlerScheduler::workFetched, &scheduler, [&](const QString &received) {
            if (coverOnly)
                scheduler.checkpointCover(received);
            scheduler.complete(received, false);
        });
        scheduler.enqueue({serial}, withGui, fields, true);
        QTRY_COMPARE(results.size(), 1);
        QCOMPARE(results.first().at(1).toJsonObject(), captured);
        QVERIFY(scheduler.activeTasks().isEmpty());
    }
    {
        SqliteConnection connection;
        QVERIFY(connection.open(path, false));
        FakeCollector server(QByteArrayLiteral("{}"), 503);
        CrawlerScheduler scheduler(server.url(endpoint), {}, nullptr, connection.database());
        QVERIFY(scheduler.hasTaskStore());
        QVERIFY(scheduler.isPaused());
        QCOMPARE(scheduler.pendingSerials(), QStringList{serial});
        QSignalSpy results(&scheduler, &CrawlerScheduler::workFetched);
        QSignalSpy coverRetries(&scheduler, &CrawlerScheduler::coverRetryRequested);
        scheduler.resume();
        if (coverOnly)
        {
            QTRY_COMPARE(coverRetries.size(), 1);
            QCOMPARE(coverRetries.first().at(1).toJsonObject(), captured);
            QVERIFY(results.isEmpty());
        }
        else
        {
            QTRY_COMPARE(results.size(), 1);
            QCOMPARE(results.first().at(1).toJsonObject(), captured);
            QCOMPARE(results.first().at(2).value<QSet<QString>>(), fields);
            QCOMPARE(results.first().at(3).toBool(), withGui);
        }
        QVERIFY(server.requestLine().isEmpty());
        scheduler.complete(serial, true);
        CrawlerScheduler reopened(server.url(endpoint), {}, nullptr, connection.database());
        QVERIFY(reopened.pendingSerials().isEmpty());
    }
}

void CollectorClientTest::holdsLegacyTasksForReviewAndClearsThem()
{
    using namespace darkeye;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("private.db")), false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Private));
    const QString serial = QStringLiteral("TEST-001");
    CrawlerScheduler scheduler({}, {serial}, nullptr, connection.database());
    QVERIFY(scheduler.hasTaskStore());
    QVERIFY(scheduler.isPaused());
    QCOMPARE(scheduler.queuedCount(), 0);
    QCOMPARE(scheduler.pendingSerials().size(), 1);
    QVERIFY(scheduler.pendingSerials().first().startsWith(serial));
    scheduler.resume();
    QCOMPARE(scheduler.queuedCount(), 0);
    QVERIFY(!scheduler.canRetryIdleTasks());
    scheduler.pause(true);
    CrawlerScheduler restored({}, {}, nullptr, connection.database());
    QVERIFY(restored.pendingSerials().isEmpty());
}

void CollectorClientTest::restoresUnfinishedCrawlFromSettings()
{
    using namespace darkeye;
    const QString phase = qEnvironmentVariable("DARKEYE_TEST_CRAWLER_RESTART_PHASE");
    if (phase.isEmpty())
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        for (const QString &stage : {QStringLiteral("interrupted"), QStringLiteral("resumed")})
        {
            QProcess child;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert(QStringLiteral("DARKEYE_TEST_CRAWLER_RESTART_PHASE"), stage);
            environment.insert(QStringLiteral("DARKEYE_TEST_CRAWLER_RESTART_DIR"), directory.path());
            child.setProcessEnvironment(environment);
            child.setProcessChannelMode(QProcess::MergedChannels);
            child.start(QCoreApplication::applicationFilePath(),
                        {QStringLiteral("CollectorClientTest"),
                         QStringLiteral("restoresUnfinishedCrawlFromSettings")});
            QVERIFY2(child.waitForFinished(8000), qPrintable(child.errorString()));
            const QByteArray output = child.readAll();
            QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0,
                     output.constData());
        }
        return;
    }

    const QDir directory(qEnvironmentVariable("DARKEYE_TEST_CRAWLER_RESTART_DIR"));
    const QString settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    const QString databasePath = directory.filePath(QStringLiteral("public.db"));
    const QString serial = QStringLiteral("TEST-001");
    const QStringList expected{serial};
    const auto saveQueue = [&settingsFile](const QStringList &serials) {
        auto settings = settings::crawler(settingsFile);
        settings.unfinishedSerials = serials;
        settings::saveCrawler(settings, settingsFile);
    };
    if (phase == QStringLiteral("interrupted"))
    {
        FakeCollector unavailable(QByteArrayLiteral(R"({"detail":"no browser connected"})"), 503);
        CrawlerScheduler scheduler(unavailable.url(QStringLiteral("/api/v1/work")));
        connect(&scheduler, &CrawlerScheduler::unfinishedSerialsChanged, this, saveQueue);
        QSignalSpy failed(&scheduler, &CrawlerScheduler::workFailed);
        scheduler.enqueue({serial}, false, {}, true);
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(settings::crawler(settingsFile).unfinishedSerials, expected);
        return;
    }

    SqliteConnection connection;
    QVERIFY(connection.open(databasePath, false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public));
    FakeCollector available(QByteArrayLiteral(R"({"ok":true,"data":{"jp_title":"Recovered work"}})"));
    CrawlerScheduler scheduler(available.url(QStringLiteral("/api/v1/work")),
                               settings::crawler(settingsFile).unfinishedSerials);
    CrawlerPersistenceService persistence(databasePath, {}, {}, TranslationSettings{});
    connect(&scheduler, &CrawlerScheduler::unfinishedSerialsChanged, this, saveQueue);
    connect(&scheduler, &CrawlerScheduler::workFetched, &persistence,
            &CrawlerPersistenceService::persist);
    connect(&persistence, &CrawlerPersistenceService::finished, &scheduler, &CrawlerScheduler::complete);
    QSignalSpy finished(&persistence, &CrawlerPersistenceService::finished);
    QCOMPARE(scheduler.queuedCount(), 1);
    QVERIFY(scheduler.isPaused());
    scheduler.resume();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY2(finished.first().at(1).toBool(), qPrintable(finished.first().at(2).toString()));
    QVERIFY(settings::crawler(settingsFile).unfinishedSerials.isEmpty());
    WorkRepository works(connection.database());
    const auto id = works.findIdBySerial(serial);
    QVERIFY(id);
    const auto work = works.findById(*id);
    QVERIFY(work);
    QCOMPARE(work->japaneseTitle, QStringLiteral("Recovered work"));
}

void CollectorClientTest::syncsActressBirthplace()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public));
    darkeye::PersonRepository people(connection.database());
    const auto id = people.create(darkeye::PersonKind::Actress, {}, QStringLiteral("テスト"));
    QVERIFY(id);

    const QString key = QStringLiteral("出身地");
    const QString place = QStringLiteral("東京都");
    const QList<std::pair<QJsonObject, QString>> cases{
        {QJsonObject{{key, QStringLiteral(" 東京都 ")}}, place},
        {QJsonObject{{QStringLiteral("日文名"), QStringLiteral("テスト")}}, place},
        {QJsonObject{{key, QStringLiteral("")}}, QString()},
    };
    for (const auto &[capture, expected] : cases)
    {
        FakeCollector server(json({{QStringLiteral("ok"), true}, {QStringLiteral("data"), capture}}));
        darkeye::ActressSyncService service(connection.database(), server.url(QStringLiteral("/api/v1/actress")));
        QSignalSpy finished(&service, &darkeye::ActressSyncService::finished);
        QVERIFY(service.start(*id));
        QVERIFY(finished.wait(3000));
        const auto result = finished.first().at(0).value<darkeye::ActressSyncResult>();
        QVERIFY2(result.succeeded, qPrintable(result.errorMessage));
        const auto details = people.findDetails(darkeye::PersonKind::Actress, *id);
        QVERIFY(details);
        QCOMPARE(details->birthplace, expected);
    }
}

void CollectorClientTest::respectsActressAvatarLock_data()
{
    QTest::addColumn<bool>("lockedBeforeSync");
    QTest::addColumn<bool>("lockedWhileDownloading");
    QTest::newRow("unlocked") << false << false;
    QTest::newRow("already locked") << true << false;
    QTest::newRow("locked during download") << false << true;
}

void CollectorClientTest::respectsActressAvatarLock()
{
    QFETCH(bool, lockedBeforeSync);
    QFETCH(bool, lockedWhileDownloading);
    using namespace darkeye;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public));
    PersonRepository people(connection.database());
    const auto id = people.create(PersonKind::Actress, {}, QStringLiteral("テスト"));
    QVERIFY(id);
    auto details = people.findDetails(PersonKind::Actress, *id);
    QVERIFY(details);
    details->avatarLocked = lockedBeforeSync;
    details->imagePath = QStringLiteral("%1-テスト.jpg").arg(*id);
    QVERIFY(people.updateDetails(*details));

    const QString avatarDirectory = directory.filePath(QStringLiteral("avatars"));
    QVERIFY(QDir().mkpath(avatarDirectory));
    QImage original(8, 8, QImage::Format_RGB32);
    original.fill(Qt::red);
    const QString originalPath = QDir(avatarDirectory).filePath(details->imagePath);
    QVERIFY(original.save(originalPath));
    const QImage savedOriginal(originalPath);

    QBuffer replacementBytes;
    QVERIFY(replacementBytes.open(QIODevice::WriteOnly));
    QImage replacement(8, 8, QImage::Format_RGB32);
    replacement.fill(Qt::blue);
    QVERIFY(replacement.save(&replacementBytes, "PNG"));
    FakeCollector images(json({{QStringLiteral("success"), true},
                               {QStringLiteral("image"), QString::fromLatin1(replacementBytes.data().toBase64())}}));
    if (lockedWhileDownloading)
    {
        images.beforeReply = [&] {
            auto current = people.findDetails(PersonKind::Actress, *id);
            QVERIFY(current);
            current->avatarLocked = true;
            QVERIFY(people.updateDetails(*current));
        };
    }
    const QJsonObject capture{{QStringLiteral("日文名"), QStringLiteral("テスト")},
                              {QStringLiteral("身高"), 165},
                              {QStringLiteral("头像地址"), QStringLiteral("https://example.com/avatar.jpg")}};
    FakeCollector collector(json({{QStringLiteral("ok"), true}, {QStringLiteral("data"), capture}}));
    ActressSyncService service(connection.database(), collector.url(QStringLiteral("/actress")),
                               avatarDirectory, images.url(QStringLiteral("/image")));
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    QSignalSpy finished(&service, &ActressSyncService::finished);
    QVERIFY(service.start(*id));
    QVERIFY(finished.wait(3000));
    const auto result = finished.first().at(0).value<ActressSyncResult>();
    QVERIFY2(result.succeeded && result.errorMessage.isEmpty(), qPrintable(result.errorMessage));
    const auto saved = people.findDetails(PersonKind::Actress, *id);
    QVERIFY(saved);
    QCOMPARE(saved->height.value_or(0), 165);
    QCOMPARE(images.requestLine().isEmpty(), lockedBeforeSync);
    // Metadata plus either the external lock or the successful avatar, never both.
    QCOMPARE(commits.size(), lockedBeforeSync ? 1 : 2);
    if (!lockedBeforeSync) {
        const auto avatar = commits.last()[1].value<DataChangeSet>();
        QVERIFY(avatar.has(ActressMetadataChanged) && !avatar.fullGraph());
    }
    QCOMPARE(QImage(originalPath), savedOriginal);
    if (lockedBeforeSync || lockedWhileDownloading)
    {
        QVERIFY(saved->avatarLocked);
        QCOMPARE(saved->imagePath, details->imagePath);
        QCOMPARE(QDir(avatarDirectory).entryList(QDir::Files).size(), 1);
    }
    else
    {
        QVERIFY(!saved->avatarLocked);
        QVERIFY(saved->imagePath != details->imagePath);
        const QImage downloaded(QDir(avatarDirectory).filePath(saved->imagePath));
        QVERIFY(!downloaded.isNull());
        QVERIFY(downloaded.pixelColor(0, 0).blue() > 230);
    }
}

void CollectorClientTest::syncsOnlyFirstFiftyPopularActresses()
{
    QJsonArray names{QStringLiteral("女优卜"), QStringLiteral("女优ト"), QStringLiteral("已存在")};
    for (int index = 0; index < 49; ++index)
        names.append(QStringLiteral("女优%1").arg(index));
    FakeCollector server(json({{QStringLiteral("ok"), true}, {QStringLiteral("names"), names}}));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &errorMessage),
             qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &errorMessage), qPrintable(errorMessage));
    darkeye::PersonRepository people(connection.database());
    QVERIFY(people
                .create(darkeye::PersonKind::Actress, QStringLiteral("已存在"),
                        QStringLiteral("已存在"), &errorMessage)
                .has_value());
    darkeye::TopActressSyncService service(connection.database(),
                                           server.url(QStringLiteral("/api/v1/top-actresses")));
    QSignalSpy finished(&service, &darkeye::TopActressSyncService::finished);

    QVERIFY(service.start());
    QVERIFY(finished.wait(3000));
    const darkeye::TopActressSyncResult result =
        finished.first().at(0).value<darkeye::TopActressSyncResult>();
    QVERIFY2(result.succeeded, qPrintable(result.errorMessage));
    QCOMPARE(result.received, 50);
    QCOMPARE(result.inserted, 48);
    QCOMPARE(result.existing, 2);
    QCOMPARE(result.failed, 0);
    QVERIFY(people.findByName(darkeye::PersonKind::Actress, QStringLiteral("女优ト")).has_value());
    QVERIFY(people.findByName(darkeye::PersonKind::Actress, QStringLiteral("女优46")).has_value());
    QVERIFY(!people.findByName(darkeye::PersonKind::Actress, QStringLiteral("女优47")).has_value());
}

DARKEYE_TEST_MAIN(CollectorClientTest, QCoreApplication)
#include "CollectorClientTest.moc"
