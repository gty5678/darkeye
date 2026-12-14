#include "darkeye_ui/components/ColorWheel.h"
#include "MainWindow.h"
#include "WorkspaceController.h"
#include "WorkspaceCommands.h"
#include "darkeye_ui/theme/Spacing.h"
#include "app/Resources.h"
#include "utils/Documentation.h"

#include "ui/pages/PersonDetailPage.h"
#include "ui/pages/PersonPage.h"
#include "ui/pages/SettingsPage.h"
#include "ui/pages/ShelfPage.h"
#include "ui/pages/WorkPage.h"
#include "ui/components/WorkFilter.h"
#include "ExternalServiceStatus.h"
#include "cover_maker/UpscaleClient.h"
#include "ui/components/BatchCoverUpscale.h"
#include "crawler/CrawlerScheduler.h"
#include "crawler/ManagedCollector.h"
#include "http/LocalApiServer.h"
#include "services/ActressSyncService.h"
#include "graph/GraphManager.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "ui/components/WorkspaceSearch.h"
#include "ui/components/WorkMaintenanceActions.h"
#include "ui/dialogs/AddPersonDialog.h"
#include "ui/dialogs/AddMakeLoveDialog.h"
#include "ui/dialogs/AddMasturbationDialog.h"
#include "ui/dialogs/AddSexualArousalDialog.h"
#include "ui/dialogs/AddQuickWorkDialog.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/components/IconButton.h"

#include <QCoreApplication>
#include <QApplication>
#include <QAction>
#include <QActionGroup>
#include <QSettings>
#include "PageRegistry.h"
#include "PageRoutes.h"
#include <QDir>
#include <QMessageBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QImage>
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
#include <QScrollArea>
#include <QStackedLayout>
#include <QVBoxLayout>
#include <QTimer>
#include <QUrl>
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
                if (m_controller->applyWorkPreview(serial, payload, fields)) return;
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
            [this] { m_controller->queueWorkspaceRefresh(WorkspaceChanges(TagsChanged) | ReferencesChanged); });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::worksChanged,
            this, [this] { m_controller->queueWorkspaceRefresh(WorksChanged); });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::actressesChanged,
            this, [this] { m_controller->queueWorkspaceRefresh(ActressesChanged); });
    connect(m_crawlerPersistence.get(), &CrawlerPersistenceService::actorsChanged,
            this, [this] { m_controller->queueWorkspaceRefresh(ActorsChanged); });
    connect(m_backgroundActressSync.get(), &ActressSyncService::actressesChanged,
            this, [this] { m_controller->queueWorkspaceRefresh(ActressesChanged); });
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
                if (!m_controller->applyActressCapture(payload)) return;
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
    if (!m_controller->requestClose()) {
        event->ignore();
        return;
    }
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
    auto *workFilter = new WorkFilter(m_publicDatabase, m_privateDatabase, m_themeService,
                                  centralWidget, m_paths.settingsFile(), m_paths.workCoverDirectory());
    workFilter->setWindowTitle(QCoreApplication::translate("Darkeye", "作品过滤器"));
    workFilter->hide();
    m_workspace = new myads::WorkspaceWidget(workspaceContainer);
    m_workspace->setObjectName(QStringLiteral("mainWorkspace"));
    const auto appSettings = settings::app(m_paths.settingsFile());
    updateSidebarSettings(appSettings);
    myads::bindDarkeyeTheme(m_workspace, &m_themeService);
    setCentralWidget(centralWidget);

    m_shortcutActions = new QActionGroup(this);
    auto *registry = new PageRegistry(m_themeService, m_paths, m_publicDatabase, m_privateDatabase,
                                  workFilter, m_graphManager.get(), m_crawlerScheduler.get(),
                                  m_crawlerPersistence.get(), m_shortcutActions, this);
    m_globalSearch = new WorkspaceSearch(m_publicDatabase, registry->workspaceCommandPages(), centralWidget);
    auto commands = SettingsDialog::workspaceCommands();
    commands.insert(actressBirthplaceRoute, registry->title(actressBirthplaceRoute));
    commands.insert(lockAllActressAvatarsRoute,
                    QCoreApplication::translate("Darkeye", "锁定所有女优头像"));
    commands.insert(batchCoverUpscaleRoute,
                    QCoreApplication::translate("Darkeye", "批量超分 2019 年 10 月前的作品封面"));
    commands.insert(newWorkRoute, QCoreApplication::translate("Darkeye", "新建作品"));
    commands.insert(QStringLiteral("open_help"), QCoreApplication::translate("Darkeye", "在线帮助"));
    commands.insert(QStringLiteral("help"), registry->title(QStringLiteral("help")));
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
    m_controller = new WorkspaceController(this, m_themeService, m_paths, m_publicDatabase, m_workspace,
                                           registry, workFilter, m_globalSearch, m_shortcutActions, m_graphManager.get());
    connect(m_controller, &WorkspaceController::savedWorkspacesChanged, this, &MainWindow::refreshSavedWorkspaceButtons);
    connect(m_controller, &WorkspaceController::settingsRequested, this, &MainWindow::openSettings);
    connect(m_controller, &WorkspaceController::settingsCommandRequested, this, [this](const QString &command) {
        ensureSettingsDialog();
        m_settingsDialog->runWorkspaceCommand(command);
    });
    connect(m_controller, &WorkspaceController::batchCoverUpscaleRequested, this, &MainWindow::startBatchCoverUpscale);
    connect(m_controller, &WorkspaceController::openManualActressCapture, this, &MainWindow::openManualActressCapture);
    connect(m_controller, &WorkspaceController::enqueueActressSyncs, this, &MainWindow::enqueueActressSyncs);
    auto *maintenance = new WorkMaintenanceActions(
        m_publicDatabase, m_themeService, m_paths.workCoverDirectory(),
        m_paths.actressImageDirectory(), this);
    m_globalSearch->setBatchActions(maintenance->actions());
    connect(maintenance, &WorkMaintenanceActions::worksChanged, this,
            [this] { m_controller->queueWorkspaceRefresh(WorksChanged); });
    connect(maintenance, &WorkMaintenanceActions::actressesChanged, this,
            [this] { m_controller->queueWorkspaceRefresh(ActressesChanged); });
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
    m_controller->start();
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
        connect(button, &QPushButton::clicked, this, [this, command = preset.command] { m_controller->navigateTo(command); });
    }

    workspaceLayout->addSpacing(Spacing::GroupGap);
    addHeading(QCoreApplication::translate("Darkeye", "自定义工作区"));
    m_savedWorkspaceButtonsLayout = new QVBoxLayout;
    m_savedWorkspaceButtonsLayout->setSpacing(Spacing::ToolbarGap);
    workspaceLayout->addLayout(m_savedWorkspaceButtonsLayout);
    auto *save = addNavigationButton(workspaceLayout, saveWorkspaceCommand,
        QCoreApplication::translate("Darkeye", "保存当前工作区"), QStringLiteral("plus"));
    connect(save, &QPushButton::clicked, m_controller, &WorkspaceController::saveNamedWorkspace);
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
        QKeySequence(Qt::CTRL | Qt::Key_O), [this] { m_controller->openWorkspaceSearch(false); });
    [[maybe_unused]] auto *commands = addAction(
        QStringLiteral("workspace_commands"), QCoreApplication::translate("Darkeye", "打开命令面板"),
        QKeySequence(Qt::CTRL | Qt::Key_P), [this] { m_controller->openWorkspaceSearch(true); });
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
        QKeySequence::Close, [this] { m_controller->closeCurrentTab(); });
#ifdef Q_OS_MACOS
    workspaceMenu->addAction(closeTab);
#endif
    auto *closeTabSingleKey = addAction(
        QStringLiteral("close_tab_single_key"), QCoreApplication::translate("Darkeye", "关闭当前标签（单键）"),
        QKeySequence(Qt::Key_X), [this] { m_controller->closeCurrentTab(); });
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
                        QKeySequence(Qt::Key_G, Qt::Key_B), [this] { m_controller->returnToPreviousActiveTab(); });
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
                  connect(&dialog, &AddMasturbationDialog::recordAdded, m_controller,
                          &WorkspaceController::refreshPersonalRecordPanels);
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
                          [this] { m_controller->queueWorkspaceRefresh(ActressesChanged); });
                  dialog.exec();
              });
    addAction(QStringLiteral("add_actor"), QCoreApplication::translate("Darkeye", "添加男优"),
              QKeySequence(), [this] {
                  AddPersonDialog dialog(PersonKind::Actor, m_publicDatabase, this);
                  connect(&dialog, &AddPersonDialog::personAdded, this,
                          [this] { m_controller->queueWorkspaceRefresh(ActorsChanged); });
                  dialog.exec();
              });
    addAction(QStringLiteral("add_makelove_record"), QCoreApplication::translate("Darkeye", "添加做爱记录"),
              QStringLiteral("L"), [this]
              {
                  AddMakeLoveDialog dialog(m_privateDatabase, this);
                  connect(&dialog, &AddMakeLoveDialog::recordAdded, m_controller,
                          &WorkspaceController::refreshPersonalRecordPanels);
                  dialog.exec();
              });
    addAction(QStringLiteral("add_sexual_rousal_record"), QCoreApplication::translate("Darkeye", "添加晨勃记录"),
              QStringLiteral("A"), [this]
              {
                  AddSexualArousalDialog dialog(m_privateDatabase, this);
                  connect(&dialog, &AddSexualArousalDialog::recordAdded, m_controller,
                          &WorkspaceController::refreshPersonalRecordPanels);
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

void MainWindow::refreshSavedWorkspaceButtons()
{
    while (auto *item = m_savedWorkspaceButtonsLayout->takeAt(0)) {
        item->widget()->hide();
        item->widget()->setParent(nullptr);
        item->widget()->deleteLater();
        delete item;
    }
    for (const auto &name : m_controller->savedWorkspaceNames()) {
        auto *button = addNavigationButton(m_savedWorkspaceButtonsLayout, savedWorkspaceRoutePrefix + name,
                                           name, QStringLiteral("layers"));
        button->findChild<QLabel *>(QStringLiteral("pageNavigationLabel"))
            ->setVisible(m_navigationBar->property("expanded").toBool());
        connect(button, &QPushButton::clicked, this, [this, name] { m_controller->loadNamedWorkspace(name); });
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QWidget::customContextMenuRequested, this, [this, button, name](const QPoint &position) {
            QMenu menu;
            auto *remove = menu.addAction(QCoreApplication::translate("Darkeye", "删除工作区"));
            connect(remove, &QAction::triggered, this, [this, name] { m_controller->deleteNamedWorkspace(name); });
            menu.exec(button->mapToGlobal(position));
        });
    }
    updateNavigationBar(settings::app(m_paths.settingsFile()));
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
        m_controller->queueWorkspaceRefresh(WorksChanged, workId);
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
                [this] { m_controller->queueWorkspaceRefresh(WorksChanged); });
        connect(settings, &SettingsDialog::quickWorkRequested, this,
                [this, settings](const QStringList &serials) {
            AddQuickWorkDialog dialog(m_publicDatabase, *m_crawlerScheduler, m_themeService, settings);
            dialog.loadSerials(serials);
            dialog.exec();
        });
        connect(settings, &SettingsDialog::referencesChanged, this,
                [this] { m_controller->queueWorkspaceRefresh(ReferencesChanged); });
        connect(settings, &SettingsDialog::tagsChanged, this,
                [this] { m_controller->queueWorkspaceRefresh(TagsChanged); });
        connect(settings, &SettingsDialog::actressesChanged, this,
                [this] { m_controller->queueWorkspaceRefresh(ActressesChanged); });
        connect(settings, &SettingsDialog::actorsChanged, this,
                [this] { m_controller->queueWorkspaceRefresh(ActorsChanged); });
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

} // namespace darkeye
