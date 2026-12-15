#include "services/collection/PersonQueryService.h"

#include <QCoreApplication>
#include <utility>

namespace darkeye
{

PersonQueryService::PersonQueryService(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase)
    : m_people(std::move(publicDatabase)), m_privateData(std::move(privateDatabase))
{
}

std::optional<PersonSearch> PersonQueryService::resolve(const PersonQuery &query, QString &error) const
{
    error.clear();
    PersonSearch search = query.filters;
    if (sortsByPrivateWorkCount(search.sortOrder)) {
        search.privateWorkIds = m_privateData.referencedWorkIds(&error);
        if (!error.isEmpty()) return std::nullopt;
    }
    if (query.scope == PersonQueryScope::Public) return search;
    if (search.kind != PersonKind::Actress) {
        error = QCoreApplication::translate("Darkeye", "收藏范围仅适用于女优查询");
        return std::nullopt;
    }

    auto favorites = m_privateData.favoriteActressIds(&error);
    if (!error.isEmpty()) return std::nullopt;
    if (search.restrictToIncludedIds) {
        const QSet<qint64> included(search.includedIds.cbegin(), search.includedIds.cend());
        favorites.removeIf([&](qint64 id) { return !included.contains(id); });
    }
    search.restrictToIncludedIds = true;
    search.includedIds = std::move(favorites);
    return search;
}

QList<PersonSummary> PersonQueryService::page(
    const PersonSearch &search, int limit, int offset, QString *error) const
{
    PersonSearch paged = search;
    paged.limit = limit;
    paged.offset = offset;
    return m_people.search(paged, error);
}

std::optional<int> PersonQueryService::count(const PersonSearch &search, QString *error) const
{
    return m_people.count(search, error);
}

std::optional<QSet<qint64>> PersonQueryService::matchingIds(
    const PersonSearch &search, QString *error) const
{
    QString queryError;
    auto ids = m_people.matchingPersonIds(search, &queryError);
    if (error) *error = queryError;
    if (!queryError.isEmpty()) return std::nullopt;
    return ids;
}

QSet<qint64> PersonQueryService::relatedWorkIds(
    PersonKind kind, const QSet<qint64> &personIds, QString *error) const
{
    return m_people.relatedWorkIds(kind, personIds, error);
}

} // namespace darkeye
