#pragma once

#include "database/repositories/ReferenceRepository.h"
#include "ui/pages/ShelfPage.h"

namespace darkeye
{
inline const auto actressSwitchRoute = QStringLiteral("actress_detail/switch");
inline const auto newWorkRoute = QStringLiteral("new_work");
inline const auto collectionManagementRoute = QStringLiteral("manage_collection");
inline const auto libraryOverviewRoute = QStringLiteral("library_overview");
inline const auto topActressesRoute = QStringLiteral("top_actresses");
inline const auto recordHeatmapRoute = QStringLiteral("record_heatmap");
inline const auto actressBirthplaceRoute = QStringLiteral("actress_birthplace");

struct ShelfReferenceRoute
{
    ReferenceKind kind;
    const char *title;
    QList<NamedIdOption> (WorkRepository::*options)() const;
    void (ShelfPage::*apply)(qint64);
};

inline const QMap<QString, ShelfReferenceRoute> shelfReferenceRoutes{
    {QStringLiteral("maker"), {ReferenceKind::Maker, QT_TRANSLATE_NOOP("Darkeye", "片商"), &WorkRepository::makerOptions, &ShelfPage::filterByMaker}},
    {QStringLiteral("label"), {ReferenceKind::Label, QT_TRANSLATE_NOOP("Darkeye", "厂牌"), &WorkRepository::labelOptions, &ShelfPage::filterByLabel}},
    {QStringLiteral("series"), {ReferenceKind::Series, QT_TRANSLATE_NOOP("Darkeye", "系列"), &WorkRepository::seriesOptions, &ShelfPage::filterBySeries}},
};

} // namespace darkeye
