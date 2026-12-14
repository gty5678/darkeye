#pragma once

#include "domain/Person.h"
#include "settings/Paths.h"

#include <QMap>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSqlDatabase>
#include <optional>

class QActionGroup;
class QTimer;
class QWidget;

namespace darkeye
{
namespace graph { class GraphManager; }
namespace myads { struct ContentConfig; class PaneWidget; class WorkspaceWidget; }
class ActressWorkTimeline;
class ForceDirectPage;
class DataChangeNotifier;
class PageRegistry;
class ShelfPage;
class ThemeService;
class WorkFilter;
class WorkPage;
class WorkspaceSearch;
enum class ReferenceKind;

class WorkspaceController final : public QObject
{
    Q_OBJECT
public:
    WorkspaceController(QWidget *host, ThemeService &theme, const settings::Paths &paths, QSqlDatabase publicDb,
                        myads::WorkspaceWidget *workspace, PageRegistry *registry, WorkFilter *filter,
                        WorkspaceSearch *search, QActionGroup *actions, graph::GraphManager *graphManager,
                        DataChangeNotifier &changes);
    void start();
    bool requestClose();
    bool applyWorkPreview(const QString &serial, const QJsonObject &payload, const QSet<QString> &fields);
    bool applyActressCapture(const QJsonObject &payload);
    void closeCurrentTab();
    void returnToPreviousActiveTab();
    void saveNamedWorkspace();
    QStringList savedWorkspaceNames() const;
    void loadNamedWorkspace(const QString &name);
    void deleteNamedWorkspace(const QString &name);
    enum class ActressOpenMode { Automatic, Switching, Independent };
    enum class ShelfFilterPolicy { Keep, ClearIfExcluded, ResetToRandomIfExcluded };
    void navigateTo(const QString &routeName, bool recordRecent = true,
                    ActressOpenMode actressMode = ActressOpenMode::Automatic,
                    ShelfFilterPolicy shelfFilter = ShelfFilterPolicy::Keep, bool expandDvd = true);
    void openWorkspaceSearch(bool commands);

signals:
    void savedWorkspacesChanged();
    void settingsRequested();
    void settingsCommandRequested(const QString &command);
    void batchCoverUpscaleRequested();
    void openManualActressCapture(qint64 id, const QUrl &url);
    void enqueueActressSyncs(const QList<qint64> &ids);

private:
    void openPerson(PersonKind kind, qint64 personId);
    void openWorkEditor(qint64 workId);
    void recordActiveTab();
    void restoreWorkspace();
    bool restoreWorkspacePreset(const QString &resource, bool openLeftSidebar, bool openRightSidebar,
                                bool showFailureDialog = true);
    QString workspaceFile() const;
    QString savedWorkspacesDirectory() const;
    void chooseSavedWorkspace(const QString &routePrefix);
    QJsonObject workspaceLayout() const;
    std::optional<myads::ContentConfig> workspaceContent(const QJsonObject &descriptor);
    void scheduleWorkspaceSave();
    void saveWorkspace() const;
    void bindPages();
    QWidget *ensurePage(const QString &routeName, qint64 switchActressId = 0);
    void openPersonEditor(PersonKind kind, qint64 personId);
    void updateRemovedPersonDetails(qint64 sourceId, qint64 targetId = 0);
    void referenceRedirected(ReferenceKind kind, qint64 sourceId, qint64 targetId);
    void connectShelfPage(ShelfPage *shelf);
    void connectWorkPage(WorkPage *works);
    void updateLocalGraphFocus();
    void updateLocalGraph();
    void updateTimelineFocus();
    void updateTimeline();
    void showWorkInShelf(qint64 workId);
    void showWorkInShelfWithFilterFallback(qint64 workId);
    [[nodiscard]] myads::PaneWidget *paneForNewTab() const;
    void openWorkspaceSearchResult(const QString &route);

    QWidget *m_host;
    ThemeService &m_themeService;
    const settings::Paths &m_paths;
    QSqlDatabase m_publicDatabase;
    myads::WorkspaceWidget *m_workspace;
    PageRegistry *m_registry;
    WorkFilter *m_workFilter;
    WorkspaceSearch *m_globalSearch;
    QActionGroup *m_shortcutActions;
    DataChangeNotifier &m_changes;
    QTimer *m_workspaceSaveTimer = nullptr;
    QStringList m_recentlyActiveTabs;
    QPointer<ForceDirectPage> m_localGraphPage;
    QPointer<QWidget> m_localGraphSource;
    bool m_openingWorkFromGraph = false;
    QPointer<ActressWorkTimeline> m_timelinePage;
    QPointer<QWidget> m_timelineSource;
    QMap<QString, QPointer<QWidget>> m_routePages;
};

} // namespace darkeye
