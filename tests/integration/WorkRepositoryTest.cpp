#include "QtTestEntry.h"

#include "database/repositories/WorkRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/SchemaManager.h"
#include "database/Transaction.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

class WorkRepositoryTest final : public QObject
{
    Q_OBJECT

private slots:
    void insertsFindsAndSoftDeletesWork();
    void queryFailuresPreserveEmptyResultsAndErrors();
    void transactionRollsBackUnlessCommitted();
    void completeInsertCommitsRelationsAtomically();
    void searchesAndUpdatesWorkDetails();
    void renamesWorkAndPreservesPrivateLinksThroughDeletion();
    void keepsFanartWhileAnotherWorkReferencesIt();
    void updatesFanartByIdAfterReordering();
    void filtersRelationsAndPaginates();
    void filtersWorksWithLocalVideo();
    void tagOptionsKeepPythonColorOrder();
};

void WorkRepositoryTest::keepsFanartWhileAnotherWorkReferencesIt()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    darkeye::WorkRepository works(connection.database());
    darkeye::Work work;
    work.fanartJson = QStringLiteral(R"([{"file":"shared.jpg"}])");
    work.serialNumber = QStringLiteral("FANART-001");
    const auto first = works.insertComplete(work, {}, {}, {}, &error);
    work.serialNumber = QStringLiteral("FANART-002");
    const auto second = works.insertComplete(work, {}, {}, {}, &error);
    QVERIFY(first && second);
    QVERIFY(works.setDeletedMany({*first, *second}, true, &error));

    QStringList files;
    QVERIFY(works.permanentlyRemoveDeletedMany({*first}, nullptr, &error, &files));
    QVERIFY(files.isEmpty());
    QVERIFY(works.permanentlyRemoveDeletedMany({*second}, nullptr, &error, &files));
    QCOMPARE(files, QStringList{QStringLiteral("shared.jpg")});
}

void WorkRepositoryTest::updatesFanartByIdAfterReordering()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    darkeye::WorkRepository works(connection.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("FANART-003");
    const auto url = QStringLiteral("https://invalid.example/shared.jpg");
    work.fanartJson = QStringLiteral(R"([{"url":"%1"},{"url":"%1"}])").arg(url);
    const auto workId = works.insertComplete(work, {}, {}, {}, &error);
    QVERIFY2(workId, qPrintable(error));
    const auto saved = works.findById(*workId, &error);
    QVERIFY2(saved, qPrintable(error));
    const auto entries = QJsonDocument::fromJson(saved->fanartJson.toUtf8()).array();
    QCOMPARE(entries.size(), 2);
    const qint64 firstId = entries.at(0).toObject().value(QStringLiteral("id")).toInteger();
    const qint64 secondId = entries.at(1).toObject().value(QStringLiteral("id")).toInteger();
    QVERIFY(firstId > 0 && secondId > 0 && firstId != secondId);

    work = *saved;
    work.fanartJson = QString::fromUtf8(
        QJsonDocument(QJsonArray{entries.at(1), entries.at(0)}).toJson(QJsonDocument::Compact));
    QVERIFY2(works.updateDetails(work, &error), qPrintable(error));
    QVERIFY2(works.updateFanartImage(*workId, work.serialNumber, firstId, url, {}, url,
                                    QStringLiteral("downloaded.jpg"), &error), qPrintable(error));
    QVERIFY(!works.updateFanartImage(*workId, work.serialNumber, firstId, url, {}, url,
                                     QStringLiteral("stale.jpg"), &error));
    const auto reloaded = works.findById(*workId);
    QVERIFY(reloaded);
    const auto reordered = QJsonDocument::fromJson(reloaded->fanartJson.toUtf8()).array();
    QCOMPARE(reordered.size(), 2);
    QCOMPARE(reordered.at(0).toObject().value(QStringLiteral("id")).toInteger(), secondId);
    QVERIFY(reordered.at(0).toObject().value(QStringLiteral("file")).toString().isEmpty());
    QCOMPARE(reordered.at(1).toObject().value(QStringLiteral("id")).toInteger(), firstId);
    QCOMPARE(reordered.at(1).toObject().value(QStringLiteral("file")).toString(),
             QStringLiteral("downloaded.jpg"));
}

void WorkRepositoryTest::renamesWorkAndPreservesPrivateLinksThroughDeletion()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection, privateConnection;
    QString error;
    const auto privatePath = directory.filePath(QStringLiteral("private.db"));
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(privateConnection.open(privatePath, false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private, &error));

    darkeye::WorkRepository works(connection.database());
    const auto id = works.insertSerial(QStringLiteral("OLD-001"), &error);
    QVERIFY(id);
    QVERIFY(works.insertSerial(QStringLiteral("EXISTING-001"), &error));
    QSqlQuery record(privateConnection.database());
    record.prepare(QStringLiteral("INSERT INTO favorite_work(work_id,serial_number) VALUES(?,?)"));
    record.addBindValue(*id);
    record.addBindValue(QStringLiteral("OLD-001"));
    QVERIFY(record.exec());
    record.finish();

    auto work = *works.findById(*id, &error);
    const auto oldSerial = work.serialNumber;
    work.serialNumber = QStringLiteral("EXISTING-001");
    QVERIFY(!works.updateComplete({work, {}, {}, {}, oldSerial, privatePath}, &error));
    QCOMPARE(works.findById(*id)->serialNumber, oldSerial);
    work.serialNumber = QStringLiteral("NEW-001");
    QVERIFY2(works.updateComplete({work, {}, {}, {}, oldSerial, privatePath}, &error), qPrintable(error));
    QCOMPARE(works.findIdBySerial(work.serialNumber), id);
    darkeye::WorkRepository::Update change{work};
    change.originalCover = QStringLiteral("original.jpg");
    change.expectedOriginalCover = QString();
    QVERIFY(works.updateComplete(change, &error));
    QVERIFY(!works.updateComplete(change, &error));
    QVERIFY(works.updateComplete({work}, &error));
    QCOMPARE(works.findById(*id)->imageUrl, QStringLiteral("original.jpg"));
    change.expectedOriginalCover = change.originalCover;
    change.originalCover = QString();
    QVERIFY(works.updateComplete(change, &error));
    QVERIFY(works.findById(*id)->imageUrl.isEmpty());
    QVERIFY(works.updateCustomCover(*works.findById(*id), QStringLiteral("alternate.png"), &error));
    QSqlQuery covers(connection.database());
    QVERIFY(covers.exec(QStringLiteral(
        "INSERT INTO work_cover_source(work_id, url) VALUES "
        "(%1, 'https://invalid.example/front.jpg'), (%1, 'https://invalid.example/back.jpg')").arg(*id)));
    QVERIFY(!covers.exec(QStringLiteral(
        "INSERT INTO work_cover_source(work_id, url) VALUES(-1, 'https://invalid.example/orphan.jpg')")));
    QVERIFY(works.setDeleted(*id, true, &error));
    QVERIFY(!works.updateComplete({work}, &error));
    QStringList images;
    QVERIFY(works.permanentlyRemoveDeletedMany({*id}, &images, &error));
    QCOMPARE(images, QStringList{QStringLiteral("alternate.png")});
    QVERIFY(covers.exec(QStringLiteral("SELECT COUNT(*) FROM work_cover_source")));
    QVERIFY(covers.next());
    QCOMPARE(covers.value(0).toInt(), 0);
    QVERIFY(record.exec(QStringLiteral("SELECT work_id,serial_number FROM favorite_work")));
    QVERIFY(record.next());
    QCOMPARE(record.value(0).toLongLong(), *id);
    QCOMPARE(record.value(1).toString(), work.serialNumber);
}

void WorkRepositoryTest::tagOptionsKeepPythonColorOrder()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(QDir(directory.path()).filePath("public.db"), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery seed(connection.database());
    QVERIFY(seed.exec(QStringLiteral("DELETE FROM tag")));
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag_type(tag_type_id,tag_type_name,tag_order) VALUES(999,'type',1)")));
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag(tag_id,tag_name,tag_type_id,color) VALUES"
                                    "(1,'Z',999,'#000000'),(2,'A',999,'#000000'),(3,'B',999,'#ffffff')")));
    darkeye::WorkRepository works(connection.database());
    const auto options = works.tagOptions();
    QCOMPARE(options.size(), 3);
    QCOMPARE(options[0].id, 1);
    QCOMPARE(options[1].id, 2);
    QCOMPARE(options[2].id, 3);
    darkeye::ReferenceRepository references(connection.database());
    const auto records = references.listTags(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(records.size(), 3);
    for (int i = 0; i < 3; ++i)
        QCOMPARE(records[i].id, options[i].id);
}

void WorkRepositoryTest::insertsFindsAndSoftDeletesWork()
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

    darkeye::WorkRepository repository(connection.database());
    const std::optional<qint64> id =
        repository.insertSerial(QStringLiteral("  ABC-123  "), &errorMessage);
    QVERIFY2(id.has_value(), qPrintable(errorMessage));
    QVERIFY(repository.existsSerial(QStringLiteral("abc-123"), &errorMessage));
    QCOMPARE(repository.findIdBySerial(QStringLiteral("ABC-123"), &errorMessage), id);
    QVERIFY(!repository.findIdBySerial(QStringLiteral("abc-123"), &errorMessage).has_value());

    const std::optional<darkeye::Work> work = repository.findById(*id, &errorMessage);
    QVERIFY(work.has_value());
    QCOMPARE(work->serialNumber, QStringLiteral("ABC-123"));
    QVERIFY(!work->deleted);

    QVERIFY(repository.setDeleted(*id, true, &errorMessage));
    QCOMPARE(repository.allIds(false, &errorMessage).size(), 0);
    QCOMPARE(repository.allIds(true, &errorMessage), QList<qint64>{*id});
}

void WorkRepositoryTest::queryFailuresPreserveEmptyResultsAndErrors()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(temporaryDirectory.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &error),
             qPrintable(error));
    darkeye::WorkRepository repository(connection.database());

    QVERIFY(!repository.findIdBySerial(QStringLiteral("NONE"), &error).has_value());
    QVERIFY(error.isEmpty());
    const auto existing = repository.existingSerials({QStringLiteral("NONE")}, &error);
    QVERIFY(existing.has_value());
    QVERIFY(existing->isEmpty());
    QVERIFY(error.isEmpty());
    QVERIFY(repository.allIds(false, &error).isEmpty());
    QVERIFY(error.isEmpty());

    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE work RENAME TO work_offline")));
    error.clear();
    QVERIFY(!repository.findIdBySerial(QStringLiteral("NONE"), &error).has_value());
    QVERIFY(!error.isEmpty());
    QVERIFY(!repository.findIdBySerial(QStringLiteral("NONE"), nullptr).has_value());
    error.clear();
    QVERIFY(!repository.existingSerials({QStringLiteral("NONE")}, &error).has_value());
    QVERIFY(!error.isEmpty());
    QVERIFY(!repository.existingSerials({QStringLiteral("NONE")}, nullptr).has_value());
    error.clear();
    QVERIFY(repository.allIds(false, &error).isEmpty());
    QVERIFY(!error.isEmpty());
    QVERIFY(repository.allIds(false, nullptr).isEmpty());
}

void WorkRepositoryTest::transactionRollsBackUnlessCommitted()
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
    darkeye::WorkRepository repository(connection.database());

    {
        darkeye::Transaction transaction(connection.database());
        QVERIFY2(transaction.isActive(), qPrintable(transaction.errorString()));
        QVERIFY(repository.insertSerial(QStringLiteral("ROLLBACK-1"), &errorMessage).has_value());
    }

    QVERIFY(!repository.existsSerial(QStringLiteral("ROLLBACK-1"), &errorMessage));
}

void WorkRepositoryTest::completeInsertCommitsRelationsAtomically()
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

    QSqlQuery seed(connection.database());
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO actress DEFAULT VALUES")));
    const qint64 actressId = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO actress DEFAULT VALUES")));
    const qint64 secondActressId = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO actor DEFAULT VALUES")));
    const qint64 actorId = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES('tag')")));
    const qint64 tagId = seed.lastInsertId().toLongLong();

    darkeye::Work work;
    work.serialNumber = QStringLiteral("FULL-1");
    work.runtime = 120;
    work.notes = QStringLiteral("notes");
    work.fanzaVideoId = QStringLiteral("sample00001");
    work.fanzaDvdId = QStringLiteral("00001");
    work.dugaId = QStringLiteral("sample-0001");
    work.mgsId = QStringLiteral("001sample00001");
    darkeye::WorkRepository repository(connection.database());
    const auto workId =
        repository.insertComplete(work, {actressId, actressId}, {actorId}, {tagId}, &errorMessage);
    QVERIFY2(workId.has_value(), qPrintable(errorMessage));

    QSqlQuery countQuery(connection.database());
    QVERIFY(countQuery.exec(QStringLiteral("SELECT (SELECT COUNT(*) FROM work_actress_relation), "
                                           "(SELECT COUNT(*) FROM work_actor_relation), "
                                           "(SELECT COUNT(*) FROM work_tag_relation)")));
    QVERIFY(countQuery.next());
    QCOMPARE(countQuery.value(0).toInt(), 1);
    QCOMPARE(countQuery.value(1).toInt(), 1);
    QCOMPARE(countQuery.value(2).toInt(), 1);

    darkeye::Work invalidWork;
    invalidWork.serialNumber = QStringLiteral("ROLLBACK-FK");
    QVERIFY(!repository.insertComplete(invalidWork, {999999}, {}, {}, &errorMessage).has_value());
    QVERIFY(!repository.existsSerial(QStringLiteral("ROLLBACK-FK"), &errorMessage));

    darkeye::Work updated = *repository.findById(*workId, &errorMessage);
    QCOMPARE(updated.fanzaVideoId, work.fanzaVideoId);
    QCOMPARE(updated.fanzaDvdId, work.fanzaDvdId);
    QCOMPARE(updated.dugaId, work.dugaId);
    QCOMPARE(updated.mgsId, work.mgsId);
    updated.fanzaVideoId = QStringLiteral("sample00002");
    updated.fanzaDvdId.clear();
    updated.mgsId = QStringLiteral("001sample00002");
    updated.notes = QStringLiteral("事务内更新");
    QVERIFY(!repository.updateComplete({updated, {999999}, {}, {}}, &errorMessage));
    QCOMPARE(repository.findById(*workId)->notes, QStringLiteral("notes"));
    QCOMPARE(repository.findDetailsById(*workId)->actresses.first().id, actressId);
    QVERIFY2(repository.updateComplete({updated, {secondActressId}, {}, {tagId}}, &errorMessage),
             qPrintable(errorMessage));
    const auto updatedDetails = repository.findDetailsById(*workId, &errorMessage);
    QVERIFY(updatedDetails.has_value());
    QCOMPARE(updatedDetails->work.notes, QStringLiteral("事务内更新"));
    QCOMPARE(updatedDetails->work.fanzaVideoId, updated.fanzaVideoId);
    QVERIFY(updatedDetails->work.fanzaDvdId.isNull());
    QCOMPARE(updatedDetails->work.dugaId, work.dugaId);
    QCOMPARE(updatedDetails->work.mgsId, updated.mgsId);
    QCOMPARE(updatedDetails->actresses.size(), 1);
    QCOMPARE(updatedDetails->actresses.first().id, secondActressId);
    QVERIFY(updatedDetails->actors.isEmpty());
    QCOMPARE(updatedDetails->tags.size(), 1);

    errorMessage.clear();
    const auto snapshots = repository.loadCrawlSnapshots(&errorMessage);
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
    QCOMPARE(snapshots.size(), 1);
    QCOMPARE(snapshots.first().serial, QStringLiteral("FULL-1"));
    QCOMPARE(snapshots.first().values.value(QStringLiteral("runtime")).toInt(), 120);
    QCOMPARE(snapshots.first().values.value(QStringLiteral("actress_count")).toInt(), 1);
    QCOMPARE(snapshots.first().values.value(QStringLiteral("actor_count")).toInt(), 0);
    QCOMPARE(snapshots.first().values.value(QStringLiteral("tag_count")).toInt(), 1);

    QVERIFY2(repository.setDeleted(*workId, true, &errorMessage), qPrintable(errorMessage));
    QVERIFY(repository.loadCrawlSnapshots(&errorMessage).isEmpty());
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
}

void WorkRepositoryTest::searchesAndUpdatesWorkDetails()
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

    darkeye::WorkRepository repository(connection.database());
    darkeye::Work first;
    first.serialNumber = QStringLiteral("ABC-010");
    first.chineseTitle = QStringLiteral("海边故事");
    first.director = QStringLiteral("测试导演");
    first.releaseDate = QStringLiteral("2025-01-02");
    const auto firstId = repository.insertComplete(first, {}, {}, {}, &errorMessage);
    QVERIFY2(firstId.has_value(), qPrintable(errorMessage));
    const auto deletedId = repository.insertSerial(QStringLiteral("ABC-999"), &errorMessage);
    QVERIFY(deletedId.has_value());
    QVERIFY(repository.setDeleted(*deletedId, true, &errorMessage));

    darkeye::WorkSearch search;
    search.keyword = QStringLiteral("海边");
    search.order = darkeye::WorkSortOrder::SerialAscending;
    const QList<darkeye::WorkSummary> results = repository.search(search, &errorMessage);
    QCOMPARE(results.size(), 1);
    QCOMPARE(results.first().id, *firstId);
    QCOMPARE(results.first().serialNumber, QStringLiteral("ABC-010"));

    darkeye::Work updated = *repository.findById(*firstId, &errorMessage);
    updated.chineseTitle = QStringLiteral("更新后的标题");
    updated.runtime = 95;
    updated.notes = QStringLiteral("保留换行\n第二行");
    QVERIFY2(repository.updateDetails(updated, &errorMessage), qPrintable(errorMessage));
    const auto loaded = repository.findById(*firstId, &errorMessage);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->serialNumber, QStringLiteral("ABC-010"));
    QCOMPARE(loaded->chineseTitle, QStringLiteral("更新后的标题"));
    QCOMPARE(loaded->runtime, std::optional<int>(95));
    QCOMPARE(loaded->notes, QStringLiteral("保留换行\n第二行"));
}

void WorkRepositoryTest::filtersRelationsAndPaginates()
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

    QSqlQuery seed(connection.database());
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO actress DEFAULT VALUES")));
    const qint64 actressId = seed.lastInsertId().toLongLong();
    seed.prepare(QStringLiteral(
        "INSERT INTO actress_name(actress_id, name_type, cn, jp) VALUES(?, 1, ?, ?)"));
    seed.addBindValue(actressId);
    seed.addBindValue(QStringLiteral("关联女优"));
    seed.addBindValue(QStringLiteral("関連女優"));
    QVERIFY(seed.exec());
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO actor DEFAULT VALUES")));
    const qint64 actorId = seed.lastInsertId().toLongLong();
    seed.prepare(QStringLiteral("INSERT INTO actor_name(actor_id, name_type, cn) VALUES(?, 1, ?)"));
    seed.addBindValue(actorId);
    seed.addBindValue(QStringLiteral("关联男优"));
    QVERIFY(seed.exec());
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES('精确标签')")));
    const qint64 tagId = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES('第二标签')")));
    const qint64 secondTagId = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(
        QStringLiteral("INSERT INTO maker(jp_name, aliases) VALUES('メーカー', '目标片商')")));
    const qint64 makerId = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(
        QStringLiteral("INSERT INTO label(jp_name, aliases) VALUES('レーベル', '目标厂牌')")));
    const qint64 labelId = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(
        QStringLiteral("INSERT INTO series(cn_name, jp_name) VALUES('目标系列', 'シリーズ')")));
    const qint64 seriesId = seed.lastInsertId().toLongLong();

    darkeye::WorkRepository repository(connection.database());
    darkeye::Work matching;
    matching.serialNumber = QStringLiteral("FILTER-001");
    matching.chineseTitle = QStringLiteral("筛选目标");
    matching.chineseStory = QStringLiteral("海边的故事内容");
    matching.notes = QStringLiteral("只在简单笔记中");
    matching.makerId = makerId;
    matching.labelId = labelId;
    matching.seriesId = seriesId;
    const auto matchingId = repository.insertComplete(matching, {actressId}, {actorId},
                                                      {tagId, secondTagId}, &errorMessage);
    QVERIFY2(matchingId.has_value(), qPrintable(errorMessage));
    darkeye::Work other;
    other.serialNumber = QStringLiteral("FILTER-002");
    other.chineseTitle = QStringLiteral("无关联作品");
    const auto otherId = repository.insertComplete(other, {}, {}, {}, &errorMessage);
    QVERIFY2(otherId.has_value(), qPrintable(errorMessage));

    darkeye::WorkSearch search;
    search.actressName = QStringLiteral("関連");
    search.actorName = QStringLiteral("男优");
    search.tagName = QStringLiteral("精确");
    search.chineseStory = QStringLiteral("故事内容");
    search.notes = QStringLiteral("简单笔记");
    search.makerName = QStringLiteral("片商");
    search.labelName = QStringLiteral("レーベル");
    search.seriesName = QStringLiteral("系列");
    search.tagIds = {tagId, secondTagId};
    const auto total = repository.count(search, &errorMessage);
    QVERIFY2(total.has_value(), qPrintable(errorMessage));
    QCOMPARE(*total, 1);
    const auto filtered = repository.search(search, &errorMessage);
    QCOMPARE(filtered.size(), 1);
    QCOMPARE(filtered.first().serialNumber, QStringLiteral("FILTER-001"));

    using Condition = darkeye::WorkCondition;
    using Group = Condition::Group;
    using Operation = Group::Operation;
    darkeye::WorkCriteria tag;
    tag.tagIds = {tagId};
    darkeye::WorkCriteria serial;
    serial.serialNumber = other.serialNumber;
    darkeye::WorkCriteria maker;
    maker.makerId = makerId;
    const Condition alternatives{Group{Operation::Any, {Condition{tag}, Condition{serial}}}};
    const Condition excluded{Group{Operation::None, {Condition{maker}}}};
    darkeye::WorkSearch composed;
    composed.condition = alternatives;
    composed.limit = 1;
    QCOMPARE(repository.count(composed, &errorMessage), std::optional<int>{2});
    QCOMPARE(repository.search(composed, &errorMessage).size(), 1);
    QCOMPARE(repository.matchingWorkIds(composed, &errorMessage),
             (QSet<qint64>{*matchingId, *otherId}));
    composed.condition = Condition{Group{Operation::All, {alternatives, excluded}}};
    QCOMPARE(repository.count(composed, &errorMessage), std::optional<int>{1});
    QCOMPARE(repository.matchingWorkIds(composed, &errorMessage), QSet<qint64>{*otherId});
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));

    QVERIFY(repository.makerSuggestions().contains(QStringLiteral("メーカー")));
    QVERIFY(repository.labelSuggestions().contains(QStringLiteral("レーベル")));
    QVERIFY(repository.seriesSuggestions().contains(QStringLiteral("目标系列")));

    const auto details = repository.findDetailsById(*matchingId, &errorMessage);
    QVERIFY2(details.has_value(), qPrintable(errorMessage));
    QCOMPARE(details->makerName, QStringLiteral("メーカー"));
    QCOMPARE(details->labelName, QStringLiteral("レーベル"));
    QCOMPARE(details->seriesName, QStringLiteral("目标系列"));
    QCOMPARE(details->actresses.size(), 1);
    QCOMPARE(details->actresses.first().name, QStringLiteral("关联女优"));
    QCOMPARE(details->actors.size(), 1);
    QCOMPARE(details->actors.first().name, QStringLiteral("关联男优"));
    QCOMPARE(details->tags.size(), 2);

    darkeye::WorkSearch paged;
    // Own all three pagination rows instead of depending on initialization data.
    QVERIFY(repository.insertSerial(QStringLiteral("FILTER-000"), &errorMessage).has_value());
    paged.order = darkeye::WorkSortOrder::SerialAscending;
    paged.limit = 1;
    paged.offset = 1;
    const auto secondPage = repository.search(paged, &errorMessage);
    QCOMPARE(secondPage.size(), 1);
    QCOMPARE(secondPage.first().serialNumber, QStringLiteral("FILTER-001"));
    QCOMPARE(repository.count(paged, &errorMessage), std::optional<int>(3));
    paged.offset = 2;
    const auto thirdPage = repository.search(paged, &errorMessage);
    QCOMPARE(thirdPage.size(), 1);
    QCOMPARE(thirdPage.first().serialNumber, QStringLiteral("FILTER-002"));
}

void WorkRepositoryTest::filtersWorksWithLocalVideo()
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

    darkeye::WorkRepository repository(connection.database());
    darkeye::Work withVideo;
    withVideo.serialNumber = QStringLiteral("VIDEO-001");
    withVideo.videoUrl = QStringLiteral("C:/videos/VIDEO-001.mp4");
    QVERIFY2(repository.insertComplete(withVideo, {}, {}, {}, &errorMessage).has_value(),
             qPrintable(errorMessage));
    darkeye::Work withoutVideo;
    withoutVideo.serialNumber = QStringLiteral("VIDEO-002");
    withoutVideo.videoUrl = QStringLiteral("   ");
    QVERIFY2(repository.insertComplete(withoutVideo, {}, {}, {}, &errorMessage).has_value(),
             qPrintable(errorMessage));

    darkeye::WorkSearch search;
    search.requireLocalVideo = true;
    search.order = darkeye::WorkSortOrder::SerialAscending;
    QCOMPARE(repository.count(search, &errorMessage), std::optional<int>(1));
    const QList<darkeye::WorkSummary> results = repository.search(search, &errorMessage);
    QCOMPARE(results.size(), 1);
    QCOMPARE(results.first().serialNumber, QStringLiteral("VIDEO-001"));
}

DARKEYE_TEST_MAIN(WorkRepositoryTest, QCoreApplication)
#include "WorkRepositoryTest.moc"
