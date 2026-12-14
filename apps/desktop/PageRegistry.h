#pragma once

#include "settings/Paths.h"
#include "WorkspaceSelection.h"
#include "ui/components/WorkspaceSearch.h"
#include "domain/Person.h"

#include <QSqlDatabase>
#include <functional>

class QActionGroup;

namespace darkeye
{
namespace graph { class GraphManager; }
class DataChangeNotifier;
class CrawlerScheduler;
class CrawlerPersistenceService;
class ThemeService;
class WorkFilter;
class ShelfPage;
class WorkPage;
class PersonPage;
class PersonDetailPage;
class PersonEditorPage;
class AddWorkTabPage3;
class TagManagementWidget;
class MakerManagementWidget;
class LabelManagementWidget;
class DataQualityWidget;
class WorkBatchStateWidget;
class ActressWorkTimeline;
class ForceDirectPage;

class PageRegistry final : public QObject
{
    Q_OBJECT
public:
    PageRegistry(ThemeService &theme, const settings::Paths &paths, QSqlDatabase publicDb,
                 QSqlDatabase privateDb, WorkFilter *filter, graph::GraphManager *graphManager,
                 CrawlerScheduler *scheduler, CrawlerPersistenceService *persistence,
                 QActionGroup *actions, DataChangeNotifier &changes, QObject *parent);

    QString title(const QString &route) const { return m_routeTitles.value(route); }
    QMap<QString, QString> workspaceCommandPages() const;
    QString resolveWorkspaceRoute(const QString &route) const;
    void rememberWorkspaceRedirect(const QString &base, qint64 sourceId, qint64 targetId);
    QWidget *create(const QString &routeName, qint64 switchActressId);

signals:
    void sourceCreated(QWidget *page, const SelectionProvider &provider);
    void selectionChanged(QWidget *page, SelectionChannel channel);
    void navigationRequested(const QString &id);
    void pickerRequested(WorkspaceSearch::Mode mode);
    void shelfPageCreated(ShelfPage *shelf);
    void workPageCreated(WorkPage *works);
    void personPageCreated(PersonPage *people);
    void personDetailPageCreated(PersonDetailPage *detail);
    void personEditorPageCreated(PersonEditorPage *editor);
    void addWorkTabPage3Created(AddWorkTabPage3 *editor);
    void tagManagementWidgetCreated(TagManagementWidget *page);
    void makerManagementWidgetCreated(MakerManagementWidget *page);
    void labelManagementWidgetCreated(LabelManagementWidget *page);
    void dataQualityWidgetCreated(DataQualityWidget *page);
    void workBatchStateWidgetCreated(WorkBatchStateWidget *page);
    void actressWorkTimelineCreated(ActressWorkTimeline *timeline);
    void forceDirectPageCreated(ForceDirectPage *graph);
    void openWorkspaceSearchResult(const QString &route);
    void openWorkEditor(qint64 id);
    void openManualActressCapture(qint64 id, const QUrl &url);
    void openPerson(PersonKind kind, qint64 id);
    void openPersonEditor(PersonKind kind, qint64 id);
    void showWorkInShelfWithFilterFallback(qint64 id);

private:
    void registerShelf(ShelfPage *shelf, bool primary);
    using Factory = std::function<QWidget *(const QString &, QWidget *)>;
    QWidget *createPage(const QString &id, QWidget *parent);
    QWidget *createCollectionManagementPage(QWidget *parent);

    ThemeService &m_themeService;
    const settings::Paths &m_paths;
    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    WorkFilter *m_workFilter;
    graph::GraphManager *m_graphManager;
    CrawlerScheduler *m_crawlerScheduler;
    CrawlerPersistenceService *m_crawlerPersistence;
    QActionGroup *m_shortcutActions;
    DataChangeNotifier &m_changes;
    QMap<QString, QString> m_routeTitles;
    QMap<QString, Factory> m_factories;
};
} // namespace darkeye
