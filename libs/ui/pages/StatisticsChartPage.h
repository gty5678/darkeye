#pragma once

#include "darkeye_ui/base/LazyWidget.h"
#include "services/WorkQueryService.h"

#include <QSqlDatabase>
#include <QPointer>
#include <functional>

namespace darkeye
{

class ThemeService;
class WorkFilter;

class StatisticsChartPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit StatisticsChartPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                                 ThemeService &themeService,
                                 QWidget *parent = nullptr, WorkFilter *workFilter = nullptr);
    StatisticsChartPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                        ThemeService &themeService, WorkQuery savedQuery,
                        QString collectionName, QString coverDirectory, QWidget *parent = nullptr);

    [[nodiscard]] QWidget *captureContent();
    void refreshWorkQuery();

private:
    void lazyLoad() override;
    void loadCollectionChart();

    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    ThemeService &m_themeService;
    QPointer<WorkFilter> m_workFilter;
    std::optional<WorkQuery> m_savedQuery;
    QString m_collectionName;
    WorkQueryContext m_collectionContext;
    std::function<void()> m_refreshWorkQuery;
    QWidget *m_chart = nullptr;
};

} // namespace darkeye
