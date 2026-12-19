#include "QtTestEntry.h"

#include "darkeye_ui/components/CollapsibleSection.h"
#include "darkeye_ui/components/StateToggleButton.h"
#include "darkeye_ui/components/TokenControls.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "services/graph/GraphManager.h"
#include "database/SchemaManager.h"
#include "graph_view/ForceViewRhiWidget.h"
#include "graph_view/GraphViewWidget.h"
#include "ui/pages/ForceDirectPage.h"
#include "ui/pages/ForceViewSettingsPanel.h"

#include <QFile>
#include <QCoreApplication>
#include <QApplication>
#include <QAction>
#include <QContextMenuEvent>
#include <QDialog>
#include <QLineEdit>
#include <QNativeGestureEvent>
#include <QWheelEvent>
#include <QtWidgets/QRhiWidget>
#include <QImage>
#include <QLabel>
#include <QLineF>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSlider>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QtTest>

#include <cmath>

class GraphPageRenderingTest final : public QObject
{
    Q_OBJECT

private slots:
    void coveredRendererSubmitsFrame();
    void rendersWhenRendererExistsBeforeWindowShow();
    void fitAllUsesNodeEdgesAndViewportInset();
    void wheelAndPinchZoomAtCursor();
    void picksNearestNodeWithMinimumScreenRadius();
    void loadsFirstGraphSnapshotAfterAnInitiallyEmptyView();
    void preparesLatestEgoGraphWhileHidden();
    void changingNodeColorsPreservesLayout();
    void changingNeighborDepthsPreservesLayout();
    void hiddenManagerChangesPreserveLayout();
    void clickingWorkHidesPreviewBeforeNavigation();
    void settingsSectionsResizePanelImmediately();
    void retriesFailedRefreshFromBanner();
    void locateFollowsMotionPreference();
    void interactionFeedbackFollowsTargetsAndPriorities();
    void cancelledOutlineStaysVisibleUntilFadeCompletes();
};

void GraphPageRenderingTest::locateFollowsMotionPreference()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    ForceViewRhiWidget view;
    view.resize(800, 400);
    view.pauseSimulation();
    const QStringList nodes{QStringLiteral("a"), QStringLiteral("b")};
    view.setGraph(2, {0, 1}, {0, 0, 100, 0}, nodes, nodes, {4, 4});
    view.setViewport(QPointF(0, 0), 1.0f);

    view.setMotionLevel(MotionLevel::Off);
    QCOMPARE(view.motionLevel(), MotionLevel::Off);
    QCOMPARE(view.getPanX(), 0.0f);
    const QPointF target = view.getNodePosition(QStringLiteral("b"));
    QVERIFY(std::abs(target.x() - 100.0) < 1.0);
    QSignalSpy scaleSpy(&view, &ForceViewRhiWidget::scaleChanged);
    view.locateNode(QStringLiteral("b"));
    QCOMPARE(view.getPanX(), static_cast<float>(target.x()));
    QCOMPARE(view.getPanY(), static_cast<float>(target.y()));
    QVERIFY(view.getZoom() > 1.0f);
    QVERIFY(!scaleSpy.isEmpty());
    // Motion preference only affects presentation; physics remains paused/available.
    QVERIFY(view.isSimulationPaused());

    view.setMotionLevel(MotionLevel::Full);
    view.setViewport(QPointF(0, 0), 1.0f);
    const QPointF animatedTarget = view.getNodePosition(QStringLiteral("b"));
    view.locateNode(QStringLiteral("b"));
    QVERIFY(std::abs(view.getPanX() - static_cast<float>(animatedTarget.x())) > 1.0f);
    view.setMotionLevel(MotionLevel::Reduced);
    QCOMPARE(view.getPanX(), static_cast<float>(view.getNodePosition(QStringLiteral("b")).x()));
    QCOMPARE(view.getPanY(), static_cast<float>(view.getNodePosition(QStringLiteral("b")).y()));

    view.setViewport(QPointF(0, 0), 1.0f);
    view.locateNode(QStringLiteral("b"));
    QCOMPARE(view.getPanX(), static_cast<float>(view.getNodePosition(QStringLiteral("b")).x()));
    QCOMPARE(view.getPanY(), static_cast<float>(view.getNodePosition(QStringLiteral("b")).y()));
}

void GraphPageRenderingTest::retriesFailedRefreshFromBanner()
{
    using namespace darkeye;
    QTemporaryDir dir;
    SqliteConnection db;
    QVERIFY(db.open(dir.filePath("graph.db"), false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Public));
    QSqlQuery sql(db.database());
    QVERIFY(sql.exec("INSERT INTO work(work_id,serial_number) VALUES(1,'OLD-1')"));
    ThemeService themes(*qApp);
    graph::GraphManager manager(db.database());
    QSignalSpy changed(&manager, &graph::GraphManager::graphChanged);
    QSignalSpy failed(&manager, &graph::GraphManager::loadFailed);
    ForceDirectPage page(themes, manager);
    page.resize(800, 500);
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page));
    QTRY_COMPARE(changed.size(), 1);
    auto *banner = page.findChild<QLabel *>("graphLoadingOverlay");
    QVERIFY(banner);
    QVERIFY(sql.exec("ALTER TABLE work_actress_relation RENAME TO missing_relation"));
    manager.scheduleRefreshWork(1);
    QVERIFY(failed.wait(5000));
    QVERIFY(manager.isStale());
    QVERIFY(banner->isVisible());
    QVERIFY(banner->height() < page.height());
    QVERIFY(banner->text().contains("retry"));
    QVERIFY(sql.exec("ALTER TABLE missing_relation RENAME TO work_actress_relation"));
    QVERIFY(sql.exec("INSERT INTO work(work_id,serial_number) VALUES(2,'NEW-2')"));
    emit banner->linkActivated("retry");
    QTRY_COMPARE(changed.size(), 2);
    QVERIFY(!manager.isStale());
    QVERIFY(!banner->isVisible());
    QVERIFY(manager.store().containsNode("w2"));
}

void GraphPageRenderingTest::fitAllUsesNodeEdgesAndViewportInset()
{
    ForceViewRhiWidget view;
    view.resize(800, 400);
    view.setRadiusFactor(1.5f);
    view.pauseSimulation();
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const QStringList nodes{QStringLiteral("small"), QStringLiteral("large")};
    for (const bool horizontal : {true, false}) {
        const QVector<float> positions = horizontal ? QVector<float>{-100, 0, 100, 0}
                                                    : QVector<float>{0, -100, 0, 100};
        view.setGraph(2, {}, positions, nodes, nodes, {4, 12});
        view.fitViewToContent();

        // The scaled radii make the bounds span -106 to 118 along the long axis.
        const float viewport = horizontal ? view.width() : view.height();
        const float center = horizontal ? view.getPanX() : view.getPanY();
        const float centerAcross = horizontal ? view.getPanY() : view.getPanX();
        QCOMPARE(center, 6.0f);
        QCOMPARE(centerAcross, 0.0f);
        QVERIFY(qAbs((viewport - 224.0f * view.getZoom()) * 0.5f - 16.0f) < 0.01f);
    }
    view.setGraph(1, {}, {42, 9}, {nodes.first()}, {nodes.first()}, {4});
    view.fitViewToContent();
    QCOMPARE(view.getZoom(), 4.0f);
    QCOMPARE(QPointF(view.getPanX(), view.getPanY()), QPointF(42, 9));
}

void GraphPageRenderingTest::wheelAndPinchZoomAtCursor()
{
    ForceViewRhiWidget view;
    view.resize(800, 400);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *canvas = view.findChild<QRhiWidget *>();
    QVERIFY(canvas);
    view.setViewport(QPointF(30, 20), 1.0f);

    const QPointF offset(80, 40);
    const QPointF local = QPointF(canvas->width(), canvas->height()) / 2.0 + offset;
    const QPointF global = canvas->mapToGlobal(local);
    const auto sendWheel = [&](QPoint pixels, QPoint angle) {
        QWheelEvent event(local, global, pixels, angle, Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &event);
    };
    sendWheel({30, 0}, {0, 120});
    sendWheel({}, {});
    QCOMPARE(view.getZoom(), 1.0f);
    sendWheel({}, {0, 240});
    QVERIFY(qAbs(view.getZoom() - 1.15 * 1.15) < 0.0001);
    sendWheel({0, -30}, {0, -120});
    QVERIFY(qAbs(view.getZoom() - std::pow(1.15, 1.5)) < 0.0001);

    const float beforePinch = view.getZoom();
    QNativeGestureEvent pinch(Qt::ZoomNativeGesture, QPointingDevice::primaryPointingDevice(),
                              2, local, local, global, 0.2, {});
    QApplication::sendEvent(canvas, &pinch);
    QVERIFY(pinch.isAccepted());
    QVERIFY(qAbs(view.getZoom() - beforePinch * 1.2) < 0.0001);
    const QPointF anchor = QPointF(view.getPanX(), view.getPanY()) + offset / view.getZoom();
    QVERIFY(QLineF(anchor, QPointF(30, 20) + offset).length() < 0.001);

    view.setViewport({}, 0.05f);
    sendWheel({}, {0, 120});
    QVERIFY(qAbs(view.getZoom() - 0.0575) < 0.0001);
}

void GraphPageRenderingTest::picksNearestNodeWithMinimumScreenRadius()
{
    ForceViewRhiWidget view;
    view.resize(800, 400);
    view.pauseSimulation();
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const QStringList nodes{QStringLiteral("first"), QStringLiteral("second")};
    view.setGraph(2, {}, {0, 0, 80, 0}, nodes, nodes, {3, 3});
    view.setViewport({}, 0.05f);
    const QPoint center(view.width() / 2, view.height() / 2);
    QSignalSpy clicked(&view, &ForceViewRhiWidget::nodeLeftClicked);
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, center + QPoint(1, 0));
    QCOMPARE(clicked.size(), 1);
    QCOMPARE(clicked.takeFirst().first().toString(), nodes[0]);
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, center + QPoint(10, 0));
    QCOMPARE(clicked.size(), 1);
    QCOMPARE(clicked.takeFirst().first().toString(), nodes[1]);
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, center + QPoint(12, 0));
    QCOMPARE(clicked.size(), 0);
}

void GraphPageRenderingTest::settingsSectionsResizePanelImmediately()
{
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::graph::GraphManager manager({}, {});
    darkeye::ForceDirectPage page(themes, manager);
    page.resize(600, 800);
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page));

    auto *panel = page.findChild<darkeye::ForceViewSettingsPanel *>();
    auto *button = page.findChild<darkeye::StateToggleButton *>();
    QVERIFY(panel && button);
    button->click();
    QVERIFY(panel->isVisible());
    const auto sections = panel->findChildren<darkeye::TokenCollapsibleSection *>();
    QCOMPARE(sections.size(), 2);
    const int collapsedHeight = panel->height();

    for (auto *section : sections) {
        section->expand();
        QVERIFY(panel->height() > collapsedHeight);
        QCOMPARE(panel->height(), panel->preferredHeight());
        QVERIFY(!panel->verticalScrollBar()->isVisible());
        section->collapse();
        QCOMPARE(panel->height(), collapsedHeight);
    }

    page.resize(600, collapsedHeight + 40);
    sections.last()->expand();
    QCOMPARE(panel->height(), page.height() - 4);
    QTRY_VERIFY(panel->verticalScrollBar()->isVisible());
    QTRY_COMPARE(panel->widget()->width(), panel->viewport()->width());
    page.resize(600, 800);
    QTRY_VERIFY(!panel->verticalScrollBar()->isVisible());
    QTRY_COMPARE(panel->widget()->width(), panel->viewport()->width());

    const int displayHeight = panel->height();
    panel->setGraphNeighborDepthVisible(true);
    QVERIFY(panel->height() > displayHeight);
    panel->setGraphNeighborDepthVisible(false);
    QCOMPARE(panel->height(), displayHeight);
}

void GraphPageRenderingTest::clickingWorkHidesPreviewBeforeNavigation()
{
    QTemporaryDir imageDirectory;
    QVERIFY(imageDirectory.isValid());
    QImage cover(140, 200, QImage::Format_RGB32);
    cover.fill(Qt::red);
    QVERIFY(cover.save(imageDirectory.filePath(QStringLiteral("cover.png"))));

    auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"));
    database.setDatabaseName(QStringLiteral(":memory:"));
    QVERIFY(database.open());
    QSqlQuery query(database);
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE work (work_id INTEGER, image_url TEXT)")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO work VALUES (1, 'cover.png')")));

    darkeye::graph::GraphManager manager(database, {});
    darkeye::graph_view::GraphViewWidget graph(manager.store());
    connect(&manager, &darkeye::graph::GraphManager::graphChanged,
            &graph, &darkeye::graph_view::GraphViewWidget::applyStoreChange);
    graph.setPreviewProvider([&](const QString &id) {
        return QImage(imageDirectory.filePath(manager.imagePathForNode(id, imageDirectory.path())));
    });
    auto *preview = graph.findChild<QLabel *>(QString(), Qt::FindDirectChildrenOnly);
    QVERIFY(preview);

    const QString workId = QStringLiteral("w1");
    auto *view = graph.view();
    emit view->nodeHoveredWithInfo(workId, 0.0f, 0.0f, 7.0f, 1.0f, false);
    QVERIFY(!preview->isHidden());

    cover.fill(Qt::blue);
    const QString enhancedPath = imageDirectory.filePath(QStringLiteral("cover-upscale.png"));
    QVERIFY(cover.save(enhancedPath));
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE work ADD COLUMN image2_url TEXT")));
    QVERIFY(query.exec(QStringLiteral("UPDATE work SET image2_url='cover-upscale.png' WHERE work_id=1")));
    emit view->nodeHoveredWithInfo(workId, 0.0f, 0.0f, 7.0f, 1.0f, false);
    QVERIFY(!preview->pixmap().isNull());
    QCOMPARE(preview->pixmap().toImage().pixelColor(0, 0), QColor(Qt::blue));
    QVERIFY(QFile::remove(enhancedPath));
    emit view->nodeHoveredWithInfo(workId, 0.0f, 0.0f, 7.0f, 1.0f, false);
    QVERIFY(!preview->pixmap().isNull());
    QCOMPARE(preview->pixmap().toImage().pixelColor(0, 0), QColor(Qt::red));

    QSignalSpy clicked(&graph, &darkeye::graph_view::GraphViewWidget::nodeLeftClicked);
    connect(&graph, &darkeye::graph_view::GraphViewWidget::nodeLeftClicked, this,
            [preview] { QVERIFY(preview->isHidden()); });
    emit view->nodeLeftClicked(workId);
    QCOMPARE(clicked.count(), 1);
    QCOMPARE(clicked.first().first().toString(), workId);
}

void GraphPageRenderingTest::hiddenManagerChangesPreserveLayout()
{
    darkeye::graph::GraphManager manager({}, {});
    QVERIFY(manager.upsertRuntimeNode(
        {QStringLiteral("w1"), QStringLiteral("Original"), QStringLiteral("work")}));
    darkeye::graph_view::GraphViewWidget graph(manager.store());
    connect(&manager, &darkeye::graph::GraphManager::graphChanged,
            &graph, &darkeye::graph_view::GraphViewWidget::applyStoreChange);
    graph.resize(480, 400);
    auto *view = graph.view();
    view->setSimulationBackendMode(QStringLiteral("cpu"));
    graph.show();
    QVERIFY(QTest::qWaitForWindowExposed(&graph));
    QTRY_COMPARE(view->getNodeIds(), QStringList{QStringLiteral("w1")});
    QTest::qWait(50); // Drain the initial fit-to-content callback.
    view->setGraph(1, {}, {123.0f, 456.0f}, {QStringLiteral("w1")},
                   {QStringLiteral("Original")}, {7.0f});
    view->pauseSimulation();
    QSignalSpy cameraFit(view, &ForceViewRhiWidget::scaleChanged);
    // setGraph schedules a delayed camera fit. Wait for its result before
    // capturing the baseline, including on slower virtualized CI GPUs.
    QTRY_VERIFY(!cameraFit.isEmpty());
    const QPointF position = view->getNodePosition(QStringLiteral("w1"));
    const float zoom = view->getZoom();
    const float panX = view->getPanX();
    const float panY = view->getPanY();
    QSignalSpy started(view, &ForceViewRhiWidget::simulationStarted);

    // Editing another page can emit several notifications while the graph is hidden.
    for (int cycle = 0; cycle < 2; ++cycle) {
        graph.hide();
        for (int edit = 0; edit < 2; ++edit) {
            QVERIFY(manager.upsertRuntimeNode(
                {QStringLiteral("w1"), QStringLiteral("Edited %1 %2").arg(cycle).arg(edit),
                 QStringLiteral("work")}));
        }
        graph.show();
        QVERIFY(QTest::qWaitForWindowExposed(&graph));
        QTest::qWait(50);
        QCOMPARE(started.count(), 0);
        QCOMPARE(view->getNodePosition(QStringLiteral("w1")), position);
        QCOMPARE(view->getZoom(), zoom);
        QCOMPARE(view->getPanX(), panX);
        QCOMPARE(view->getPanY(), panY);
    }

    // An explicit filter change still requires a full snapshot, even if a
    // manager notification arrives before the page is shown again.
    graph.hide();
    graph.showEmpty();
    QVERIFY(manager.upsertRuntimeNode(
        {QStringLiteral("w1"), QStringLiteral("Final"), QStringLiteral("work")}));
    graph.show();
    QVERIFY(QTest::qWaitForWindowExposed(&graph));
    QTRY_VERIFY(view->getNodeIds().isEmpty());
}

void GraphPageRenderingTest::changingNodeColorsPreservesLayout()
{
    darkeye::graph::GraphManager manager({}, {});
    QVERIFY(manager.upsertRuntimeNode(
        {QStringLiteral("a1"), QStringLiteral("Actress"), QStringLiteral("actress")}));
    darkeye::graph_view::GraphViewWidget graph(manager.store());
    connect(&manager, &darkeye::graph::GraphManager::graphChanged,
            &graph, &darkeye::graph_view::GraphViewWidget::applyStoreChange);
    graph.resize(480, 400);
    graph.setEgoGraph(QStringLiteral("a1"), 1, true);
    auto *view = graph.view();
    view->setSimulationBackendMode(QStringLiteral("cpu"));
    view->setGraph(1, {}, {123.0f, 456.0f}, {QStringLiteral("a1")},
                   {QStringLiteral("Actress")}, {7.0f});
    view->pauseSimulation();
    const QPointF position = view->getNodePosition(QStringLiteral("a1"));
    const float zoom = view->getZoom();
    const float panX = view->getPanX();
    const float panY = view->getPanY();

    for (const auto &group : {"actress", "work", "center", "default"}) {
        graph.setNodeColor(QLatin1String(group), QColor(Qt::green));
        QCOMPARE(view->getNodePosition(QStringLiteral("a1")), position);
        QCOMPARE(view->getZoom(), zoom);
        QCOMPARE(view->getPanX(), panX);
        QCOMPARE(view->getPanY(), panY);
        QCOMPARE(view->getNodeIds(), QStringList{QStringLiteral("a1")});
    }
}

void GraphPageRenderingTest::changingNeighborDepthsPreservesLayout()
{
    darkeye::ThemeService themes(*qApp);
    darkeye::graph::GraphManager manager({}, {});
    const QString center = QStringLiteral("a1");
    const QString firstHop = QStringLiteral("w1");
    const QString secondHop = QStringLiteral("a2");
    const QString thirdHop = QStringLiteral("w2");
    QVERIFY(manager.upsertRuntimeNode({center, center, QStringLiteral("actress")}));
    QVERIFY(manager.upsertRuntimeNode({firstHop, firstHop, QStringLiteral("work")}));
    QVERIFY(manager.upsertRuntimeNode({secondHop, secondHop, QStringLiteral("actress")}));
    QVERIFY(manager.upsertRuntimeNode({thirdHop, thirdHop, QStringLiteral("work")}));
    QVERIFY(manager.upsertRuntimeEdge({center, firstHop, QStringLiteral("cast")}));
    QVERIFY(manager.upsertRuntimeEdge({firstHop, secondHop, QStringLiteral("cast")}));
    QVERIFY(manager.upsertRuntimeEdge({secondHop, thirdHop, QStringLiteral("cast")}));

    darkeye::graph_view::GraphViewWidget graph(manager.store());
    connect(&manager, &darkeye::graph::GraphManager::graphChanged,
            &graph, &darkeye::graph_view::GraphViewWidget::applyStoreChange);
    graph.resize(480, 400);
    graph.setEgoGraph(center, 1);
    auto *view = graph.view();
    view->setSimulationBackendMode(QStringLiteral("cpu"));
    graph.show();
    QVERIFY(QTest::qWaitForWindowExposed(&graph));
    const QStringList initialNodes{center, firstHop};
    QTRY_COMPARE(view->getNodeIds(), initialNodes);

    // Use a known layout far from the origin and leave its delayed fit pending.
    view->setGraph(2, {0, 1}, {300.0f, 400.0f, 380.0f, 400.0f}, initialNodes,
                   initialNodes, {7.0f, 7.0f}, {Qt::red, Qt::blue}, {QStringLiteral("cast")});
    view->pauseSimulation();
    const QPointF centerPosition = view->getNodePosition(center);
    const QPointF firstHopPosition = view->getNodePosition(firstHop);
    const float zoom = view->getZoom();
    const float panX = view->getPanX();
    const float panY = view->getPanY();
    QSignalSpy started(view, &ForceViewRhiWidget::simulationStarted);
    QSignalSpy cameraFit(view, &ForceViewRhiWidget::scaleChanged);

    darkeye::ForceViewSettingsPanel panel(themes, graph, nullptr);
    QSlider *hoverDepth = nullptr;
    QSlider *graphDepth = nullptr;
    for (auto *slider : panel.findChildren<QSlider *>()) {
        const QString key = slider->property("graphSetting").toString();
        if (key == QStringLiteral("NeighborDepth")) hoverDepth = slider;
        if (key == QStringLiteral("GraphNeighborDepth")) graphDepth = slider;
    }
    QVERIFY(hoverDepth && graphDepth);
    graphDepth->setValue(1);
    hoverDepth->setValue(5);
    QCOMPARE(view->getNodeIds(), initialNodes);

    graphDepth->setValue(3);
    QCOMPARE(view->getNodeIds().size(), 4);
    QVERIFY(view->getNodeIds().contains(secondHop));
    QVERIFY(view->getNodeIds().contains(thirdHop));
    const QPointF secondHopPosition = view->getNodePosition(secondHop);
    const QPointF thirdHopPosition = view->getNodePosition(thirdHop);
    QVERIFY(QLineF(firstHopPosition, secondHopPosition).length() < 100);
    QVERIFY(QLineF(secondHopPosition, thirdHopPosition).length() < 100);
    QVERIFY(secondHopPosition != firstHopPosition);
    QVERIFY(thirdHopPosition != secondHopPosition);
    QTest::qWait(150);
    QCOMPARE(view->getNodePosition(center), centerPosition);
    QCOMPARE(view->getNodePosition(firstHop), firstHopPosition);

    graphDepth->setValue(1);
    QCOMPARE(view->getNodeIds(), initialNodes);
    QCOMPARE(view->getNodePosition(center), centerPosition);
    QCOMPARE(view->getNodePosition(firstHop), firstHopPosition);
    QCOMPARE(started.count(), 0);
    QVERIFY(view->isSimulationPaused());

    view->resumeSimulation();
    started.clear();
    graphDepth->setValue(3);
    QCOMPARE(started.count(), 1);
    QVERIFY(!view->isSimulationPaused());
    const QPointF addedPosition = view->getNodePosition(thirdHop);
    QTRY_VERIFY(QLineF(addedPosition, view->getNodePosition(thirdHop)).length() > 1);

    const QPointF positionBeforeShrink = view->getNodePosition(firstHop);
    graphDepth->setValue(1);
    QCOMPARE(view->getNodeIds(), initialNodes);
    QCOMPARE(started.count(), 2);
    QVERIFY(!view->isSimulationPaused());
    QTRY_VERIFY(QLineF(positionBeforeShrink, view->getNodePosition(firstHop)).length() > 1);
    QCOMPARE(view->getZoom(), zoom);
    QCOMPARE(view->getPanX(), panX);
    QCOMPARE(view->getPanY(), panY);
    QCOMPARE(cameraFit.count(), 0);
}

void GraphPageRenderingTest::coveredRendererSubmitsFrame()
{
    QWidget window;
    window.resize(900, 600);
    auto *prewarm = new QWidget(&window);
    prewarm->setGeometry(0, 0, 240, 200);
    auto *layout = new QVBoxLayout(prewarm);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *view = new ForceViewRhiWidget(prewarm);
    layout->addWidget(view);
    view->setGraph(1, {}, {0.0f, 0.0f}, {QStringLiteral("prewarm")},
                   {QStringLiteral("prewarm")}, {4.0f}, {QColor(QStringLiteral("#808080"))});
    auto *cover = new QLabel(QCoreApplication::translate("Darkeye", "占位页"), &window);
    cover->setGeometry(window.rect());
    cover->setAutoFillBackground(true);
    prewarm->lower();
    QSignalSpy frameSpy(view, &ForceViewRhiWidget::firstFrameSubmitted);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!frameSpy.isEmpty(), 5000);
    delete prewarm;

    auto *liveView = new ForceViewRhiWidget(&window);
    liveView->setGeometry(window.rect());
    liveView->setGraph(1, {}, {0.0f, 0.0f}, {QStringLiteral("live")},
                       {QStringLiteral("live")}, {4.0f}, {QColor(QStringLiteral("#808080"))});
    QSignalSpy liveFrameSpy(liveView, &ForceViewRhiWidget::firstFrameSubmitted);
    liveView->show();
    QTRY_VERIFY_WITH_TIMEOUT(!liveFrameSpy.isEmpty(), 5000);
}

void GraphPageRenderingTest::rendersWhenRendererExistsBeforeWindowShow()
{
    const QString publicConnectionName = QStringLiteral("graph_page_public");
    const QString privateConnectionName = QStringLiteral("graph_page_private");
    {
        QSqlDatabase publicDatabase =
            QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), publicConnectionName);
        publicDatabase.setDatabaseName(QStringLiteral(":memory:"));
        QVERIFY(publicDatabase.open());
        QSqlQuery query(publicDatabase);
        const QStringList statements = {
            QStringLiteral("CREATE TABLE actress (actress_id INTEGER PRIMARY KEY)"),
            QStringLiteral("CREATE TABLE actress_name (actress_id INTEGER, cn TEXT, jp TEXT)"),
            QStringLiteral("CREATE TABLE work (work_id INTEGER PRIMARY KEY, serial_number TEXT, "
                           "notes TEXT, series_id INTEGER, is_deleted INTEGER)"),
            QStringLiteral("CREATE TABLE series (series_id INTEGER PRIMARY KEY, cn_name TEXT, jp_name TEXT)"),
            QStringLiteral("CREATE TABLE work_actress_relation (work_id INTEGER, actress_id INTEGER)"),
            QStringLiteral("INSERT INTO actress VALUES (1)"),
            QCoreApplication::translate("Darkeye", "INSERT INTO actress_name VALUES (1, '演员一', '')"),
            QStringLiteral("INSERT INTO work VALUES (10, 'PAGE-001', '', 1, 0)"),
            QStringLiteral("INSERT INTO work_actress_relation VALUES (10, 1)"),
        };
        for (const QString &statement : statements) {
            QVERIFY2(query.exec(statement), qPrintable(query.lastError().text()));
        }

        QSqlDatabase privateDatabase =
            QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), privateConnectionName);
        privateDatabase.setDatabaseName(QStringLiteral(":memory:"));
        QVERIFY(privateDatabase.open());
        QSqlQuery privateQuery(privateDatabase);
        QVERIFY(privateQuery.exec(QStringLiteral("CREATE TABLE favorite_work (work_id INTEGER)")));

        auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
        QVERIFY(application != nullptr);
        darkeye::ThemeService themeService(*application);
        QVERIFY(themeService.setTheme(darkeye::ThemeId::Light));
        darkeye::graph::GraphManager manager(publicDatabase, privateDatabase);

        QMainWindow window;
        auto *stack = new QStackedWidget(&window);
        stack->addWidget(new QLabel(QCoreApplication::translate("Darkeye", "占位页"), stack));
        auto *page = new darkeye::ForceDirectPage(themeService, manager, stack);
        stack->addWidget(page);
        stack->setCurrentIndex(0);
        auto *view = page->findChild<ForceViewRhiWidget *>();
        QVERIFY(view != nullptr);
        QVERIFY(page->findChild<darkeye::ForceViewSettingsPanel *>());
        QVERIFY(!view->findChild<QWidget *>(QStringLiteral("forcePerformanceOverlay")));
        QVERIFY(!view->findChild<QMenu *>(QStringLiteral("forceViewContextMenu")));
        const QStringList testControls = {
            QCoreApplication::translate("Darkeye", "测试"), QCoreApplication::translate("Darkeye", "适配视图"), QCoreApplication::translate("Darkeye", "重启"),
            QCoreApplication::translate("Darkeye", "暂停"), QCoreApplication::translate("Darkeye", "继续"), QCoreApplication::translate("Darkeye", "加点"),
            QCoreApplication::translate("Darkeye", "编辑点"), QCoreApplication::translate("Darkeye", "减点"), QCoreApplication::translate("Darkeye", "加边"),
            QCoreApplication::translate("Darkeye", "减边"), QCoreApplication::translate("Darkeye", "2000 点图")};
        for (const auto *button : page->findChildren<QAbstractButton *>())
            QVERIFY2(!testControls.contains(button->text()), qPrintable(button->text()));
        auto *loadingOverlay = page->findChild<QLabel *>(QStringLiteral("graphLoadingOverlay"));
        QVERIFY(loadingOverlay != nullptr);
        QSignalSpy paintSpy(view, &ForceViewRhiWidget::paintTimeUpdated);
        window.setCentralWidget(stack);
        window.resize(900, 600);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(!loadingOverlay->isVisible());

        // Match MainWindow: the page data is initialized on first navigation,
        // while the QRhi renderer itself existed before the window was shown.
        page->initialize();
        stack->setCurrentWidget(page);
        QVERIFY(loadingOverlay->isVisible());
        QCOMPARE(loadingOverlay->geometry(), page->rect());
        // A QSQLITE :memory: database is local to one connection, whereas
        // GraphManager's scheduled loader uses a worker connection.  Complete
        // this fixture's data initialization on its owning connection instead
        // of expecting the worker to see a different empty database.
        QString initializeError;
        QVERIFY2(manager.initialize(&initializeError), qPrintable(initializeError));
        QTRY_COMPARE_WITH_TIMEOUT(view->getNodeIds().size(), 2, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(!paintSpy.isEmpty(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!loadingOverlay->isVisible(), 5000);

        auto *graphWidget = page->findChild<darkeye::graph_view::GraphViewWidget *>();
        QVERIFY(graphWidget != nullptr);
        QTRY_COMPARE(graphWidget->geometry(), page->contentsRect());

        // Statistics remain available on the real application page even though
        // simulation and graph-editing test buttons belong to the demo.
        QContextMenuEvent context(QContextMenuEvent::Mouse, QPoint(20, 20),
                                  view->mapToGlobal(QPoint(20, 20)));
        QApplication::sendEvent(view, &context);
        auto *menu = view->findChild<QMenu *>(QStringLiteral("forceViewContextMenu"));
        auto *action = view->findChild<QAction *>(QStringLiteral("togglePerformanceOverlayAction"));
        QVERIFY(menu && menu->isVisible());
        QVERIFY(action);
        action->trigger();
        menu->hide();
        QVERIFY(view->isPerformanceOverlayVisible());
        action->trigger();
        QVERIFY(!view->isPerformanceOverlayVisible());

        const auto findAction = [](QMenu *popup, const char *text) -> QAction * {
            for (auto *item : popup->actions()) {
                if (item->text() == QCoreApplication::translate("Darkeye", text)) return item;
            }
            return nullptr;
        };
        const auto openCanvasMenu = [view] {
            QContextMenuEvent event(QContextMenuEvent::Keyboard, {}, {});
            QApplication::sendEvent(view, &event);
        };

        QVERIFY(manager.upsertRuntimeNode({QStringLiteral("w11"), QStringLiteral("PAGE-002"),
                                           QStringLiteral("work")}));
        QVERIFY(manager.upsertRuntimeEdge({QStringLiteral("a1"), QStringLiteral("w11"),
                                          QStringLiteral("cast")}));
        page->showFilteredWorks({10});
        QTRY_COMPARE(view->getNodeIds().size(), 2);
        openCanvasMenu();
        auto *pause = findAction(menu, "暂停布局");
        QVERIFY(pause && pause->isEnabled());
        pause->trigger();
        menu->hide();
        QVERIFY(view->isSimulationPaused());

        const QString actressId = QStringLiteral("a1");
        const QPointF actressPosition = view->getNodePosition(actressId);
        view->setViewport(actressPosition - QPointF(20, 0), 1.0f);
        const QPointF initialCenter(view->getPanX(), view->getPanY());
        const QPoint nodePoint(view->width() / 2 + 20, view->height() / 2);
        const auto sendNodeContext = [view, nodePoint] {
            QContextMenuEvent event(QContextMenuEvent::Mouse, nodePoint, view->mapToGlobal(nodePoint));
            QApplication::sendEvent(view, &event);
        };
        // Simulate a platform that requests context menus before mouse release.
        QTest::mousePress(view, Qt::RightButton, Qt::NoModifier, nodePoint);
        sendNodeContext();
        QVERIFY(!QApplication::activePopupWidget());
        QTest::mouseRelease(view, Qt::RightButton, Qt::NoModifier, nodePoint);
        auto *nodeMenu = view->findChild<QMenu *>(QStringLiteral("forceNodeContextMenu"));
        QVERIFY(nodeMenu && nodeMenu->isVisible());
        sendNodeContext();
        QCOMPARE(QApplication::activePopupWidget(), nodeMenu);
        QVERIFY(!menu->isVisible());

        auto *center = findAction(nodeMenu, "以此为中心");
        auto *pin = findAction(nodeMenu, "固定节点位置");
        auto *expand = findAction(nodeMenu, "展开关联节点");
        QVERIFY(center && pin && expand && expand->isEnabled());
        QSignalSpy edit(page, &darkeye::ForceDirectPage::actressEditRequested);
        auto *editAction = findAction(nodeMenu, "编辑信息");
        QVERIFY(editAction && editAction->isEnabled());
        editAction->trigger();
        QCOMPARE(edit.size(), 1);
        QCOMPARE(edit.first().first().toLongLong(), 1);
        pin->trigger();
        QVERIFY(view->isNodePinned(actressId));
        center->trigger();
        QCOMPARE(QPointF(view->getPanX(), view->getPanY()), actressPosition);
        expand->trigger();
        QVERIFY(view->getNodeIds().contains(QStringLiteral("w11")));
        QVERIFY(view->isSimulationPaused());
        nodeMenu->hide();

        openCanvasMenu();
        auto *back = findAction(menu, "返回上一个视图");
        QVERIFY(back && back->isEnabled());
        back->trigger();
        QVERIFY(!view->getNodeIds().contains(QStringLiteral("w11")));
        QVERIFY(view->isNodePinned(actressId));
        back->trigger();
        QCOMPARE(QPointF(view->getPanX(), view->getPanY()), initialCenter);
        menu->hide();
        auto *canvas = view->findChild<QRhiWidget *>();
        QVERIFY(canvas);
        canvas->setFocus();
        QTRY_VERIFY(canvas->hasFocus());

        QTimer::singleShot(0, page, [] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                if (auto *query = dialog->findChild<QLineEdit *>()) {
                    query->setText(QStringLiteral("page-001"));
                    QTest::keyClick(query, Qt::Key_Return);
                }
                if (dialog->isVisible()) dialog->reject();
            }
        });
        const auto findShortcut = QKeySequence::keyBindings(QKeySequence::Find).first()[0];
        QTest::keyClick(canvas, findShortcut.key(), findShortcut.keyboardModifiers());
        const QPointF workPosition = view->getNodePosition(QStringLiteral("w10"));
        QTRY_COMPARE(QPointF(view->getPanX(), view->getPanY()), workPosition);

        QTest::keyClick(canvas, Qt::Key_Home);
        const QPointF fittedCenter(view->getPanX(), view->getPanY());
        const float fittedZoom = view->getZoom();
        view->fitViewToContent();
        QCOMPARE(QPointF(view->getPanX(), view->getPanY()), fittedCenter);
        QCOMPARE(view->getZoom(), fittedZoom);
        QVERIFY(fittedCenter != workPosition);

        openCanvasMenu();
        auto *settings = findAction(menu, "图谱设置");
        QVERIFY(settings);
        settings->trigger();
        QVERIFY(page->findChild<darkeye::ForceViewSettingsPanel *>()->isVisible());
        auto *resume = findAction(menu, "继续布局");
        QVERIFY(resume);
        resume->trigger();
        QVERIFY(!view->isSimulationPaused());
        menu->hide();
        QTest::qWait(100);
        QCOMPARE(view->getNodePosition(actressId), actressPosition);

        view->pauseSimulation();
        page->setEgoGraph(actressId);
        QTRY_COMPARE(view->centerNodeId(), actressId);
        view->setViewport(view->getNodePosition(actressId) - QPointF(30, 0), 1.0f);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Home, Qt::ShiftModifier);
        QTRY_COMPARE(QPointF(view->getPanX(), view->getPanY()), view->getNodePosition(actressId));
    }
    QSqlDatabase::removeDatabase(publicConnectionName);
    QSqlDatabase::removeDatabase(privateConnectionName);
}

void GraphPageRenderingTest::preparesLatestEgoGraphWhileHidden()
{
    darkeye::graph::GraphManager manager({}, {});
    darkeye::graph_view::GraphViewWidget graph(manager.store());
    connect(&manager, &darkeye::graph::GraphManager::graphChanged,
            &graph, &darkeye::graph_view::GraphViewWidget::applyStoreChange);
    graph.resize(480, 400);
    graph.setEgoGraph(QStringLiteral("w1"), 3, true);
    QVERIFY(graph.isHidden());
    QVERIFY(graph.view()->getNodeIds().isEmpty());

    // Data can arrive after preparation starts, before any QRhi surface exists.
    QVERIFY(manager.upsertRuntimeNode({QStringLiteral("w1"), QStringLiteral("First"), QStringLiteral("work")}));
    QCOMPARE(graph.view()->getNodeIds(), QStringList{QStringLiteral("w1")});
    QVERIFY(manager.upsertRuntimeNode({QStringLiteral("w2"), QStringLiteral("Second"), QStringLiteral("work")}));
    graph.setEgoGraph(QStringLiteral("w2"), 3, true);
    QCOMPARE(graph.view()->getNodeIds(), QStringList{QStringLiteral("w2")});
    QVERIFY(graph.isHidden());
    graph.show();
    QVERIFY(QTest::qWaitForWindowExposed(&graph));
    QTRY_VERIFY(graph.view()->getZoom() > 0.01f);
    QCOMPARE(graph.view()->getNodeIds(), QStringList{QStringLiteral("w2")});
}

void GraphPageRenderingTest::loadsFirstGraphSnapshotAfterAnInitiallyEmptyView()
{
    darkeye::graph::GraphManager manager({}, {});
    QMainWindow window;
    auto *graphWidget = new darkeye::graph_view::GraphViewWidget(manager.store(), &window);
    connect(&manager, &darkeye::graph::GraphManager::graphChanged,
            graphWidget, &darkeye::graph_view::GraphViewWidget::applyStoreChange);
    window.setCentralWidget(graphWidget);
    window.resize(900, 600);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Let the first-show callback load the empty store.  This reproduces the
    // production race where the page becomes visible before its asynchronous
    // GraphManager database load finishes.
    QTest::qWait(50);
    QVERIFY(graphWidget->view()->getNodeIds().isEmpty());

    auto *view = graphWidget->view();
    QSignalSpy scaleChanged(view, &ForceViewRhiWidget::scaleChanged);
    QVERIFY(manager.upsertRuntimeNode(
        {QStringLiteral("a1"), QCoreApplication::translate("Darkeye", "演员一"), QStringLiteral("actress")}));

    // A complete first snapshot is required here: the QRhi widget has no
    // PhysicsState after setGraph(0, ...), so an add-node diff alone cannot
    // create the initial graph.
    QTRY_COMPARE_WITH_TIMEOUT(graphWidget->view()->getNodeIds().size(), 1, 2000);
    // Both the widget's first fit and the renderer's delayed fit must use the global zoom.
    QTRY_VERIFY(scaleChanged.size() >= 2);
    const float globalZoom = view->getZoom();
    view->fitViewToContent(ForceViewRhiWidget::FitViewMode::Initial);
    QVERIFY(globalZoom > view->getZoom());
}

void GraphPageRenderingTest::interactionFeedbackFollowsTargetsAndPriorities()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    ForceViewRhiWidget view;
    view.resize(800, 400);
    view.pauseSimulation();
    view.setSimulationBackendMode(QStringLiteral("cpu"));
    const QStringList nodes{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"),
                            QStringLiteral("d")};
    view.setGraph(4, {0, 1, 1, 2, 2, 3}, {0, 0, 100, 0, 200, 0, 0, 100},
                  nodes, nodes, {5, 5, 5, 5});
    view.setViewport(QPointF(100, 0), 1.0f);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *canvas = view.findChild<QRhiWidget *>();
    QVERIFY(canvas);

    const auto pointFor = [&](const QString &id) {
        const QPointF p = view.getNodePosition(id);
        return QPoint(qRound((p.x() - view.getPanX()) * view.getZoom() + view.width() / 2.0),
                      qRound((p.y() - view.getPanY()) * view.getZoom() + view.height() / 2.0));
    };
    const QPoint pointA = pointFor(QStringLiteral("a"));
    const QPoint pointB = pointFor(QStringLiteral("b"));
    const auto sendMove = [&view](const QPoint &point) {
        QMouseEvent move(QEvent::MouseMove, point, view.mapToGlobal(point),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &move);
    };
    QSignalSpy hovered(&view, &ForceViewRhiWidget::nodeHovered);

    // Hover fades in over ~80ms and remains settled on repeated hits.
    sendMove(pointA);
    QCOMPARE(hovered.size(), 1);
    QCOMPARE(hovered.first().first().toString(), QStringLiteral("a"));
    QTRY_VERIFY_WITH_TIMEOUT(view.hoverProgress() > 0.0f, 1000);
    QTRY_COMPARE_WITH_TIMEOUT(view.hoverProgress(), 1.0f, 1000);
    QTRY_COMPARE_WITH_TIMEOUT(view.adjacencyProgress(), 1.0f, 1000);
    QTRY_COMPARE_WITH_TIMEOUT(view.dimProgress(), 1.0f, 1000);
    QVERIFY(!view.isFeedbackAnimating());
    sendMove(pointA);
    QCOMPARE(hovered.size(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(view.hoverProgress(), 1.0f, 1000);

    // Switching to another node restarts from the new target and keeps the
    // physics layout untouched (no reheat on highlight change).
    const QPointF layoutB = view.getNodePosition(QStringLiteral("b"));
    sendMove(pointB);
    QCOMPARE(hovered.size(), 2);
    QCOMPARE(hovered.last().first().toString(), QStringLiteral("b"));
    QTRY_COMPARE_WITH_TIMEOUT(view.hoverProgress(), 1.0f, 1000);
    QCOMPARE(view.getNodePosition(QStringLiteral("b")), layoutB);
    QVERIFY(view.isSimulationPaused());

    // Selection outline takes priority over hover while pressed; releasing
    // cancels feedback without moving the layout.
    QSignalSpy pressed(&view, &ForceViewRhiWidget::nodePressed);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, pointB);
    QCOMPARE(pressed.size(), 1);
    QCOMPARE(view.selectedNodeId(), QStringLiteral("b"));
    QTRY_COMPARE_WITH_TIMEOUT(view.selectionProgress(), 1.0f, 1000);
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, pointB);
    QVERIFY(view.selectedNodeId().isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(view.selectionProgress(), 0.0f, 1000);
    QTRY_COMPARE_WITH_TIMEOUT(view.hoverProgress(), 1.0f, 1000);
    QCOMPARE(view.getNodePosition(QStringLiteral("b")), layoutB);

    // Deleting the node while selected clears selection/drag state cleanly.
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, pointFor(QStringLiteral("c")));
    QCOMPARE(view.selectedNodeId(), QStringLiteral("c"));
    view.remove_node_runtime(QStringLiteral("c"));
    QVERIFY(view.selectedNodeId().isEmpty());
    QCOMPARE(view.selectionProgress(), 0.0f);
    QCOMPARE(view.getNodeIds(), (QStringList{QStringLiteral("a"), QStringLiteral("b"),
                                              QStringLiteral("d")}));
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, pointFor(QStringLiteral("a")));

    // Locate finishes its normal motion, then shows one ~220ms halo. A press
    // or wheel interrupt cancels the old hint; Reduced/Off omit the halo.
    view.setViewport(QPointF(100, 0), 1.0f);
    view.locateNode(QStringLiteral("b"));
    QVERIFY(!view.locateHaloActive());
    QTRY_VERIFY_WITH_TIMEOUT(view.locateHaloActive(), 1500);
    QTRY_COMPARE_WITH_TIMEOUT(view.locateHaloProgress(), 1.0, 1500);
    QTRY_VERIFY_WITH_TIMEOUT(!view.locateHaloActive(), 1000);
    view.setViewport(QPointF(100, 0), 1.0f);
    view.locateNode(QStringLiteral("b"));
    QTRY_VERIFY_WITH_TIMEOUT(view.locateHaloActive(), 1500);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
    QVERIFY(!view.locateHaloActive());
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
    view.setViewport(QPointF(100, 0), 1.0f);
    view.locateNode(QStringLiteral("b"));
    QTRY_VERIFY_WITH_TIMEOUT(view.locateHaloActive(), 1500);
    const float beforeWheel = view.getZoom();
    QWheelEvent wheel(QPointF(view.width() / 2.0, view.height() / 2.0),
                      canvas->mapToGlobal(QPoint(view.width() / 2, view.height() / 2)),
                      {}, {0, 120}, Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(canvas, &wheel);
    QVERIFY(!view.locateHaloActive());
    QVERIFY(view.getZoom() > beforeWheel);

    view.setMotionLevel(MotionLevel::Reduced);
    view.setViewport(QPointF(100, 0), 1.0f);
    view.locateNode(QStringLiteral("b"));
    QVERIFY(!view.locateHaloActive());
    QCOMPARE(view.getPanX(), static_cast<float>(view.getNodePosition(QStringLiteral("b")).x()));
    view.setMotionLevel(MotionLevel::Off);
    view.setViewport(QPointF(100, 0), 1.0f);
    view.locateNode(QStringLiteral("b"));
    QVERIFY(!view.locateHaloActive());
    QCOMPARE(view.getPanX(), static_cast<float>(view.getNodePosition(QStringLiteral("b")).x()));

    // Hidden/shown and graph replacement reset transient feedback cleanly.
    view.setMotionLevel(MotionLevel::Full);
    view.hide();
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QVERIFY(!view.selectedNodeId().isEmpty() ? false : true);
    view.setGraph(2, {}, {0, 0, 80, 0}, {QStringLiteral("x"), QStringLiteral("y")},
                  {QStringLiteral("x"), QStringLiteral("y")}, {5, 5});
    QVERIFY(view.selectedNodeId().isEmpty());
    QCOMPARE(view.hoverProgress(), 0.0f);
    QCOMPARE(view.selectionProgress(), 0.0f);
    QCOMPARE(view.adjacencyProgress(), 0.0f);
    QCOMPARE(view.dimProgress(), 0.0f);
    QVERIFY(!view.locateHaloActive());
}

void GraphPageRenderingTest::cancelledOutlineStaysVisibleUntilFadeCompletes()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    for (const QString &backend : {QStringLiteral("cpu"), QStringLiteral("gpu")}) {
        ForceViewRhiWidget view;
        view.resize(400, 300);
        view.setSimulationBackendMode(backend);
        const QStringList nodes{QStringLiteral("a"), QStringLiteral("b")};
        view.setGraph(2, {0, 1}, {0, 0, 100, 0}, nodes, nodes, {8, 8},
                      {QColor(80, 80, 80), QColor(80, 80, 80)});
        view.pauseSimulation();
        view.setViewport(QPointF(50, 0), 2.0f);
        view.setHoverColor(QColor(255, 0, 0));
        view.setBackgroundColor(Qt::white);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *canvas = view.findChild<QRhiWidget *>();
        QVERIFY(canvas);
        QSignalSpy frames(canvas, SIGNAL(frameSubmitted()));
        QTRY_VERIFY_WITH_TIMEOUT(!frames.isEmpty(), 2000);
        QTest::qWait(80);
        const auto redPixels = [canvas] {
            const QImage image = canvas->grabFramebuffer().convertToFormat(QImage::Format_RGBA8888);
            int count = 0;
            for (int y = 0; y < image.height(); ++y) {
                const uchar *line = image.constScanLine(y);
                for (int x = 0; x < image.width(); ++x) {
                    const int r = line[4 * x], g = line[4 * x + 1], b = line[4 * x + 2];
                    if (r > 180 && g < 100 && b < 100) ++count;
                }
            }
            return count;
        };
        const auto sendMove = [&view](const QPoint &point) {
            QMouseEvent move(QEvent::MouseMove, point, view.mapToGlobal(point),
                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(&view, &move);
        };
        const int baseRed = redPixels();
        const QPoint nodePoint(qRound((view.getNodePosition(QStringLiteral("a")).x()
                                       - view.getPanX()) * view.getZoom() + view.width() / 2.0),
                               qRound((view.getNodePosition(QStringLiteral("a")).y()
                                       - view.getPanY()) * view.getZoom() + view.height() / 2.0));
        sendMove(nodePoint);
        QTRY_COMPARE_WITH_TIMEOUT(view.hoverProgress(), 1.0f, 1000);
        QCoreApplication::processEvents();
        const int hoverRed = redPixels();
        QVERIFY2(hoverRed > baseRed + 5, qPrintable(backend + QStringLiteral(" hover outline missing")));

        // Cancel hover: the outgoing outline must remain visible mid-fade.
        sendMove(QPoint(2, 2));
        QTRY_VERIFY_WITH_TIMEOUT(view.hoverProgress() > 0.1f && view.hoverProgress() < 0.9f, 1000);
        QCoreApplication::processEvents();
        const int fadingRed = redPixels();
        QVERIFY2(fadingRed > baseRed,
                 qPrintable(backend + QStringLiteral(" hover outline vanished before fade")));
        QTRY_COMPARE_WITH_TIMEOUT(view.hoverProgress(), 0.0f, 1000);
        QTRY_VERIFY_WITH_TIMEOUT(!view.isFeedbackAnimating(), 1000);
        QCoreApplication::processEvents();
        const int settledRed = redPixels();
        QVERIFY2(settledRed <= baseRed,
                 qPrintable(backend + QStringLiteral(" hover outline did not disappear")));

        // Cancel selection: leave clears hover first, then release clears the
        // selected index; its outline stays visible until selection progress 0.
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, nodePoint);
        QTRY_COMPARE_WITH_TIMEOUT(view.selectionProgress(), 1.0f, 1000);
        QTRY_COMPARE_WITH_TIMEOUT(view.hoverProgress(), 1.0f, 1000);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(canvas, &leave);
        QTRY_COMPARE_WITH_TIMEOUT(view.hoverProgress(), 0.0f, 1000);
        QCOMPARE(view.selectedNodeId(), QStringLiteral("a"));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, nodePoint);
        QVERIFY(view.selectedNodeId().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(view.selectionProgress() > 0.1f && view.selectionProgress() < 0.9f, 1000);
        QCoreApplication::processEvents();
        const int selectionFadingRed = redPixels();
        QVERIFY2(selectionFadingRed > baseRed,
                 qPrintable(backend + QStringLiteral(" selection outline vanished before fade")));
        QTRY_COMPARE_WITH_TIMEOUT(view.selectionProgress(), 0.0f, 1000);
        QTRY_VERIFY_WITH_TIMEOUT(!view.isFeedbackAnimating(), 1000);
        QCoreApplication::processEvents();
        QVERIFY2(redPixels() <= baseRed,
                 qPrintable(backend + QStringLiteral(" selection outline did not disappear")));
    }
}

DARKEYE_TEST_MAIN(GraphPageRenderingTest, QApplication)
#include "GraphPageRenderingTest.moc"
