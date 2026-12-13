#pragma once

#include "darkeye_ui/base/LazyWidget.h"
#include "domain/Person.h"

#include <QList>
#include <QSqlDatabase>
#include <array>

class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTableWidget;

namespace darkeye
{

class EmptyState;
class WorkCompletenessBitsDelegate;

class DataQualityWidget final : public LazyWidget
{
    Q_OBJECT

public:
    explicit DataQualityWidget(QSqlDatabase database, QString coverDirectory,
                               QString fanartDirectory, QWidget *parent = nullptr);
    void invalidate();

signals:
    void workRequested(qint64 id, const QString &field);
    void personRequested(PersonKind kind, qint64 id);
    void tagRequested(qint64 id);
    void maintenancePageRequested(const QString &route);

protected:
    void showEvent(QShowEvent *event) override;

private:
    enum Issue { Dates, Titles, Runtimes, Images, Duplicates, Tags, Unlinked, Broken, Incomplete, IssueCount };
    enum Target { None, Work, Actress, Actor, Tag };
    struct Entry {
        QString name;
        QString detail;
        Target target = None;
        qint64 id = 0;
        QString field = {};
    };

    void lazyLoad() override;
    void scan();
    void showIssue();
    void openEntry(int row);

    QSqlDatabase m_database;
    QString m_coverDirectory;
    QString m_fanartDirectory;
    std::array<QList<Entry>, IssueCount> m_entries;
    std::array<QLabel *, 3> m_metrics{};
    QListWidget *m_issues = nullptr;
    QTableWidget *m_details = nullptr;
    WorkCompletenessBitsDelegate *m_completenessDelegate = nullptr;
    QStackedWidget *m_results = nullptr;
    EmptyState *m_emptyState = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_edit = nullptr;
    bool m_dirty = true;
    QString m_error;
};

} // namespace darkeye
