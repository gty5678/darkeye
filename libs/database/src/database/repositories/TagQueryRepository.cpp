#include "database/repositories/TagQueryRepository.h"

#include "database/Transaction.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QUuid>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace
{

constexpr int defaultLimit = 100;
constexpr int maximumLimit = 200;
constexpr int maximumCooccurrenceTags = 15;

void setIssue(darkeye::TagQueryIssue *issue, darkeye::TagQueryError code, const QString &message)
{
    if (issue != nullptr)
        *issue = {code, message};
}

bool sqlFailed(const QSqlQuery &query, darkeye::TagQueryIssue *issue, const QString &context)
{
    const QSqlError error = query.lastError();
    if (!error.isValid())
        return false;
    setIssue(issue, darkeye::TagQueryError::SqlFailure,
             QStringLiteral("%1：%2").arg(context, error.text()));
    return true;
}

void appendHashValue(QCryptographicHash &hash, const QVariant &value)
{
    if (value.isNull()) {
        hash.addData(QByteArrayLiteral("N|"));
        return;
    }
    const QByteArray encoded = value.toString().toUtf8();
    hash.addData(QByteArray::number(encoded.size()));
    hash.addData(QByteArrayLiteral(":"));
    hash.addData(encoded);
    hash.addData(QByteArrayLiteral("|"));
}

QString base64Url(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding
                                               | QByteArray::OmitTrailingEquals));
}

std::optional<QByteArray> fromBase64Url(const QString &text)
{
    if (text.isEmpty())
        return std::nullopt;
    const QByteArray decoded = QByteArray::fromBase64(
        text.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
    if (decoded.isEmpty())
        return std::nullopt;
    // Reject non-canonical encodings that still happen to contain a valid URL alphabet.
    if (base64Url(decoded) != text)
        return std::nullopt;
    return decoded;
}

QString typeFilterClause(const darkeye::TagListQuery &query, const QString &alias)
{
    if (!query.hasTypeFilter)
        return {};
    if (query.typeId.has_value())
        return QStringLiteral(" AND %1.tag_type_id=?").arg(alias);
    return QStringLiteral(" AND %1.tag_type_id IS NULL").arg(alias);
}

QString normalizedTypeFilter(const darkeye::TagListQuery &query)
{
    if (!query.hasTypeFilter)
        return QStringLiteral("all");
    if (!query.typeId.has_value())
        return QStringLiteral("null");
    return QStringLiteral("id:") + QString::number(*query.typeId);
}

bool runHashQuery(QSqlQuery &query, int columns, const QString &context,
                  QCryptographicHash &hash, darkeye::TagQueryIssue *issue)
{
    if (!query.exec()) {
        sqlFailed(query, issue, context);
        return false;
    }
    while (query.next()) {
        for (int column = 0; column < columns; ++column)
            appendHashValue(hash, query.value(column));
    }
    return !sqlFailed(query, issue, context);
}

// The revision is derived only from fields that can affect the requested
// result: root/alias metadata relevant to the selected type filter and the
// per-tag usage/active counts. COUNT(DISTINCT ...) never sums IDs, so valid
// 64-bit IDs cannot overflow, and per-tag active counts detect works moving
// between recycle-bin states even when global totals stay unchanged.
QString revisionHash(QSqlDatabase database, const QString &kind, const darkeye::TagListQuery &query,
                     darkeye::TagQueryIssue *issue)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);

    if (kind == QStringLiteral("redirects")) {
        QSqlQuery redirectMap(database);
        redirectMap.prepare(QStringLiteral(
            "SELECT tag_id, redirect_tag_id FROM tag ORDER BY tag_id ASC"));
        if (!runHashQuery(redirectMap, 2, QStringLiteral("读取重定向快照失败"), hash, issue))
            return {};
        QSqlQuery aliases(database);
        aliases.prepare(QStringLiteral(
            "SELECT tag_id, tag_name, name_language, redirect_tag_id FROM tag "
            "WHERE redirect_tag_id IS NOT NULL ORDER BY tag_id ASC"));
        if (!runHashQuery(aliases, 4, QStringLiteral("读取重定向快照失败"), hash, issue))
            return {};
        return QString::fromLatin1(hash.result().toHex());
    }

    const QString filterSql = typeFilterClause(query, QStringLiteral("root"));
    const bool bindTypeId = query.hasTypeFilter && query.typeId.has_value();
    const QString detailExpression = query.includeDetails
        ? QStringLiteral("CASE WHEN t.redirect_tag_id IS NULL THEN t.detail ELSE NULL END")
        : QStringLiteral("NULL");

    QSqlQuery tagRows(database);
    tagRows.prepare(QStringLiteral(
        "WITH selected AS (SELECT tag_id FROM tag root "
        "WHERE root.redirect_tag_id IS NULL%1) "
        "SELECT t.tag_id, t.tag_name, t.name_language, t.tag_type_id, "
        "CASE WHEN t.redirect_tag_id IS NULL THEN tt.tag_type_name END, "
        "%2, t.redirect_tag_id "
        "FROM tag t LEFT JOIN tag_type tt ON tt.tag_type_id=t.tag_type_id "
        "WHERE (t.redirect_tag_id IS NULL AND t.tag_id IN (SELECT tag_id FROM selected)) "
        "OR t.redirect_tag_id IN (SELECT tag_id FROM selected) "
        "ORDER BY t.tag_id ASC").arg(filterSql, detailExpression));
    if (bindTypeId)
        tagRows.addBindValue(*query.typeId);
    if (!runHashQuery(tagRows, 7, QStringLiteral("读取标签快照失败"), hash, issue))
        return {};

    QSqlQuery counts(database);
    counts.prepare(QStringLiteral(
        "WITH selected AS (SELECT tag_id FROM tag root "
        "WHERE root.redirect_tag_id IS NULL%1) "
        "SELECT t.tag_id, COUNT(DISTINCT r.work_id), "
        "COUNT(DISTINCT CASE WHEN COALESCE(w.is_deleted, 0)=0 THEN r.work_id END) "
        "FROM tag t JOIN selected s ON s.tag_id=t.tag_id "
        "LEFT JOIN work_tag_relation r ON r.tag_id=t.tag_id "
        "LEFT JOIN work w ON w.work_id=r.work_id "
        "GROUP BY t.tag_id ORDER BY t.tag_id ASC").arg(filterSql));
    if (bindTypeId)
        counts.addBindValue(*query.typeId);
    if (!runHashQuery(counts, 3, QStringLiteral("读取标签关系统计失败"), hash, issue))
        return {};

    return QString::fromLatin1(hash.result().toHex());
}

struct VersionLayerState final
{
    QString nonce;
    bool supported = false;
};

QMutex &versionLayerMutex()
{
    static QMutex mutex;
    return mutex;
}

QHash<QString, VersionLayerState> &versionLayers()
{
    static QHash<QString, VersionLayerState> states;
    return states;
}

VersionLayerState ensureVersionLayer(QSqlDatabase database)
{
    const QString key = database.connectionName();
    QMutexLocker locker(&versionLayerMutex());
    auto &states = versionLayers();
    const auto existing = states.constFind(key);
    if (existing != states.cend()) {
        // The connection name is reused across close/reopen by SqliteConnection,
        // while TEMP tables and triggers vanish with the physical connection.
        // Verify the TEMP state row still exists with the cached nonce before
        // trusting the cached version layer for this connection name.
        if (database.isValid() && database.isOpen()) {
            QSqlQuery verify(database);
            if (verify.exec(QStringLiteral(
                    "SELECT nonce FROM darkeye_query_change_state WHERE id=1"))
                && verify.next()
                && verify.value(0).toString() == existing->nonce)
            {
                return existing.value();
            }
        }
        states.remove(key);
    }

    VersionLayerState state;
    state.nonce = QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = true;
    QSqlQuery setup(database);
    if (!setup.exec(QStringLiteral(
            "CREATE TEMP TABLE IF NOT EXISTS darkeye_query_change_state("
            "id INTEGER PRIMARY KEY CHECK(id=1), nonce TEXT NOT NULL, "
            "tag_epoch INTEGER NOT NULL DEFAULT 0, redirect_epoch INTEGER NOT NULL DEFAULT 0)")))
        ok = false;
    if (ok) {
        QSqlQuery insert(database);
        insert.prepare(QStringLiteral(
            "INSERT OR IGNORE INTO darkeye_query_change_state(id, nonce, tag_epoch, redirect_epoch) "
            "VALUES(1, ?, 0, 0)"));
        insert.addBindValue(state.nonce);
        ok = insert.exec();
    }
    const QString bumpBoth = QStringLiteral(
        "UPDATE darkeye_query_change_state SET tag_epoch=tag_epoch+1, redirect_epoch=redirect_epoch+1 WHERE id=1;");
    const QString bumpTags = QStringLiteral(
        "UPDATE darkeye_query_change_state SET tag_epoch=tag_epoch+1 WHERE id=1;");
    const QStringList triggers{
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_tag_ai AFTER INSERT ON tag "
                       "BEGIN %1 END").arg(bumpBoth),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_tag_au AFTER UPDATE OF "
                       "tag_id, tag_name, name_language, tag_type_id, detail, redirect_tag_id ON tag "
                       "BEGIN %1 END").arg(bumpBoth),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_tag_ad AFTER DELETE ON tag "
                       "BEGIN %1 END").arg(bumpBoth),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_tag_type_ai AFTER INSERT ON tag_type "
                       "BEGIN %1 END").arg(bumpTags),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_tag_type_au AFTER UPDATE OF "
                       "tag_type_id, tag_type_name ON tag_type BEGIN %1 END").arg(bumpTags),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_tag_type_ad AFTER DELETE ON tag_type "
                       "BEGIN %1 END").arg(bumpTags),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_relation_ai AFTER INSERT ON work_tag_relation "
                       "BEGIN %1 END").arg(bumpTags),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_relation_au AFTER UPDATE OF "
                       "work_id, tag_id ON work_tag_relation BEGIN %1 END").arg(bumpTags),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_relation_ad AFTER DELETE ON work_tag_relation "
                       "BEGIN %1 END").arg(bumpTags),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_work_ai AFTER INSERT ON work "
                       "BEGIN %1 END").arg(bumpTags),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_work_au AFTER UPDATE OF "
                       "work_id, is_deleted ON work BEGIN %1 END").arg(bumpTags),
        QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS darkeye_query_work_ad AFTER DELETE ON work "
                       "BEGIN %1 END").arg(bumpTags),
    };
    for (const QString &triggerSql : triggers) {
        if (!ok)
            break;
        QSqlQuery trigger(database);
        ok = trigger.exec(triggerSql);
    }
    state.supported = ok;
    states.insert(key, state);
    return state;
}

QString currentVersion(QSqlDatabase database, const VersionLayerState &layer, const QString &kind,
                       const darkeye::TagListQuery &query, darkeye::TagQueryIssue *issue,
                       darkeye::TagQueryMetrics *metrics)
{
    if (!layer.supported) {
        if (metrics != nullptr)
            ++metrics->fullStatisticsQueries;
        const QString full = revisionHash(database, kind, query, issue);
        if (full.isEmpty())
            return {};
        return layer.nonce + u':' + full;
    }

    // Pin the deferred read transaction to the main database before reading the
    // external-commit counter and the in-connection trigger epochs.
    QSqlQuery pin(database);
    if (!pin.exec(QStringLiteral("SELECT tag_id FROM tag LIMIT 1"))
        && !sqlFailed(pin, issue, QStringLiteral("读取标签版本失败")))
    {
        setIssue(issue, darkeye::TagQueryError::SqlFailure, QStringLiteral("读取标签版本失败"));
        return {};
    }
    if (sqlFailed(pin, issue, QStringLiteral("读取标签版本失败")))
        return {};

    const auto dataVersion = darkeye::TagQueryRepository(database).dataVersion(issue);
    if (!dataVersion)
        return {};

    QSqlQuery stateQuery(database);
    stateQuery.prepare(QStringLiteral(
        "SELECT nonce, tag_epoch, redirect_epoch FROM darkeye_query_change_state WHERE id=1"));
    if (!stateQuery.exec() || !stateQuery.next()) {
        if (!sqlFailed(stateQuery, issue, QStringLiteral("读取标签变更版本失败")))
            setIssue(issue, darkeye::TagQueryError::SqlFailure,
                     QStringLiteral("读取标签变更版本失败：查询没有返回结果"));
        return {};
    }
    if (sqlFailed(stateQuery, issue, QStringLiteral("读取标签变更版本失败")))
        return {};
    const QString nonce = stateQuery.value(0).toString();
    const qint64 epoch = kind == QStringLiteral("redirects") ? stateQuery.value(2).toLongLong()
                                                            : stateQuery.value(1).toLongLong();
    return nonce + u':' + QString::number(epoch) + u':' + QString::number(*dataVersion);
}

QString scopeHash(const QString &scope)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(scope.toUtf8(), QCryptographicHash::Sha256).toHex());
}

struct CursorState
{
    QString snapshotToken;
    QString previousToken;
    qint64 lastId = 0;
};

std::optional<CursorState> parseCursor(const QString &cursor, darkeye::TagQueryIssue *issue)
{
    const auto bytes = fromBase64Url(cursor);
    if (!bytes.has_value()) {
        setIssue(issue, darkeye::TagQueryError::InvalidCursor, QStringLiteral("分页游标格式无效"));
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(*bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setIssue(issue, darkeye::TagQueryError::InvalidCursor, QStringLiteral("分页游标 JSON 无效"));
        return std::nullopt;
    }
    const QJsonObject object = document.object();
    const QJsonValue lastIdValue = object.value(QStringLiteral("last_id"));
    const QJsonValue snapshotValue = object.value(QStringLiteral("snapshot"));
    if (!lastIdValue.isString() || !snapshotValue.isString()
        || object.size() != 2)
    {
        setIssue(issue, darkeye::TagQueryError::InvalidCursor, QStringLiteral("分页游标字段无效"));
        return std::nullopt;
    }
    bool ok = false;
    const qint64 lastId = lastIdValue.toString().toLongLong(&ok);
    if (!ok || lastId <= 0) {
        setIssue(issue, darkeye::TagQueryError::InvalidCursor, QStringLiteral("分页游标 ID 无效"));
        return std::nullopt;
    }
    return CursorState{snapshotValue.toString(), {}, lastId};
}

QString makeCursor(const QString &snapshotToken, qint64 lastId)
{
    const QJsonObject object{{QStringLiteral("last_id"), QString::number(lastId)},
                             {QStringLiteral("snapshot"), snapshotToken}};
    return base64Url(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

struct ParsedSnapshotToken final
{
    QString scopeHash;
    QString version;
    qint64 total = 0;
};

bool parseSnapshotToken(const QString &token, const QString &kind, const QString &filter,
                        darkeye::TagQueryIssue *issue, ParsedSnapshotToken *parsed)
{
    const auto bytes = fromBase64Url(token);
    if (!bytes.has_value()) {
        setIssue(issue, darkeye::TagQueryError::StaleSnapshot, QStringLiteral("快照令牌无效，请重新扫描"));
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(*bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setIssue(issue, darkeye::TagQueryError::StaleSnapshot,
                 QStringLiteral("快照令牌 JSON 无效，请重新扫描"));
        return false;
    }
    const QJsonObject object = document.object();
    const int tokenVersion = object.value(QStringLiteral("v")).toInt(-1);
    if (tokenVersion == 1) {
        setIssue(issue, darkeye::TagQueryError::StaleSnapshot,
                 QStringLiteral("旧版本分页游标已失效，请重新扫描"));
        return false;
    }
    if (tokenVersion != 2
        || !object.value(QStringLiteral("k")).isString()
        || !object.value(QStringLiteral("f")).isString()
        || !object.value(QStringLiteral("scope")).isString()
        || !object.value(QStringLiteral("ver")).isString()
        || !object.value(QStringLiteral("total")).isDouble())
    {
        setIssue(issue, darkeye::TagQueryError::StaleSnapshot,
                 QStringLiteral("快照令牌版本无效，请重新扫描"));
        return false;
    }
    if (object.value(QStringLiteral("k")).toString() != kind) {
        setIssue(issue, darkeye::TagQueryError::InvalidCursor, QStringLiteral("游标不属于该查询"));
        return false;
    }
    if (object.value(QStringLiteral("f")).toString() != filter) {
        setIssue(issue, darkeye::TagQueryError::FilterMismatch,
                 QStringLiteral("分页游标与当前筛选条件不一致，请重新查询"));
        return false;
    }
    const double totalValue = object.value(QStringLiteral("total")).toDouble(-1);
    if (totalValue < 0 || totalValue != double(qint64(totalValue))) {
        setIssue(issue, darkeye::TagQueryError::StaleSnapshot,
                 QStringLiteral("快照令牌总数无效，请重新扫描"));
        return false;
    }
    parsed->scopeHash = object.value(QStringLiteral("scope")).toString();
    parsed->version = object.value(QStringLiteral("ver")).toString();
    parsed->total = qint64(totalValue);
    return true;
}

bool validateSnapshotBinding(const ParsedSnapshotToken &snapshot, const QString &scope,
                             const QString &version, darkeye::TagQueryIssue *issue)
{
    if (snapshot.scopeHash != scopeHash(scope) || snapshot.version != version) {
        setIssue(issue, darkeye::TagQueryError::StaleSnapshot,
                 QStringLiteral("数据库或扫描快照已变化，请重新扫描"));
        return false;
    }
    return true;
}

QString makeSnapshotToken(const QString &kind, const QString &filter, const QString &scope,
                          const QString &version, qint64 total)
{
    const QJsonObject object{{QStringLiteral("v"), 2},
                             {QStringLiteral("k"), kind},
                             {QStringLiteral("f"), filter},
                             {QStringLiteral("scope"), scopeHash(scope)},
                             {QStringLiteral("ver"), version},
                             {QStringLiteral("total"), double(total)}};
    return base64Url(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

std::optional<QString> optionalString(const QVariant &value)
{
    if (value.isNull())
        return std::nullopt;
    return value.toString();
}

std::optional<qint64> optionalId(const QVariant &value)
{
    if (value.isNull())
        return std::nullopt;
    return value.toLongLong();
}

bool loadAliases(QSqlDatabase database, const QList<qint64> &tagIds,
                 QHash<qint64, QList<darkeye::TagAliasInfo>> &aliases,
                 darkeye::TagQueryIssue *issue,
                 const std::optional<int> &previewLimit = std::nullopt,
                 QHash<qint64, qint64> *aliasCounts = nullptr)
{
    if (tagIds.isEmpty())
        return true;
    QStringList placeholders;
    placeholders.fill(QStringLiteral("?"), tagIds.size());
    const QString inClause = placeholders.join(u',');

    if (previewLimit.has_value()) {
        if (aliasCounts != nullptr) {
            QSqlQuery countQuery(database);
            countQuery.prepare(QStringLiteral(
                                   "SELECT redirect_tag_id, COUNT(*) FROM tag "
                                   "WHERE redirect_tag_id IN (%1) GROUP BY redirect_tag_id")
                                   .arg(inClause));
            for (qint64 id : tagIds)
                countQuery.addBindValue(id);
            if (!countQuery.exec()) {
                sqlFailed(countQuery, issue, QStringLiteral("统计标签别名失败"));
                return false;
            }
            while (countQuery.next())
                aliasCounts->insert(countQuery.value(0).toLongLong(), countQuery.value(1).toLongLong());
            if (sqlFailed(countQuery, issue, QStringLiteral("统计标签别名失败")))
                return false;
        }
        if (*previewLimit <= 0)
            return true;
        QSqlQuery query(database);
        query.prepare(QStringLiteral(
                          "SELECT tag_id, redirect_tag_id, tag_name, name_language FROM ("
                          "SELECT tag_id, redirect_tag_id, tag_name, name_language, "
                          "ROW_NUMBER() OVER (PARTITION BY redirect_tag_id ORDER BY tag_id ASC) AS rn "
                          "FROM tag WHERE redirect_tag_id IN (%1)) WHERE rn <= ? "
                          "ORDER BY redirect_tag_id ASC, tag_id ASC")
                          .arg(inClause));
        for (qint64 id : tagIds)
            query.addBindValue(id);
        query.addBindValue(*previewLimit);
        if (!query.exec()) {
            sqlFailed(query, issue, QStringLiteral("读取标签别名预览失败"));
            return false;
        }
        while (query.next()) {
            darkeye::TagAliasInfo alias;
            alias.id = query.value(0).toLongLong();
            aliases[query.value(1).toLongLong()].append(
                {alias.id, query.value(2).toString(), optionalString(query.value(3))});
        }
        if (sqlFailed(query, issue, QStringLiteral("读取标签别名预览失败")))
            return false;
        return true;
    }

    QSqlQuery query(database);
    query.prepare(QStringLiteral(
                      "SELECT tag_id, redirect_tag_id, tag_name, name_language FROM tag "
                      "WHERE redirect_tag_id IN (%1) ORDER BY tag_id ASC")
                      .arg(inClause));
    for (qint64 id : tagIds)
        query.addBindValue(id);
    if (!query.exec()) {
        sqlFailed(query, issue, QStringLiteral("读取标签别名失败"));
        return false;
    }
    while (query.next()) {
        darkeye::TagAliasInfo alias;
        alias.id = query.value(0).toLongLong();
        const qint64 target = query.value(1).toLongLong();
        aliases[target].append(
            {alias.id, query.value(2).toString(), optionalString(query.value(3))});
        if (aliasCounts != nullptr)
            (*aliasCounts)[target] += 1;
    }
    if (sqlFailed(query, issue, QStringLiteral("读取标签别名失败")))
        return false;
    return true;
}

struct RawTagRow
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
    std::optional<qint64> typeId;
    std::optional<QString> typeName;
    std::optional<QString> detail;
    qint64 usageCount = 0;
    qint64 activeCount = 0;
};

bool loadTagRows(QSqlDatabase database, const QList<qint64> &ids,
                 QList<RawTagRow> *rows, darkeye::TagQueryIssue *issue)
{
    if (ids.isEmpty())
        return true;
    QStringList placeholders;
    placeholders.fill(QStringLiteral("?"), ids.size());
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
                      "SELECT t.tag_id, t.tag_name, t.name_language, t.tag_type_id, "
                      "tt.tag_type_name, t.detail, "
                      "(SELECT COUNT(DISTINCT r.work_id) FROM work_tag_relation r "
                      " WHERE r.tag_id=t.tag_id), "
                      "(SELECT COUNT(DISTINCT r.work_id) FROM work_tag_relation r "
                      " JOIN work w ON w.work_id=r.work_id "
                      " WHERE r.tag_id=t.tag_id AND COALESCE(w.is_deleted, 0)=0) "
                      "FROM tag t LEFT JOIN tag_type tt ON tt.tag_type_id=t.tag_type_id "
                      "WHERE t.tag_id IN (%1) AND t.redirect_tag_id IS NULL")
                      .arg(placeholders.join(u',')));
    for (qint64 id : ids)
        query.addBindValue(id);
    if (!query.exec()) {
        sqlFailed(query, issue, QStringLiteral("读取标签信息失败"));
        return false;
    }
    while (query.next()) {
        RawTagRow row;
        row.id = query.value(0).toLongLong();
        row.name = query.value(1).toString();
        row.language = optionalString(query.value(2));
        row.typeId = optionalId(query.value(3));
        row.typeName = optionalString(query.value(4));
        row.detail = optionalString(query.value(5));
        row.usageCount = query.value(6).toLongLong();
        row.activeCount = query.value(7).toLongLong();
        rows->append(row);
    }
    if (sqlFailed(query, issue, QStringLiteral("读取标签信息失败")))
        return false;
    return true;
}

std::optional<QString> redirectAnomaly(qint64 id, qint64 directTarget,
                                       const QHash<qint64, std::optional<qint64>> &redirects)
{
    if (!redirects.contains(directTarget))
        return QStringLiteral("orphan");
    if (directTarget == id)
        return QStringLiteral("self_cycle");
    if (!redirects.value(directTarget).has_value())
        return std::nullopt;

    QSet<qint64> visited;
    visited.insert(id);
    qint64 current = directTarget;
    while (true) {
        if (!redirects.contains(current))
            return QStringLiteral("orphan");
        if (visited.contains(current))
            return QStringLiteral("cycle");
        visited.insert(current);
        const auto next = redirects.value(current);
        if (!next.has_value())
            return QStringLiteral("chain");
        current = *next;
    }
}

bool loadRedirectTargets(QSqlDatabase database, const QList<qint64> &directTargets,
                         QHash<qint64, std::optional<qint64>> &redirects,
                         darkeye::TagQueryIssue *issue)
{
    QList<qint64> frontier = directTargets;
    QSet<qint64> loaded;
    while (!frontier.isEmpty()) {
        QStringList placeholders;
        placeholders.fill(QStringLiteral("?"), frontier.size());
        QSqlQuery query(database);
        query.prepare(QStringLiteral(
                          "SELECT tag_id, redirect_tag_id FROM tag WHERE tag_id IN (%1)")
                          .arg(placeholders.join(u',')));
        for (qint64 id : frontier)
            query.addBindValue(id);
        if (!query.exec()) {
            sqlFailed(query, issue, QStringLiteral("读取标签重定向关系失败"));
            return false;
        }
        QList<qint64> next;
        while (query.next()) {
            const qint64 id = query.value(0).toLongLong();
            const auto redirect = optionalId(query.value(1));
            redirects.insert(id, redirect);
            loaded.insert(id);
            if (redirect.has_value() && !loaded.contains(*redirect) && !next.contains(*redirect))
                next.append(*redirect);
        }
        if (sqlFailed(query, issue, QStringLiteral("读取标签重定向关系失败")))
            return false;
        frontier = next;
    }
    return true;
}

} // namespace

namespace darkeye
{

bool isProtectedTagId(qint64 tagId) noexcept
{
    return tagId == 1 || tagId == 2 || tagId == 3;
}

TagQueryRepository::TagQueryRepository(QSqlDatabase database, TagQueryMetrics *metrics)
    : m_database(std::move(database)), m_metrics(metrics)
{
}

std::optional<qint64> TagQueryRepository::dataVersion(TagQueryIssue *issue) const
{
    if (issue)
        *issue = {};
    if (!m_database.isOpen()) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("数据库未打开"));
        return {};
    }
    QSqlQuery dataVersionQuery(m_database);
    if (!dataVersionQuery.exec(QStringLiteral("PRAGMA data_version"))
        || !dataVersionQuery.next())
    {
        if (!sqlFailed(dataVersionQuery, issue, QStringLiteral("读取数据库版本失败")))
            setIssue(issue, darkeye::TagQueryError::SqlFailure,
                     QStringLiteral("读取数据库版本失败：查询没有返回结果"));
        return {};
    }
    return dataVersionQuery.value(0).toLongLong();
}

TagListPage TagQueryRepository::listTags(const TagListQuery &query, TagQueryIssue *issue) const
{
    if (issue != nullptr)
        *issue = {};
    const int limit = query.limit <= 0 ? defaultLimit : query.limit;
    if (limit > maximumLimit) {
        setIssue(issue, TagQueryError::InvalidArgument,
                 QStringLiteral("limit 不能超过 %1").arg(maximumLimit));
        return {};
    }
    if (query.hasTypeFilter && query.typeId.has_value() && *query.typeId <= 0) {
        setIssue(issue, TagQueryError::InvalidArgument, QStringLiteral("type_id 无效"));
        return {};
    }
    if (query.aliasPreviewLimit.has_value()
        && (*query.aliasPreviewLimit < 0 || *query.aliasPreviewLimit > 50))
    {
        setIssue(issue, TagQueryError::InvalidArgument,
                 QStringLiteral("alias_preview_limit 必须在 0 到 50 之间"));
        return {};
    }
    if (!query.allRows && query.snapshotScope.trimmed().isEmpty()) {
        setIssue(issue, TagQueryError::InvalidArgument, QStringLiteral("缺少快照作用域"));
        return {};
    }

    const auto layer = query.allRows ? VersionLayerState{} : ensureVersionLayer(m_database);
    Transaction transaction(m_database, Transaction::Mode::Deferred);
    if (!transaction.isActive(issue == nullptr ? nullptr : &issue->message)) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("无法开始只读标签查询事务"));
        return {};
    }

    std::optional<CursorState> cursor;
    if (!query.allRows && !query.cursor.isEmpty()) {
        cursor = parseCursor(query.cursor, issue);
        if (!cursor.has_value())
            return {};
    }

    const QString filter = normalizedTypeFilter(query);
    ParsedSnapshotToken snapshot;
    if (cursor.has_value()) {
        if (!parseSnapshotToken(cursor->snapshotToken, QStringLiteral("tags"), filter, issue,
                                &snapshot))
            return {};
    }
    const QString version = query.allRows ? QString()
        : currentVersion(m_database, layer, QStringLiteral("tags"), query, issue, m_metrics);
    if (!query.allRows && version.isEmpty())
        return {};

    const QString typeClause = typeFilterClause(query, QStringLiteral("t"));
    QString snapshotToken;
    qint64 afterId = 0;
    qint64 total = 0;
    if (cursor.has_value()) {
        if (!validateSnapshotBinding(snapshot, query.snapshotScope, version, issue))
            return {};
        snapshotToken = cursor->snapshotToken;
        afterId = cursor->lastId;
        total = snapshot.total;
    } else if (!query.allRows) {
        QSqlQuery countQuery(m_database);
        if (!countQuery.prepare(QStringLiteral(
                "SELECT COUNT(*) FROM tag t WHERE t.redirect_tag_id IS NULL%1").arg(typeClause)))
        {
            if (!sqlFailed(countQuery, issue, QStringLiteral("统计标签总数失败")))
                setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("统计标签总数失败"));
            return {};
        }
        if (query.hasTypeFilter && query.typeId.has_value())
            countQuery.addBindValue(*query.typeId);
        if (!countQuery.exec() || !countQuery.next()) {
            if (!sqlFailed(countQuery, issue, QStringLiteral("统计标签总数失败")))
                setIssue(issue, TagQueryError::SqlFailure,
                         QStringLiteral("统计标签总数失败：无返回结果"));
            return {};
        }
        total = countQuery.value(0).toLongLong();
        snapshotToken = makeSnapshotToken(QStringLiteral("tags"), filter, query.snapshotScope,
                                          version, total);
    }

    QString pageSql = QStringLiteral(
        "WITH page AS (SELECT t.tag_id, t.tag_name, t.name_language, t.tag_type_id, "
        "tt.tag_type_name, t.detail "
        "FROM tag t LEFT JOIN tag_type tt ON tt.tag_type_id=t.tag_type_id "
        "WHERE t.redirect_tag_id IS NULL%1").arg(typeClause);
    if (afterId > 0)
        pageSql += QStringLiteral(" AND t.tag_id>?");
    pageSql += QStringLiteral(
        " ORDER BY t.tag_id ASC LIMIT ?), "
        "counts AS (SELECT r.tag_id, COUNT(DISTINCT r.work_id) AS usage_count, "
        "COUNT(DISTINCT CASE WHEN COALESCE(w.is_deleted, 0)=0 THEN r.work_id END) AS active_count "
        "FROM work_tag_relation r LEFT JOIN work w ON w.work_id=r.work_id "
        "WHERE r.tag_id IN (SELECT tag_id FROM page) GROUP BY r.tag_id) "
        "SELECT p.tag_id, p.tag_name, p.name_language, p.tag_type_id, p.tag_type_name, p.detail, "
        "COALESCE(c.usage_count, 0), COALESCE(c.active_count, 0) "
        "FROM page p LEFT JOIN counts c ON c.tag_id=p.tag_id ORDER BY p.tag_id ASC");

    QSqlQuery pageQuery(m_database);
    if (!pageQuery.prepare(pageSql)) {
        if (!sqlFailed(pageQuery, issue, QStringLiteral("读取标签列表失败")))
            setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("读取标签列表失败"));
        return {};
    }
    int bindIndex = 0;
    if (query.hasTypeFilter && query.typeId.has_value())
        pageQuery.bindValue(bindIndex++, *query.typeId);
    if (afterId > 0)
        pageQuery.bindValue(bindIndex++, afterId);
    pageQuery.bindValue(bindIndex, query.allRows ? -1 : limit + 1);
    if (!pageQuery.exec()) {
        sqlFailed(pageQuery, issue, QStringLiteral("读取标签列表失败"));
        return {};
    }

    QList<RawTagRow> rows;
    bool hasMore = false;
    while (pageQuery.next()) {
        if (!query.allRows && rows.size() >= limit) {
            hasMore = true;
            break;
        }
        RawTagRow row;
        row.id = pageQuery.value(0).toLongLong();
        row.name = pageQuery.value(1).toString();
        row.language = optionalString(pageQuery.value(2));
        row.typeId = optionalId(pageQuery.value(3));
        row.typeName = optionalString(pageQuery.value(4));
        row.detail = optionalString(pageQuery.value(5));
        row.usageCount = pageQuery.value(6).toLongLong();
        row.activeCount = pageQuery.value(7).toLongLong();
        rows.append(row);
    }
    if (sqlFailed(pageQuery, issue, QStringLiteral("读取标签列表失败")))
        return {};

    QList<qint64> ids;
    ids.reserve(rows.size());
    for (const auto &row : rows)
        ids.append(row.id);
    QHash<qint64, QList<TagAliasInfo>> aliases;
    QHash<qint64, qint64> aliasCounts;
    if (query.allRows) {
        // Avoid one SQL parameter per root in large libraries.
        QSqlQuery counts(m_database);
        if (!counts.exec("SELECT redirect_tag_id, COUNT(*) FROM tag "
                         "WHERE redirect_tag_id IS NOT NULL GROUP BY redirect_tag_id")) {
            sqlFailed(counts, issue, QStringLiteral("统计别名失败"));
            return {};
        }
        while (counts.next())
            aliasCounts.insert(counts.value(0).toLongLong(), counts.value(1).toLongLong());
        if (sqlFailed(counts, issue, QStringLiteral("统计别名失败")))
            return {};
    } else if (!loadAliases(m_database, ids, aliases, issue, query.aliasPreviewLimit, &aliasCounts))
        return {};

    TagListPage page;
    page.total = query.allRows ? rows.size() : total;
    page.snapshotToken = snapshotToken;
    if (hasMore && !rows.isEmpty())
        page.nextCursor = makeCursor(snapshotToken, rows.constLast().id);
    page.items.reserve(rows.size());
    for (const auto &row : rows) {
        TagListItem item;
        item.id = row.id;
        item.name = row.name;
        item.language = row.language;
        item.typeId = row.typeId;
        item.typeName = row.typeName;
        if (query.includeDetails)
            item.detail = row.detail;
        item.protectedTag = isProtectedTagId(row.id);
        item.usageCount = row.usageCount;
        item.activeCount = row.activeCount;
        item.aliases = aliases.value(row.id);
        item.aliasCount = aliasCounts.value(row.id);
        item.aliasesTruncated = item.aliases.size() < item.aliasCount;
        page.items.append(item);
    }

    if (!transaction.commit(issue == nullptr ? nullptr : &issue->message)) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("提交只读标签查询失败"));
        return {};
    }
    return page;
}

TagRedirectPage TagQueryRepository::listRedirects(const TagListQuery &query,
                                                  TagQueryIssue *issue) const
{
    if (issue != nullptr)
        *issue = {};
    const int limit = query.limit <= 0 ? defaultLimit : query.limit;
    if (limit > maximumLimit) {
        setIssue(issue, TagQueryError::InvalidArgument,
                 QStringLiteral("limit 不能超过 %1").arg(maximumLimit));
        return {};
    }
    if (query.rootId.has_value() && *query.rootId <= 0) {
        setIssue(issue, TagQueryError::InvalidArgument, QStringLiteral("root_id 无效"));
        return {};
    }
    if (!query.allRows && query.snapshotScope.trimmed().isEmpty()) {
        setIssue(issue, TagQueryError::InvalidArgument, QStringLiteral("缺少快照作用域"));
        return {};
    }

    const auto layer = query.allRows ? VersionLayerState{} : ensureVersionLayer(m_database);
    Transaction transaction(m_database, Transaction::Mode::Deferred);
    if (!transaction.isActive(issue == nullptr ? nullptr : &issue->message)) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("无法开始只读重定向查询事务"));
        return {};
    }

    std::optional<CursorState> cursor;
    if (!query.allRows && !query.cursor.isEmpty()) {
        cursor = parseCursor(query.cursor, issue);
        if (!cursor.has_value())
            return {};
    }

    const QString filter = query.rootId.has_value()
        ? QStringLiteral("redirects:root:%1").arg(*query.rootId)
        : QStringLiteral("redirects");
    ParsedSnapshotToken snapshot;
    if (cursor.has_value()) {
        if (!parseSnapshotToken(cursor->snapshotToken, QStringLiteral("redirects"), filter, issue,
                                &snapshot))
            return {};
    }
    const QString version = query.allRows ? QString()
        : currentVersion(m_database, layer, QStringLiteral("redirects"), query, issue, m_metrics);
    if (!query.allRows && version.isEmpty())
        return {};

    QString snapshotToken;
    qint64 afterId = 0;
    qint64 total = 0;
    if (cursor.has_value()) {
        if (!validateSnapshotBinding(snapshot, query.snapshotScope, version, issue))
            return {};
        snapshotToken = cursor->snapshotToken;
        afterId = cursor->lastId;
        total = snapshot.total;
    } else if (!query.allRows) {
        QSqlQuery countQuery(m_database);
        if (query.rootId.has_value()) {
            countQuery.prepare(QStringLiteral(
                "SELECT COUNT(*) FROM tag WHERE redirect_tag_id IS NOT NULL AND redirect_tag_id=?"));
            countQuery.addBindValue(*query.rootId);
        } else if (!countQuery.prepare(QStringLiteral(
                       "SELECT COUNT(*) FROM tag WHERE redirect_tag_id IS NOT NULL"))) {
            if (!sqlFailed(countQuery, issue, QStringLiteral("统计重定向标签失败")))
                setIssue(issue, TagQueryError::SqlFailure,
                         QStringLiteral("统计重定向标签失败"));
            return {};
        }
        if (!countQuery.exec() || !countQuery.next())
        {
            if (!sqlFailed(countQuery, issue, QStringLiteral("统计重定向标签失败")))
                setIssue(issue, TagQueryError::SqlFailure,
                         QStringLiteral("统计重定向标签失败：无返回结果"));
            return {};
        }
        total = countQuery.value(0).toLongLong();
        snapshotToken = makeSnapshotToken(QStringLiteral("redirects"), filter,
                                          query.snapshotScope, version, total);
    }

    QSqlQuery pageQuery(m_database);
    QString pageSql = query.rootId.has_value()
        ? QStringLiteral(
              "SELECT tag_id, tag_name, name_language, redirect_tag_id FROM tag "
              "WHERE redirect_tag_id IS NOT NULL AND redirect_tag_id=?")
        : QStringLiteral(
              "SELECT tag_id, tag_name, name_language, redirect_tag_id FROM tag "
              "WHERE redirect_tag_id IS NOT NULL");
    if (afterId > 0)
        pageSql += QStringLiteral(" AND tag_id>?");
    pageSql += QStringLiteral(" ORDER BY tag_id ASC LIMIT ?");
    if (!pageQuery.prepare(pageSql)) {
        if (!sqlFailed(pageQuery, issue, QStringLiteral("读取重定向标签失败")))
            setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("读取重定向标签失败"));
        return {};
    }
    if (query.rootId.has_value())
        pageQuery.addBindValue(*query.rootId);
    if (afterId > 0)
        pageQuery.addBindValue(afterId);
    pageQuery.addBindValue(query.allRows ? -1 : limit + 1);
    if (!pageQuery.exec()) {
        sqlFailed(pageQuery, issue, QStringLiteral("读取重定向标签失败"));
        return {};
    }

    TagRedirectPage page;
    page.total = total;
    page.snapshotToken = snapshotToken;
    while (pageQuery.next()) {
        if (!query.allRows && page.items.size() >= limit) {
            if (!page.items.isEmpty())
                page.nextCursor = makeCursor(snapshotToken, page.items.constLast().id);
            break;
        }
        TagRedirectItem item;
        item.id = pageQuery.value(0).toLongLong();
        item.name = pageQuery.value(1).toString();
        item.language = optionalString(pageQuery.value(2));
        item.targetId = pageQuery.value(3).toLongLong();
        page.items.append(item);
    }
    if (sqlFailed(pageQuery, issue, QStringLiteral("读取重定向标签失败")))
        return {};
    QHash<qint64, std::optional<qint64>> redirectMap;
    if (query.allRows) {
        page.total = page.items.size();
        QSqlQuery links(m_database);
        if (!links.exec("SELECT tag_id, redirect_tag_id FROM tag")) {
            sqlFailed(links, issue, QStringLiteral("读取重定向目标失败"));
            return {};
        }
        while (links.next())
            redirectMap.insert(links.value(0).toLongLong(), optionalId(links.value(1)));
        if (sqlFailed(links, issue, QStringLiteral("读取重定向目标失败")))
            return {};
    } else {
        QList<qint64> targets;
        for (const auto &item : page.items)
            targets.append(item.targetId);
        if (!loadRedirectTargets(m_database, targets, redirectMap, issue))
            return {};
    }
    for (auto &item : page.items)
        item.anomaly = redirectAnomaly(item.id, item.targetId, redirectMap);

    if (!transaction.commit(issue == nullptr ? nullptr : &issue->message)) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("提交只读重定向查询失败"));
        return {};
    }
    return page;
}

std::optional<QList<TagContextItem>>
TagQueryRepository::getContext(const TagContextQuery &query, TagQueryIssue *issue) const
{
    if (issue != nullptr)
        *issue = {};
    if (query.tagIds.isEmpty() || query.tagIds.size() > 20) {
        setIssue(issue, TagQueryError::InvalidArgument,
                 QStringLiteral("tag_ids 必须包含 1 到 20 个有效 ID"));
        return std::nullopt;
    }
    if (query.sampleLimit < 0 || query.sampleLimit > 5) {
        setIssue(issue, TagQueryError::InvalidArgument,
                 QStringLiteral("sample_limit 必须在 0 到 5 之间"));
        return std::nullopt;
    }
    if (query.snapshotScope.trimmed().isEmpty()) {
        setIssue(issue, TagQueryError::InvalidArgument, QStringLiteral("缺少快照作用域"));
        return std::nullopt;
    }
    for (qint64 id : query.tagIds) {
        if (id <= 0) {
            setIssue(issue, TagQueryError::InvalidArgument, QStringLiteral("tag_ids 包含无效 ID"));
            return std::nullopt;
        }
    }

    Transaction transaction(m_database, Transaction::Mode::Deferred);
    if (!transaction.isActive(issue == nullptr ? nullptr : &issue->message)) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("无法开始只读标签上下文事务"));
        return std::nullopt;
    }

    QList<qint64> resolvedIds;
    QSet<qint64> seenResolved;
    for (qint64 requestedId : query.tagIds) {
        QSet<qint64> visited;
        qint64 current = requestedId;
        while (true) {
            if (visited.contains(current)) {
                setIssue(issue, TagQueryError::RedirectAnomaly,
                         QStringLiteral("标签重定向存在循环：%1").arg(requestedId));
                return std::nullopt;
            }
            visited.insert(current);
            QSqlQuery tagQuery(m_database);
            tagQuery.prepare(QStringLiteral(
                "SELECT redirect_tag_id FROM tag WHERE tag_id=?"));
            tagQuery.addBindValue(current);
            if (!tagQuery.exec()) {
                sqlFailed(tagQuery, issue, QStringLiteral("解析标签重定向失败"));
                return std::nullopt;
            }
            if (!tagQuery.next()) {
                if (sqlFailed(tagQuery, issue, QStringLiteral("解析标签重定向失败")))
                    return std::nullopt;
                if (current == requestedId) {
                    setIssue(issue, TagQueryError::UnknownTagId,
                             QStringLiteral("未知标签 ID：%1").arg(current));
                } else {
                    setIssue(issue, TagQueryError::RedirectAnomaly,
                             QStringLiteral("标签重定向指向不存在的目标：%1").arg(requestedId));
                }
                return std::nullopt;
            }
            if (sqlFailed(tagQuery, issue, QStringLiteral("解析标签重定向失败")))
                return std::nullopt;
            const auto redirect = optionalId(tagQuery.value(0));
            if (!redirect.has_value())
                break;
            // A direct alias with a valid root target is resolved once. Longer
            // chains, orphan targets and cycles are reported as anomalies rather
            // than silently normalized.
            if (current != requestedId) {
                setIssue(issue, TagQueryError::RedirectAnomaly,
                         QStringLiteral("标签重定向链异常：%1").arg(requestedId));
                return std::nullopt;
            }
            current = *redirect;
        }
        if (!seenResolved.contains(current)) {
            seenResolved.insert(current);
            resolvedIds.append(current);
        }
    }

    QList<RawTagRow> rawRows;
    if (!loadTagRows(m_database, resolvedIds, &rawRows, issue))
        return std::nullopt;
    QHash<qint64, RawTagRow> rowMap;
    for (const auto &row : rawRows)
        rowMap.insert(row.id, row);

    QHash<qint64, QList<TagAliasInfo>> aliases;
    if (!loadAliases(m_database, resolvedIds, aliases, issue))
        return std::nullopt;

    QList<TagContextItem> result;
    result.reserve(resolvedIds.size());
    int sampleRemaining = query.sampleLimit;
    for (qint64 id : resolvedIds) {
        if (!rowMap.contains(id)) {
            setIssue(issue, TagQueryError::UnknownTagId,
                     QStringLiteral("未知标签 ID：%1").arg(id));
            return std::nullopt;
        }
        const RawTagRow &row = rowMap[id];
        TagContextItem item;
        item.id = row.id;
        item.name = row.name;
        item.language = row.language;
        item.typeId = row.typeId;
        item.typeName = row.typeName;
        if (query.includeDetails)
            item.detail = row.detail;
        item.protectedTag = isProtectedTagId(row.id);
        item.usageCount = row.usageCount;
        item.activeCount = row.activeCount;
        item.aliases = aliases.value(row.id);

        QSqlQuery coQuery(m_database);
        coQuery.prepare(QStringLiteral(
            "SELECT t2.tag_id, t2.tag_name, t2.tag_type_id, tt.tag_type_name, "
            "COUNT(DISTINCT r1.work_id) AS cnt "
            "FROM work_tag_relation r1 "
            "JOIN work_tag_relation r2 ON r2.work_id=r1.work_id AND r2.tag_id<>r1.tag_id "
            "JOIN tag t2 ON t2.tag_id=r2.tag_id AND t2.redirect_tag_id IS NULL "
            "LEFT JOIN tag_type tt ON tt.tag_type_id=t2.tag_type_id "
            "WHERE r1.tag_id=? "
            "GROUP BY t2.tag_id, t2.tag_name, t2.tag_type_id, tt.tag_type_name "
            "ORDER BY cnt DESC, t2.tag_id ASC LIMIT ?"));
        coQuery.addBindValue(row.id);
        coQuery.addBindValue(maximumCooccurrenceTags);
        if (!coQuery.exec()) {
            sqlFailed(coQuery, issue, QStringLiteral("读取共现标签失败"));
            return std::nullopt;
        }
        while (coQuery.next()) {
            TagCooccurrence co;
            co.id = coQuery.value(0).toLongLong();
            co.name = coQuery.value(1).toString();
            co.typeId = optionalId(coQuery.value(2));
            co.typeName = optionalString(coQuery.value(3));
            co.count = coQuery.value(4).toLongLong();
            co.protectedTag = isProtectedTagId(co.id);
            item.cooccurring.append(co);
        }
        if (sqlFailed(coQuery, issue, QStringLiteral("读取共现标签失败")))
            return std::nullopt;

        if (query.sampleLimit > 0 && sampleRemaining > 0) {
            QSqlQuery sampleQuery(m_database);
            sampleQuery.prepare(QStringLiteral(
                "SELECT DISTINCT w.work_id, COALESCE(w.serial_number, ''), "
                "COALESCE(NULLIF(TRIM(w.cn_title), ''), NULLIF(TRIM(w.jp_title), ''), "
                "NULLIF(TRIM(w.zh_tw_title), ''), NULLIF(TRIM(w.ko_title), ''), ''), "
                "COALESCE(w.release_date, '') "
                "FROM work_tag_relation r JOIN work w ON w.work_id=r.work_id "
                "WHERE r.tag_id=? ORDER BY w.work_id ASC LIMIT ?"));
            sampleQuery.addBindValue(row.id);
            sampleQuery.addBindValue(sampleRemaining);
            if (!sampleQuery.exec()) {
                sqlFailed(sampleQuery, issue, QStringLiteral("读取标签作品样本失败"));
                return std::nullopt;
            }
            while (sampleQuery.next()) {
                item.samples.append({sampleQuery.value(0).toLongLong(),
                                     sampleQuery.value(1).toString(),
                                     sampleQuery.value(2).toString(),
                                     sampleQuery.value(3).toString()});
            }
            if (sqlFailed(sampleQuery, issue, QStringLiteral("读取标签作品样本失败")))
                return std::nullopt;
            sampleRemaining -= item.samples.size();
        }
        result.append(item);
    }

    if (!transaction.commit(issue == nullptr ? nullptr : &issue->message)) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("提交只读标签上下文失败"));
        return std::nullopt;
    }
    return result;
}

TagSearchPage TagQueryRepository::searchTags(const TagSearchQuery &query, TagQueryIssue *issue) const
{
    if (issue != nullptr)
        *issue = {};
    const QString text = query.query.trimmed();
    if (text.isEmpty() || text.size() > 64) {
        setIssue(issue, TagQueryError::InvalidArgument,
                 QStringLiteral("query 必须是 1 到 64 个字符的非空字符串"));
        return {};
    }
    if (!query.allRows && (query.limit <= 0 || query.limit > 50)) {
        setIssue(issue, TagQueryError::InvalidArgument,
                 QStringLiteral("limit 必须在 1 到 50 之间"));
        return {};
    }
    if (query.snapshotScope.trimmed().isEmpty()) {
        setIssue(issue, TagQueryError::InvalidArgument, QStringLiteral("缺少快照作用域"));
        return {};
    }

    Transaction transaction(m_database, Transaction::Mode::Deferred);
    if (!transaction.isActive(issue == nullptr ? nullptr : &issue->message)) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("无法开始只读标签搜索事务"));
        return {};
    }

    QString escaped;
    escaped.reserve(text.size() + 2);
    for (const QChar ch : text) {
        if (ch == u'\\' || ch == u'%' || ch == u'_')
            escaped.append(u'\\');
        escaped.append(ch);
    }
    const QString pattern = QStringLiteral("%%1%").arg(escaped);
    QSqlQuery search(m_database);
    search.prepare(QStringLiteral(
        "WITH matches AS ("
        " SELECT root.tag_id AS root_id, 0 AS rank, 'root_name' AS field, 0 AS alias_id, "
        " root.tag_name AS matched_name FROM tag root "
        " WHERE root.redirect_tag_id IS NULL AND root.tag_name LIKE ? ESCAPE '\\' "
        " UNION ALL "
        " SELECT root.tag_id, 1, 'alias_name', a.tag_id, a.tag_name "
        " FROM tag a JOIN tag root ON root.tag_id=a.redirect_tag_id AND root.redirect_tag_id IS NULL "
        " WHERE a.redirect_tag_id IS NOT NULL AND a.tag_name LIKE ? ESCAPE '\\'), "
        "ranked AS (SELECT m.*, ROW_NUMBER() OVER (PARTITION BY m.root_id "
        " ORDER BY m.rank ASC, m.alias_id ASC, m.field ASC) AS rn FROM matches m), "
        "picked AS (SELECT * FROM ranked WHERE rn=1 ORDER BY root_id ASC LIMIT ?), "
        "usage AS (SELECT r.tag_id, COUNT(DISTINCT r.work_id) AS total, "
        " COUNT(DISTINCT CASE WHEN w.work_id IS NOT NULL AND COALESCE(w.is_deleted,0)=0 "
        " THEN r.work_id END) AS active "
        " FROM work_tag_relation r LEFT JOIN work w ON w.work_id=r.work_id "
        " WHERE r.tag_id IN (SELECT root_id FROM picked) GROUP BY r.tag_id), "
        "aliases AS (SELECT redirect_tag_id, COUNT(*) AS total FROM tag "
        " WHERE redirect_tag_id IN (SELECT root_id FROM picked) GROUP BY redirect_tag_id) "
        "SELECT p.root_id, t.tag_name, t.name_language, t.tag_type_id, tt.tag_type_name, "
        "p.field, p.alias_id, p.matched_name, "
        "COALESCE(u.total,0), COALESCE(u.active,0), COALESCE(a.total,0) "
        "FROM picked p JOIN tag t ON t.tag_id=p.root_id "
        "LEFT JOIN tag_type tt ON tt.tag_type_id=t.tag_type_id "
        "LEFT JOIN usage u ON u.tag_id=p.root_id "
        "LEFT JOIN aliases a ON a.redirect_tag_id=p.root_id ORDER BY p.root_id ASC"));
    search.addBindValue(pattern);
    search.addBindValue(pattern);
    search.addBindValue(query.allRows ? -1 : query.limit + 1);
    if (!search.exec()) {
        sqlFailed(search, issue, QStringLiteral("搜索标签候选失败"));
        return {};
    }

    TagSearchPage page;
    while (search.next()) {
        if (!query.allRows && page.items.size() >= query.limit) {
            page.truncated = true;
            break;
        }
        TagSearchItem item;
        item.id = search.value(0).toLongLong();
        item.name = search.value(1).toString();
        item.language = optionalString(search.value(2));
        item.typeId = optionalId(search.value(3));
        item.typeName = optionalString(search.value(4));
        item.matchedField = search.value(5).toString();
        item.matchedAliasId = search.value(6).toLongLong();
        item.matchedName = search.value(7).toString();
        item.usageCount = search.value(8).toLongLong();
        item.activeCount = search.value(9).toLongLong();
        item.aliasCount = search.value(10).toLongLong();
        item.protectedTag = isProtectedTagId(item.id);
        page.items.append(item);
    }
    if (sqlFailed(search, issue, QStringLiteral("搜索标签候选失败")))
        return {};
    if (!transaction.commit(issue == nullptr ? nullptr : &issue->message)) {
        setIssue(issue, TagQueryError::SqlFailure, QStringLiteral("提交只读标签搜索失败"));
        return {};
    }
    return page;
}

} // namespace darkeye
