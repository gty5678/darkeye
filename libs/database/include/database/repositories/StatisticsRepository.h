#pragma once

#include "database/repositories/PrivateRepository.h"

#include <QSqlDatabase>
#include <QDate>
#include <QSet>
#include <QString>
#include <QVector>
#include <optional>

namespace darkeye
{

struct OverviewStatistics final
{
    int workCount = 0;
    int actressCount = 0;
    int actorCount = 0;
    int tagCount = 0;
    int recentThirtyDays = 0;
    int favoriteWorkCount = 0;
    int favoriteActressCount = 0;
};

struct TopActressStatistic final
{
    qint64 actressId = 0;
    QString name;
    QString imagePath;
    QString latestRecordTime;
    int recordCount = 0;
};

struct ChartValue final
{
    QString label;
    qreal value = 0;
};

struct WeightedChartValue final
{
    qreal value = 0;
    qreal weight = 1;
};

struct WaistHipChartValue final
{
    qreal waist = 0;
    qreal hip = 0;
    qreal weight = 1;
    qreal ratio = 0;
};

struct ActressBirthplace final
{
    qint64 actressId = 0;
    QString birthplace;
};

class StatisticsRepository final
{
public:
    StatisticsRepository(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase);

    [[nodiscard]] std::optional<OverviewStatistics> overview(
        QString *errorMessage = nullptr) const;
    [[nodiscard]] std::optional<TopActressStatistic> topActress(
        std::optional<int> days, QString *errorMessage = nullptr) const;
    [[nodiscard]] int recordCountInDays(int days, PersonalRecordKind kind,
                                        QString *errorMessage = nullptr) const;
    [[nodiscard]] int earliestRecordYear(QString *errorMessage = nullptr) const;
    [[nodiscard]] std::optional<int> favoriteUnwatchedSalesCycle(QString *errorMessage = nullptr) const;

    // Scope matches the Python statistics page: -1 public, 0 favorite,
    // 1 recorded works, and 2 recorded works weighted by record count.
    [[nodiscard]] QVector<WeightedChartValue> workActressAges(
        int scope, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<WeightedChartValue> workActressAges(
        const QSet<qint64> &workIds, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<WeightedChartValue> actressHeights(
        int scope, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<WeightedChartValue> actressDebutAges(
        QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<ChartValue> workReleaseYears(
        int scope, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<ChartValue> workReleaseYears(
        const QSet<qint64> &workIds, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<ChartValue> actressDebutYears(
        int scope, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<ChartValue> cupDistribution(
        int scope, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<WaistHipChartValue> waistHipDistribution(
        int scope, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<ChartValue> topDirectors(
        int scope, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<ChartValue> topMakers(
        int scope, QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<ChartValue> mostRecordedActresses(
        QString *errorMessage = nullptr, const QString &interfaceLocale = {}) const;
    [[nodiscard]] QVector<QDate> workAddedDates(QString *errorMessage = nullptr) const;
    [[nodiscard]] QVector<ActressBirthplace> actressBirthplaces(QString *errorMessage = nullptr) const;

private:
    [[nodiscard]] QVector<WeightedChartValue> workActressAges(
        int scope, const QSet<qint64> *workIds, QString *errorMessage) const;
    [[nodiscard]] QVector<ChartValue> workReleaseYears(
        int scope, const QSet<qint64> *workIds, QString *errorMessage) const;

    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
};

} // namespace darkeye
