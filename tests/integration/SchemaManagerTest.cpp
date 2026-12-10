#include "QtTestEntry.h"

#include "settings/Paths.h"
#include "database/DatabaseManager.h"
#include "database/DatabaseMaintenanceService.h"
#include "database/SchemaManager.h"
#include "database/SqlScriptRunner.h"

#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTemporaryDir>
#include <QtTest>

class SchemaManagerTest final : public QObject
{
    Q_OBJECT

private slots:
    void scriptSplitterKeepsTriggerBodyTogether();
    void initializesAndValidatesPublicDatabase();
    void managerPublishesSeededDatabaseAndImages();
    void acceptsPublicUserVersionWithoutLegacyTable();
    void initializesAndValidatesPrivateDatabase();
    void migratesPublicV1DataToV3();
    void migratesPublicV2AndRestoresLegacyBackup();
    void completesPartiallyUpgradedPublicV3();
    void migratesPrivateLegacyDataToV2_data();
    void migratesPrivateLegacyDataToV2();
    void rejectsUnknownNonEmptySchema();
    void migratesFrozenLegacyDatabase_data();
    void migratesFrozenLegacyDatabase();
    void managerBacksUpBeforeMigratingLegacyDatabase_data();
    void managerBacksUpBeforeMigratingLegacyDatabase();
    void rejectsForeignKeyCorruption();
};

void SchemaManagerTest::scriptSplitterKeepsTriggerBodyTogether()
{
    const QString script = QStringLiteral(
        "CREATE TABLE item(id INTEGER, updated TEXT);"
        "CREATE TRIGGER touch_item AFTER UPDATE ON item BEGIN "
        "UPDATE item SET updated='a;b' WHERE id=OLD.id; END;"
        "PRAGMA user_version=2;");
    const QStringList statements = darkeye::SqlScriptRunner::splitStatements(script);
    QCOMPARE(statements.size(), 3);
    QVERIFY(statements.at(1).contains(QStringLiteral("UPDATE item")));
    QVERIFY(statements.at(1).endsWith(QStringLiteral("END")));
}

void SchemaManagerTest::initializesAndValidatesPublicDatabase()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString path = QDir(temporaryDirectory.path()).filePath(QStringLiteral("public.db"));

    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(path, false, &errorMessage), qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));
    QVERIFY(connection.database().tables(QSql::Tables).contains(QStringLiteral("work")));
    QVERIFY(connection.database().tables(QSql::Views).contains(QStringLiteral("v_work_all_info")));
    QVERIFY(!darkeye::SchemaManager::needsTagGroupRemoval(connection));

    QSqlQuery contentCountQuery(connection.database());
    QVERIFY(contentCountQuery.exec(QStringLiteral("SELECT COUNT(*) FROM tag")));
    QVERIFY(contentCountQuery.next());
    QVERIFY(contentCountQuery.value(0).toInt() > 0);
    QVERIFY(contentCountQuery.exec(QStringLiteral("SELECT COUNT(*) FROM maker")));
    QVERIFY(contentCountQuery.next());
    QVERIFY(contentCountQuery.value(0).toInt() > 0);
}

void SchemaManagerTest::managerPublishesSeededDatabaseAndImages()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QDir applicationDirectory(temporaryDirectory.path());
    const darkeye::settings::Paths paths(applicationDirectory.absolutePath(),
                                         applicationDirectory.filePath(QStringLiteral("data")));
    const QDir seedDirectory(QDir(paths.configDirectory()).filePath(QStringLiteral("people-seed")));
    const QString imageName = QStringLiteral("seed-avatar.jpg");
    const QByteArray imageContents("seed avatar bytes");
    for (const QString &directory : {QStringLiteral("actressimages"), QStringLiteral("actorimages")}) {
        QVERIFY(seedDirectory.mkpath(directory));
        QFile image(QDir(seedDirectory.filePath(directory)).filePath(imageName));
        QVERIFY(image.open(QIODevice::WriteOnly));
        QCOMPARE(image.write(imageContents), imageContents.size());
    }
    QFile script(seedDirectory.filePath(QStringLiteral("Init-people.sql")));
    QVERIFY(script.open(QIODevice::WriteOnly));
    const QByteArray sql("INSERT INTO actress(actress_id, image_urlA) VALUES(42, 'seed-avatar.jpg');");
    QCOMPARE(script.write(sql), sql.size());
    script.close();

    darkeye::DatabaseManager manager;
    QString errorMessage;
    QVERIFY2(manager.initialize(paths, &errorMessage), qPrintable(errorMessage));
    QVERIFY(QFile::exists(paths.publicDatabase()));
    QSqlQuery query(manager.publicConnection().database());
    QVERIFY(query.exec(QStringLiteral("SELECT image_urlA FROM actress WHERE actress_id=42")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), imageName);
    for (const QString &directory : {paths.actressImageDirectory(), paths.actorImageDirectory()}) {
        QFile image(QDir(directory).filePath(imageName));
        QVERIFY(image.open(QIODevice::ReadOnly));
        QCOMPARE(image.readAll(), imageContents);
    }
}

void SchemaManagerTest::acceptsPublicUserVersionWithoutLegacyTable()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString path = QDir(temporaryDirectory.path()).filePath(QStringLiteral("public.db"));

    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(path, false, &errorMessage), qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &errorMessage),
             qPrintable(errorMessage));
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral("DROP TABLE db_version")));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));
    QVERIFY2(darkeye::SchemaManager::validateCurrentSchema(
                 connection, darkeye::DatabaseKind::Public, &errorMessage),
             qPrintable(errorMessage));
}

void SchemaManagerTest::initializesAndValidatesPrivateDatabase()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString path = QDir(temporaryDirectory.path()).filePath(QStringLiteral("private.db"));

    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(path, false, &errorMessage), qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::migrateToCurrent(
                 connection, darkeye::DatabaseKind::Private, &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("2"));
    QVERIFY(!connection.database().tables(QSql::Tables).contains(QStringLiteral("db_version")));
    QVERIFY(connection.database().tables(QSql::Tables).contains(QStringLiteral("masturbation")));
}

void SchemaManagerTest::migratesPublicV1DataToV3()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString path = QDir(temporaryDirectory.path()).filePath(QStringLiteral("public-v1.db"));

    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(path, false, &errorMessage), qPrintable(errorMessage));
    QVERIFY2(darkeye::SqlScriptRunner::executeResource(
                 connection.database(), QStringLiteral(":/sql/fixtures/initPublicTable-v1.0.sql"),
                 &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("1.0"));

    QSqlQuery insertQuery(connection.database());
    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO work(work_id, serial_number, story, cn_title, create_time, update_time) "
        "VALUES(42, 'LEGACY-1', 'legacy notes', '旧标题', '2025-01-02', '2025-03-04')")));
    QVERIFY(insertQuery.exec(QStringLiteral("INSERT INTO actress(actress_id) VALUES(8)")));
    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO work_actress_relation(work_id, actress_id) VALUES(42, 8)")));

    QVERIFY2(darkeye::SchemaManager::migrateToCurrent(
                 connection, darkeye::DatabaseKind::Public, &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));

    QSqlQuery migratedQuery(connection.database());
    QVERIFY(migratedQuery.exec(QStringLiteral(
        "SELECT notes, runtime, maker_id, label_id, series_id FROM work "
        "WHERE serial_number='LEGACY-1'")));
    QVERIFY(migratedQuery.next());
    QCOMPARE(migratedQuery.value(0).toString(), QStringLiteral("legacy notes"));
    QVERIFY(migratedQuery.value(1).isNull());
    QVERIFY(migratedQuery.value(2).isNull());
    QVERIFY(migratedQuery.value(3).isNull());
    QVERIFY(migratedQuery.value(4).isNull());
    QVERIFY(migratedQuery.exec(QStringLiteral(
        "SELECT work_id, cn_title, create_time, update_time FROM work WHERE work_id=42")));
    QVERIFY(migratedQuery.next());
    QCOMPARE(migratedQuery.value(1).toString(), QStringLiteral("旧标题"));
    QCOMPARE(migratedQuery.value(2).toString(), QStringLiteral("2025-01-02"));
    QCOMPARE(migratedQuery.value(3).toString(), QStringLiteral("2025-03-04"));
    QVERIFY(migratedQuery.exec(QStringLiteral(
        "SELECT actress_id FROM work_actress_relation WHERE work_id=42")));
    QVERIFY(migratedQuery.next());
    QCOMPARE(migratedQuery.value(0).toInt(), 8);

    QVERIFY(migratedQuery.exec(QStringLiteral(
        "SELECT COUNT(*) FROM label WHERE jp_name='S1 NO.1 STYLE'")));
    QVERIFY(migratedQuery.next());
    QVERIFY(migratedQuery.value(0).toInt() > 0);
    QVERIFY(migratedQuery.exec(QStringLiteral(
        "SELECT COUNT(*) FROM prefix_maker_relation p "
        "JOIN maker m ON m.maker_id=p.maker_id "
        "WHERE p.prefix='SONE' AND m.jp_name='S1 NO.1 STYLE'")));
    QVERIFY(migratedQuery.next());
    QCOMPARE(migratedQuery.value(0).toInt(), 1);
    QFile makerConfig(QDir(darkeye::settings::Paths().configDirectory())
                         .filePath(QStringLiteral("maker_prefix.json")));
    QVERIFY(makerConfig.open(QIODevice::ReadOnly));
    const QJsonDocument makers = QJsonDocument::fromJson(makerConfig.readAll());
    QVERIFY(makers.isArray());
    for (const QJsonValue &entry : makers.array()) {
        const QJsonObject maker = entry.toObject();
        for (const QJsonValue &prefix : maker.value(QStringLiteral("prefixes")).toArray()) {
            migratedQuery.prepare(QStringLiteral(
                "SELECT COUNT(*) FROM prefix_maker_relation p "
                "JOIN maker m ON m.maker_id=p.maker_id "
                "WHERE p.prefix=? AND m.jp_name=?"));
            migratedQuery.addBindValue(prefix.toString().trimmed());
            const QString japaneseName = maker.value(QStringLiteral("jp_name")).toString();
            migratedQuery.addBindValue(japaneseName.trimmed().isEmpty()
                ? maker.value(QStringLiteral("cn_name")).toString() : japaneseName);
            QVERIFY(migratedQuery.exec());
            QVERIFY(migratedQuery.next());
            QCOMPARE(migratedQuery.value(0).toInt(), 1);
        }
    }
    QVERIFY(migratedQuery.exec(QStringLiteral(
        "SELECT COUNT(*) FROM series WHERE cn_name='出張先相部屋NTR'")));
    QVERIFY(migratedQuery.next());
    QVERIFY(migratedQuery.value(0).toInt() > 0);
    QVERIFY2(darkeye::SchemaManager::migrateToCurrent(
                 connection, darkeye::DatabaseKind::Public, &errorMessage),
             qPrintable(errorMessage));
}

void SchemaManagerTest::migratesPublicV2AndRestoresLegacyBackup()
{
    using darkeye::DatabaseKind;
    using darkeye::SchemaManager;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fixture = QDir(QStringLiteral(DARKEYE_TEST_DATABASE_DIR))
        .filePath(QStringLiteral("public-typical-v2.db"));
    const QString path = directory.filePath(QStringLiteral("public.db"));
    QVERIFY(QFile::copy(fixture, path));
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(path, false, &error), qPrintable(error));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("2"));
    QVERIFY(SchemaManager::needsPersonAvatarLockUpgrade(connection));
    QVERIFY(SchemaManager::needsActressBirthplaceUpgrade(connection));
    QVERIFY(SchemaManager::needsTagLanguageUpgrade(connection));
    QVERIFY(SchemaManager::needsTagTypeLanguageUpgrade(connection));
    QVERIFY(SchemaManager::needsMakerNameUpgrade(connection));
    QVERIFY(SchemaManager::needsLabelNameUpgrade(connection));
    QSqlQuery label(connection.database());
    QVERIFY(label.exec(QStringLiteral(
        "INSERT INTO label(label_id, cn_name, jp_name) VALUES (900001, '旧厂牌', ' '), "
        "(900002, '另一旧厂牌', NULL)")));
    QSqlQuery maker(connection.database());
    QVERIFY(maker.exec(QStringLiteral(
        "INSERT INTO maker(maker_id, cn_name, jp_name) VALUES (900001, '旧片商', ' '), "
        "(900002, '另一旧片商', NULL)")));
    QSqlQuery tagTypes(connection.database());
    QVERIFY(tagTypes.exec(QStringLiteral(
        "INSERT INTO tag_type(tag_type_id, tag_type_name, tag_order) VALUES (3, '题材', 2)")));
    QVERIFY(!connection.database().record(QStringLiteral("work")).contains(QStringLiteral("image2_url")));
    QSqlQuery covers(connection.database());
    QVERIFY(covers.exec(QStringLiteral("SELECT image_url FROM work WHERE work_id=1")));
    QVERIFY(covers.next());
    const QVariant originalCover = covers.value(0);
    covers.finish();
    const auto verifyLegacyCover = [&connection] {
        QVERIFY(!connection.database().record(QStringLiteral("work")).contains(QStringLiteral("fcover_url")));
        const auto columns = connection.database().record(QStringLiteral("work_cover_source"));
        QCOMPARE(columns.count(), 3);
        QSqlQuery query(connection.database());
        QVERIFY(query.exec(QStringLiteral("SELECT work_id, url, position FROM work_cover_source")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QCOMPARE(query.value(1).toString(), QStringLiteral("https://invalid.example/old-cover.jpg?size=400,600"));
        QCOMPARE(query.value(2).toInt(), 0);
        QVERIFY(!query.next());
    };

    QSqlQuery fanart(connection.database());
    const QString legacyFanart = QStringLiteral(
        "UPDATE work SET fanart='[{\"url\":\"https://invalid.example/remote.jpg\"}, \"ignored\", "
        "{\"file\":\"本地.jpg\"}, {\"url\":\"https://invalid.example/cached.jpg\",\"file\":\"cached.jpg\"}]' "
        "WHERE work_id=1");
    QVERIFY(fanart.exec(legacyFanart));
    QVERIFY(fanart.exec(QStringLiteral("UPDATE work SET fanart='invalid JSON' WHERE work_id=2")));
    const auto nameRows = [&connection](const QString &table) {
        QSqlQuery query(connection.database());
        QVariantList rows;
        if (query.exec(QStringLiteral("SELECT cn, jp, en, kana FROM %1 ORDER BY rowid").arg(table))) {
            while (query.next())
                rows.append(QVariant(QVariantList{query.value(0), query.value(1),
                                                   query.value(2), query.value(3)}));
        }
        return rows;
    };
    const QString actressNames = QStringLiteral("actress_name");
    const QString actorNames = QStringLiteral("actor_name");
    const auto actressRows = nameRows(actressNames);
    const auto actorRows = nameRows(actorNames);
    QVERIFY(!actressRows.isEmpty());
    QVERIFY(!actorRows.isEmpty());
    QVERIFY(SchemaManager::needsTagGroupRemoval(connection));
    QSqlQuery tags(connection.database());
    QVERIFY(tags.exec(QStringLiteral(
        "INSERT INTO tag(tag_id, tag_name, group_id) VALUES(900001, '测试标签', 7)")));
    QVERIFY(tags.exec(QStringLiteral(
        "INSERT INTO tag(tag_id, tag_name, redirect_tag_id, group_id) "
        "VALUES(900002, '测试别名', 900001, 7)")));
    QVERIFY(tags.exec(QStringLiteral(
        "INSERT INTO work_tag_relation(work_id, tag_id) VALUES(1, 900001)")));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!connection.database().record(QStringLiteral("work")).contains(QStringLiteral("fanart")));
    QVERIFY(fanart.exec(QStringLiteral("SELECT work_id, position, url, local_file "
                                       "FROM work_fanart ORDER BY work_id, position")));
    QVERIFY(fanart.next());
    QCOMPARE(fanart.value(0).toInt(), 1);
    QCOMPARE(fanart.value(1).toInt(), 0);
    QCOMPARE(fanart.value(2).toString(), QStringLiteral("https://invalid.example/remote.jpg"));
    QVERIFY(fanart.value(3).isNull());
    QVERIFY(fanart.next());
    QCOMPARE(fanart.value(1).toInt(), 2);
    QVERIFY(fanart.value(2).isNull());
    QCOMPARE(fanart.value(3).toString(), QStringLiteral("本地.jpg"));
    QVERIFY(fanart.next());
    QCOMPARE(fanart.value(1).toInt(), 3);
    QCOMPARE(fanart.value(2).toString(), QStringLiteral("https://invalid.example/cached.jpg"));
    QCOMPARE(fanart.value(3).toString(), QStringLiteral("cached.jpg"));
    QVERIFY(!fanart.next());
    fanart.finish();
    verifyLegacyCover();
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));
    QVERIFY(!SchemaManager::needsPersonAvatarLockUpgrade(connection));
    for (const QString &table : {QStringLiteral("actor"), QStringLiteral("actress")}) {
        QSqlQuery avatars(connection.database());
        QVERIFY(avatars.exec(QStringLiteral("SELECT DISTINCT avatar_locked FROM %1").arg(table)));
        QVERIFY(avatars.next());
        QCOMPARE(avatars.value(0).toInt(), 0);
        QVERIFY(!avatars.next());
    }
    QVERIFY(!SchemaManager::needsActressBirthplaceUpgrade(connection));
    QSqlQuery actress(connection.database());
    QVERIFY(actress.exec(QStringLiteral("SELECT birthplace FROM actress WHERE actress_id=1")));
    QVERIFY(actress.next());
    QVERIFY(actress.value(0).isNull());
    actress.finish();
    QVERIFY(actress.exec(QStringLiteral("UPDATE actress SET birthplace='東京都' WHERE actress_id=1")));
    QVERIFY(!SchemaManager::needsTagGroupRemoval(connection));
    QVERIFY(tags.exec(QStringLiteral(
        "SELECT tag.tag_name, alias.tag_name FROM work_tag_relation "
        "JOIN tag USING(tag_id) JOIN tag AS alias ON alias.redirect_tag_id=tag.tag_id "
        "WHERE work_id=1 AND tag.tag_id=900001")));
    QVERIFY(tags.next());
    QCOMPARE(tags.value(0).toString(), QStringLiteral("测试标签"));
    QCOMPARE(tags.value(1).toString(), QStringLiteral("测试别名"));
    tags.finish();
    QVERIFY(!SchemaManager::needsTagTypeLanguageUpgrade(connection));
    QVERIFY(!SchemaManager::needsMakerNameUpgrade(connection));
    QVERIFY(!SchemaManager::needsLabelNameUpgrade(connection));
    QVERIFY(label.exec(QStringLiteral(
        "SELECT jp_name FROM label WHERE label_id IN (900001, 900002) ORDER BY label_id")));
    QVERIFY(label.next());
    QCOMPARE(label.value(0).toString(), QStringLiteral("旧厂牌"));
    QVERIFY(label.next());
    QCOMPARE(label.value(0).toString(), QStringLiteral("另一旧厂牌"));
    label.finish();
    QVERIFY(label.exec(QStringLiteral(
        "SELECT label.jp_name, work.label_id FROM work JOIN label USING(label_id) WHERE work_id=1")));
    QVERIFY(label.next());
    QCOMPARE(label.value(0).toString(), QStringLiteral("サンプルレーベル"));
    QCOMPARE(label.value(1).toInt(), 1);
    label.finish();
    QVERIFY(maker.exec(QStringLiteral(
        "SELECT jp_name FROM maker WHERE maker_id IN (900001, 900002) ORDER BY maker_id")));
    QVERIFY(maker.next());
    QCOMPARE(maker.value(0).toString(), QStringLiteral("旧片商"));
    QVERIFY(maker.next());
    QCOMPARE(maker.value(0).toString(), QStringLiteral("另一旧片商"));
    maker.finish();
    QVERIFY(maker.exec(QStringLiteral(
        "SELECT work.maker_id, p.maker_id, v.studio FROM v_work_all_info v "
        "JOIN work USING(work_id) JOIN prefix_maker_relation p ON p.prefix='DEMO' "
        "WHERE work_id=1")));
    QVERIFY(maker.next());
    QCOMPARE(maker.value(0).toInt(), 1);
    QCOMPARE(maker.value(1).toInt(), 1);
    QCOMPARE(maker.value(2).toString(), QStringLiteral("サンプルメーカー"));
    maker.finish();
    QVERIFY(tagTypes.exec(QStringLiteral(
        "SELECT tag_type_name, tag_order, name_ja, name_zh_tw, name_ko FROM tag_type WHERE tag_type_id=3")));
    QVERIFY(tagTypes.next());
    QCOMPARE(tagTypes.value(0).toString(), QStringLiteral("题材"));
    QCOMPARE(tagTypes.value(1).toInt(), 2);
    QCOMPARE(tagTypes.value(2).toString(), QStringLiteral("題材"));
    QCOMPARE(tagTypes.value(3).toString(), QStringLiteral("題材"));
    QCOMPARE(tagTypes.value(4).toString(), QStringLiteral("소재"));
    tagTypes.finish();
    QVERIFY(tagTypes.exec(QStringLiteral(
        "SELECT name_ja, name_zh_tw, name_ko FROM tag_type WHERE tag_type_id=1")));
    QVERIFY(tagTypes.next());
    for (int column = 0; column < 3; ++column)
        QVERIFY(tagTypes.value(column).isNull());
    tagTypes.finish();
    QVERIFY(covers.exec(QStringLiteral("SELECT image_url, image2_url FROM work WHERE work_id=1")));
    QVERIFY(covers.next());
    QCOMPARE(covers.value(0), originalCover);
    QVERIFY(covers.value(1).isNull());
    covers.finish();
    QVERIFY(covers.exec(QStringLiteral("UPDATE work SET image2_url='custom-cover.jpg' WHERE work_id=1")));
    QSqlQuery externalIds(connection.database());
    const QString selectExternalIds = QStringLiteral(
        "SELECT fanza_video_id, fanza_dvd_id, duga_id, mgs_id FROM work WHERE work_id=1");
    QVERIFY(externalIds.exec(selectExternalIds));
    QVERIFY(externalIds.next());
    for (int column = 0; column < 4; ++column)
        QVERIFY(externalIds.value(column).isNull());
    externalIds.finish();
    QVERIFY(externalIds.exec(QStringLiteral(
        "UPDATE work SET fanza_video_id='sample00001', fanza_dvd_id='00001', "
        "duga_id='sample-0001', mgs_id='001sample00001' WHERE work_id=1")));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(actress.exec(QStringLiteral("SELECT birthplace FROM actress WHERE actress_id=1")));
    QVERIFY(actress.next());
    QCOMPARE(actress.value(0).toString(), QStringLiteral("東京都"));
    actress.finish();
    QVERIFY(covers.exec(QStringLiteral("SELECT image_url, image2_url FROM work WHERE work_id=1")));
    QVERIFY(covers.next());
    QCOMPARE(covers.value(0), originalCover);
    QCOMPARE(covers.value(1).toString(), QStringLiteral("custom-cover.jpg"));
    covers.finish();

    for (const auto &table : {actressNames, actorNames}) {
        QSqlQuery query(connection.database());
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM %1 WHERE zh_tw IS NOT NULL OR ko IS NOT NULL").arg(table)));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
    }
    QCOMPARE(nameRows(actressNames), actressRows);
    QCOMPARE(nameRows(actorNames), actorRows);

    QVERIFY(!SchemaManager::needsTagLanguageUpgrade(connection));
    QVERIFY(tags.exec(QStringLiteral("UPDATE tag SET name_language='ja' WHERE tag_id=1")));
    QVERIFY(covers.exec(QStringLiteral(
        "INSERT INTO work_cover_source(work_id, url) VALUES(1, 'https://invalid.example/extra.jpg')")));

    const auto restored = darkeye::DatabaseMaintenanceService::restoreBackup(connection.database(), fixture);
    QVERIFY2(restored.succeeded, qPrintable(restored.message));
    QVERIFY(fanart.exec(QStringLiteral("SELECT work_id, url, local_file FROM work_fanart")));
    QVERIFY(fanart.next());
    QCOMPARE(fanart.value(0).toInt(), 1);
    QCOMPARE(fanart.value(1).toString(), QStringLiteral("https://invalid.example/fanart-1.jpg"));
    QCOMPARE(fanart.value(2).toString(), QStringLiteral("DEMO-001-1.jpg"));
    QVERIFY(!fanart.next());
    fanart.finish();
    verifyLegacyCover();
    QVERIFY(actress.exec(QStringLiteral("SELECT birthplace, avatar_locked FROM actress WHERE actress_id=1")));
    QVERIFY(actress.next());
    QVERIFY(actress.value(0).isNull());
    QCOMPARE(actress.value(1).toInt(), 0);
    actress.finish();
    QVERIFY(externalIds.exec(selectExternalIds));
    QVERIFY(externalIds.next());
    for (int column = 0; column < 4; ++column)
        QVERIFY(externalIds.value(column).isNull());
    externalIds.finish();
    QVERIFY(label.exec(QStringLiteral("SELECT jp_name FROM label WHERE label_id=1")));
    QVERIFY(label.next());
    QCOMPARE(label.value(0).toString(), QStringLiteral("サンプルレーベル"));
    label.finish();
    QVERIFY(maker.exec(QStringLiteral("SELECT jp_name FROM maker WHERE maker_id=1")));
    QVERIFY(maker.next());
    QCOMPARE(maker.value(0).toString(), QStringLiteral("サンプルメーカー"));
    maker.finish();
    QVERIFY(tags.exec(QStringLiteral("SELECT name_language FROM tag WHERE tag_id=1")));
    QVERIFY(tags.next());
    QVERIFY(tags.value(0).isNull());
    tags.finish();
    QVERIFY(covers.exec(QStringLiteral("SELECT image_url, image2_url FROM work WHERE work_id=1")));
    QVERIFY(covers.next());
    QCOMPARE(covers.value(0), originalCover);
    QVERIFY(covers.value(1).isNull());
    covers.finish();
    QVERIFY2(SchemaManager::validateCurrentSchema(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsTagGroupRemoval(connection));
    QCOMPARE(nameRows(actressNames), actressRows);
    QCOMPARE(nameRows(actorNames), actorRows);
}

void SchemaManagerTest::completesPartiallyUpgradedPublicV3()
{
    using darkeye::DatabaseKind;
    using darkeye::SchemaManager;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fixture = QDir(QStringLiteral(DARKEYE_TEST_DATABASE_DIR))
        .filePath(QStringLiteral("public-typical-v2.db"));
    const QString path = directory.filePath(QStringLiteral("public.db"));
    QVERIFY(QFile::copy(fixture, path));
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(path, false, &error), qPrintable(error));
    QVERIFY2(darkeye::SqlScriptRunner::executeResource(connection.database(),
        QStringLiteral(":/sql/public/v2-v3/migration.sql"), &error), qPrintable(error));
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE work ADD COLUMN ko_title TEXT")));
    QVERIFY(query.exec(QStringLiteral("UPDATE work SET ko_title='한국어 제목' WHERE work_id=1")));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));
    QVERIFY(SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsWorkV3Upgrade(connection));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));
    QVERIFY(query.exec(QStringLiteral("DROP TABLE work_fanart")));
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE work ADD COLUMN fanart TEXT")));
    const QString legacyFanart = QStringLiteral(
        "UPDATE work SET fanart='[{\"file\":\"previous-v3.jpg\"}]' WHERE work_id=1");
    QVERIFY(query.exec(legacyFanart));
    QVERIFY(SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY(query.exec(QStringLiteral("SELECT local_file FROM work_fanart WHERE work_id=1")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("previous-v3.jpg"));
    QVERIFY(!query.next());
    query.finish();
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE work_cover_source ADD COLUMN source TEXT")));
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE work_cover_source DROP COLUMN position")));
    QVERIFY(query.exec(QStringLiteral("UPDATE work_cover_source SET source='legacy' WHERE work_id=1")));
    const auto legacyBackup = darkeye::DatabaseMaintenanceService::createBackup(
        connection.database(), directory.path(), QStringLiteral("legacy-cover-source"));
    QVERIFY2(legacyBackup.succeeded, qPrintable(legacyBackup.message));
    QVERIFY(SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsWorkV3Upgrade(connection));
    const QString selectCoverUrl = QStringLiteral("SELECT url FROM work_cover_source WHERE work_id=1");
    QVERIFY(query.exec(selectCoverUrl));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("https://invalid.example/old-cover.jpg?size=400,600"));
    query.finish();
    QVERIFY(query.exec(QStringLiteral("DELETE FROM work_cover_source")));
    const auto restored = darkeye::DatabaseMaintenanceService::restoreBackup(
        connection.database(), legacyBackup.outputPath);
    QVERIFY2(restored.succeeded, qPrintable(restored.message));
    QVERIFY(!SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY(query.exec(selectCoverUrl));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("https://invalid.example/old-cover.jpg?size=400,600"));
    query.finish();
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE tag_type DROP COLUMN name_ko")));
    QVERIFY(query.exec(QStringLiteral(
        "UPDATE tag_type SET tag_type_name='基本信息', name_ja='カスタム名' WHERE tag_type_id=1")));
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO tag_type(tag_type_id, tag_type_name, tag_order) VALUES (15, '自定义类型', 2)")));
    QVERIFY(SchemaManager::needsTagTypeLanguageUpgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsTagTypeLanguageUpgrade(connection));
    QVERIFY(query.exec(QStringLiteral("SELECT name_ja, name_ko FROM tag_type WHERE tag_type_id IN (1, 15) "
                                     "ORDER BY tag_type_id")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("カスタム名"));
    QCOMPARE(query.value(1).toString(), QStringLiteral("기본 정보"));
    QVERIFY(query.next());
    QVERIFY(query.value(0).isNull());
    QVERIFY(query.value(1).isNull());
    query.finish();
    QVERIFY(query.exec(QStringLiteral("SELECT ko_title, ko_story, zh_tw_title, zh_tw_story FROM work WHERE work_id=1")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("한국어 제목"));
    for (int column = 1; column < 4; ++column)
        QVERIFY(query.value(column).isNull());
    query.finish();
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE tag DROP COLUMN name_language")));
    QVERIFY(!SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY(SchemaManager::needsTagLanguageUpgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsTagLanguageUpgrade(connection));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE work DROP COLUMN image2_url")));
    QVERIFY(SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsWorkV3Upgrade(connection));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));

    QVERIFY(query.exec(QStringLiteral("ALTER TABLE work DROP COLUMN mgs_id")));
    QVERIFY(query.exec(QStringLiteral(
        "UPDATE work SET fanza_video_id='sample00001', fanza_dvd_id='00001' WHERE work_id=1")));
    QVERIFY(SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsWorkV3Upgrade(connection));
    QVERIFY(query.exec(QStringLiteral(
        "SELECT fanza_video_id, fanza_dvd_id, mgs_id FROM work WHERE work_id=1")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("sample00001"));
    QCOMPARE(query.value(1).toString(), QStringLiteral("00001"));
    QVERIFY(query.value(2).isNull());
    query.finish();

    QVERIFY(query.exec(QStringLiteral("ALTER TABLE label ADD COLUMN cn_name TEXT")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO label(cn_name) VALUES ('旧版 v3 厂牌')")));
    QVERIFY(SchemaManager::needsLabelNameUpgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsLabelNameUpgrade(connection));
    QVERIFY(query.exec(QStringLiteral("SELECT jp_name FROM label WHERE jp_name='旧版 v3 厂牌'")));
    QVERIFY(query.next());
    query.finish();

    QVERIFY(query.exec(QStringLiteral("ALTER TABLE maker ADD COLUMN cn_name TEXT")));
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO maker(cn_name) VALUES ('旧版 v3 片商')")));
    QVERIFY(SchemaManager::needsMakerNameUpgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsMakerNameUpgrade(connection));
    QVERIFY(query.exec(QStringLiteral("SELECT jp_name FROM maker WHERE jp_name='旧版 v3 片商'")));
    QVERIFY(query.next());
    query.finish();

    QVERIFY(query.exec(QStringLiteral("ALTER TABLE tag ADD COLUMN group_id INTEGER")));
    QVERIFY(query.exec(QStringLiteral("UPDATE tag SET group_id=7, name_language='ja' WHERE tag_id=1")));
    QVERIFY(SchemaManager::needsTagGroupRemoval(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsTagGroupRemoval(connection));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));
    QVERIFY(query.exec(QStringLiteral("SELECT name_language FROM tag WHERE tag_id=1")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("ja"));
    query.finish();

    QVERIFY(query.exec(QStringLiteral("ALTER TABLE actress DROP COLUMN avatar_locked")));
    QVERIFY(query.exec(QStringLiteral("UPDATE actor SET avatar_locked=1")));
    QVERIFY(SchemaManager::needsPersonAvatarLockUpgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsPersonAvatarLockUpgrade(connection));
    QVERIFY(query.exec(QStringLiteral("SELECT avatar_locked FROM actor LIMIT 1")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 1);
    query.finish();

    QVERIFY(query.exec(QStringLiteral("ALTER TABLE actress DROP COLUMN birthplace")));
    QVERIFY(SchemaManager::needsActressBirthplaceUpgrade(connection));
    QVERIFY2(SchemaManager::migrateToCurrent(connection, DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY(!SchemaManager::needsActressBirthplaceUpgrade(connection));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("3"));
}

void SchemaManagerTest::migratesPrivateLegacyDataToV2_data()
{
    QTest::addColumn<QString>("legacyVersion");
    QTest::newRow("v1.0") << QStringLiteral("1.0");
    QTest::newRow("v1.1") << QStringLiteral("1.1");
}

void SchemaManagerTest::migratesPrivateLegacyDataToV2()
{
    QFETCH(QString, legacyVersion);
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString path = QDir(temporaryDirectory.path()).filePath(QStringLiteral("private-v1.db"));

    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(path, false, &errorMessage), qPrintable(errorMessage));
    QVERIFY2(darkeye::SqlScriptRunner::executeResource(
                 connection.database(), QStringLiteral(":/sql/fixtures/initPrivateTable-v%1.sql").arg(legacyVersion),
                 &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(connection.schemaVersion(), legacyVersion);

    QSqlQuery insertQuery(connection.database());
    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO favorite_actress(actress_id, jp_name) VALUES(8, 'legacy')")));
    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO favorite_work(favorite_work_id, work_id, serial_number, added_time) "
        "VALUES(7, 42, 'LEGACY-1', '2025-01-02')")));
    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO masturbation(work_id, serial_number, start_time, rating, comment) "
        "VALUES(42, 'LEGACY-1', '2025-02-03 12:00:00', 4, '保留记录')")));
    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO love_making(event_time, rating, comment) "
        "VALUES('2025-02-04', 5, '保留评价')")));
    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO sexual_arousal(arousal_time, comment) VALUES('2025-02-05', '保留备注')")));
    const QStringList tables{QStringLiteral("favorite_actress"), QStringLiteral("favorite_work"),
                             QStringLiteral("masturbation"), QStringLiteral("love_making"),
                             QStringLiteral("sexual_arousal")};
    QMap<QString, QList<QVariantList>> originalRows;
    for (const QString &table : tables) {
        QVERIFY(insertQuery.exec(QStringLiteral("SELECT * FROM %1 ORDER BY 1").arg(table)));
        while (insertQuery.next()) {
            QVariantList row;
            for (int column = 0; column < insertQuery.record().count(); ++column)
                row.append(insertQuery.value(column));
            originalRows[table].append(row);
        }
        QCOMPARE(originalRows[table].size(), 1);
    }

    QVERIFY2(darkeye::SchemaManager::migrateToCurrent(
                 connection, darkeye::DatabaseKind::Private, &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("2"));
    QVERIFY(!connection.database().tables(QSql::Tables).contains(QStringLiteral("db_version")));
    for (const QString &table : tables) {
        QVERIFY(insertQuery.exec(QStringLiteral("SELECT * FROM %1 ORDER BY 1").arg(table)));
        QList<QVariantList> migratedRows;
        while (insertQuery.next()) {
            QVariantList row;
            for (int column = 0; column < insertQuery.record().count(); ++column)
                row.append(insertQuery.value(column));
            migratedRows.append(row);
        }
        QCOMPARE(migratedRows, originalRows[table]);
    }
    QVERIFY2(darkeye::SchemaManager::migrateToCurrent(
                 connection, darkeye::DatabaseKind::Private, &errorMessage),
             qPrintable(errorMessage));

    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO favorite_actress(actress_id, jp_name) VALUES(8, 'duplicate allowed')")));
    QVERIFY(insertQuery.exec(QStringLiteral(
        "SELECT COUNT(*) FROM favorite_actress WHERE actress_id=8")));
    QVERIFY(insertQuery.next());
    QCOMPARE(insertQuery.value(0).toInt(), 2);
    QVERIFY(insertQuery.exec(QStringLiteral(
        "INSERT INTO favorite_work(work_id, serial_number) VALUES(42, 'LEGACY-2')")));
    QVERIFY(!insertQuery.exec(QStringLiteral(
        "INSERT INTO favorite_work(work_id, serial_number) VALUES(43, 'LEGACY-1')")));
}

void SchemaManagerTest::migratesFrozenLegacyDatabase_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<QString>("fixtureName");
    QTest::newRow("public-v1") << static_cast<int>(darkeye::DatabaseKind::Public)
                               << QStringLiteral("public-legacy-v1.0.db");
    QTest::newRow("private-v1") << static_cast<int>(darkeye::DatabaseKind::Private)
                                << QStringLiteral("private-legacy-v1.0.db");
}

void SchemaManagerTest::migratesFrozenLegacyDatabase()
{
    QFETCH(int, kind);
    QFETCH(QString, fixtureName);
    const auto databaseKind = static_cast<darkeye::DatabaseKind>(kind);
    const QString fixturePath = QDir(QStringLiteral(DARKEYE_TEST_DATABASE_DIR)).filePath(fixtureName);
    QFile original(fixturePath);
    QVERIFY(original.open(QIODevice::ReadOnly));
    const QByteArray before = QCryptographicHash::hash(original.readAll(), QCryptographicHash::Sha256);
    original.close();
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString path = temporaryDirectory.filePath(fixtureName);
    QVERIFY(QFile::copy(fixturePath, path));
    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(path, false, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(connection.schemaVersion(), QStringLiteral("1.0"));
    QVERIFY2(darkeye::SchemaManager::migrateToCurrent(connection, databaseKind, &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(connection.schemaVersion(), darkeye::SchemaManager::requiredVersion(databaseKind));
    QVERIFY2(darkeye::SchemaManager::migrateToCurrent(connection, databaseKind, &errorMessage),
             qPrintable(errorMessage));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(QCryptographicHash::hash(original.readAll(), QCryptographicHash::Sha256), before);
}

void SchemaManagerTest::managerBacksUpBeforeMigratingLegacyDatabase_data()
{
    QTest::addColumn<bool>("privateDatabase");
    QTest::addColumn<QString>("legacyVersion");
    QTest::newRow("public-v1.0") << false << QStringLiteral("1.0");
    QTest::newRow("private-v1.0") << true << QStringLiteral("1.0");
    QTest::newRow("private-v1.1") << true << QStringLiteral("1.1");
}

void SchemaManagerTest::rejectsUnknownNonEmptySchema()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString path = QDir(temporaryDirectory.path()).filePath(QStringLiteral("unknown.db"));

    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(path, false, &errorMessage), qPrintable(errorMessage));
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE unexpected(id INTEGER)")));

    QVERIFY(!darkeye::SchemaManager::migrateToCurrent(
        connection, darkeye::DatabaseKind::Public, &errorMessage));
    QVERIFY(errorMessage.contains(QStringLiteral("不支持")));
}

void SchemaManagerTest::managerBacksUpBeforeMigratingLegacyDatabase()
{
    QFETCH(bool, privateDatabase);
    QFETCH(QString, legacyVersion);
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString applicationDirectory = temporaryDirectory.path();
    const darkeye::settings::Paths paths(applicationDirectory, QDir(applicationDirectory).filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());

    {
        darkeye::SqliteConnection legacyConnection;
        QString errorMessage;
        const QString databasePath = privateDatabase ? paths.privateDatabase()
                                                     : paths.publicDatabase();
        QVERIFY2(legacyConnection.open(databasePath, false, &errorMessage),
                 qPrintable(errorMessage));
        QVERIFY2(darkeye::SqlScriptRunner::executeResource(
                     legacyConnection.database(),
                     privateDatabase ? QStringLiteral(":/sql/fixtures/initPrivateTable-v%1.sql").arg(legacyVersion)
                                     : QStringLiteral(":/sql/fixtures/initPublicTable-v1.0.sql"),
                     &errorMessage),
                 qPrintable(errorMessage));
        QSqlQuery insertQuery(legacyConnection.database());
        QVERIFY(insertQuery.exec(privateDatabase ? QStringLiteral(
            "INSERT INTO favorite_work(work_id, serial_number) VALUES(42, 'BACKUP-1')")
            : QStringLiteral("INSERT INTO work(serial_number, story) VALUES('BACKUP-1', 'preserve me')")));
    }

    darkeye::DatabaseManager manager;
    QString errorMessage;
    QVERIFY2(manager.initialize(paths, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(manager.publicConnection().schemaVersion(), QStringLiteral("3"));
    QCOMPARE(manager.privateConnection().schemaVersion(), QStringLiteral("2"));
    const QString backupDirectory = privateDatabase ? paths.privateBackupDirectory()
                                                    : paths.publicBackupDirectory();
    const QString pattern = privateDatabase ? QStringLiteral("private-pre-migration-*.db")
                                           : QStringLiteral("public-pre-migration-*.db");

    const QStringList backups = QDir(backupDirectory).entryList({pattern}, QDir::Files);
    QCOMPARE(backups.size(), 1);

    darkeye::SqliteConnection backupConnection;
    QVERIFY2(backupConnection.open(
                 QDir(backupDirectory).filePath(backups.constFirst()), true,
                 &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(backupConnection.schemaVersion(), legacyVersion);
    QSqlQuery backupQuery(backupConnection.database());
    QVERIFY(backupQuery.exec(privateDatabase ? QStringLiteral(
        "SELECT serial_number FROM favorite_work WHERE work_id=42")
        : QStringLiteral("SELECT story FROM work WHERE serial_number='BACKUP-1'")));
    QVERIFY(backupQuery.next());
    QCOMPARE(backupQuery.value(0).toString(), privateDatabase ? QStringLiteral("BACKUP-1")
                                                           : QStringLiteral("preserve me"));
    QVERIFY2(manager.initialize(paths, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(QDir(backupDirectory).entryList({pattern}, QDir::Files), backups);
}

void SchemaManagerTest::rejectsForeignKeyCorruption()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(QDir(temporaryDirectory.path()).filePath("public.db"), false,
                             &errorMessage),
             qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &errorMessage),
             qPrintable(errorMessage));

    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral("PRAGMA foreign_keys=OFF")));
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO work_actress_relation(work_id, actress_id) VALUES(999, 999)")));
    QVERIFY(query.exec(QStringLiteral("PRAGMA foreign_keys=ON")));

    QVERIFY(!darkeye::SchemaManager::validateCurrentSchema(
        connection, darkeye::DatabaseKind::Public, &errorMessage));
    QVERIFY(errorMessage.contains(QStringLiteral("外键损坏")));
}

DARKEYE_TEST_MAIN(SchemaManagerTest, QCoreApplication)
#include "SchemaManagerTest.moc"
