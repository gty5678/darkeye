#pragma once

#include "darkeye_ui/base/LazyWidget.h"
#include "domain/Person.h"

#include <QModelIndex>
#include <QSqlDatabase>
#include <QWidget>

class QComboBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QSqlQueryModel;
class QSortFilterProxyModel;
class QStyledItemDelegate;
class QTableView;

namespace darkeye
{

class ThemeService;

/** Work, actress, and actor summary queries with links to their editors. */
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

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void lazyLoad() override;
    void clearCompletenessPresentation();
    void loadQuery();
    void exportCsv();
    void performSearch(const QString &text);
    void navigateSearch(int offset);

    QSqlDatabase m_database;
    ThemeService &m_themes;
    QComboBox *m_queryType = nullptr;
    QLineEdit *m_search = nullptr;
    QLabel *m_searchResult = nullptr;
    QPushButton *m_previousSearch = nullptr;
    QPushButton *m_nextSearch = nullptr;
    QTableView *m_table = nullptr;
    QSqlQueryModel *m_model = nullptr;
    QSortFilterProxyModel *m_filterModel = nullptr;
    QStyledItemDelegate *m_completenessDelegate = nullptr;
    QStyledItemDelegate *m_editDelegate = nullptr;
    int m_completenessBitsColumn = -1;
    int m_completenessScoreColumn = -1;
    QModelIndexList m_searchResults;
    int m_currentSearchResult = -1;
};

} // namespace darkeye
