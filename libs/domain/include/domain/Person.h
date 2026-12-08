#pragma once

#include "domain/QueryCondition.h"

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <optional>

namespace darkeye
{

enum class PersonKind
{
    Actress,
    Actor,
};

enum class PersonSortOrder
{
    Random,
    CreatedAscending,
    CreatedDescending,
    ImageFirst,
    BirthdayAscending,
    BirthdayDescending,
    DebutAscending,
    DebutDescending,
    HeightAscending,
    HeightDescending,
    CupAscending,
    CupDescending,
    WaistHipRatioAscending,
    WaistHipRatioDescending,
    PublicWorkCountDescending,
    PublicWorkCountAscending,
    PrivateWorkCountDescending,
    PrivateWorkCountAscending,
};

constexpr bool sortsByPrivateWorkCount(PersonSortOrder order) noexcept
{
    return order == PersonSortOrder::PrivateWorkCountAscending ||
           order == PersonSortOrder::PrivateWorkCountDescending;
}

struct PersonSummary final
{
    qint64 id = 0;
    QString name;
    QString imagePath;
    QStringList alternateNames{};
};

struct PersonName final
{
    qint64 id = 0;
    QString chinese;
    QString japanese;
    QString english;
    QString kana;
    QString traditionalChinese;
    QString korean;

    [[nodiscard]] QString displayName(const QString &locale) const;
};

struct PersonWorkSummary final
{
    qint64 id = 0;
    QString serialNumber;
    QString title;
    QString releaseDate;
    QString imageUrl;
    int highlightTagId = 0;
    bool standard = false;
    QString image2Url{};
};

struct PersonBodyMetrics final
{
    std::optional<int> height;
    std::optional<int> bust;
    std::optional<int> waist;
    std::optional<int> hip;
    QString cup;
};

struct PersonDetails final
{
    PersonKind kind = PersonKind::Actress;
    qint64 id = 0;
    QList<PersonName> names;
    QString imagePath;
    QString birthday;
    QString birthplace;
    std::optional<int> height;
    std::optional<int> bust;
    std::optional<int> waist;
    std::optional<int> hip;
    QString cup;
    QString debutDate;
    std::optional<int> handsome;
    std::optional<int> fat;
    bool needUpdate = true;
    QString minnanoUrl;
    QString notes;
    QList<PersonWorkSummary> works;
    QList<PersonBodyMetrics> bodyReference;
    bool avatarLocked = false;
};

struct PersonCriteria
{
    QString name;
    QString cup;
    QList<qint64> includedIds;
    bool restrictToIncludedIds = false;
    bool exactName = false;
};

using PersonCondition = QueryCondition<PersonCriteria>;

struct PersonSearch final : PersonCriteria
{
    PersonKind kind = PersonKind::Actress;
    std::optional<PersonCondition> condition;
    PersonSortOrder sortOrder = PersonSortOrder::CreatedDescending;
    int limit = 70;
    int offset = 0;
    quint32 randomSeed = 1;
    quint32 randomSeed2 = 1;
    QString interfaceLocale;
    QList<qint64> privateWorkIds;
};

} // namespace darkeye

Q_DECLARE_METATYPE(darkeye::PersonKind)
