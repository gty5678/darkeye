#include "QtTestEntry.h"

#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/WorkRepository.h"
#include "services/capture/CrawlerPersistenceService.h"
#include "database/DataChangeSet.h"

#include <QBuffer>
#include <QImage>
#include <QFileInfo>
#include <memory>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QSqlError>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

using namespace darkeye;

namespace
{
const QString serial = QStringLiteral("TEST-001");
const QString coverUrl = QStringLiteral("https://example.test/cover.jpg");
const QJsonObject fullPayload{
    {"jp_title", "架空の作品"}, {"jp_story", "テスト用の説明"}, {"director", "Test Director"},
    {"runtime", 90}, {"release_date", "2024-02-29"}, {"maker", "Test Maker"},
    {"label", "Test Label"}, {"series", "Test Series"}, {"mgs_id", "test001"},
    {"actress_list", QJsonArray{"テスト花子"}}, {"actor_list", QJsonArray{"テスト太郎"}},
    {"tag_list", QJsonArray{"Test Tag"}},
    {"fanart_url_list", QJsonArray{"https://example.test/fanart.jpg"}}
};
}

class CrawlerPersistenceTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void repeatsSamePayloadTenTimes();
    void sparseUpdatePreservesExistingData();
    void rollsBackAfterRelationWriteFails();
    void matchesAliasesAndMultilingualNames();
    void coverFilesFollowDatabase_data();
    void coverFilesFollowDatabase();

private:
    QVariant scalar(const QString &sql);
    bool execute(const QString &sql);
    void persist(const QJsonObject &payload, const QSet<QString> &fields = {}, bool succeeds = true);
    void verifyFullPayload();
    std::unique_ptr<QTemporaryDir> directory;
    SqliteConnection connection;
    std::unique_ptr<CrawlerPersistenceService> persistence;
    QString databasePath;
};

void CrawlerPersistenceTest::init()
{
    directory = std::make_unique<QTemporaryDir>();
    QVERIFY(directory->isValid());
    databasePath = directory->filePath(QStringLiteral("public.db"));
    QString error;
    QVERIFY2(connection.open(databasePath, false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error),
             qPrintable(error));
    persistence = std::make_unique<CrawlerPersistenceService>(databasePath, directory->path(), QUrl{},
                                                               TranslationSettings{});
}

void CrawlerPersistenceTest::cleanup()
{
    persistence.reset();
    connection.close();
    directory.reset();
}

bool CrawlerPersistenceTest::execute(const QString &sql)
{
    QSqlQuery query(connection.database());
    if (query.exec(sql))
        return true;
    qWarning() << query.lastError();
    return false;
}

QVariant CrawlerPersistenceTest::scalar(const QString &sql)
{
    QSqlQuery query(connection.database());
    if (query.exec(sql) && query.next())
        return query.value(0);
    QTest::qFail(qPrintable(sql + QStringLiteral(" ") + query.lastError().text()), __FILE__, __LINE__);
    return {};
}

void CrawlerPersistenceTest::persist(const QJsonObject &payload, const QSet<QString> &fields,
                                    bool succeeds)
{
    QSignalSpy finished(persistence.get(), &CrawlerPersistenceService::finished);
    persistence->persist(serial, payload, fields);
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(finished.first().at(0).toString(), serial);
    QVERIFY2(finished.first().at(1).toBool() == succeeds,
             qPrintable(finished.first().at(2).toString()));
    if (!succeeds)
        QVERIFY(!finished.first().at(2).toString().isEmpty());
}

void CrawlerPersistenceTest::verifyFullPayload()
{
    WorkRepository works(connection.database());
    const auto id = works.findIdBySerial(serial);
    QVERIFY(id);
    const auto details = works.findDetailsById(*id);
    QVERIFY(details);
    const Work &work = details->work;
    QCOMPARE(work.japaneseTitle, fullPayload.value("jp_title").toString());
    QCOMPARE(work.japaneseStory, fullPayload.value("jp_story").toString());
    QCOMPARE(work.director, fullPayload.value("director").toString());
    QCOMPARE(work.runtime.value_or(0), 90);
    QCOMPARE(work.releaseDate, QStringLiteral("2024-02-29"));
    QCOMPARE(work.mgsId, QStringLiteral("test001"));
    QVERIFY(work.makerId);
    QVERIFY(work.labelId);
    QVERIFY(work.seriesId);
    QCOMPARE(details->actresses.size(), 1);
    QCOMPARE(details->actors.size(), 1);
    QCOMPARE(details->tags.size(), 1);
    QCOMPARE(details->tags.first().name, QStringLiteral("Test Tag"));
    const auto fanart = QJsonDocument::fromJson(work.fanartJson.toUtf8()).array();
    QCOMPARE(fanart.size(), 1);
    QCOMPARE(fanart.first().toObject().value("url"), fullPayload.value("fanart_url_list").toArray().first());
}

void CrawlerPersistenceTest::repeatsSamePayloadTenTimes()
{
    QSignalSpy actressesCreated(persistence.get(), &CrawlerPersistenceService::actressesCreated);
    QSignalSpy changes(&darkeye::DatabaseChanges::instance(), &darkeye::DatabaseChanges::committed);
    QSignalSpy persisted(persistence.get(), &CrawlerPersistenceService::workPersisted);
    for (int attempt = 0; attempt < 10; ++attempt)
    {
        persist(fullPayload);
        QCOMPARE(persisted.size(), attempt + 1);
        QCOMPARE(persisted.last().first(), persisted.first().first());
    }
    QCOMPARE(changes.size(), 1);
    QCOMPARE(actressesCreated.size(), 1);
    verifyFullPayload();
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM tag WHERE tag_name='Test Tag'")).toInt(), 1);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM maker WHERE jp_name='Test Maker'")).toInt(), 1);
    for (const QString &table : {QStringLiteral("work"), QStringLiteral("actress"),
                                 QStringLiteral("actor"),
                                 QStringLiteral("work_tag_relation"), QStringLiteral("work_actress_relation"),
                                 QStringLiteral("work_actor_relation")})
        QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM ") + table).toInt(), 1);
}

void CrawlerPersistenceTest::sparseUpdatePreservesExistingData()
{
    persist(fullPayload);
    persist({}, {"jp_title", "director", "runtime", "maker", "actress", "actor", "tag"});
    verifyFullPayload();
    persist({{"jp_title", " "}, {"director", QJsonValue::Null}, {"runtime", 0},
             {"release_date", "2025-02-29"}, {"actress_list", QJsonArray{}},
             {"actor_list", QJsonArray{QJsonValue::Null}}, {"tag_list", QJsonArray{}},
             {"fanart_url_list", QJsonArray{}}, {"maker", ""}});
    verifyFullPayload();
}

void CrawlerPersistenceTest::rollsBackAfterRelationWriteFails()
{
    QVERIFY(execute(QStringLiteral(
        "CREATE TRIGGER fail_tag_link BEFORE INSERT ON work_tag_relation "
        "BEGIN SELECT RAISE(ABORT, 'injected tag relation failure'); END")));
    QSignalSpy committed(persistence.get(), &CrawlerPersistenceService::workPersisted);
    QSignalSpy created(persistence.get(), &CrawlerPersistenceService::actressesCreated);
    QSignalSpy finished(persistence.get(), &CrawlerPersistenceService::finished);
    persist(fullPayload, {}, false);
    QCOMPARE(committed.size(), 0);
    QCOMPARE(created.size(), 0);
    QVERIFY(finished.first().at(2).toString().contains("injected tag relation failure"));
    for (const QString &table : {QStringLiteral("work"), QStringLiteral("actress"), QStringLiteral("actor"),
                                 QStringLiteral("actress_name"), QStringLiteral("actor_name"),
                                 QStringLiteral("work_tag_relation"), QStringLiteral("work_actress_relation"),
                                 QStringLiteral("work_actor_relation")})
        QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM ") + table).toInt(), 0);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM tag WHERE tag_name='Test Tag'")).toInt(), 0);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM maker WHERE jp_name='Test Maker'")).toInt(), 0);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM label WHERE jp_name='Test Label'")).toInt(), 0);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM series WHERE jp_name='Test Series'")).toInt(), 0);
    QVERIFY(execute(QStringLiteral("DROP TRIGGER fail_tag_link")));
    persist(fullPayload);
    verifyFullPayload();
    QVERIFY(execute(QStringLiteral(
        "CREATE TRIGGER fail_update_tag_link BEFORE INSERT ON work_tag_relation "
        "BEGIN SELECT RAISE(ABORT, 'injected update failure'); END")));
    QSignalSpy coverStarted(persistence.get(), &CrawlerPersistenceService::coverDownloadStarted);
    persist({{"jp_title", "New title"}, {"maker", "New Maker"}, {"label", "New Label"},
             {"series", "New Series"}, {"actress_list", QJsonArray{"New Actress"}},
             {"actor_list", QJsonArray{"New Actor"}}, {"tag_list", QJsonArray{"New Tag"}},
             {"cover_url_list", QJsonArray{coverUrl}}}, {}, false);
    QCOMPARE(committed.size(), 1);
    QCOMPARE(created.size(), 1);
    QCOMPARE(coverStarted.size(), 0);
    QVERIFY(finished.last().at(2).toString().contains("injected update failure"));
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM tag WHERE tag_name='New Tag'")).toInt(), 0);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM maker WHERE jp_name='New Maker'")).toInt(), 0);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM label WHERE jp_name='New Label'")).toInt(), 0);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM series WHERE jp_name='New Series'")).toInt(), 0);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM actress")).toInt(), 1);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM actor")).toInt(), 1);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM work_cover_source")).toInt(), 0);
    verifyFullPayload();
    QCOMPARE(scalar(QStringLiteral("SELECT jp FROM actress_name")).toString(), QStringLiteral("テスト花子"));
    QCOMPARE(scalar(QStringLiteral("SELECT jp FROM actor_name")).toString(), QStringLiteral("テスト太郎"));
}

void CrawlerPersistenceTest::matchesAliasesAndMultilingualNames()
{
    persist(fullPayload);
    QVERIFY(execute(QStringLiteral("UPDATE maker SET aliases='Studio Alias' WHERE jp_name='Test Maker'")));
    QVERIFY(execute(QStringLiteral("UPDATE actress_name SET en='Hanako Test', zh_tw='測試花子'")));
    QVERIFY(execute(QStringLiteral(
        "INSERT INTO actress_name(actress_id, name_type, jp) SELECT actress_id, 0, '花子別名' FROM actress")));
    const auto maker = scalar(QStringLiteral("SELECT maker_id FROM work"));
    const auto actress = scalar(QStringLiteral("SELECT actress_id FROM work_actress_relation"));
    persist({{"maker", "Studio Alias"},
             {"actress_list", QJsonArray{"テスト花子", "Hanako Test", "測試花子", "花子別名"}}});
    QCOMPARE(scalar(QStringLiteral("SELECT maker_id FROM work")), maker);
    QCOMPARE(scalar(QStringLiteral("SELECT actress_id FROM work_actress_relation")), actress);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM work_actress_relation")).toInt(), 1);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM actress")).toInt(), 1);
    QVERIFY(execute(QStringLiteral("INSERT INTO actress DEFAULT VALUES")));
    QVERIFY(execute(QStringLiteral(
        "INSERT INTO actress_name(actress_id, name_type, jp) VALUES (last_insert_rowid(), 1, 'テスト花子')")));
    persist({{"jp_title", "Wrong title"}, {"actress_list", QJsonArray{"テスト花子"}}}, {}, false);
    verifyFullPayload();
}

void CrawlerPersistenceTest::coverFilesFollowDatabase_data()
{
    QTest::addColumn<bool>("validImage");
    QTest::addColumn<bool>("rejectCoverUpdate");
    QTest::addColumn<bool>("existing");
    QTest::newRow("success-with-concurrent-manual-edit") << true << false << false;
    QTest::newRow("failed-download") << false << false << false;
    QTest::newRow("failed-cover-update") << true << true << false;
    QTest::newRow("replace-existing") << true << false << true;
    QTest::newRow("preserve-existing") << true << true << true;
}

void CrawlerPersistenceTest::coverFilesFollowDatabase()
{
    QFETCH(bool, validImage);
    QFETCH(bool, rejectCoverUpdate);
    QFETCH(bool, existing);
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    const QString filename = serial + QStringLiteral(".jpg");
    const QString path = directory->filePath(filename);
    if (existing) {
        QFile original(path);
        QVERIFY(original.open(QIODevice::WriteOnly));
        QCOMPARE(original.write("original"), 8);
    }
    QTcpServer proxy;
    QVERIFY(proxy.listen(QHostAddress::LocalHost, 0));
    const auto endpoint = QUrl(QStringLiteral("http://127.0.0.1:%1/api/v1/image").arg(proxy.serverPort()));
    persistence = std::make_unique<CrawlerPersistenceService>(databasePath, directory->path(), endpoint,
                                                               TranslationSettings{});
    QByteArray png;
    QBuffer buffer(&png);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QImage image(48, 64, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QVERIFY(image.save(&buffer, "PNG"));
    const QByteArray body = validImage
        ? QJsonDocument(QJsonObject{{"success", true}, {"image", QString::fromLatin1(png.toBase64())}})
              .toJson(QJsonDocument::Compact)
        : QByteArrayLiteral(R"({"success":false,"error":"fixture download failed"})");
    bool manuallyEdited = false;
    connect(&proxy, &QTcpServer::newConnection, this, [&] {
        auto *socket = proxy.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            const QByteArray request = socket->property("request").toByteArray() + socket->readAll();
            socket->setProperty("request", request);
            const auto separator = request.indexOf("\r\n\r\n");
            if (separator < 0 || !QJsonDocument::fromJson(request.mid(separator + 4)).isObject())
                return;
            const auto responseBody = request.startsWith("POST /api/v1/image-dimensions ")
                ? QByteArrayLiteral(R"({"success":true,"width":48,"height":64})") : body;
            if (!manuallyEdited)
            {
                WorkRepository works(connection.database());
                const auto id = works.findIdBySerial(serial);
                QVERIFY(id);
                auto work = works.findById(*id);
                QVERIFY(work);
                QVERIFY(work->imageUrl.isEmpty());
                work->notes = QStringLiteral("Manual edit during download");
                QVERIFY(works.updateDetails(*work));
                if (existing)
                    QVERIFY(execute(QStringLiteral("UPDATE work SET image_url='%1' WHERE work_id=%2")
                                        .arg(filename).arg(*id)));
                manuallyEdited = true;
                if (rejectCoverUpdate)
                    QVERIFY(execute(QStringLiteral(
                        "CREATE TRIGGER fail_cover BEFORE UPDATE OF image_url ON work "
                        "BEGIN SELECT RAISE(ABORT, 'injected cover update failure'); END")));
            }
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                          + QByteArray::number(responseBody.size()) + "\r\n\r\n" + responseBody);
            socket->disconnectFromHost();
        });
    });
    persist({{"jp_title", "Fixture"}, {"cover_url_list", QJsonArray{coverUrl}}}, {}, validImage && !rejectCoverUpdate);
    QVERIFY(manuallyEdited);
    WorkRepository works(connection.database());
    const auto id = works.findIdBySerial(serial);
    QVERIFY(id);
    const auto details = works.findDetailsById(*id);
    QVERIFY(details);
    QCOMPARE(details->work.notes, QStringLiteral("Manual edit during download"));
    QCOMPARE(details->coverSourceUrls, QStringList{coverUrl});
    const bool saved = validImage && !rejectCoverUpdate;
    int resources = 0;
    for (const auto &args : commits) {
        const auto batch = args.at(1).value<DataChangeSet>();
        if (batch.has(ResourcesChanged)) {
            QCOMPARE(batch.resourceIds, QSet<qint64>{*id});
            ++resources;
        }
    }
    QCOMPARE(resources, saved ? 1 : 0);
    if (existing) {
        QFile original(path);
        QVERIFY(original.open(QIODevice::ReadOnly));
        if (!saved) QCOMPARE(original.readAll(), QByteArray("original"));
        QCOMPARE(QDir(directory->path()).entryList({"*.jpg"}, QDir::Files), QStringList{filename});
    } else {
        QCOMPARE(QFileInfo::exists(path), saved);
    }
    QCOMPARE(details->work.imageUrl, (saved || existing) ? filename : QString{});
    if (saved)
        QVERIFY(!QImage(path).isNull());
}

DARKEYE_TEST_MAIN(CrawlerPersistenceTest, QCoreApplication)
#include "CrawlerPersistenceTest.moc"
