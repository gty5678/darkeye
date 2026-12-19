#include "ui/pages/ForceDirectPage.h"

#include "darkeye_ui/theme/ThemeService.h"
#include "darkeye_ui/components/StateToggleButton.h"
#include "services/graph/GraphManager.h"
#include "graph_view/ForceViewRhiWidget.h"
#include "graph_view/GraphViewWidget.h"
#include "motion/Motion.h"
#include "settings/Paths.h"
#include "ui/pages/ForceViewSettingsPanel.h"

#include <QCoreApplication>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QLineEdit>
#include <QListView>
#include <QSortFilterProxyModel>
#include <QStringListModel>
#include <QMenu>
#include <QColor>
#include <QLabel>
#include <QImageReader>
#include <QDir>
#include <QFileInfo>
#include <QPalette>
#include <QSettings>
#include <QShowEvent>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace darkeye {

ForceDirectPage::ForceDirectPage(ThemeService &themeService, graph::GraphManager &graphManager,
                                 QWidget *parent, const settings::Paths *paths)
    : LazyWidget(parent), m_themeService(themeService), m_graphManager(graphManager)
{
    // QRhiWidget must already belong to the top-level widget tree when that
    // window is shown for the first time.  Keep only the database work lazy;
    // creating the renderer later leaves QRhiWidget without a QRhi forever.
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_graphView = new graph_view::GraphViewWidget(m_graphManager.store(), this);
    connect(&m_graphManager, &graph::GraphManager::graphChanged,
            m_graphView, &graph_view::GraphViewWidget::applyStoreChange);
    connect(&m_graphManager, &graph::GraphManager::presentationChanged,
            m_graphView, &graph_view::GraphViewWidget::invalidatePreview);
    m_graphView->view()->setRelationStyle(m_graphManager.store().rules(), QStringLiteral("cast"));
    m_graphView->setNodeColor(QStringLiteral("actress"), QColor(QStringLiteral("#ff99cc")));
    m_graphView->setNodeColor(QStringLiteral("work"), QColor(QStringLiteral("#99ccff")));
    const QDir base(QFileInfo(m_graphManager.publicDatabasePath()).absolutePath());
    const QString portraits = paths ? paths->actressImageDirectory() : base.filePath(QStringLiteral("actressimages"));
    const QString covers = paths ? paths->workCoverDirectory() : base.filePath(QStringLiteral("workcovers"));
    m_graphView->setPreviewProvider([this, portraits, covers](const QString &id) {
        const auto name = m_graphManager.imagePathForNode(id, covers);
        if (name.isEmpty()) return QImage{};
        const bool portrait = id.startsWith(u'a');
        const auto path = QFileInfo(name).isAbsolute() ? name : QDir(portrait ? portraits : covers).filePath(name);
        auto image = QImageReader(path).read();
        if (image.isNull()) return image;
        if (portrait) return image.scaled(180, 180, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const int width = qRound(image.height() * 0.7);
        if (width > 0 && image.width() > width)
            image = image.copy(image.width() - width, 0, width, image.height());
        return image.scaled(140, 200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    });
    QSettings *settings = nullptr;
    if (paths != nullptr) {
        settings = new QSettings(paths->settingsFile(), QSettings::IniFormat, this);
        settings->beginGroup(QStringLiteral("Graph/Local"));
    }
    layout->addWidget(m_graphView, 1);

    // The first QRhi render target is not ready when this stacked page first
    // becomes visible. Cover it with the theme background until a frame has
    // actually been submitted, matching Python's seamless first entry.
    m_loadingOverlay = new QLabel(QCoreApplication::translate("Darkeye", "正在生成力导向图..."), this);
    m_loadingOverlay->setObjectName(QStringLiteral("graphLoadingOverlay"));
    m_loadingOverlay->setAlignment(Qt::AlignCenter);
    m_loadingOverlay->setAutoFillBackground(true);
    connect(m_graphView->view(), &ForceViewRhiWidget::firstFrameSubmitted,
            this, [this] {
                // Submission precedes composition into the window. Keep the
                // cover through the next display refresh to avoid a black gap.
                QTimer::singleShot(32, this, [this] {
                    if (!m_loadFailed) m_loadingOverlay->hide();
                });
            });

    const auto showFailure = [this](const QString &error) {
        m_loadFailed = true;
        m_loadingOverlay->setText(m_graphManager.isInitialized()
            ? tr("更新失败，当前显示上一版关系图。<a href='retry'>重试</a>")
            : tr("关系图加载失败。<a href='retry'>重试</a>"));
        m_loadingOverlay->setToolTip(error.toHtmlEscaped());
        m_loadingOverlay->show();
        updateOverlayGeometry();
    };
    connect(m_loadingOverlay, &QLabel::linkActivated, this, &ForceDirectPage::refreshGraph);
    connect(&m_graphManager, &graph::GraphManager::loadFailed, this, showFailure);
    connect(&m_graphManager, &graph::GraphManager::graphChanged, this, [this] {
        if (!m_graphManager.isStale() && std::exchange(m_loadFailed, false))
            m_loadingOverlay->hide();
    });
    if (!m_graphManager.lastError().isEmpty()) showFailure(m_graphManager.lastError());

    m_settingsButton = new StateToggleButton(QStringLiteral("settings"), QStringLiteral("x"),
                                              24, 32, &m_themeService, this);
    m_settingsButton->setToolTip(QCoreApplication::translate("Darkeye", "关系图设置"));
    m_settingsPanel = new ForceViewSettingsPanel(m_themeService, *m_graphView, settings, this);
    m_settingsPanel->hide();
    m_egoRadius = m_settingsPanel->graphNeighborDepth();

    connect(m_settingsButton, &StateToggleButton::stateChanged, this, [this](bool visible) {
        m_settingsPanel->setVisible(visible);
        updateOverlayGeometry();
    });
    connect(m_settingsPanel, &ForceViewSettingsPanel::contentSizeChanged, this,
            &ForceDirectPage::updateOverlayGeometry);
    connect(m_settingsPanel, &ForceViewSettingsPanel::graphNeighborDepthChanged,
            this, [this](int radius) { m_egoRadius = radius; });
    connect(m_graphView, &graph_view::GraphViewWidget::nodeLeftClicked,
            this, &ForceDirectPage::openNodeDetails);
    auto *view = m_graphView->view();
    view->setMotionLevel(motion::Motion::level());
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [view](motion::MotionLevel level) { view->setMotionLevel(level); });
    const auto graphAction = [this](const QString &label, const QKeySequence &shortcut, auto handler) {
        auto *action = new QAction(label, this);
        action->setShortcut(shortcut);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        action->setEnabled(false);
        addAction(action);
        connect(action, &QAction::triggered, this, handler);
        return action;
    };
    m_searchAction = graphAction(QCoreApplication::translate("Darkeye", "搜索节点"), QKeySequence::Find,
                                 &ForceDirectPage::searchNodes);
    m_fitAction = graphAction(QCoreApplication::translate("Darkeye", "适应全部节点"), Qt::Key_Home,
                              [this, view] {
        rememberView();
        view->fitViewToContent();
    });
    m_centerAction = graphAction(QCoreApplication::translate("Darkeye", "返回中心节点"),
                                 Qt::SHIFT | Qt::Key_Home, [this, view] {
        rememberView();
        view->locateNode(view->centerNodeId());
    });
    connect(m_graphView, &graph_view::GraphViewWidget::viewReloaded,
            this, [this] { m_viewHistory.clear(); });
    connect(m_graphView, &graph_view::GraphViewWidget::visibleGraphChanged, this, [this, view] {
        const auto ids = view->getNodeIds();
        m_searchAction->setEnabled(!ids.isEmpty());
        m_fitAction->setEnabled(!ids.isEmpty());
        m_centerAction->setEnabled(ids.contains(view->centerNodeId()));
    });
    connect(m_graphView->view(), &ForceViewRhiWidget::nodeContextMenuRequested,
            this, &ForceDirectPage::showNodeMenu);
    connect(m_graphView->view(), &ForceViewRhiWidget::viewportInteractionStarted,
            this, &ForceDirectPage::rememberView);
    connect(m_graphView->view(), &ForceViewRhiWidget::canvasContextMenuCreated,
            this, &ForceDirectPage::populateCanvasMenu);
    connect(&m_themeService, &ThemeService::themeChanged, this,
            [this](ThemeId) { applyTheme(); });

    applyTheme();
}

void ForceDirectPage::openNodeDetails(const QString &nodeId)
{
    const qint64 id = nodeId.mid(1).toLongLong();
    if (id <= 0) return;
    if (nodeId.startsWith(u'w')) emit workRequested(id);
    if (nodeId.startsWith(u'a')) emit actressRequested(id);
}

void ForceDirectPage::showNodeMenu(const QString &nodeId, const QPoint &globalPos)
{
    const auto &store = m_graphManager.store();
    const auto index = store.indexOf(nodeId);
    const auto *node = index ? store.nodeAt(*index) : nullptr;
    if (!node) return;

    const qint64 id = nodeId.mid(1).toLongLong();
    const bool work = id > 0 && node->group == QStringLiteral("work") && nodeId.startsWith(u'w');
    const bool actress = id > 0 && node->group == QStringLiteral("actress") && nodeId.startsWith(u'a');
    auto *view = m_graphView->view();
    auto *menu = new QMenu(view);
    menu->setObjectName(QStringLiteral("forceNodeContextMenu"));
    menu->addAction(QCoreApplication::translate("Darkeye", "打开详情"), this,
                    [this, nodeId] { openNodeDetails(nodeId); })->setEnabled(work || actress);
    menu->addAction(QCoreApplication::translate("Darkeye", "以此为中心"), this, [this, view, nodeId] {
        if (!view->getNodeIds().contains(nodeId)) return;
        rememberView();
        view->setViewport(view->getNodePosition(nodeId), view->getZoom());
    });
    const QStringList visibleIds = view->getNodeIds();
    const QSet<QString> visible(visibleIds.cbegin(), visibleIds.cend());
    QSet<int> expandedSeries;
    const auto neighbors = store.logicalNeighbors(*index, expandedSeries);
    const bool canExpand = std::any_of(neighbors.cbegin(), neighbors.cend(), [&](int neighborIndex) {
        const auto *neighbor = store.nodeAt(neighborIndex);
        return neighbor && !visible.contains(neighbor->id);
    });
    menu->addAction(QCoreApplication::translate("Darkeye", "展开关联节点"), this, [this, nodeId] {
        if (!m_graphManager.store().containsNode(nodeId)) return;
        rememberView();
        auto expanded = m_graphView->expandedNodes();
        expanded.insert(nodeId);
        m_graphView->setExpandedNodes(std::move(expanded));
    })->setEnabled(canExpand);

    if (work) {
        menu->addAction(QCoreApplication::translate("Darkeye", "在 DVD 中浏览"), this,
                        [this, id] { emit dvdBrowseRequested(id); });
    }
    const bool pinned = view->isNodePinned(nodeId);
    menu->addAction(pinned ? QCoreApplication::translate("Darkeye", "取消固定节点位置")
                          : QCoreApplication::translate("Darkeye", "固定节点位置"),
                    view, [view, nodeId, pinned] { view->setNodePinned(nodeId, !pinned); });
    menu->addAction(work ? QCoreApplication::translate("Darkeye", "复制番号")
                         : QCoreApplication::translate("Darkeye", "复制名称"),
                    this, [label = node->label] { QApplication::clipboard()->setText(label); });
    menu->addAction(QCoreApplication::translate("Darkeye", "编辑信息"), this, [this, id, work] {
        if (work) emit workEditRequested(id);
        else emit actressEditRequested(id);
    })->setEnabled(work || actress);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    menu->popup(globalPos);
}

void ForceDirectPage::populateCanvasMenu(QMenu *menu)
{
    auto *view = m_graphView->view();
    auto *performance = menu->actions().front();
    menu->addAction(m_searchAction);
    menu->addAction(m_fitAction);
    menu->addAction(m_centerAction);
    auto *back = menu->addAction(QCoreApplication::translate("Darkeye", "返回上一个视图"),
                                 this, &ForceDirectPage::restorePreviousView);
    auto *pause = menu->addAction(QString(), view, [view] {
        if (view->isSimulationPaused()) view->resumeSimulation();
        else view->pauseSimulation();
    });
    auto *restart = menu->addAction(QCoreApplication::translate("Darkeye", "重新布局"),
                                    view, &ForceViewRhiWidget::restartSimulation);
    menu->addAction(QCoreApplication::translate("Darkeye", "图谱设置"),
                    this, [this] {
        if (!m_settingsButton->state()) m_settingsButton->click();
    });
    menu->addSeparator();
    menu->removeAction(performance);
    menu->addAction(performance);
    connect(menu, &QMenu::aboutToShow, this, [this, view, back, pause, restart] {
        const bool hasNodes = !view->getNodeIds().isEmpty();
        back->setEnabled(!m_viewHistory.isEmpty());
        pause->setEnabled(hasNodes);
        restart->setEnabled(hasNodes);
        pause->setText(view->isSimulationPaused() ? QCoreApplication::translate("Darkeye", "继续布局")
                                                   : QCoreApplication::translate("Darkeye", "暂停布局"));
    });
}

void ForceDirectPage::searchNodes()
{
    auto *view = m_graphView->view();
    const auto ids = view->getNodeIds();
    const auto labels = view->nodeLabels();
    if (ids.isEmpty()) return;

    QDialog dialog(this);
    dialog.setWindowTitle(m_searchAction->text());
    auto *layout = new QVBoxLayout(&dialog);
    auto *query = new QLineEdit(&dialog);
    query->setPlaceholderText(QCoreApplication::translate("Darkeye", "输入名称或番号"));
    query->setAccessibleName(query->placeholderText());
    layout->addWidget(query);

    QStringList entries;
    entries.reserve(ids.size());
    for (qsizetype i = 0; i < ids.size(); ++i) {
        const QString label = labels.value(i);
        entries.append(label.isEmpty() ? ids[i] : QStringLiteral("%1 (%2)").arg(label, ids[i]));
    }
    auto *model = new QStringListModel(entries, &dialog);
    auto *results = new QSortFilterProxyModel(&dialog);
    results->setSourceModel(model);
    results->setFilterCaseSensitivity(Qt::CaseInsensitive);
    results->sort(0);

    auto *list = new QListView(&dialog);
    list->setModel(results);
    list->setUniformItemSizes(true);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setCurrentIndex(results->index(0, 0));
    layout->addWidget(list);
    connect(query, &QLineEdit::textChanged, &dialog, [=](const QString &text) {
        results->setFilterFixedString(text.trimmed());
        list->setCurrentIndex(results->index(0, 0));
    });
    connect(query, &QLineEdit::returnPressed, &dialog, [list, &dialog] {
        if (list->currentIndex().isValid()) dialog.accept();
    });
    connect(list, &QListView::activated, &dialog, &QDialog::accept);
    query->setFocus();
    if (dialog.exec() != QDialog::Accepted) return;

    const QModelIndex match = results->mapToSource(list->currentIndex());
    const QString id = ids.value(match.row());
    if (id.isEmpty() || !view->getNodeIds().contains(id)) return;
    rememberView();
    view->locateNode(id);
}

void ForceDirectPage::rememberView()
{
    const auto *view = m_graphView->view();
    if (view->getNodeIds().isEmpty()) return;
    constexpr qsizetype maxHistory = 20;
    if (m_viewHistory.size() == maxHistory) m_viewHistory.removeFirst();
    m_viewHistory.append({QPointF(view->getPanX(), view->getPanY()), view->getZoom(),
                          m_graphView->expandedNodes()});
}

void ForceDirectPage::restorePreviousView()
{
    if (m_viewHistory.isEmpty()) return;
    auto state = m_viewHistory.takeLast();
    m_graphView->setExpandedNodes(std::move(state.expandedNodes));
    m_graphView->view()->setViewport(state.center, state.zoom);
}

void ForceDirectPage::lazyLoad()
{
    m_graphManager.scheduleInitialize();
    m_settingsPanel->setGraphNeighborDepthVisible(false);
    m_needsRefresh = false;
}

void ForceDirectPage::showEvent(QShowEvent *event)
{
    const bool initialized = isInitialized();
    LazyWidget::showEvent(event);
    if (initialized && m_needsRefresh) refreshGraph();
    updateOverlayGeometry();
}

void ForceDirectPage::resizeEvent(QResizeEvent *event)
{
    LazyWidget::resizeEvent(event);
    updateOverlayGeometry();
}

void ForceDirectPage::updateOverlayGeometry()
{
    constexpr int margin = 2;
    if (width() <= 0 || height() <= 0 || m_settingsButton == nullptr) return;
    if (m_loadingOverlay != nullptr && m_loadingOverlay->isVisible()) {
        const int bannerHeight = m_loadingOverlay->sizeHint().height() + 12;
        m_loadingOverlay->setGeometry(m_loadFailed && m_graphManager.isInitialized()
            ? QRect(0, 0, width(), bannerHeight) : rect());
        m_loadingOverlay->raise();
    }
    const QSize buttonSize = m_settingsButton->size();
    m_settingsButton->move(width() - buttonSize.width() - margin, margin);
    m_settingsButton->raise();
    if (m_settingsPanel != nullptr && m_settingsPanel->isVisible()) {
        const int panelWidth = qMin(250, width() - margin * 2);
        // Start compact while all sections are folded.  On expansion, grow to
        // the content height, bounded only by the available graph viewport.
        const int panelHeight = qMin(m_settingsPanel->preferredHeight(),
                                     height() - margin * 2);
        m_settingsPanel->resize(panelWidth, panelHeight);
        m_settingsPanel->move(width() - panelWidth - margin, margin);
        m_settingsPanel->raise();
        m_settingsButton->raise();
    }
}

void ForceDirectPage::refreshGraph()
{
    m_needsRefresh = true;
    if (isInitialized() && isVisible() && m_graphView != nullptr) {
        m_graphManager.scheduleFullRefresh();
        m_needsRefresh = false;
    }
}

void ForceDirectPage::setEgoGraph(const QString &centerId, int radius)
{
    initialize();
    m_settingsPanel->setGraphNeighborDepthVisible(!centerId.isEmpty());
    if (radius >= 0) m_egoRadius = radius;
    m_graphView->setEgoGraph(centerId, m_egoRadius);
}

void ForceDirectPage::showFilteredWorks(QSet<qint64> workIds)
{
    initialize();
    m_settingsPanel->setGraphNeighborDepthVisible(false);
    QSet<QString> nodeIds;
    nodeIds.reserve(workIds.size());
    for (qint64 id : workIds) nodeIds.insert(QStringLiteral("w%1").arg(id));
    m_graphView->showNeighborhood(std::move(nodeIds), QStringLiteral("work"), QStringLiteral("actress"));
}

void ForceDirectPage::showFilteredActresses(const QSet<qint64> &actressIds)
{
    initialize();
    m_settingsPanel->setGraphNeighborDepthVisible(false);
    QSet<QString> nodeIds;
    nodeIds.reserve(actressIds.size());
    for (qint64 id : actressIds) nodeIds.insert(QStringLiteral("a%1").arg(id));
    m_graphView->showNeighborhood(std::move(nodeIds), QStringLiteral("actress"), QStringLiteral("work"));
}

void ForceDirectPage::showEmptyGraph()
{
    initialize();
    m_settingsPanel->setGraphNeighborDepthVisible(false);
    if (m_graphView != nullptr) m_graphView->showEmpty();
}

void ForceDirectPage::applyTheme()
{
    if (m_graphView == nullptr) return;
    auto *view = m_graphView->view();
    const ThemeTokens tokens = m_themeService.currentTokens();
    const QColor background(tokens.pageBackground);
    view->setBackgroundColor(background);
    view->setEdgeColor(QColor(tokens.border));
    view->setEdgeDimColor(QColor(tokens.pageBackground));
    view->setBaseColor(QColor(tokens.text));
    view->setDimColor(QColor(tokens.pageBackground));
    view->setHoverColor(QColor(tokens.primary));
    view->setTextColor(QColor(tokens.text));
    view->setTextDimColor(QColor(tokens.pageBackground));
    QPalette overlayPalette = m_loadingOverlay->palette();
    overlayPalette.setColor(QPalette::Window, background);
    overlayPalette.setColor(QPalette::WindowText, QColor(tokens.text));
    m_loadingOverlay->setPalette(overlayPalette);
}

} // namespace darkeye
