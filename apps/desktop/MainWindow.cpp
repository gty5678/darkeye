#include "MainWindow.h"
#include "darkeye_ui/theme/Spacing.h"
#include "app/Resources.h"
#include "utils/Documentation.h"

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
#include "ExternalServiceStatus.h"
#include "cover_maker/UpscaleClient.h"
#include "ui/components/BatchCoverUpscale.h"
#include "crawler/CrawlerScheduler.h"
#include "crawler/ManagedCollector.h"
#include "http/LocalApiServer.h"
#include "services/ActressSyncService.h"
#include "darkeye_ui/base/LazyWidget.h"
#include "darkeye_ui/components/ColorWheel.h"
#include "graph/GraphManager.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "ui/components/ActressWorkTimeline.h"
#include "ui/components/WorkspaceSearch.h"
#include "ui/components/WorkMaintenanceActions.h"
#include "ui/pages/ModifyActorPage.h"
#include "ui/pages/ModifyActressPage.h"
#include "ui/pages/PersonEditorPage.h"
#include "ui/dialogs/AddPersonDialog.h"
#include "ui/dialogs/AddMakeLoveDialog.h"
#include "ui/dialogs/AddMasturbationDialog.h"
#include "ui/dialogs/AddSexualArousalDialog.h"
#include "ui/dialogs/AddQuickWorkDialog.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/layouts/FlowLayout.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QApplication>
#include <QAction>
#include <QActionGroup>
#include <QSettings>
#include <QSqlQuery>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QImage>
#include <QInputDialog>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QScreen>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QStackedLayout>
#include <QVBoxLayout>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVariantAnimation>
#include <algorithm>
#include <initializer_list>
#include <utility>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <Windows.h>
#include <dwmapi.h>
#elif defined(Q_OS_MACOS)
#include "MacWindowAppearance.h"
#include "MacWorkspaceShortcuts.h"
#include <QShowEvent>
#endif

namespace darkeye
{

namespace
{

constexpr qsizetype recentWorkspaceLimit = 9;
constexpr int navigationButtonSize = 36;

class PopupBackdrop final : public QWidget
{
public:
    explicit PopupBackdrop(QWidget *parent)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("workspacePopupBackdrop"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(0, 0, 0, 102));
    }
};

bool startsWithTextKey(const QKeySequence &shortcut)
{
    if (shortcut.isEmpty()) return false;
    const auto first = shortcut[0];
    const auto modifiers = first.keyboardModifiers();
    return first.key() >= Qt::Key_Space && first.key() < Qt::Key_Escape &&
           (modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier);
}

class PageNavigationBar final : public QWidget
{
public:
    PageNavigationBar(ThemeService &themeService, QWidget *parent) : QWidget(parent)
    {
        const auto applyTheme = [this, &themeService] {
            const auto theme = myads::dockThemeFromTokens(
                ThemeService::tokens(themeService.current(), themeService.customPrimary()));
            m_dividerBackground = theme.background;
            m_dividerLine = theme.splitterLine();
            update();
        };
        applyTheme();
        connect(&themeService, &ThemeService::themeChanged, this, applyTheme);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const QRect divider(rect().right(), 0, 1, height());
        painter.fillRect(divider, m_dividerBackground);
        painter.fillRect(divider, m_dividerLine);
    }

private:
    QColor m_dividerBackground;
    QColor m_dividerLine;
};

const auto actressSwitchRoute = QStringLiteral("actress_detail/switch");
const auto newWorkRoute = QStringLiteral("new_work");
const auto lockAllActressAvatarsRoute = QStringLiteral("lock_all_actress_avatars");
const auto batchCoverUpscaleRoute = QStringLiteral("batch_cover_upscale_before_2019_10");
const auto coverEditorRoutePrefix = QStringLiteral("work_cover/");
const auto saveWorkspaceCommand = QStringLiteral("save_workspace");
const auto loadWorkspaceCommand = QStringLiteral("load_workspace");
const auto deleteWorkspaceCommand = QStringLiteral("workspace_delete");
const auto savedWorkspaceRoutePrefix = QStringLiteral("saved_workspace/");
const auto deleteWorkspaceRoutePrefix = deleteWorkspaceCommand + u'/';
const auto workspaceNameKey = QStringLiteral("workspace_name");

QString namedWorkspaceFilename(const QString &name)
{
    const auto hash = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(hash.toHex()) + QStringLiteral(".json");
}
struct WorkspacePreset {
    QString command;
    const char *title;
    const char *navigationTitle;
    QString icon;
    QString resource;
    bool openLeftSidebar = true;
    bool openRightSidebar = true;
};

const WorkspacePreset defaultWorkspacePreset{
    QStringLiteral("restore_workspace_preset"),
    QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 默认"),
    QT_TRANSLATE_NOOP("Darkeye", "默认"),
    QStringLiteral("layout_panel_left"),
    QStringLiteral(":/workspace/browsing.json"),
};
const WorkspacePreset workspacePresets[]{
    defaultWorkspacePreset,
    {QStringLiteral("restore_pure_browsing_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 纯浏览"),
     QT_TRANSLATE_NOOP("Darkeye", "纯浏览"),
     QStringLiteral("disc_3"),
     QStringLiteral(":/workspace/pure-browsing.json"),
     false,
     false},
    {QStringLiteral("restore_archive_research_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 档案研究工作区"),
     QT_TRANSLATE_NOOP("Darkeye", "档案研究"),
     QStringLiteral("book_open_text"),
     QStringLiteral(":/workspace/archive-research.json"),
     false,
     false},
    {QStringLiteral("restore_relationship_graph_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 关系图工作区"),
     QT_TRANSLATE_NOOP("Darkeye", "关系图"),
     QStringLiteral("network"),
     QStringLiteral(":/workspace/relationship-graph.json"),
     false,
     false},
    {QStringLiteral("restore_data_management_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 数据管理工作区"),
     QT_TRANSLATE_NOOP("Darkeye", "数据管理"),
     QStringLiteral("database"),
     QStringLiteral(":/workspace/data-management.json"),
     false,
     true},
    {QStringLiteral("restore_statistics_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 统计工作区"),
     QT_TRANSLATE_NOOP("Darkeye", "统计"),
     QStringLiteral("chart_line"),
     QStringLiteral(":/workspace/statistics.json"),
     false,
     false},
};

const QStringList dialogNavigationActions{
    QStringLiteral("add_quick_work"),
    QStringLiteral("add_actress"),
    QStringLiteral("add_actor"),
    QStringLiteral("add_sexual_rousal_record"),
    QStringLiteral("add_makelove_record"),
    QStringLiteral("add_masturbation_record"),
};

const auto collectionManagementRoute = QStringLiteral("manage_collection");
const auto libraryOverviewRoute = QStringLiteral("library_overview");
const auto topActressesRoute = QStringLiteral("top_actresses");
const auto recordHeatmapRoute = QStringLiteral("record_heatmap");
const auto actressBirthplaceRoute = QStringLiteral("actress_birthplace");

struct ShelfReferenceRoute
{
    const char *title;
    QList<NamedIdOption> (WorkRepository::*options)() const;
    void (ShelfPage::*apply)(qint64);
};

const QMap<QString, ShelfReferenceRoute> shelfReferenceRoutes{
    {QStringLiteral("maker"), {QT_TRANSLATE_NOOP("Darkeye", "片商"), &WorkRepository::makerOptions, &ShelfPage::filterByMaker}},
    {QStringLiteral("label"), {QT_TRANSLATE_NOOP("Darkeye", "厂牌"), &WorkRepository::labelOptions, &ShelfPage::filterByLabel}},
    {QStringLiteral("series"), {QT_TRANSLATE_NOOP("Darkeye", "系列"), &WorkRepository::seriesOptions, &ShelfPage::filterBySeries}},
};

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

MainWindow::MainWindow(ThemeService &themeService,
                       QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                       settings::Paths paths, QWidget *parent)
    : QMainWindow(parent), m_themeService(themeService),
      m_paths(std::move(paths)), m_publicDatabase(std::move(publicDatabase)),
      m_privateDatabase(std::move(privateDatabase))
{
#ifdef Q_OS_MACOS
    setWindowFlag(Qt::NoTitleBarBackgroundHint);
    connect(&m_themeService, &ThemeService::themeChanged, this, &MainWindow::updateMacTitleBarBackground);
#endif
    monitorExternalServices(*this, m_paths.settingsFile());
#ifdef Q_OS_WIN
    connect(&m_themeService, &ThemeService::themeChanged, this, &MainWindow::updateNativeTitleBarColors);
#endif
    m_graphManager = std::make_unique<graph::GraphManager>(m_publicDatabase, m_privateDatabase,
                                                             this);
    CrawlerSettings crawlerSettings = settings::crawler();
    m_crawlerScheduler = std::make_unique<CrawlerScheduler>(
        crawlerSettings.workApiBaseUrl, crawlerSettings.unfinishedSerials, this, m_privateDatabase);
    if (m_crawlerScheduler->hasTaskStore() && !crawlerSettings.unfinishedSerials.isEmpty())
    {
        crawlerSettings.unfinishedSerials.clear();
        settings::saveCrawler(crawlerSettings);
    }
    m_crawlerPersistence = std::make_unique<CrawlerPersistenceService>(
        m_publicDatabase.databaseName(), m_paths.workCoverDirectory(),
        crawlerSettings.coverFetchApiUrl, this);
    m_backgroundActressSync = std::make_unique<ActressSyncService>(
        m_publicDatabase, crawlerSettings.actressApiBaseUrl, m_paths.actressImageDirectory(),
        crawlerSettings.coverFetchApiUrl, this);
    connect(m_crawlerScheduler.get(), &CrawlerScheduler::taskStoreFailed, this,
            [this](const QString &message)
            {
                Toast::showError(this, QStringLiteral("无法保存采集队列：%1").arg(message), &m_themeService);
            });
    connect(m_crawlerScheduler.get(), &CrawlerScheduler::workFailed, this,
            [this](const QString &serial, const QString &message)
            {
                Toast::showWarning(this, QStringLiteral("%1 采集失败：%2").arg(serial, message),
                                   &m_themeService);
            });
    connect(m_crawlerScheduler.get(), &CrawlerScheduler::coverRetryRequested,
            m_crawlerPersistence.get(), &CrawlerPersistenceService::persistCover);
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::coverDownloadStarted,
            m_crawlerScheduler.get(), &CrawlerScheduler::checkpointCover);
    connect(m_crawlerScheduler.get(), &CrawlerScheduler::workFetched, this,
            [this](const QString &serial, const QJsonObject &payload,
                   const QSet<QString> &fields, bool withGui)
            {
                if (!withGui)
                {
                    m_crawlerPersistence->persist(serial, payload, fields);
                    return;
                }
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
                    return;
                }
                m_crawlerScheduler->complete(serial, false);
                Toast::showWarning(this, QStringLiteral("请打开 %1 的编辑页后重试采集结果").arg(serial),
                                   &m_themeService);
            });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::finished, this,
            [this](const QString &serial, bool succeeded, const QString &errorMessage)
            {
                if (!succeeded && errorMessage.contains(QStringLiteral("UNIQUE constraint failed"),
                                                         Qt::CaseInsensitive))
                    m_crawlerScheduler->requireReview(serial, QStringLiteral("数据冲突，请确认后重新提交"));
                if (!succeeded)
                    Toast::showWarning(this, QStringLiteral("%1 入库或封面保存失败：%2").arg(serial, errorMessage),
                                       &m_themeService);
                m_crawlerScheduler->complete(serial, succeeded);
            });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::workPersisted, this,
            [this] { queueWorkspaceRefresh(WorkspaceChanges(TagsChanged) | ReferencesChanged); });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::worksChanged,
            this, [this] { queueWorkspaceRefresh(WorksChanged); });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::actressesChanged,
            this, [this] { queueWorkspaceRefresh(ActressesChanged); });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::actorsChanged,
            this, [this] { queueWorkspaceRefresh(ActorsChanged); });
    connect(m_backgroundActressSync.get(), &ActressSyncService::actressesChanged,
            this, [this] { queueWorkspaceRefresh(ActressesChanged); });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::actressesCreated, this,
            &MainWindow::enqueueActressSyncs);
    connect(m_backgroundActressSync.get(), &ActressSyncService::finished, this,
            [this](const ActressSyncResult &result)
            {
                m_pendingActressSyncIds.remove(result.actressId);
                if (!result.succeeded && !result.errorMessage.isEmpty())
                    qWarning() << "Automatic actress enrichment failed" << result.actressId
                               << result.errorMessage;
                startNextActressSync();
            });
    buildUi();
    resize(1200, 600);
}

#ifdef Q_OS_WIN
bool MainWindow::event(QEvent *event)
{
    if (event->type() == QEvent::WinIdChange)
        updateNativeTitleBarColors();
    return QMainWindow::event(event);
}

void MainWindow::updateNativeTitleBarColors()
{
    const auto window = reinterpret_cast<HWND>(internalWinId());
    if (!window) return;

    const ThemeTokens tokens = m_themeService.currentTokens();
    const QColor background(tokens.pageBackground);
    const COLORREF captionColor = RGB(background.red(), background.green(), background.blue());
    if (FAILED(DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &captionColor, sizeof(captionColor))))
        return;

    const QColor text(tokens.text);
    const COLORREF textColor = RGB(text.red(), text.green(), text.blue());
    DwmSetWindowAttribute(window, DWMWA_TEXT_COLOR, &textColor, sizeof(textColor));
}
#endif

#ifdef Q_OS_MACOS
void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    updateMacTitleBarBackground();
}

void MainWindow::updateMacTitleBarBackground()
{
    if (!internalWinId()) return;
    const ThemeTokens tokens = m_themeService.currentTokens();
    setMacTitleBarBackground(*this, QColor(tokens.pageBackground), tokens.colorSpace,
                             m_themeService.current() == ThemeId::Dark);
}
#endif

void MainWindow::showInitial()
{
    // Apply the initial geometry after Qt creates the native window.
    winId();
    if (const auto *initialScreen = screen()) {
        const QSize availableSize = initialScreen->availableGeometry().size();
        if (!availableSize.isEmpty()) resize(availableSize * 0.85);
    }
    if (settings::app().maximized)
    {
        showMaximized();
    }
    else
    {
        show();
    }
}

void MainWindow::setLocalApiServer(LocalApiServer &api)
{
    connect(&api, &LocalApiServer::captureOneReceived, this,
            [this](const QString &serial) { m_crawlerScheduler->enqueue({serial}); });
    connect(&api, &LocalApiServer::crawlerBacklogWarning, this,
            [this](int count, const QString &browser)
            {
                Toast::showWarning(this, QCoreApplication::translate("Darkeye", "%1 爬虫标签已积压 %2 个，请处理验证页。").arg(browser).arg(count),
                                   &m_themeService, 6000);
            });
    connect(&api, &LocalApiServer::cloudflareChallengeReceived, this,
            [this](const QString &site, const QString &serial)
            {
                const QString target = site.isEmpty() ? QCoreApplication::translate("Darkeye", "目标站点") : site;
                const QString suffix = serial.isEmpty() ? QString() : QStringLiteral("（%1）").arg(serial);
                Toast::showWarning(this, QCoreApplication::translate("Darkeye", "%1 出现 Cloudflare 验证%2，请在浏览器中完成验证。")
                                   .arg(target, suffix), &m_themeService, 8000);
            });
    connect(&api, &LocalApiServer::minnanoActressCaptureReceived, this,
            [this](const QJsonObject &payload)
            {
                const auto actressId = payload.value(QStringLiteral("context")).toObject()
                    .value(QStringLiteral("actress_id")).toVariant().toString().toLongLong();
                if (actressId <= 0 || payload.value(QStringLiteral("data")).toObject().isEmpty()
                    || payload.contains(QStringLiteral("error")))
                    return;

                const auto route = QStringLiteral("modify_actress/%1").arg(actressId);
                auto *editor = qobject_cast<ModifyActressPage *>(m_routePages.value(route).data());
                if (!editor || !m_workspace->findPaneByContentId(route))
                    return;

                QString errorMessage;
                if (!editor->applyCapture(payload, &errorMessage)) {
                    qWarning() << "Minnano actress capture ignored:" << errorMessage;
                    return;
                }
                navigateTo(route, false);
                if (isMinimized()) showNormal();
                raise();
                activateWindow();
            });
}

void MainWindow::openManualActressCapture(qint64 actressId, const QUrl &url)
{
    const auto crawler = settings::crawler(m_paths.settingsFile());
    QUrl endpoint(collectorBridgeUrl(crawler.workApiBaseUrl));
    endpoint.setPath(endpoint.path() + QStringLiteral("/api/v1/navigate"));

    QNetworkRequest request(endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(5000);
    const QJsonObject body{
        {QStringLiteral("url"), url.toString(QUrl::FullyEncoded)},
        {QStringLiteral("target"), QStringLiteral("new_tab")},
        {QStringLiteral("context"), QJsonObject{{QStringLiteral("actress_id"), QString::number(actressId)}}},
    };
    if (!m_manualCaptureNetwork)
        m_manualCaptureNetwork = new QNetworkAccessManager(this);
    auto *reply = m_manualCaptureNetwork->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const auto response = QJsonDocument::fromJson(reply->readAll()).object();
        const bool opened = reply->error() == QNetworkReply::NoError
            && response.value(QStringLiteral("count")).toInt() > 0;
        reply->deleteLater();
        if (!opened)
            Toast::showWarning(this, QCoreApplication::translate("Darkeye", "无法打开 Minnano，请确认 Mosaic Bridge 和浏览器扩展已连接"),
                               &m_themeService);
    });
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() != QEvent::ActivationChange || !isActiveWindow()) return;
    if (auto *focused = focusWidget(); focused && focused->isVisible()) return;

    // Qt picks the first focusable control after activating a window without
    // a remembered focus. Use the central widget until activation completes.
    auto *central = centralWidget();
    if (!central) return;
    central->setFocus(Qt::ActiveWindowFocusReason);
    QTimer::singleShot(0, central, [central] {
        if (central->window()->focusWidget() == central) central->clearFocus();
    });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_workspace->requestWindowClose()) {
        event->ignore();
        return;
    }
    if (m_workspaceSaveTimer) m_workspaceSaveTimer->stop();
    saveWorkspace();
    QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
    settings.setValue(QStringLiteral("window/maximized"), isMaximized());
    settings.sync();
    QMainWindow::closeEvent(event);
}

void MainWindow::buildUi()
{
    auto *centralWidget = new QWidget(this);
    auto *mainLayout = new QHBoxLayout(centralWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);
    auto *workspaceContainer = new QWidget(centralWidget);
    auto *layout = new QStackedLayout(workspaceContainer);
    layout->setStackingMode(QStackedLayout::StackAll);
    layout->setContentsMargins(0, 0, 0, 0);
    m_workFilter = new WorkFilter(m_publicDatabase, m_privateDatabase, m_themeService,
                                  centralWidget, m_paths.settingsFile(), m_paths.workCoverDirectory());
    m_workFilter->setWindowTitle(QCoreApplication::translate("Darkeye", "作品过滤器"));
    m_workFilter->hide();
    m_workspace = new myads::WorkspaceWidget(workspaceContainer);
    m_workspace->setObjectName(QStringLiteral("mainWorkspace"));
    const auto appSettings = settings::app(m_paths.settingsFile());
    updateSidebarSettings(appSettings);
    myads::bindDarkeyeTheme(m_workspace, &m_themeService);
    connect(m_workspace, &myads::WorkspaceWidget::contentClosed, this, [this](const QString &route) {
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
            m_workFilter->setParent(this->centralWidget());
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
            this, &MainWindow::recordActiveTab, Qt::QueuedConnection);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged,
            this, &MainWindow::recordActiveTab, Qt::QueuedConnection);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged,
            this, &MainWindow::recordActiveTab, Qt::QueuedConnection);
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged,
            this, &MainWindow::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged,
            this, &MainWindow::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged,
            this, &MainWindow::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged,
            this, &MainWindow::updateTimelineFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged,
            this, &MainWindow::updateTimelineFocus);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged,
            this, &MainWindow::updateTimelineFocus);
    setCentralWidget(centralWidget);

    registerPage(QCoreApplication::translate("Darkeye", "作品展厅"), QStringLiteral("home"));
    registerPage(QCoreApplication::translate("Darkeye", "平铺浏览"), QStringLiteral("mutiwork"));
    registerPage(QCoreApplication::translate("Darkeye", "DVD 浏览"), QStringLiteral("shelf"));
    registerPage(QCoreApplication::translate("Darkeye", "女演员"), QStringLiteral("actress"));
    registerPage(QCoreApplication::translate("Darkeye", "男演员"), QStringLiteral("actor"));
    registerPage(QCoreApplication::translate("Darkeye", "统计"), QStringLiteral("chart"));
    registerPage(QCoreApplication::translate("Darkeye", "出身地分布"), actressBirthplaceRoute);
    registerPage(QCoreApplication::translate("Darkeye", "暗黑界知识库"), QStringLiteral("av"));
    registerPage(QCoreApplication::translate("Darkeye", "离线帮助"), QStringLiteral("help"));
    registerPage(QCoreApplication::translate("Darkeye", "采集任务"), QStringLiteral("inbox"));
    registerPage(QCoreApplication::translate("Darkeye", "女演员详情（跟随切换）"), QStringLiteral("actress_detail"));
    registerPage(QCoreApplication::translate("Darkeye", "修改女演员"), QStringLiteral("modify_actress"));
    registerPage(QCoreApplication::translate("Darkeye", "修改男演员"), QStringLiteral("modify_actor"));
    registerPage(QCoreApplication::translate("Darkeye", "库藏概览"), libraryOverviewRoute);
    registerPage(QCoreApplication::translate("Darkeye", "最喜欢的女优"), topActressesRoute);
    registerPage(QCoreApplication::translate("Darkeye", "个人记录热力图"), recordHeatmapRoute);
    registerPage(QCoreApplication::translate("Darkeye", "动态关系图"), QStringLiteral("local_graph"));
    registerPage(QCoreApplication::translate("Darkeye", "作品时间轴"), QStringLiteral("timeline"));
    registerPage(QCoreApplication::translate("Darkeye", "馆藏管理"), collectionManagementRoute);
    registerPage(QCoreApplication::translate("Darkeye", "标签管理"), QStringLiteral("manage_tags"));
    registerPage(QCoreApplication::translate("Darkeye", "片商管理"), QStringLiteral("manage_makers"));
    registerPage(QCoreApplication::translate("Darkeye", "厂牌管理"), QStringLiteral("manage_labels"));
    registerPage(QCoreApplication::translate("Darkeye", "系列管理"), QStringLiteral("manage_series"));
    registerPage(QCoreApplication::translate("Darkeye", "资料汇总"), QStringLiteral("manage_summary"));
    registerPage(QCoreApplication::translate("Darkeye", "数据质量中心"), QStringLiteral("manage_quality"));
    registerPage(QCoreApplication::translate("Darkeye", "个人记录"), QStringLiteral("manage_records"));
    registerPage(QCoreApplication::translate("Darkeye", "批量移入回收站"), QStringLiteral("manage_deleted"));
    registerPage(QCoreApplication::translate("Darkeye", "回收站"), QStringLiteral("manage_trash"));
    registerPage(m_workFilter->windowTitle(), QStringLiteral("work_filters"));
    m_globalSearch = new WorkspaceSearch(m_publicDatabase, workspaceCommandPages(), centralWidget);
    auto commands = SettingsDialog::workspaceCommands();
    commands.insert(actressBirthplaceRoute, m_routeTitles.value(actressBirthplaceRoute));
    commands.insert(lockAllActressAvatarsRoute,
                    QCoreApplication::translate("Darkeye", "锁定所有女优头像"));
    commands.insert(batchCoverUpscaleRoute,
                    QCoreApplication::translate("Darkeye", "批量超分 2019 年 10 月前的作品封面"));
    commands.insert(newWorkRoute, QCoreApplication::translate("Darkeye", "新建作品"));
    commands.insert(QStringLiteral("open_help"), QCoreApplication::translate("Darkeye", "在线帮助"));
    commands.insert(QStringLiteral("help"), m_routeTitles.value(QStringLiteral("help")));
    commands.insert(QStringLiteral("open_github"), QCoreApplication::translate("Darkeye", "GitHub 项目仓库"));
    commands.insert(QStringLiteral("open_changelog"), QCoreApplication::translate("Darkeye", "版本记录"));
    for (const auto &preset : workspacePresets)
        commands.insert(preset.command, QCoreApplication::translate("Darkeye", preset.title));
    m_globalSearch->addCommands(commands);
    m_globalSearch->addCommands({
        {saveWorkspaceCommand, QCoreApplication::translate("Darkeye", "保存工作区")},
        {loadWorkspaceCommand, QCoreApplication::translate("Darkeye", "加载工作区")},
        {deleteWorkspaceCommand, QCoreApplication::translate("Darkeye", "删除工作区")},
    }, /*showFirst=*/true);
    m_globalSearch->hide();
    m_globalSearch->setAutoFillBackground(true);
    m_popupBackdrop = new PopupBackdrop(centralWidget);
    connect(m_globalSearch, &WorkspaceSearch::openRequested, this, &MainWindow::openWorkspaceSearchResult);
    connect(m_globalSearch, &WorkspaceSearch::independentActressRequested, this, [this](qint64 id) {
        navigateTo(QStringLiteral("actress_detail/%1").arg(id), true, ActressOpenMode::Independent);
    });
    auto *maintenance = new WorkMaintenanceActions(
        m_publicDatabase, m_themeService, m_paths.workCoverDirectory(),
        m_paths.actressImageDirectory(), this);
    m_globalSearch->setBatchActions(maintenance->actions());
    connect(maintenance, &WorkMaintenanceActions::worksChanged, this,
            [this] { queueWorkspaceRefresh(WorksChanged); });
    connect(maintenance, &WorkMaintenanceActions::actressesChanged, this,
            [this] { queueWorkspaceRefresh(ActressesChanged); });
    layout->addWidget(m_workspace);
    registerApplicationActions();
    QMap<QString, QString> dialogCommands;
    for (const auto &id : dialogNavigationActions) {
        const auto *action = m_shortcutActions->findChild<QAction *>(id);
        dialogCommands.insert(action->objectName(), action->text());
    }
    m_globalSearch->addCommands(dialogCommands);
    m_navigationBar = buildNavigationBar(centralWidget);
    mainLayout->addWidget(m_navigationBar);
    mainLayout->addWidget(workspaceContainer, 1);

    auto *emptyState = new QWidget(workspaceContainer);
    auto *hintLayout = new QVBoxLayout(emptyState);
    hintLayout->setAlignment(Qt::AlignCenter);
    m_navigationHint = new QLabel(QCoreApplication::translate("Darkeye", "从左侧导航打开工作区"), emptyState);
    m_navigationHint->setAlignment(Qt::AlignCenter);
    hintLayout->addWidget(m_navigationHint);
    refreshSavedWorkspaceButtons();
    auto *emptyHint = new QLabel(emptyState);
    hintLayout->addWidget(emptyHint);
    auto *searchAction = m_shortcutActions->findChild<QAction *>(QStringLiteral("workspace_search"));
    auto *commandsAction = m_shortcutActions->findChild<QAction *>(QStringLiteral("workspace_commands"));
    const auto updateHintText = [emptyHint, searchAction, commandsAction] {
        QStringList hints;
        for (auto *action : {searchAction, commandsAction}) {
            if (!action->shortcut().isEmpty())
                hints.append(action->shortcut().toString(QKeySequence::NativeText) +
                             QStringLiteral("  ") + action->text());
        }
        emptyHint->setText(hints.join(QStringLiteral("\n")));
    };
    connect(searchAction, &QAction::changed, emptyHint, updateHintText);
    connect(commandsAction, &QAction::changed, emptyHint, updateHintText);
    updateHintText();
    emptyHint->setObjectName(QStringLiteral("workspaceEmptyHint"));
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyHint->setWordWrap(true);
    emptyState->setAttribute(Qt::WA_TransparentForMouseEvents);
    layout->addWidget(emptyState);
    layout->setCurrentWidget(emptyState);
    const auto updateEmptyHint = [this, emptyState] {
        const auto panes = m_workspace->panes();
        emptyState->setVisible(panes.size() == 1 && panes.first()->contentCount() == 0);
    };
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged, emptyState, updateEmptyHint);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged, emptyState, updateEmptyHint);
    updateEmptyHint();
    restoreWorkspace();
    recordActiveTab();

    m_workspaceSaveTimer = new QTimer(this);
    m_workspaceSaveTimer->setSingleShot(true);
    m_workspaceSaveTimer->setInterval(250);
    connect(m_workspaceSaveTimer, &QTimer::timeout, this, &MainWindow::saveWorkspace);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged, this, &MainWindow::scheduleWorkspaceSave);
    connect(m_workspace, &myads::WorkspaceWidget::layoutPreferencesChanged, this, &MainWindow::scheduleWorkspaceSave);
    connect(m_workspace, &myads::WorkspaceWidget::contentClosed, this, &MainWindow::scheduleWorkspaceSave);
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged, this, &MainWindow::scheduleWorkspaceSave);
}

void MainWindow::restoreWorkspace()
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

QWidget *MainWindow::buildNavigationBar(QWidget *parent)
{
    constexpr int expandedWidth = 208;
    constexpr int collapsedWidth = 56;
    constexpr int horizontalInset = (collapsedWidth - navigationButtonSize) / 2;
    auto *bar = new PageNavigationBar(m_themeService, parent);
    bar->setObjectName(QStringLiteral("pageNavigationBar"));
    bar->setAttribute(Qt::WA_StyledBackground);
    bar->setAccessibleName(QCoreApplication::translate("Darkeye", "页面导航"));
    auto *layout = new QVBoxLayout(bar);
    layout->setContentsMargins(horizontalInset, Spacing::M, horizontalInset, Spacing::M);
    layout->setSpacing(Spacing::ToolbarGap);

    auto *scroll = new QScrollArea(bar);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *workspaces = new QWidget;
    auto *workspaceLayout = new QVBoxLayout(workspaces);
    workspaceLayout->setContentsMargins(0, 0, 0, 0);
    workspaceLayout->setSpacing(Spacing::ToolbarGap);
    workspaceLayout->setAlignment(Qt::AlignTop);
    scroll->setWidget(workspaces);

    const auto addHeading = [workspaces, workspaceLayout](const QString &title) {
        auto *heading = new QLabel(title, workspaces);
        heading->setObjectName(QStringLiteral("pageNavigationHeading"));
        heading->setIndent(Spacing::L);
        heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        workspaceLayout->addWidget(heading);
    };

    const auto addActionButton = [this](QVBoxLayout *column, const QString &id,
                                        const QString &title, const QString &icon) {
        auto *button = addNavigationButton(column, id, title, icon);
        m_navigationButtons.append(button);
        auto *action = m_shortcutActions->findChild<QAction *>(id);
        connect(button, &QPushButton::clicked, action, &QAction::trigger);
    };
    auto *toggle = addNavigationButton(layout, QStringLiteral("toggle_navigation"),
                             QCoreApplication::translate("Darkeye", "收起页面导航"), QStringLiteral("panel_left_close"));
    toggle->setObjectName(QStringLiteral("navigationBarToggle"));
    addActionButton(layout, QStringLiteral("workspace_search"), QCoreApplication::translate("Darkeye", "搜索实体"), QStringLiteral("search"));
    layout->addWidget(scroll, 1);
    addHeading(QCoreApplication::translate("Darkeye", "系统工作区"));
    for (const auto &preset : workspacePresets) {
        auto *button = addNavigationButton(workspaceLayout, preset.command,
            QCoreApplication::translate("Darkeye", preset.navigationTitle), preset.icon);
        connect(button, &QPushButton::clicked, this, [this, command = preset.command] { navigateTo(command); });
    }

    workspaceLayout->addSpacing(Spacing::GroupGap);
    addHeading(QCoreApplication::translate("Darkeye", "自定义工作区"));
    m_savedWorkspaceButtonsLayout = new QVBoxLayout;
    m_savedWorkspaceButtonsLayout->setSpacing(Spacing::ToolbarGap);
    workspaceLayout->addLayout(m_savedWorkspaceButtonsLayout);
    auto *save = addNavigationButton(workspaceLayout, saveWorkspaceCommand,
        QCoreApplication::translate("Darkeye", "保存当前工作区"), QStringLiteral("plus"));
    connect(save, &QPushButton::clicked, this, &MainWindow::saveNamedWorkspace);
    addActionButton(layout, QStringLiteral("workspace_commands"), QCoreApplication::translate("Darkeye", "更多页面与命令"), QStringLiteral("command"));
    addActionButton(layout, QStringLiteral("open_help"), QCoreApplication::translate("Darkeye", "在线帮助"), QStringLiteral("circle_question_mark"));
    addActionButton(layout, QStringLiteral("open_settings"), QCoreApplication::translate("Darkeye", "设置"), QStringLiteral("settings"));

    const auto updateToggle = [bar, toggle](bool expanded) {
        bar->setProperty("expanded", expanded);
        const auto title = expanded ? QCoreApplication::translate("Darkeye", "收起页面导航") : QCoreApplication::translate("Darkeye", "展开页面导航");
        toggle->setIconName(expanded ? QStringLiteral("panel_left_close") : QStringLiteral("panel_left_open"));
        toggle->setAccessibleName(title);
        toggle->setToolTip(title);
        toggle->findChild<QLabel *>(QStringLiteral("pageNavigationLabel"))->setText(title);
    };
    const auto setLabelsVisible = [bar](bool visible) {
        for (auto *label : bar->findChildren<QLabel *>()) {
            if (label->objectName() == QStringLiteral("pageNavigationLabel") ||
                label->objectName() == QStringLiteral("pageNavigationHeading"))
                label->setVisible(visible);
        }
    };
    auto *animation = new QVariantAnimation(bar);
    animation->setDuration(220);
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    connect(animation, &QVariantAnimation::valueChanged, bar, [bar, animation](const QVariant &width) {
        if (animation->state() == QAbstractAnimation::Running)
            bar->setFixedWidth(width.toInt());
    });
    connect(animation, &QVariantAnimation::finished, bar, [bar, setLabelsVisible] {
        setLabelsVisible(bar->property("expanded").toBool());
    });

    const auto expandedKey = QStringLiteral("Workspace/NavigationBarExpanded");
    QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
    const bool initiallyExpanded = settings.value(expandedKey, true).toBool();
    updateToggle(initiallyExpanded);
    setLabelsVisible(initiallyExpanded);
    bar->setFixedWidth(initiallyExpanded ? expandedWidth : collapsedWidth);
    connect(toggle, &QPushButton::clicked, this,
            [this, bar, animation, expandedKey, updateToggle, setLabelsVisible] {
        const bool expanded = !bar->property("expanded").toBool();
        const int currentWidth = bar->width();
        animation->stop();
        updateToggle(expanded);
        if (expanded)
            setLabelsVisible(true);
        animation->setStartValue(currentWidth);
        animation->setEndValue(expanded ? expandedWidth : collapsedWidth);
        animation->start();
        QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
        settings.setValue(expandedKey, expanded);
    });
    return bar;
}

IconButton *MainWindow::addNavigationButton(QVBoxLayout *column, const QString &id,
                                            const QString &title, const QString &icon)
{
    auto *button = new IconButton(icon, title, &m_themeService, column->parentWidget());
    button->setProperty("navigationId", id);
    button->setButtonPixelSize(navigationButtonSize);
    button->setMaximumWidth(QWIDGETSIZE_MAX);
    button->setIconPixelSize(20);
    button->setFocusPolicy(Qt::TabFocus);
    auto *row = new QHBoxLayout(button);
    row->setContentsMargins(41, 0, 7, 0);
    auto *label = new QLabel(title, button);
    label->setObjectName(QStringLiteral("pageNavigationLabel"));
    label->setTextFormat(Qt::PlainText);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(label);
    column->addWidget(button);
    return button;
}

QList<IconButton *> MainWindow::orderedNavigationButtons(const AppSettings &settings) const
{
    auto remaining = m_navigationButtons;
    QList<IconButton *> ordered;
    for (const auto &id : settings.navigationItemOrder) {
        const auto match = std::ranges::find_if(remaining, [&id](const QPushButton *button) {
            return button->property("navigationId").toString() == id;
        });
        if (match != remaining.end()) {
            ordered.append(*match);
            remaining.erase(match);
        }
    }
    ordered.append(remaining);
    return ordered;
}

void MainWindow::updateNavigationBar(const AppSettings &settings)
{
    const auto ordered = orderedNavigationButtons(settings);
    auto *outer = static_cast<QVBoxLayout *>(m_navigationBar->layout());
    const bool searchAtTop = !ordered.isEmpty()
        && ordered.first()->property("navigationId").toString() == QStringLiteral("workspace_search");
    for (auto *button : ordered)
        outer->removeWidget(button);
    for (auto *button : ordered) {
        const auto id = button->property("navigationId").toString();
        if (button == ordered.first() && searchAtTop)
            outer->insertWidget(1, button);
        else
            outer->addWidget(button);
        button->setVisible(!settings.hiddenNavigationItems.contains(id));
    }

    QWidget *previous = nullptr;
    const auto appendToTabOrder = [&previous](QWidget *button) {
        if (previous) QWidget::setTabOrder(previous, button);
        previous = button;
    };
    for (int index = 0; index < outer->count(); ++index) {
        auto *widget = outer->itemAt(index)->widget();
        if (auto *scroll = qobject_cast<QScrollArea *>(widget)) {
            auto *middle = scroll->widget()->layout();
            for (int item = 0; item < middle->count(); ++item) {
                auto *entry = middle->itemAt(item);
                if (auto *button = qobject_cast<QPushButton *>(entry->widget()))
                    appendToTabOrder(button);
                else if (auto *section = entry->layout()) {
                    for (int custom = 0; custom < section->count(); ++custom)
                        appendToTabOrder(section->itemAt(custom)->widget());
                }
            }
        } else {
            appendToTabOrder(widget);
        }
    }
    m_navigationBar->setVisible(settings.navigationBarVisible);
    m_navigationHint->setVisible(settings.navigationBarVisible);
}

void MainWindow::updatePopupBackdrop(const QWidget *hiding)
{
    const bool searchVisible = m_globalSearch != hiding && m_globalSearch->isVisible();
    const bool modalVisible = std::ranges::any_of(findChildren<QDialog *>(), [hiding](const QDialog *dialog) {
        return dialog != hiding && dialog->isWindow() && dialog->isModal() && dialog->isVisible();
    });
    if (searchVisible || modalVisible) {
        m_popupBackdrop->setGeometry(centralWidget()->rect());
        m_popupBackdrop->raise();
        if (searchVisible) m_globalSearch->raise();
        m_popupBackdrop->show();
    } else {
        m_popupBackdrop->hide();
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    if (type == QEvent::Resize && watched == centralWidget()) {
        m_popupBackdrop->setGeometry(centralWidget()->rect());
    } else if (type == QEvent::Show || type == QEvent::Hide) {
        if (watched == m_globalSearch) {
            updatePopupBackdrop(type == QEvent::Hide ? m_globalSearch : nullptr);
        } else if (auto *dialog = qobject_cast<QDialog *>(watched); dialog && dialog->isWindow()) {
            for (auto *parent = dialog->parentWidget(); parent; parent = parent->parentWidget()) {
                if (parent != this) continue;
                updatePopupBackdrop(type == QEvent::Hide ? dialog : nullptr);
                break;
            }
        }
    }
    if (type == QEvent::FocusOut || type == QEvent::WindowDeactivate || type == QEvent::MouseButtonPress)
        m_navigationPrefix.invalidate();
    if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress)
        return QMainWindow::eventFilter(watched, event);

    const auto *receiver = qobject_cast<QWidget *>(watched);
    if (!receiver || receiver->window() != this || !isActiveWindow() ||
        QApplication::activePopupWidget() || QApplication::activeModalWidget() || m_globalSearch->isVisible())
        return false;
    for (const auto *widget = receiver; widget; widget = widget->parentWidget()) {
        if (widget->inputMethodQuery(Qt::ImEnabled).toBool()) return false;
    }

    const auto *key = static_cast<QKeyEvent *>(event);
    if (key->key() >= Qt::Key_Shift && key->key() <= Qt::Key_Alt) return false;
    constexpr qint64 prefixTimeoutMs = 1500;
    const auto prefixLength = m_navigationPrefix.isValid() && !m_navigationPrefix.hasExpired(prefixTimeoutMs)
                                  ? m_navigationKeyCount : 0;
    QAction *match = nullptr;
    bool ambiguous = false;
    bool partialMatch = false;
    for (auto *action : m_navigationActions) {
        const auto shortcut = action->shortcut();
        if (!action->isEnabled() || !action->isVisible() || !startsWithTextKey(shortcut) ||
            shortcut.count() <= prefixLength || shortcut[prefixLength] != key->keyCombination())
            continue;
        qsizetype index = 0;
        while (index < prefixLength && shortcut[index] == m_navigationKeys[index]) ++index;
        if (index != prefixLength) continue;
        if (shortcut.count() == prefixLength + 1) {
            ambiguous |= match != nullptr;
            match = action;
        } else {
            partialMatch = true;
        }
    }

    if (!match && !partialMatch) {
        m_navigationPrefix.invalidate();
        return false;
    }
    // Claim matching keys before QAction processes shortcuts such as the standalone W.
    event->accept();
    if (type == QEvent::ShortcutOverride) return true;
    if (key->isAutoRepeat() && (prefixLength != 0 || !m_repeatingTextActions.contains(match))) return true;
    if (match) {
        m_navigationPrefix.invalidate();
        if (!ambiguous) match->trigger();
    } else {
        m_navigationKeys[prefixLength] = key->keyCombination();
        m_navigationKeyCount = prefixLength + 1;
        m_navigationPrefix.start();
    }
    return true;
}

void MainWindow::recordActiveTab()
{
    const auto *pane = m_workspace->activePane();
    if (!pane) return;
    const auto id = pane->currentContentId();
    if (id.isEmpty() || m_recentlyActiveTabs.value(0) == id) return;
    m_recentlyActiveTabs.removeAll(id);
    m_recentlyActiveTabs.prepend(id);
}

void MainWindow::returnToPreviousActiveTab()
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

QWidget *MainWindow::activeBrowsePage() const
{
    auto *pane = m_workspace->activePane();
    auto *page = pane ? pane->contentWidget(pane->currentContentId()) : nullptr;
    if (qobject_cast<ShelfPage *>(page) || qobject_cast<WorkPage *>(page) || qobject_cast<PersonPage *>(page))
        return page;
    return nullptr;
}

void MainWindow::scrollActiveBrowsePage(int direction)
{
    auto *page = activeBrowsePage();
    if (auto *shelf = qobject_cast<ShelfPage *>(page)) shelf->scrollByStep(direction);
    else if (auto *works = qobject_cast<WorkPage *>(page)) works->scrollByStep(direction);
    else if (auto *people = qobject_cast<PersonPage *>(page)) people->scrollByStep(direction);
}

QWidget *MainWindow::activePersonCapturePage() const
{
    auto *pane = m_workspace->activePane();
    auto *page = pane ? pane->contentWidget(pane->currentContentId()) : nullptr;
    return qobject_cast<PersonPage *>(page) || qobject_cast<PersonDetailPage *>(page) ? page : nullptr;
}

void MainWindow::captureActivePersonPage()
{
    auto *page = activePersonCapturePage();
    if (!page || !page->isVisible()) return;
    const auto screenshot = [page] {
        if (auto *people = qobject_cast<PersonPage *>(page)) return people->grabLoadedCards();
        return static_cast<PersonDetailPage *>(page)->grabDetails();
    }();
    if (screenshot.isNull()) return;

    QImage image = screenshot.toImage();
    image.setColorSpace(ThemeService::outputColorSpace());
    const QString path = QFileDialog::getSaveFileName(
        this, QCoreApplication::translate("Darkeye", "保存截图"), QStringLiteral("screenshot.png"),
        QCoreApplication::translate("Darkeye", "PNG 图片 (*.png);;JPEG 图片 (*.jpg)"));
    if (!path.isEmpty() && !image.save(path))
        Toast::showWarning(this, QCoreApplication::translate("Darkeye", "截图保存失败。"), &m_themeService);
}

void MainWindow::registerApplicationActions()
{
    m_shortcutActions = new QActionGroup(this);
    QJsonObject userShortcuts;
    QFile shortcutFile(m_paths.shortcutsFile());
    if (shortcutFile.open(QIODevice::ReadOnly))
    {
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(shortcutFile.readAll(), &parseError);
        if (parseError.error == QJsonParseError::NoError && document.isObject())
        {
            userShortcuts = document.object();
        }
    }
    const auto createAction = [this, &userShortcuts](const QString &id, const QString &title,
                                                   const QKeySequence &defaultKey)
    {
        auto *action = new QAction(title, m_shortcutActions);
        action->setObjectName(id);
        action->setData(QVariant::fromValue(defaultKey));
        const auto configured = userShortcuts.value(id);
        action->setShortcut(configured.isString()
                                ? QKeySequence::fromString(configured.toString(), QKeySequence::PortableText)
                                : defaultKey);
        return action;
    };
    const auto addAction = [this, &createAction](const QString &id, const QString &title,
                                                const QKeySequence &defaultKey, auto callback)
    {
        auto *action = createAction(id, title, defaultKey);
        connect(action, &QAction::triggered, this, callback);
        this->addAction(action);
        return action;
    };
    const auto addNavigationAction = [this, &createAction](const QString &id, const QString &title,
                                                         const QKeySequence &defaultKey, auto callback) {
        auto *action = createAction(id, title, defaultKey);
        m_navigationActions.append(action);
        connect(action, &QAction::triggered, this, callback);
        const auto updateRegistration = [this, action] {
            m_navigationPrefix.invalidate();
            // Text sequences are matched only outside input widgets by the event filter.
            if (startsWithTextKey(action->shortcut())) removeAction(action);
            else if (!actions().contains(action)) this->addAction(action);
        };
        connect(action, &QAction::changed, this, updateRegistration);
        updateRegistration();
        return action;
    };

    // Qt maps Ctrl shortcuts to Command on macOS.
    [[maybe_unused]] auto *search = addAction(
        QStringLiteral("workspace_search"), QCoreApplication::translate("Darkeye", "搜索实体"),
        QKeySequence(Qt::CTRL | Qt::Key_O), [this] { openWorkspaceSearch(false); });
    [[maybe_unused]] auto *commands = addAction(
        QStringLiteral("workspace_commands"), QCoreApplication::translate("Darkeye", "打开命令面板"),
        QKeySequence(Qt::CTRL | Qt::Key_P), [this] { openWorkspaceSearch(true); });
#ifdef Q_OS_MACOS
    auto *workspaceMenu = menuBar()->addMenu(QCoreApplication::translate("Darkeye", "工作区"));
    workspaceMenu->setObjectName(QStringLiteral("workspaceMenu"));
    workspaceMenu->addAction(search);
    workspaceMenu->addAction(commands);
#endif
    [[maybe_unused]] auto *settingsAction = addAction(
              QStringLiteral("open_settings"), QCoreApplication::translate("Darkeye", "打开设置"),
              QKeySequence(Qt::CTRL | Qt::Key_Comma), [this] {
                  openSettings();
                  m_globalSearch->hide();
              });
#ifdef Q_OS_MACOS
    workspaceMenu->addAction(settingsAction);
#endif
    addAction(QStringLiteral("toggle_left_sidebar"), QCoreApplication::translate("Darkeye", "打开或关闭左边栏"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_1),
              [this] { m_workspace->toggleSidebar(myads::SidebarSide::Left); });
    addAction(QStringLiteral("toggle_right_sidebar"), QCoreApplication::translate("Darkeye", "打开或关闭右边栏"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_2),
              [this] { m_workspace->toggleSidebar(myads::SidebarSide::Right); });
    [[maybe_unused]] auto *closeTab = addAction(
        QStringLiteral("close_tab"), QCoreApplication::translate("Darkeye", "关闭当前标签"),
        QKeySequence::Close, &MainWindow::closeCurrentTab);
#ifdef Q_OS_MACOS
    workspaceMenu->addAction(closeTab);
#endif
    auto *closeTabSingleKey = addAction(
        QStringLiteral("close_tab_single_key"), QCoreApplication::translate("Darkeye", "关闭当前标签（单键）"),
        QKeySequence(Qt::Key_X), &MainWindow::closeCurrentTab);
    closeTabSingleKey->setAutoRepeat(false);
    const auto cycleActivePaneTab = [this](int offset) {
        auto *pane = m_workspace->activePane();
        if (!pane || pane->contentCount() < 2) return;
        const auto tabs = pane->contentIds();
        const auto current = tabs.indexOf(pane->currentContentId());
        const auto next = (current + offset + tabs.size()) % tabs.size();
        pane->setCurrentContentId(tabs.at(next));
    };
    addNavigationAction(QStringLiteral("next_tab"), QCoreApplication::translate("Darkeye", "当前窗格：下一个标签页"),
                        QKeySequence(Qt::Key_G, Qt::Key_T), [cycleActivePaneTab] { cycleActivePaneTab(1); });
    addNavigationAction(QStringLiteral("previous_tab"), QCoreApplication::translate("Darkeye", "当前窗格：上一个标签页"),
                        QKeySequence(QKeyCombination(Qt::Key_G), Qt::ShiftModifier | Qt::Key_T), [cycleActivePaneTab] { cycleActivePaneTab(-1); });
    addNavigationAction(QStringLiteral("previous_active_tab"), QCoreApplication::translate("Darkeye", "返回上一个激活的标签页"),
                        QKeySequence(Qt::Key_G, Qt::Key_B), &MainWindow::returnToPreviousActiveTab);
    const auto cyclePane = [this](int offset) {
        const auto panes = m_workspace->visiblePaneIds();
        const auto *active = m_workspace->activePane();
        if (!active || panes.size() < 2) return;
        const auto current = panes.indexOf(active->paneId());
        const auto next = (current + offset + panes.size()) % panes.size();
        if (auto *pane = m_workspace->pane(panes.at(next))) {
            pane->focusTabBar();
            m_workspace->setActivePane(pane);
        }
    };
    addNavigationAction(QStringLiteral("next_pane"), QCoreApplication::translate("Darkeye", "切换到下一个窗格"),
                        QKeySequence(Qt::Key_G, Qt::Key_W), [cyclePane] { cyclePane(1); });
    addNavigationAction(QStringLiteral("previous_pane"), QCoreApplication::translate("Darkeye", "切换到上一个窗格"),
                        QKeySequence(QKeyCombination(Qt::Key_G), Qt::ShiftModifier | Qt::Key_W), [cyclePane] { cyclePane(-1); });
    auto *scrollDown = addNavigationAction(QStringLiteral("browse_scroll_down"),
        QCoreApplication::translate("Darkeye", "浏览页面向下滚动"),
        QKeySequence(Qt::Key_J), [this] { scrollActiveBrowsePage(1); });
    auto *scrollUp = addNavigationAction(QStringLiteral("browse_scroll_up"),
        QCoreApplication::translate("Darkeye", "浏览页面向上滚动"),
        QKeySequence(Qt::Key_K), [this] { scrollActiveBrowsePage(-1); });
    m_repeatingTextActions = {scrollDown, scrollUp};
    const auto updateScrollActions = [this, scrollDown, scrollUp] {
        const bool enabled = activeBrowsePage() != nullptr;
        scrollDown->setEnabled(enabled);
        scrollUp->setEnabled(enabled);
    };
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged, this, updateScrollActions);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged, this, updateScrollActions);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged, this, updateScrollActions);
    updateScrollActions();

    addAction(QStringLiteral("add_masturbation_record"), QCoreApplication::translate("Darkeye", "添加自慰记录"),
              QStringLiteral("M"), [this]
              {
                  AddMasturbationDialog dialog(m_publicDatabase, m_privateDatabase, this);
                  connect(&dialog, &AddMasturbationDialog::recordAdded, this,
                          &MainWindow::refreshPersonalRecordPanels);
                  dialog.exec();
              });
    addAction(QStringLiteral("add_quick_work"), QCoreApplication::translate("Darkeye", "添加作品与补全信息"),
              QStringLiteral("W"), [this] {
                  AddQuickWorkDialog dialog(m_publicDatabase, *m_crawlerScheduler, m_themeService, this);
                  dialog.exec();
              });
    addAction(QStringLiteral("add_actress"), QCoreApplication::translate("Darkeye", "添加女优"),
              QKeySequence(), [this] {
                  AddPersonDialog dialog(PersonKind::Actress, m_publicDatabase, this);
                  connect(&dialog, &AddPersonDialog::personAdded, this,
                          [this] { queueWorkspaceRefresh(ActressesChanged); });
                  dialog.exec();
              });
    addAction(QStringLiteral("add_actor"), QCoreApplication::translate("Darkeye", "添加男优"),
              QKeySequence(), [this] {
                  AddPersonDialog dialog(PersonKind::Actor, m_publicDatabase, this);
                  connect(&dialog, &AddPersonDialog::personAdded, this,
                          [this] { queueWorkspaceRefresh(ActorsChanged); });
                  dialog.exec();
              });
    addAction(QStringLiteral("add_makelove_record"), QCoreApplication::translate("Darkeye", "添加做爱记录"),
              QStringLiteral("L"), [this]
              {
                  AddMakeLoveDialog dialog(m_privateDatabase, this);
                  connect(&dialog, &AddMakeLoveDialog::recordAdded, this,
                          &MainWindow::refreshPersonalRecordPanels);
                  dialog.exec();
              });
    addAction(QStringLiteral("add_sexual_rousal_record"), QCoreApplication::translate("Darkeye", "添加晨勃记录"),
              QStringLiteral("A"), [this]
              {
                  AddSexualArousalDialog dialog(m_privateDatabase, this);
                  connect(&dialog, &AddSexualArousalDialog::recordAdded, this,
                          &MainWindow::refreshPersonalRecordPanels);
                  dialog.exec();
              });
    addAction(QStringLiteral("open_help"), QCoreApplication::translate("Darkeye", "在线帮助"), QStringLiteral("H"),
              [] { QDesktopServices::openUrl(utils::documentationUrl()); });
    auto *capture = addAction(QStringLiteral("capture"), QCoreApplication::translate("Darkeye", "人物页面截图"),
                              QKeySequence(Qt::Key_C), &MainWindow::captureActivePersonPage);
    capture->setAutoRepeat(false);
    const auto updateCaptureAction = [this, capture] {
        capture->setEnabled(activePersonCapturePage() != nullptr);
    };
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged, this, updateCaptureAction);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged, this, updateCaptureAction);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged, this, updateCaptureAction);
    updateCaptureAction();
#ifdef Q_OS_MACOS
    installMacWorkspaceShortcuts(*this, *m_shortcutActions);
#endif
    qApp->installEventFilter(this);
}

void MainWindow::openWorkspaceSearch(bool commands)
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
                                       m_routeTitles.value(route)).toString();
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

void MainWindow::openWorkspaceSearchResult(const QString &route)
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

QString MainWindow::resolveWorkspaceRoute(const QString &route) const
{
    const auto base = route.section(u'/', 0, 0);
    qint64 id = route.section(u'/', 1, 1).toLongLong();
    if (id <= 0) return route;
    const qint64 originalId = id;
    if (base == QStringLiteral("tag")) {
        id = ReferenceRepository(m_publicDatabase).resolveTagId(id).value_or(id);
    } else if (shelfReferenceRoutes.contains(base) || base == QStringLiteral("actress_detail")
               || base == QStringLiteral("actor_works") || base == QStringLiteral("modify_actress")
               || base == QStringLiteral("modify_actor")) {
        const QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
        const auto prefix = QStringLiteral("workspace/entityRedirects/") + base + u'/';
        const auto table = shelfReferenceRoutes.contains(base) ? base
            : (base == QStringLiteral("actress_detail") || base == QStringLiteral("modify_actress"))
                ? QStringLiteral("actress") : QStringLiteral("actor");
        QSet<qint64> visited;
        while (!visited.contains(id)) {
            visited.insert(id);
            const auto target = settings.value(prefix + QString::number(id)).toLongLong();
            if (target <= 0) break;
            // A replacement public database may contain a real entity with the old ID.
            QSqlQuery exists(m_publicDatabase);
            exists.prepare(QStringLiteral("SELECT 1 FROM %1 WHERE %1_id=?").arg(table));
            exists.addBindValue(id);
            if (!exists.exec() || exists.next()) break;
            id = target;
        }
    }
    if (id == originalId) return route;
    const auto suffix = route.section(u'/', 2);
    auto resolved = base + u'/' + QString::number(id);
    if (!suffix.isEmpty()) resolved += u'/' + suffix;
    return resolved;
}

void MainWindow::rememberWorkspaceRedirect(const QString &base, qint64 sourceId, qint64 targetId)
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

void MainWindow::updateRemovedPersonDetails(qint64 sourceId, qint64 targetId)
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

void MainWindow::referenceRedirected(ReferenceKind kind, qint64 sourceId, qint64 targetId)
{
    rememberWorkspaceRedirect(reference_schema::tableName(kind), sourceId, targetId);
    m_workFilter->redirectReference(kind, sourceId, targetId);
    const auto pages = m_routePages.values();
    for (const auto &page : pages) {
        if (auto *editor = qobject_cast<AddWorkTabPage3 *>(page.data()))
            editor->applyReferenceRedirect(kind, sourceId, targetId);
        else if (auto *shelf = qobject_cast<ShelfPage *>(page.data()))
            shelf->redirectReference(kind, sourceId, targetId);
    }
}

void MainWindow::populateThemeSelector()
{
    const QList<QPair<ThemeId, QString>> themes = {
        {ThemeId::Light, QCoreApplication::translate("Darkeye", "亮色主题")},
        {ThemeId::Dark, QCoreApplication::translate("Darkeye", "暗色主题")},
        {ThemeId::Red, QCoreApplication::translate("Darkeye", "红色")},
        {ThemeId::Yellow, QCoreApplication::translate("Darkeye", "黄色")},
        {ThemeId::Green, QCoreApplication::translate("Darkeye", "绿色")},
        {ThemeId::Blue, QCoreApplication::translate("Darkeye", "蓝色")},
        {ThemeId::Purple, QCoreApplication::translate("Darkeye", "紫色")},
    };
    for (const auto &[theme, label] : themes)
    {
        m_themeSelector->addItem(label, static_cast<int>(theme));
        if (theme == m_themeService.current())
        {
            m_themeSelector->setCurrentIndex(m_themeSelector->count() - 1);
        }
    }
}

void MainWindow::changeTheme(int index)
{
    const ThemeId theme = static_cast<ThemeId>(m_themeSelector->itemData(index).toInt());
    const QString settingsFile = m_paths.settingsFile();
    AppSettings appSettings = settings::app(settingsFile);
    auto primary = OklchColor::fromString(appSettings.customPrimaryOklch);
    if (!primary)
        primary = OklchColor::fromHex(appSettings.customPrimary, ThemeTokens::defaultColorSpace);
    if (!m_themeService.setTheme(theme, primary ? primary->hex(ThemeService::colorMode()) : QString()))
    {
        return;
    }

    appSettings.themeId = ThemeService::toSettings(theme);
    settings::saveApp(appSettings, settingsFile);
}

void MainWindow::refreshPersonalRecordPanels()
{
    if (auto *page = qobject_cast<StatisticsChartPage *>(m_routePages.value(QStringLiteral("chart")).data()))
        page->refreshWorkQuery();
    if (auto *page = qobject_cast<TopActressesPage *>(m_routePages.value(topActressesRoute).data()))
        page->refresh();
    if (auto *page = qobject_cast<RecordHeatmapPage *>(m_routePages.value(recordHeatmapRoute).data()))
        page->refresh();
}

void MainWindow::queueWorkspaceRefresh(WorkspaceChanges changes, qint64 workId)
{
    if (!m_pendingWorkspaceChanges)
        QTimer::singleShot(0, this, &MainWindow::refreshWorkspace);

    m_pendingWorkspaceChanges |= changes;
    if (changes.testFlag(WorksChanged)) {
        if (workId > 0)
            m_pendingChangedWorkIds.insert(workId);
        else
            m_refreshAllGraphWorks = true;
    }
}

void MainWindow::refreshWorkspace()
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

void MainWindow::updateLocalGraphFocus()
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

void MainWindow::updateLocalGraph()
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

void MainWindow::updateTimelineFocus()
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

void MainWindow::updateTimeline()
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

void MainWindow::connectShelfPage(ShelfPage *shelf)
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
    connect(shelf, &ShelfPage::editRequested, this, &MainWindow::openWorkEditor);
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

void MainWindow::startNextActressSync()
{
    if (m_backgroundActressSync == nullptr || m_backgroundActressSync->isBusy())
        return;
    while (!m_pendingActressSyncs.isEmpty())
    {
        const qint64 actressId = m_pendingActressSyncs.dequeue();
        if (m_backgroundActressSync->start(actressId))
            return;
        // No valid Japanese name or an unavailable endpoint: do not leave the
        // id permanently blocked from future enrichment attempts.
        m_pendingActressSyncIds.remove(actressId);
    }
}

void MainWindow::enqueueActressSyncs(const QList<qint64> &actressIds)
{
    for (const qint64 actressId : actressIds)
    {
        if (actressId > 0 && !m_pendingActressSyncIds.contains(actressId))
        {
            m_pendingActressSyncIds.insert(actressId);
            m_pendingActressSyncs.enqueue(actressId);
        }
    }
    startNextActressSync();
}

void MainWindow::showWorkInShelf(qint64 workId)
{
    if (workId > 0) navigateTo(QStringLiteral("work_detail/") + QString::number(workId));
}

void MainWindow::connectWorkPage(WorkPage *works)
{
    connect(works, &WorkPage::detailRequested, this, &MainWindow::showWorkInShelf);
    connect(works, &WorkPage::editRequested, this, &MainWindow::openWorkEditor);
    connect(works, &WorkPage::filteredWorksChanged, this, [this, works] {
        if (m_localGraphSource == works) updateLocalGraph();
        if (m_timelineSource == works) updateTimeline();
    });
}

void MainWindow::showWorkInShelfWithFilterFallback(qint64 workId)
{
    if (workId > 0)
        navigateTo(QStringLiteral("work_detail/") + QString::number(workId), true,
                   ActressOpenMode::Automatic, ShelfFilterPolicy::ResetToRandomIfExcluded);
}

void MainWindow::openPerson(PersonKind kind, qint64 id)
{
    if (id > 0) navigateTo((kind == PersonKind::Actress ? QStringLiteral("actress_detail/")
                         : QStringLiteral("actor_works/")) + QString::number(id));
}

void MainWindow::openWorkEditor(qint64 id)
{
    if (id > 0) navigateTo(QStringLiteral("work_edit/") + QString::number(id));
}

QString MainWindow::workspaceFile() const
{
    return QDir(QFileInfo(m_paths.settingsFile()).absolutePath()).filePath(QStringLiteral("workspace-v2.json"));
}

QString MainWindow::savedWorkspacesDirectory() const
{
    return QFileInfo(m_paths.settingsFile()).dir().filePath(QStringLiteral("saved-workspaces"));
}

void MainWindow::saveNamedWorkspace()
{
    const auto title = QCoreApplication::translate("Darkeye", "保存工作区");
    bool accepted = false;
    const auto name = QInputDialog::getText(this, title,
        QCoreApplication::translate("Darkeye", "工作区名称"), QLineEdit::Normal, {}, &accepted).trimmed();
    if (!accepted) return;
    if (name.isEmpty()) {
        QMessageBox::warning(this, title, QCoreApplication::translate("Darkeye", "请输入工作区名称"));
        return;
    }
    const auto path = QDir(savedWorkspacesDirectory()).filePath(namedWorkspaceFilename(name));
    if (QFile::exists(path) && QMessageBox::question(this, title,
            QCoreApplication::translate("Darkeye", "要覆盖已保存的工作区「%1」吗？").arg(name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    auto layout = workspaceLayout();
    layout.insert(workspaceNameKey, name);
    layout.insert(QStringLiteral("left_sidebar_open"), m_workspace->isSidebarOpen(myads::SidebarSide::Left));
    layout.insert(QStringLiteral("right_sidebar_open"), m_workspace->isSidebarOpen(myads::SidebarSide::Right));
    QString error;
    if (myads::saveLayoutAtomic(path, layout, &error)) {
        refreshSavedWorkspaceButtons();
        Toast::showSuccess(this, QCoreApplication::translate("Darkeye", "已保存工作区「%1」").arg(name), &m_themeService);
    } else {
        QMessageBox::warning(this, title, error);
    }
}

QStringList MainWindow::savedWorkspaceNames() const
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

void MainWindow::refreshSavedWorkspaceButtons()
{
    while (auto *item = m_savedWorkspaceButtonsLayout->takeAt(0)) {
        item->widget()->hide();
        item->widget()->setParent(nullptr);
        item->widget()->deleteLater();
        delete item;
    }
    for (const auto &name : savedWorkspaceNames()) {
        auto *button = addNavigationButton(m_savedWorkspaceButtonsLayout, savedWorkspaceRoutePrefix + name,
                                           name, QStringLiteral("layers"));
        button->findChild<QLabel *>(QStringLiteral("pageNavigationLabel"))
            ->setVisible(m_navigationBar->property("expanded").toBool());
        connect(button, &QPushButton::clicked, this, [this, name] { loadNamedWorkspace(name); });
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QWidget::customContextMenuRequested, this, [this, button, name](const QPoint &position) {
            QMenu menu;
            auto *remove = menu.addAction(QCoreApplication::translate("Darkeye", "删除工作区"));
            connect(remove, &QAction::triggered, this, [this, name] { deleteNamedWorkspace(name); });
            menu.exec(button->mapToGlobal(position));
        });
    }
    updateNavigationBar(settings::app(m_paths.settingsFile()));
}

void MainWindow::chooseSavedWorkspace(const QString &routePrefix)
{
    QList<QPair<QString, QString>> entries;
    for (const auto &name : savedWorkspaceNames())
        entries.append({routePrefix + name, name});
    m_globalSearch->open(WorkspaceSearch::Mode::SavedWorkspaces, std::move(entries));
}

void MainWindow::deleteNamedWorkspace(const QString &name)
{
    const auto title = QCoreApplication::translate("Darkeye", "删除工作区");
    QMessageBox confirmation(QMessageBox::Question, title,
            QCoreApplication::translate("Darkeye", "要删除已保存的工作区「%1」吗？").arg(name),
            QMessageBox::Yes | QMessageBox::No, this);
    confirmation.setTextFormat(Qt::PlainText);
    confirmation.setDefaultButton(QMessageBox::No);
    if (confirmation.exec() != QMessageBox::Yes) return;

    QFile file(QDir(savedWorkspacesDirectory()).filePath(namedWorkspaceFilename(name)));
    if (file.remove()) {
        refreshSavedWorkspaceButtons();
        Toast::showSuccess(this, QCoreApplication::translate("Darkeye", "已删除工作区「%1」").arg(name), &m_themeService);
    } else {
        QMessageBox::warning(this, title, file.errorString());
    }
}

void MainWindow::loadNamedWorkspace(const QString &name)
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
            const auto route = resolveWorkspaceRoute(QStringLiteral("actress_detail/%1").arg(*switchActressId));
            const auto personId = route.section(u'/', 1, 1).toLongLong();
            if (detail && detail->currentPersonId() != personId) {
                if (personId <= 0 || !detail->showPerson(personId, false))
                    detail->clearPerson();
            }
        }
    } else if (!error.isEmpty()) {
        QMessageBox::warning(this, QCoreApplication::translate("Darkeye", "加载工作区失败"), error);
    }
}

std::optional<myads::ContentConfig> MainWindow::workspaceContent(const QJsonObject &descriptor)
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

bool MainWindow::restoreWorkspacePreset(const QString &resource, bool openLeftSidebar, bool openRightSidebar,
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
        QMessageBox::warning(this, QCoreApplication::translate("Darkeye", "恢复预设工作区布局失败"), error);
    else
        qWarning() << "Workspace preset restore:" << error;
    return false;
}

void MainWindow::closeCurrentTab()
{
    auto *pane = m_workspace->activePane();
    if (pane) pane->removeContent(pane->currentContentId());
}

void MainWindow::registerPage(const QString &menuTitle, const QString &routeName)
{
    // Registration is metadata only; each page is created on demand.
    m_routeTitles.insert(routeName, menuTitle);
}

QMap<QString, QString> MainWindow::workspaceCommandPages() const
{
    auto pages = m_routeTitles;
    pages.remove(QStringLiteral("help")); // Listed as a command.
    pages.insert(QStringLiteral("setting"), QCoreApplication::translate("Darkeye", "设置"));
    pages.insert(WorkspaceSearch::independentActressCommand, QCoreApplication::translate("Darkeye", "女演员详情（独立页）"));
    for (const auto &route : {QStringLiteral("modify_actress"), QStringLiteral("modify_actor")})
        pages.remove(route);
    return pages;
}

QWidget *MainWindow::ensurePage(const QString &routeName, qint64 switchActressId)
{
    if (routeName == QStringLiteral("work_filters")) return m_workFilter;
    if (m_routePages.value(routeName)) return m_routePages.value(routeName);
    const QString resolvedRoute = resolveWorkspaceRoute(routeName);
    const QString base = resolvedRoute.section('/', 0, 0);
    const QString argument = resolvedRoute.section('/', 1);
    const qint64 id = argument.toLongLong();
    QWidget *widget = nullptr;
    QString title = m_routeTitles.value(base);
    if (base == QStringLiteral("search") && !argument.isEmpty()) {
        auto *results = new WorkspaceSearch(m_publicDatabase, {}, nullptr,
                                            WorkspaceSearch::Presentation::ResultsPage);
        connect(results, &WorkspaceSearch::openRequested, this, &MainWindow::openWorkspaceSearchResult);
        const auto query = QUrl::fromPercentEncoding(argument.toLatin1());
        results->search(query);
        widget = results;
        title = QCoreApplication::translate("Darkeye", "搜索 · ") + query;
    } else if (base == QStringLiteral("actress_detail")) {
        const bool switching = routeName == actressSwitchRoute;
        const auto personId = switching && switchActressId > 0
            ? resolveWorkspaceRoute(QStringLiteral("actress_detail/%1").arg(switchActressId)).section(u'/', 1, 1).toLongLong()
            : argument.section(u'/', 0, 0).toLongLong();
        if (!switching && personId <= 0) return nullptr;
        auto *detail = static_cast<PersonDetailPage *>(createPage(base, nullptr));
        const bool loaded = personId > 0 && detail->showPerson(personId, false);
        if (!switching && !loaded) {
            delete detail;
            return nullptr;
        }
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
        widget = editor;
        title = QCoreApplication::translate("Darkeye", "编辑 · ") + people.first().name;
    } else if (base == QStringLiteral("work_edit") && id > 0) {
        const auto work = WorkRepository(m_publicDatabase).findById(id);
        if (!work || work->deleted) return nullptr;
        auto *editor = static_cast<AddWorkTabPage3 *>(createPage(base, nullptr));
        editor->loadWorkAsync(id);
        title = QCoreApplication::translate("Darkeye", "编辑 · ") + work->serialNumber;
        widget = editor;
    } else if (routeName == newWorkRoute) {
        auto *editor = static_cast<AddWorkTabPage3 *>(createPage(routeName, nullptr));
        title = QCoreApplication::translate("Darkeye", "新建作品");
        widget = editor;
    } else if ((base == QStringLiteral("tag") || shelfReferenceRoutes.contains(base)) && id > 0) {
        auto *shelf = new ShelfPage(m_publicDatabase, m_privateDatabase, m_themeService,
                                    m_paths.workCoverDirectory(), m_paths.fanartDirectory());
        connectShelfPage(shelf);
        if (base == QStringLiteral("tag")) shelf->filterByTag(id);
        else (shelf->*shelfReferenceRoutes.constFind(base)->apply)(id);
        title = QCoreApplication::translate("Darkeye", "分类作品 · %1 %2").arg(base).arg(id);
        widget = shelf;
    } else if (m_routeTitles.contains(base) && argument.isEmpty() && !base.contains(QStringLiteral("detail")) && !base.startsWith(QStringLiteral("modify"))) {
        widget = createPage(base, nullptr);
    }
    if (!widget) return nullptr;
    widget->setParent(this);
    widget->hide();
    const QMap<QString, QString> names{{QStringLiteral("actress"), QStringLiteral("ActressPage")},
        {QStringLiteral("actor"), QStringLiteral("ActorPage")}, {QStringLiteral("actress_detail"), QStringLiteral("ActressDetailPage")},
        {QStringLiteral("modify_actress"), QStringLiteral("ModifyActressPage")},
        {QStringLiteral("modify_actor"), QStringLiteral("ModifyActorPage")}};
    if (names.contains(base)) widget->setObjectName(names.value(base));
    if (widget->objectName().isEmpty()) widget->setObjectName(QString::fromLatin1(widget->metaObject()->className()).section(QStringLiteral("::"), -1));
    widget->setWindowTitle(title);
    widget->setProperty("workspaceRoute", routeName);
    m_routePages.insert(routeName, widget);
    return widget;
}

QWidget *MainWindow::createCollectionManagementPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    page->setObjectName(QStringLiteral("CollectionManagementPage"));
    auto *content = addPageScrollArea(page);
    content->setObjectName(QStringLiteral("CollectionManagementContent"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(Spacing::Page);
    layout->setSpacing(Spacing::GroupGap);

    auto *heading = new DesignLabel(m_routeTitles.value(collectionManagementRoute), content);
    heading->setObjectName(QStringLiteral("CollectionManagementHeading"));
    layout->addWidget(heading);

    auto *cards = new FlowLayout(nullptr, 0, Spacing::GroupGap);
    layout->addLayout(cards);
    layout->addStretch();

    using Entry = QPair<QString, QString>;
    const auto route = [this](const QString &id) -> Entry { return {id, m_routeTitles.value(id)}; };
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
                    m_globalSearch->open(picker.value(), {});
                else
                    navigateTo(id);
            });
        }
        cards->addWidget(card);
    };

    addCard(QCoreApplication::translate("Darkeye", "作品录入"),
            QCoreApplication::translate("Darkeye", "新增作品、导入 CSV、补全信息"),
            {{newWorkRoute, QCoreApplication::translate("Darkeye", "新建作品")},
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
    addCard(m_routeTitles.value(QStringLiteral("manage_trash")),
            QCoreApplication::translate("Darkeye", "恢复作品或永久删除"),
            {route(QStringLiteral("manage_trash"))});
    addCard(m_routeTitles.value(QStringLiteral("manage_records")),
            QCoreApplication::translate("Darkeye", "管理私人记录与统计"),
            {route(QStringLiteral("manage_records")),
             action(QStringLiteral("add_sexual_rousal_record")), action(QStringLiteral("add_makelove_record")),
             action(QStringLiteral("add_masturbation_record"))});
    return page;
}

QWidget *MainWindow::createPage(const QString &routeName, QWidget *parent)
{
    if (routeName == collectionManagementRoute)
        return createCollectionManagementPage(parent);
    if (routeName == QStringLiteral("home"))
    {
        auto *home = new HomePage(m_publicDatabase, m_paths.workCoverDirectory(), m_themeService, parent);
        connect(home, &HomePage::detailRequested, this, &MainWindow::showWorkInShelfWithFilterFallback);
        connect(home, &HomePage::editRequested, this, &MainWindow::openWorkEditor);
        return home;
    }
    if (routeName == QStringLiteral("mutiwork"))
    {
        auto *works = new WorkPage(m_publicDatabase, m_themeService,
                                   m_paths.workCoverDirectory(), m_privateDatabase, parent, m_workFilter);
        connectWorkPage(works);
        return works;
    }
    if (routeName == QStringLiteral("actress") || routeName == QStringLiteral("actor"))
    {
        const bool isActress = routeName == QStringLiteral("actress");
        auto *people = new PersonPage(
            isActress ? PersonKind::Actress : PersonKind::Actor, m_publicDatabase, m_privateDatabase,
            m_themeService, isActress ? m_paths.actressImageDirectory() : m_paths.actorImageDirectory(),
            parent);
        connect(people, &PersonPage::editRequested, this, &MainWindow::openPersonEditor);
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
            connect(people, &PersonPage::detailRequested, this, &MainWindow::openPerson);
        }
        return people;
    }
    if (routeName == QStringLiteral("actress_detail"))
    {
        auto *detail = new PersonDetailPage(
            m_publicDatabase, m_privateDatabase, m_themeService,
            m_paths.actressImageDirectory(), parent);
        connect(detail, &PersonDetailPage::editRequested, this, &MainWindow::openPersonEditor);
        connect(detail, &PersonDetailPage::workRequested, this, &MainWindow::showWorkInShelfWithFilterFallback);
        connect(detail, &PersonDetailPage::favoriteChanged, this, [this] {
            queueWorkspaceRefresh(ActressFavoritesChanged);
        });
        return detail;
    }
    if (routeName == QStringLiteral("modify_actress") ||
        routeName == QStringLiteral("modify_actor"))
    {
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
                    this, &MainWindow::openManualActressCapture);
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
        connect(editor, &PersonEditorPage::personSaved, this, [this](PersonKind kind, qint64) {
            queueWorkspaceRefresh(kind == PersonKind::Actress ? ActressesChanged : ActorsChanged);
        });
        connect(editor, &PersonEditorPage::workLinkRequested, this, &MainWindow::showWorkInShelfWithFilterFallback);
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
                    rememberWorkspaceRedirect(actress ? QStringLiteral("actress_detail") : QStringLiteral("actor_works"),
                                              personId, 0);
                    rememberWorkspaceRedirect(actress ? QStringLiteral("modify_actress") : QStringLiteral("modify_actor"),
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
                    rememberWorkspaceRedirect(targetRoute.section(u'/', 0, 0), sourceId, targetId);
                    rememberWorkspaceRedirect(actress ? QStringLiteral("actress_detail") : QStringLiteral("actor_works"),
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
        return editor;
    }
    if (routeName == QStringLiteral("work_edit") || routeName == newWorkRoute)
    {
        auto *editor = new AddWorkTabPage3(m_publicDatabase, m_themeService, *m_crawlerScheduler,
                                          m_paths.workCoverDirectory(), m_paths.fanartDirectory(),
                                          settings::crawler().coverFetchApiUrl, parent,
                                          m_paths.actressImageDirectory(), m_paths.actorImageDirectory());
        editor->setWorkCreationEnabled(routeName == newWorkRoute);
        if (m_privateDatabase.isOpen())
            editor->setPrivateDatabasePath(m_privateDatabase.databaseName());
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
        connect(editor, &AddWorkTabPage3::actressesCreated, this, &MainWindow::enqueueActressSyncs);
        connect(editor, &AddWorkTabPage3::workLinkRequested, this, &MainWindow::showWorkInShelfWithFilterFallback);
        connect(editor, &AddWorkTabPage3::personEditRequested, this, &MainWindow::openPersonEditor);
        connect(editor, &AddWorkTabPage3::personDetailRequested, this,
                [this](PersonKind kind, qint64 id) { openPerson(kind, id); });
        connect(editor, &AddWorkTabPage3::actressLinkRequested, this, [this](qint64 actressId) {
            openPerson(PersonKind::Actress, actressId);
        });
        return editor;
    }
    if (routeName == QStringLiteral("manage_tags"))
    {
        auto *page = new TagManagementWidget(m_publicDatabase, m_themeService, m_paths, parent);
        const auto refreshTags = [this] { queueWorkspaceRefresh(TagsChanged); };
        connect(page, &TagManagementWidget::tagsChanged, this, refreshTags);
        connect(page, &TagManagementWidget::tagTypesChanged, this, refreshTags);
        return page;
    }
    if (routeName == QStringLiteral("manage_makers"))
    {
        auto *page = new MakerManagementWidget(m_publicDatabase, m_themeService, parent);
        const auto refreshReferences = [this] { queueWorkspaceRefresh(ReferencesChanged); };
        connect(page, &MakerManagementWidget::referencesChanged, this, refreshReferences);
        connect(page, &MakerManagementWidget::prefixesChanged, this, refreshReferences);
        connect(page, &MakerManagementWidget::referenceRedirected, this, &MainWindow::referenceRedirected);
        return page;
    }
    if (routeName == QStringLiteral("manage_labels") || routeName == QStringLiteral("manage_series"))
    {
        const auto kind = routeName == QStringLiteral("manage_labels") ? ReferenceKind::Label : ReferenceKind::Series;
        auto *page = new LabelManagementWidget(kind, m_publicDatabase, m_themeService, parent);
        connect(page, &LabelManagementWidget::referencesChanged, this,
                [this] { queueWorkspaceRefresh(ReferencesChanged); });
        connect(page, &LabelManagementWidget::referenceRedirected, this, &MainWindow::referenceRedirected);
        return page;
    }
    if (routeName == QStringLiteral("manage_summary"))
    {
        auto *page = new SummaryQueryWidget(m_publicDatabase, m_themeService, parent);
        connect(page, &SummaryQueryWidget::workRequested, this, &MainWindow::openWorkEditor);
        connect(page, &SummaryQueryWidget::personEditRequested, this, &MainWindow::openPersonEditor);
        return page;
    }
    if (routeName == QStringLiteral("manage_quality"))
    {
        auto *page = new DataQualityWidget(m_publicDatabase, m_paths.workCoverDirectory(),
                                           m_paths.fanartDirectory(), parent);
        connect(page, &DataQualityWidget::workRequested, this, [this](qint64 id, const QString &field) {
            openWorkEditor(id);
            const auto route = QStringLiteral("work_edit/") + QString::number(id);
            if (auto *editor = qobject_cast<AddWorkTabPage3 *>(m_routePages.value(route).data()))
                editor->focusField(field);
        });
        connect(page, &DataQualityWidget::personRequested, this, &MainWindow::openPersonEditor);
        connect(page, &DataQualityWidget::tagRequested, this, [this](qint64 id) {
            const auto route = QStringLiteral("manage_tags");
            navigateTo(route);
            if (auto *tags = qobject_cast<TagManagementWidget *>(m_routePages.value(route).data()))
                tags->openTag(id);
        });
        connect(page, &DataQualityWidget::maintenancePageRequested, this,
                [this](const QString &route) { navigateTo(route); });
        return page;
    }
    if (routeName == QStringLiteral("manage_records")) {
        auto *page = new PersonalRecordManagementWidget(m_privateDatabase, m_themeService, parent);
        connect(page, &PersonalRecordManagementWidget::recordsChanged, this, &MainWindow::refreshPersonalRecordPanels);
        return page;
    }
    if (routeName == QStringLiteral("manage_deleted") || routeName == QStringLiteral("manage_trash"))
    {
        const bool recycleBin = routeName == QStringLiteral("manage_trash");
        auto *page = new WorkBatchStateWidget(recycleBin ? WorkStateMode::RecycleBin : WorkStateMode::Active,
                                              m_publicDatabase, m_themeService,
                                              recycleBin ? m_paths.workCoverDirectory() : QString(),
                                              recycleBin ? m_paths.fanartDirectory() : QString(), parent);
        connect(page, &WorkBatchStateWidget::worksChanged, this,
                [this] { queueWorkspaceRefresh(WorksChanged); });
        return page;
    }
    if (routeName == QStringLiteral("chart"))
        return new StatisticsChartPage(m_publicDatabase, m_privateDatabase, m_themeService, parent, m_workFilter);
    if (routeName == actressBirthplaceRoute) {
        auto *page = new ActressBirthplacePage(m_publicDatabase, m_themeService, parent);
        connect(page, &ActressBirthplacePage::actressDetailRequested, this,
                [this](qint64 actressId) { openPerson(PersonKind::Actress, actressId); });
        connect(page, &ActressBirthplacePage::selectedActressIdsChanged, this, [this, page] {
            if (m_localGraphSource == page) updateLocalGraph();
        });
        return page;
    }
    if (routeName == libraryOverviewRoute)
        return new LibraryOverviewPage(m_publicDatabase, m_privateDatabase, m_themeService, parent);
    if (routeName == recordHeatmapRoute)
        return new RecordHeatmapPage(m_publicDatabase, m_privateDatabase, m_themeService, parent);
    if (routeName == topActressesRoute)
    {
        auto *page = new TopActressesPage(m_publicDatabase, m_privateDatabase, m_themeService,
                                          m_paths.actressImageDirectory(), parent);
        connect(page, &TopActressesPage::actressDetailRequested, this,
                [this](qint64 actressId) { openPerson(PersonKind::Actress, actressId); });
        connect(page, &TopActressesPage::actressEditRequested, this,
                [this](qint64 actressId) { openPersonEditor(PersonKind::Actress, actressId); });
        return page;
    }
    if (routeName == QStringLiteral("timeline"))
    {
        auto *timeline = new ActressWorkTimeline(parent, m_paths.workCoverDirectory(),
                                                 m_paths.actressImageDirectory(), &m_themeService);
        connect(timeline, &ActressWorkTimeline::workRequested, this, &MainWindow::showWorkInShelfWithFilterFallback);
        m_timelinePage = timeline;
        connect(timeline, &ActressWorkTimeline::initialized, this, &MainWindow::updateTimeline);
        return timeline;
    }
    if (routeName == QStringLiteral("local_graph"))
    {
        auto *graph = new ForceDirectPage(m_themeService, *m_graphManager, parent, &m_paths);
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
        connect(graph, &ForceDirectPage::workEditRequested, this, &MainWindow::openWorkEditor,
                Qt::QueuedConnection);
        connect(graph, &ForceDirectPage::actressEditRequested, this,
                [this](qint64 id) { openPersonEditor(PersonKind::Actress, id); }, Qt::QueuedConnection);
        connect(graph, &ForceDirectPage::actressRequested, this, [this](qint64 actressId) {
            openPerson(PersonKind::Actress, actressId);
        });
        graph->setObjectName(QStringLiteral("LocalGraphPage"));
        m_localGraphPage = graph;
        updateLocalGraph();
        return graph;
    }
    if (routeName == QStringLiteral("shelf"))
    {
        m_shelfPage = new ShelfPage(m_publicDatabase, m_privateDatabase, m_themeService,
                                    m_paths.workCoverDirectory(),
                                    m_paths.fanartDirectory(), parent, m_workFilter);
        connectShelfPage(m_shelfPage);
        return m_shelfPage;
    }
    if (routeName == QStringLiteral("av"))
    {
        auto *page = new AvPage(m_paths.wikiDirectory(), m_themeService, m_publicDatabase, parent);
        connect(page, &AvPage::workRequested, this, &MainWindow::showWorkInShelfWithFilterFallback);
        connect(page, &AvPage::personRequested, this, &MainWindow::openPerson);
        return page;
    }
    if (routeName == QStringLiteral("help"))
    {
        return new AvPage(m_paths.documentationDirectory(), m_themeService, AvPage::Mode::Help, parent);
    }
    if (routeName == QStringLiteral("inbox"))
    {
        return new InboxPage(*m_crawlerScheduler, *m_crawlerPersistence, parent);
    }
    return nullptr;
}

void MainWindow::startBatchCoverUpscale()
{
    if (m_batchCoverUpscale) {
        Toast::showWarning(this, QCoreApplication::translate("Darkeye", "批量封面超分正在运行"), &m_themeService);
        return;
    }

    const QDate cutoff(2019, 10, 1);
    QString error;
    auto ids = WorkRepository(m_publicDatabase)
                   .workIdsWithoutAlternateCoverBefore(cutoff.toString(Qt::ISODate), &error);
    if (!error.isEmpty()) {
        Toast::showError(this, error, &m_themeService);
        return;
    }
    if (ids.isEmpty()) {
        Toast::showMessage(this, QCoreApplication::translate("Darkeye", "没有符合条件的待超分封面"),
                           Toast::Level::Info, 2500, &m_themeService);
        return;
    }
    if (!cover_maker::UpscaleClient::validEndpoint(QUrl(cover_maker::UpscaleClient::configuredUrl()))) {
        Toast::showError(this, QCoreApplication::translate("Darkeye", "请先在设置中配置有效的超分服务地址"),
                         &m_themeService);
        return;
    }

    Toast::showMessage(this, QCoreApplication::translate("Darkeye", "开始批量超分封面，共 %1 部作品").arg(ids.size()),
                       Toast::Level::Info, 3500, &m_themeService);
    auto *batch = new BatchCoverUpscale(m_publicDatabase, m_paths.workCoverDirectory(),
                                        cutoff, std::move(ids), this);
    m_batchCoverUpscale = batch;
    connect(batch, &BatchCoverUpscale::coverSaved, this, [this](qint64 workId) {
        queueWorkspaceRefresh(WorksChanged, workId);
    });
    connect(batch, &BatchCoverUpscale::finished, this, [this, batch](qsizetype saved, qsizetype skipped, qsizetype failed) {
        m_batchCoverUpscale = nullptr;
        batch->deleteLater();
        Toast::showMessage(this, QCoreApplication::translate("Darkeye",
                               "批量封面超分结束：已保存 %1 部，运行中跳过 %2 部，失败 %3 部")
                               .arg(saved).arg(skipped).arg(failed),
                           failed ? Toast::Level::Warning : Toast::Level::Success, 6000, &m_themeService);
    });
    batch->start();
}

myads::PaneWidget *MainWindow::paneForNewTab() const
{
    auto *pane = m_workspace->activePane();
    return m_workspace->isSidebar(pane) ? m_workspace->rootPane() : pane;
}

void MainWindow::navigateTo(const QString &requestedRoute, bool recordRecent, ActressOpenMode actressMode,
                            ShelfFilterPolicy shelfFilter, bool expandDvd)
{
    const QString routeName = recordRecent ? resolveWorkspaceRoute(requestedRoute) : requestedRoute;
    if (routeName == lockAllActressAvatarsRoute) {
        m_globalSearch->hide();
        QString error;
        const auto locked = PersonRepository(m_publicDatabase).lockAllActressAvatars(&error);
        if (!locked) {
            Toast::showError(this, error, &m_themeService);
            return;
        }
        for (auto *editor : findChildren<ModifyActressPage *>())
            editor->markAvatarLocked();
        Toast::showSuccess(this, QCoreApplication::translate("Darkeye", "所有女优头像已锁定，本次新增 %1 人")
                                     .arg(*locked), &m_themeService);
        return;
    }
    if (routeName == batchCoverUpscaleRoute) {
        m_globalSearch->hide();
        startBatchCoverUpscale();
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
        openSettings();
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
        ensureSettingsDialog();
        m_settingsDialog->runWorkspaceCommand(routeName.sliced(settingsCommandPrefix.size()));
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

void MainWindow::updateSidebarSettings(const AppSettings &settings)
{
    using myads::SidebarSide;
    m_workspace->setSidebarAutoCollapse(SidebarSide::Left, settings.leftSidebarAutoCollapse);
    m_workspace->setSidebarAutoCollapse(SidebarSide::Right, settings.rightSidebarAutoCollapse);
    m_workspace->setSidebarToggleVisible(SidebarSide::Left, settings.leftSidebarToggleVisible);
    m_workspace->setSidebarToggleVisible(SidebarSide::Right, settings.rightSidebarToggleVisible);
}

void MainWindow::ensureSettingsDialog()
{
    if (!m_settingsDialog) {
        QList<NavigationSettingsItem> navigationItems;
        for (const auto *button : orderedNavigationButtons(settings::app(m_paths.settingsFile()))) {
            navigationItems.append({button->property("navigationId").toString(),
                                    button->accessibleName(), button->iconName()});
        }
        auto *settings = new SettingsDialog(m_themeService, *m_shortcutActions,
                                            m_publicDatabase, m_privateDatabase, m_paths, this,
                                            navigationItems);
        m_settingsDialog = settings;
        connect(settings, &SettingsDialog::navigationBarSettingsChanged, this, [this] {
            updateNavigationBar(settings::app(m_paths.settingsFile()));
        });
        connect(settings, &SettingsDialog::sidebarSettingsChanged, this, [this] {
            updateSidebarSettings(settings::app(m_paths.settingsFile()));
        });
        connect(settings, &SettingsDialog::worksChanged, this,
                [this] { queueWorkspaceRefresh(WorksChanged); });
        connect(settings, &SettingsDialog::quickWorkRequested, this,
                [this, settings](const QStringList &serials) {
            AddQuickWorkDialog dialog(m_publicDatabase, *m_crawlerScheduler, m_themeService, settings);
            dialog.loadSerials(serials);
            dialog.exec();
        });
        connect(settings, &SettingsDialog::referencesChanged, this,
                [this] { queueWorkspaceRefresh(ReferencesChanged); });
        connect(settings, &SettingsDialog::tagsChanged, this,
                [this] { queueWorkspaceRefresh(TagsChanged); });
        connect(settings, &SettingsDialog::actressesChanged, this,
                [this] { queueWorkspaceRefresh(ActressesChanged); });
        connect(settings, &SettingsDialog::actorsChanged, this,
                [this] { queueWorkspaceRefresh(ActorsChanged); });
        m_themeSelector = settings->themeSelector();
        populateThemeSelector();
        connect(m_themeSelector, &QComboBox::currentIndexChanged, this, &MainWindow::changeTheme);
    }
}

void MainWindow::openSettings()
{
    ensureSettingsDialog();
    if (!m_settingsDialog->isVisible()) {
#ifdef Q_OS_MACOS
        // QDialog::open() presents a native sheet on Cocoa, which draws its own rounded frame.
        m_settingsDialog->setWindowModality(Qt::ApplicationModal);
        m_settingsDialog->show();
#else
        m_settingsDialog->open();
#endif
    }
    m_settingsDialog->raise();
    m_settingsDialog->activateWindow();
}

void MainWindow::openPersonEditor(PersonKind kind, qint64 personId)
{
    if (personId > 0) navigateTo((kind == PersonKind::Actress ? QStringLiteral("modify_actress/")
        : QStringLiteral("modify_actor/")) + QString::number(personId));
}

void MainWindow::scheduleWorkspaceSave()
{
    if (m_workspaceSaveTimer) m_workspaceSaveTimer->start();
}

QJsonObject MainWindow::workspaceLayout() const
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

void MainWindow::saveWorkspace() const
{
    QString error;
    if (!myads::saveLayoutAtomic(workspaceFile(), workspaceLayout(), &error))
        qWarning() << "Workspace save:" << error;
}

} // namespace darkeye
