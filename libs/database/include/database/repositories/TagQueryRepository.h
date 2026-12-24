#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <optional>

namespace darkeye
{

// Tags 1, 2 and 3 are referenced by fixed IDs in PersonRepository and
// WorkRepository (for example people/cover workflows). Tag list results expose
// this marker so later write phases never treat them as ordinary tags.
[[nodiscard]] bool isProtectedTagId(qint64 tagId) noexcept;

enum class TagQueryError
{
    None,
    InvalidArgument,
    UnknownTagId,
    InvalidCursor,
    FilterMismatch,
    StaleSnapshot,
    RedirectAnomaly,
    SqlFailure,
};

struct TagQueryIssue final
{
    TagQueryError code = TagQueryError::None;
    QString message;
};

struct TagAliasInfo final
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
};

struct TagListItem final
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
    std::optional<qint64> typeId;
    std::optional<QString> typeName;
    std::optional<QString> detail;
    bool protectedTag = false;
    qint64 usageCount = 0;
    qint64 activeCount = 0;
    QList<TagAliasInfo> aliases;
    qint64 aliasCount = 0;
    bool aliasesTruncated = false;
};

struct TagListQuery final
{
    QString cursor;
    int limit = 100;
    // hasTypeFilter == false: all root tags. hasTypeFilter == true and
    // typeId == nullopt: untyped root tags. Otherwise only that type ID.
    bool hasTypeFilter = false;
    std::optional<qint64> typeId;
    bool includeDetails = false;
    // Explicit compact alias preview: when set, return at most this many direct
    // aliases per root plus aliasCount/aliasesTruncated. Unset preserves the
    // legacy full-alias response.
    std::optional<int> aliasPreviewLimit;
    // Optional root filter for listRedirects (direct aliases of one root).
    std::optional<qint64> rootId;
    QString snapshotScope;
    // Full export returns alias counts only and does not issue a cursor.
    bool allRows = false;
};

struct TagListPage final
{
    QList<TagListItem> items;
    qint64 total = 0;
    std::optional<QString> nextCursor;
    QString snapshotToken;
};

struct TagRedirectItem final
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
    qint64 targetId = 0;
    // nullopt for a direct, valid redirect. Otherwise one of:
    // orphan, self_cycle, chain, cycle.
    std::optional<QString> anomaly;
};

struct TagRedirectPage final
{
    QList<TagRedirectItem> items;
    qint64 total = 0;
    std::optional<QString> nextCursor;
    QString snapshotToken;
};

struct TagSample final
{
    qint64 workId = 0;
    QString serialNumber;
    QString title;
    QString releaseDate;
};

struct TagCooccurrence final
{
    qint64 id = 0;
    QString name;
    std::optional<qint64> typeId;
    std::optional<QString> typeName;
    qint64 count = 0;
    bool protectedTag = false;
};

struct TagContextItem final
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
    std::optional<qint64> typeId;
    std::optional<QString> typeName;
    std::optional<QString> detail;
    bool protectedTag = false;
    qint64 usageCount = 0;
    qint64 activeCount = 0;
    QList<TagAliasInfo> aliases;
    QList<TagCooccurrence> cooccurring;
    QList<TagSample> samples;
};

struct TagContextQuery final
{
    QList<qint64> tagIds;
    bool includeDetails = false;
    // Total sample budget shared across all requested tags for this call.
    int sampleLimit = 0;
    QString snapshotScope;
};

struct TagSearchItem final
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
    std::optional<qint64> typeId;
    std::optional<QString> typeName;
    bool protectedTag = false;
    qint64 usageCount = 0;
    qint64 activeCount = 0;
    qint64 aliasCount = 0;
    QString matchedField; // root_name or alias_name
    qint64 matchedAliasId = 0;
    QString matchedName;
};

struct TagSearchQuery final
{
    QString query;
    int limit = 20;
    QString snapshotScope;
    bool allRows = false;
};

struct TagSearchPage final
{
    QList<TagSearchItem> items;
    bool truncated = false;
    QString snapshotToken;
};

struct TagQueryMetrics final
{
    // Number of full tag/relation statistics scans executed. A continuation page
    // in a healthy connection should add zero.
    qint64 fullStatisticsQueries = 0;
};

// Read-only tag queries used by the tag workflow. Cursor pagination uses
// tag_id keyset ordering and a snapshot token bound to snapshotScope and the
// current tag/relation data revision. A page is wrapped in a short read
// transaction; no transaction survives across requests.
class TagQueryRepository final
{
public:
    explicit TagQueryRepository(QSqlDatabase database, TagQueryMetrics *metrics = nullptr);

    // Only comparable across calls on the same open connection.
    [[nodiscard]] std::optional<qint64> dataVersion(TagQueryIssue *issue = nullptr) const;
    [[nodiscard]] TagListPage listTags(const TagListQuery &query, TagQueryIssue *issue = nullptr) const;
    [[nodiscard]] TagRedirectPage listRedirects(const TagListQuery &query,
                                                TagQueryIssue *issue = nullptr) const;
    [[nodiscard]] std::optional<QList<TagContextItem>> getContext(const TagContextQuery &query,
                                                                  TagQueryIssue *issue = nullptr) const;
    [[nodiscard]] TagSearchPage searchTags(const TagSearchQuery &query,
                                           TagQueryIssue *issue = nullptr) const;

private:
    QSqlDatabase m_database;
    TagQueryMetrics *m_metrics = nullptr;
};

} // namespace darkeye
