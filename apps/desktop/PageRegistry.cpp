#include "PageRegistry.h"
#include "DataChangeNotifier.h"
#include "PageRoutes.h"
#include "WorkspaceCommands.h"
#include "ui/pages/SettingsPage.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ui/pages/AvPage.h"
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
#include "crawler/CrawlerScheduler.h"
#include "ui/components/ActressWorkTimeline.h"
#include "ui/components/WorkspaceSearch.h"
#include "ui/pages/ModifyActorPage.h"
#include "ui/pages/ModifyActressPage.h"
#include "ui/pages/PersonEditorPage.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/layouts/FlowLayout.h"
#include "services/capture/CrawlerPersistenceService.h"
#include "services/graph/GraphManager.h"

#include <QActionGroup>
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QVBoxLayout>
#include <QUrl>

namespace darkeye
{
namespace
{
template<typename Page, typename Refresh>
void watch(DataChangeNotifier &changes, Page *page, Refresh refresh)
{
    QObject::connect(&changes, &DataChangeNotifier::changed, page, [page, refresh](const DataChangeSet &batch) {
        if (page->isInitialized()) refresh(page, batch);
    });
}

void watchShelf(DataChangeNotifier &changes, ShelfPage *shelf)
{
    watch(changes, shelf, [](ShelfPage *page, const DataChangeSet &batch) {
        if (batch.workData())
            page->refreshFromWorkspace(batch.has(TagsChanged), batch.has(ReferencesChanged));
        else if (batch.has(WorkFavoritesChanged) || batch.has(PersonalRecordsChanged))
            page->refreshCurrentFavorite();
    });
}
} // namespace

using Kind = WorkspaceSelection::Kind;
using Scope = WorkspaceSelection::Scope;

void PageRegistry::registerShelf(ShelfPage *shelf, bool primary)
{
    watchShelf(m_changes, shelf);
    SelectionProvider provider;
    provider.graph = [shelf] {
        if (shelf->isReturningToShelf()) return WorkspaceSelection{.scope = Scope::Hold};
        const auto id = shelf->graphWorkId();
        return id > 0 ? WorkspaceSelection::single(Kind::Work, id)
                      : WorkspaceSelection::nodes(Kind::Work, shelf->filteredWorkIds());
    };
    provider.timeline = [shelf] {
        const auto id = shelf->focusedWorkId();
        return id > 0 ? WorkspaceSelection::single(Kind::Work, id)
                      : WorkspaceSelection::filtered(shelf->filteredWorks());
    };
    if (primary) provider.prepareOnRestore = [shelf] { shelf->initialize(); };
    emit sourceCreated(shelf, provider);
    connect(shelf, &ShelfPage::filteredWorksChanged, this, [this, shelf] {
        emit selectionChanged(shelf, SelectionChannel::Timeline);
    });
    connect(shelf, &ShelfPage::graphContextChanged, this, [this, shelf = QPointer(shelf)] {
        if (shelf) emit selectionChanged(shelf, SelectionChannel::Graph);
    }, Qt::QueuedConnection);
    emit shelfPageCreated(shelf);
}

PageRegistry::PageRegistry(ThemeService &theme, const settings::Paths &paths, QSqlDatabase publicDb,
                           QSqlDatabase privateDb, WorkFilter *filter, graph::GraphManager *graphManager,
                           CrawlerScheduler *scheduler, CrawlerPersistenceService *persistence,
                           QActionGroup *actions, DataChangeNotifier &changes, QObject *parent)
    : QObject(parent), m_themeService(theme), m_paths(paths), m_publicDatabase(publicDb),
      m_privateDatabase(privateDb), m_workFilter(filter), m_graphManager(graphManager),
      m_crawlerScheduler(scheduler), m_crawlerPersistence(persistence), m_shortcutActions(actions),
      m_changes(changes)
{
    const auto personFactory = [this](const QString &routeName, QWidget *parent) -> QWidget * {
        const bool isActress = routeName == QStringLiteral("actress");
        auto *people = new PersonPage(
            isActress ? PersonKind::Actress : PersonKind::Actor, m_publicDatabase, m_privateDatabase,
            m_themeService, isActress ? m_paths.actressImageDirectory() : m_paths.actorImageDirectory(),
            parent);
        watch(m_changes, people, [](PersonPage *page, const DataChangeSet &batch) {
            if (batch.people() || (page->kind() == PersonKind::Actress && batch.has(ActressFavoritesChanged)))
                page->refresh();
            if (batch.has(WorksChanged) || batch.has(WorkFavoritesChanged) || batch.has(PersonalRecordsChanged))
                page->refreshWorkCounts(batch.has(WorksChanged));
        });
        emit sourceCreated(people, {[people, isActress] {
            return WorkspaceSelection::nodes(isActress ? Kind::Actress : Kind::Actor, people->filteredPersonIds());
        }, {}, {}});
        connect(people, &PersonPage::filteredPeopleChanged, this, [this, people] {
            emit selectionChanged(people, SelectionChannel::Graph);
        });
        emit personPageCreated(people);
        return people;
    };
    const auto personEditorFactory = [this](const QString &routeName, QWidget *parent) -> QWidget * {
        const PersonKind kind = routeName == QStringLiteral("modify_actress")
            ? PersonKind::Actress : PersonKind::Actor;
        const QString imageDirectory = kind == PersonKind::Actress
            ? m_paths.actressImageDirectory() : m_paths.actorImageDirectory();
        PersonEditorPage *editor = nullptr;
        if (kind == PersonKind::Actress)
        {
            auto *actressEditor = new ModifyActressPage(
                m_publicDatabase, m_themeService, imageDirectory, parent,
                m_paths.workCoverDirectory(), m_paths.actressNavButtonsFile(), m_privateDatabase.databaseName());
            connect(actressEditor, &ModifyActressPage::manualCaptureRequested,
                    this, &PageRegistry::openManualActressCapture);
            editor = actressEditor;
        }
        else
        {
            editor = new ModifyActorPage(
                m_publicDatabase, m_themeService, imageDirectory, parent,
                m_paths.workCoverDirectory(), m_paths.actorNavButtonsFile());
        }
        editor->enableLayoutPersistence(QDir(m_paths.dataDirectory()).filePath(
            routeName + QStringLiteral("_workspace_layout.json")));
        emit personEditorPageCreated(editor);
        return editor;
    };
    const auto workEditFactory = [this](const QString &routeName, QWidget *parent) -> QWidget * {
        auto *editor = new AddWorkTabPage3(m_publicDatabase, m_themeService, *m_crawlerScheduler,
                                          m_paths.workCoverDirectory(), m_paths.fanartDirectory(),
                                          settings::crawler().coverFetchApiUrl, parent,
                                          m_paths.actressImageDirectory(), m_paths.actorImageDirectory());
        watch(m_changes, editor, [](AddWorkTabPage3 *page, const DataChangeSet &batch) {
            if (batch.people() || batch.has(TagsChanged)) page->refreshAssociations();
            if (batch.has(ReferencesChanged)) page->refreshReferences(true);
            if (batch.workContent()) {
                page->refreshCompletions();
                page->refreshWorkState(batch.allResources || batch.resourceIds.contains(page->workId()));
            }
        });
        editor->setWorkCreationEnabled(routeName == newWorkRoute);
        if (m_privateDatabase.isOpen())
            editor->setPrivateDatabasePath(m_privateDatabase.databaseName());
        emit addWorkTabPage3Created(editor);
        return editor;
    };
    const auto referenceFactory = [this](const QString &routeName, QWidget *parent) -> QWidget * {
        const auto kind = routeName == QStringLiteral("manage_labels") ? ReferenceKind::Label : ReferenceKind::Series;
        auto *page = new LabelManagementWidget(kind, m_publicDatabase, m_themeService, parent);
        watch(m_changes, page, [](LabelManagementWidget *page, const DataChangeSet &batch) {
            if (batch.has(ReferencesChanged)) page->refreshIfClean();
        });
        connect(page, &LabelManagementWidget::referenceRedirected, this, &PageRegistry::referenceRedirected);
        return page;
    };
    const auto workStateFactory = [this](const QString &routeName, QWidget *parent) -> QWidget * {
        const bool recycleBin = routeName == QStringLiteral("manage_trash");
        auto *page = new WorkBatchStateWidget(recycleBin ? WorkStateMode::RecycleBin : WorkStateMode::Active,
                                              m_publicDatabase, m_themeService,
                                              recycleBin ? m_paths.workCoverDirectory() : QString(),
                                              recycleBin ? m_paths.fanartDirectory() : QString(), parent);
        watch(m_changes, page, [](WorkBatchStateWidget *page, const DataChangeSet &batch) {
            if (batch.workContent()) page->refresh();
        });
        return page;
    };
    const auto add = [this](const QString &id, const QString &title, Factory factory,
                            Entry entry = Entry::Page, bool restorable = true) {
        m_pages.insert(id, PageDescriptor{title, std::move(factory), entry, restorable});
    };
    add(QStringLiteral("home"), QCoreApplication::translate("Darkeye", "作品展厅"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *home = new HomePage(m_publicDatabase, m_paths.workCoverDirectory(), m_themeService, parent);
        watch(m_changes, home, [](HomePage *page, const DataChangeSet &batch) {
            if (batch.workContent()) page->refreshCovers();
        });
        connect(home, &HomePage::detailRequested, this, &PageRegistry::showWorkInShelfWithFilterFallback);
        connect(home, &HomePage::editRequested, this, &PageRegistry::openWorkEditor);
        return home;
    });
    add(QStringLiteral("mutiwork"), QCoreApplication::translate("Darkeye", "平铺浏览"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *works = new WorkPage(m_publicDatabase, m_themeService,
                                   m_paths.workCoverDirectory(), m_privateDatabase, parent, m_workFilter);
        watch(m_changes, works, [](WorkPage *page, const DataChangeSet &batch) {
            if (batch.workData() || batch.has(WorkFavoritesChanged) || batch.has(PersonalRecordsChanged))
                page->refreshFromWorkspace(batch.has(TagsChanged), batch.has(ReferencesChanged));
        });
        emit sourceCreated(works, {
            [works] {
                return works->hasAppliedFilter() ? WorkspaceSelection::nodes(Kind::Work, works->filteredWorkIds())
                                                 : WorkspaceSelection{};
            },
            [works] {
                return works->hasAppliedFilter() ? WorkspaceSelection::filtered(works->filteredWorks())
                                                 : WorkspaceSelection{};
            }, {}});
        connect(works, &WorkPage::filteredWorksChanged, this, [this, works] {
            emit selectionChanged(works, SelectionChannel::Both);
        });
        emit workPageCreated(works);
        return works;
    });
    add(QStringLiteral("shelf"), QCoreApplication::translate("Darkeye", "DVD 浏览"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *shelf = new ShelfPage(m_publicDatabase, m_privateDatabase, m_themeService,
                                    m_paths.workCoverDirectory(),
                                    m_paths.fanartDirectory(), parent, m_workFilter);
        registerShelf(shelf, true);
        return shelf;
    });
    add(QStringLiteral("actress"), QCoreApplication::translate("Darkeye", "女演员"),
        personFactory);
    add(QStringLiteral("actor"), QCoreApplication::translate("Darkeye", "男演员"),
        personFactory);
    add(QStringLiteral("chart"), QCoreApplication::translate("Darkeye", "统计"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new StatisticsChartPage(m_publicDatabase, m_privateDatabase, m_themeService, parent, m_workFilter);
        watch(m_changes, page, [](StatisticsChartPage *page, const DataChangeSet &batch) {
            if (batch.workData() || batch.has(WorkFavoritesChanged) || batch.has(PersonalRecordsChanged))
                page->refreshWorkQuery();
        });
        return page;
    });
    add(actressBirthplaceRoute, QCoreApplication::translate("Darkeye", "出身地分布"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new ActressBirthplacePage(m_publicDatabase, m_themeService, parent);
        watch(m_changes, page, [](ActressBirthplacePage *page, const DataChangeSet &batch) {
            if (batch.actresses()) page->refresh();
        });
        connect(page, &ActressBirthplacePage::actressDetailRequested, this,
                [this](qint64 actressId) { openPerson(PersonKind::Actress, actressId); });
        emit sourceCreated(page, {[page] {
            return WorkspaceSelection::nodes(Kind::Actress, page->selectedActressIds(), Scope::ExplicitSet);
        }, {}, {}});
        connect(page, &ActressBirthplacePage::selectedActressIdsChanged, this, [this, page] {
            emit selectionChanged(page, SelectionChannel::Graph);
        });
        return page;
    });
    add(QStringLiteral("av"), QCoreApplication::translate("Darkeye", "暗黑界知识库"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new AvPage(m_paths.wikiDirectory(), m_themeService, m_publicDatabase, parent);
        connect(page, &AvPage::workRequested, this, &PageRegistry::showWorkInShelfWithFilterFallback);
        connect(page, &AvPage::personRequested, this, &PageRegistry::openPerson);
        return page;
    });
    add(QStringLiteral("help"), QCoreApplication::translate("Darkeye", "离线帮助"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        return new AvPage(m_paths.documentationDirectory(), m_themeService, AvPage::Mode::Help, parent);
    }, Entry::Command);
    add(QStringLiteral("inbox"), QCoreApplication::translate("Darkeye", "采集任务"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        return new InboxPage(*m_crawlerScheduler, *m_crawlerPersistence, parent);
    });
    add(QStringLiteral("actress_detail"), QCoreApplication::translate("Darkeye", "女演员详情（跟随切换）"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *detail = new PersonDetailPage(
            m_publicDatabase, m_privateDatabase, m_themeService,
            m_paths.actressImageDirectory(), parent);
        watch(m_changes, detail, [](PersonDetailPage *page, const DataChangeSet &batch) {
            if ((batch.actresses() || batch.workContent() || batch.has(TagsChanged) || batch.has(ReferencesChanged))
                && page->currentPersonId() > 0) {
                if (!page->showPerson(page->currentPersonId(), false)) page->clearPerson();
            } else if (batch.has(ActressFavoritesChanged)) {
                page->refreshFavorite();
            }
        });
        emit personDetailPageCreated(detail);
        return detail;
    });
    add(QStringLiteral("modify_actress"), QCoreApplication::translate("Darkeye", "修改女演员"),
        personEditorFactory, Entry::Entity);
    add(QStringLiteral("modify_actor"), QCoreApplication::translate("Darkeye", "修改男演员"),
        personEditorFactory, Entry::Entity);
    add(libraryOverviewRoute, QCoreApplication::translate("Darkeye", "库藏概览"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new LibraryOverviewPage(m_publicDatabase, m_privateDatabase, m_themeService, parent);
        watch(m_changes, page, [](LibraryOverviewPage *page, const DataChangeSet &batch) {
            if (batch.workContent() || batch.people() || batch.has(TagsChanged)
                || batch.has(WorkFavoritesChanged) || batch.has(ActressFavoritesChanged))
                page->refresh();
        });
        return page;
    });
    add(topActressesRoute, QCoreApplication::translate("Darkeye", "最喜欢的女优"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new TopActressesPage(m_publicDatabase, m_privateDatabase, m_themeService,
                                          m_paths.actressImageDirectory(), parent);
        watch(m_changes, page, [](TopActressesPage *page, const DataChangeSet &batch) {
            if (batch.workContent() || batch.actresses() || batch.has(PersonalRecordsChanged))
                page->refresh();
        });
        connect(page, &TopActressesPage::actressDetailRequested, this,
                [this](qint64 actressId) { openPerson(PersonKind::Actress, actressId); });
        connect(page, &TopActressesPage::actressEditRequested, this,
                [this](qint64 actressId) { openPersonEditor(PersonKind::Actress, actressId); });
        return page;
    });
    add(recordHeatmapRoute, QCoreApplication::translate("Darkeye", "个人记录热力图"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new RecordHeatmapPage(m_publicDatabase, m_privateDatabase, m_themeService, parent);
        watch(m_changes, page, [](RecordHeatmapPage *page, const DataChangeSet &batch) {
            if (batch.has(PersonalRecordsChanged)) page->refresh();
        });
        return page;
    });
    add(QStringLiteral("local_graph"), QCoreApplication::translate("Darkeye", "动态关系图"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *graph = new ForceDirectPage(m_themeService, *m_graphManager, parent, &m_paths);
        emit consumerCreated(graph, {SelectionChannel::Graph,
            [graph, db = m_publicDatabase](const WorkspaceSelection &selection) {
                applyGraphSelection(*graph, selection, db);
            },
            [](const DataChangeSet &batch, Kind kind) {
                return kind == Kind::Actor && (batch.has(WorksChanged) || batch.has(ActorsChanged));
            }, {}});
        connect(graph, &ForceDirectPage::workRequested, this,
                [this, page = QPointer(graph)](qint64 id) { emit graphNavigationRequested(page, id, true); },
                Qt::QueuedConnection);
        connect(graph, &ForceDirectPage::dvdBrowseRequested, this,
                [this, page = QPointer(graph)](qint64 id) { emit graphNavigationRequested(page, id, false); },
                Qt::QueuedConnection);
        emit forceDirectPageCreated(graph);
        return graph;
    });
    add(QStringLiteral("timeline"), QCoreApplication::translate("Darkeye", "作品时间轴"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *timeline = new ActressWorkTimeline(parent, m_paths.workCoverDirectory(),
                                                 m_paths.actressImageDirectory(), &m_themeService);
        connect(timeline, &ActressWorkTimeline::workRequested, this, &PageRegistry::showWorkInShelfWithFilterFallback);
        emit consumerCreated(timeline, {SelectionChannel::Timeline,
            [timeline, db = m_publicDatabase](const WorkspaceSelection &selection) {
                applyTimelineSelection(*timeline, selection, db);
            },
            [](const DataChangeSet &batch, Kind kind) {
                return kind == Kind::Actress && batch.workData();
            }, [timeline] { return timeline->isInitialized(); }});
        connect(timeline, &ActressWorkTimeline::initialized, this,
                [this, timeline] { emit consumerReady(timeline); });
        return timeline;
    });
    add(collectionManagementRoute, QCoreApplication::translate("Darkeye", "馆藏管理"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        return createCollectionManagementPage(parent);
    });
    add(QStringLiteral("manage_tags"), QCoreApplication::translate("Darkeye", "标签管理"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new TagManagementWidget(m_publicDatabase, m_themeService, m_paths, parent);
        watch(m_changes, page, [](TagManagementWidget *page, const DataChangeSet &batch) {
            if (batch.has(TagsChanged)) {
                page->refreshTagTypes();
                page->refresh();
            }
        });
        return page;
    });
    add(QStringLiteral("manage_makers"), QCoreApplication::translate("Darkeye", "片商管理"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new MakerManagementWidget(m_publicDatabase, m_themeService, parent);
        watch(m_changes, page, [](MakerManagementWidget *page, const DataChangeSet &batch) {
            if (batch.has(ReferencesChanged)) page->refreshIfClean();
        });
        connect(page, &MakerManagementWidget::referenceRedirected, this, &PageRegistry::referenceRedirected);
        return page;
    });
    add(QStringLiteral("manage_labels"), QCoreApplication::translate("Darkeye", "厂牌管理"),
        referenceFactory);
    add(QStringLiteral("manage_series"), QCoreApplication::translate("Darkeye", "系列管理"),
        referenceFactory);
    add(QStringLiteral("manage_summary"), QCoreApplication::translate("Darkeye", "资料汇总"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new SummaryQueryWidget(m_publicDatabase, m_themeService, parent);
        watch(m_changes, page, [](SummaryQueryWidget *page, const DataChangeSet &batch) {
            if (batch.workData()) page->refresh();
        });
        connect(page, &SummaryQueryWidget::workRequested, this, &PageRegistry::openWorkEditor);
        connect(page, &SummaryQueryWidget::personEditRequested, this, &PageRegistry::openPersonEditor);
        return page;
    });
    add(QStringLiteral("manage_quality"), QCoreApplication::translate("Darkeye", "数据质量中心"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new DataQualityWidget(m_publicDatabase, m_paths.workCoverDirectory(),
                                           m_paths.fanartDirectory(), parent);
        watch(m_changes, page, [](DataQualityWidget *page, const DataChangeSet &batch) {
            if (batch.workData()) page->invalidate();
        });
        emit dataQualityWidgetCreated(page);
        return page;
    });
    add(QStringLiteral("manage_records"), QCoreApplication::translate("Darkeye", "个人记录"),
    [this](const QString &, QWidget *parent) -> QWidget * {
        auto *page = new PersonalRecordManagementWidget(m_privateDatabase, m_themeService, parent);
        watch(m_changes, page, [](PersonalRecordManagementWidget *page, const DataChangeSet &batch) {
            if (batch.has(PersonalRecordsChanged)) page->refresh();
        });
        return page;
    });
    add(QStringLiteral("manage_deleted"), QCoreApplication::translate("Darkeye", "批量移入回收站"),
        workStateFactory);
    add(QStringLiteral("manage_trash"), QCoreApplication::translate("Darkeye", "回收站"),
        workStateFactory);
    add(QStringLiteral("work_filters"), m_workFilter->windowTitle(), {});
    add(newWorkRoute, QCoreApplication::translate("Darkeye", "新建作品"), workEditFactory, Entry::Command, false);
    add(QStringLiteral("work_edit"), {}, workEditFactory, Entry::Entity);
}

PageRegistry::ResolvedRoute PageRegistry::resolve(const QString &route) const
{
    using Kind = ResolvedRoute::Kind;
    const auto base = route.section(u'/', 0, 0);
    if (route == actressSwitchRoute)
        return {Kind::Entity, route, base, {}, 0, true};
    const auto page = m_pages.constFind(route);
    if (page != m_pages.cend() && page->entry != Entry::Entity) {
        const auto kind = route == QStringLiteral("work_filters") ? Kind::Sidebar
            : !page->restorable ? Kind::Temporary
            : page->entry == Entry::Command ? Kind::Command : Kind::Page;
        return {kind, route, base, {}, 0, page->restorable && base != QStringLiteral("actress_detail")};
    }
    if (route == lockAllActressAvatarsRoute || route == batchCoverUpscaleRoute
        || route == saveWorkspaceCommand || route == loadWorkspaceCommand || route == deleteWorkspaceCommand
        || route == WorkspaceSearch::independentActressCommand || dialogNavigationActions.contains(route)
        || route == QStringLiteral("setting") || route == QStringLiteral("open_help")
        || route == QStringLiteral("open_github") || route == QStringLiteral("open_changelog")
        || route.startsWith(SettingsDialog::workspaceCommandPrefix)
        || route.startsWith(savedWorkspaceRoutePrefix) || route.startsWith(deleteWorkspaceRoutePrefix))
        return {.kind = Kind::Command, .name = route, .base = base};
    for (const auto &preset : workspacePresets)
        if (route == preset.command) return {.kind = Kind::Command, .name = route, .base = base};
    const auto argument = route.section(u'/', 1);
    if (argument.isEmpty()) return {};
    if (base == QStringLiteral("search") || base == QStringLiteral("director")) {
        const auto query = QUrl::fromPercentEncoding(argument.toLatin1());
        if (query.trimmed().isEmpty()) return {};
        const bool search = base == QStringLiteral("search");
        return {search ? Kind::Page : Kind::ShelfAction, route, base, query, 0, search};
    }
    const bool detail = base == QStringLiteral("actress_detail");
    const bool action = base == QStringLiteral("actor_works") || base == QStringLiteral("work_detail");
    const bool cover = route.startsWith(coverEditorRoutePrefix);
    if (!detail && !action && !cover && base != QStringLiteral("tag")
        && !shelfReferenceRoutes.contains(base)
        && (!m_pages.contains(base) || m_pages.value(base).entry != Entry::Entity)) return {};
    if (argument.contains(u'/') && (!detail || argument.count(u'/') != 1 || argument.endsWith(u'/')))
        return {};
    const auto number = argument.section(u'/', 0, 0);
    const auto original = number.toLongLong();
    if (original <= 0 || number != QString::number(original)) return {};
    const auto id = redirectedId(base, original);
    if (id <= 0) return {};
    const auto name = id == original ? route : base + u'/' + QString::number(id) + argument.sliced(number.size());
    return {cover ? Kind::Temporary : action ? Kind::ShelfAction : Kind::Entity,
            name, base, {}, id, !cover && !action};
}

bool PageRegistry::canRestore(const QString &route) const
{
    // Eligibility is structural. create() verifies live entities when loading the layout.
    return resolve(route).restorable;
}

qint64 PageRegistry::redirectedId(const QString &base, qint64 id) const
{
    if (base == QStringLiteral("tag")) {
        id = ReferenceRepository(m_publicDatabase).resolveTagId(id).value_or(id);
    } else if (shelfReferenceRoutes.contains(base) || base == QStringLiteral("actress_detail")
               || base == QStringLiteral("actor_works") || base == QStringLiteral("modify_actress")
               || base == QStringLiteral("modify_actor")) {
        const QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
        const auto prefix = QStringLiteral("workspace/entityRedirects/") + base + u'/';
        const auto reference = shelfReferenceRoutes.constFind(base);
        const auto personKind = base == QStringLiteral("actress_detail") || base == QStringLiteral("modify_actress")
            ? PersonKind::Actress : PersonKind::Actor;
        QSet<qint64> visited;
        while (!visited.contains(id)) {
            visited.insert(id);
            const auto target = settings.value(prefix + QString::number(id)).toLongLong();
            if (target <= 0) break;
            // A replacement public database may contain a real entity with the old ID.
            const auto exists = reference != shelfReferenceRoutes.cend()
                ? ReferenceRepository(m_publicDatabase).exists(reference->kind, id)
                : PersonRepository(m_publicDatabase).exists(personKind, id);
            if (exists.value_or(true)) break;
            id = target;
        }
    }
    return id;
}

void PageRegistry::rememberWorkspaceRedirect(const QString &base, qint64 sourceId, qint64 targetId)
{
    QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
    const auto sourceRoute = base + u'/' + QString::number(sourceId);
    if (targetId > 0)
        settings.setValue(QStringLiteral("workspace/entityRedirects/") + sourceRoute, targetId);
    auto recent = settings.value(QStringLiteral("workspace/recentPages")).toStringList();
    if (recent.removeAll(sourceRoute)) {
        settings.setValue(QStringLiteral("workspace/recentPages"), recent);
        settings.remove(QStringLiteral("workspace/titles/") + sourceRoute);
    }
}

QMap<QString, QString> PageRegistry::workspaceCommandPages() const
{
    QMap<QString, QString> pages;
    for (auto it = m_pages.cbegin(); it != m_pages.cend(); ++it)
        if (it->entry == Entry::Page) pages.insert(it.key(), it->title);
    pages.insert(QStringLiteral("setting"), QCoreApplication::translate("Darkeye", "设置"));
    pages.insert(WorkspaceSearch::independentActressCommand, QCoreApplication::translate("Darkeye", "女演员详情（独立页）"));
    return pages;
}

QWidget *PageRegistry::create(const QString &routeName, qint64 switchActressId)
{
    const auto resolved = resolve(routeName);
    if (resolved.kind == ResolvedRoute::Kind::Invalid) return nullptr;
    if (resolved.kind == ResolvedRoute::Kind::Sidebar) return m_workFilter;
    const auto &base = resolved.base;
    const auto id = resolved.id;
    QWidget *widget = nullptr;
    QString title = this->title(base);
    if (base == QStringLiteral("search")) {
        auto *results = new WorkspaceSearch(m_publicDatabase, {}, nullptr,
                                            WorkspaceSearch::Presentation::ResultsPage);
        connect(results, &WorkspaceSearch::openRequested, this, &PageRegistry::openWorkspaceSearchResult);
        const auto &query = resolved.query;
        results->search(query);
        widget = results;
        title = QCoreApplication::translate("Darkeye", "搜索 · ") + query;
    } else if (base == QStringLiteral("actress_detail")) {
        const bool switching = routeName == actressSwitchRoute;
        const auto personId = switching && switchActressId > 0
            ? resolve(QStringLiteral("actress_detail/%1").arg(switchActressId)).id
            : id;
        if (!switching && personId <= 0) return nullptr;
        auto *detail = static_cast<PersonDetailPage *>(createPage(base, nullptr));
        const bool loaded = personId > 0 && detail->showPerson(personId, false);
        if (!switching && !loaded) {
            delete detail;
            return nullptr;
        }
        const auto selection = [detail] {
            return WorkspaceSelection::single(Kind::Actress, detail->currentPersonId());
        };
        emit sourceCreated(detail, {selection, selection, {}});
        widget = detail;
        if (!switching && !detail->currentPersonName().isEmpty()) title = detail->currentPersonName();
    } else if ((base == QStringLiteral("modify_actress") || base == QStringLiteral("modify_actor")) && id > 0) {
        const auto kind = base == QStringLiteral("modify_actress") ? PersonKind::Actress : PersonKind::Actor;
        PersonSearch query;
        query.kind = kind;
        query.includedIds = {id};
        query.restrictToIncludedIds = true;
        query.limit = 1;
        const auto people = PersonRepository(m_publicDatabase).search(query);
        if (people.isEmpty()) return nullptr;
        auto *editor = static_cast<PersonEditorPage *>(createPage(base, nullptr));
        editor->setInitialPerson(kind, id);
        if (kind == PersonKind::Actress) {
            const auto selection = [id] { return WorkspaceSelection::single(Kind::Actress, id); };
            emit sourceCreated(editor, {selection, selection, {}});
        }
        widget = editor;
        title = QCoreApplication::translate("Darkeye", "编辑 · ") + people.first().name;
    } else if (base == QStringLiteral("work_edit") && id > 0) {
        const auto work = WorkRepository(m_publicDatabase).findById(id);
        if (!work || work->deleted) return nullptr;
        auto *editor = static_cast<AddWorkTabPage3 *>(createPage(base, nullptr));
        editor->setInitialWork(id, work->serialNumber);
        emit sourceCreated(editor, {[id] { return WorkspaceSelection::single(Kind::Work, id); }, {}, {}});
        title = QCoreApplication::translate("Darkeye", "编辑 · ") + work->serialNumber;
        widget = editor;
    } else if ((base == QStringLiteral("tag") || shelfReferenceRoutes.contains(base)) && id > 0) {
        const ReferenceRepository references(m_publicDatabase);
        if (base == QStringLiteral("tag") ? !references.resolveTagId(id)
            : !references.exists(shelfReferenceRoutes.value(base).kind, id).value_or(false)) return nullptr;
        auto *shelf = new ShelfPage(m_publicDatabase, m_privateDatabase, m_themeService,
                                    m_paths.workCoverDirectory(), m_paths.fanartDirectory());
        registerShelf(shelf, false);
        if (base == QStringLiteral("tag")) shelf->filterByTag(id);
        else (shelf->*shelfReferenceRoutes.constFind(base)->apply)(id);
        title = QCoreApplication::translate("Darkeye", "分类作品 · %1 %2").arg(base).arg(id);
        widget = shelf;
    } else if (routeName == base) {
        widget = createPage(base, nullptr);
    }
    if (!widget) return nullptr;
    widget->hide();
    const QMap<QString, QString> names{{QStringLiteral("actress"), QStringLiteral("ActressPage")},
        {QStringLiteral("actor"), QStringLiteral("ActorPage")}, {QStringLiteral("actress_detail"), QStringLiteral("ActressDetailPage")},
        {QStringLiteral("modify_actress"), QStringLiteral("ModifyActressPage")},
        {QStringLiteral("modify_actor"), QStringLiteral("ModifyActorPage")}};
    if (names.contains(base)) widget->setObjectName(names.value(base));
    if (widget->objectName().isEmpty()) widget->setObjectName(QString::fromLatin1(widget->metaObject()->className()).section(QStringLiteral("::"), -1));
    widget->setWindowTitle(title);
    widget->setProperty("workspaceRoute", routeName);
    return widget;
}

QWidget *PageRegistry::createPage(const QString &id, QWidget *parent)
{
    const auto it = m_pages.constFind(id);
    return it == m_pages.cend() || !it->factory ? nullptr : it->factory(id, parent);
}

QWidget *PageRegistry::createCollectionManagementPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    page->setObjectName(QStringLiteral("CollectionManagementPage"));
    auto *content = addPageScrollArea(page);
    content->setObjectName(QStringLiteral("CollectionManagementContent"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(Spacing::Page);
    layout->setSpacing(Spacing::GroupGap);

    auto *heading = new DesignLabel(title(collectionManagementRoute), content);
    heading->setObjectName(QStringLiteral("CollectionManagementHeading"));
    layout->addWidget(heading);

    auto *cards = new FlowLayout(nullptr, 0, Spacing::GroupGap);
    layout->addLayout(cards);
    layout->addStretch();

    using Entry = QPair<QString, QString>;
    const auto route = [this](const QString &id) -> Entry { return {id, title(id)}; };
    const auto action = [this](const QString &id) -> Entry {
        return {id, m_shortcutActions->findChild<QAction *>(id)->text()};
    };
    const auto addCard = [this, content, cards](const QString &title, const QString &description,
                                               std::initializer_list<Entry> entries) {
        auto *card = new QFrame(content);
        card->setObjectName(QStringLiteral("CollectionManagementCard"));
        card->setFixedWidth(244);
        auto *body = new QVBoxLayout(card);
        body->setContentsMargins(Spacing::Panel);
        body->setSpacing(Spacing::ControlGap);

        auto *name = new DesignLabel(title, card);
        name->setObjectName(QStringLiteral("CollectionManagementCardTitle"));
        body->addWidget(name);
        auto *detail = new DesignLabel(description, QStringLiteral("muted"), card);
        detail->setWordWrap(true);
        body->addWidget(detail);
        body->addSpacing(Spacing::ControlGap);
        for (const auto &[id, label] : entries) {
            auto *button = new DesignButton(label, card);
            button->setCursor(Qt::PointingHandCursor);
            button->setProperty("managementRoute", id);
            body->addWidget(button);
            connect(button, &QPushButton::clicked, this, [this, id] {
                using SearchMode = WorkspaceSearch::Mode;
                static const QMap<QString, SearchMode> editorPickers{
                    {QStringLiteral("work_edit"), SearchMode::EditWork},
                    {QStringLiteral("modify_actress"), SearchMode::EditActress},
                    {QStringLiteral("modify_actor"), SearchMode::EditActor},
                };
                const auto picker = editorPickers.constFind(id);
                if (picker != editorPickers.cend())
                    emit pickerRequested(picker.value());
                else
                    emit navigationRequested(id);
            });
        }
        cards->addWidget(card);
    };

    addCard(QCoreApplication::translate("Darkeye", "作品录入"),
            QCoreApplication::translate("Darkeye", "新增作品、导入 CSV、补全信息"),
            {{newWorkRoute, title(newWorkRoute)},
             action(QStringLiteral("add_quick_work")), route(QStringLiteral("inbox"))});
    addCard(QCoreApplication::translate("Darkeye", "人物管理"),
            QCoreApplication::translate("Darkeye", "新增演员或更新人物资料"),
            {action(QStringLiteral("add_actress")), route(QStringLiteral("modify_actress")),
             action(QStringLiteral("add_actor")), route(QStringLiteral("modify_actor"))});
    addCard(QCoreApplication::translate("Darkeye", "数据质量"),
            QCoreApplication::translate("Darkeye", "检查缺失信息，批量维护馆藏"),
            {route(QStringLiteral("manage_quality")),
             {QStringLiteral("work_edit"), QCoreApplication::translate("Darkeye", "编辑作品")},
             route(QStringLiteral("manage_deleted"))});
    addCard(QCoreApplication::translate("Darkeye", "分类管理"),
            QCoreApplication::translate("Darkeye", "维护标签、片商、厂牌和系列"),
            {route(QStringLiteral("manage_tags")), route(QStringLiteral("manage_makers")),
             route(QStringLiteral("manage_labels")), route(QStringLiteral("manage_series"))});
    addCard(QCoreApplication::translate("Darkeye", "数据汇总"),
            QCoreApplication::translate("Darkeye", "浏览数据表并导出 CSV"),
            {route(QStringLiteral("manage_summary"))});
    addCard(title(QStringLiteral("manage_trash")),
            QCoreApplication::translate("Darkeye", "恢复作品或永久删除"),
            {route(QStringLiteral("manage_trash"))});
    addCard(title(QStringLiteral("manage_records")),
            QCoreApplication::translate("Darkeye", "管理私人记录与统计"),
            {route(QStringLiteral("manage_records")),
             action(QStringLiteral("add_sexual_rousal_record")), action(QStringLiteral("add_makelove_record")),
             action(QStringLiteral("add_masturbation_record"))});
    return page;
}

} // namespace darkeye
