#pragma once

#include "database/repositories/WorkRepository.h"

namespace darkeye
{

enum class WorkQueryScope
{
    Public, Favorites, UnwatchedFavorites, Watched, LocalVideo,
    SmallOriginalCoverWithoutUpscale, LargeOriginalCover, SmallOriginalCoverWithUpscale,
    NonFavorites
};

struct WorkQuery final
{
    WorkSearch filters;
    WorkQueryScope scope = WorkQueryScope::Public;

    [[nodiscard]] bool usesPrivateDatabase() const;
};

struct WorkQueryContext final
{
    QString privateDatabasePath;
    QString coverDirectory;
};

// Construct on the thread that owns the public database connection.
class WorkQueryService final
{
public:
    explicit WorkQueryService(QSqlDatabase publicDatabase);

    // Resolve private-library and cover constraints once for an applied query.
    [[nodiscard]] std::optional<WorkSearch> resolve(
        const WorkQuery &query, const WorkQueryContext &context, QString &error) const;
    [[nodiscard]] QList<WorkSummary> page(
        const WorkSearch &search, int limit, int offset, QString *error = nullptr) const;
    [[nodiscard]] QList<WorkSummary> all(const WorkSearch &search, QString *error = nullptr) const;
    [[nodiscard]] std::optional<int> count(const WorkSearch &search, QString *error = nullptr) const;
    [[nodiscard]] std::optional<QSet<qint64>> matchingIds(
        const WorkSearch &search, QString *error = nullptr) const;

private:
    WorkRepository m_repository;
};

} // namespace darkeye
