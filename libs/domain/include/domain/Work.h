#pragma once

#include "domain/QueryCondition.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace darkeye
{

struct Work final
{
    qint64 id = 0;
    QString serialNumber;
    QString director;
    std::optional<int> runtime;
    QString notes;
    QString releaseDate;
    QString imageUrl;
    QString videoUrl;
    QString chineseTitle;
    QString japaneseTitle;
    QString chineseStory;
    QString japaneseStory;
    std::optional<qint64> makerId;
    std::optional<qint64> labelId;
    std::optional<qint64> seriesId;
    QString fanartJson;
    bool deleted = false;
    QString traditionalChineseTitle;
    QString traditionalChineseStory;
    QString koreanTitle;
    QString koreanStory;
    QString image2Url;
    QString fanzaVideoId;
    QString fanzaDvdId;
    QString dugaId;
    QString mgsId;

    bool operator==(const Work &) const = default;

    [[nodiscard]] QString titleForLocale(const QString &locale) const;
    [[nodiscard]] QString storyForLocale(const QString &locale) const;
};

struct WorkSummary final
{
    qint64 id = 0;
    QString serialNumber;
    QString chineseTitle;
    QString releaseDate;
    QString director;
    QString imageUrl;
    int highlightTagId = 0;
    bool standard = false;
    QString videoUrl;
    QString japaneseTitle{};
    QString traditionalChineseTitle{};
    QString koreanTitle{};
    QString image2Url{};

    [[nodiscard]] QString titleForLocale(const QString &locale) const;
};

struct WorkStateRecord final
{
    qint64 id = 0;
    QString serialNumber;
    QString chineseTitle;
    QString japaneseTitle;
    QString releaseDate;
    QString imageUrl;
    // Raw work-table fields, in database column order.  The soft-delete page
    // deliberately presents the same complete record set as Python's SELECT * view.
    QStringList tableValues;
};

struct TagOption final
{
    qint64 id = 0;
    QString name;
    QString typeName;
    QString color;
    QString detail{};
    QStringList aliases{};
    std::optional<qint64> typeId;
};

struct NamedIdOption final
{
    qint64 id = 0;
    QString name;
    QString chineseName;
    QString japaneseName;
    QStringList aliases;
};

struct WorkPersonReference final
{
    qint64 id = 0;
    QString name;
};

struct WorkRelations final
{
    QList<qint64> actressIds, actorIds, tagIds;
};

struct WorkDetails final
{
    Work work;
    QString makerName;
    QString labelName;
    QString seriesName;
    QList<WorkPersonReference> actresses;
    QList<WorkPersonReference> actors;
    QList<TagOption> tags;
    QStringList coverSourceUrls;

    [[nodiscard]] WorkRelations relations() const
    {
        WorkRelations ids;
        for (const auto &person : actresses) ids.actressIds.append(person.id);
        for (const auto &person : actors) ids.actorIds.append(person.id);
        for (const auto &tag : tags) ids.tagIds.append(tag.id);
        return ids;
    }
};

enum class WorkSortOrder
{
    Random,
    UpdatedDescending,
    UpdatedAscending,
    CreatedDescending,
    CreatedAscending,
    ReleaseDateDescending,
    ReleaseDateAscending,
    SerialAscending,
    SerialDescending,
    MakerAscending,
    MakerDescending,
    ActressAgeAscending,
    ActressAgeDescending,
};

struct WorkCriteria
{
    QString keyword;
    QString serialNumber;
    QString title;
    QString chineseStory;
    QString notes;
    QString director;
    QString actressName;
    QString actorName;
    QString tagName;
    QString makerName;
    QString labelName;
    QString seriesName;
    std::optional<qint64> makerId;
    std::optional<qint64> labelId;
    std::optional<qint64> seriesId;
    std::optional<qint64> actorId;
    QList<qint64> tagIds;
    QList<qint64> includedWorkIds;
    bool restrictToIncludedWorkIds = false;
    bool requireLocalVideo = false;
    QList<qint64> excludedWorkIds;
};

using WorkCondition = QueryCondition<WorkCriteria>;

struct WorkSearch final : WorkCriteria
{
    std::optional<WorkCondition> condition;
    quint32 randomSeed = 1;
    quint32 randomSeed2 = 1;
    WorkSortOrder order = WorkSortOrder::UpdatedDescending;
    int limit = 20;
    int offset = 0;
};

} // namespace darkeye
