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
    void detectsPerTagActiveCountChangesAndLargeIds();
    void reportsRedirectAnomaliesWithoutLosingRows();
    void returnsContextCountsCooccurrenceAndSamples();
    void sharesSampleBudgetAcrossAllTags();
    void rejectsCursorWhenTypeFilterChanges();
    void rejectsUnknownIdsAndInvalidArguments();
    void reportsSqlFailureInsteadOfEmptyResult();
    void largeSyntheticLibraryRespondsWithinBound();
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

void McpTagQueryTest::detectsPerTagActiveCountChangesAndLargeIds()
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
    QVERIFY(second.samples.isEmpty());

    TagContextQuery noDetails;
    noDetails.tagIds = {1};
    noDetails.snapshotScope = query.snapshotScope;
    const auto minimal = repository.getContext(noDetails, &issue);
    QVERIFY(minimal.has_value());
    QVERIFY(!minimal->constFirst().detail.has_value());
    QVERIFY(minimal->constFirst().samples.isEmpty());
}

void McpTagQueryTest::sharesSampleBudgetAcrossAllTags()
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

void McpTagQueryTest::rejectsCursorWhenTypeFilterChanges()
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

void McpTagQueryTest::largeSyntheticLibraryRespondsWithinBound()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QString error;
    QVERIFY2(openPublicDatabase(connection, directory.path(), &error), qPrintable(error));
    QVERIFY(connection.database().transaction());
    QSqlQuery tagInsert(connection.database());
    QVERIFY(tagInsert.prepare(QStringLiteral(
        "INSERT INTO tag(tag_id, tag_name, name_language) VALUES(?, ?, 'zh_CN')")));
    for (int index = 1; index <= 500; ++index) {
        tagInsert.bindValue(0, index);
        tagInsert.bindValue(1, QStringLiteral("SyntheticTag-%1").arg(index));
        QVERIFY2(tagInsert.exec(), qPrintable(tagInsert.lastError().text()));
    }
    QSqlQuery workInsert(connection.database());
    QVERIFY(workInsert.prepare(QStringLiteral(
        "INSERT INTO work(work_id, serial_number, is_deleted) VALUES(?, ?, ?)")));
    QSqlQuery relationInsert(connection.database());
    QVERIFY(relationInsert.prepare(QStringLiteral(
        "INSERT INTO work_tag_relation(work_id, tag_id) VALUES(?, ?)")));
    for (int workId = 1; workId <= 3000; ++workId) {
        workInsert.bindValue(0, workId);
        workInsert.bindValue(1, QStringLiteral("SYN-%1").arg(workId));
        workInsert.bindValue(2, workId % 7 == 0 ? 1 : 0);
        QVERIFY2(workInsert.exec(), qPrintable(workInsert.lastError().text()));
        for (int offset = 0; offset < 3; ++offset) {
            relationInsert.bindValue(0, workId);
            relationInsert.bindValue(1, ((workId + offset) % 500) + 1);
            QVERIFY2(relationInsert.exec(), qPrintable(relationInsert.lastError().text()));
        }
    }
    QVERIFY(connection.database().commit());

    TagQueryRepository repository(connection.database());
    TagQueryIssue issue;
    TagListQuery query;
    query.limit = 200;
    query.snapshotScope = QStringLiteral("large-library:scope");
    QString cursor;
    int seen = 0;
    qint64 totalMs = 0;
    QElapsedTimer timer;
    do {
        query.cursor = cursor;
        timer.start();
        const TagListPage page = repository.listTags(query, &issue);
        const qint64 pageMs = timer.elapsed();
        totalMs += pageMs;
        QVERIFY2(issue.code == TagQueryError::None, qPrintable(issue.message));
        QCOMPARE(page.total, qint64(500));
        seen += page.items.size();
        cursor = page.nextCursor.value_or(QString());
        QVERIFY2(pageMs < 5000, qPrintable(QStringLiteral("page took %1 ms").arg(pageMs)));
    } while (!cursor.isEmpty());
    QCOMPARE(seen, 500);
    QVERIFY2(totalMs < 5000, qPrintable(QStringLiteral("all pages took %1 ms").arg(totalMs)));
    qInfo().noquote() << QStringLiteral("large synthetic library scan: 500 tags / 3000 works / 9000 relations, totalMs=%1")
        .arg(totalMs);
}

QTEST_GUILESS_MAIN(McpTagQueryTest)
#include "McpTagQueryTest.moc"
