#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/TagQueryRepository.h"

#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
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

class McpTagQueryTest final : public QObject
{
    Q_OBJECT

private slots:
    void emptyDatabaseReturnsEmptyPage();
    void listsTagsWithKeysetPaginationAndCounts();
    void respectsTypeFilterAndIncludeDetails();
    void detectsStaleSnapshotsAcrossScopesAndChanges();
    void reportsRedirectAnomaliesWithoutLosingRows();
    void returnsContextCountsCooccurrenceAndSamples();
    void rejectsUnknownIdsAndInvalidArguments();
    void reportsSqlFailureInsteadOfEmptyResult();
};

void McpTagQueryTest::emptyDatabaseReturnsEmptyPage()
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

void McpTagQueryTest::listsTagsWithKeysetPaginationAndCounts()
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

void McpTagQueryTest::respectsTypeFilterAndIncludeDetails()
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

void McpTagQueryTest::detectsStaleSnapshotsAcrossScopesAndChanges()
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
    tag.detail = QStringLiteral("changed-between-pages");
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

void McpTagQueryTest::reportsRedirectAnomaliesWithoutLosingRows()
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

void McpTagQueryTest::returnsContextCountsCooccurrenceAndSamples()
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

    TagContextQuery noDetails;
    noDetails.tagIds = {1};
    noDetails.snapshotScope = query.snapshotScope;
    const auto minimal = repository.getContext(noDetails, &issue);
    QVERIFY(minimal.has_value());
    QVERIFY(!minimal->constFirst().detail.has_value());
    QVERIFY(minimal->constFirst().samples.isEmpty());
}

void McpTagQueryTest::rejectsUnknownIdsAndInvalidArguments()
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

void McpTagQueryTest::reportsSqlFailureInsteadOfEmptyResult()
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

QTEST_GUILESS_MAIN(McpTagQueryTest)
#include "McpTagQueryTest.moc"
