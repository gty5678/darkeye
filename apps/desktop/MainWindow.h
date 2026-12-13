#pragma once

#include "settings/Paths.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "domain/Person.h"
#include "settings/Settings.h"
#include "graph/GraphManager.h"
#include "crawler/CrawlerScheduler.h"
#include "services/CrawlerPersistenceService.h"
#include "services/ActressSyncService.h"

#include <QElapsedTimer>
#include <QFlags>
#include <QMainWindow>
#include <QMap>
#include <QQueue>
#include <QSqlDatabase>
#include <QSet>
#include <QPointer>

#include <array>
#include <memory>
#include <optional>

class QAction;
class QActionGroup;
class QComboBox;
class QLabel;
class QJsonObject;
class QNetworkAccessManager;
class QPushButton;
class QVBoxLayout;
class QTimer;
class QUrl;

namespace darkeye
{

namespace myads { struct ContentConfig; class PaneWidget; class WorkspaceWidget; }
class IconButton;
class WorkspaceSearch;
class BatchCoverUpscale;
class SettingsDialog;
class ActressWorkTimeline;
class PersonDetailPage;
class ShelfPage;
class WorkFilter;
class WorkPage;
class ForceDirectPage;
class LocalApiServer;
enum class ReferenceKind;

class MainWindow final : public QMainWindow
{
public:
    explicit MainWindow(ThemeService &themeService,
                        QSqlDatabase publicDatabase = {}, QSqlDatabase privateDatabase = {},
                        settings::Paths paths = {},
                        QWidget *parent = nullptr);

    void showInitial();
    /// Connects the HTTP bridge after both the window and local API are constructed.
    void setLocalApiServer(LocalApiServer &api);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
#ifdef Q_OS_WIN
    bool event(QEvent *event) override;
#endif
#ifdef Q_OS_MACOS
    void showEvent(QShowEvent *event) override;
#endif
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void buildUi();
    QWidget *buildNavigationBar(QWidget *parent);
    IconButton *addNavigationButton(QVBoxLayout *column, const QString &id,
                                    const QString &title, const QString &icon);
    void refreshSavedWorkspaceButtons();
    QList<IconButton *> orderedNavigationButtons(const AppSettings &settings) const;
    void updateNavigationBar(const AppSettings &settings);
    void updateSidebarSettings(const AppSettings &settings);
    void openPerson(PersonKind kind, qint64 personId);
    void openManualActressCapture(qint64 actressId, const QUrl &url);
    void openWorkEditor(qint64 workId);
    void closeCurrentTab();
    void recordActiveTab();
    void returnToPreviousActiveTab();
    void restoreWorkspace();
    bool restoreWorkspacePreset(const QString &resource, bool openLeftSidebar, bool openRightSidebar,
                                bool showFailureDialog = true);
    QString workspaceFile() const;
    QString savedWorkspacesDirectory() const;
    QStringList savedWorkspaceNames() const;
    void saveNamedWorkspace();
    void chooseSavedWorkspace(const QString &routePrefix);
    void loadNamedWorkspace(const QString &name);
    void deleteNamedWorkspace(const QString &name);
    QJsonObject workspaceLayout() const;
    std::optional<myads::ContentConfig> workspaceContent(const QJsonObject &descriptor);
    void scheduleWorkspaceSave();
    void saveWorkspace() const;
#ifdef Q_OS_MACOS
    void updateMacTitleBarBackground();
#endif
#ifdef Q_OS_WIN
    void updateNativeTitleBarColors();
#endif
    void registerPage(const QString &menuTitle, const QString &routeName);
    QWidget *createCollectionManagementPage(QWidget *parent);
    QWidget *createPage(const QString &routeName, QWidget *parent);
    QWidget *ensurePage(const QString &routeName, qint64 switchActressId = 0);
    QMap<QString, QString> workspaceCommandPages() const;
    void ensureSettingsDialog();
    void openSettings();
    void startBatchCoverUpscale();
    void populateThemeSelector();
    void changeTheme(int index);
    enum class ActressOpenMode { Automatic, Switching, Independent };
    enum class ShelfFilterPolicy { Keep, ClearIfExcluded, ResetToRandomIfExcluded };
    void navigateTo(const QString &routeName, bool recordRecent = true,
                    ActressOpenMode actressMode = ActressOpenMode::Automatic,
                    ShelfFilterPolicy shelfFilter = ShelfFilterPolicy::Keep, bool expandDvd = true);
    void openPersonEditor(PersonKind kind, qint64 personId);
    [[nodiscard]] QString resolveWorkspaceRoute(const QString &route) const;
    void rememberWorkspaceRedirect(const QString &base, qint64 sourceId, qint64 targetId);
    void updateRemovedPersonDetails(qint64 sourceId, qint64 targetId = 0);
    void referenceRedirected(ReferenceKind kind, qint64 sourceId, qint64 targetId);
    enum WorkspaceChange {
        WorksChanged = 0x01,
        ActressesChanged = 0x02,
        ActorsChanged = 0x04,
        TagsChanged = 0x08,
        ReferencesChanged = 0x10,
        WorkFavoritesChanged = 0x20,
        ActressFavoritesChanged = 0x40,
    };
    Q_DECLARE_FLAGS(WorkspaceChanges, WorkspaceChange)
    void queueWorkspaceRefresh(WorkspaceChanges changes, qint64 workId = 0);
    void refreshWorkspace();
    void connectShelfPage(ShelfPage *shelf);
    void connectWorkPage(WorkPage *works);
    void updateLocalGraphFocus();
    void updateLocalGraph();
    void updateTimelineFocus();
    void updateTimeline();
    void refreshPersonalRecordPanels();
    void showWorkInShelf(qint64 workId);
    void showWorkInShelfWithFilterFallback(qint64 workId);
    void registerApplicationActions();
    [[nodiscard]] QWidget *activeBrowsePage() const;
    void scrollActiveBrowsePage(int direction);
    [[nodiscard]] QWidget *activePersonCapturePage() const;
    void captureActivePersonPage();
    [[nodiscard]] myads::PaneWidget *paneForNewTab() const;
    void openWorkspaceSearch(bool commands);
    void openWorkspaceSearchResult(const QString &route);
    void updatePopupBackdrop(const QWidget *hiding);
    void startNextActressSync();
    void enqueueActressSyncs(const QList<qint64> &actressIds);

    ThemeService &m_themeService;
    settings::Paths m_paths;
    BatchCoverUpscale *m_batchCoverUpscale = nullptr;
    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    std::unique_ptr<graph::GraphManager> m_graphManager;
    std::unique_ptr<CrawlerScheduler> m_crawlerScheduler;
    std::unique_ptr<CrawlerPersistenceService> m_crawlerPersistence;
    std::unique_ptr<ActressSyncService> m_backgroundActressSync;
    QQueue<qint64> m_pendingActressSyncs;
    QSet<qint64> m_pendingActressSyncIds;
    QWidget *m_navigationBar = nullptr;
    QLabel *m_navigationHint = nullptr;
    QList<IconButton *> m_navigationButtons;
    QVBoxLayout *m_savedWorkspaceButtonsLayout = nullptr;
    myads::WorkspaceWidget *m_workspace = nullptr;
    QTimer *m_workspaceSaveTimer = nullptr;
    WorkFilter *m_workFilter = nullptr;
    WorkspaceSearch *m_globalSearch = nullptr;
    QWidget *m_popupBackdrop = nullptr;
    QActionGroup *m_shortcutActions = nullptr;
    QList<QAction *> m_navigationActions;
    QSet<QAction *> m_repeatingTextActions;
    QElapsedTimer m_navigationPrefix;
    std::array<QKeyCombination, 4> m_navigationKeys;
    qsizetype m_navigationKeyCount = 0;
    QStringList m_recentlyActiveTabs;
    QPointer<ShelfPage> m_shelfPage;
    QPointer<ForceDirectPage> m_localGraphPage;
    QPointer<QWidget> m_localGraphSource;
    bool m_openingWorkFromGraph = false;
    QPointer<ActressWorkTimeline> m_timelinePage;
    QPointer<QWidget> m_timelineSource;
    QNetworkAccessManager *m_manualCaptureNetwork = nullptr;
    QPointer<SettingsDialog> m_settingsDialog;
    QPointer<QComboBox> m_themeSelector;
    WorkspaceChanges m_pendingWorkspaceChanges;
    QSet<qint64> m_pendingChangedWorkIds;
    bool m_refreshAllGraphWorks = false;
    QMap<QString, QString> m_routeTitles;
    QMap<QString, QPointer<QWidget>> m_routePages;
};

} // namespace darkeye
