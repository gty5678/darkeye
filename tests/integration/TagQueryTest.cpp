#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/TagQueryRepository.h"

#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QProcess>
#include <QJsonArray>
#include <QtTest>

using namespace darkeye;

namespace
{

bool openPublicDatabase(SqliteConnection &connection, const QString &directory, QString *error)
{
    if (!connection.open(QDir(directory).filePath(QStringLiteral("public.db")), false, error)
        || !SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, error))
        return false;
    QSqlQuery clear(connection.database());
    for (const QString &table : {QStringLiteral("work_tag_relation"), QStringLiteral("work"),
                                 QStringLiteral("tag"), QStringLiteral("tag_type")}) {
        if (!clear.exec(QStringLiteral("DELETE FROM %1").arg(table))) {
            if (error) *error = clear.lastError().text();
            return false;
        }
    }
    return true;
}

bool execSql(QSqlDatabase database, const QString &sql, QString *error)
{
    QSqlQuery query(database);
    if (query.exec(sql))
        return true;
    if (error) *error = query.lastError().text();
    return false;
}

bool seedBasicTags(QSqlDatabase database, QString *error)
{
    QSqlQuery query(database);
    const QStringList statements{
        QStringLiteral("INSERT INTO tag_type(tag_type_id, tag_type_name, tag_order) VALUES(1, 'TypeA', 1), (2, 'TypeB', 2)"),
        QStringLiteral("INSERT INTO tag(tag_id, tag_name, tag_type_id, color, detail, name_language) "
                       "VALUES(1, 'ProtectedOne', 1, '#111111', 'detail-one', 'ja'), "
                       "(2, 'ProtectedTwo', NULL, '#222222', NULL, NULL), "
                       "(3, 'ProtectedThree', 2, '#333333', 'detail-three', 'zh_CN'), "
                       "(4, 'Untyped', NULL, '#444444', '', 'ko'), "
                       "(5, 'Fifth', 1, '#555555', 'detail-five', 'zh_TW')"),
        QStringLiteral("INSERT INTO tag(tag_id, tag_name, redirect_tag_id, name_language) VALUES"
                       "(10, 'AliasTen', 1, 'ko'), "
                       "(11, 'AliasEleven', 1, NULL), "
                       "(12, 'AliasTwelve', 2, 'zh_TW')"),
        QStringLiteral("INSERT INTO work(work_id, serial_number, cn_title, jp_title, is_deleted) VALUES"
                       "(100, 'W-100', '标题100', 'JP100', 0), "
                       "(101, 'W-101', '标题101', 'JP101', 0), "
                       "(102, 'W-102', '标题102', 'JP102', 1), "
                       "(103, 'W-103', '', 'JP103', 1)"),
        QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES"
                       "(100, 1), (101, 1), (102, 1), "
                       "(100, 2), (101, 2), "
                       "(100, 3), (103, 1), (103, 2)"),
    };
    for (const QString &statement : statements) {
        if (!query.exec(statement)) {
            if (error) *error = query.lastError().text();
            return false;
        }
    }
    return true;
}

TagQueryIssue issueOf(const TagQueryIssue &issue)
{
    return issue;
}

} // namespace

class TagQueryTest final : public QObject
{
    Q_OBJECT

private slots:
    void cliDiscovery();
    void collectionCli();
    void cliRoundTrip();
    void emptyDatabaseReturnsEmptyPage();
    void listsTagsWithKeysetPaginationAndCounts();
    void respectsTypeFilterAndIncludeDetails();
    void detectsStaleSnapshotsAcrossScopesAndChanges();
    void detectsPerTagActiveCountChangesAndLargeIds();
    void reportsRedirectAnomaliesWithoutLosingRows();
    void returnsContextCountsCooccurrenceAndSamples();
    void sharesSampleBudgetAcrossAllTags();
    void rejectsCursorWhenTypeFilterChanges();
    void rejectsUnknownIdsAndInvalidArguments();
    void reportsSqlFailureInsteadOfEmptyResult();
    void invalidatesAliasClassLegacyCursorAndReopenedDatabase();
    void reopensSameConnectionObjectAndIsolatesGenerations();
    void compactAliasPreviewAndRootFilteredRedirects();
    void largeSyntheticLibraryRespondsWithinBound();
};

void TagQueryTest::cliDiscovery()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto run = [&](const QStringList &args, int expected = 0) -> QByteArray {
        QProcess cli;
        cli.setWorkingDirectory(dir.path());
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("DARKEYE_DATA_DIR", dir.filePath("missing"));
        cli.setProcessEnvironment(env);
        cli.start(DARKEYE_CLI, args);
        if (!cli.waitForFinished(15000) || cli.exitStatus() != QProcess::NormalExit
            || cli.exitCode() != expected) return {};
        return cli.readAllStandardOutput();
    };
    const auto json = [&](const QStringList &args) {
        return QJsonDocument::fromJson(run(args)).object();
    };
    const auto version = json({"--version"});
    QCOMPARE(version["name"].toString(), "darkeye-cli");
    QVERIFY(!version["version"].toString().isEmpty());
    QCOMPARE(version["api_version"].toInt(), 1);
    const auto guide = run({"--docs"});
    QVERIFY(guide.startsWith("# DarkEye"));
    QVERIFY(guide.contains("work update") && guide.contains("person update"));
    QVERIFY(guide.contains("tag merge") && guide.contains("crawl add"));
    QCOMPARE(json({"--docs", "--json"})["docs"].toString().toUtf8(), guide);
    const auto help = json({"--help"})["help"].toString();
    QVERIFY(help.contains("--docs") && help.contains("--capabilities") && help.contains("--version"));
    const auto catalog = json({"--capabilities"});
    QCOMPARE(catalog["version"], version["version"]);
    QCOMPARE(catalog["api_version"], version["api_version"]);
    QSet<QString> names;
    for (const auto &value : catalog["commands"].toArray()) {
        const auto command = value.toObject();
        const auto name = command["command"].toString();
        names.insert(name);
        QVERIFY(help.contains(name));
        const auto detail = json(name.split(' ') + QStringList{"--help"})["help"].toString();
        QVERIFY(detail.contains(command["example"].toString()));
        QVERIFY(command["read_only"].isBool());
        if (name == "tag merge") {
            QVERIFY(!command["read_only"].toBool());
            QVERIFY(command["requires_confirmation"].toBool());
            QVERIFY(command["supports_dry_run"].toBool());
            QVERIFY(detail.contains("source_ids") && detail.contains("target_id") && detail.contains("yes"));
        }
    }
    QCOMPARE(names.size(), 22);
    for (const auto &group : {"person", "work"})
        for (const auto &op : {"list", "search", "get", "update"})
            QVERIFY(names.contains(QStringLiteral("%1 %2").arg(group, op)));
    QVERIFY(names.contains("tag types") && names.contains("tag classify"));
    QVERIFY(names.contains("tag merge") && names.contains("crawl status"));
    QVERIFY(!names.contains("tag history") && !names.contains("tag undo"));
    QVERIFY(!run({"tag", "invalid", "--help"}, 1).isEmpty());
    QVERIFY(!run({"--docs", "--version"}, 1).isEmpty());
    QVERIFY(!QFileInfo::exists(dir.filePath("missing")));
}

void TagQueryTest::collectionCli()
{
    QTemporaryDir dir;
    const auto folder = dir.filePath("public");
    QVERIFY(dir.isValid() && QDir().mkpath(folder));
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, folder, &error), qPrintable(error));
    const auto db = connection.database();
    QVERIFY2(seedBasicTags(db, &error), qPrintable(error));
    for (const auto &sql : {
             "INSERT INTO actress(actress_id,notes) VALUES(7,'原备注')",
             "INSERT INTO actress_name(actress_name_id,actress_id,name_type,cn) VALUES(10,7,1,'甲')",
             "INSERT INTO actress_name(actress_id,name_type,cn,redirect_actress_name_id) VALUES(7,0,'旧名',10)",
             "INSERT INTO actor(actor_id) VALUES(7)",
             "INSERT INTO actor_name(actor_id,name_type,cn) VALUES(7,1,'乙')"})
        QVERIFY2(execSql(db, sql, &error), qPrintable(error));

    const auto run = [&](const QStringList &args) -> QJsonObject {
        QProcess cli;
        cli.start(DARKEYE_CLI, QStringList{"--data-dir", dir.path()} + args);
        if (!cli.waitForFinished(15000) || cli.exitStatus() != QProcess::NormalExit) return {};
        const auto result = QJsonDocument::fromJson(cli.readAllStandardOutput()).object();
        if (cli.exitCode() != (result["ok"].toBool() ? 0 : 1)) return {};
        return result;
    };
    QCOMPARE(run({"work", "list", "--limit", "0"})["code"].toString(), "INVALID_PARAMS");
    const auto works = run({"work", "list", "--limit", "1", "--offset", "1"});
    QCOMPARE(works["total"].toInt(), 2);
    QCOMPARE(works["items"].toArray().at(0).toObject()["serial_number"].toString(), "W-101");
    QCOMPARE(run({"work", "search", "W-100"})["total"].toInt(), 1);
    QCOMPARE(run({"work", "get", "102"})["code"].toString(), "NOT_FOUND");
    const auto work = [&] { return run({"work", "get", "100"})["item"].toObject(); };
    const auto original = work();
    QCOMPARE(original["title"].toString(), "标题100");
    const QStringList edit{"work", "update", "100", "--title", "新标题", "--runtime", "95"};
    QCOMPARE(run(edit)["code"].toString(), "INVALID_PARAMS");
    QCOMPARE(run(edit + QStringList{"--confirm", "--release-date", "2025-02-29"})["code"].toString(), "INVALID_PARAMS");
    QCOMPARE(run(edit + QStringList{"--dry-run"})["after"].toObject()["runtime"].toInt(), 95);
    QCOMPARE(work(), original);
    QVERIFY(run(edit + QStringList{"--confirm"})["applied"].toBool());
    const auto saved = work();
    QCOMPARE(saved["title"].toString(), "新标题");
    QCOMPARE(saved["runtime"].toInt(), 95);
    QCOMPARE(saved["tags"], original["tags"]);
    QCOMPARE(saved["jp_title"], original["jp_title"]);
    QCOMPARE(run({"person", "get", "7"})["code"].toString(), "INVALID_PARAMS");
    const auto page = run({"person", "list", "--offset", "1", "--limit", "1"});
    QCOMPARE(page["total"].toInt(), 2);
    QCOMPARE(page["items"].toArray().at(0).toObject()["kind"].toString(), "actor");
    QCOMPARE(run({"person", "search", "旧名"})["total"].toInt(), 1);
    const auto person = [&](QString kind) { return run({"person", "get", "7", "--kind", kind})["item"].toObject(); };
    const QStringList change{"person", "update", "7", "--kind", "actress", "--name", "新名", "--height", "165"};
    QVERIFY(run(change + QStringList{"--dry-run"})["dry_run"].toBool());
    QCOMPARE(person("actress")["name"].toString(), "甲");
    QVERIFY(run(change + QStringList{"--confirm"})["applied"].toBool());
    const auto updated = person("actress");
    QCOMPARE(updated["name"].toString(), "新名");
    QCOMPARE(updated["height"].toInt(), 165);
    QCOMPARE(updated["notes"].toString(), "原备注");
    QCOMPARE(updated["names"].toArray().size(), 2);
    QCOMPARE(person("actor")["name"].toString(), "乙");
    QVERIFY(run({"person", "update", "7", "--kind", "actor", "--notes", "备注", "--confirm"})["applied"].toBool());
    QCOMPARE(person("actor")["notes"].toString(), "备注");
    QVERIFY(execSql(db, "CREATE TRIGGER reject_name BEFORE UPDATE ON actress_name "
                        "BEGIN SELECT RAISE(ABORT,'reject'); END", &error));
    QCOMPARE(run({"person", "update", "7", "--kind", "actress", "--notes", "变更", "--name", "丙",
                  "--confirm"})["code"].toString(), "WRITE_FAILED");
    QCOMPARE(person("actress"), updated);
}

void TagQueryTest::cliRoundTrip()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto dir = temp.filePath("临时 data");
    const auto folder = dir + "/public";
    QVERIFY(QDir().mkpath(folder));
    const auto run = [&](QStringList args, QByteArray input = {}) -> QJsonObject {
        QProcess cli;
        cli.start(DARKEYE_CLI, QStringList{"--json", "--data-dir", dir, "tag"} + args);
        if (!input.isEmpty()) cli.write(input);
        cli.closeWriteChannel();
        if (!cli.waitForFinished(15000)) return {};
        const auto bytes = cli.readAllStandardOutput();
        const auto result = QJsonDocument::fromJson(bytes).object();
        if (result.isEmpty() || (cli.exitCode() == 0) != result["ok"].toBool()) return {};
        if (!result["ok"].toBool()) qInfo() << result;
        return result;
    };
    QCOMPARE(run({"list"})["code"].toString(), "INVALID_PATH");
    QVERIFY(!QFileInfo::exists(folder + "/public.db"));
    QString error;
    SqliteConnection connection;
    QVERIFY(openPublicDatabase(connection, folder, &error));
    QVERIFY(seedBasicTags(connection.database(), &error));
    QVERIFY(execSql(connection.database(), "UPDATE tag SET redirect_tag_id=5 WHERE tag_id=10", &error));
    QVERIFY(execSql(connection.database(),
        "WITH RECURSIVE seq(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM seq WHERE n<251) "
        "INSERT INTO tag(tag_id,tag_name) SELECT 1000+n,'bulk-'||n FROM seq", &error));
    QVERIFY(execSql(connection.database(),
        "INSERT INTO tag(tag_id,tag_name,redirect_tag_id) "
        "SELECT tag_id+1000,'syn-'||tag_id,tag_id FROM tag WHERE tag_id>1000", &error));
    connection.close();
    const auto roots = run({"list"});
    QVERIFY(!roots["items"].toArray().first().toObject().contains("detail"));
    const auto redirects = run({"redirects"});
    const auto matches = run({"search", "syn-"});
    const auto check = [](const QJsonObject &result, int total, int base) {
        QCOMPARE(result["total"].toInt(), total);
        QCOMPARE(result["items"].toArray().size(), total);
        QSet<QString> ids;
        for (const auto &value : result["items"].toArray())
            ids.insert(value.toObject()["id"].toString());
        QCOMPARE(ids.size(), total);
        for (int i = 1; i <= 251; ++i)
            QVERIFY(ids.contains(QString::number(base + i)));
    };
    check(roots, 256, 1000);
    check(redirects, 254, 2000);
    check(matches, 251, 1000);
    QVERIFY(run({"update", "5", "--name", "重命名"})["ok"].toBool());
    auto tag = run({"get", "5", "--details"});
    QCOMPARE(tag["name"].toString(), "重命名");
    QCOMPARE(tag["detail"].toString(), "detail-five");
    QCOMPARE(tag["name_language"].toString(), "zh_TW");
    QCOMPARE(tag["type_id"].toString(), "1");
    QCOMPARE(tag["aliases"].toArray().size(), 1);
    const auto types = run({"types"})["items"].toArray();
    QCOMPARE(types.size(), 2);
    QCOMPARE(types.last().toObject()["id"].toString(), "2");
    QCOMPARE(run({"update", "5", "--type-id", "99"})["code"].toString(), "UNKNOWN_TYPE_ID");
    QCOMPARE(run({"update", "10", "--type-id", "2"})["code"].toString(), "CONFLICT");
    QCOMPARE(run({"update", "1", "--type-id", "2"})["code"].toString(), "PROTECTED_TAG");
    QCOMPARE(run({"update", "5", "--name", "x", "--type-id", "2"})["code"].toString(), "INVALID_PARAMS");
    QVERIFY(run({"update", "5", "--type-id", "2"})["changed"].toBool());
    QVERIFY(!run({"update", "5", "--type-id", "2"})["changed"].toBool(true));
    tag["type_id"] = "2";
    tag["type_name"] = "TypeB";
    QCOMPARE(run({"get", "5", "--details"}), tag);

    QFile plan(temp.filePath("classify.json"));
    const auto writePlan = [&](const QByteArray &data) {
        QVERIFY(plan.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(plan.write(data), data.size());
        plan.close();
    };
    const QStringList classify{"classify", plan.fileName()};
    writePlan(R"({"classifications":[{"tag_ids":["4","4"],"type_id":"1"}]})");
    QCOMPARE(run(classify)["code"].toString(), "INVALID_PARAMS");
    writePlan(R"({"classifications":[{"tag_ids":["4","5"],"type_id":"1"}]})");
    QCOMPARE(run(classify + QStringList{"--dry-run"})["changed_count"].toInt(), 2);
    QCOMPARE(run(classify, "y\ny\nno\n")["code"].toString(), "CANCELLED");
    QCOMPARE(run({"get","5"})["type_id"].toString(), "2");
    const auto applied = run(classify, "n\ny\nyes\n");
    QCOMPARE(applied["changed_count"].toInt(), 1);
    QVERIFY(!applied["backup_id"].toString().isEmpty());
    QVERIFY(QFileInfo::exists(folder + "/public_backup/" + applied["backup_id"].toString()));
    QVERIFY(!run({"get","4"}).contains("type_id"));
    QCOMPARE(run({"get","5"})["type_id"].toString(), "1");
    QCOMPARE(run({"search", "重命名"})["items"].toArray().size(), 1);
    const auto hit = run({"search", "AliasEleven"})["items"].toArray().first().toObject();
    QCOMPARE(hit["id"].toString(), "1");
    QCOMPARE(hit["usage_count"].toInt(), 4);
    QCOMPARE(hit["active_count"].toInt(), 2);
    QCOMPARE(run({"redirects", "--root", "5"})["items"].toArray().size(), 1);
    QCOMPARE(run({"delete","5","--dry-run"})["aliases"].toInt(), 1);
    QCOMPARE(run({"delete","5","--confirm"})["code"].toString(), "CONFLICT");
    QCOMPARE(run({"delete","1","--confirm"})["code"].toString(), "CONFLICT");
    const auto id = run({"create","--name","temporary"})["id"].toString();
    QVERIFY(!id.isEmpty());
    QVERIFY(!run({"delete",id,"--dry-run"})["blocked"].toBool(true));
    QVERIFY(run({"delete",id,"--confirm"})["deleted"].toBool());
    QCOMPARE(run({"get",id})["code"].toString(), "UNKNOWN_TAG_ID");
    QVERIFY(connection.open(folder + "/public.db", false, &error));
    QSqlQuery query(connection.database());
    QVERIFY(query.exec("SELECT color FROM tag WHERE tag_id=5") && query.next());
    QCOMPARE(query.value(0).toString(), "#555555");
    query.finish();
    QVERIFY(query.exec("BEGIN IMMEDIATE"));
    QCOMPARE(run({"update","5","--name","locked"})["code"].toString(), "DATABASE_BUSY");
    QVERIFY(query.exec("ROLLBACK"));
    QVERIFY(query.exec("PRAGMA user_version=98765"));
    QCOMPARE(run({"create","--name","unsafe"})["code"].toString(), "INCOMPATIBLE_SCHEMA");
}

void TagQueryTest::emptyDatabaseReturnsEmptyPage()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;
    TagListQuery query;
    query.snapshotScope = QStringLiteral("empty-db:session");
    const TagListPage page = repository.listTags(query, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(page.items.isEmpty());
    QCOMPARE(page.total, qint64(0));
    QVERIFY(!page.nextCursor.has_value());
    QVERIFY(!page.snapshotToken.isEmpty());

    TagListQuery redirectQuery;
    redirectQuery.snapshotScope = query.snapshotScope;
    const TagRedirectPage redirects = repository.listRedirects(redirectQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(redirects.items.isEmpty());
    QCOMPARE(redirects.total, qint64(0));
}

void TagQueryTest::listsTagsWithKeysetPaginationAndCounts()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(seedBasicTags(connection.database(), &error), qPrintable(error));

    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;
    QList<TagListItem> all;
    QString cursor;
    QString firstSnapshot;
    int pageCount = 0;
    do {
        TagListQuery query;
        query.limit = 2;
        query.cursor = cursor;
        query.snapshotScope = QStringLiteral("scope-a:session-1");
        const TagListPage page = repository.listTags(query, &issue);
        QVERIFY2(issue.code == TagQueryError::None, qPrintable(issue.message));
        QCOMPARE(page.total, qint64(5));
        if (pageCount == 0)
            firstSnapshot = page.snapshotToken;
        else
            QCOMPARE(page.snapshotToken, firstSnapshot);
        all.append(page.items);
        cursor = page.nextCursor.value_or(QString());
        ++pageCount;
    } while (!cursor.isEmpty());
    QCOMPARE(pageCount, 3);
    QCOMPARE(all.size(), 5);
    for (int index = 0; index < all.size(); ++index)
        QCOMPARE(all.at(index).id, qint64(index + 1));

    const TagListItem &first = all.at(0);
    QCOMPARE(first.name, QStringLiteral("ProtectedOne"));
    QCOMPARE(first.language.value_or(QString()), QStringLiteral("ja"));
    QCOMPARE(first.typeId.value_or(0), qint64(1));
    QCOMPARE(first.typeName.value_or(QString()), QStringLiteral("TypeA"));
    QVERIFY(!first.detail.has_value());
    QVERIFY(first.protectedTag);
    QCOMPARE(first.usageCount, qint64(4));
    QCOMPARE(first.activeCount, qint64(2));
    QCOMPARE(first.aliases.size(), 2);
    QCOMPARE(first.aliases.at(0).id, qint64(10));
    QCOMPARE(first.aliases.at(0).language.value_or(QString()), QStringLiteral("ko"));
    QCOMPARE(first.aliases.at(1).id, qint64(11));
    QVERIFY(!first.aliases.at(1).language.has_value());

    const TagListItem &second = all.at(1);
    QVERIFY(!second.typeId.has_value());
    QVERIFY(!second.language.has_value());
    QVERIFY(second.protectedTag);
    QCOMPARE(second.usageCount, qint64(3));
    QCOMPARE(second.activeCount, qint64(2));
    QCOMPARE(second.aliases.size(), 1);
    QCOMPARE(second.aliases.constFirst().name, QStringLiteral("AliasTwelve"));

    const TagListItem &third = all.at(2);
    QCOMPARE(third.name, QStringLiteral("ProtectedThree"));
    QVERIFY(third.protectedTag);
    QCOMPARE(third.usageCount, qint64(1));
    QCOMPARE(third.activeCount, qint64(1));

    const TagListItem &fourth = all.at(3);
    QVERIFY(!fourth.protectedTag);
    QCOMPARE(fourth.usageCount, qint64(0));
    QCOMPARE(fourth.language.value_or(QString()), QStringLiteral("ko"));
}

void TagQueryTest::respectsTypeFilterAndIncludeDetails()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(seedBasicTags(connection.database(), &error), qPrintable(error));
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;

    TagListQuery typed;
    typed.hasTypeFilter = true;
    typed.typeId = 1;
    typed.includeDetails = true;
    typed.snapshotScope = QStringLiteral("details:scope");
    const TagListPage typedPage = repository.listTags(typed, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(typedPage.total, qint64(2));
    QCOMPARE(typedPage.items.size(), 2);
    QCOMPARE(typedPage.items.at(0).id, qint64(1));
    QCOMPARE(typedPage.items.at(0).detail.value_or(QString()), QStringLiteral("detail-one"));
    QCOMPARE(typedPage.items.at(1).id, qint64(5));
    QCOMPARE(typedPage.items.at(1).detail.value_or(QString()), QStringLiteral("detail-five"));

    TagListQuery untyped;
    untyped.hasTypeFilter = true;
    untyped.typeId.reset();
    untyped.snapshotScope = QStringLiteral("details:scope");
    const TagListPage untypedPage = repository.listTags(untyped, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(untypedPage.total, qint64(2));
    QCOMPARE(untypedPage.items.size(), 2);
    QCOMPARE(untypedPage.items.at(0).id, qint64(2));
    QCOMPARE(untypedPage.items.at(1).id, qint64(4));

    TagListQuery missingType;
    missingType.hasTypeFilter = true;
    missingType.typeId = 999;
    missingType.snapshotScope = QStringLiteral("details:scope");
    const TagListPage missingPage = repository.listTags(missingType, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(missingPage.total, qint64(0));
    QVERIFY(missingPage.items.isEmpty());
    QVERIFY(!missingPage.nextCursor.has_value());
}

void TagQueryTest::detectsStaleSnapshotsAcrossScopesAndChanges()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(seedBasicTags(connection.database(), &error), qPrintable(error));
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;

    TagListQuery firstQuery;
    firstQuery.limit = 2;
    firstQuery.snapshotScope = QStringLiteral("instance-a:session-a");
    const TagListPage first = repository.listTags(firstQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(first.nextCursor.has_value());

    TagListQuery wrongScope;
    wrongScope.cursor = *first.nextCursor;
    wrongScope.limit = 2;
    wrongScope.snapshotScope = QStringLiteral("instance-b:session-b");
    const TagListPage crossDb = repository.listTags(wrongScope, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(crossDb.items.isEmpty());

    TagListQuery wrongTool;
    wrongTool.cursor = *first.nextCursor;
    wrongTool.snapshotScope = firstQuery.snapshotScope;
    const TagRedirectPage wrongToolPage = repository.listRedirects(wrongTool, &issue);
    QCOMPARE(issue.code, TagQueryError::InvalidCursor);
    QVERIFY(wrongToolPage.items.isEmpty());

    ReferenceRepository references(connection.database());
    TagRecord tag = references.listTags(&error).constLast();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    tag.name = tag.name + QStringLiteral("Renamed");
    QVERIFY2(references.updateTag(tag, &error), qPrintable(error));

    TagListQuery secondQuery = wrongScope;
    secondQuery.snapshotScope = firstQuery.snapshotScope;
    const TagListPage stale = repository.listTags(secondQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(stale.items.isEmpty());

    TagListQuery fresh;
    fresh.limit = 2;
    fresh.snapshotScope = firstQuery.snapshotScope;
    const TagListPage refreshed = repository.listTags(fresh, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(refreshed.snapshotToken != first.snapshotToken);

    TagListQuery badCursor;
    badCursor.cursor = QStringLiteral("not-a-cursor");
    badCursor.snapshotScope = firstQuery.snapshotScope;
    const TagListPage invalid = repository.listTags(badCursor, &issue);
    QCOMPARE(issue.code, TagQueryError::InvalidCursor);
    QVERIFY(invalid.items.isEmpty());
}

void TagQueryTest::detectsPerTagActiveCountChangesAndLargeIds()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    const QStringList seed{
        QStringLiteral("INSERT INTO tag(tag_id, tag_name) VALUES(100, 'VisibleTag'), (101, 'DeletedTag')"),
        QStringLiteral("INSERT INTO work(work_id, serial_number, is_deleted) VALUES(1, 'W-1', 0), (2, 'W-2', 1)"),
        QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES(1, 100), (2, 101)"),
    };
    for (const QString &statement : seed)
        QVERIFY2(execSql(connection.database(), statement, &error), qPrintable(error));
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;

    TagListQuery firstQuery;
    firstQuery.limit = 1;
    firstQuery.snapshotScope = QStringLiteral("active:scope");
    const TagListPage firstPage = repository.listTags(firstQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(firstPage.nextCursor.has_value());
    QCOMPARE(firstPage.items.constFirst().id, qint64(100));
    QCOMPARE(firstPage.items.constFirst().usageCount, qint64(1));
    QCOMPARE(firstPage.items.constFirst().activeCount, qint64(1));

    // Swap recycle-bin state between the two works. Per-tag active counts
    // flip (1/0 -> 0/1) while all global totals remain identical.
    QVERIFY2(execSql(connection.database(), QStringLiteral(
                 "UPDATE work SET is_deleted = CASE work_id WHEN 1 THEN 1 WHEN 2 THEN 0 END "
                 "WHERE work_id IN (1, 2)"), &error), qPrintable(error));
    TagListQuery continueQuery;
    continueQuery.cursor = *firstPage.nextCursor;
    continueQuery.limit = 1;
    continueQuery.snapshotScope = firstQuery.snapshotScope;
    const TagListPage stale = repository.listTags(continueQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(stale.items.isEmpty());

    TagListQuery fresh;
    fresh.snapshotScope = firstQuery.snapshotScope;
    const TagListPage refreshed = repository.listTags(fresh, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(refreshed.items.size(), 2);
    QCOMPARE(refreshed.items.at(0).id, qint64(100));
    QCOMPARE(refreshed.items.at(0).activeCount, qint64(0));
    QCOMPARE(refreshed.items.at(0).usageCount, qint64(1));
    QCOMPARE(refreshed.items.at(1).id, qint64(101));
    QCOMPARE(refreshed.items.at(1).activeCount, qint64(1));
    QCOMPARE(refreshed.items.at(1).usageCount, qint64(1));

    // Valid 64-bit IDs must round-trip without integer-sum overflow.
    QVERIFY2(execSql(connection.database(), QStringLiteral(
                 "INSERT INTO tag(tag_id, tag_name) VALUES(4611686018427387905, 'LargeId')"),
                     &error), qPrintable(error));
    QVERIFY2(execSql(connection.database(), QStringLiteral(
                 "INSERT INTO work(work_id, serial_number, is_deleted) VALUES(9001, 'L-1', 0), (9002, 'L-2', 1)"),
                     &error), qPrintable(error));
    QVERIFY2(execSql(connection.database(), QStringLiteral(
                 "INSERT INTO work_tag_relation(work_id, tag_id) VALUES(9001, 4611686018427387905), (9002, 4611686018427387905)"),
                     &error), qPrintable(error));
    TagListQuery large;
    large.snapshotScope = QStringLiteral("large:scope");
    large.limit = 200;
    const TagListPage largePage = repository.listTags(large, &issue);
    QVERIFY2(issue.code == TagQueryError::None, qPrintable(issue.message));
    bool sawLarge = false;
    for (const auto &item : largePage.items) {
        if (item.id == qint64(4611686018427387905LL)) {
            sawLarge = true;
            QCOMPARE(item.name, QStringLiteral("LargeId"));
            QCOMPARE(item.usageCount, qint64(2));
            QCOMPARE(item.activeCount, qint64(1));
        }
    }
    QVERIFY(sawLarge);
    TagContextQuery largeContext;
    largeContext.tagIds = {qint64(4611686018427387905LL)};
    largeContext.sampleLimit = 1;
    largeContext.snapshotScope = QStringLiteral("large:scope");
    const auto largeItems = repository.getContext(largeContext, &issue);
    QVERIFY2(largeItems.has_value(), qPrintable(issue.message));
    QCOMPARE(largeItems->size(), 1);
    QCOMPARE(largeItems->constFirst().id, qint64(4611686018427387905LL));
    QCOMPARE(largeItems->constFirst().usageCount, qint64(2));
    QCOMPARE(largeItems->constFirst().samples.size(), 1);
    QCOMPARE(largeItems->constFirst().samples.constFirst().workId, qint64(9001));
}

void TagQueryTest::reportsRedirectAnomaliesWithoutLosingRows()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(execSql(connection.database(), QStringLiteral("PRAGMA foreign_keys=OFF"), &error),
             qPrintable(error));
    const QStringList seed{
        QStringLiteral("INSERT INTO tag(tag_id, tag_name) VALUES(20, 'Root')"),
        QStringLiteral("INSERT INTO tag(tag_id, tag_name, redirect_tag_id) VALUES"
                       "(21, 'ValidAlias', 20), "
                       "(22, 'Orphan', 9999), "
                       "(23, 'Chain', 21), "
                       "(24, 'CycleA', 25), "
                       "(25, 'CycleB', 24), "
                       "(26, 'Self', 26)"),
    };
    for (const QString &statement : seed)
        QVERIFY2(execSql(connection.database(), statement, &error), qPrintable(error));
    QVERIFY2(execSql(connection.database(), QStringLiteral("PRAGMA foreign_keys=ON"), &error),
             qPrintable(error));

    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;
    QList<TagRedirectItem> all;
    QString cursor;
    int pages = 0;
    do {
        TagListQuery query;
        query.limit = 4;
        query.cursor = cursor;
        query.snapshotScope = QStringLiteral("redirects:scope");
        const TagRedirectPage page = repository.listRedirects(query, &issue);
        QVERIFY2(issue.code == TagQueryError::None, qPrintable(issue.message));
        QCOMPARE(page.total, qint64(6));
        all.append(page.items);
        cursor = page.nextCursor.value_or(QString());
        ++pages;
    } while (!cursor.isEmpty());
    QCOMPARE(pages, 2);
    QCOMPARE(all.size(), 6);
    QCOMPARE(all.at(0).id, qint64(21));
    QVERIFY(!all.at(0).anomaly.has_value());
    QCOMPARE(all.at(0).targetId, qint64(20));
    QCOMPARE(all.at(1).anomaly.value_or(QString()), QStringLiteral("orphan"));
    QCOMPARE(all.at(2).anomaly.value_or(QString()), QStringLiteral("chain"));
    QCOMPARE(all.at(3).anomaly.value_or(QString()), QStringLiteral("cycle"));
    QCOMPARE(all.at(4).anomaly.value_or(QString()), QStringLiteral("cycle"));
    QCOMPARE(all.at(5).anomaly.value_or(QString()), QStringLiteral("self_cycle"));

    TagListQuery roots;
    roots.snapshotScope = QStringLiteral("redirects:scope");
    const TagListPage rootPage = repository.listTags(roots, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(rootPage.total, qint64(1));
    QCOMPARE(rootPage.items.size(), 1);
    QCOMPARE(rootPage.items.constFirst().id, qint64(20));
    QCOMPARE(rootPage.items.constFirst().aliases.size(), 1);
    QCOMPARE(rootPage.items.constFirst().aliases.constFirst().id, qint64(21));

    TagContextQuery orphanContext;
    orphanContext.tagIds = {22};
    orphanContext.snapshotScope = QStringLiteral("redirects:scope");
    QVERIFY(!repository.getContext(orphanContext, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::RedirectAnomaly);

    TagContextQuery chainContext;
    chainContext.tagIds = {23};
    chainContext.snapshotScope = QStringLiteral("redirects:scope");
    QVERIFY(!repository.getContext(chainContext, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::RedirectAnomaly);

    TagContextQuery cycleContext;
    cycleContext.tagIds = {24};
    cycleContext.snapshotScope = QStringLiteral("redirects:scope");
    QVERIFY(!repository.getContext(cycleContext, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::RedirectAnomaly);

    TagContextQuery selfContext;
    selfContext.tagIds = {26};
    selfContext.snapshotScope = QStringLiteral("redirects:scope");
    QVERIFY(!repository.getContext(selfContext, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::RedirectAnomaly);

    TagContextQuery directAliasContext;
    directAliasContext.tagIds = {21};
    directAliasContext.snapshotScope = QStringLiteral("redirects:scope");
    const auto directResolved = repository.getContext(directAliasContext, &issue);
    QVERIFY2(directResolved.has_value(), qPrintable(issue.message));
    QCOMPARE(directResolved->size(), 1);
    QCOMPARE(directResolved->constFirst().id, qint64(20));
}

void TagQueryTest::returnsContextCountsCooccurrenceAndSamples()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(seedBasicTags(connection.database(), &error), qPrintable(error));
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;

    TagContextQuery query;
    query.tagIds = {1, 2};
    query.includeDetails = true;
    query.sampleLimit = 2;
    query.snapshotScope = QStringLiteral("context:scope");
    const auto items = repository.getContext(query, &issue);
    QVERIFY2(items.has_value(), qPrintable(issue.message));
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(items->size(), 2);

    const TagContextItem &first = items->at(0);
    QCOMPARE(first.id, qint64(1));
    QCOMPARE(first.name, QStringLiteral("ProtectedOne"));
    QVERIFY(first.protectedTag);
    QCOMPARE(first.detail.value_or(QString()), QStringLiteral("detail-one"));
    QCOMPARE(first.usageCount, qint64(4));
    QCOMPARE(first.activeCount, qint64(2));
    QCOMPARE(first.aliases.size(), 2);
    QVERIFY(first.cooccurring.size() <= 15);
    QCOMPARE(first.cooccurring.at(0).id, qint64(2));
    QCOMPARE(first.cooccurring.at(0).count, qint64(3));
    QCOMPARE(first.samples.size(), 2);
    QCOMPARE(first.samples.at(0).workId, qint64(100));
    QCOMPARE(first.samples.at(0).serialNumber, QStringLiteral("W-100"));
    QCOMPARE(first.samples.at(0).title, QStringLiteral("标题100"));
    QCOMPARE(first.samples.at(1).workId, qint64(101));

    const TagContextItem &second = items->at(1);
    QCOMPARE(second.id, qint64(2));
    QCOMPARE(second.usageCount, qint64(3));
    QCOMPARE(second.activeCount, qint64(2));
    QCOMPARE(second.cooccurring.at(0).id, qint64(1));
    QCOMPARE(second.cooccurring.at(0).count, qint64(3));
    QVERIFY(second.samples.isEmpty());

    TagContextQuery noDetails;
    noDetails.tagIds = {1};
    noDetails.snapshotScope = query.snapshotScope;
    const auto minimal = repository.getContext(noDetails, &issue);
    QVERIFY(minimal.has_value());
    QVERIFY(!minimal->constFirst().detail.has_value());
    QVERIFY(minimal->constFirst().samples.isEmpty());
}

void TagQueryTest::sharesSampleBudgetAcrossAllTags()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QSqlQuery seed(connection.database());
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag(tag_id, tag_name) VALUES(31, 'BudgetA'), (32, 'BudgetB')")));
    for (int index = 0; index < 5; ++index) {
        const qint64 workA = 1000 + index;
        const qint64 workB = 2000 + index;
        QVERIFY(seed.exec(QStringLiteral(
            "INSERT INTO work(work_id, serial_number, cn_title) VALUES(%1, 'A-%1', 'A'), (%2, 'B-%2', 'B')")
            .arg(workA).arg(workB)));
        QVERIFY(seed.exec(QStringLiteral(
            "INSERT INTO work_tag_relation(work_id, tag_id) VALUES(%1, 31), (%2, 32)")
            .arg(workA).arg(workB)));
    }
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;
    const auto run = [&](int limit) {
        TagContextQuery query;
        query.tagIds = {31, 32};
        query.sampleLimit = limit;
        query.snapshotScope = QStringLiteral("budget:scope");
        return repository.getContext(query, &issue);
    };
    const auto zero = run(0);
    QVERIFY2(zero.has_value(), qPrintable(issue.message));
    QCOMPARE(zero->size(), 2);
    QVERIFY(zero->at(0).samples.isEmpty() && zero->at(1).samples.isEmpty());

    const auto one = run(1);
    QVERIFY2(one.has_value(), qPrintable(issue.message));
    QCOMPARE(one->at(0).samples.size(), 1);
    QCOMPARE(one->at(1).samples.size(), 0);
    QCOMPARE(one->at(0).samples.size() + one->at(1).samples.size(), 1);

    const auto five = run(5);
    QVERIFY2(five.has_value(), qPrintable(issue.message));
    QCOMPARE(five->at(0).samples.size() + five->at(1).samples.size(), 5);
    QCOMPARE(five->at(0).samples.size(), 5);
    QCOMPARE(five->at(1).samples.size(), 0);
    QCOMPARE(five->at(0).usageCount, qint64(5));
    QCOMPARE(five->at(1).usageCount, qint64(5));
    QCOMPARE(five->at(1).name, QStringLiteral("BudgetB"));
}

void TagQueryTest::rejectsCursorWhenTypeFilterChanges()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(seedBasicTags(connection.database(), &error), qPrintable(error));
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;

    TagListQuery first;
    first.hasTypeFilter = true;
    first.typeId = 1;
    first.limit = 1;
    first.snapshotScope = QStringLiteral("filter:scope");
    const TagListPage page = repository.listTags(first, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(page.items.size(), 1);
    QCOMPARE(page.items.constFirst().id, qint64(1));
    QVERIFY(page.nextCursor.has_value());

    TagListQuery otherType;
    otherType.cursor = *page.nextCursor;
    otherType.hasTypeFilter = true;
    otherType.typeId = 2;
    otherType.snapshotScope = first.snapshotScope;
    const TagListPage mismatch = repository.listTags(otherType, &issue);
    QCOMPARE(issue.code, TagQueryError::FilterMismatch);
    QVERIFY(mismatch.items.isEmpty());

    TagListQuery untyped;
    untyped.cursor = *page.nextCursor;
    untyped.hasTypeFilter = true;
    untyped.typeId.reset();
    untyped.snapshotScope = first.snapshotScope;
    const TagListPage mismatchNull = repository.listTags(untyped, &issue);
    QCOMPARE(issue.code, TagQueryError::FilterMismatch);
    QVERIFY(mismatchNull.items.isEmpty());

    TagListQuery allTypes;
    allTypes.cursor = *page.nextCursor;
    allTypes.snapshotScope = first.snapshotScope;
    const TagListPage mismatchAll = repository.listTags(allTypes, &issue);
    QCOMPARE(issue.code, TagQueryError::FilterMismatch);
    QVERIFY(mismatchAll.items.isEmpty());

    TagListQuery sameSmaller;
    sameSmaller.cursor = *page.nextCursor;
    sameSmaller.hasTypeFilter = true;
    sameSmaller.typeId = 1;
    sameSmaller.limit = 1;
    sameSmaller.snapshotScope = first.snapshotScope;
    const TagListPage second = repository.listTags(sameSmaller, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(second.items.size(), 1);
    QCOMPARE(second.items.constFirst().id, qint64(5));

    TagListQuery nullFirst;
    nullFirst.hasTypeFilter = true;
    nullFirst.typeId.reset();
    nullFirst.limit = 1;
    nullFirst.snapshotScope = first.snapshotScope;
    const TagListPage nullPage = repository.listTags(nullFirst, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(nullPage.nextCursor.has_value());
    TagListQuery nullContinue = nullFirst;
    nullContinue.cursor = *nullPage.nextCursor;
    nullContinue.limit = 1;
    const TagListPage nullNext = repository.listTags(nullContinue, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(nullNext.items.size(), 1);
    QVERIFY(nullNext.items.constFirst().id > nullPage.items.constFirst().id);
}

void TagQueryTest::rejectsUnknownIdsAndInvalidArguments()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(seedBasicTags(connection.database(), &error), qPrintable(error));
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;

    TagContextQuery unknown;
    unknown.tagIds = {99999};
    unknown.snapshotScope = QStringLiteral("scope");
    QVERIFY(!repository.getContext(unknown, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::UnknownTagId);

    TagListQuery badLimit;
    badLimit.limit = 201;
    badLimit.snapshotScope = QStringLiteral("scope");
    const TagListPage page = repository.listTags(badLimit, &issue);
    QCOMPARE(issue.code, TagQueryError::InvalidArgument);
    QVERIFY(page.items.isEmpty());

    TagContextQuery tooMany;
    for (int index = 0; index < 21; ++index)
        tooMany.tagIds.append(index + 1);
    tooMany.snapshotScope = QStringLiteral("scope");
    QVERIFY(!repository.getContext(tooMany, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::InvalidArgument);

    TagContextQuery badSamples;
    badSamples.tagIds = {1};
    badSamples.sampleLimit = 6;
    badSamples.snapshotScope = QStringLiteral("scope");
    QVERIFY(!repository.getContext(badSamples, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::InvalidArgument);

    TagContextQuery missingScope;
    missingScope.tagIds = {1};
    QVERIFY(!repository.getContext(missingScope, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::InvalidArgument);
}

void TagQueryTest::reportsSqlFailureInsteadOfEmptyResult()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(execSql(connection.database(), QStringLiteral("PRAGMA foreign_keys=OFF"), &error),
             qPrintable(error));
    QVERIFY2(execSql(connection.database(), QStringLiteral("DROP TABLE tag"), &error),
             qPrintable(error));

    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;
    TagListQuery query;
    query.snapshotScope = QStringLiteral("broken:scope");
    const TagListPage page = repository.listTags(query, &issue);
    QCOMPARE(issue.code, TagQueryError::SqlFailure);
    QVERIFY(page.items.isEmpty());
    QCOMPARE(issue.code, issueOf(issue).code);

    const TagRedirectPage redirects = repository.listRedirects(query, &issue);
    QCOMPARE(issue.code, TagQueryError::SqlFailure);
    QVERIFY(redirects.items.isEmpty());

    TagContextQuery context;
    context.tagIds = {1};
    context.snapshotScope = query.snapshotScope;
    QVERIFY(!repository.getContext(context, &issue).has_value());
    QCOMPARE(issue.code, TagQueryError::SqlFailure);
}

void TagQueryTest::invalidatesAliasClassLegacyCursorAndReopenedDatabase()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = QDir(directory.path()).filePath(QStringLiteral("public.db"));
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(seedBasicTags(connection.database(), &error), qPrintable(error));
    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;

    TagListQuery first;
    first.limit = 1;
    first.snapshotScope = QStringLiteral("invalidate:scope");
    const TagListPage firstPage = repository.listTags(first, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(firstPage.nextCursor.has_value());

    // Alias metadata changes must invalidate the continuation.
    QVERIFY2(execSql(connection.database(), QStringLiteral(
                 "UPDATE tag SET tag_name='AliasTenChanged' WHERE tag_id=10"), &error),
             qPrintable(error));
    TagListQuery continuation = first;
    continuation.cursor = *firstPage.nextCursor;
    const TagListPage aliasStale = repository.listTags(continuation, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(aliasStale.items.isEmpty());

    // Re-scan and change classification metadata.
    const TagListPage secondFirst = repository.listTags(first, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(secondFirst.nextCursor.has_value());
    QCOMPARE(secondFirst.items.constFirst().aliases.constFirst().name,
             QStringLiteral("AliasTenChanged"));
    QVERIFY2(execSql(connection.database(), QStringLiteral(
                 "UPDATE tag_type SET tag_type_name='TypeAChanged' WHERE tag_type_id=1"), &error),
             qPrintable(error));
    continuation = first;
    continuation.cursor = *secondFirst.nextCursor;
    const TagListPage classStale = repository.listTags(continuation, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(classStale.items.isEmpty());
    const TagListPage classFresh = repository.listTags(first, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(classFresh.items.constFirst().typeName.value_or(QString()),
             QStringLiteral("TypeAChanged"));

    // Redirect continuation ignores relation writes (not returned) but rejects alias changes.
    TagListQuery redirectFirst;
    redirectFirst.limit = 1;
    redirectFirst.snapshotScope = QStringLiteral("redirect-invalidate:scope");
    const TagRedirectPage redirectPage = repository.listRedirects(redirectFirst, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(redirectPage.nextCursor.has_value());
    QCOMPARE(redirectPage.items.constFirst().id, qint64(10));
    QVERIFY2(execSql(connection.database(), QStringLiteral(
                 "UPDATE work_tag_relation SET tag_id=tag_id WHERE work_id=100"), &error),
             qPrintable(error));
    TagListQuery redirectContinuation = redirectFirst;
    redirectContinuation.cursor = *redirectPage.nextCursor;
    const TagRedirectPage redirectSecond = repository.listRedirects(redirectContinuation, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(redirectSecond.items.size(), 1);
    QCOMPARE(redirectSecond.items.constFirst().id, qint64(11));
    QVERIFY(redirectSecond.nextCursor.has_value());
    QVERIFY2(execSql(connection.database(), QStringLiteral(
                 "UPDATE tag SET tag_name='AliasTwelveChanged' WHERE tag_id=12"), &error),
             qPrintable(error));
    redirectContinuation.cursor = *redirectSecond.nextCursor;
    const TagRedirectPage redirectStale = repository.listRedirects(redirectContinuation, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(redirectStale.items.isEmpty());

    // Legacy v1 cursors from the previous implementation require an explicit rescan.
    const QJsonObject oldToken{
        {QStringLiteral("v"), 1},
        {QStringLiteral("k"), QStringLiteral("tags")},
        {QStringLiteral("f"), QStringLiteral("all")},
        {QStringLiteral("scope"),
         QString::fromLatin1(QCryptographicHash::hash(first.snapshotScope.toUtf8(),
                                                       QCryptographicHash::Sha256).toHex())},
        {QStringLiteral("rev"), QStringLiteral("legacy-revision")},
    };
    const QString oldSnapshot = QString::fromLatin1(
        QJsonDocument(oldToken).toJson(QJsonDocument::Compact)
            .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    const QJsonObject oldCursorObject{{QStringLiteral("last_id"), QStringLiteral("1")},
                                      {QStringLiteral("snapshot"), oldSnapshot}};
    const QString oldCursor = QString::fromLatin1(
        QJsonDocument(oldCursorObject).toJson(QJsonDocument::Compact)
            .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    TagListQuery legacy = first;
    legacy.cursor = oldCursor;
    const TagListPage legacyPage = repository.listTags(legacy, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(issue.message.contains(QStringLiteral("旧版本")) || issue.message.contains(QStringLiteral("重新扫描")));
    QVERIFY(legacyPage.items.isEmpty());

    // A cursor cannot be continued on a reopened database connection even when data is unchanged.
    const TagListPage beforeClose = repository.listTags(first, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(beforeClose.nextCursor.has_value());
    connection.close();
    SqliteConnection reopened;
    QVERIFY2(reopened.open(databasePath, false, &error), qPrintable(error));
    TagQueryRepository reopenedRepository(reopened.database());
    TagListQuery reopenedQuery = first;
    reopenedQuery.cursor = *beforeClose.nextCursor;
    const TagListPage reopenedPage = reopenedRepository.listTags(reopenedQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(reopenedPage.items.isEmpty());
}

void TagQueryTest::reopensSameConnectionObjectAndIsolatesGenerations()
{
    QTemporaryDir firstDirectory;
    QTemporaryDir secondDirectory;
    QVERIFY(firstDirectory.isValid() && secondDirectory.isValid());
    auto seedTwoRoots = [](SqliteConnection &connection, const QString &directory,
                           const QString &errorLabel) {
        QString error;
        if (!openPublicDatabase(connection, directory, &error)
            || !execSql(connection.database(),
                        QStringLiteral("INSERT INTO tag(tag_id, tag_name) VALUES(200, 'RootA'), (201, 'RootB')"),
                        &error))
            QFAIL(qPrintable(errorLabel + error));
    };
    SqliteConnection connection;
    seedTwoRoots(connection, firstDirectory.path(), QStringLiteral("seed first: "));
    const QString firstDatabase = connection.database().databaseName();
    auto queryWith = [](const QString &scope) {
        TagListQuery query;
        query.limit = 1;
        query.snapshotScope = scope;
        return query;
    };
    TagQueryRepository firstRepository(connection.database());
    TagQueryIssue issue;
    TagListQuery firstQuery = queryWith(QStringLiteral("reopen-scope"));
    const TagListPage firstPage = firstRepository.listTags(firstQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(firstPage.items.size(), 1);
    QVERIFY(firstPage.nextCursor.has_value());
    connection.close();

    // The outer connection object keeps its Qt connection name across close/reopen;
    // TEMP state is re-created instead of reusing a stale cached version nonce.
    QString error;
    QVERIFY2(connection.open(firstDatabase, false, &error), qPrintable(error));
    TagQueryRepository reopenedRepository(connection.database());
    TagListQuery reopenedQuery = queryWith(QStringLiteral("reopen-scope"));
    const TagListPage reopenedFirst = reopenedRepository.listTags(reopenedQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(reopenedFirst.items.size(), 1);
    QCOMPARE(reopenedFirst.items.first().id, qint64(200));
    QVERIFY(reopenedFirst.nextCursor.has_value());
    TagListQuery staleQuery = queryWith(QStringLiteral("reopen-scope"));
    staleQuery.cursor = *firstPage.nextCursor;
    const TagListPage stalePage = reopenedRepository.listTags(staleQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    QVERIFY(stalePage.items.isEmpty());
    TagListQuery continuation = queryWith(QStringLiteral("reopen-scope"));
    continuation.cursor = *reopenedFirst.nextCursor;
    const TagListPage secondPage = reopenedRepository.listTags(continuation, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(secondPage.items.size(), 1);
    QCOMPARE(secondPage.items.first().id, qint64(201));
    QVERIFY(!secondPage.nextCursor.has_value());
    connection.close();

    // Reopen the same wrapper on a different synthetic database: first page must
    // work, old cursors from the previous database must be explicitly stale.
    seedTwoRoots(connection, secondDirectory.path(), QStringLiteral("seed second: "));
    TagQueryRepository secondRepository(connection.database());
    TagListQuery secondQuery = queryWith(QStringLiteral("reopen-scope"));
    const TagListPage secondDatabasePage = secondRepository.listTags(secondQuery, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(secondDatabasePage.items.size(), 1);
    QVERIFY(secondDatabasePage.nextCursor.has_value());
    TagListQuery oldCursor = queryWith(QStringLiteral("reopen-scope"));
    oldCursor.cursor = *reopenedFirst.nextCursor;
    QVERIFY(!secondRepository.listTags(oldCursor, &issue).items.size());
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
    connection.close();

    QVERIFY2(connection.open(firstDatabase, false, &error), qPrintable(error));
    TagQueryRepository backRepository(connection.database());
    TagListQuery crossDatabase = queryWith(QStringLiteral("reopen-scope"));
    crossDatabase.cursor = *secondDatabasePage.nextCursor;
    QVERIFY(backRepository.listTags(crossDatabase, &issue).items.isEmpty());
    QCOMPARE(issue.code, TagQueryError::StaleSnapshot);
}

void TagQueryTest::compactAliasPreviewAndRootFilteredRedirects()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("INSERT INTO tag(tag_id, tag_name) VALUES(1, 'HugeRoot'), (2, 'OtherRoot')"),
                     &error), qPrintable(error));
    const QString aliasSql = QStringLiteral(
        "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n WHERE x < 30) "
        "INSERT INTO tag(tag_id, tag_name, redirect_tag_id, name_language) "
        "SELECT 100+x, 'Alias-'||x, 1, 'ja' FROM n");
    QVERIFY2(execSql(connection.database(), aliasSql, &error), qPrintable(error));
    QVERIFY2(execSql(connection.database(),
                     QStringLiteral("INSERT INTO tag(tag_id, tag_name, redirect_tag_id) VALUES(200, 'OtherAlias', 2)"),
                     &error), qPrintable(error));

    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;
    TagListQuery query;
    query.limit = 1;
    query.snapshotScope = QStringLiteral("alias-preview-scope");
    query.aliasPreviewLimit = 5;
    const TagListPage first = repository.listTags(query, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(first.items.size(), 1);
    QCOMPARE(first.items.first().aliasCount, qint64(30));
    QCOMPARE(first.items.first().aliases.size(), 5);
    QVERIFY(first.items.first().aliasesTruncated);
    QVERIFY(first.nextCursor.has_value());

    TagListQuery continuation = query;
    continuation.cursor = *first.nextCursor;
    const TagListPage second = repository.listTags(continuation, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(second.items.size(), 1);
    QCOMPARE(second.items.first().id, qint64(2));
    QCOMPARE(second.items.first().aliasCount, qint64(1));
    QCOMPARE(second.items.first().aliases.size(), 1);
    QVERIFY(!second.items.first().aliasesTruncated);
    QVERIFY(!second.nextCursor.has_value());

    TagListQuery zeroPreview = query;
    zeroPreview.aliasPreviewLimit = 0;
    const TagListPage zeroPage = repository.listTags(zeroPreview, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QVERIFY(zeroPage.items.first().aliases.isEmpty());
    QCOMPARE(zeroPage.items.first().aliasCount, qint64(30));
    QVERIFY(zeroPage.items.first().aliasesTruncated);
    QVERIFY(zeroPage.nextCursor.has_value());

    TagListQuery fullPreview = query;
    fullPreview.aliasPreviewLimit.reset();
    const TagListPage fullPage = repository.listTags(fullPreview, &issue);
    QCOMPARE(issue.code, TagQueryError::None);
    QCOMPARE(fullPage.items.first().aliases.size(), 30);
    QCOMPARE(fullPage.items.first().aliasCount, qint64(30));
    QVERIFY(!fullPage.items.first().aliasesTruncated);

    TagListQuery redirectQuery;
    redirectQuery.limit = 10;
    redirectQuery.rootId = 1;
    redirectQuery.snapshotScope = QStringLiteral("alias-preview-scope");
    QList<qint64> seenAliases;
    int pages = 0;
    while (true) {
        const TagRedirectPage page = repository.listRedirects(redirectQuery, &issue);
        QCOMPARE(issue.code, TagQueryError::None);
        QCOMPARE(page.total, qint64(30));
        for (const auto &item : page.items) {
            QCOMPARE(item.targetId, qint64(1));
            QVERIFY(!item.anomaly.has_value());
            seenAliases.append(item.id);
        }
        ++pages;
        if (!page.nextCursor.has_value())
            break;
        redirectQuery.cursor = *page.nextCursor;
        if (pages == 1) {
            TagListQuery otherRoot = redirectQuery;
            otherRoot.rootId = 2;
            QVERIFY(repository.listRedirects(otherRoot, &issue).items.isEmpty());
            QCOMPARE(issue.code, TagQueryError::FilterMismatch);
            otherRoot = redirectQuery;
            otherRoot.cursor = *page.nextCursor;
            otherRoot.rootId = 2;
            // Re-query with root_id=2 and the root_id=1 cursor: filter mismatch.
            redirectQuery.cursor = *page.nextCursor;
        }
    }
    QCOMPARE(pages, 3);
    QCOMPARE(seenAliases.size(), 30);
    for (int index = 0; index < seenAliases.size(); ++index)
        QCOMPARE(seenAliases.at(index), qint64(101 + index));
}

void TagQueryTest::largeSyntheticLibraryRespondsWithinBound()
{
    struct Tier
    {
        int tags;
        int works;
    };
    const QList<Tier> tiers{{500, 3000}, {5000, 30000}, {20000, 120000}};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    for (const Tier &tier : tiers) {
        for (const QString &table : {QStringLiteral("work_tag_relation"), QStringLiteral("work"),
                                     QStringLiteral("tag")})
            QVERIFY2(execSql(connection.database(),
                             QStringLiteral("DELETE FROM %1").arg(table), &error),
                     qPrintable(error));
        QVERIFY(connection.database().transaction());
        const QString tagSql = QStringLiteral(
            "WITH RECURSIVE cnt(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM cnt WHERE x < %1) "
            "INSERT INTO tag(tag_id, tag_name, name_language) "
            "SELECT 100000+x, 'SyntheticTag-'||x, 'zh_CN' FROM cnt").arg(tier.tags);
        QVERIFY2(execSql(connection.database(), tagSql, &error), qPrintable(error));
        const QString workSql = QStringLiteral(
            "WITH RECURSIVE cnt(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM cnt WHERE x < %1) "
            "INSERT INTO work(work_id, serial_number, is_deleted) "
            "SELECT x, 'SYN-'||x, CASE WHEN x % 7 = 0 THEN 1 ELSE 0 END FROM cnt").arg(tier.works);
        QVERIFY2(execSql(connection.database(), workSql, &error), qPrintable(error));
        const QString relationSql = QStringLiteral(
            "WITH RECURSIVE cnt(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM cnt WHERE x < %1) "
            "INSERT INTO work_tag_relation(work_id, tag_id) "
            "SELECT cnt.x, 100000 + ((cnt.x*3 + k.k) % %2) + 1 "
            "FROM cnt CROSS JOIN (SELECT 0 AS k UNION ALL SELECT 1 UNION ALL SELECT 2) k")
            .arg(tier.works).arg(tier.tags);
        QVERIFY2(execSql(connection.database(), relationSql, &error), qPrintable(error));
        QVERIFY(connection.database().commit());

        TagQueryMetrics metrics;
        TagQueryRepository repository(connection.database(), &metrics);
        TagQueryIssue issue;
        TagListQuery query;
        query.limit = 200;
        query.snapshotScope = QStringLiteral("large-library:scope");
        const auto matches = repository.searchTags(
            {.query = "SyntheticTag-", .snapshotScope = query.snapshotScope, .allRows = true}, &issue);
        QVERIFY2(issue.code == TagQueryError::None, qPrintable(issue.message));
        QCOMPARE(matches.items.size(), tier.tags);
        qint64 usage = 0, active = 0;
        for (const auto &item : matches.items) {
            usage += item.usageCount;
            active += item.activeCount;
        }
        QCOMPARE(usage, qint64(tier.works) * 3);
        QCOMPARE(active, qint64(tier.works - tier.works / 7) * 3);
        QString cursor;
        qint64 firstMs = -1;
        qint64 maxContinuationMs = 0;
        int pages = 0;
        QList<qint64> seenIds;
        do {
            query.cursor = cursor;
            const qint64 statsBefore = metrics.fullStatisticsQueries;
            QElapsedTimer timer;
            timer.start();
            const TagListPage page = repository.listTags(query, &issue);
            const qint64 pageMs = timer.elapsed();
            QVERIFY2(issue.code == TagQueryError::None, qPrintable(issue.message));
            QCOMPARE(page.total, qint64(tier.tags));
            QCOMPARE(metrics.fullStatisticsQueries, statsBefore);
            if (pages == 0)
                firstMs = pageMs;
            else
                maxContinuationMs = qMax(maxContinuationMs, pageMs);
            for (const auto &item : page.items)
                seenIds.append(item.id);
            cursor = page.nextCursor.value_or(QString());
            ++pages;
            if (pages >= 3)
                break;
        } while (!cursor.isEmpty());
        QCOMPARE(pages, 3);
        const int expectedItems = qMin(tier.tags, 3 * 200);
        QCOMPARE(seenIds.size(), expectedItems);
        for (int index = 0; index < seenIds.size(); ++index)
            QCOMPARE(seenIds.at(index), qint64(100000 + index + 1));
        QCOMPARE(metrics.fullStatisticsQueries, qint64(0));
        qInfo().noquote()
            << QStringLiteral("large library tier tags=%1 relations=%2 pages=3 "
                              "firstPageMs=%3 maxContinuationMs=%4 fullStatisticsQueries=%5")
                   .arg(tier.tags)
                   .arg(tier.works * 3)
                   .arg(firstMs)
                   .arg(maxContinuationMs)
                   .arg(metrics.fullStatisticsQueries);
    }
}

QTEST_GUILESS_MAIN(TagQueryTest)
#include "TagQueryTest.moc"
