#include "services/collection/WorkQueryService.h"

#include "database/SqliteConnection.h"
#include "database/repositories/PrivateRepository.h"
#include "utils/MediaUtils.h"

#include <QImageReader>
#include <utility>

namespace darkeye
{
namespace
{
constexpr int largeOriginalCoverMinPixels = 1600;
}

bool WorkQuery::usesPrivateDatabase() const
{
    return scope == WorkQueryScope::Favorites || scope == WorkQueryScope::UnwatchedFavorites
           || scope == WorkQueryScope::Watched || scope == WorkQueryScope::NonFavorites;
}

WorkQueryService::WorkQueryService(QSqlDatabase publicDatabase)
    : m_repository(std::move(publicDatabase))
{
}

std::optional<WorkSearch> WorkQueryService::resolve(
    const WorkQuery &query, const WorkQueryContext &context, QString &error) const
{
    error.clear();
    WorkSearch search = query.filters;
    search.requireLocalVideo = search.requireLocalVideo || query.scope == WorkQueryScope::LocalVideo;

    using Scope = WorkQueryScope;
    const bool matchLarge = query.scope == Scope::LargeOriginalCover;
    const bool matchUpscaledSmall = query.scope == Scope::SmallOriginalCoverWithUpscale;
    if (matchLarge || matchUpscaledSmall || query.scope == Scope::SmallOriginalCoverWithoutUpscale) {
        search.includedWorkIds = m_repository.matchingOriginalCoverWorkIds(
            search, [&](const QString &imageUrl, const QString &image2Url) {
                const bool hasUpscale = !image2Url.trimmed().isEmpty();
                if (!matchLarge && hasUpscale != matchUpscaledSmall) return false;
                QImageReader reader(utils::preferredCoverPath(context.coverDirectory, imageUrl, {}));
                QSize size = reader.size();
                if (size.isEmpty() && reader.canRead()) size = reader.read().size();
                if (size.isEmpty()) return false;
                return (qMax(size.width(), size.height()) >= largeOriginalCoverMinPixels) == matchLarge;
            }, &error);
        search.restrictToIncludedWorkIds = true;
    } else if (query.usesPrivateDatabase()) {
        SqliteConnection connection;
        if (!connection.open(context.privateDatabasePath, true, &error)) return std::nullopt;
        const PrivateRepository repository(connection.database());
        if (query.scope == Scope::NonFavorites) {
            search.excludedWorkIds += repository.favoriteWorkIds(&error);
            if (!error.isEmpty()) return std::nullopt;
            return search;
        }

        QList<qint64> ids;
        if (query.scope == Scope::Favorites)
            ids = repository.favoriteWorkIds(&error);
        else if (query.scope == Scope::UnwatchedFavorites)
            ids = repository.favoriteUnwatchedWorkIds(&error);
        else
            ids = repository.masturbationWorkIds(&error);

        if (search.restrictToIncludedWorkIds) {
            const QSet<qint64> included(search.includedWorkIds.cbegin(), search.includedWorkIds.cend());
            ids.removeIf([&](qint64 id) { return !included.contains(id); });
        }
        search.includedWorkIds = std::move(ids);
        search.restrictToIncludedWorkIds = true;
    }
    if (!error.isEmpty()) return std::nullopt;
    return search;
}

QList<WorkSummary> WorkQueryService::page(
    const WorkSearch &search, int limit, int offset, QString *error) const
{
    WorkSearch paged = search;
    paged.limit = limit;
    paged.offset = offset;
    return m_repository.search(paged, error);
}

QList<WorkSummary> WorkQueryService::all(const WorkSearch &search, QString *error) const
{
    return page(search, 0, 0, error);
}

std::optional<int> WorkQueryService::count(const WorkSearch &search, QString *error) const
{
    return m_repository.count(search, error);
}

std::optional<QSet<qint64>> WorkQueryService::matchingIds(const WorkSearch &search, QString *error) const
{
    QString queryError;
    auto ids = m_repository.matchingWorkIds(search, &queryError);
    if (error) *error = queryError;
    if (!queryError.isEmpty()) return std::nullopt;
    return ids;
}

} // namespace darkeye
