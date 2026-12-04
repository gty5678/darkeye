#pragma once

#include "database/repositories/PersonRepository.h"
#include "database/repositories/PrivateRepository.h"

namespace darkeye
{

enum class PersonQueryScope { Public, Favorites };

struct PersonQuery final
{
    PersonSearch filters;
    PersonQueryScope scope = PersonQueryScope::Public;
};

class PersonQueryService final
{
public:
    PersonQueryService(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase);

    [[nodiscard]] std::optional<PersonSearch> resolve(const PersonQuery &query, QString &error) const;
    [[nodiscard]] QList<PersonSummary> page(
        const PersonSearch &search, int limit, int offset, QString *error = nullptr) const;
    [[nodiscard]] std::optional<int> count(const PersonSearch &search, QString *error = nullptr) const;
    [[nodiscard]] std::optional<QSet<qint64>> matchingIds(
        const PersonSearch &search, QString *error = nullptr) const;
    [[nodiscard]] QSet<qint64> relatedWorkIds(
        PersonKind kind, const QSet<qint64> &personIds, QString *error = nullptr) const;

private:
    PersonRepository m_people;
    PrivateRepository m_privateData;
};

} // namespace darkeye
