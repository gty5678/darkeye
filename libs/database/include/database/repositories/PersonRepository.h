#pragma once

#include "domain/Person.h"

#include <QList>
#include <QSet>
#include <QSqlDatabase>
#include <QString>
#include <optional>

namespace darkeye
{

struct PersonRedirectResult
{
    QString sourceImagePath;
    QString targetImagePath;
};

struct PersonUpdateOptions
{
    bool crawledAvatar = false;
    bool updateAvatar = true;
    bool updateAvatarLock = true;
};

class PersonRepository final
{
public:
    // A failed lookup must not be interpreted as a missing entity.
    [[nodiscard]] std::optional<bool> exists(PersonKind kind, qint64 id) const;
    explicit PersonRepository(QSqlDatabase database);

    std::optional<qint64> create(PersonKind kind, const QString &chineseName,
                                 const QString &japaneseName, QString *errorMessage = nullptr);
    enum class NameMatch { First, Unique };
    [[nodiscard]] std::optional<qint64> findByName(PersonKind kind, const QString &name,
                                                   QString *errorMessage = nullptr,
                                                   NameMatch match = NameMatch::First) const;
    [[nodiscard]] QList<PersonSummary> search(const PersonSearch &search,
                                              QString *errorMessage = nullptr) const;
    [[nodiscard]] std::optional<int> count(const PersonSearch &search,
                                           QString *errorMessage = nullptr) const;
    [[nodiscard]] QSet<qint64> matchingPersonIds(const PersonSearch &search,
                                               QString *errorMessage = nullptr) const;
    [[nodiscard]] QSet<qint64> relatedWorkIds(PersonKind kind, const QSet<qint64> &personIds,
                                            QString *errorMessage = nullptr) const;
    [[nodiscard]] QList<qint64> actressIdsNeedingUpdate(QString *errorMessage = nullptr) const;
    [[nodiscard]] QStringList nameSuggestions(PersonKind kind) const;
    [[nodiscard]] QStringList cupOptions() const;
    [[nodiscard]] std::optional<PersonDetails> findDetails(PersonKind kind, qint64 personId,
                                                           QString *errorMessage = nullptr) const;
    [[nodiscard]] std::optional<qint64> lockAllActressAvatars(QString *errorMessage = nullptr);
    [[nodiscard]] bool allowsCrawledAvatar(PersonKind kind, qint64 personId) const;
    bool updateDetails(const PersonDetails &details, QString *errorMessage = nullptr,
                       PersonUpdateOptions options = {});
    bool deletePerson(PersonKind kind, qint64 personId, QString *errorMessage = nullptr);
    std::optional<PersonRedirectResult> redirectPerson(PersonKind kind, qint64 sourceId, qint64 targetId,
                                                      QString *errorMessage = nullptr,
                                                      const QString &privateDatabasePath = {});

private:
    QSqlDatabase m_database;
};

} // namespace darkeye
