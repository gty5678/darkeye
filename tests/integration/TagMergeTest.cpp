#include "TagMergeController.h"
#include "database/repositories/TagQueryRepository.h"
#include <QSettings>
#include "database/DataChangeSet.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/TagMergeService.h"
#include "settings/Paths.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <cstdlib>
#include <QSaveFile>
#include <QSignalSpy>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <memory>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

using namespace darkeye;

namespace
{

auto callMerge(TagMergeController *controller, MergeAction action, const QJsonObject &args, int = 0)
{
    return std::make_shared<MergeResult>(controller->execute(action, args));
}

QJsonObject mergeEntry(qint64 sourceId, qint64 targetId, const QString &reason = {},
                       const QString &relation = QStringLiteral("equivalent"))
{
    return QJsonObject{
        {QStringLiteral("source_ids"), QJsonArray{QString::number(sourceId)}},
        {QStringLiteral("target_id"), QString::number(targetId)},
        {QStringLiteral("reason"), reason},
        {QStringLiteral("relation"), relation},
    };
}

QJsonObject previewArguments(const QJsonObject &entry)
{
    return QJsonObject{
        {QStringLiteral("merges"), QJsonArray{entry}},
    };
}

QJsonObject findHistoryRecord(const QJsonArray &history, const QString &operationId)
{
    for (const QJsonValue &value : history) {
        const QJsonObject object = value.toObject();
        if (object.value(QStringLiteral("operation_id")).toString() == operationId)
            return object;
    }
    return {};
}

QJsonObject readJsonObject(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool writeJsonObject(const QString &path, const QJsonObject &object)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (file.write(bytes) != bytes.size())
        return false;
    return file.commit();
}

bool execSql(QSqlDatabase database, const QString &sql, QString *error = nullptr)
{
    QSqlQuery query(database);
    if (query.exec(sql))
        return true;
    if (error != nullptr)
        *error = query.lastError().text() + QStringLiteral(" | ") + sql;
    return false;
}

QString journalDirectory(const settings::Paths &paths)
{
    return QDir(paths.dataDirectory()).filePath(QStringLiteral("mcp/tag-merge-operations"));
}

struct Fixture final
{
    QTemporaryDir directory;
    std::unique_ptr<settings::Paths> paths;
    SqliteConnection connection;
    ReferenceRepository *references = nullptr;
    qint64 sourceId = 0;
    qint64 targetId = 0;
    qint64 aliasTagId = 0;
    qint64 firstWorkId = 0;
    qint64 secondWorkId = 0;
    qint64 sourceWorkTagId = 0;
    QString error;

    bool init()
    {
        if (!directory.isValid())
            return false;
        paths = std::make_unique<settings::Paths>(directory.path(),
                                                  directory.filePath(QStringLiteral("data")));
        if (!paths->ensureRuntimeDirectories(&error))
            return false;
        if (!QDir().mkpath(QFileInfo(paths->publicDatabase()).absolutePath())) {
            error = QStringLiteral("cannot create public dir");
            return false;
        }
        if (!connection.open(paths->publicDatabase(), false, &error))
            return false;
        if (!SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error))
            return false;
        references = new ReferenceRepository(connection.database());
        const auto target = references->createTag(
            {.name = QStringLiteral("MCP合并目标"),
             .color = QStringLiteral("#123456"),
             .detail = QStringLiteral("目标说明"),
             .nameLanguage = QStringLiteral("ja")},
            &error);
        TagRecord source;
        source.name = QStringLiteral("MCP合并源");
        source.color = QStringLiteral("#654321");
        source.detail = QStringLiteral("源说明");
        source.nameLanguage = QStringLiteral("zh_CN");
        source.aliases = {QStringLiteral("MCP合并源别名")};
        source.aliasLanguages = {{QStringLiteral("MCP合并源别名"), QStringLiteral("ja")}};
        const auto sourceCreated = references->createTag(source, &error);
        if (!target || !sourceCreated) {
            error = error.isEmpty() ? QStringLiteral("tag creation failed") : error;
            return false;
        }
        targetId = *target;
        sourceId = *sourceCreated;
        QSqlQuery aliasQuery(connection.database());
        aliasQuery.prepare(QStringLiteral("SELECT tag_id FROM tag WHERE tag_name=?"));
        aliasQuery.addBindValue(QStringLiteral("MCP合并源别名"));
        if (!aliasQuery.exec() || !aliasQuery.next()) {
            error = aliasQuery.lastError().text();
            return false;
        }
        aliasTagId = aliasQuery.value(0).toLongLong();
        aliasQuery.finish();
        if (!execSql(connection.database(),
                     QStringLiteral("INSERT INTO work(serial_number) VALUES('MCP-W1'),('MCP-W2')"),
                     &error))
            return false;
        QSqlQuery workQuery(connection.database());
        workQuery.prepare(QStringLiteral("SELECT work_id FROM work WHERE serial_number=?"));
        workQuery.addBindValue(QStringLiteral("MCP-W1"));
        if (!workQuery.exec() || !workQuery.next()) {
            error = workQuery.lastError().text();
            return false;
        }
        firstWorkId = workQuery.value(0).toLongLong();
        workQuery.finish();
        workQuery.addBindValue(QStringLiteral("MCP-W2"));
        if (!workQuery.exec() || !workQuery.next()) {
            error = workQuery.lastError().text();
            return false;
        }
        secondWorkId = workQuery.value(0).toLongLong();
        QSqlQuery relation(connection.database());
        relation.prepare(QStringLiteral(
            "INSERT INTO work_tag_relation(work_id,tag_id) VALUES(?,?)"));
        relation.addBindValue(firstWorkId);
        relation.addBindValue(sourceId);
        if (!relation.exec()) {
            error = relation.lastError().text();
            return false;
        }
        sourceWorkTagId = relation.lastInsertId().toLongLong();
        return true;
    }

    ~Fixture()
    {
        delete references;
    }

    qint64 redirectedTarget(qint64 tagId)
    {
        QSqlQuery query(connection.database());
        query.prepare(QStringLiteral("SELECT COALESCE(redirect_tag_id,0) FROM tag WHERE tag_id=?"));
        query.addBindValue(tagId);
        if (!query.exec() || !query.next())
            return 0;
        return query.value(0).toLongLong();
    }

    QJsonObject relationRow(qint64 workTagId)
    {
        QSqlQuery query(connection.database());
        query.prepare(QStringLiteral("SELECT work_id,tag_id FROM work_tag_relation WHERE work_tag_id=?"));
        query.addBindValue(workTagId);
        if (!query.exec() || !query.next())
            return {};
        return QJsonObject{{QStringLiteral("work_id"), QString::number(query.value(0).toLongLong())},
                           {QStringLiteral("tag_id"), QString::number(query.value(1).toLongLong())}};
    }
};

QJsonObject preparedJournalDocument(const QString &operationId, const QString &requestId,
                                    const QList<qint64> &scopeIds, const QJsonObject &before,
                                    const QJsonObject &after, const QString &status = QStringLiteral("prepared"))
{
    QJsonArray scopeArray;
    for (qint64 id : scopeIds)
        scopeArray.append(QString::number(id));
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    return QJsonObject{
        {QStringLiteral("version"), 1},
        {QStringLiteral("operation_id"), operationId},
        {QStringLiteral("request_id"), requestId},
        {QStringLiteral("plan_id"), QStringLiteral("plan-recovery")},
        {QStringLiteral("plan_hash"), QStringLiteral("recoveryhash")},
        {QStringLiteral("database_identity"), before.value(QStringLiteral("database_identity"))},
        {QStringLiteral("session_id"), QStringLiteral("old-session")},
        {QStringLiteral("status"), status},
        {QStringLiteral("failure_code"), QString()},
        {QStringLiteral("failure_message"), QString()},
        {QStringLiteral("backup_id"), QString()},
        {QStringLiteral("backup_path"), QString()},
        {QStringLiteral("backup_sha256"), QString()},
        {QStringLiteral("created_at"), now},
        {QStringLiteral("updated_at"), now},
        {QStringLiteral("summary"), QJsonObject{}},
        {QStringLiteral("merges"), QJsonArray{}},
        {QStringLiteral("scope_tag_ids"), scopeArray},
        {QStringLiteral("before_snapshot"), before},
        {QStringLiteral("after_snapshot"), after},
        {QStringLiteral("backup"), QJsonObject{}},
    };
}

} // namespace

class TagMergeTest final : public QObject
{
    Q_OBJECT

private slots:
    void cliProposal();
    void lockedAliases();
    void workerExitRecovery();
    void largeFixture();
    void exactUndoAndConflict();
    void previewsAppliesReplaysAndPersistsJournalAndBackup();
    void rejectsInvalidStaleDeniedCancelledExpired();
    void failsClosedOnBackupAndJournalWriteFailures();
    void recoversPreparedJournalAndBlocksUnknownOrCorrupt();
    void concurrentApplyWhileConfirmingFailsSafelyWithoutDoubleWrite();
    void simulatesPostCommitJournalFailureAndRecovers();
    void rejectsAliasRelationAnomalyInPreviewAndUnderLock();
    void recoversPendingJournalAndBlocksSamePathReplacement();
    void ambiguousPreparedSnapshotIsUnknownAndBlocked();
};

void TagMergeTest::cliProposal()
{
    Fixture f;
    QVERIFY2(f.init(), qPrintable(f.error));
    const auto db = f.connection.database();
    const auto other = f.references->createTag({.name = "Other"}, &f.error);
    QVERIFY(other);
    const auto submitEntries = [&](const QJsonArray &entries) {
        QFile input(f.directory.filePath("batch.json"));
        if (!input.open(QIODevice::WriteOnly)) return QJsonObject{};
        input.write(QJsonDocument(QJsonObject{{"merges", entries}}).toJson());
        input.close();
        QProcess cli;
        cli.start(DARKEYE_CLI, {"--data-dir", f.paths->dataDirectory(), "tag", "merge", input.fileName()});
        if (!cli.waitForFinished()) return QJsonObject{};
        return QJsonDocument::fromJson(cli.readAllStandardOutput()).object();
    };
    const auto submit = [&](const QString &reason) {
        return submitEntries({mergeEntry(f.sourceId, f.targetId, reason),
                              mergeEntry(*other, f.targetId)});
    };
    QCOMPARE(submitEntries({mergeEntry(1, f.targetId)})["code"].toString(), "PROTECTED_TAG");
    QCOMPARE(submitEntries({mergeEntry(f.sourceId, f.targetId),
                            mergeEntry(f.sourceId, *other)})["code"].toString(), "INVALID_MERGE");
    QCOMPARE(submitEntries({QJsonObject{{"source_ids", QJsonArray{123}},
                                        {"target_id", "456"}}})["code"].toString(), "INVALID_PARAMS");
    const auto first = submit("test");
    QVERIFY2(first["ok"].toBool(), qPrintable(first["message"].toString()));
    QCOMPARE(first["source_count"].toInt(), 2);
    QCOMPARE(submit("test"), first);
    TagMergeController controller(db, *f.paths);
    int prompts = 0;
    controller.setMergeConfirmationHandler([&](const auto &) {
        return ++prompts == 1 ? MergeDecision::Cancelled : MergeDecision::Approved;
    });
    const auto path = first["proposal"].toString();
    QCOMPARE(f.redirectedTarget(f.sourceId), 0);
    QCOMPARE(f.redirectedTarget(*other), 0);
    const auto altered = f.directory.filePath("cli-edited.json");
    QVERIFY(QFile::copy(path, altered));
    QCOMPARE(controller.reviewProposal(altered).errorCode, "INVALID_PARAMS");
    QCOMPARE(prompts, 0);
    QCOMPARE(controller.reviewProposal(path).errorCode, "CANCELLED");
    QCOMPARE(controller.reviewProposal(path).errorCode, "CANCELLED");
    QCOMPARE(prompts, 1);
    const auto stale = submit("revised")["proposal"].toString();
    QVERIFY(f.references->renameTag(*other, "Changed", &f.error));
    QCOMPARE(controller.reviewProposal(stale).errorCode, "CONFLICT");
    QCOMPARE(prompts, 1);
    const auto current = submit("revised")["proposal"].toString();
    const auto result = controller.reviewProposal(current);
    QVERIFY2(result.ok, qPrintable(result.errorMessage));
    QCOMPARE(result.result["status"].toString(), "committed");
    QCOMPARE(f.redirectedTarget(f.sourceId), f.targetId);
    QCOMPARE(f.redirectedTarget(*other), f.targetId);
    QVERIFY(controller.reviewProposal(current).ok);
    QCOMPARE(prompts, 2);
    const auto undo = controller.execute(MergeAction::UndoPreview,
                                         {{"operation_id", result.result["operation_id"]}});
    QVERIFY(undo.ok);
    QVERIFY(controller.execute(MergeAction::UndoApply,
        {{"undo_plan_id", undo.result["undo_plan_id"]}, {"request_id", "undo-cli"}}).ok);
    QCOMPARE(prompts, 3);
    QCOMPARE(f.redirectedTarget(f.sourceId), 0);
    QCOMPARE(f.redirectedTarget(*other), 0);
    QVERIFY(submit("after undo")["ok"].toBool());
}

void TagMergeTest::lockedAliases()
{
    Fixture f;
    QVERIFY(f.init());
    QSettings settings(f.paths->settingsFile(), QSettings::IniFormat);
    settings.setValue("Mcp/LockedTagIds", QStringList{QString::number(f.aliasTagId)});
    settings.sync();
    TagMergeController controller(f.connection.database(), *f.paths);
    const auto result = callMerge(&controller, MergeAction::Preview,
                                 previewArguments(mergeEntry(f.sourceId, f.targetId)));
    QCOMPARE(result->errorCode, "PROTECTED_TAG");
}

void TagMergeTest::workerExitRecovery()
{
    const QString directory = qEnvironmentVariable("DARKEYE_TEST_WORKER_DATA");
    if (!directory.isEmpty()) {
        settings::Paths paths(QCoreApplication::applicationDirPath(), directory);
        SqliteConnection connection;
        QString error;
        QVERIFY(connection.open(paths.publicDatabase(), false, &error));
        const auto source = qEnvironmentVariableIntValue("DARKEYE_TEST_SOURCE");
        const auto target = qEnvironmentVariableIntValue("DARKEYE_TEST_TARGET");
        const bool early = qEnvironmentVariableIsSet("DARKEYE_TEST_PRECOMMIT");
        if (early) {
            TagMergeService service(connection.database());
            QVERIFY(QDir().mkpath(journalDirectory(paths)));
            const auto interrupt = [&](const TagMergeExecution &execution, QString *, QString *) {
                const auto record = preparedJournalDocument("op-worker", "worker",
                    execution.plan.scopeTagIds, QJsonDocument::fromJson(execution.beforeSnapshot).object(),
                    QJsonDocument::fromJson(execution.afterSnapshot).object());
                if (writeJsonObject(QDir(journalDirectory(paths)).filePath("op-worker.json"), record))
                    std::_Exit(71);
                return false;
            };
            service.executeBatch({{source, target, "test"}}, {}, interrupt, nullptr);
        } else {
            TagMergeController controller(connection.database(), paths);
            controller.setMergeConfirmationHandler([](const auto &) { return MergeDecision::Approved; });
            connect(&DatabaseChanges::instance(), &DatabaseChanges::committed, this, [] { std::_Exit(72); });
            auto endpoint = &controller;
            auto preview = callMerge(endpoint, MergeAction::Preview, previewArguments(mergeEntry(source, target)));
            callMerge(endpoint, MergeAction::Apply, {{"plan_id", preview->result["plan_id"]}, {"request_id", "worker"}});
        }
        QFAIL("worker did not interrupt the transaction");
    }
    for (bool early : {true, false}) {
        Fixture f;
        QVERIFY(f.init());
        delete f.references;
        f.references = nullptr;
        f.connection.close();
        QProcess worker;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("DARKEYE_TEST_WORKER_DATA", f.paths->dataDirectory());
        env.insert("DARKEYE_TEST_SOURCE", QString::number(f.sourceId));
        env.insert("DARKEYE_TEST_TARGET", QString::number(f.targetId));
        if (early)
            env.insert("DARKEYE_TEST_PRECOMMIT", "1");
        worker.setProcessEnvironment(env);
        worker.start(QCoreApplication::applicationFilePath(), {"workerExitRecovery"});
        QVERIFY(worker.waitForFinished(15000));
        QVERIFY2(worker.exitCode() == (early ? 71 : 72), worker.readAllStandardOutput().constData());
        QVERIFY(f.connection.open(f.paths->publicDatabase(), false, &f.error));
        TagMergeController recovered(f.connection.database(), *f.paths);
        QVERIFY(!recovered.tagMergeWriteBlocked());
        const auto history = recovered.localTagMergeHistory();
        QCOMPARE(history.size(), 1);
        QCOMPARE(history.first().toObject()["status"].toString(), early ? "rolled_back" : "committed");
        QCOMPARE(f.redirectedTarget(f.sourceId), early ? 0 : f.targetId);
    }
}

void TagMergeTest::largeFixture()
{
    Fixture f;
    QVERIFY(f.init());
    auto db = f.connection.database();
    const QString series = QStringLiteral("WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<10000) ");
    QVERIFY(execSql(db, series + "INSERT INTO tag(tag_id,tag_name) SELECT 100000+i,'test-'||i FROM n"));
    QVERIFY(execSql(db, series + "INSERT INTO work(work_id,serial_number) SELECT 100000+i,'test-'||i FROM n"));
    QVERIFY(execSql(db, series + ", k(j) AS (VALUES(0) UNION ALL SELECT j+1 FROM k WHERE j<9) "
        "INSERT INTO work_tag_relation(work_id,tag_id) SELECT 100000+i,100001+(i+j-1)%10000 FROM n,k"));
    QVERIFY(execSql(db, "UPDATE tag SET redirect_tag_id=100001 WHERE tag_id BETWEEN 109001 AND 110000"));
    TagMergeController controller(db, *f.paths);
    controller.setMergeConfirmationHandler([](const auto &) { return MergeDecision::Approved; });
    const auto endpoint = &controller;
    QElapsedTimer timer;
    timer.start();
    TagQueryIssue issue;
    const auto page = TagQueryRepository(db).listTags(
        {.limit = 100, .snapshotScope = "large"}, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(page.items.size(), 100);
    const auto listMs = timer.restart();
    auto preview = callMerge(endpoint, MergeAction::Preview, previewArguments(mergeEntry(100002, 100003)));
    QVERIFY2(preview->ok, qPrintable(preview->errorMessage));
    const auto previewMs = timer.restart();
    auto result = callMerge(endpoint, MergeAction::Apply, {{"plan_id", preview->result["plan_id"]}, {"request_id","large"}});
    QVERIFY2(result->ok, qPrintable(result->errorMessage));
    qInfo() << "large fixture ms: page" << listMs << "preview" << previewMs << "apply incl backup" << timer.elapsed();
}

void TagMergeTest::exactUndoAndConflict()
{
    Fixture f;
    QVERIFY2(f.init(), qPrintable(f.error));
    auto db = f.connection.database();
    const auto b = f.references->createTag({.name = QStringLiteral("B")}, &f.error);
    QVERIFY(b);
    QVERIFY(execSql(db, "INSERT INTO work(work_id, serial_number) VALUES(90003,'W3'),(90004,'W4')", &f.error));
    QVERIFY(execSql(db, QStringLiteral("INSERT INTO work_tag_relation(work_id,tag_id) VALUES"
        "(%1,%2),(%1,%3),(90003,%3),(%4,%5),(90003,%5)")
        .arg(f.secondWorkId).arg(f.sourceId).arg(*b).arg(f.firstWorkId).arg(f.targetId), &f.error));
    const QList<qint64> ids{f.sourceId, *b, f.targetId, f.aliasTagId};
    QJsonObject before, after;
    QVERIFY(TagMergeService::readSnapshotForTags(db, ids, &before));
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    TagMergeController controller(db, *f.paths);
    int confirms = 0;
    controller.setMergeConfirmationHandler([&](const QJsonObject &) {
        ++confirms;
        return MergeDecision::Approved;
    });
    auto endpoint = &controller;
    auto entry = mergeEntry(f.sourceId, f.targetId, "同义");
    entry["source_ids"] = QJsonArray{QString::number(f.sourceId), QString::number(*b)};
    auto preview = callMerge(endpoint, MergeAction::Preview, previewArguments(entry));
    QVERIFY2(preview->ok, qPrintable(preview->errorMessage));
    QJsonObject args{{"plan_id", preview->result["plan_id"]}, {"request_id", "merge"}};
    auto applied = callMerge(endpoint, MergeAction::Apply, args);
    QVERIFY2(applied->ok, qPrintable(applied->errorMessage));
    QCOMPARE(commits.size(), 1);
    QVERIFY(TagMergeService::readSnapshotForTags(db, ids, &after));
    QCOMPARE(after["relations"].toArray().size(), 3);
    QJsonObject operation{{"operation_id", applied->result["operation_id"]}};
    const auto history = callMerge(endpoint, MergeAction::History, {});
    QVERIFY(history->ok);
    const auto bytes = QJsonDocument(history->result).toJson();
    QVERIFY(!bytes.contains("snapshot") && !bytes.contains("backup_path") && !bytes.contains("file_stamp"));
    auto undo = callMerge(endpoint, MergeAction::UndoPreview, operation);
    QVERIFY2(undo->ok, qPrintable(undo->errorMessage));
    QJsonObject restore{{"undo_plan_id", undo->result["undo_plan_id"]}, {"request_id", "stale"}};
    QVERIFY(execSql(db, QStringLiteral("INSERT INTO work_tag_relation(work_id,tag_id) VALUES(90004,%1)").arg(f.targetId), &f.error));
    QCOMPARE(callMerge(endpoint, MergeAction::UndoPreview, operation)->errorCode, "UNDO_CONFLICT");
    QCOMPARE(callMerge(endpoint, MergeAction::UndoApply, restore)->errorCode, "UNDO_CONFLICT");
    QCOMPARE(commits.size(), 1);
    QVERIFY(execSql(db, "DELETE FROM work_tag_relation WHERE work_id=90004", &f.error));
    const auto unrelated = f.references->createTag({.name = QStringLiteral("independent")}, &f.error);
    QVERIFY(unrelated);
    const int beforeUndo = commits.size();
    // The original A-W1 row was dropped because C already had W1.
    QVERIFY(execSql(db, QStringLiteral("INSERT INTO work_tag_relation(work_tag_id,work_id,tag_id) "
        "VALUES(%1,90004,%2)").arg(f.sourceWorkTagId).arg(*unrelated)));
    QCOMPARE(callMerge(endpoint, MergeAction::UndoPreview, operation)->errorCode, "UNDO_CONFLICT");
    QVERIFY(execSql(db, "DELETE FROM work_tag_relation WHERE work_id=90004"));
    QVERIFY(execSql(db, QStringLiteral("INSERT INTO work_tag_relation(work_tag_id,work_id,tag_id) VALUES(90005,90004,%1)").arg(*unrelated)));
    undo = callMerge(endpoint, MergeAction::UndoPreview, operation);
    restore["undo_plan_id"] = undo->result["undo_plan_id"];
    restore["request_id"] = "restore";
    auto result = callMerge(endpoint, MergeAction::UndoApply, restore);
    QVERIFY2(result->ok, qPrintable(result->errorMessage));
    QCOMPARE(commits.size(), beforeUndo + 1);
    QCOMPARE(confirms, 3);
    QVERIFY(TagMergeService::readSnapshotForTags(db, ids, &after));
    QCOMPARE(after, before);
    QCOMPARE(f.relationRow(90005)["tag_id"].toString(), QString::number(*unrelated));
    TagMergeController restarted(db, *f.paths);
    endpoint = &restarted;
    QVERIFY(callMerge(endpoint, MergeAction::UndoApply, restore)->ok);
    QCOMPARE(callMerge(endpoint, MergeAction::UndoPreview, operation)->errorCode, "UNDO_CONFLICT");
    QCOMPARE(commits.size(), beforeUndo + 1);
    QDir logs(journalDirectory(*f.paths));
    const auto path = logs.filePath(logs.entryList({"*.json"}).first());
    auto damaged = readJsonObject(path);
    damaged["sequence"] = 500;
    QVERIFY(writeJsonObject(path, damaged));
    TagMergeController blocked(db, *f.paths);
    QVERIFY(blocked.tagMergeWriteBlocked());
}

void TagMergeTest::previewsAppliesReplaysAndPersistsJournalAndBackup()
{
    Fixture fixture;
    QVERIFY2(fixture.init(), qPrintable(fixture.error));
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    TagMergeController controller(fixture.connection.database(), *fixture.paths);
    int confirmCalls = 0;
    bool pendingSeen = false;
    controller.setMergeConfirmationHandler([&](const QJsonObject &summary) {
        ++confirmCalls;
        pendingSeen = !summary.value(QStringLiteral("plan_hash")).toString().isEmpty()
            && summary.value(QStringLiteral("database_path")).toString()
                   == QFileInfo(fixture.paths->publicDatabase()).canonicalFilePath();
        return MergeDecision::Approved;
    });
    auto endpoint = &controller;

    const auto preview = callMerge(endpoint, MergeAction::Preview,
                                  previewArguments(mergeEntry(fixture.sourceId, fixture.targetId,
                                                              QStringLiteral("同义"))));
    QVERIFY2(preview->ok, qPrintable(preview->errorMessage));
    const QJsonObject previewObject = preview->result;
    const QString planId = previewObject.value(QStringLiteral("plan_id")).toString();
    QVERIFY(!planId.isEmpty());
    QVERIFY(!previewObject.value(QStringLiteral("plan_hash")).toString().isEmpty());
    QCOMPARE(previewObject.value(QStringLiteral("source_relation_rows")).toInteger(), qint64(1));
    QCOMPARE(previewObject.value(QStringLiteral("migrated_relation_rows")).toInteger(), qint64(1));
    const QJsonArray previewGroups = previewObject.value(QStringLiteral("groups")).toArray();
    QCOMPARE(previewGroups.size(), 1);
    QCOMPARE(previewGroups.first().toObject().value(QStringLiteral("source_ids")).toArray().size(), 1);
    QCOMPARE(commits.size(), 0);
    QCOMPARE(fixture.redirectedTarget(fixture.sourceId), 0);
    QCOMPARE(controller.localTagMergeHistory().size(), 0);
    QVERIFY(QDir(fixture.paths->publicBackupDirectory()).entryList(
                {QStringLiteral("*.db")}, QDir::Files).isEmpty());

    const auto applied = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-success")}});
    QVERIFY2(applied->ok, qPrintable(applied->errorMessage));
    QCOMPARE(confirmCalls, 1);
    QVERIFY(pendingSeen);
    QCOMPARE(applied->result.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
    const QString operationId = applied->result.value(QStringLiteral("operation_id")).toString();
    QVERIFY(!operationId.isEmpty());
    QCOMPARE(applied->result.value(QStringLiteral("source_relation_rows")).toInteger(),
             previewObject.value(QStringLiteral("source_relation_rows")).toInteger());
    QCOMPARE(applied->result.value(QStringLiteral("migrated_relation_rows")).toInteger(),
             previewObject.value(QStringLiteral("migrated_relation_rows")).toInteger());
    QCOMPARE(applied->result.value(QStringLiteral("aliases_migrated")).toInteger(),
             previewObject.value(QStringLiteral("aliases_migrated")).toInteger());
    QVERIFY(!applied->result.contains(QStringLiteral("before_snapshot")));
    QVERIFY(!applied->result.contains(QStringLiteral("after_snapshot")));
    QVERIFY(!QJsonDocument(applied->result).toJson(QJsonDocument::Compact)
                 .contains("before_snapshot"));
    QCOMPARE(commits.size(), 1);
    QCOMPARE(fixture.redirectedTarget(fixture.sourceId), fixture.targetId);
    QCOMPARE(fixture.redirectedTarget(fixture.aliasTagId), fixture.targetId);
    const QJsonObject relation = fixture.relationRow(fixture.sourceWorkTagId);
    QCOMPARE(relation.value(QStringLiteral("work_id")).toString(), QString::number(fixture.firstWorkId));
    QCOMPARE(relation.value(QStringLiteral("tag_id")).toString(), QString::number(fixture.targetId));

    const QStringList backups = QDir(fixture.paths->publicBackupDirectory())
                                    .entryList({QStringLiteral("*.db")}, QDir::Files);
    QCOMPARE(backups.size(), 1);
    const QString journalDir = journalDirectory(*fixture.paths);
    const QFileInfoList journalFiles =
        QDir(journalDir).entryInfoList({QStringLiteral("*.json")}, QDir::Files);
    QCOMPARE(journalFiles.size(), 1);
#ifndef Q_OS_WIN
    struct stat dirStatus{};
    QCOMPARE(::stat(QFile::encodeName(journalDir).constData(), &dirStatus), 0);
    QCOMPARE(dirStatus.st_mode & 0777, mode_t(0700));
    struct stat fileStatus{};
    QCOMPARE(::stat(QFile::encodeName(journalFiles.first().absoluteFilePath()).constData(),
                    &fileStatus), 0);
    QCOMPARE(fileStatus.st_mode & 0777, mode_t(0600));
#endif
    const QJsonObject journal = readJsonObject(journalFiles.first().absoluteFilePath());
    QCOMPARE(journal.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
    QVERIFY(journal.contains(QStringLiteral("before_snapshot")));
    QVERIFY(journal.contains(QStringLiteral("after_snapshot")));
    QVERIFY(!journal.value(QStringLiteral("backup_id")).toString().isEmpty());

    const auto statusByOperation = callMerge(
        endpoint, MergeAction::Status,
        QJsonObject{{QStringLiteral("operation_id"), operationId}});
    QVERIFY2(statusByOperation->ok, qPrintable(statusByOperation->errorMessage));
    QCOMPARE(statusByOperation->result.value(QStringLiteral("status")).toString(),
             QStringLiteral("committed"));
    const auto statusByRequest = callMerge(
        endpoint, MergeAction::Status,
        QJsonObject{{QStringLiteral("request_id"), QStringLiteral("req-success")}});
    QVERIFY2(statusByRequest->ok, qPrintable(statusByRequest->errorMessage));
    QCOMPARE(statusByRequest->result.value(QStringLiteral("operation_id")).toString(), operationId);

    // Even after a new connection/session and a handler that would cancel,
    // replaying the same request returns the original committed state without
    // writing, backing up, or asking for confirmation again.
    controller.setMergeConfirmationHandler([&](const QJsonObject &) {
        ++confirmCalls;
        return MergeDecision::Cancelled;
    });
    const auto replayed = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-success")}});
    QVERIFY2(replayed->ok, qPrintable(replayed->errorMessage));
    QCOMPARE(replayed->result.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
    QCOMPARE(replayed->result.value(QStringLiteral("operation_id")).toString(), operationId);
    QCOMPARE(confirmCalls, 1);
    QCOMPARE(commits.size(), 1);
    QCOMPARE(QDir(fixture.paths->publicBackupDirectory()).entryList(
                 {QStringLiteral("*.db")}, QDir::Files).size(), 1);
    QCOMPARE(QDir(journalDir).entryList({QStringLiteral("*.json")}, QDir::Files).size(), 1);
    QCOMPARE(fixture.relationRow(fixture.sourceWorkTagId).value(QStringLiteral("tag_id")).toString(),
             QString::number(fixture.targetId));

    const auto conflictRequest = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), QStringLiteral("other-plan")},
                    {QStringLiteral("request_id"), QStringLiteral("req-success")}});
    QVERIFY(!conflictRequest->ok);
    QCOMPARE(conflictRequest->errorCode, QStringLiteral("REQUEST_ID_CONFLICT"));
    const auto usedPlan = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-other")}});
    QVERIFY(!usedPlan->ok);
    QCOMPARE(usedPlan->errorCode, QStringLiteral("PLAN_ALREADY_USED"));
    const auto callerConfirmed = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-confirmed")},
                    {QStringLiteral("confirmed"), true}});
    QVERIFY(!callerConfirmed->ok);
    QCOMPARE(callerConfirmed->errorCode, QStringLiteral("INVALID_PARAMS"));
    QCOMPARE(commits.size(), 1);

    // Controller restart (empty in-memory plan cache) still replays the
    // persisted operation status for the same request_id + plan_id.
    TagMergeController restarted(fixture.connection.database(), *fixture.paths);
    int restartedConfirmCalls = 0;
    restarted.setMergeConfirmationHandler([&](const QJsonObject &) {
        ++restartedConfirmCalls;
        return MergeDecision::Approved;
    });
    const auto restartedReplay = callMerge(
        &restarted, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-success")}});
    QVERIFY2(restartedReplay->ok, qPrintable(restartedReplay->errorMessage));
    QCOMPARE(restartedReplay->result.value(QStringLiteral("status")).toString(),
             QStringLiteral("committed"));
    QCOMPARE(restartedReplay->result.value(QStringLiteral("operation_id")).toString(), operationId);
    QCOMPARE(restartedConfirmCalls, 0);
    QCOMPARE(commits.size(), 1);
    QCOMPARE(QDir(fixture.paths->publicBackupDirectory()).entryList(
                 {QStringLiteral("*.db")}, QDir::Files).size(), 1);
}

void TagMergeTest::rejectsInvalidStaleDeniedCancelledExpired()
{
    Fixture fixture;
    QVERIFY2(fixture.init(), qPrintable(fixture.error));
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    TagMergeController controller(fixture.connection.database(), *fixture.paths);
    auto endpoint = &controller;

    const auto denied = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), QStringLiteral("missing")},
                    {QStringLiteral("request_id"), QStringLiteral("req-missing")}});
    QVERIFY(!denied->ok);
    QCOMPARE(denied->errorCode, QStringLiteral("PLAN_NOT_FOUND"));

    int decisionMode = 0; // 0 Approved, 1 Denied, 2 Cancelled
    int confirmCalls = 0;
    controller.setMergeConfirmationHandler([&](const QJsonObject &) {
        ++confirmCalls;
        if (decisionMode == 1)
            return MergeDecision::Denied;
        if (decisionMode == 2)
            return MergeDecision::Cancelled;
        return MergeDecision::Approved;
    });
    const auto previewOnce = [&]() {
        const auto response = callMerge(endpoint, MergeAction::Preview,
                                       previewArguments(mergeEntry(fixture.sourceId, fixture.targetId,
                                                                   QStringLiteral("同义"))));
        if (!response->ok) {
            qWarning() << "preview failed" << response->errorCode << response->errorMessage;
            return QString();
        }
        return response->result.value(QStringLiteral("plan_id")).toString();
    };

    decisionMode = 1;
    QString planId = previewOnce();
    QVERIFY(!planId.isEmpty());
    const auto deniedPlan = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-denied")}});
    QVERIFY(!deniedPlan->ok);
    QCOMPARE(deniedPlan->errorCode, QStringLiteral("DENIED"));
    QCOMPARE(commits.size(), 0);
    QCOMPARE(fixture.redirectedTarget(fixture.sourceId), 0);
    const auto deniedStatus = callMerge(
        endpoint, MergeAction::Status,
        QJsonObject{{QStringLiteral("request_id"), QStringLiteral("req-denied")}});
    QVERIFY2(deniedStatus->ok, qPrintable(deniedStatus->errorMessage));
    QCOMPARE(deniedStatus->result.value(QStringLiteral("status")).toString(),
             QStringLiteral("rejected"));
    QCOMPARE(deniedStatus->result.value(QStringLiteral("failure_code")).toString(),
             QStringLiteral("DENIED"));

    decisionMode = 2;
    planId = previewOnce();
    QVERIFY(!planId.isEmpty());
    const auto cancelledPlan = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-cancelled")}});
    QVERIFY(!cancelledPlan->ok);
    QCOMPARE(cancelledPlan->errorCode, QStringLiteral("CANCELLED"));
    QCOMPARE(commits.size(), 0);
    QCOMPARE(fixture.redirectedTarget(fixture.sourceId), 0);

    decisionMode = 0;
    controller.setTagMergePlanTtlMs(1);
    planId = previewOnce();
    QVERIFY(!planId.isEmpty());
    QTest::qWait(15);
    const auto expired = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-expired")}});
    QVERIFY(!expired->ok);
    QCOMPARE(expired->errorCode, QStringLiteral("PLAN_EXPIRED"));
    QCOMPARE(commits.size(), 0);
    controller.setTagMergePlanTtlMs(10 * 60 * 1000);

    // Every relevant mutation category must make the immutable plan stale.
    const auto expectStale = [&](const std::function<bool()> &mutate,
                                 const QString &requestId) {
        const QString freshPlan = previewOnce();
        if (freshPlan.isEmpty())
            return false;
        if (!mutate())
            return false;
        const auto response = callMerge(
            endpoint, MergeAction::Apply,
            QJsonObject{{QStringLiteral("plan_id"), freshPlan},
                        {QStringLiteral("request_id"), requestId}});
        if (response->ok || response->errorCode != QStringLiteral("STALE_PLAN"))
            qWarning() << "expected STALE_PLAN" << response->errorCode << response->errorMessage;
        return !response->ok && response->errorCode == QStringLiteral("STALE_PLAN")
            && commits.size() == 0 && fixture.redirectedTarget(fixture.sourceId) == 0;
    };
    QVERIFY(expectStale(
        [&] {
            return execSql(fixture.connection.database(),
                           QStringLiteral("UPDATE tag SET detail='源说明改' WHERE tag_id=%1")
                               .arg(fixture.sourceId));
        },
        QStringLiteral("req-stale-source")));
    QVERIFY(expectStale(
        [&] {
            return execSql(fixture.connection.database(),
                           QStringLiteral("UPDATE tag SET color='#abcdef' WHERE tag_id=%1")
                               .arg(fixture.targetId));
        },
        QStringLiteral("req-stale-target")));
    QVERIFY(expectStale(
        [&] {
            return execSql(fixture.connection.database(),
                           QStringLiteral("UPDATE tag SET name_language='ko' WHERE tag_id=%1")
                               .arg(fixture.aliasTagId));
        },
        QStringLiteral("req-stale-alias")));
    QVERIFY(expectStale(
        [&] {
            return execSql(fixture.connection.database(),
                           QStringLiteral("DELETE FROM work_tag_relation WHERE work_tag_id=%1")
                               .arg(fixture.sourceWorkTagId))
                && execSql(fixture.connection.database(),
                           QStringLiteral("INSERT INTO work_tag_relation(work_id,tag_id) VALUES(%1,%2)")
                               .arg(fixture.secondWorkId).arg(fixture.sourceId));
        },
        QStringLiteral("req-stale-relation")));

    QJsonArray tooManySources;
    for (int index = 0; index < 101; ++index)
        tooManySources.append(QString::number(10000 + index));
    const auto overLimit = callMerge(
        endpoint, MergeAction::Preview,
        QJsonObject{{QStringLiteral("merges"), QJsonArray{QJsonObject{
            {QStringLiteral("source_ids"), tooManySources},
            {QStringLiteral("target_id"), QString::number(fixture.targetId)}}}}});
    QVERIFY(!overLimit->ok);
    QCOMPARE(overLimit->errorCode, QStringLiteral("LIMIT_EXCEEDED"));

    const auto protectedPreview = callMerge(
        endpoint, MergeAction::Preview,
        previewArguments(mergeEntry(1, fixture.targetId, QStringLiteral("受保护"))));
    QVERIFY(!protectedPreview->ok);
    QCOMPARE(protectedPreview->errorCode, QStringLiteral("PROTECTED_TAG"));
    const auto unknownPreview = callMerge(
        endpoint, MergeAction::Preview,
        previewArguments(mergeEntry(fixture.sourceId, 99999999LL, QStringLiteral("不存在"))));
    QVERIFY(!unknownPreview->ok);
    QCOMPARE(unknownPreview->errorCode, QStringLiteral("UNKNOWN_TAG_ID"));
    const auto unknownStatus = callMerge(
        endpoint, MergeAction::Status,
        QJsonObject{{QStringLiteral("request_id"), QStringLiteral("does-not-exist")}});
    QVERIFY(!unknownStatus->ok);
    QCOMPARE(unknownStatus->errorCode, QStringLiteral("OPERATION_NOT_FOUND"));
    QVERIFY(confirmCalls >= 5);
}

void TagMergeTest::failsClosedOnBackupAndJournalWriteFailures()
{
    Fixture fixture;
    QVERIFY2(fixture.init(), qPrintable(fixture.error));
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    TagMergeController controller(fixture.connection.database(), *fixture.paths);
    controller.setMergeConfirmationHandler(
        [](const QJsonObject &) { return MergeDecision::Approved; });
    auto endpoint = &controller;

    const auto previewOnce = [&]() {
        const auto response = callMerge(endpoint, MergeAction::Preview,
                                       previewArguments(mergeEntry(fixture.sourceId, fixture.targetId,
                                                                   QStringLiteral("同义"))));
        return response->ok ? response->result.value(QStringLiteral("plan_id")).toString()
                            : QString();
    };

    const QString badBackupDirectory = fixture.directory.filePath(QStringLiteral("backup-file"));
    {
        QFile file(badBackupDirectory);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a directory");
    }
    controller.setBackupDirectoryOverride(badBackupDirectory);
    QString planId = previewOnce();
    QVERIFY(!planId.isEmpty());
    const auto backupFailed = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-backup-fail")}});
    QVERIFY(!backupFailed->ok);
    QCOMPARE(backupFailed->errorCode, QStringLiteral("BACKUP_FAILED"));
    QCOMPARE(commits.size(), 0);
    QCOMPARE(fixture.redirectedTarget(fixture.sourceId), 0);
    QCOMPARE(fixture.relationRow(fixture.sourceWorkTagId).value(QStringLiteral("tag_id")).toString(),
             QString::number(fixture.sourceId));
    controller.setBackupDirectoryOverride({});

    const QString journalParentFile = fixture.directory.filePath(QStringLiteral("journal-parent"));
    {
        QFile file(journalParentFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a directory");
    }
    controller.setJournalDirectoryOverride(journalParentFile + QStringLiteral("/nested"));
    planId = previewOnce();
    QVERIFY(!planId.isEmpty());
    const auto journalFailed = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-journal-fail")}});
    QVERIFY(!journalFailed->ok);
    QCOMPARE(journalFailed->errorCode, QStringLiteral("JOURNAL_WRITE_FAILED"));
    QCOMPARE(commits.size(), 0);
    QCOMPARE(fixture.redirectedTarget(fixture.sourceId), 0);
    QCOMPARE(fixture.redirectedTarget(fixture.aliasTagId), fixture.sourceId);
    QCOMPARE(fixture.relationRow(fixture.sourceWorkTagId).value(QStringLiteral("tag_id")).toString(),
             QString::number(fixture.sourceId));
    QCOMPARE(QDir(fixture.paths->publicBackupDirectory()).entryList(
                 {QStringLiteral("*.db")}, QDir::Files).size(), 1);
}

void TagMergeTest::recoversPreparedJournalAndBlocksUnknownOrCorrupt()
{
    Fixture fixture;
    QVERIFY2(fixture.init(), qPrintable(fixture.error));
    const QString databasePath = fixture.paths->publicDatabase();
    const QString backupDirectory = fixture.directory.filePath(QStringLiteral("journal-templates"));
    QVERIFY(QDir().mkpath(backupDirectory));
    const QString beforeTemplate = QDir(backupDirectory).filePath(QStringLiteral("before.db"));
    const QString afterTemplate = QDir(backupDirectory).filePath(QStringLiteral("after.db"));
    const QList<qint64> scopeIds{fixture.sourceId, fixture.targetId, fixture.aliasTagId};

    QJsonObject beforeSnapshot;
    QJsonObject afterSnapshot;
    {
        QString error;
        QVERIFY2(TagMergeService::readSnapshotForTags(fixture.connection.database(), scopeIds,
                                                      &beforeSnapshot, &error),
                 qPrintable(error));
        TagMergeService service(fixture.connection.database());
        TagMergePlan plan;
        QString code;
        QString message;
        QVERIFY2(service.buildPlan({{fixture.sourceId, fixture.targetId, QStringLiteral("恢复"),
                                     QStringLiteral("equivalent")}},
                                   &plan, &code, &message),
                 qPrintable(message));
        TagMergeExecution execution;
        QVERIFY2(service.executeBatch(plan.merges, plan.snapshotHash, {}, &execution, &code,
                                      &message),
                 qPrintable(message));
        QVERIFY2(TagMergeService::readSnapshotForTags(fixture.connection.database(), scopeIds,
                                                      &afterSnapshot, &error),
                 qPrintable(error));
        delete fixture.references;
        fixture.references = nullptr;
        fixture.connection.close();
        QVERIFY(QFile::copy(databasePath, afterTemplate));
        QVERIFY(QFile::copy(databasePath, beforeTemplate));
        // Restore the before-state template by undoing the simple merge on a
        // fresh copy; the main database file itself must return to before-state.
        QVERIFY(QFile::remove(databasePath));
        QVERIFY(QFile::copy(beforeTemplate, databasePath));
        QVERIFY(fixture.connection.open(databasePath, false, &error));
        QVERIFY2(execSql(fixture.connection.database(),
                         QStringLiteral("UPDATE tag SET redirect_tag_id=NULL WHERE tag_id=%1")
                             .arg(fixture.sourceId), &error), qPrintable(error));
        QVERIFY2(execSql(fixture.connection.database(),
                         QStringLiteral("UPDATE tag SET redirect_tag_id=%1 WHERE tag_id=%2")
                             .arg(fixture.sourceId).arg(fixture.aliasTagId), &error),
                 qPrintable(error));
        QVERIFY2(execSql(fixture.connection.database(),
                         QStringLiteral("UPDATE work_tag_relation SET tag_id=%1 WHERE tag_id=%2")
                             .arg(fixture.sourceId).arg(fixture.targetId), &error),
                 qPrintable(error));
        QJsonObject restored;
        QVERIFY2(TagMergeService::readSnapshotForTags(fixture.connection.database(), scopeIds,
                                                      &restored, &error),
                 qPrintable(error));
        QCOMPARE(restored, beforeSnapshot);
        fixture.connection.close();
        QVERIFY(QFile::remove(beforeTemplate));
        QVERIFY(QFile::copy(databasePath, beforeTemplate));
    }

    const QString journalDir = journalDirectory(*fixture.paths);
    QVERIFY(QDir().mkpath(journalDir));
    QVERIFY(writeJsonObject(
        QDir(journalDir).filePath(QStringLiteral("op-prepared-rollback.json")),
        preparedJournalDocument(QStringLiteral("op-prepared-rollback"),
                                QStringLiteral("req-prepared-rollback"), scopeIds, beforeSnapshot,
                                afterSnapshot)));
    {
        SqliteConnection connection;
        QString error;
        QVERIFY2(connection.open(databasePath, false, &error), qPrintable(error));
        TagMergeController controller(connection.database(), *fixture.paths);
        QVERIFY(!controller.tagMergeWriteBlocked());
        const QJsonObject record = findHistoryRecord(controller.localTagMergeHistory(),
                                                     QStringLiteral("op-prepared-rollback"));
        QCOMPARE(record.value(QStringLiteral("status")).toString(), QStringLiteral("rolled_back"));
        QCOMPARE(record.value(QStringLiteral("failure_code")).toString(),
                 QStringLiteral("RECOVERED_ROLLBACK"));
        QCOMPARE(readJsonObject(QDir(journalDir).filePath(
                                    QStringLiteral("op-prepared-rollback.json")))
                     .value(QStringLiteral("status")).toString(),
                 QStringLiteral("rolled_back"));
    }

    QVERIFY(QFile::remove(databasePath));
    QVERIFY(QFile::copy(afterTemplate, databasePath));
    QVERIFY(writeJsonObject(
        QDir(journalDir).filePath(QStringLiteral("op-prepared-commit.json")),
        preparedJournalDocument(QStringLiteral("op-prepared-commit"),
                                QStringLiteral("req-prepared-commit"), scopeIds, beforeSnapshot,
                                afterSnapshot)));
    {
        SqliteConnection connection;
        QString error;
        QVERIFY2(connection.open(databasePath, false, &error), qPrintable(error));
        TagMergeController controller(connection.database(), *fixture.paths);
        QVERIFY(!controller.tagMergeWriteBlocked());
        const QJsonObject record = findHistoryRecord(controller.localTagMergeHistory(),
                                                     QStringLiteral("op-prepared-commit"));
        QCOMPARE(record.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
        QCOMPARE(readJsonObject(QDir(journalDir).filePath(
                                    QStringLiteral("op-prepared-commit.json")))
                     .value(QStringLiteral("status")).toString(),
                 QStringLiteral("committed"));
    }

    QVERIFY(QFile::remove(databasePath));
    QVERIFY(QFile::copy(beforeTemplate, databasePath));
    {
        SqliteConnection mutateConnection;
        QString error;
        QVERIFY2(mutateConnection.open(databasePath, false, &error), qPrintable(error));
        QVERIFY2(execSql(mutateConnection.database(),
                         QStringLiteral("UPDATE tag SET detail='unexpected outside change' "
                                        "WHERE tag_id=%1").arg(fixture.sourceId), &error),
                 qPrintable(error));
        mutateConnection.close();
    }
    QVERIFY(writeJsonObject(
        QDir(journalDir).filePath(QStringLiteral("op-prepared-unknown.json")),
        preparedJournalDocument(QStringLiteral("op-prepared-unknown"),
                                QStringLiteral("req-prepared-unknown"), scopeIds, beforeSnapshot,
                                afterSnapshot)));
    {
        SqliteConnection connection;
        QString error;
        QVERIFY2(connection.open(databasePath, false, &error), qPrintable(error));
        TagMergeController controller(connection.database(), *fixture.paths);
        QVERIFY(controller.tagMergeWriteBlocked());
        const QJsonObject record = findHistoryRecord(controller.localTagMergeHistory(),
                                                     QStringLiteral("op-prepared-unknown"));
        QCOMPARE(record.value(QStringLiteral("status")).toString(), QStringLiteral("unknown"));
        QCOMPARE(record.value(QStringLiteral("failure_code")).toString(),
                 QStringLiteral("RECOVERY_MISMATCH"));
        auto endpoint = &controller;
        const auto blockedApply = callMerge(
            endpoint, MergeAction::Apply,
            QJsonObject{{QStringLiteral("plan_id"), QStringLiteral("any")},
                        {QStringLiteral("request_id"), QStringLiteral("blocked-apply")}});
        QVERIFY(!blockedApply->ok);
        QCOMPARE(blockedApply->errorCode, QStringLiteral("WRITE_BLOCKED"));
        const auto status = callMerge(
            endpoint, MergeAction::Status,
            QJsonObject{{QStringLiteral("operation_id"), QStringLiteral("op-prepared-unknown")}});
        QVERIFY2(status->ok, qPrintable(status->errorMessage));
        QCOMPARE(status->result.value(QStringLiteral("status")).toString(), QStringLiteral("unknown"));
        QCOMPARE(status->result.value(QStringLiteral("requires_review")).toBool(), true);
    }

    // Corrupt journal file must fail closed and block writes.
    QTemporaryDir corruptDirectory;
    QVERIFY(corruptDirectory.isValid());
    const settings::Paths corruptPaths(corruptDirectory.path(),
                                       corruptDirectory.filePath(QStringLiteral("data")));
    QVERIFY(corruptPaths.ensureRuntimeDirectories());
    QVERIFY(QDir().mkpath(QFileInfo(corruptPaths.publicDatabase()).absolutePath()));
    SqliteConnection corruptDatabase;
    QString error;
    QVERIFY2(corruptDatabase.open(corruptPaths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(corruptDatabase, DatabaseKind::Public, &error),
             qPrintable(error));
    const QString corruptJournalDir = journalDirectory(corruptPaths);
    QVERIFY(QDir().mkpath(corruptJournalDir));
    {
        QFile file(QDir(corruptJournalDir).filePath(QStringLiteral("corrupt.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{not json");
    }
    TagMergeController corruptController(corruptDatabase.database(), corruptPaths);
    QVERIFY(corruptController.tagMergeWriteBlocked());
    QVERIFY(corruptController.tagMergeBlockReason().contains(QStringLiteral("破损")));
}

void TagMergeTest::concurrentApplyWhileConfirmingFailsSafelyWithoutDoubleWrite()
{
    Fixture fixture;
    QVERIFY2(fixture.init(), qPrintable(fixture.error));
    const auto extraSource =
        fixture.references->createTag({.name = QStringLiteral("MCP并发源")}, &fixture.error);
    QVERIFY2(extraSource, qPrintable(fixture.error));
    QSqlQuery extraRelation(fixture.connection.database());
    extraRelation.prepare(QStringLiteral("INSERT INTO work_tag_relation(work_id,tag_id) VALUES(?,?)"));
    extraRelation.addBindValue(fixture.secondWorkId);
    extraRelation.addBindValue(*extraSource);
    QVERIFY(extraRelation.exec());

    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    TagMergeController controller(fixture.connection.database(), *fixture.paths);
    auto endpoint = &controller;
    const auto previewPlan = [&](qint64 sourceId) {
        const auto response = callMerge(
            endpoint, MergeAction::Preview,
            previewArguments(mergeEntry(sourceId, fixture.targetId, QStringLiteral("并发预览"))));
        return response->ok ? response->result.value(QStringLiteral("plan_id")).toString()
                            : QString();
    };
    const QString planOne = previewPlan(fixture.sourceId);
    const QString planTwo = previewPlan(*extraSource);
    QVERIFY(!planOne.isEmpty() && !planTwo.isEmpty());

    auto secondResult = std::make_shared<MergeResult>();
    bool secondDone = false;
    int confirmCalls = 0;
    controller.setMergeConfirmationHandler([&](const QJsonObject &) {
        ++confirmCalls;
        if (confirmCalls == 1) {
            *secondResult = endpoint->execute(MergeAction::Apply,
                {{"plan_id", planTwo}, {"request_id", "req-concurrent"}});
            secondDone = true;
        }
        return MergeDecision::Approved;
    });

    const auto first = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planOne},
                    {QStringLiteral("request_id"), QStringLiteral("req-first")}});
    QVERIFY2(first->ok, qPrintable(first->errorMessage));
    QCOMPARE(first->result.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
    QVERIFY(secondDone);
    QVERIFY(!secondResult->ok);
    QCOMPARE(secondResult->errorCode, QStringLiteral("BUSY"));
    QCOMPARE(confirmCalls, 1);
    QCOMPARE(commits.size(), 1);
    QCOMPARE(fixture.redirectedTarget(fixture.sourceId), fixture.targetId);
    QCOMPARE(fixture.redirectedTarget(*extraSource), 0);
    QCOMPARE(QDir(fixture.paths->publicBackupDirectory()).entryList(
                 {QStringLiteral("*.db")}, QDir::Files).size(), 1);
    QCOMPARE(QDir(journalDirectory(*fixture.paths)).entryList(
                 {QStringLiteral("*.json")}, QDir::Files).size(), 1);

    // Retrying the rejected concurrent plan after the first commit re-validates
    // and fails stale instead of writing a second inconsistent batch.
    const auto retry = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planTwo},
                    {QStringLiteral("request_id"), QStringLiteral("req-concurrent")}});
    QVERIFY(!retry->ok);
    QCOMPARE(retry->errorCode, QStringLiteral("STALE_PLAN"));
    QCOMPARE(commits.size(), 1);
    QCOMPARE(fixture.redirectedTarget(*extraSource), 0);
}

void TagMergeTest::simulatesPostCommitJournalFailureAndRecovers()
{
    Fixture fixture;
    QVERIFY2(fixture.init(), qPrintable(fixture.error));
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    TagMergeController controller(fixture.connection.database(), *fixture.paths);
    controller.setMergeConfirmationHandler(
        [](const QJsonObject &) { return MergeDecision::Approved; });
    controller.setJournalPostCommitFailureForTesting(true);
    auto endpoint = &controller;
    const auto preview = callMerge(
        endpoint, MergeAction::Preview,
        previewArguments(mergeEntry(fixture.sourceId, fixture.targetId, QStringLiteral("后置失败"))));
    QVERIFY2(preview->ok, qPrintable(preview->errorMessage));
    const QString planId = preview->result.value(QStringLiteral("plan_id")).toString();
    const auto applied = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-post-commit-fail")}});
    QVERIFY2(applied->ok, qPrintable(applied->errorMessage));
    QCOMPARE(applied->result.value(QStringLiteral("status")).toString(), QStringLiteral("unknown"));
    QCOMPARE(applied->result.value(QStringLiteral("database_committed")).toBool(), true);
    QCOMPARE(applied->result.value(QStringLiteral("requires_review")).toBool(), true);
    QCOMPARE(commits.size(), 1);
    QCOMPARE(fixture.redirectedTarget(fixture.sourceId), fixture.targetId);
    QCOMPARE(fixture.redirectedTarget(fixture.aliasTagId), fixture.targetId);
    QVERIFY(controller.tagMergeWriteBlocked());
    const QStringList journalFiles =
        QDir(journalDirectory(*fixture.paths)).entryList({QStringLiteral("*.json")}, QDir::Files);
    QCOMPARE(journalFiles.size(), 1);
    const QString journalPath = QDir(journalDirectory(*fixture.paths)).filePath(journalFiles.first());
    QCOMPARE(readJsonObject(journalPath).value(QStringLiteral("status")).toString(),
             QStringLiteral("prepared"));
    const auto statusUnknown = callMerge(
        endpoint, MergeAction::Status,
        QJsonObject{{QStringLiteral("request_id"), QStringLiteral("req-post-commit-fail")}});
    QVERIFY2(statusUnknown->ok, qPrintable(statusUnknown->errorMessage));
    QCOMPARE(statusUnknown->result.value(QStringLiteral("status")).toString(),
             QStringLiteral("unknown"));
    QCOMPARE(statusUnknown->result.value(QStringLiteral("requires_review")).toBool(), true);
    const auto blockedApply = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("req-after-post-fail")}});
    QVERIFY(!blockedApply->ok);
    QCOMPARE(blockedApply->errorCode, QStringLiteral("WRITE_BLOCKED"));

    // Restart reconciles the still-prepared journal against the committed data
    // snapshot and reports committed without replaying any write.
    TagMergeController restarted(fixture.connection.database(), *fixture.paths);
    QVERIFY(!restarted.tagMergeWriteBlocked());
    const QJsonArray history = restarted.localTagMergeHistory();
    const QJsonObject record = findHistoryRecord(history,
                                                 applied->result.value(QStringLiteral("operation_id")).toString());
    QCOMPARE(record.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
    QCOMPARE(readJsonObject(journalPath).value(QStringLiteral("status")).toString(),
             QStringLiteral("committed"));
    const auto statusCommitted = callMerge(
        &restarted, MergeAction::Status,
        QJsonObject{{QStringLiteral("request_id"), QStringLiteral("req-post-commit-fail")}});
    QVERIFY2(statusCommitted->ok, qPrintable(statusCommitted->errorMessage));
    QCOMPARE(statusCommitted->result.value(QStringLiteral("status")).toString(),
             QStringLiteral("committed"));
    QCOMPARE(commits.size(), 1);
}

void TagMergeTest::rejectsAliasRelationAnomalyInPreviewAndUnderLock()
{
    Fixture f;
    QVERIFY2(f.init(), qPrintable(f.error));
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    QVERIFY2(execSql(f.connection.database(),
                     QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES(%1, %2)")
                         .arg(f.secondWorkId).arg(f.aliasTagId), &f.error), qPrintable(f.error));
    TagMergeController controller(f.connection.database(), *f.paths);
    controller.setMergeConfirmationHandler([](const QJsonObject &) {
        return MergeDecision::Approved;
    });
    auto endpoint = &controller;
    const QJsonObject entry = mergeEntry(f.sourceId, f.targetId, QStringLiteral("旧别名关联"));
    auto preview = callMerge(endpoint, MergeAction::Preview, previewArguments(entry));
    QVERIFY(!preview->ok);
    QCOMPARE(preview->errorCode, QStringLiteral("ALIAS_RELATION_ANOMALY"));
    QCOMPARE(commits.size(), 0);

    QVERIFY2(execSql(f.connection.database(),
                     QStringLiteral("DELETE FROM work_tag_relation WHERE work_id=%1 AND tag_id=%2")
                         .arg(f.secondWorkId).arg(f.aliasTagId), &f.error), qPrintable(f.error));
    preview = callMerge(endpoint, MergeAction::Preview, previewArguments(entry));
    QVERIFY2(preview->ok, qPrintable(preview->errorMessage));
    const QString planId = preview->result.value(QStringLiteral("plan_id")).toString();
    QVERIFY(!planId.isEmpty());

    // The same anomaly appearing after preview must be rejected inside the
    // IMMEDIATE transaction before any write or second confirmation effect.
    QVERIFY2(execSql(f.connection.database(),
                     QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES(%1, %2)")
                         .arg(f.secondWorkId).arg(f.aliasTagId), &f.error), qPrintable(f.error));
    const auto locked = callMerge(endpoint, MergeAction::Apply,
                                 QJsonObject{{QStringLiteral("plan_id"), planId},
                                             {QStringLiteral("request_id"), QStringLiteral("alias-lock")}});
    QVERIFY(!locked->ok);
    QCOMPARE(locked->errorCode, QStringLiteral("ALIAS_RELATION_ANOMALY"));
    QCOMPARE(commits.size(), 0);
    QCOMPARE(f.redirectedTarget(f.sourceId), 0);
    QCOMPARE(f.redirectedTarget(f.aliasTagId), f.sourceId);
    const auto status = callMerge(endpoint, MergeAction::Status,
                                 QJsonObject{{QStringLiteral("request_id"), QStringLiteral("alias-lock")}});
    QVERIFY2(status->ok, qPrintable(status->errorMessage));
    QCOMPARE(status->result.value(QStringLiteral("status")).toString(), QStringLiteral("rolled_back"));
    QCOMPARE(status->result.value(QStringLiteral("failure_code")).toString(),
             QStringLiteral("ALIAS_RELATION_ANOMALY"));

    QVERIFY2(execSql(f.connection.database(),
                     QStringLiteral("DELETE FROM work_tag_relation WHERE work_id=%1 AND tag_id=%2")
                         .arg(f.secondWorkId).arg(f.aliasTagId), &f.error), qPrintable(f.error));
    preview = callMerge(endpoint, MergeAction::Preview, previewArguments(entry));
    QVERIFY2(preview->ok, qPrintable(preview->errorMessage));
    const auto applied = callMerge(
        endpoint, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), preview->result.value(QStringLiteral("plan_id"))},
                    {QStringLiteral("request_id"), QStringLiteral("alias-ok")}});
    QVERIFY2(applied->ok, qPrintable(applied->errorMessage));
    QCOMPARE(applied->result.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
    QCOMPARE(commits.size(), 1);
}

void TagMergeTest::recoversPendingJournalAndBlocksSamePathReplacement()
{
    Fixture f;
    QVERIFY2(f.init(), qPrintable(f.error));
    const QList<qint64> scopeIds{f.sourceId, f.targetId, f.aliasTagId};
    TagMergeService service(f.connection.database());
    TagMergePlan plan;
    QString code;
    QString message;
    QVERIFY2(service.buildPlan({{f.sourceId, f.targetId, QStringLiteral("待确认恢复")}},
                               &plan, &code, &message), qPrintable(message));
    const QJsonObject before = QJsonDocument::fromJson(plan.beforeSnapshot).object();
    const QJsonObject after = QJsonDocument::fromJson(plan.afterSnapshot).object();
    QVERIFY(!before.isEmpty() && !after.isEmpty());
    const QString journalDir = journalDirectory(*f.paths);
    QVERIFY(QDir().mkpath(journalDir));
    const QString pendingPath = QDir(journalDir).filePath(QStringLiteral("op-pending-recover.json"));
    QVERIFY(writeJsonObject(
        pendingPath,
        preparedJournalDocument(QStringLiteral("op-pending-recover"),
                                QStringLiteral("req-pending-recover"), scopeIds, before, after,
                                QStringLiteral("pending"))));
    {
        TagMergeController recovered(f.connection.database(), *f.paths);
        QVERIFY(!recovered.tagMergeWriteBlocked());
        const QJsonObject record = findHistoryRecord(recovered.localTagMergeHistory(),
                                                     QStringLiteral("op-pending-recover"));
        QCOMPARE(record.value(QStringLiteral("status")).toString(), QStringLiteral("rejected"));
        QCOMPARE(record.value(QStringLiteral("failure_code")).toString(),
                 QStringLiteral("RECOVERED_PENDING"));
        QCOMPARE(record.value(QStringLiteral("pending")).toBool(), false);
        QCOMPARE(readJsonObject(pendingPath).value(QStringLiteral("status")).toString(),
                 QStringLiteral("rejected"));
    }

    // Create a v2 committed journal with the old file generation, then replace
    // the database file at the same path (new inode/generation) and confirm the
    // next controller refuses to treat the journal as belonging to that file.
    TagMergeController active(f.connection.database(), *f.paths);
    active.setMergeConfirmationHandler([](const QJsonObject &) {
        return MergeDecision::Approved;
    });
    const auto preview = callMerge(&active, MergeAction::Preview,
                                  previewArguments(mergeEntry(f.sourceId, f.targetId,
                                                              QStringLiteral("同路径代次"))));
    QVERIFY2(preview->ok, qPrintable(preview->errorMessage));
    const auto applied = callMerge(
        &active, MergeAction::Apply,
        QJsonObject{{QStringLiteral("plan_id"), preview->result.value(QStringLiteral("plan_id"))},
                    {QStringLiteral("request_id"), QStringLiteral("same-path-gen")}});
    QVERIFY2(applied->ok, qPrintable(applied->errorMessage));
    QCOMPARE(applied->result.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
    const QString oldGeneration = TagMergeService::databaseFileGeneration(f.connection.database());
    delete f.references;
    f.references = nullptr;
    f.connection.close();
    const QString databasePath = f.paths->publicDatabase();
    const QString movedPath = databasePath + QStringLiteral(".moved");
    QVERIFY(QFile::remove(movedPath) || !QFileInfo::exists(movedPath));
    QVERIFY(QFile::rename(databasePath, movedPath));
    QVERIFY(QFile::copy(movedPath, databasePath));
    QVERIFY(QFile::remove(movedPath));
    for (const QString &suffix : {QStringLiteral("-wal"), QStringLiteral("-shm")})
        QFile::remove(databasePath + suffix);
    {
        SqliteConnection replacedConnection;
        QString openError;
        QVERIFY2(replacedConnection.open(databasePath, false, &openError), qPrintable(openError));
        const QString newGeneration =
            TagMergeService::databaseFileGeneration(replacedConnection.database());
        QVERIFY(!newGeneration.isEmpty());
        QVERIFY(newGeneration != oldGeneration);
        TagMergeController replaced(replacedConnection.database(), *f.paths);
        QVERIFY(replaced.tagMergeWriteBlocked());
        QVERIFY(!replaced.tagMergeBlockReason().isEmpty());
    }
}

void TagMergeTest::ambiguousPreparedSnapshotIsUnknownAndBlocked()
{
    Fixture f;
    QVERIFY2(f.init(), qPrintable(f.error));
    const QList<qint64> scopeIds{f.sourceId, f.targetId, f.aliasTagId};
    QJsonObject snapshot;
    QString error;
    QVERIFY2(TagMergeService::readSnapshotForTags(f.connection.database(), scopeIds, &snapshot,
                                                  &error), qPrintable(error));
    const QString journalDir = journalDirectory(*f.paths);
    QVERIFY(QDir().mkpath(journalDir));
    const QString path = QDir(journalDir).filePath(QStringLiteral("op-ambiguous.json"));
    QVERIFY(writeJsonObject(
        path, preparedJournalDocument(QStringLiteral("op-ambiguous"),
                                      QStringLiteral("req-ambiguous"), scopeIds, snapshot,
                                      snapshot)));
    TagMergeController controller(f.connection.database(), *f.paths);
    QVERIFY(controller.tagMergeWriteBlocked());
    const QJsonObject record = findHistoryRecord(controller.localTagMergeHistory(),
                                                 QStringLiteral("op-ambiguous"));
    QCOMPARE(record.value(QStringLiteral("status")).toString(), QStringLiteral("unknown"));
    QCOMPARE(record.value(QStringLiteral("failure_code")).toString(),
             QStringLiteral("RECOVERY_AMBIGUOUS"));
    QCOMPARE(record.value(QStringLiteral("committed")).toBool(), false);
    QCOMPARE(readJsonObject(path).value(QStringLiteral("status")).toString(),
             QStringLiteral("unknown"));
    QCOMPARE(f.redirectedTarget(f.sourceId), 0);
}

QTEST_GUILESS_MAIN(TagMergeTest)
#include "TagMergeTest.moc"
