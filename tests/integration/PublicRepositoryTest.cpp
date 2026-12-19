#include "QtTestEntry.h"

#include "database/DataChangeSet.h"
#include "database/SchemaManager.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/TagMergeService.h"
#include "database/repositories/WorkRepository.h"
#include "services/collection/ReferenceJsonService.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

namespace
{

QByteArray dumpTagState(QSqlDatabase database)
{
    QJsonArray tags;
    QSqlQuery tagQuery(database);
    if (tagQuery.exec(QStringLiteral(
            "SELECT tag_id,tag_name,COALESCE(tag_type_id,'<null>'),COALESCE(color,'<null>'),"
            "COALESCE(redirect_tag_id,'<null>'),COALESCE(detail,'<null>'),"
            "COALESCE(name_language,'<null>') FROM tag ORDER BY tag_id")))
    {
        while (tagQuery.next()) {
            QJsonArray row;
            for (int column = 0; column < 7; ++column)
                row.append(tagQuery.value(column).toString());
            tags.append(row);
        }
    }
    QJsonArray relations;
    QSqlQuery relationQuery(database);
    if (relationQuery.exec(QStringLiteral(
            "SELECT work_tag_id,work_id,tag_id FROM work_tag_relation ORDER BY work_tag_id")))
    {
        while (relationQuery.next()) {
            relations.append(QJsonArray{relationQuery.value(0).toString(),
                                        relationQuery.value(1).toString(),
                                        relationQuery.value(2).toString()});
        }
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("tags"), tags},
                                     {QStringLiteral("relations"), relations}})
        .toJson(QJsonDocument::Compact);
}

bool execSql(QSqlDatabase database, const QString &sql, QString *errorMessage = nullptr)
{
    QSqlQuery query(database);
    if (query.exec(sql))
        return true;
    if (errorMessage != nullptr)
        *errorMessage = query.lastError().text() + QStringLiteral(" | ") + sql;
    return false;
}

} // namespace

class PublicRepositoryTest final : public QObject
{
    Q_OBJECT

private slots:
    void createsAndFindsPeopleAndReferences();
    void listsActressesNeedingUpdateInIdOrder();
    void searchesPeopleWithStableFiltersAndOrdering();
    void updatesPersonDetailsAndNameChains();
    void managesAndRedirectsReferenceRecordsAtomically();
    void managesTagTypesAliasesAndRedirectsAtomically();
    void displaysTagNamesByLanguageAfterRedirect();
    void importsAndExportsReferenceJsonAtomically();
    void batchesWorkDeletionRestorationAndPermanentRemoval();
    void mergesTagsInSingleAtomicBatchWithPreviewParity();
    void rollsBackTagBatchOnFaultInjectionAndBusyDatabase();
    void rejectsInvalidTagMergesWithoutWrites();
};

void PublicRepositoryTest::createsAndFindsPeopleAndReferences()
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

    darkeye::PersonRepository people(connection.database());
    const auto actressId = people.create(darkeye::PersonKind::Actress, QStringLiteral("中文名"),
                                         QStringLiteral("日本名"), &errorMessage);
    QVERIFY2(actressId.has_value(), qPrintable(errorMessage));
    QCOMPARE(people.findByName(darkeye::PersonKind::Actress, QStringLiteral("日本名")), actressId);

    darkeye::ReferenceRepository references(connection.database());
    const auto makerId = references.create(
        {.kind = darkeye::ReferenceKind::Maker, .japaneseName = QStringLiteral("Maker")}, &errorMessage);
    QVERIFY2(makerId.has_value(), qPrintable(errorMessage));
    QCOMPARE(references.findByName(darkeye::ReferenceKind::Maker, QStringLiteral("Maker")),
             makerId);
    const auto typeId = references.createTagType(QStringLiteral("类型"), 1, &errorMessage);
    QVERIFY2(typeId.has_value(), qPrintable(errorMessage));
    const darkeye::TagRecord tag{.name = QStringLiteral("标签"), .typeId = typeId,
                                  .color = QStringLiteral("#112233")};
    QVERIFY2(references.createTag(tag, &errorMessage).has_value(), qPrintable(errorMessage));
    QVERIFY(!references.createTag(tag, &errorMessage).has_value());
}

void PublicRepositoryTest::listsActressesNeedingUpdateInIdOrder()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &error), qPrintable(error));

    QSqlQuery seed(connection.database());
    QVERIFY(seed.exec(QStringLiteral(
        "INSERT INTO actress(actress_id, need_update) VALUES(20, 1), (10, 1), (30, 0), (40, NULL)")));
    const QList<qint64> expected{10, 20};
    QCOMPARE(darkeye::PersonRepository(connection.database()).actressIdsNeedingUpdate(&error),
             expected);
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void PublicRepositoryTest::searchesPeopleWithStableFiltersAndOrdering()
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

    darkeye::PersonRepository people(connection.database());
    const auto first = people.create(darkeye::PersonKind::Actress, QStringLiteral("百分%号"),
                                     QStringLiteral("第一"), &errorMessage);
    const auto second = people.create(darkeye::PersonKind::Actress, QStringLiteral("下划_线"),
                                      QStringLiteral("第二"), &errorMessage);
    QVERIFY2(first.has_value() && second.has_value(), qPrintable(errorMessage));
    QSqlQuery update(connection.database());
    update.prepare(QStringLiteral("UPDATE actress SET cup=?, height=?, image_urlA=?, create_time=? "
                                  "WHERE actress_id=?"));
    update.addBindValue(QStringLiteral("D"));
    update.addBindValue(165);
    update.addBindValue(QStringLiteral("first.jpg"));
    update.addBindValue(QStringLiteral("2026-01-01 00:00:00"));
    update.addBindValue(*first);
    QVERIFY(update.exec());
    update.prepare(
        QStringLiteral("UPDATE actress SET cup=?, height=?, create_time=? WHERE actress_id=?"));
    update.addBindValue(QStringLiteral("E"));
    update.addBindValue(170);
    update.addBindValue(QStringLiteral("2026-02-01 00:00:00"));
    update.addBindValue(*second);
    QVERIFY(update.exec());

    darkeye::PersonSearch search;
    search.kind = darkeye::PersonKind::Actress;
    QCOMPARE(people.count(search), std::optional<int>(2));
    QCOMPARE(people.search(search).first().id, *second);
    search.name = QStringLiteral("%");
    QCOMPARE(people.count(search), std::optional<int>(1));
    QCOMPARE(people.search(search).first().id, *first);
    search.name.clear();
    search.cup = QStringLiteral("D");
    QCOMPARE(people.search(search).first().id, *first);
    search.cup.clear();
    search.restrictToIncludedIds = true;
    search.includedIds = {*second};
    QCOMPARE(people.count(search), std::optional<int>(1));
    QCOMPARE(people.search(search).first().id, *second);
    search.includedIds.clear();
    QCOMPARE(people.count(search), std::optional<int>(0));
    QCOMPARE(people.cupOptions(), QStringList({QStringLiteral("D"), QStringLiteral("E")}));
    QVERIFY(people.nameSuggestions(darkeye::PersonKind::Actress).contains(QStringLiteral("第一")));
}

void PublicRepositoryTest::updatesPersonDetailsAndNameChains()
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

    darkeye::PersonRepository people(connection.database());
    const auto actressId = people.create(darkeye::PersonKind::Actress, QStringLiteral("初始名"),
                                         QStringLiteral("初期名"), &errorMessage);
    QVERIFY2(actressId.has_value(), qPrintable(errorMessage));
    auto details = people.findDetails(darkeye::PersonKind::Actress, *actressId, &errorMessage);
    QVERIFY2(details.has_value(), qPrintable(errorMessage));
    details->birthday = QStringLiteral("2001-02-03");
    details->height = 166;
    details->bust = 88;
    details->waist = 58;
    details->hip = 87;
    details->cup = QStringLiteral("E");
    details->debutDate = QStringLiteral("2021-04-05");
    details->needUpdate = false;
    details->minnanoUrl = QStringLiteral("12345");
    details->notes = QStringLiteral("人物备注");
    details->names = {{0, QStringLiteral("现用名"), QStringLiteral("現在名"),
                       QStringLiteral("Current"), QStringLiteral("げんざい")},
                      {0, QStringLiteral("曾用名"), QStringLiteral("旧名"),
                       QStringLiteral("Former"), QStringLiteral("きゅう")}};
    QVERIFY2(people.updateDetails(*details, &errorMessage), qPrintable(errorMessage));

    const auto saved = people.findDetails(darkeye::PersonKind::Actress, *actressId, &errorMessage);
    QVERIFY2(saved.has_value(), qPrintable(errorMessage));
    QCOMPARE(saved->height, std::optional<int>(166));
    QCOMPARE(saved->cup, QStringLiteral("E"));
    QCOMPARE(saved->names.size(), 2);
    QCOMPARE(saved->names.first().chinese, QStringLiteral("现用名"));
    QCOMPARE(saved->names.last().japanese, QStringLiteral("旧名"));
    QCOMPARE(saved->notes, QStringLiteral("人物备注"));

    // Editing an existing name must preserve its primary key, just as the
    // Python ModifyActressPage sends actress_name_id back on submit.  This is
    // essential when another table holds a reference to the name row.
    const qint64 primaryNameId = saved->names.first().id;
    darkeye::PersonDetails renamed = *saved;
    renamed.names.first().chinese = QStringLiteral("现用名（已修改）");
    QVERIFY2(people.updateDetails(renamed, &errorMessage), qPrintable(errorMessage));
    const auto renamedSaved =
        people.findDetails(darkeye::PersonKind::Actress, *actressId, &errorMessage);
    QVERIFY2(renamedSaved.has_value(), qPrintable(errorMessage));
    QCOMPARE(renamedSaved->names.first().id, primaryNameId);
    QCOMPARE(renamedSaved->names.first().chinese, QStringLiteral("现用名（已修改）"));

    QSqlQuery chain(connection.database());
    chain.prepare(
        QStringLiteral("SELECT redirect_actress_name_id FROM actress_name WHERE actress_id=? "
                       "ORDER BY actress_name_id"));
    chain.addBindValue(*actressId);
    QVERIFY(chain.exec());
    QVERIFY(chain.next());
    const qint64 headId = renamedSaved->names.first().id;
    QVERIFY(chain.value(0).isNull());
    QVERIFY(chain.next());
    QCOMPARE(chain.value(0).toLongLong(), headId);

    darkeye::PersonDetails invalid = *renamedSaved;
    invalid.names = {{0, {}, {}, {}, {}}};
    QVERIFY(!people.updateDetails(invalid, &errorMessage));
    QCOMPARE(people.findDetails(darkeye::PersonKind::Actress, *actressId)->names.first().chinese,
             QStringLiteral("现用名（已修改）"));

    const auto actorId = people.create(darkeye::PersonKind::Actor, QStringLiteral("男演员"),
                                       QStringLiteral("男優"), &errorMessage);
    QVERIFY2(actorId.has_value(), qPrintable(errorMessage));
    auto actor = people.findDetails(darkeye::PersonKind::Actor, *actorId, &errorMessage);
    QVERIFY(actor.has_value());
    actor->handsome = 0;
    actor->fat = 2;
    actor->notes = QStringLiteral("演员备注");
    QVERIFY2(people.updateDetails(*actor, &errorMessage), qPrintable(errorMessage));
    const auto savedActor = people.findDetails(darkeye::PersonKind::Actor, *actorId);
    QCOMPARE(savedActor->handsome, std::optional<int>(0));
    QCOMPARE(savedActor->fat, std::optional<int>(2));
}

void PublicRepositoryTest::managesAndRedirectsReferenceRecordsAtomically()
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

    // These CRUD cases own their reference rows; initialization also imports built-in data.
    QSqlQuery clearDefaults(connection.database());
    QVERIFY(clearDefaults.exec(QStringLiteral("DELETE FROM prefix_maker_relation")));
    QVERIFY(clearDefaults.exec(QStringLiteral("DELETE FROM maker")));

    darkeye::ReferenceRepository references(connection.database());
    darkeye::ReferenceRecord source{darkeye::ReferenceKind::Maker, 0,
                                    {},                            QStringLiteral("旧メーカー"),
                                    QStringLiteral("旧别名"),      QStringLiteral("旧说明"),
                                    QStringLiteral("old.png")};
    darkeye::ReferenceRecord target{darkeye::ReferenceKind::Maker, 0,
                                    {},                            QStringLiteral("保留メーカー"),
                                    QStringLiteral("已有别名"),    QStringLiteral("保留说明"),
                                    QStringLiteral("new.png")};
    const auto sourceId = references.create(source, &errorMessage);
    const auto targetId = references.create(target, &errorMessage);
    QVERIFY2(sourceId.has_value() && targetId.has_value(), qPrintable(errorMessage));

    target.id = *targetId;
    target.detail = QStringLiteral("更新后的说明");
    QVERIFY2(references.update(target, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(references.list(darkeye::ReferenceKind::Maker).first().detail,
             QStringLiteral("更新后的说明"));

    const auto prefixId =
        references.createMakerPrefix(QStringLiteral(" ABP "), *sourceId, &errorMessage);
    const auto duplicatePrefixId =
        references.createMakerPrefix(QStringLiteral("ABP"), *targetId, &errorMessage);
    QVERIFY2(prefixId.has_value() && duplicatePrefixId.has_value(), qPrintable(errorMessage));
    QCOMPARE(references.listMakerPrefixes().size(), 2);
    QVERIFY2(references.updateMakerPrefix({*prefixId, QStringLiteral("IPX"), *sourceId, {}},
                                          &errorMessage),
             qPrintable(errorMessage));
    QVERIFY2(references.removeMakerPrefix(*duplicatePrefixId, &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(references.listMakerPrefixes().first().prefix, QStringLiteral("IPX"));

    QSqlQuery setup(connection.database());
    setup.prepare(QStringLiteral("INSERT INTO work(serial_number, maker_id) VALUES(?, ?)"));
    setup.addBindValue(QStringLiteral("REF-001"));
    setup.addBindValue(*sourceId);
    QVERIFY2(setup.exec(), qPrintable(setup.lastError().text()));
    setup.prepare(
        QStringLiteral("INSERT INTO prefix_maker_relation(prefix, maker_id) VALUES(?, ?)"));
    setup.addBindValue(QStringLiteral("REF"));
    setup.addBindValue(*sourceId);
    QVERIFY2(setup.exec(), qPrintable(setup.lastError().text()));

    QVERIFY(!references.remove(darkeye::ReferenceKind::Maker, *sourceId, &errorMessage));
    QVERIFY(
        references.findByName(darkeye::ReferenceKind::Maker, QStringLiteral("旧メーカー")).has_value());
    QVERIFY(!references.redirect(darkeye::ReferenceKind::Maker, *sourceId, 999999, &errorMessage));
    QVERIFY(
        references.findByName(darkeye::ReferenceKind::Maker, QStringLiteral("旧メーカー")).has_value());
    QVERIFY2(
        references.redirect(darkeye::ReferenceKind::Maker, *sourceId, *targetId, &errorMessage),
        qPrintable(errorMessage));

    const QList<darkeye::ReferenceRecord> saved =
        references.list(darkeye::ReferenceKind::Maker, &errorMessage);
    QCOMPARE(saved.size(), 1);
    QCOMPARE(saved.first().id, *targetId);
    QVERIFY(saved.first().aliases.contains(QStringLiteral("已有别名")));
    QVERIFY(saved.first().aliases.contains(QStringLiteral("旧メーカー")));
    QVERIFY(saved.first().aliases.contains(QStringLiteral("旧别名")));
    QSqlQuery verify(connection.database());
    QVERIFY(verify.exec(QStringLiteral("SELECT maker_id FROM work WHERE serial_number='REF-001'")));
    QVERIFY(verify.next());
    QCOMPARE(verify.value(0).toLongLong(), *targetId);
    QVERIFY(verify.exec(
        QStringLiteral("SELECT maker_id FROM prefix_maker_relation WHERE prefix='REF'")));
    QVERIFY(verify.next());
    QCOMPARE(verify.value(0).toLongLong(), *targetId);
    for (const darkeye::MakerPrefixRecord &prefix : references.listMakerPrefixes())
        QCOMPARE(prefix.makerId, *targetId);
}

void PublicRepositoryTest::managesTagTypesAliasesAndRedirectsAtomically()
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

    // These CRUD cases own their reference rows; initialization also imports built-in data.
    QSqlQuery clearDefaults(connection.database());
    QVERIFY(clearDefaults.exec(QStringLiteral(
        "SELECT COUNT(*) FROM tag_type WHERE name_ja<>'' AND name_zh_tw<>'' AND name_ko<>''")));
    QVERIFY(clearDefaults.next());
    QCOMPARE(clearDefaults.value(0).toInt(), 11);
    clearDefaults.finish();
    QVERIFY(clearDefaults.exec(QStringLiteral("DELETE FROM tag")));
    QVERIFY(clearDefaults.exec(QStringLiteral("DELETE FROM tag_type")));

    darkeye::ReferenceRepository references(connection.database());
    const auto storyType = references.createTagType(
        {0, QStringLiteral("剧情"), 2, QStringLiteral("ストーリー"),
         QStringLiteral("劇情"), QStringLiteral("줄거리")}, &errorMessage);
    const auto poseType = references.createTagType(QStringLiteral("体位"), 1, &errorMessage);
    QVERIFY2(storyType.has_value() && poseType.has_value(), qPrintable(errorMessage));
    QCOMPARE(references.listTagTypes().first().id, *poseType);
    QVERIFY2(references.moveTagType(*storyType, -1, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(references.listTagTypes().first().id, *storyType);
    const auto performerType = references.createTagType(QStringLiteral("演员"), 3, &errorMessage);
    QVERIFY2(performerType.has_value(), qPrintable(errorMessage));
    QVERIFY2(references.moveTagType(*storyType, 2, &errorMessage), qPrintable(errorMessage));
    const QList<darkeye::TagTypeRecord> reorderedTypes = references.listTagTypes();
    QCOMPARE(reorderedTypes.at(0).id, *poseType);
    QCOMPARE(reorderedTypes.at(1).id, *performerType);
    QCOMPARE(reorderedTypes.at(2).id, *storyType);
    auto localizedType = reorderedTypes.at(2);
    QCOMPARE(localizedType.displayName(QStringLiteral("ja")), QStringLiteral("ストーリー"));
    QCOMPARE(localizedType.displayName(QStringLiteral("zh_TW")), QStringLiteral("劇情"));
    QCOMPARE(localizedType.displayName(QStringLiteral("ko")), QStringLiteral("줄거리"));
    localizedType.japaneseName = QStringLiteral("物語");
    QVERIFY2(references.updateTagType(localizedType, &errorMessage), qPrintable(errorMessage));

    darkeye::TagRecord source;
    source.name = QStringLiteral("旧标签");
    source.typeId = storyType;
    source.color = QStringLiteral("#112233");
    source.detail = QStringLiteral("来源标签");
    source.aliases = {QStringLiteral("旧别名一"), QStringLiteral("旧别名二")};
    darkeye::TagRecord target;
    target.name = QStringLiteral("保留标签");
    target.typeId = poseType;
    target.color = QStringLiteral("#445566");
    target.aliases = {QStringLiteral("保留别名")};
    const auto sourceId = references.createTag(source, &errorMessage);
    const auto targetId = references.createTag(target, &errorMessage);
    QVERIFY2(sourceId.has_value() && targetId.has_value(), qPrintable(errorMessage));
    QCOMPARE(references.listTags().size(), 2);
    const auto japaneseTags = references.listTags(&errorMessage, QStringLiteral("ja"));
    QCOMPARE(japaneseTags.size(), 2);
    QCOMPARE(japaneseTags.first().typeName, QStringLiteral("体位"));
    QCOMPARE(japaneseTags.last().typeName, QStringLiteral("物語"));

    QSqlQuery setup(connection.database());
    QVERIFY(setup.exec(
        QStringLiteral("INSERT INTO work(serial_number) VALUES('TAG-001'), ('TAG-002')")));
    QVERIFY(setup.exec(
        QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) "
                       "SELECT work_id, %1 FROM work WHERE serial_number IN ('TAG-001', 'TAG-002')")
            .arg(*sourceId)));
    QVERIFY(setup.exec(QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) "
                                      "SELECT work_id, %1 FROM work WHERE serial_number='TAG-001'")
                           .arg(*targetId)));

    QVERIFY(!references.redirectTag(*sourceId, 999999, &errorMessage));
    QCOMPARE(references.listTags().size(), 2);
    QVERIFY2(references.redirectTag(*sourceId, *targetId, &errorMessage), qPrintable(errorMessage));
    QList<darkeye::TagRecord> tags = references.listTags(&errorMessage);
    QCOMPARE(tags.size(), 1);
    QCOMPARE(tags.first().id, *targetId);
    QVERIFY(tags.first().aliases.contains(QStringLiteral("旧标签")));
    QVERIFY(tags.first().aliases.contains(QStringLiteral("旧别名一")));
    QVERIFY(tags.first().aliases.contains(QStringLiteral("保留别名")));

    QSqlQuery verify(connection.database());
    QVERIFY(verify.exec(QStringLiteral(
        "SELECT work_id, COUNT(*) FROM work_tag_relation GROUP BY work_id ORDER BY work_id")));
    QVERIFY(verify.next());
    QCOMPARE(verify.value(1).toInt(), 1);
    QVERIFY(verify.next());
    QCOMPARE(verify.value(1).toInt(), 1);

    darkeye::TagRecord updated = tags.first();
    updated.color = QStringLiteral("#abcdef");
    updated.detail = QStringLiteral("更新说明");
    updated.aliases.append(QStringLiteral("新增别名"));
    QVERIFY2(references.updateTag(updated, &errorMessage), qPrintable(errorMessage));
    tags = references.listTags(&errorMessage);
    QCOMPARE(tags.first().color, QStringLiteral("#abcdef"));
    QCOMPARE(tags.first().detail, QStringLiteral("更新说明"));
    QVERIFY(tags.first().aliases.contains(QStringLiteral("新增别名")));
    QVERIFY(!references.removeTag(*targetId, &errorMessage));
    QVERIFY(!references.removeTagType(*poseType, &errorMessage));

    darkeye::TagRecord unused;
    unused.name = QStringLiteral("未使用标签");
    unused.color = QStringLiteral("#cccccc");
    const auto unusedId = references.createTag(unused, &errorMessage);
    QVERIFY2(unusedId.has_value(), qPrintable(errorMessage));
    QVERIFY2(references.removeTag(*unusedId, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(references.listTags().size(), 1);
}

void PublicRepositoryTest::displaysTagNamesByLanguageAfterRedirect()
{
    QTemporaryDir directory;
    QString error;
    darkeye::SqliteConnection connection;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &error), qPrintable(error));
    darkeye::ReferenceRepository references(connection.database());
    darkeye::WorkRepository works(connection.database());
    const auto rootId = references.createTag({
        .name = QStringLiteral("测试主名称"), .nameLanguage = QStringLiteral("zh_CN")}, &error);
    const QString japanese = QStringLiteral("テストタグ");
    const auto aliasId = references.createTag({
        .name = japanese, .nameLanguage = QStringLiteral("ja")}, &error);
    QVERIFY2(rootId && aliasId, qPrintable(error));

    darkeye::Work work;
    work.serialNumber = QStringLiteral("TAGLANG-01");
    const auto workId = works.insertComplete(work, {}, {}, {*rootId, *aliasId}, &error);
    QVERIFY2(workId, qPrintable(error));
    QVERIFY2(references.redirectTag(*aliasId, *rootId, &error), qPrintable(error));
    auto records = references.listTags(&error);
    auto root = std::find_if(records.begin(), records.end(), [rootId](const auto &tag) {
        return tag.id == *rootId;
    });
    QVERIFY(root != records.end());
    QCOMPARE(root->displayName(QStringLiteral("ja")), japanese);
    QCOMPARE(root->displayName(QStringLiteral("ko")), root->name);
    QCOMPARE(root->displayName(QStringLiteral("zh_CN")), root->name);
    const QString alternate = QStringLiteral("別のテストタグ");
    root->aliases.append(alternate);
    root->aliasLanguages.insert(alternate, QStringLiteral("ja"));
    QVERIFY2(references.updateTag(*root, &error), qPrintable(error));
    QCOMPARE(references.resolveTagId(*aliasId), rootId);

    const auto details = works.findDetailsById(*workId, &error, QStringLiteral("ja"));
    QVERIFY2(details, qPrintable(error));
    QCOMPARE(details->tags.size(), 1);
    QCOMPARE(details->tags.first().id, *rootId);
    QCOMPARE(details->tags.first().name, japanese);

    darkeye::WorkSearch search;
    search.tagName = japanese;
    QCOMPARE(works.matchingWorkIds(search), QSet<qint64>{*workId});
}

void PublicRepositoryTest::importsAndExportsReferenceJsonAtomically()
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
    darkeye::ReferenceRepository references(connection.database());
    const auto makerId = references.create(
        {darkeye::ReferenceKind::Maker, 0, {}, QStringLiteral("旧メーカー"),
         QString(), QStringLiteral("旧说明"), QStringLiteral("old.png")},
        &errorMessage);
    const auto unusedMakerId = references.create(
        {.kind = darkeye::ReferenceKind::Maker, .japaneseName = QStringLiteral("未引用片商")}, &errorMessage);
    QVERIFY2(makerId.has_value() && unusedMakerId.has_value(), qPrintable(errorMessage));
    QVERIFY2(
        references.createMakerPrefix(QStringLiteral("OLD"), *makerId, &errorMessage).has_value(),
        qPrintable(errorMessage));
    QSqlQuery setup(connection.database());
    setup.prepare(QStringLiteral("INSERT INTO work(serial_number, maker_id) VALUES(?, ?)"));
    setup.addBindValue(QStringLiteral("JSON-001"));
    setup.addBindValue(*makerId);
    QVERIFY2(setup.exec(), qPrintable(setup.lastError().text()));

    const QString makerPath = QDir(temporaryDirectory.path()).filePath("maker_prefix.json");
    QJsonObject importedMaker{
        {QStringLiteral("cn_name"), QStringLiteral("新片商")},
        {QStringLiteral("jp_name"), QJsonValue::Null},
        {QStringLiteral("aliases"), QStringLiteral("旧メーカー,另一别名")},
        {QStringLiteral("detail"), QStringLiteral("新说明")},
        {QStringLiteral("logo_url"), QStringLiteral("new.png")},
        {QStringLiteral("prefixes"), QJsonArray{QStringLiteral("NEW"), QStringLiteral("NEW")}}};
    QFile makerFile(makerPath);
    QVERIFY(makerFile.open(QIODevice::WriteOnly));
    QCOMPARE(makerFile.write(QJsonDocument(QJsonArray{importedMaker}).toJson()),
             QJsonDocument(QJsonArray{importedMaker}).toJson().size());
    makerFile.close();

    darkeye::ReferenceJsonService service(connection.database());
    QVERIFY2(service.importFromFile(darkeye::ReferenceKind::Maker, makerPath, &errorMessage),
             qPrintable(errorMessage));
    const QList<darkeye::ReferenceRecord> makers =
        references.list(darkeye::ReferenceKind::Maker, &errorMessage);
    QCOMPARE(makers.size(), 1);
    QCOMPARE(makers.first().id, *makerId);
    QCOMPARE(makers.first().japaneseName, QStringLiteral("新片商"));
    QCOMPARE(references.listMakerPrefixes().size(), 1);
    QCOMPARE(references.listMakerPrefixes().first().prefix, QStringLiteral("NEW"));
    QVERIFY(setup.exec(QStringLiteral("SELECT maker_id FROM work WHERE serial_number='JSON-001'")));
    QVERIFY(setup.next());
    QCOMPARE(setup.value(0).toLongLong(), *makerId);

    const QString exportPath = QDir(temporaryDirectory.path()).filePath("exported.json");
    QVERIFY2(service.exportToFile(darkeye::ReferenceKind::Maker, exportPath, &errorMessage),
             qPrintable(errorMessage));
    QFile exportedFile(exportPath);
    QVERIFY(exportedFile.open(QIODevice::ReadOnly));
    const QJsonArray exported = QJsonDocument::fromJson(exportedFile.readAll()).array();
    QCOMPARE(exported.size(), 1);
    QVERIFY(!exported.first().toObject().contains(QStringLiteral("maker_id")));
    QVERIFY(!exported.first().toObject().contains(QStringLiteral("cn_name")));
    QCOMPARE(exported.first().toObject().value(QStringLiteral("jp_name")).toString(),
             QStringLiteral("新片商"));
    QCOMPARE(exported.first().toObject().value(QStringLiteral("prefixes")).toArray().size(), 1);

    const QString invalidPath = QDir(temporaryDirectory.path()).filePath("invalid.json");
    QFile invalidFile(invalidPath);
    QVERIFY(invalidFile.open(QIODevice::WriteOnly));
    QVERIFY(invalidFile.write("{\"not\":\"a list\"}") > 0);
    invalidFile.close();
    QVERIFY(!service.importFromFile(darkeye::ReferenceKind::Maker, invalidPath, &errorMessage));
    QCOMPARE(references.list(darkeye::ReferenceKind::Maker).first().japaneseName,
             QStringLiteral("新片商"));

    for (const auto &[kind, extraKey] : QList<QPair<darkeye::ReferenceKind, QString>>{
             {darkeye::ReferenceKind::Label, QString()},
             {darkeye::ReferenceKind::Series, QStringLiteral("related_series")}})
    {
        QJsonObject object{{QStringLiteral("cn_name"), QStringLiteral("导入资料")},
                           {QStringLiteral("jp_name"), QJsonValue::Null},
                           {QStringLiteral("aliases"), QJsonValue::Null},
                           {QStringLiteral("detail"), QStringLiteral("说明")}};
        if (!extraKey.isEmpty())
            object.insert(extraKey, QStringLiteral("12,13"));
        const QString path =
            QDir(temporaryDirectory.path())
                .filePath(QStringLiteral("kind-%1.json").arg(static_cast<int>(kind)));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(QJsonDocument(QJsonArray{object}).toJson()) > 0);
        file.close();
        QVERIFY2(service.importFromFile(kind, path, &errorMessage), qPrintable(errorMessage));
        const QList<darkeye::ReferenceRecord> records = references.list(kind, &errorMessage);
        QCOMPARE(records.size(), 1);
        if (kind == darkeye::ReferenceKind::Label)
        {
            QCOMPARE(records.first().japaneseName, QStringLiteral("导入资料"));
            QVERIFY(records.first().chineseName.isEmpty());
            const QString labelExport = QDir(temporaryDirectory.path()).filePath("label-export.json");
            QVERIFY2(service.exportToFile(kind, labelExport, &errorMessage), qPrintable(errorMessage));
            QFile labelFile(labelExport);
            QVERIFY(labelFile.open(QIODevice::ReadOnly));
            const auto exportedLabel = QJsonDocument::fromJson(labelFile.readAll()).array().first().toObject();
            QVERIFY(!exportedLabel.contains(QStringLiteral("cn_name")));
            QCOMPARE(exportedLabel.value(QStringLiteral("jp_name")).toString(), QStringLiteral("导入资料"));
        }
        else
        {
            QCOMPARE(records.first().chineseName, QStringLiteral("导入资料"));
            QCOMPARE(records.first().extra, QStringLiteral("12,13"));
        }
    }
}

void PublicRepositoryTest::batchesWorkDeletionRestorationAndPermanentRemoval()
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
    darkeye::WorkRepository works(connection.database());
    darkeye::Work first;
    first.serialNumber = QStringLiteral("STATE-001");
    first.chineseTitle = QStringLiteral("保留作品");
    first.imageUrl = QStringLiteral("STATE-001.jpg");
    darkeye::Work second;
    second.serialNumber = QStringLiteral("STATE-002");
    second.japaneseTitle = QStringLiteral("削除作品");
    second.imageUrl = QStringLiteral("STATE-002.jpg");
    second.fanartJson = QStringLiteral(
        "[{\"url\":\"https://example.invalid/one.jpg\",\"file\":\"STATE-002-fa.jpg\"},"
        "{\"url\":\"\",\"file\":\"../outside.jpg\"}]");
    const auto firstId = works.insertComplete(first, {}, {}, {}, &errorMessage);
    const auto secondId = works.insertComplete(second, {}, {}, {}, &errorMessage);
    QVERIFY2(firstId.has_value() && secondId.has_value(), qPrintable(errorMessage));

    darkeye::ReferenceRepository references(connection.database());
    const auto typeId = references.createTagType(QStringLiteral("状态测试"), 1, &errorMessage);
    darkeye::TagRecord tag;
    tag.name = QStringLiteral("关系保留测试");
    tag.typeId = typeId;
    const auto tagId = references.createTag(tag, &errorMessage);
    QVERIFY2(tagId.has_value(), qPrintable(errorMessage));
    QSqlQuery destroyRelation(connection.database());
    destroyRelation.prepare(
        QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES(?, ?)"));
    destroyRelation.addBindValue(*secondId);
    destroyRelation.addBindValue(*tagId);
    QVERIFY2(destroyRelation.exec(), qPrintable(destroyRelation.lastError().text()));

    QVERIFY2(works.setDeletedMany({*firstId, *secondId}, true, &errorMessage),
             qPrintable(errorMessage));
    QCOMPARE(works.listByDeletedState(true).size(), 2);
    QCOMPARE(works.listByDeletedState(true, QStringLiteral("削除")).size(), 1);
    QCOMPARE(works.listByDeletedState(true, QStringLiteral("STATE-001")).first().id, *firstId);
    QVERIFY(works.listByDeletedState(true, QStringLiteral("%"), &errorMessage).isEmpty());
    QVERIFY(works.listByDeletedState(true, QStringLiteral("_"), &errorMessage).isEmpty());
    QVERIFY(works.listByDeletedState(true, QStringLiteral("' OR 1=1 --"), &errorMessage).isEmpty());
    QVERIFY(!works.setDeletedMany({*firstId, 999999}, false, &errorMessage));
    QCOMPARE(works.listByDeletedState(true).size(), 2);

    QVERIFY2(works.setDeletedMany({*firstId}, false, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(works.listByDeletedState(false).size(), 1);
    QCOMPARE(works.listByDeletedState(true).size(), 1);
    QVERIFY(!works.permanentlyRemoveDeletedMany({*firstId}, nullptr, &errorMessage));
    QVERIFY(works.findById(*firstId).has_value());

    QStringList removedImages;
    QStringList removedFanart;
    QVERIFY2(works.permanentlyRemoveDeletedMany({*secondId}, &removedImages, &errorMessage,
                                                &removedFanart),
             qPrintable(errorMessage));
    QCOMPARE(removedImages, QStringList{QStringLiteral("STATE-002.jpg")});
    QCOMPARE(removedFanart, QStringList{QStringLiteral("STATE-002-fa.jpg")});
    QVERIFY(!works.findById(*secondId).has_value());
    QSqlQuery relation(connection.database());
    relation.prepare(QStringLiteral("SELECT COUNT(*) FROM work_tag_relation WHERE work_id=?"));
    relation.addBindValue(*secondId);
    QVERIFY(relation.exec());
    QVERIFY(relation.next());
    QCOMPARE(relation.value(0).toInt(), 0);
}

void PublicRepositoryTest::mergesTagsInSingleAtomicBatchWithPreviewParity()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &error), qPrintable(error));
    darkeye::ReferenceRepository references(connection.database());
    const auto typeOne = references.createTagType(QStringLiteral("P1类型一"), 1, &error);
    const auto typeTwo = references.createTagType(QStringLiteral("P1类型二"), 2, &error);
    QVERIFY2(typeOne && typeTwo, qPrintable(error));

    darkeye::TagRecord targetRecord;
    targetRecord.name = QStringLiteral("保留D-P1");
    targetRecord.typeId = typeOne;
    targetRecord.color = QStringLiteral("#123456");
    targetRecord.detail = QStringLiteral("目标说明P1");
    targetRecord.nameLanguage = QStringLiteral("ja");
    targetRecord.aliases = {QStringLiteral("D已有别名P1")};
    targetRecord.aliasLanguages = {{QStringLiteral("D已有别名P1"), QStringLiteral("zh_CN")}};
    const auto targetId = references.createTag(targetRecord, &error);
    QVERIFY2(targetId, qPrintable(error));

    darkeye::TagRecord sourceA;
    sourceA.name = QStringLiteral("源A-P1");
    sourceA.typeId = typeOne;
    sourceA.color = QStringLiteral("#111111");
    sourceA.detail = QStringLiteral("A说明");
    sourceA.nameLanguage = QStringLiteral("zh_CN");
    sourceA.aliases = {QStringLiteral("A别名P1")};
    sourceA.aliasLanguages = {{QStringLiteral("A别名P1"), QStringLiteral("ja")}};
    const auto sourceAId = references.createTag(sourceA, &error);
    darkeye::TagRecord sourceB;
    sourceB.name = QStringLiteral("源B-P1");
    sourceB.typeId = typeTwo;
    sourceB.color = QStringLiteral("#222222");
    sourceB.detail = QStringLiteral("B说明");
    sourceB.nameLanguage = QStringLiteral("ko");
    sourceB.aliases = {QStringLiteral("B别名P1")};
    sourceB.aliasLanguages = {{QStringLiteral("B别名P1"), QStringLiteral("zh_CN")}};
    const auto sourceBId = references.createTag(sourceB, &error);
    darkeye::TagRecord sourceC;
    sourceC.name = QStringLiteral("源C-P1");
    sourceC.color = QStringLiteral("#333333");
    sourceC.detail = QStringLiteral("C说明不同");
    sourceC.nameLanguage = QStringLiteral("zh_TW");
    sourceC.aliases = {QStringLiteral("C别名P1")};
    sourceC.aliasLanguages = {{QStringLiteral("C别名P1"), QStringLiteral("ko")}};
    const auto sourceCId = references.createTag(sourceC, &error);
    QVERIFY2(sourceAId && sourceBId && sourceCId, qPrintable(error));
    QVERIFY(*sourceAId < *sourceBId && *sourceBId < *sourceCId);

    QString sqlError;
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("INSERT INTO work(serial_number,is_deleted) VALUES"
                                    "('P1-W1',0),('P1-W2',0),('P1-W3',0),('P1-W4',1),"
                                    "('P1-W5',0),('P1-W6',0),('P1-W7',0)"), &sqlError),
             qPrintable(sqlError));
    QHash<QString, qint64> workIds;
    QSqlQuery worksQuery(connection.database());
    QVERIFY(worksQuery.exec(QStringLiteral("SELECT serial_number,work_id FROM work WHERE serial_number LIKE 'P1-W%'")));
    while (worksQuery.next())
        workIds.insert(worksQuery.value(0).toString(), worksQuery.value(1).toLongLong());
    QCOMPARE(workIds.size(), 7);
    const auto insertRelation = [&](qint64 workTagId, const QString &serial, qint64 tagId) {
        QSqlQuery query(connection.database());
        query.prepare(QStringLiteral(
            "INSERT INTO work_tag_relation(work_tag_id,work_id,tag_id) VALUES(?,?,?)"));
        query.addBindValue(workTagId);
        query.addBindValue(workIds.value(serial));
        query.addBindValue(tagId);
        return query.exec();
    };
    QVERIFY(insertRelation(9001, QStringLiteral("P1-W1"), *targetId));
    QVERIFY(insertRelation(9002, QStringLiteral("P1-W2"), *targetId));
    QVERIFY(insertRelation(9003, QStringLiteral("P1-W3"), *targetId));
    QVERIFY(insertRelation(9101, QStringLiteral("P1-W2"), *sourceAId));
    QVERIFY(insertRelation(9102, QStringLiteral("P1-W4"), *sourceAId));
    QVERIFY(insertRelation(9103, QStringLiteral("P1-W5"), *sourceAId));
    QVERIFY(insertRelation(9201, QStringLiteral("P1-W4"), *sourceBId));
    QVERIFY(insertRelation(9202, QStringLiteral("P1-W5"), *sourceBId));
    QVERIFY(insertRelation(9203, QStringLiteral("P1-W6"), *sourceBId));
    QVERIFY(insertRelation(9301, QStringLiteral("P1-W1"), *sourceCId));
    QVERIFY(insertRelation(9302, QStringLiteral("P1-W6"), *sourceCId));
    QVERIFY(insertRelation(9303, QStringLiteral("P1-W7"), *sourceCId));

    const QList<darkeye::TagMergeInput> inputs{
        {*sourceAId, *targetId, QStringLiteral("A同义"), QStringLiteral("equivalent")},
        {*sourceBId, *targetId, QStringLiteral("B同义"), QStringLiteral("equivalent")},
        {*sourceCId, *targetId, QStringLiteral("C同义"), QStringLiteral("equivalent")},
    };
    QSignalSpy commits(&darkeye::DatabaseChanges::instance(),
                       &darkeye::DatabaseChanges::committed);
    darkeye::TagMergeService service(connection.database());
    darkeye::TagMergePlan plan;
    QString code;
    QString message;
    QVERIFY2(service.buildPlan(inputs, &plan, &code, &message), qPrintable(message));
    QCOMPARE(commits.size(), 0);
    QCOMPARE(plan.sources.size(), 3);
    QCOMPARE(plan.targets.size(), 1);
    QCOMPARE(plan.targets.first().id, *targetId);
    QCOMPARE(plan.sourceRelationRows, 9);
    QCOMPARE(plan.targetExistingDuplicateRows, 2);
    QCOMPARE(plan.crossSourceDuplicateRows, 3);
    QCOMPARE(plan.droppedDuplicateRows, 5);
    QCOMPARE(plan.migratedRelationRows, 4);
    QCOMPARE(plan.aliasesMigrated, 3);
    QCOMPARE(plan.affectedWorkIdCount, 6);
    QCOMPARE(plan.affectedWorkIds.size(), 6);
    QVERIFY(plan.affectedWorkIds.contains(workIds.value(QStringLiteral("P1-W4"))));
    QCOMPARE(plan.rootCountAfter, plan.rootCountBefore - 3);
    QCOMPARE(plan.newRootCount, plan.rootCountBefore - 3);
    bool hasCrossType = false;
    bool hasUnclassified = false;
    bool hasDetailDiff = false;
    bool hasLanguageConflict = false;
    for (const darkeye::TagMergeWarning &warning : plan.warnings) {
        hasCrossType = hasCrossType || warning.code == QStringLiteral("cross_type");
        hasUnclassified = hasUnclassified || warning.code == QStringLiteral("unclassified");
        hasDetailDiff = hasDetailDiff || warning.code == QStringLiteral("detail_diff");
        hasLanguageConflict = hasLanguageConflict
            || warning.code == QStringLiteral("alias_language_conflict");
    }
    QVERIFY(hasCrossType);
    QVERIFY(hasUnclassified);
    QVERIFY(hasDetailDiff);
    QVERIFY(hasLanguageConflict);
    QCOMPARE(dumpTagState(connection.database()).size() > 0, true);

    darkeye::TagMergeExecution execution;
    QVERIFY2(service.executeBatch(plan.merges, plan.snapshotHash, {}, &execution, &code, &message),
             qPrintable(message));
    QCOMPARE(commits.size(), 1);
    const auto batch = commits.first().at(1).value<darkeye::DataChangeSet>();
    QVERIFY(batch.has(darkeye::TagsChanged));
    QCOMPARE(execution.plan.sourceRelationRows, plan.sourceRelationRows);
    QCOMPARE(execution.plan.targetExistingDuplicateRows, plan.targetExistingDuplicateRows);
    QCOMPARE(execution.plan.crossSourceDuplicateRows, plan.crossSourceDuplicateRows);
    QCOMPARE(execution.plan.droppedDuplicateRows, plan.droppedDuplicateRows);
    QCOMPARE(execution.plan.migratedRelationRows, plan.migratedRelationRows);
    QCOMPARE(execution.plan.aliasesMigrated, plan.aliasesMigrated);
    QCOMPARE(execution.plan.affectedWorkIdCount, plan.affectedWorkIdCount);

    QSqlQuery verify(connection.database());
    QVERIFY(verify.exec(QStringLiteral(
        "SELECT work_tag_id,work_id,tag_id FROM work_tag_relation "
        "WHERE tag_id IN (%1,%2,%3,%4) ORDER BY work_tag_id")
        .arg(*sourceAId).arg(*sourceBId).arg(*sourceCId).arg(*targetId)));
    QList<QPair<qint64, qint64>> finalRelations;
    while (verify.next()) {
        QCOMPARE(verify.value(2).toLongLong(), *targetId);
        finalRelations.append({verify.value(0).toLongLong(), verify.value(1).toLongLong()});
    }
    const QList<QPair<qint64, qint64>> expectedRelations{
        {9001, workIds.value(QStringLiteral("P1-W1"))},
        {9002, workIds.value(QStringLiteral("P1-W2"))},
        {9003, workIds.value(QStringLiteral("P1-W3"))},
        {9102, workIds.value(QStringLiteral("P1-W4"))},
        {9103, workIds.value(QStringLiteral("P1-W5"))},
        {9203, workIds.value(QStringLiteral("P1-W6"))},
        {9303, workIds.value(QStringLiteral("P1-W7"))},
    };
    QCOMPARE(finalRelations, expectedRelations);

    QVERIFY(verify.exec(QStringLiteral(
        "SELECT tag_name,redirect_tag_id,color,name_language FROM tag WHERE tag_id=%1")
        .arg(*targetId)));
    QVERIFY(verify.next());
    QCOMPARE(verify.value(0).toString(), targetRecord.name);
    QCOMPARE(verify.value(1).toLongLong(), 0);
    QCOMPARE(verify.value(2).toString(), targetRecord.color);
    QCOMPARE(verify.value(3).toString(), targetRecord.nameLanguage);
    QSqlQuery sourceVerify(connection.database());
    sourceVerify.prepare(QStringLiteral(
        "SELECT tag_name,color,COALESCE(detail,''),name_language,redirect_tag_id "
        "FROM tag WHERE tag_id=?"));
    sourceVerify.addBindValue(*sourceAId);
    QVERIFY(sourceVerify.exec() && sourceVerify.next());
    QCOMPARE(sourceVerify.value(0).toString(), sourceA.name);
    QCOMPARE(sourceVerify.value(1).toString(), sourceA.color);
    QCOMPARE(sourceVerify.value(2).toString(), sourceA.detail);
    QCOMPARE(sourceVerify.value(3).toString(), sourceA.nameLanguage);
    QCOMPARE(sourceVerify.value(4).toLongLong(), *targetId);

    QVERIFY(verify.exec(QStringLiteral(
        "SELECT alias.tag_name FROM tag alias JOIN tag root ON root.tag_id=alias.redirect_tag_id "
        "WHERE alias.redirect_tag_id=%1 AND root.redirect_tag_id IS NULL ORDER BY alias.tag_name")
        .arg(*targetId)));
    QStringList targetAliases;
    while (verify.next())
        targetAliases.append(verify.value(0).toString());
    QVERIFY(targetAliases.contains(QStringLiteral("源A-P1")));
    QVERIFY(targetAliases.contains(QStringLiteral("源B-P1")));
    QVERIFY(targetAliases.contains(QStringLiteral("源C-P1")));
    QVERIFY(targetAliases.contains(QStringLiteral("A别名P1")));
    QVERIFY(targetAliases.contains(QStringLiteral("B别名P1")));
    QVERIFY(targetAliases.contains(QStringLiteral("C别名P1")));
    QVERIFY(targetAliases.contains(QStringLiteral("D已有别名P1")));

    QVERIFY(verify.exec(QStringLiteral("SELECT COUNT(*) FROM tag WHERE redirect_tag_id IS NOT NULL "
                                       "AND redirect_tag_id IN (SELECT tag_id FROM tag "
                                       "WHERE redirect_tag_id IS NOT NULL)")));
    QVERIFY(verify.next());
    QCOMPARE(verify.value(0).toInt(), 0);
    QVERIFY(verify.exec(QStringLiteral("PRAGMA foreign_key_check")));
    QVERIFY(!verify.next());
}

void PublicRepositoryTest::rollsBackTagBatchOnFaultInjectionAndBusyDatabase()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("public.db"));
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(databasePath, false, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &error), qPrintable(error));
    darkeye::ReferenceRepository references(connection.database());
    const auto targetId = references.createTag({.name = QStringLiteral("故障目标")}, &error);
    const auto sourceOne = references.createTag({.name = QStringLiteral("故障源一")}, &error);
    const auto sourceTwo = references.createTag({.name = QStringLiteral("故障源二")}, &error);
    QVERIFY2(targetId && sourceOne && sourceTwo, qPrintable(error));
    QVERIFY(*sourceOne < *sourceTwo);
    QVERIFY(execSql(connection.database(),
                    QStringLiteral("INSERT INTO work(serial_number) VALUES('FAULT-W1'),('FAULT-W2')")));
    QSqlQuery workQuery(connection.database());
    QVERIFY(workQuery.exec(QStringLiteral("SELECT work_id FROM work WHERE serial_number='FAULT-W1'")));
    QVERIFY(workQuery.next());
    const qint64 workOne = workQuery.value(0).toLongLong();
    QVERIFY(workQuery.exec(QStringLiteral("SELECT work_id FROM work WHERE serial_number='FAULT-W2'")));
    QVERIFY(workQuery.next());
    const qint64 workTwo = workQuery.value(0).toLongLong();
    const auto addRelation = [&](qint64 relationId, qint64 workId, qint64 tagId) {
        QSqlQuery query(connection.database());
        query.prepare(QStringLiteral(
            "INSERT INTO work_tag_relation(work_tag_id,work_id,tag_id) VALUES(?,?,?)"));
        query.addBindValue(relationId);
        query.addBindValue(workId);
        query.addBindValue(tagId);
        return query.exec();
    };
    QVERIFY(addRelation(7001, workOne, *targetId));
    QVERIFY(addRelation(7002, workOne, *sourceOne));
    QVERIFY(addRelation(7003, workTwo, *sourceTwo));

    const QList<darkeye::TagMergeInput> inputs{
        {*sourceOne, *targetId, QStringLiteral("一"), QStringLiteral("equivalent")},
        {*sourceTwo, *targetId, QStringLiteral("二"), QStringLiteral("equivalent")},
    };
    darkeye::TagMergeService service(connection.database());
    darkeye::TagMergePlan plan;
    QString code;
    QString message;
    QVERIFY2(service.buildPlan(inputs, &plan, &code, &message), qPrintable(message));
    const QByteArray before = dumpTagState(connection.database());
    QSignalSpy commits(&darkeye::DatabaseChanges::instance(),
                       &darkeye::DatabaseChanges::committed);
    const QString triggerSql =
        QStringLiteral("CREATE TRIGGER p1_fault_second_source BEFORE UPDATE OF redirect_tag_id ON tag "
                       "WHEN OLD.tag_id=%1 BEGIN SELECT RAISE(ABORT,'injected second source failure'); END")
            .arg(*sourceTwo);
    QVERIFY2(execSql(connection.database(), triggerSql, &error), qPrintable(error));

    darkeye::TagMergeExecution execution;
    QVERIFY(!service.executeBatch(plan.merges, plan.snapshotHash, {}, &execution, &code, &message));
    QCOMPARE(code, QStringLiteral("SQL_ERROR"));
    QVERIFY(message.contains(QStringLiteral("injected second source failure")));
    QCOMPARE(commits.size(), 0);
    QCOMPARE(dumpTagState(connection.database()), before);

    QVERIFY2(execSql(connection.database(), QStringLiteral("DROP TRIGGER p1_fault_second_source"), &error),
             qPrintable(error));
    QVERIFY2(service.executeBatch(plan.merges, plan.snapshotHash, {}, &execution, &code, &message),
             qPrintable(message));
    QCOMPARE(commits.size(), 1);
    QCOMPARE(dumpTagState(connection.database()) == before, false);

    // A second writer holding an IMMEDIATE lock must fail before changing anything.
    QVERIFY(execSql(connection.database(),
                    QStringLiteral("INSERT INTO work(serial_number) VALUES('FAULT-W3')")));
    QVERIFY(workQuery.exec(QStringLiteral("SELECT work_id FROM work WHERE serial_number='FAULT-W3'")));
    QVERIFY(workQuery.next());
    const qint64 workThree = workQuery.value(0).toLongLong();
    const auto targetThree = references.createTag({.name = QStringLiteral("故障目标三")}, &error);
    const auto sourceThree = references.createTag({.name = QStringLiteral("故障源三")}, &error);
    QVERIFY2(targetThree && sourceThree, qPrintable(error));
    QVERIFY(addRelation(7004, workThree, *sourceThree));
    commits.clear();
    darkeye::TagMergePlan busyPlan;
    QVERIFY2(service.buildPlan({{*sourceThree, *targetThree, QStringLiteral("三"),
                                 QStringLiteral("equivalent")}},
                               &busyPlan, &code, &message),
             qPrintable(message));
    const QByteArray beforeBusy = dumpTagState(connection.database());
    darkeye::SqliteConnection blocker;
    QVERIFY2(blocker.open(databasePath, false, &error), qPrintable(error));
    QVERIFY2(execSql(blocker.database(), QStringLiteral("BEGIN IMMEDIATE"), &error), qPrintable(error));
    QVERIFY(execSql(connection.database(), QStringLiteral("PRAGMA busy_timeout=50")));
    darkeye::TagMergeExecution busyExecution;
    QVERIFY(!service.executeBatch(busyPlan.merges, busyPlan.snapshotHash, {}, &busyExecution, &code,
                                  &message));
    QCOMPARE(code, QStringLiteral("SQL_BUSY"));
    QCOMPARE(commits.size(), 0);
    QCOMPARE(dumpTagState(connection.database()), beforeBusy);
    QVERIFY2(execSql(blocker.database(), QStringLiteral("ROLLBACK"), &error), qPrintable(error));
    blocker.close();
    QVERIFY2(service.executeBatch(busyPlan.merges, busyPlan.snapshotHash, {}, &busyExecution, &code,
                                  &message),
             qPrintable(message));
    QCOMPARE(commits.size(), 1);
}

void PublicRepositoryTest::rejectsInvalidTagMergesWithoutWrites()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &error), qPrintable(error));
    darkeye::ReferenceRepository references(connection.database());
    const auto tagA = references.createTag({.name = QStringLiteral("拒绝A")}, &error);
    const auto tagB = references.createTag({.name = QStringLiteral("拒绝B")}, &error);
    const auto tagC = references.createTag({.name = QStringLiteral("拒绝C")}, &error);
    QVERIFY2(tagA && tagB && tagC, qPrintable(error));
    darkeye::TagMergeService service(connection.database());
    QSqlQuery originalDetailQuery(connection.database());
    QVERIFY(originalDetailQuery.exec(QStringLiteral("SELECT detail FROM tag WHERE tag_id=%1").arg(*tagA)));
    QVERIFY(originalDetailQuery.next());
    const QVariant originalDetail = originalDetailQuery.value(0);
    originalDetailQuery.finish();
    const QByteArray baseline = dumpTagState(connection.database());
    const auto expectPreviewError = [&](const QList<darkeye::TagMergeInput> &inputs,
                                        const QString &expectedCode) {
        darkeye::TagMergePlan plan;
        QString code;
        QString message;
        const bool ok = service.buildPlan(inputs, &plan, &code, &message);
        if (ok || code != expectedCode) {
            qWarning().noquote() << "preview expected" << expectedCode << "got ok=" << ok
                                 << "code=" << code << "message=" << message;
            return false;
        }
        return true;
    };
    QVERIFY(expectPreviewError({}, QStringLiteral("INVALID_PARAMS")));
    QVERIFY(expectPreviewError({{*tagA, *tagA, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("INVALID_MERGE")));
    QVERIFY(expectPreviewError({{*tagA, 99999999LL, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("UNKNOWN_TAG_ID")));
    QVERIFY(expectPreviewError({{*tagA, *tagB, {}, QStringLiteral("equivalent")},
                                {*tagA, *tagC, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("INVALID_MERGE")));
    QVERIFY(expectPreviewError({{*tagA, *tagB, {}, QStringLiteral("equivalent")},
                                {*tagB, *tagC, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("INVALID_MERGE")));
    QVERIFY(expectPreviewError({{1, *tagA, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("PROTECTED_TAG")));
    QVERIFY(expectPreviewError({{*tagA, 2, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("PROTECTED_TAG")));
    QVERIFY(expectPreviewError({{*tagA, *tagB, {}, QStringLiteral("different")}},
                               QStringLiteral("INVALID_PARAMS")));
    QVERIFY(expectPreviewError({{*tagA, *tagB, QString(501, u'x'), QStringLiteral("equivalent")}},
                               QStringLiteral("INVALID_PARAMS")));
    QList<darkeye::TagMergeInput> tooMany;
    for (int index = 0; index < 101; ++index)
        tooMany.append({1000 + index, 2000 + index, {}, QStringLiteral("equivalent")});
    QVERIFY(expectPreviewError(tooMany, QStringLiteral("LIMIT_EXCEEDED")));
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("INSERT INTO work(serial_number) VALUES('REJECT-W1')"), &error),
             qPrintable(error));
    const QByteArray beforeStale = dumpTagState(connection.database());
    darkeye::TagMergePlan stalePlan;
    QString code;
    QString message;
    QVERIFY2(service.buildPlan({{*tagA, *tagC, {}, QStringLiteral("equivalent")}}, &stalePlan,
                               &code, &message),
             qPrintable(message));
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("UPDATE tag SET detail='外部修改' WHERE tag_id=%1").arg(*tagA),
                     &error),
             qPrintable(error));
    const QByteArray afterMutation = dumpTagState(connection.database());
    darkeye::TagMergeExecution execution;
    QVERIFY(!service.executeBatch(stalePlan.merges, stalePlan.snapshotHash, {}, &execution, &code,
                                  &message));
    QCOMPARE(code, QStringLiteral("STALE_PLAN"));
    QCOMPARE(dumpTagState(connection.database()), afterMutation);
    {
        QSqlQuery restore(connection.database());
        restore.prepare(QStringLiteral("UPDATE tag SET detail=? WHERE tag_id=?"));
        restore.addBindValue(originalDetail);
        restore.addBindValue(*tagA);
        QVERIFY(restore.exec());
    }
    QVERIFY(execSql(connection.database(),
                    QStringLiteral("INSERT INTO tag(tag_name,redirect_tag_id) VALUES"
                                   "('坏链一',%1)").arg(*tagA),
                    &error));
    QSqlQuery chain(connection.database());
    QVERIFY(chain.exec(QStringLiteral("SELECT last_insert_rowid()")));
    QVERIFY(chain.next());
    const qint64 chainOne = chain.value(0).toLongLong();
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("INSERT INTO tag(tag_name,redirect_tag_id) VALUES('坏链二',%1)")
                         .arg(chainOne),
                     &error),
             qPrintable(error));
    QVERIFY(expectPreviewError({{*tagA, *tagC, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("BROKEN_REDIRECT")));
    QVERIFY(execSql(connection.database(), QStringLiteral("DELETE FROM tag WHERE tag_name IN ('坏链一','坏链二')")));
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("CREATE TABLE extra_tag_ref(tag_id INTEGER, "
                                    "FOREIGN KEY(tag_id) REFERENCES tag(tag_id))"),
                     &error),
             qPrintable(error));
    QVERIFY(expectPreviewError({{*tagA, *tagC, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("UNSUPPORTED_TAG_REFERENCE")));
    QVERIFY(execSql(connection.database(), QStringLiteral("DROP TABLE extra_tag_ref")));

    // Relation limit: 10001 rows on one source must be rejected without writes.
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("WITH RECURSIVE seq(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM seq "
                                    "WHERE x<10001) INSERT INTO work(serial_number) "
                                    "SELECT 'P1-LIM-'||x FROM seq"),
                     &error),
             qPrintable(error));
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("INSERT INTO work_tag_relation(work_id,tag_id) "
                                    "SELECT work_id,%1 FROM work WHERE serial_number LIKE 'P1-LIM-%'")
                         .arg(*tagA),
                     &error),
             qPrintable(error));
    QVERIFY(expectPreviewError({{*tagA, *tagC, {}, QStringLiteral("equivalent")}},
                               QStringLiteral("LIMIT_EXCEEDED")));
    QVERIFY(execSql(connection.database(),
                    QStringLiteral("DELETE FROM work_tag_relation WHERE tag_id=%1").arg(*tagA)));
    QVERIFY(execSql(connection.database(),
                    QStringLiteral("DELETE FROM work WHERE serial_number LIKE 'P1-LIM-%'")));
    QVERIFY(execSql(connection.database(),
                    QStringLiteral("DELETE FROM work WHERE serial_number='REJECT-W1'")));
    QCOMPARE(dumpTagState(connection.database()), baseline);
    Q_UNUSED(beforeStale);
}

DARKEYE_TEST_MAIN(PublicRepositoryTest, QCoreApplication)
#include "PublicRepositoryTest.moc"
