#pragma once

#include "darkeye_ui/base/LazyWidget.h"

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

    [[nodiscard]] QWidget *captureContent();
    void refreshWorkQuery();
    void refreshActressBirthplaces();

private:
    void lazyLoad() override;

    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    ThemeService &m_themeService;
    QPointer<WorkFilter> m_workFilter;
    std::function<void()> m_refreshWorkQuery;
    std::function<void()> m_refreshActressBirthplaces;
    QWidget *m_chart = nullptr;
};

} // namespace darkeye
