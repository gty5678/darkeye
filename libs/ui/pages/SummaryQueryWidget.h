#pragma once

#include "darkeye_ui/base/LazyWidget.h"
#include "domain/Person.h"

#include <QSqlDatabase>
#include <QWidget>

class QComboBox;
class QSqlQueryModel;
class QSortFilterProxyModel;
class QStyledItemDelegate;
class QTableView;

namespace darkeye
{

class ThemeService;
class ModelSearchBar;

/** Searchable and exportable work and person summaries. */
class SummaryQueryWidget final : public LazyWidget
{
    Q_OBJECT

public:
    explicit SummaryQueryWidget(QSqlDatabase database, ThemeService &themes,
                                QWidget *parent = nullptr);

    void refresh();

signals:
    void workRequested(qint64 workId);
    void personEditRequested(PersonKind kind, qint64 personId);

private:
    void lazyLoad() override;
    void clearCompletenessPresentation();
    void loadQuery();
    void exportCsv();

    QSqlDatabase m_database;
    ThemeService &m_themes;
    QComboBox *m_queryType = nullptr;
    ModelSearchBar *m_searchBar = nullptr;
    QTableView *m_table = nullptr;
    QSqlQueryModel *m_model = nullptr;
    QSortFilterProxyModel *m_filterModel = nullptr;
    QStyledItemDelegate *m_completenessDelegate = nullptr;
    QStyledItemDelegate *m_editDelegate = nullptr;
    int m_completenessBitsColumn = -1;
    int m_completenessScoreColumn = -1;
};

} // namespace darkeye
