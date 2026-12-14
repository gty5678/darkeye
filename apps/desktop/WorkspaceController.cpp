#include "WorkspaceController.h"
#include "WorkspaceCommands.h"
#include "PageRoutes.h"
#include "PageRegistry.h"
#include "app/Resources.h"
#include "utils/Documentation.h"
#include "ui/pages/DataQualityWidget.h"
#include "ui/pages/ForceDirectPage.h"
#include "ui/pages/InboxPage.h"
#include "ui/pages/PageScrollArea.h"
#include "ui/pages/HomePage.h"
#include "ui/pages/PersonDetailPage.h"
#include "ui/pages/PersonPage.h"
#include "ui/pages/PersonalDataPanels.h"
#include "ui/pages/StatisticsChartPage.h"
#include "ui/pages/ActressBirthplacePage.h"
#include "ui/pages/SettingsPage.h"
#include "ui/pages/ShelfPage.h"
#include "ui/pages/WorkPage.h"
#include "ui/pages/AddWorkTabPage3.h"
#include "ui/pages/LabelManagementWidget.h"
#include "ui/pages/MakerManagementWidget.h"
#include "ui/pages/PersonalRecordManagementWidget.h"
#include "ui/pages/SummaryQueryWidget.h"
#include "ui/pages/TagManagementWidget.h"
#include "ui/pages/WorkBatchStateWidget.h"
#include "ui/components/WorkFilter.h"
#include "darkeye_ui/base/LazyWidget.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "graph/GraphManager.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "ui/components/ActressWorkTimeline.h"
#include "ui/pages/ModifyActressPage.h"
#include "ui/pages/PersonEditorPage.h"

#include <QActionGroup>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QInputDialog>
#include <QJsonObject>
#include <QMenu>
#include <QMessageBox>
#include <QScopedValueRollback>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace darkeye
{
namespace
{
constexpr qsizetype recentWorkspaceLimit = 9;
const auto workspaceNameKey = QStringLiteral("workspace_name");

QString namedWorkspaceFilename(const QString &name)
{
    const auto hash = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(hash.toHex()) + QStringLiteral(".json");
}
bool isRecentEntityRoute(const QString &route)
{
    const auto view = QStringView(route);
    const auto slash = view.indexOf(u'/');
    if (slash <= 0) return false;
    const auto base = view.first(slash);
    return base != u"new"
        && base != u"setting" && base != u"search" && base != u"database" && base != u"person_graph"
        && base != u"manage_work" && base != u"actor_detail";
}

} // namespace

WorkspaceController::WorkspaceController(QWidget *host, ThemeService &theme, const settings::Paths &paths,
                                         QSqlDatabase publicDb, myads::WorkspaceWidget *workspace,
                                         PageRegistry *registry, WorkFilter *filter, WorkspaceSearch *search,
                                         QActionGroup *actions, graph::GraphManager *graphManager)
    : QObject(host), m_host(host), m_themeService(theme), m_paths(paths), m_publicDatabase(publicDb),
      m_workspace(workspace), m_registry(registry), m_workFilter(filter), m_globalSearch(search),
      m_shortcutActions(actions), m_graphManager(graphManager)
{
    connect(m_workspace, &myads::WorkspaceWidget::contentClosed, this,
            [this, filterHome = filter->parentWidget()](const QString &route) {
        m_recentlyActiveTabs.removeAll(route);
        if (m_routePages.value(route) == m_localGraphSource && m_localGraphSource) {
            m_localGraphSource.clear();
            updateLocalGraph();
        }
        if (route == QStringLiteral("local_graph")) m_localGraphPage.clear();
        if (route == QStringLiteral("timeline")) m_timelinePage.clear();
        if (m_timelineSource && m_timelineSource == m_routePages.value(route)) {
            m_timelineSource.clear();
            updateTimeline();
        }
        if (route == QStringLiteral("work_filters") && !m_workFilter->parentWidget())
            m_workFilter->setParent(filterHome);
        m_routePages.remove(route);
    });
    connect(m_workspace, &myads::WorkspaceWidget::tabContextMenuCreated, this,
            [this](QMenu *menu, const QString &route) {
        auto *detail = qobject_cast<PersonDetailPage *>(m_routePages.value(route).data());
        if (!detail || detail->currentPersonId() <= 0) return;
        const auto personRoute = QStringLiteral("actress_detail/%1").arg(detail->currentPersonId());
        menu->addSeparator();
        if (route != actressSwitchRoute) {
            menu->addAction(QCoreApplication::translate("Darkeye", "在切换页打开"), this, [this, personRoute] {
                navigateTo(personRoute, true, ActressOpenMode::Switching);
            });
        }
        menu->addAction(QCoreApplication::translate("Darkeye", "在独立页打开"), this, [this, personRoute] {
            navigateTo(personRoute, true, ActressOpenMode::Independent);
        });
    });
    // A click in another pane can activate the pane before selecting the clicked tab.
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged,
            this, &WorkspaceController::recordActiveTab, Qt::QueuedConnection);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged,
            this, &WorkspaceController::recordActiveTab, Qt::QueuedConnection);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged,
            this, &WorkspaceController::recordActiveTab, Qt::QueuedConnection);
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged,
            this, &WorkspaceController::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged,
            this, &WorkspaceController::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged,
            this, &WorkspaceController::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged,
            this, &WorkspaceController::updateTimelineFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged,
            this, &WorkspaceController::updateTimelineFocus);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged,
            this, &WorkspaceController::updateTimelineFocus);
    connect(m_globalSearch, &WorkspaceSearch::openRequested, this, &WorkspaceController::openWorkspaceSearchResult);
    connect(m_globalSearch, &WorkspaceSearch::independentActressRequested, this, [this](qint64 id) {
        navigateTo(QStringLiteral("actress_detail/%1").arg(id), true, ActressOpenMode::Independent);
    });
    bindPages();
}

void WorkspaceController::start()
{
    restoreWorkspace();
    recordActiveTab();

    m_workspaceSaveTimer = new QTimer(this);
    m_workspaceSaveTimer->setSingleShot(true);
    m_workspaceSaveTimer->setInterval(250);
    connect(m_workspaceSaveTimer, &QTimer::timeout, this, &WorkspaceController::saveWorkspace);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged, this, &WorkspaceController::scheduleWorkspaceSave);
    connect(m_workspace, &myads::WorkspaceWidget::layoutPreferencesChanged, this, &WorkspaceController::scheduleWorkspaceSave);
    connect(m_workspace, &myads::WorkspaceWidget::contentClosed, this, &WorkspaceController::scheduleWorkspaceSave);
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged, this, &WorkspaceController::scheduleWorkspaceSave);
}


bool WorkspaceController::requestClose()
{
    if (!m_workspace->requestWindowClose()) return false;
    if (m_workspaceSaveTimer) m_workspaceSaveTimer->stop();
    saveWorkspace();
    return true;
}

bool WorkspaceController::applyWorkPreview(const QString &serial, const QJsonObject &payload,
                                           const QSet<QString> &fields)
{
    AddWorkTabPage3 *matchingEditor = nullptr;
    for (const auto &page : std::as_const(m_routePages))
    {
        auto *editor = qobject_cast<AddWorkTabPage3 *>(page.data());
        if (!editor || editor->currentSerialNumber() != serial)
            continue;
        matchingEditor = editor;
        if (editor->isVisible())
            break;
    }
    if (matchingEditor)
    {
        matchingEditor->applyCrawledData(serial, payload, fields);
        return true;
    }
    return false;
}

bool WorkspaceController::applyActressCapture(const QJsonObject &payload)
{
    const auto actressId = payload.value(QStringLiteral("context")).toObject()
        .value(QStringLiteral("actress_id")).toVariant().toString().toLongLong();
    if (actressId <= 0 || payload.value(QStringLiteral("data")).toObject().isEmpty()
        || payload.contains(QStringLiteral("error")))
        return false;

    const auto route = QStringLiteral("modify_actress/%1").arg(actressId);
    auto *editor = qobject_cast<ModifyActressPage *>(m_routePages.value(route).data());
    if (!editor || !m_workspace->findPaneByContentId(route))
        return false;

    QString errorMessage;
    if (!editor->applyCapture(payload, &errorMessage)) {
        qWarning() << "Minnano actress capture ignored:" << errorMessage;
        return false;
    }
    navigateTo(route, false);
    return true;
}

void WorkspaceController::restoreWorkspace()
{
    const auto savedLayout = workspaceFile();
    const bool hasSavedLayout = QFile::exists(savedLayout);
    QString error;
    const bool restored = hasSavedLayout &&
        m_workspace->loadLayout(savedLayout,
            [this](const QJsonObject &descriptor) { return workspaceContent(descriptor); }, &error);
    if (!restored) {
        if (hasSavedLayout)
            qWarning() << "Workspace restore:" << (error.isEmpty() ? QStringLiteral("工作区布局为空") : error);
        if (!restoreWorkspacePreset(defaultWorkspacePreset.resource, defaultWorkspacePreset.openLeftSidebar,
                                    defaultWorkspacePreset.openRightSidebar,
                                    /*showFailureDialog=*/false))
            m_workspace->resetToSingleEmptyPane();
        return;
    }

    const auto *pane = m_workspace->activePane();
    if (pane && !pane->currentContentId().isEmpty())
        navigateTo(pane->currentContentId(), false);
}

void WorkspaceController::recordActiveTab()
{
    const auto *pane = m_workspace->activePane();
    if (!pane) return;
    const auto id = pane->currentContentId();
    if (id.isEmpty() || m_recentlyActiveTabs.value(0) == id) return;
    m_recentlyActiveTabs.removeAll(id);
    m_recentlyActiveTabs.prepend(id);
}

void WorkspaceController::returnToPreviousActiveTab()
{
    recordActiveTab();
    const auto *activePane = m_workspace->activePane();
    const auto currentId = activePane ? activePane->currentContentId() : QString();
    for (const auto &previousId : std::as_const(m_recentlyActiveTabs)) {
        if (previousId == currentId) continue;
        if (auto *pane = m_workspace->findPaneByContentId(previousId)) {
            if (!pane->setCurrentContentId(previousId)) continue;
            m_workspace->setActivePane(pane);
            pane->focusTabBar();
            return;
        }
    }
}

void WorkspaceController::openWorkspaceSearch(bool commands)
{
    if (commands) {
        m_globalSearch->open(WorkspaceSearch::Mode::Commands, {});
        return;
    }

    const QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
    const auto routes = settings.value(QStringLiteral("workspace/recentPages")).toStringList();
    QList<QPair<QString, QString>> recent;
    for (const auto &route : routes) {
        if (!isRecentEntityRoute(route)) continue;
        const auto base = route.section(u'/', 0, 0);
        QString title = settings.value(QStringLiteral("workspace/titles/") + route,
                                       m_registry->title(route)).toString();
        if (base == QStringLiteral("work_detail") || base == QStringLiteral("work_edit")) {
            const auto work = WorkRepository(m_publicDatabase).findById(route.section(u'/', 1, 1).toLongLong());
            if (!work || work->deleted) continue;
            title = base == QStringLiteral("work_edit")
                ? QCoreApplication::translate("Darkeye", "编辑 · ") + work->serialNumber : work->serialNumber;
        }
        if (title.isEmpty()) continue;
        recent.append({route, title});
        if (recent.size() == recentWorkspaceLimit) break;
    }
    m_globalSearch->open(WorkspaceSearch::Mode::Entities, std::move(recent));
}

void WorkspaceController::openWorkspaceSearchResult(const QString &route)
{
    if (route == saveWorkspaceCommand) {
        m_globalSearch->hide();
        saveNamedWorkspace();
        return;
    }
    if (route == loadWorkspaceCommand) {
        chooseSavedWorkspace(savedWorkspaceRoutePrefix);
        return;
    }
    if (route == deleteWorkspaceCommand) {
        chooseSavedWorkspace(deleteWorkspaceRoutePrefix);
        return;
    }
    if (route.startsWith(deleteWorkspaceRoutePrefix)) {
        m_globalSearch->hide();
        deleteNamedWorkspace(route.sliced(deleteWorkspaceRoutePrefix.size()));
        return;
    }
    if (route.startsWith(savedWorkspaceRoutePrefix)) {
        m_globalSearch->hide();
        loadNamedWorkspace(route.sliced(savedWorkspaceRoutePrefix.size()));
        return;
    }
    navigateTo(route, true, ActressOpenMode::Automatic, ShelfFilterPolicy::ResetToRandomIfExcluded);
}

void WorkspaceController::updateRemovedPersonDetails(qint64 sourceId, qint64 targetId)
{
    const auto routes = m_routePages.keys();
    for (const auto &route : routes) {
        auto *detail = qobject_cast<PersonDetailPage *>(m_routePages.value(route).data());
        if (!detail || detail->currentPersonId() != sourceId) continue;
        if (route == actressSwitchRoute) {
            if (targetId <= 0 || !detail->showPerson(targetId, false))
                detail->clearPerson();
            scheduleWorkspaceSave();
        } else if (auto *pane = m_workspace->findPaneByContentId(route)) {
            pane->removeContent(route);
        }
    }
}

void WorkspaceController::referenceRedirected(ReferenceKind kind, qint64 sourceId, qint64 targetId)
{
    m_registry->rememberWorkspaceRedirect(reference_schema::tableName(kind), sourceId, targetId);
    m_workFilter->redirectReference(kind, sourceId, targetId);
    const auto pages = m_routePages.values();
    for (const auto &page : pages) {
        if (auto *editor = qobject_cast<AddWorkTabPage3 *>(page.data()))
            editor->applyReferenceRedirect(kind, sourceId, targetId);
        else if (auto *shelf = qobject_cast<ShelfPage *>(page.data()))
            shelf->redirectReference(kind, sourceId, targetId);
    }
}

void WorkspaceController::refreshPersonalRecordPanels()
{
    if (auto *page = qobject_cast<StatisticsChartPage *>(m_routePages.value(QStringLiteral("chart")).data()))
        page->refreshWorkQuery();
    if (auto *page = qobject_cast<TopActressesPage *>(m_routePages.value(topActressesRoute).data()))
        page->refresh();
    if (auto *page = qobject_cast<RecordHeatmapPage *>(m_routePages.value(recordHeatmapRoute).data()))
        page->refresh();
}

void WorkspaceController::queueWorkspaceRefresh(WorkspaceChanges changes, qint64 workId)
{
    if (!m_pendingWorkspaceChanges)
        QTimer::singleShot(0, this, &WorkspaceController::refreshWorkspace);

    m_pendingWorkspaceChanges |= changes;
    if (changes.testFlag(WorksChanged)) {
        if (workId > 0)
            m_pendingChangedWorkIds.insert(workId);
        else
            m_refreshAllGraphWorks = true;
    }
}

void WorkspaceController::refreshWorkspace()
{
    const auto changes = std::exchange(m_pendingWorkspaceChanges, {});
    const auto changedWorkIds = std::exchange(m_pendingChangedWorkIds, {});
    const bool allWorks = std::exchange(m_refreshAllGraphWorks, false);
    const bool works = changes.testFlag(WorksChanged);
    const bool actresses = changes.testFlag(ActressesChanged);
    const bool actors = changes.testFlag(ActorsChanged);
    const bool people = actresses || actors;
    const bool tags = changes.testFlag(TagsChanged);
    const bool references = changes.testFlag(ReferencesChanged);
    const bool workFavorites = changes.testFlag(WorkFavoritesChanged);
    const bool actressFavorites = changes.testFlag(ActressFavoritesChanged);
    const bool workDataChanged = works || people || tags || references;
    if (tags || references) m_workFilter->refreshOptions(tags, references);

    // Closed routes are removed immediately, even when their widgets await deleteLater().
    const auto pages = m_routePages.values();
    for (const auto &page : pages) {
        auto *lazyPage = dynamic_cast<LazyWidget *>(page.data());
        if (!lazyPage || !lazyPage->isInitialized())
            continue;

        if (auto *workState = qobject_cast<WorkBatchStateWidget *>(lazyPage)) {
            if (works)
                workState->refresh();
        } else if (auto *home = qobject_cast<HomePage *>(lazyPage)) {
            if (works)
                home->refreshCovers();
        } else if (auto *workPage = qobject_cast<WorkPage *>(lazyPage)) {
            if (workDataChanged || workFavorites)
                workPage->refreshFromWorkspace(tags, references);
        } else if (auto *shelf = qobject_cast<ShelfPage *>(lazyPage)) {
            if (workDataChanged)
                shelf->refreshFromWorkspace(tags, references);
            else if (workFavorites)
                shelf->refreshCurrentFavorite();
        } else if (auto *personPage = qobject_cast<PersonPage *>(lazyPage)) {
            if (personPage->kind() == PersonKind::Actress ? actresses || actressFavorites : actors)
                personPage->refresh();
        } else if (auto *summary = qobject_cast<SummaryQueryWidget *>(lazyPage)) {
            if (workDataChanged)
                summary->refresh();
        } else if (auto *quality = qobject_cast<DataQualityWidget *>(lazyPage)) {
            if (workDataChanged)
                quality->invalidate();
        } else if (auto *detail = qobject_cast<PersonDetailPage *>(lazyPage)) {
            if ((actresses || works || tags || references) && detail->currentPersonId() > 0) {
                if (!detail->showPerson(detail->currentPersonId(), false))
                    detail->clearPerson();
            }
            else if (actressFavorites)
                detail->refreshFavorite();
        } else if (auto *editor = qobject_cast<AddWorkTabPage3 *>(lazyPage)) {
            if (people || tags)
                editor->refreshAssociations();
            if (references)
                editor->refreshReferences(true);
            if (works) {
                editor->refreshCompletions();
                editor->refreshWorkState();
            }
        } else if (auto *chart = qobject_cast<StatisticsChartPage *>(lazyPage)) {
            if (workDataChanged || workFavorites)
                chart->refreshWorkQuery();
        } else if (auto *birthplace = qobject_cast<ActressBirthplacePage *>(lazyPage)) {
            if (actresses)
                birthplace->refresh();
        } else if (auto *overview = qobject_cast<LibraryOverviewPage *>(lazyPage)) {
            if (works || people || tags || workFavorites || actressFavorites)
                overview->refresh();
        } else if (auto *topActresses = qobject_cast<TopActressesPage *>(lazyPage)) {
            if (works || actresses)
                topActresses->refresh();
        }
    }

    if ((workDataChanged && m_timelineSource)
        && (qobject_cast<PersonDetailPage *>(m_timelineSource.data())
            || qobject_cast<PersonEditorPage *>(m_timelineSource.data())))
        updateTimeline();

    if (works) {
        const auto *personPage = qobject_cast<PersonPage *>(m_localGraphSource.data());
        if (personPage && personPage->kind() == PersonKind::Actor) updateLocalGraph();
    }

    if (allWorks || people || tags || references || workFavorites || actressFavorites) {
        if (m_graphManager->isInitialized())
            m_graphManager->refresh();
        else
            m_graphManager->initialize();
    } else {
        for (qint64 workId : changedWorkIds)
            m_graphManager->scheduleRefreshWork(workId);
    }
}

void WorkspaceController::updateLocalGraphFocus()
{
    const auto *pane = m_workspace->activePane();
    if (!pane) return;
    const QString route = pane->currentContentId();
    const QString base = route.section(u'/', 0, 0);
    auto *page = pane->contentWidget(route);
    if (base == QStringLiteral("actress_detail") || base == QStringLiteral("modify_actress")
        || base == QStringLiteral("work_edit") || qobject_cast<WorkPage *>(page)
        || qobject_cast<PersonPage *>(page)
        || qobject_cast<ActressBirthplacePage *>(page)
        || qobject_cast<ShelfPage *>(page)) {
        m_localGraphSource = page;
        updateLocalGraph();
    } else if (route == QStringLiteral("local_graph") && !m_localGraphSource) {
        // The graph and its DVD source can share a pane, with the source tab hidden on restore.
        if (auto *shelf = qobject_cast<ShelfPage *>(pane->contentWidget(QStringLiteral("shelf")))) {
            m_localGraphSource = shelf;
            shelf->initialize();
            updateLocalGraph();
        }
    }
}

void WorkspaceController::updateLocalGraph()
{
    if (!m_localGraphPage || m_openingWorkFromGraph) return;
    if (!m_localGraphSource) {
        m_localGraphPage->showEmptyGraph();
        return;
    }

    if (auto *works = qobject_cast<WorkPage *>(m_localGraphSource.data())) {
        m_localGraphPage->showFilteredWorks(works->filteredWorkIds());
    } else if (auto *people = qobject_cast<PersonPage *>(m_localGraphSource.data())) {
        if (people->kind() == PersonKind::Actress)
            m_localGraphPage->showFilteredActresses(people->filteredPersonIds());
        else
            m_localGraphPage->showFilteredWorks(people->relatedWorkIds());
    } else if (auto *birthplace = qobject_cast<ActressBirthplacePage *>(m_localGraphSource.data())) {
        m_localGraphPage->showFilteredActresses(birthplace->selectedActressIds());
    } else if (auto *shelf = qobject_cast<ShelfPage *>(m_localGraphSource.data())) {
        if (shelf->isReturningToShelf()) return;
        const qint64 id = shelf->graphWorkId();
        if (id > 0) m_localGraphPage->setEgoGraph(QStringLiteral("w%1").arg(id));
        else m_localGraphPage->showFilteredWorks(shelf->filteredWorkIds());
    } else if (auto *detail = qobject_cast<PersonDetailPage *>(m_localGraphSource.data())) {
        const auto id = detail->currentPersonId();
        if (id > 0) m_localGraphPage->setEgoGraph(QStringLiteral("a%1").arg(id));
        else m_localGraphPage->showEmptyGraph();
    } else {
        const QString route = m_localGraphSource->property("workspaceRoute").toString();
        const QChar prefix = route.startsWith(QStringLiteral("work_edit/")) ? u'w' : u'a';
        m_localGraphPage->setEgoGraph(prefix + route.section(u'/', 1));
    }
}

void WorkspaceController::updateTimelineFocus()
{
    const auto sourceInPane = [](const myads::PaneWidget *pane) -> QWidget * {
        if (!pane) return nullptr;
        const QString route = pane->currentContentId();
        auto *page = pane->contentWidget(route);
        if (route.startsWith(QStringLiteral("actress_detail/"))
            || route.startsWith(QStringLiteral("modify_actress/"))
            || qobject_cast<WorkPage *>(page) || qobject_cast<ShelfPage *>(page))
            return page;
        return nullptr;
    };

    auto *source = sourceInPane(m_workspace->activePane());
    // A restored layout can start with the timeline active beside a source page.
    if (!source && !m_timelineSource && m_timelinePage) {
        for (const auto *pane : m_workspace->panes()) {
            source = sourceInPane(pane);
            if (source) break;
        }
    }
    if (!source || source == m_timelineSource) return;
    m_timelineSource = source;
    updateTimeline();
}

void WorkspaceController::updateTimeline()
{
    if (!m_timelinePage || !m_timelinePage->isInitialized()) return;
    auto *source = m_timelineSource.data();
    if (auto *works = qobject_cast<WorkPage *>(source)) {
        m_timelinePage->setFilteredWorks(works->filteredWorks());
    } else if (auto *shelf = qobject_cast<ShelfPage *>(source)) {
        const qint64 workId = shelf->focusedWorkId();
        if (workId <= 0) {
            m_timelinePage->setFilteredWorks(shelf->filteredWorks());
            return;
        }
        QList<PersonDetails> actresses;
        const auto work = WorkRepository(m_publicDatabase).findDetailsById(workId);
        if (work) {
            const PersonRepository people(m_publicDatabase);
            actresses.reserve(work->actresses.size());
            for (const auto &actress : work->actresses) {
                if (auto details = people.findDetails(PersonKind::Actress, actress.id))
                    actresses.append(std::move(*details));
            }
        }
        m_timelinePage->setActresses(actresses);
    } else {
        auto *detail = qobject_cast<PersonDetailPage *>(source);
        const auto personId = detail ? detail->currentPersonId()
            : source ? source->property("workspaceRoute").toString().section(u'/', 1).toLongLong() : 0;
        const auto details = source
            ? PersonRepository(m_publicDatabase).findDetails(PersonKind::Actress, personId)
            : std::nullopt;
        if (details) m_timelinePage->setActress(*details);
        else m_timelinePage->setWorks({});
    }
}

void WorkspaceController::connectShelfPage(ShelfPage *shelf)
{
    connect(shelf, &ShelfPage::filteredWorksChanged, this, [this, shelf] {
        if (m_timelineSource == shelf) updateTimeline();
    });
    connect(shelf, &ShelfPage::focusedWorkChanged, this, [this, shelf] {
        if (m_timelineSource == shelf) updateTimeline();

        const auto workId = shelf->focusedWorkId();
        auto *pane = m_workspace->findPaneByContentId(actressSwitchRoute);
        if (workId <= 0 || !pane) return;
        auto *detail = static_cast<PersonDetailPage *>(pane->contentWidget(actressSwitchRoute));
        const auto work = WorkRepository(m_publicDatabase).findDetailsById(workId);
        if (!work) return;
        const auto actressId = work->actresses.isEmpty() ? 0 : work->actresses.first().id;
        if (detail->currentPersonId() == actressId) return;
        if (actressId == 0) detail->clearPerson();
        else if (!detail->showPerson(actressId, false)) return;
        scheduleWorkspaceSave();
        if (m_localGraphSource == detail) updateLocalGraph();
        if (m_timelineSource == detail) updateTimeline();
    }, Qt::QueuedConnection);
    connect(shelf, &ShelfPage::graphContextChanged, this, [this, shelf] {
        if (m_localGraphSource == shelf) updateLocalGraph();
    }, Qt::QueuedConnection);
    connect(shelf, &ShelfPage::editRequested, this, &WorkspaceController::openWorkEditor);
    connect(shelf, &ShelfPage::workDeleted, this, [this](qint64 workId) {
        queueWorkspaceRefresh(WorksChanged, workId);
    });
    connect(shelf, &ShelfPage::favoriteChanged, this, [this] {
        queueWorkspaceRefresh(WorkFavoritesChanged);
    });
    connect(shelf, &ShelfPage::actressRequested, this, [this](qint64 personId) {
        openPerson(PersonKind::Actress, personId);
    });
    connect(shelf, &ShelfPage::actorRequested, this, [this](qint64 personId) {
        openPerson(PersonKind::Actor, personId);
    });
}

void WorkspaceController::showWorkInShelf(qint64 workId)
{
    if (workId > 0) navigateTo(QStringLiteral("work_detail/") + QString::number(workId));
}

void WorkspaceController::connectWorkPage(WorkPage *works)
{
    connect(works, &WorkPage::detailRequested, this, &WorkspaceController::showWorkInShelf);
    connect(works, &WorkPage::editRequested, this, &WorkspaceController::openWorkEditor);
    connect(works, &WorkPage::filteredWorksChanged, this, [this, works] {
        if (m_localGraphSource == works) updateLocalGraph();
        if (m_timelineSource == works) updateTimeline();
    });
}

void WorkspaceController::showWorkInShelfWithFilterFallback(qint64 workId)
{
    if (workId > 0)
        navigateTo(QStringLiteral("work_detail/") + QString::number(workId), true,
                   ActressOpenMode::Automatic, ShelfFilterPolicy::ResetToRandomIfExcluded);
}

void WorkspaceController::openPerson(PersonKind kind, qint64 id)
{
    if (id > 0) navigateTo((kind == PersonKind::Actress ? QStringLiteral("actress_detail/")
                         : QStringLiteral("actor_works/")) + QString::number(id));
}

void WorkspaceController::openWorkEditor(qint64 id)
{
    if (id > 0) navigateTo(QStringLiteral("work_edit/") + QString::number(id));
}

QString WorkspaceController::workspaceFile() const
{
    return QDir(QFileInfo(m_paths.settingsFile()).absolutePath()).filePath(QStringLiteral("workspace-v2.json"));
}

QString WorkspaceController::savedWorkspacesDirectory() const
{
    return QFileInfo(m_paths.settingsFile()).dir().filePath(QStringLiteral("saved-workspaces"));
}

void WorkspaceController::saveNamedWorkspace()
{
    const auto title = QCoreApplication::translate("Darkeye", "保存工作区");
    bool accepted = false;
    const auto name = QInputDialog::getText(m_host, title,
        QCoreApplication::translate("Darkeye", "工作区名称"), QLineEdit::Normal, {}, &accepted).trimmed();
    if (!accepted) return;
    if (name.isEmpty()) {
        QMessageBox::warning(m_host, title, QCoreApplication::translate("Darkeye", "请输入工作区名称"));
        return;
    }
    const auto path = QDir(savedWorkspacesDirectory()).filePath(namedWorkspaceFilename(name));
    if (QFile::exists(path) && QMessageBox::question(m_host, title,
            QCoreApplication::translate("Darkeye", "要覆盖已保存的工作区「%1」吗？").arg(name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    auto layout = workspaceLayout();
    layout.insert(workspaceNameKey, name);
    layout.insert(QStringLiteral("left_sidebar_open"), m_workspace->isSidebarOpen(myads::SidebarSide::Left));
    layout.insert(QStringLiteral("right_sidebar_open"), m_workspace->isSidebarOpen(myads::SidebarSide::Right));
    QString error;
    if (myads::saveLayoutAtomic(path, layout, &error)) {
        emit savedWorkspacesChanged();
        Toast::showSuccess(m_host, QCoreApplication::translate("Darkeye", "已保存工作区「%1」").arg(name), &m_themeService);
    } else {
        QMessageBox::warning(m_host, title, error);
    }
}

QStringList WorkspaceController::savedWorkspaceNames() const
{
    QStringList names;
    const QDir directory(savedWorkspacesDirectory());
    for (const auto &file : directory.entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
        const auto name = myads::loadLayoutFile(file.absoluteFilePath()).value(workspaceNameKey).toString();
        if (!name.isEmpty() && file.fileName() == namedWorkspaceFilename(name))
            names.append(name);
    }
    std::ranges::sort(names, [](const QString &left, const QString &right) {
        return QString::localeAwareCompare(left, right) < 0;
    });
    return names;
}

void WorkspaceController::chooseSavedWorkspace(const QString &routePrefix)
{
    QList<QPair<QString, QString>> entries;
    for (const auto &name : savedWorkspaceNames())
        entries.append({routePrefix + name, name});
    m_globalSearch->open(WorkspaceSearch::Mode::SavedWorkspaces, std::move(entries));
}

void WorkspaceController::deleteNamedWorkspace(const QString &name)
{
    const auto title = QCoreApplication::translate("Darkeye", "删除工作区");
    QMessageBox confirmation(QMessageBox::Question, title,
            QCoreApplication::translate("Darkeye", "要删除已保存的工作区「%1」吗？").arg(name),
            QMessageBox::Yes | QMessageBox::No, m_host);
    confirmation.setTextFormat(Qt::PlainText);
    confirmation.setDefaultButton(QMessageBox::No);
    if (confirmation.exec() != QMessageBox::Yes) return;

    QFile file(QDir(savedWorkspacesDirectory()).filePath(namedWorkspaceFilename(name)));
    if (file.remove()) {
        emit savedWorkspacesChanged();
        Toast::showSuccess(m_host, QCoreApplication::translate("Darkeye", "已删除工作区「%1」").arg(name), &m_themeService);
    } else {
        QMessageBox::warning(m_host, title, file.errorString());
    }
}

void WorkspaceController::loadNamedWorkspace(const QString &name)
{
    QString error;
    const auto path = QDir(savedWorkspacesDirectory()).filePath(namedWorkspaceFilename(name));
    const auto layout = myads::loadLayoutFile(path, &error);
    std::optional<qint64> switchActressId;
    if (error.isEmpty() && m_workspace->restoreLayout(layout, [this, &switchActressId](const QJsonObject &descriptor) {
            auto content = workspaceContent(descriptor);
            if (content && content->contentId == actressSwitchRoute)
                switchActressId = descriptor.value(QStringLiteral("actress_id")).toString().toLongLong();
            return content;
        }, &error)) {
        m_workspace->setSidebarOpen(myads::SidebarSide::Left, layout.value(QStringLiteral("left_sidebar_open")).toBool());
        m_workspace->setSidebarOpen(myads::SidebarSide::Right, layout.value(QStringLiteral("right_sidebar_open")).toBool());
        if (switchActressId) {
            auto *detail = qobject_cast<PersonDetailPage *>(m_routePages.value(actressSwitchRoute).data());
            const auto route = m_registry->resolveWorkspaceRoute(QStringLiteral("actress_detail/%1").arg(*switchActressId));
            const auto personId = route.section(u'/', 1, 1).toLongLong();
            if (detail && detail->currentPersonId() != personId) {
                if (personId <= 0 || !detail->showPerson(personId, false))
                    detail->clearPerson();
            }
        }
    } else if (!error.isEmpty()) {
        QMessageBox::warning(m_host, QCoreApplication::translate("Darkeye", "加载工作区失败"), error);
    }
}

std::optional<myads::ContentConfig> WorkspaceController::workspaceContent(const QJsonObject &descriptor)
{
    const auto route = descriptor.value(QStringLiteral("content_id")).toString();
    if (route == newWorkRoute) return std::nullopt;
    const bool existingPage = !m_routePages.value(route).isNull();
    auto *page = ensurePage(route, descriptor.value(QStringLiteral("actress_id")).toString().toLongLong());
    if (!page) return std::nullopt;
    if (!existingPage && page != m_workFilter) page->setParent(nullptr);
    myads::ContentConfig config{.contentId = route, .widget = page, .title = page->windowTitle()};
    if (page == m_workFilter) config.closePolicy = myads::ClosePolicy::KeepAlive;
    return config;
}

bool WorkspaceController::restoreWorkspacePreset(const QString &resource, bool openLeftSidebar, bool openRightSidebar,
                                        bool showFailureDialog)
{
    initializeResources();
    QString error;
    if (m_workspace->loadLayout(resource, [this](const QJsonObject &descriptor) {
            return workspaceContent(descriptor);
        }, &error)) {
        m_workspace->setSidebarOpen(myads::SidebarSide::Left, openLeftSidebar);
        m_workspace->setSidebarOpen(myads::SidebarSide::Right, openRightSidebar);
        return true;
    }
    if (error.isEmpty()) return false;
    if (showFailureDialog)
        QMessageBox::warning(m_host, QCoreApplication::translate("Darkeye", "恢复预设工作区布局失败"), error);
    else
        qWarning() << "Workspace preset restore:" << error;
    return false;
}

void WorkspaceController::closeCurrentTab()
{
    auto *pane = m_workspace->activePane();
    if (pane) pane->removeContent(pane->currentContentId());
}

void WorkspaceController::bindPages()
{
    connect(m_registry, &PageRegistry::navigationRequested, this, [this](const QString &id) { navigateTo(id); });
    connect(m_registry, &PageRegistry::pickerRequested, this, [this](WorkspaceSearch::Mode mode) {
        m_globalSearch->open(mode, {});
    });
    connect(m_registry, &PageRegistry::shelfPageCreated, this, &WorkspaceController::connectShelfPage);
    connect(m_registry, &PageRegistry::workPageCreated, this, &WorkspaceController::connectWorkPage);
    connect(m_registry, &PageRegistry::personPageCreated, this, [this](PersonPage *people) {
        const bool isActress = people->kind() == PersonKind::Actress;
        connect(people, &PersonPage::editRequested, this, &WorkspaceController::openPersonEditor);
        connect(people, &PersonPage::filteredPeopleChanged, this, [this, people] {
            if (m_localGraphSource == people) updateLocalGraph();
        });
        if (isActress) {
            connect(people, &PersonPage::detailRequested, this, [this](PersonKind, qint64 id, const QString &name) {
                if (id <= 0) return;
                openPerson(PersonKind::Actress, id);
                if (!name.trimmed().isEmpty()) m_workFilter->filterByActress(name);
            });
        } else {
            connect(people, &PersonPage::detailRequested, this, &WorkspaceController::openPerson);
        }
    });
    connect(m_registry, &PageRegistry::personDetailPageCreated, this, [this](PersonDetailPage *detail) {
        connect(detail, &PersonDetailPage::editRequested, this, &WorkspaceController::openPersonEditor);
        connect(detail, &PersonDetailPage::workRequested, this, &WorkspaceController::showWorkInShelfWithFilterFallback);
        connect(detail, &PersonDetailPage::favoriteChanged, this, [this] {
            queueWorkspaceRefresh(ActressFavoritesChanged);
        });
    });
    connect(m_registry, &PageRegistry::personEditorPageCreated, this, [this](PersonEditorPage *editor) {
        connect(editor, &PersonEditorPage::personSaved, this, [this](PersonKind kind, qint64) {
            queueWorkspaceRefresh(kind == PersonKind::Actress ? ActressesChanged : ActorsChanged);
        });
        connect(editor, &PersonEditorPage::workLinkRequested, this, &WorkspaceController::showWorkInShelfWithFilterFallback);
        connect(editor, &PersonEditorPage::actressLinkRequested, this, [this](qint64 actressId) {
            openPerson(PersonKind::Actress, actressId);
        });
        connect(editor, &PersonEditorPage::personViewRequested, this,
                [this](PersonKind requestedKind, qint64 personId) {
                    openPerson(requestedKind, personId);
                });
        connect(editor, &PersonEditorPage::personDeleted, this,
                [this, editor](PersonKind deletedKind, qint64 personId) {
                    const bool actress = deletedKind == PersonKind::Actress;
                    const QString editorRoute = editor->property("workspaceRoute").toString();
                    const QString listRoute = actress ? QStringLiteral("actress") : QStringLiteral("actor");
                    if (actress) updateRemovedPersonDetails(personId);
                    else m_workFilter->updateRemovedActor(personId);
                    m_registry->rememberWorkspaceRedirect(actress ? QStringLiteral("actress_detail") : QStringLiteral("actor_works"),
                                              personId, 0);
                    m_registry->rememberWorkspaceRedirect(actress ? QStringLiteral("modify_actress") : QStringLiteral("modify_actor"),
                                              personId, 0);
                    queueWorkspaceRefresh(actress ? ActressesChanged : ActorsChanged);
                    navigateTo(listRoute);
                    if (auto *pane = m_workspace->findPaneByContentId(editorRoute))
                        pane->removeContent(editorRoute);
                });
        connect(editor, &PersonEditorPage::personRedirected, this,
                [this, editor](PersonKind kind, qint64 sourceId, qint64 targetId) {
                    const bool actress = kind == PersonKind::Actress;
                    const QString sourceRoute = editor->property("workspaceRoute").toString();
                    const QString targetRoute = (actress ? QStringLiteral("modify_actress/")
                                                         : QStringLiteral("modify_actor/")) + QString::number(targetId);
                    m_registry->rememberWorkspaceRedirect(targetRoute.section(u'/', 0, 0), sourceId, targetId);
                    m_registry->rememberWorkspaceRedirect(actress ? QStringLiteral("actress_detail") : QStringLiteral("actor_works"),
                                              sourceId, targetId);
                    if (!actress) m_workFilter->updateRemovedActor(sourceId, targetId);
                    if (auto *targetEditor = qobject_cast<PersonEditorPage *>(m_routePages.value(targetRoute).data()))
                        targetEditor->refreshRedirectedPerson(kind, targetId);
                    const auto pages = m_routePages.values();
                    for (const auto &page : pages)
                        if (auto *workEditor = qobject_cast<AddWorkTabPage3 *>(page.data()))
                            workEditor->applyPersonRedirect(kind, sourceId, targetId);
                    queueWorkspaceRefresh(actress ? (WorkspaceChanges(ActressesChanged) | ActressFavoritesChanged | WorksChanged)
                                                  : (WorkspaceChanges(ActorsChanged) | WorksChanged));
                    openPersonEditor(kind, targetId);
                    if (auto *pane = m_workspace->findPaneByContentId(sourceRoute))
                        pane->removeContent(sourceRoute);
                    if (actress) updateRemovedPersonDetails(sourceId, targetId);
                });
        connect(editor, &PersonEditorPage::closeRequested, this, [this, editor] {
            auto route = editor->property("workspaceRoute").toString();
            if (auto *pane = m_workspace->findPaneByContentId(route)) pane->removeContent(route);
        });
    });
    connect(m_registry, &PageRegistry::addWorkTabPage3Created, this, [this](AddWorkTabPage3 *editor) {
        connect(editor, &AddWorkTabPage3::workSaved, this,
                [this, editor](qint64 workId, bool created) {
                    queueWorkspaceRefresh(WorksChanged, workId);
                    if (!created) {
                        const auto route = editor->property("workspaceRoute").toString();
                        const auto title = QCoreApplication::translate("Darkeye", "编辑 · ") + editor->currentSerialNumber();
                        editor->setWindowTitle(title);
                        if (auto *pane = m_workspace->findPaneByContentId(route))
                            pane->setContentTitle(route, title);
                        return;
                    }
                    QTimer::singleShot(0, this, [this, source = QPointer(editor), workId] {
                        if (source && m_routePages.value(newWorkRoute) == source) {
                            openWorkEditor(workId);
                            if (auto *pane = m_workspace->findPaneByContentId(newWorkRoute))
                                pane->removeContent(newWorkRoute);
                        }
                    });
                });
        connect(editor, &AddWorkTabPage3::coverEditorRequested, this, [this, editor](qint64 workId) {
            const auto route = coverEditorRoutePrefix + QString::number(workId);
            auto *pane = m_workspace->findPaneByContentId(route);
            if (!pane) {
                pane = paneForNewTab();
                if (!pane) return;
                auto *page = editor->createCoverEditor(workId, [this, route] {
                    if (auto *coverPane = m_workspace->findPaneByContentId(route))
                        coverPane->removeContent(route);
                });
                if (!page) return;
                if (!m_workspace->fillPane(pane, {.contentId = route, .widget = page, .title = page->windowTitle()})) {
                    delete page;
                    return;
                }
            }
            pane->setCurrentContentId(route);
            m_workspace->setActivePane(pane);
        });
        connect(editor, &AddWorkTabPage3::referencesChanged, this,
                [this] { queueWorkspaceRefresh(ReferencesChanged); });
        connect(editor, &AddWorkTabPage3::tagsChanged, this,
                [this] { queueWorkspaceRefresh(TagsChanged); });
        connect(editor, &AddWorkTabPage3::peopleChanged, this, [this](PersonKind kind) {
            queueWorkspaceRefresh(kind == PersonKind::Actress ? ActressesChanged : ActorsChanged);
        });
        connect(editor, &AddWorkTabPage3::actressesCreated, this, &WorkspaceController::enqueueActressSyncs);
        connect(editor, &AddWorkTabPage3::workLinkRequested, this, &WorkspaceController::showWorkInShelfWithFilterFallback);
        connect(editor, &AddWorkTabPage3::personEditRequested, this, &WorkspaceController::openPersonEditor);
        connect(editor, &AddWorkTabPage3::personDetailRequested, this,
                [this](PersonKind kind, qint64 id) { openPerson(kind, id); });
        connect(editor, &AddWorkTabPage3::actressLinkRequested, this, [this](qint64 actressId) {
            openPerson(PersonKind::Actress, actressId);
        });
    });
    connect(m_registry, &PageRegistry::tagManagementWidgetCreated, this, [this](TagManagementWidget *page) {
        const auto refreshTags = [this] { queueWorkspaceRefresh(TagsChanged); };
        connect(page, &TagManagementWidget::tagsChanged, this, refreshTags);
        connect(page, &TagManagementWidget::tagTypesChanged, this, refreshTags);
    });
    connect(m_registry, &PageRegistry::makerManagementWidgetCreated, this, [this](MakerManagementWidget *page) {
        const auto refreshReferences = [this] { queueWorkspaceRefresh(ReferencesChanged); };
        connect(page, &MakerManagementWidget::referencesChanged, this, refreshReferences);
        connect(page, &MakerManagementWidget::prefixesChanged, this, refreshReferences);
        connect(page, &MakerManagementWidget::referenceRedirected, this, &WorkspaceController::referenceRedirected);
    });
    connect(m_registry, &PageRegistry::labelManagementWidgetCreated, this, [this](LabelManagementWidget *page) {
        connect(page, &LabelManagementWidget::referencesChanged, this,
                [this] { queueWorkspaceRefresh(ReferencesChanged); });
        connect(page, &LabelManagementWidget::referenceRedirected, this, &WorkspaceController::referenceRedirected);
    });
    connect(m_registry, &PageRegistry::dataQualityWidgetCreated, this, [this](DataQualityWidget *page) {
        connect(page, &DataQualityWidget::workRequested, this, [this](qint64 id, const QString &field) {
            openWorkEditor(id);
            const auto route = QStringLiteral("work_edit/") + QString::number(id);
            if (auto *editor = qobject_cast<AddWorkTabPage3 *>(m_routePages.value(route).data()))
                editor->focusField(field);
        });
        connect(page, &DataQualityWidget::personRequested, this, &WorkspaceController::openPersonEditor);
        connect(page, &DataQualityWidget::tagRequested, this, [this](qint64 id) {
            const auto route = QStringLiteral("manage_tags");
            navigateTo(route);
            if (auto *tags = qobject_cast<TagManagementWidget *>(m_routePages.value(route).data()))
                tags->openTag(id);
        });
        connect(page, &DataQualityWidget::maintenancePageRequested, this,
                [this](const QString &route) { navigateTo(route); });
    });
    connect(m_registry, &PageRegistry::workBatchStateWidgetCreated, this, [this](WorkBatchStateWidget *page) {
        connect(page, &WorkBatchStateWidget::worksChanged, this,
                [this] { queueWorkspaceRefresh(WorksChanged); });
    });
    connect(m_registry, &PageRegistry::actressBirthplacePageCreated, this, [this](ActressBirthplacePage *page) {
        connect(page, &ActressBirthplacePage::selectedActressIdsChanged, this, [this, page] {
            if (m_localGraphSource == page) updateLocalGraph();
        });
    });
    connect(m_registry, &PageRegistry::actressWorkTimelineCreated, this, [this](ActressWorkTimeline *timeline) {
        m_timelinePage = timeline;
        connect(timeline, &ActressWorkTimeline::initialized, this, &WorkspaceController::updateTimeline);
    });
    connect(m_registry, &PageRegistry::forceDirectPageCreated, this, [this](ForceDirectPage *graph) {
        const auto openDvd = [this](qint64 workId, bool expand) {
            {
                // Shelf activation and filter resets can both update the graph before the work is selected.
                const QScopedValueRollback openingWork(m_openingWorkFromGraph, true);
                navigateTo(QStringLiteral("work_detail/%1").arg(workId), true,
                           ActressOpenMode::Automatic, ShelfFilterPolicy::ClearIfExcluded, expand);
            }
            updateLocalGraph();
        };
        connect(graph, &ForceDirectPage::workRequested, this,
                [openDvd](qint64 workId) { openDvd(workId, true); }, Qt::QueuedConnection);
        connect(graph, &ForceDirectPage::dvdBrowseRequested, this,
                [openDvd](qint64 workId) { openDvd(workId, false); }, Qt::QueuedConnection);
        connect(graph, &ForceDirectPage::workEditRequested, this, &WorkspaceController::openWorkEditor,
                Qt::QueuedConnection);
        connect(graph, &ForceDirectPage::actressEditRequested, this,
                [this](qint64 id) { openPersonEditor(PersonKind::Actress, id); }, Qt::QueuedConnection);
        connect(graph, &ForceDirectPage::actressRequested, this, [this](qint64 actressId) {
            openPerson(PersonKind::Actress, actressId);
        });
        graph->setObjectName(QStringLiteral("LocalGraphPage"));
        m_localGraphPage = graph;
        updateLocalGraph();
    });
    connect(m_registry, &PageRegistry::openWorkspaceSearchResult, this, &WorkspaceController::openWorkspaceSearchResult);
    connect(m_registry, &PageRegistry::openWorkEditor, this, &WorkspaceController::openWorkEditor);
    connect(m_registry, &PageRegistry::openManualActressCapture, this, &WorkspaceController::openManualActressCapture);
    connect(m_registry, &PageRegistry::openPerson, this, &WorkspaceController::openPerson);
    connect(m_registry, &PageRegistry::openPersonEditor, this, &WorkspaceController::openPersonEditor);
    connect(m_registry, &PageRegistry::showWorkInShelfWithFilterFallback, this, &WorkspaceController::showWorkInShelfWithFilterFallback);
    connect(m_registry, &PageRegistry::refreshPersonalRecordPanels, this, &WorkspaceController::refreshPersonalRecordPanels);
}

QWidget *WorkspaceController::ensurePage(const QString &routeName, qint64 switchActressId)
{
    if (m_routePages.value(routeName)) return m_routePages.value(routeName);
    auto *widget = m_registry->create(routeName, switchActressId);
    if (!widget || widget == m_workFilter) return widget;
    widget->setParent(m_host);
    m_routePages.insert(routeName, widget);
    return widget;
}

myads::PaneWidget *WorkspaceController::paneForNewTab() const
{
    auto *pane = m_workspace->activePane();
    return m_workspace->isSidebar(pane) ? m_workspace->rootPane() : pane;
}

void WorkspaceController::navigateTo(const QString &requestedRoute, bool recordRecent, ActressOpenMode actressMode,
                            ShelfFilterPolicy shelfFilter, bool expandDvd)
{
    const QString routeName = recordRecent ? m_registry->resolveWorkspaceRoute(requestedRoute) : requestedRoute;
    if (routeName == lockAllActressAvatarsRoute) {
        m_globalSearch->hide();
        QString error;
        const auto locked = PersonRepository(m_publicDatabase).lockAllActressAvatars(&error);
        if (!locked) {
            Toast::showError(m_host, error, &m_themeService);
            return;
        }
        for (auto *editor : m_host->findChildren<ModifyActressPage *>())
            editor->markAvatarLocked();
        Toast::showSuccess(m_host, QCoreApplication::translate("Darkeye", "所有女优头像已锁定，本次新增 %1 人")
                                     .arg(*locked), &m_themeService);
        return;
    }
    if (routeName == batchCoverUpscaleRoute) {
        m_globalSearch->hide();
        emit batchCoverUpscaleRequested();
        return;
    }
    for (const auto &preset : workspacePresets) {
        if (routeName == preset.command) {
            m_globalSearch->hide();
            restoreWorkspacePreset(preset.resource, preset.openLeftSidebar, preset.openRightSidebar);
            return;
        }
    }
    if (routeName == QStringLiteral("setting")) {
        emit settingsRequested();
        return;
    }
    if (dialogNavigationActions.contains(routeName)) {
        m_globalSearch->hide();
        m_shortcutActions->findChild<QAction *>(routeName)->trigger();
        return;
    }
    if (routeName == QStringLiteral("open_help")) {
        m_shortcutActions->findChild<QAction *>(routeName)->trigger();
        return;
    }
    if (routeName == QStringLiteral("open_github")) {
        QDesktopServices::openUrl(utils::projectRepositoryUrl());
        return;
    }
    if (routeName == QStringLiteral("open_changelog")) {
        QDesktopServices::openUrl(utils::changelogUrl());
        return;
    }
    const auto settingsCommandPrefix = SettingsDialog::workspaceCommandPrefix;
    if (routeName.startsWith(settingsCommandPrefix)) {
        m_globalSearch->hide();
        emit settingsCommandRequested(routeName.sliced(settingsCommandPrefix.size()));
        return;
    }
    const auto base = routeName.section(u'/', 0, 0);
    const auto argument = routeName.section(u'/', 1);
    const auto reference = shelfReferenceRoutes.constFind(base);
    const bool filtersReference = reference != shelfReferenceRoutes.cend();
    const bool filtersDirector = base == QStringLiteral("director");
    const bool filtersActor = base == QStringLiteral("actor_works");
    const bool opensWork = base == QStringLiteral("work_detail");
    const bool opensShelf = opensWork || filtersReference || filtersDirector || filtersActor;
    std::optional<Work> work;
    std::optional<PersonSummary> actor;
    QString recentTitle;
    QString director;
    qint64 referenceId = 0;
    if (opensWork) {
        const auto workId = argument.toLongLong();
        if (workId <= 0) return;
        work = WorkRepository(m_publicDatabase).findById(workId);
        if (!work || work->deleted) return;
        recentTitle = work->serialNumber;
    } else if (filtersReference) {
        referenceId = argument.toLongLong();
        if (referenceId <= 0) return;
        const WorkRepository works(m_publicDatabase);
        const auto options = (works.*reference->options)();
        const auto option = std::find_if(options.cbegin(), options.cend(), [referenceId](const NamedIdOption &value) {
            return value.id == referenceId;
        });
        if (option == options.cend()) return;
        recentTitle = QCoreApplication::translate("Darkeye", reference->title) + QStringLiteral(" · ") + option->name;
    } else if (filtersDirector) {
        director = QUrl::fromPercentEncoding(argument.toLatin1());
        if (director.trimmed().isEmpty()) return;
        recentTitle = QCoreApplication::translate("Darkeye", "导演 · ") + director;
    } else if (filtersActor) {
        const auto actorId = argument.toLongLong();
        if (actorId <= 0) return;
        PersonSearch query;
        query.kind = PersonKind::Actor;
        query.includedIds = {actorId};
        query.restrictToIncludedIds = true;
        query.limit = 1;
        const auto matches = PersonRepository(m_publicDatabase).search(query);
        if (matches.isEmpty()) return;
        actor = matches.first();
        recentTitle = QCoreApplication::translate("Darkeye", "男演员 · ") + actor->name;
    }
    auto pageRoute = opensShelf ? QStringLiteral("shelf") : routeName;
    qint64 switchActressId = 0;
    if (routeName == QStringLiteral("actress_detail")) {
        pageRoute = actressSwitchRoute;
    } else if (recordRecent && base == QStringLiteral("actress_detail")) {
        const auto actressId = argument.toLongLong();
        if (actressId <= 0) return;
        if (actressMode == ActressOpenMode::Switching
            || (actressMode == ActressOpenMode::Automatic && m_workspace->findPaneByContentId(actressSwitchRoute))) {
            pageRoute = actressSwitchRoute;
            switchActressId = actressId;
        } else if (m_workspace->findPaneByContentId(pageRoute)) {
            pageRoute += u'/' + QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
    }
    auto *widget = ensurePage(pageRoute);
    if (!widget) return;
    if (work) {
        auto *shelf = static_cast<ShelfPage *>(widget);
        if (!shelf->containsWork(work->id)) {
            if (shelfFilter == ShelfFilterPolicy::Keep) return;
            if (shelfFilter == ShelfFilterPolicy::ResetToRandomIfExcluded)
                shelf->resetWorkFilters(WorkSortOrder::Random);
            else
                shelf->resetWorkFilters();
            if (!shelf->containsWork(work->id)) return;
        }
    }
    auto *pane = m_workspace->findPaneByContentId(pageRoute);
    if (switchActressId > 0) {
        auto *detail = static_cast<PersonDetailPage *>(widget);
        if (detail->currentPersonId() != switchActressId) {
            if (!detail->showPerson(switchActressId)) return;
            scheduleWorkspaceSave();
            if (m_localGraphSource == detail) updateLocalGraph();
            if (m_timelineSource == detail) updateTimeline();
        }
        recentTitle = detail->currentPersonName();
    }
    if (!pane) {
        pane = paneForNewTab();
        myads::ContentConfig config{.contentId = pageRoute, .widget = widget, .title = widget->windowTitle()};
        if (widget == m_workFilter) config.closePolicy = myads::ClosePolicy::KeepAlive;
        if (!m_workspace->fillPane(pane, config)) return;
    }
    pane->setCurrentContentId(pageRoute);
    m_workspace->setActivePane(pane);
    if (m_workspace->isSidebar(pane)) pane->focusTabBar();
    if (opensShelf) {
        auto *shelf = static_cast<ShelfPage *>(widget);
        if (work && !shelf->showWork(work->id, expandDvd))
            return;
        if (filtersReference) (shelf->*reference->apply)(referenceId);
        if (filtersDirector) shelf->filterByDirector(director);
        if (actor) shelf->filterByActor(actor->id, actor->name);
    }
    if (recordRecent && isRecentEntityRoute(routeName)) {
        QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
        auto recent = settings.value(QStringLiteral("workspace/recentPages")).toStringList();
        recent.removeAll(routeName);
        recent.prepend(routeName);
        qsizetype entities = 0;
        recent.removeIf([&](const QString &route) {
            if (isRecentEntityRoute(route) && ++entities <= recentWorkspaceLimit) return false;
            settings.remove(QStringLiteral("workspace/titles/") + route);
            return true;
        });
        settings.setValue(QStringLiteral("workspace/recentPages"), recent);
        settings.setValue(QStringLiteral("workspace/titles/") + routeName,
                          recentTitle.isEmpty() ? widget->windowTitle() : recentTitle);
    }
    if (auto *chart = qobject_cast<StatisticsChartPage *>(widget))
        chart->initialize();
}

void WorkspaceController::openPersonEditor(PersonKind kind, qint64 personId)
{
    if (personId > 0) navigateTo((kind == PersonKind::Actress ? QStringLiteral("modify_actress/")
        : QStringLiteral("modify_actor/")) + QString::number(personId));
}

void WorkspaceController::scheduleWorkspaceSave()
{
    if (m_workspaceSaveTimer) m_workspaceSaveTimer->start();
}

QJsonObject WorkspaceController::workspaceLayout() const
{
    return m_workspace->layoutDocument([](const myads::PaneWidget *pane, const QString &route) {
        if (route.startsWith(coverEditorRoutePrefix) || route == newWorkRoute)
            return QJsonObject{};
        QJsonObject descriptor{{QStringLiteral("content_id"), route}};
        if (route == actressSwitchRoute) {
            auto *detail = qobject_cast<PersonDetailPage *>(pane->contentWidget(route));
            if (detail) descriptor.insert(QStringLiteral("actress_id"), QString::number(detail->currentPersonId()));
        }
        return descriptor;
    });
}

void WorkspaceController::saveWorkspace() const
{
    QString error;
    if (!myads::saveLayoutAtomic(workspaceFile(), workspaceLayout(), &error))
        qWarning() << "Workspace save:" << error;
}

} // namespace darkeye
