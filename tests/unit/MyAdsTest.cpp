#include "../support/TestWindowFocus.h"

#include "ui/layouts/myads/PaneWidget.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "motion/Motion.h"

#include <QAbstractAnimation>
#include <QFile>
#include <QCloseEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHoverEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScopeGuard>
#include <QSplitter>
#include <QStyle>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QRhiWidget>
#include <QtTest>
#include <stdexcept>

using namespace darkeye::myads;

namespace {

class DerivedRhiWidget final : public QRhiWidget
{
public:
    using QRhiWidget::QRhiWidget;
};

class NestedRhiPage final : public QWidget
{
public:
    explicit NestedRhiPage(QWidget *parent = nullptr) : QWidget(parent)
    {
        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        auto *level = new QWidget(this);
        auto *middle = new QVBoxLayout(level);
        middle->setContentsMargins(0, 0, 0, 0);
        middle->addWidget(new DerivedRhiWidget(level));
        outer->addWidget(level);
    }
};

} // namespace

class SolidPage final : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::red);
    }
};

class CloseAwarePage final : public QWidget
{
public:
    bool allowClose = false;
    int requests = 0;
    std::function<void()> onRequest;

protected:
    void closeEvent(QCloseEvent *event) override
    {
        ++requests;
        if (onRequest) onRequest();
        event->setAccepted(allowClose);
    }
};

QWidget *layoutTransitionOverlay(WorkspaceWidget &workspace)
{
    return workspace.findChild<QWidget *>(QStringLiteral("MyAdsLayoutTransitionOverlay"),
                                          Qt::FindDirectChildrenOnly);
}

QVariantMap layoutTransitionMap(QWidget *overlay, const char *property)
{
    return overlay->property(property).toMap();
}

class MyAdsTest final : public QObject
{
    Q_OBJECT
private slots:
    void splitAndSerialize();
    void splitRootAndNormalize();
    void rejectsInvalidTreesAndRatios();
    void savesAtomically();
    void paneTransfersCompleteContent();
    void tabsShareWidthBeforeScrolling();
    void appendedTabScrollsIntoView();
    void closeButtonsFollowSelectionAndHover();
    void tabClickSwitchesPageWhenReleaseLeavesTab();
    void tabSwitchFadesColorsAndContentWithoutSliding();
    void closingTabsKeepsWidthsUntilPointerLeaves();
    void tabAddAnimatesWidthAndText();
    void tabCloseAnimatesOnlyAfterAcceptedClose();
    void consecutiveTabCloseKeepsButtonPositionAndReclaimsSmoothly();
    void closeButtonFadesInOver90ms();
    void primaryTabTitleFollowsActivePane();
    void draggingTabFollowsPointer();
    void reorderingCurrentTabKeepsContentWithoutSwitchTransition();
    void releasedTabSettlesIntoSlotAndPressInterrupts();
    void cancelledTabDragReturnsToOriginalPosition_data();
    void cancelledTabDragReturnsToOriginalPosition();
    void tabMenuClosesOnlyEligibleTabs();
    void tabMenuMovesLastTabToAnotherGroup();
    void pageCanVetoCloseButtonAndAllowRetry();
    void closedPagesAreDeletedAfterTheCurrentEvent();
    void paneUsesPageAndContentColors();
    void retainedPagesSurviveClosingTheirPane();
    void bulkCloseStopsOnVeto_data();
    void bulkCloseStopsOnVeto();
    void closeRequestRejectsReentryAndRevalidatesOwnership();
    void workspacePreservesContentWhileSplitting();
    void workspaceBatchesProgrammaticSplits();
    void tabStripJoinsSplitterAcrossNestedPanes();
    void nestedSplitterResizesBeforeRelease();
    void workspaceMovesTabsAcrossPanes();
    void dropsTabsAtInsertionLine_data();
    void dropsTabsAtInsertionLine();
    void selfDropOnPaneBodyIsRejectedAndDismissesPreview();
    void workspaceSavesAndRestoresContent();
    void sidebarsToggleAndCollapseOnFocusLoss();
    void sidebarToggleAnimatesWidth();
    void sidebarTabsSurviveLayoutRestore_data();
    void sidebarTabsSurviveLayoutRestore();
    void sidebarWidthsAreRestoredAsRatios();
    void sidebarSplitsVertically_data();
    void sidebarSplitsVertically();
    void unsupportedLayoutDoesNotDestroyWorkspace_data();
    void unsupportedLayoutDoesNotDestroyWorkspace();
    void invalidLayoutDoesNotDestroyWorkspace();
    void factoryFailurePreservesWorkspace_data();
    void factoryFailurePreservesWorkspace();
    void restoredWorkspaceReusesPagesAndKeepsCallbacks();
    void layoutReplacementChecksOnlyRemovedPages();
    void resetAndWindowCloseSharePageChecks();
    void hitTestingMatchesPythonZones();
    void previewGeometryMatchesPythonOverlay();
    void dockPreviewMorphsWithinPane();
    void dockPreviewFadesAcrossPanes();
    void dockPreviewSeparatesInsertionAndRegionTransitions();
    void activePaneFollowsUserInteraction();
    void docksThroughGraphicsView_data();
    void docksThroughGraphicsView();
    void preservesChildDropsAndRejectsInvalidDockData();
    void splitAnimatesFromPlacementEdge_data();
    void splitAnimatesFromPlacementEdge();
    void layoutTransitionSkipsHiddenWorkspace();
    void closingLastTabCollapsesPaneIntoNeighbour();
    void mergingTabCollapsesSourceAndCrossfadesTarget();
    void heavyPageUsesPlaceholderTransition();
    void heavyQrhiPagesUsePlaceholderWithoutGrabbing();
    void rootSplitRedistributesWorkspace();
    void consecutiveSplitsRestartTransitionFromCommittedLayout();
    void batchedSplitsAnimateSingleTransition();
    void motionOffSkipsLayoutSnapshotsAndClearsOverlay();
    void splitSnapshotsScopeAffectedPanesAndBudget();
    void motionTiersDropPreviewTabsAndBatchedSplit();
    void layoutPlaceholderDetectionNeedsNoWindow();
};

void MyAdsTest::splitAndSerialize()
{
    LayoutTree tree;
    tree.addPaneToRoot(QStringLiteral("left"));
    tree.split(QStringLiteral("left"), Qt::Horizontal, false,
               QStringLiteral("right"), 30);
    QCOMPARE(tree.paneIds(), QList<QString>({QStringLiteral("left"), QStringLiteral("right")}));
    QCOMPARE(tree.root()->sizes, QList<int>({700, 300}));
    const QJsonObject json = tree.toJson();
    QCOMPARE(json.value(QStringLiteral("type")).toString(), QStringLiteral("split"));
    QCOMPARE(json.value(QStringLiteral("children")).toArray().size(), 2);
    const LayoutTree restored = LayoutTree::fromJson(json);
    QCOMPARE(restored.paneIds(), tree.paneIds());
    QCOMPARE(restored.root()->sizes, tree.root()->sizes);
}

void MyAdsTest::splitRootAndNormalize()
{
    LayoutTree tree;
    tree.addPaneToRoot(QStringLiteral("center"));
    tree.split(QStringLiteral("center"), Qt::Vertical, false,
               QStringLiteral("bottom"), 25);
    tree.splitRoot(Qt::Horizontal, true, QStringLiteral("left"), 20);
    QCOMPARE(tree.paneIds(), QList<QString>({QStringLiteral("left"),
                                             QStringLiteral("center"),
                                             QStringLiteral("bottom")}));
    QCOMPARE(tree.root()->orientation, Qt::Horizontal);
    QCOMPARE(tree.root()->sizes, QList<int>({200, 800}));
    QVERIFY(tree.removePane(QStringLiteral("bottom")));
    QCOMPARE(tree.paneIds(), QList<QString>({QStringLiteral("left"),
                                             QStringLiteral("center")}));
}

void MyAdsTest::rejectsInvalidTreesAndRatios()
{
    LayoutTree tree;
    tree.addPaneToRoot(QStringLiteral("one"));
    QVERIFY_THROWS_EXCEPTION(std::invalid_argument,
        tree.addPaneToRoot(QStringLiteral("one")));
    QVERIFY_THROWS_EXCEPTION(std::invalid_argument,
        tree.split(QStringLiteral("one"), Qt::Horizontal, false,
                   QStringLiteral("two"), 0));
    QJsonObject invalidPane{{QStringLiteral("type"), QStringLiteral("pane")},
                            {QStringLiteral("pane_id"), QString()}};
    QVERIFY_THROWS_EXCEPTION(std::invalid_argument,
        (void)LayoutTree::fromJson(invalidPane));
    QJsonObject invalidSplit{
        {QStringLiteral("type"), QStringLiteral("split")},
        {QStringLiteral("orientation"), QStringLiteral("horizontal")},
        {QStringLiteral("children"), QJsonArray{tree.toJson()}},
        {QStringLiteral("size_ratios"), QJsonArray{-1.0}}};
    QVERIFY_THROWS_EXCEPTION(std::invalid_argument,
        (void)LayoutTree::fromJson(invalidSplit));
}

void MyAdsTest::savesAtomically()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("nested/workspace.json"));
    QJsonObject data{{QStringLiteral("schema_version"), LayoutTree::SchemaVersion}};
    QString error;
    QVERIFY2(saveLayoutAtomic(path, data, &error), qPrintable(error));
    QCOMPARE(loadLayoutFile(path, &error).value(QStringLiteral("schema_version")).toInt(), 1);
}

void MyAdsTest::paneTransfersCompleteContent()
{
    PaneWidget source(QStringLiteral("source"));
    PaneWidget destination(QStringLiteral("destination"));
    auto *label = new QLabel(QStringLiteral("payload"));
    QVERIFY(source.addContent(QStringLiteral("movie"), QStringLiteral("影片"),
                              label, QIcon(), false));
    QCOMPARE(source.currentContentId(), QStringLiteral("movie"));
    const PaneContent content = source.takeContent(QStringLiteral("movie"));
    QCOMPARE(content.widget, label);
    QCOMPARE(content.title, QStringLiteral("影片"));
    QVERIFY(!content.closeable);
    QVERIFY(destination.restoreContent(content));
    QCOMPARE(destination.contentWidget(QStringLiteral("movie")), label);
    QVERIFY(!destination.isContentCloseable(QStringLiteral("movie")));
}

void MyAdsTest::tabsShareWidthBeforeScrolling()
{
    PaneWidget pane(QStringLiteral("tabs"));
    QVERIFY(pane.addContent("one", "One", new QWidget));
    QVERIFY(pane.addContent("two", "A much longer tab title", new QWidget));
    QVERIFY(pane.addContent("three", "Pinned", new QWidget, {}, false));
    QVERIFY(pane.addContent("four", "Four", new QWidget));
    QVERIFY(pane.setCurrentContentId("one"));

    pane.resize(800, 200);
    pane.show();
    auto *bar = pane.findChild<QTabBar *>();
    QVERIFY(bar);

    const auto scrollButtons = [bar] {
        QList<QToolButton *> buttons;
        for (auto *button : bar->findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly)) {
            if (button->isVisible() && button->objectName() != QStringLiteral("MyAdsCloseButton"))
                buttons.append(button);
        }
        return buttons;
    };
    const auto checkWidths = [bar](int width) {
        for (int i = 0; i < bar->count(); ++i)
            QCOMPARE(bar->tabRect(i).width(), width);
    };

    checkWidths(168);
    QVERIFY(scrollButtons().isEmpty());

    pane.resize(500, 200);
    checkWidths(125);
    QVERIFY(scrollButtons().isEmpty());

    pane.resize(380, 200);
    checkWidths(120);
    QVERIFY(scrollButtons().isEmpty());
    const auto tabLeft = [&pane, bar](int index) {
        return bar->mapTo(&pane, bar->tabRect(index).topLeft()).x();
    };
    const auto scroll = [bar](const QPoint &pixels, const QPoint &angle) {
        const QPoint pos = bar->mapFromParent(QPoint(100, 16));
        QWheelEvent event(pos, bar->mapToGlobal(pos), pixels, angle, Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(bar, &event);
    };
    const int beforeScroll = tabLeft(0);
    scroll({}, QPoint(0, -120));
    QVERIFY(tabLeft(0) < beforeScroll);
    QVERIFY(tabLeft(3) + bar->tabRect(3).width() <= pane.width());
    QCOMPARE(pane.currentContentId(), QStringLiteral("one"));
    const int scrolledLeft = tabLeft(0);
    scroll(QPoint(20, 0), {});
    QCOMPARE(tabLeft(0), scrolledLeft + 20);
    scroll({}, QPoint(0, 120));
    QCOMPARE(tabLeft(0), beforeScroll);
    scroll({}, QPoint(0, -120));
    QCOMPARE(pane.currentContentId(), QStringLiteral("one"));

    QVERIFY(pane.removeContent("four"));
    QVERIFY(scrollButtons().isEmpty());
    QTRY_COMPARE(tabLeft(0), beforeScroll);

    QVERIFY(pane.addContent("four", "Four", new QWidget));
    QTRY_VERIFY(tabLeft(3) + bar->tabRect(3).width() <= pane.width());

    pane.resize(800, 200);
    checkWidths(168);
}

void MyAdsTest::appendedTabScrollsIntoView()
{
    PaneWidget pane(QStringLiteral("tabs"));
    pane.resize(380, 200);
    pane.show();
    auto *bar = pane.findChild<QTabBar *>();
    QVERIFY(bar);

    for (int i = 0; i < 8; ++i)
        QVERIFY(pane.addContent(QString::number(i), QStringLiteral("Tab"), new QWidget));
    QCoreApplication::processEvents();
    QVERIFY(pane.setCurrentContentId(QStringLiteral("0")));

    QVERIFY(pane.addContent(QStringLiteral("new"), QStringLiteral("New tab"), new QWidget));
    QCOMPARE(pane.currentContentId(), QStringLiteral("new"));
    const auto currentTabIsVisible = [bar] {
        const QRect tab = bar->tabRect(bar->currentIndex());
        return bar->parentWidget()->rect().contains(
            QRect(bar->mapToParent(tab.topLeft()), tab.size()));
    };
    QTRY_VERIFY(currentTabIsVisible());
}

void MyAdsTest::closeButtonsFollowSelectionAndHover()
{
    PaneWidget pane("tabs");
    QVERIFY(pane.addContent("first", "First", new QWidget));
    QVERIFY(pane.addContent("second", "Second", new QWidget));
    QVERIFY(pane.addContent("pinned", "Pinned", new QWidget, {}, false));
    QVERIFY(pane.setCurrentContentId("first"));
    pane.resize(600, 200);
    pane.show();
    QVERIFY(QTest::qWaitForWindowExposed(&pane));

    auto *bar = pane.findChild<QTabBar *>();
    QVERIFY(bar);
    auto *first = bar->tabButton(0, QTabBar::RightSide);
    auto *second = bar->tabButton(1, QTabBar::RightSide);
    auto *pinned = bar->tabButton(2, QTabBar::RightSide);
    QVERIFY(first && second && pinned);
    const auto moveOverBar = [&](const QPoint &point) {
        QTest::mouseMove(pane.windowHandle(), bar->mapTo(&pane, point));
    };

    moveOverBar(QPoint(10, bar->height() + 10));
    QVERIFY(first->isVisible());
    QVERIFY(second->isHidden());
    QVERIFY(pinned->isHidden());

    const QRect secondTab = bar->tabRect(1);
    const QRect secondButton = second->geometry();
    moveOverBar(secondTab.center());
    QTRY_VERIFY(second->isVisible());
    QCOMPARE(bar->tabRect(1), secondTab);
    QCOMPARE(second->geometry(), secondButton);
    QCOMPARE(pane.currentContentId(), QStringLiteral("first"));

    moveOverBar(secondButton.center());
    QVERIFY(second->isVisible());
    moveOverBar(bar->tabRect(2).center());
    QTRY_VERIFY(second->isHidden());
    QVERIFY(pinned->isHidden());

    QVERIFY(pane.setCurrentContentId("second"));
    QVERIFY(first->isHidden());
    QVERIFY(second->isVisible());

    moveOverBar(bar->tabRect(0).center());
    QTRY_VERIFY(first->isVisible());
    moveOverBar(QPoint(10, bar->height() + 10));
    QTRY_VERIFY(first->isHidden());
    QVERIFY(second->isVisible());

    moveOverBar(bar->tabRect(0).center());
    QTRY_VERIFY(first->isVisible());
    QTest::mouseClick(first, Qt::LeftButton);
    QCOMPARE(pane.contentIds(), QStringList({"second", "pinned"}));
    QCOMPARE(pane.currentContentId(), QStringLiteral("second"));
}

void MyAdsTest::tabClickSwitchesPageWhenReleaseLeavesTab()
{
    WorkspaceWidget workspace;
    auto *pane = workspace.rootPane();
    auto *first = new QLabel(QStringLiteral("First page"));
    QVERIFY(pane->addContent("first", "First tab", first));
    QVERIFY(pane->addContent("second", "Second tab", new QLabel));
    workspace.resize(600, 300);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    auto *bar = pane->findChild<QTabBar *>();
    QVERIFY(bar);
    const QRect tab = bar->tabRect(0);
    const QPoint press(tab.center().x(), tab.bottom());
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, press);
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, press + QPoint(0, 1));
    QCOMPARE(pane->currentContentId(), QStringLiteral("first"));
    QVERIFY(first->isVisible());
}

void MyAdsTest::tabSwitchFadesColorsAndContentWithoutSliding()
{
    DockTheme theme;
    theme.background = QColor(QStringLiteral("#f0f2f5"));
    PaneWidget pane(QStringLiteral("tabs"));
    pane.applyTheme(theme);
    QVERIFY(pane.addContent("first", "First tab", new SolidPage));
    QVERIFY(pane.addContent("second", "Second tab", new SolidPage));
    pane.resize(480, 300);
    pane.show();
    QVERIFY(QTest::qWaitForWindowExposed(&pane));

    auto *bar = pane.findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    auto *fade = pane.findChild<QWidget *>(QStringLiteral("MyAdsTabContentFade"));
    QVERIFY(bar);
    QVERIFY(fade);
    // The motion spec keeps tab switches within 120-160 ms.
    const int duration = bar->property("tabTransitionDurationMs").toInt();
    QCOMPARE(duration, 140);
    QCOMPARE(fade->property("fadeDurationMs").toInt(), duration);
    QVERIFY(duration >= 120 && duration <= 160);
    QVERIFY(!bar->property("tabColorTransitionActive").toBool());
    QVERIFY(!fade->property("fadeActive").toBool());

    const QRect contentBefore = pane.contentRect();
    const QPixmap barBefore = bar->grab();
    QVERIFY(pane.setCurrentContentId(QStringLiteral("first")));
    QVERIFY(bar->property("tabColorTransitionActive").toBool());
    QVERIFY(fade->property("fadeActive").toBool());
    QVERIFY(fade->isVisible());
    QCOMPARE(fade->geometry(), pane.contentRect());
    // Content only fades in: geometry stays fixed throughout the transition.
    QCOMPARE(pane.contentRect(), contentBefore);
    QVERIFY(fade->property("fadeProgress").toReal() < 1.0);
    // The bar starts from the old colours (close buttons are child widgets and
    // switch immediately, so compare the painted tab surface).
    const auto cropped = [](const QPixmap &pixmap, const QRect &logical) {
        const qreal scale = pixmap.devicePixelRatio();
        return pixmap.toImage().copy(QRect(qRound(logical.x() * scale),
                                           qRound(logical.y() * scale),
                                           qRound(logical.width() * scale),
                                           qRound(logical.height() * scale)));
    };
    const QRect tabSurface = bar->tabRect(0).adjusted(0, 0, -32, 0);
    QCOMPARE(cropped(bar->grab(), tabSurface), cropped(barBefore, tabSurface));
    const QPixmap paneDuringFade = pane.grab();
    const QImage fadeImage = paneDuringFade.toImage();
    const qreal dpr = paneDuringFade.devicePixelRatio();
    const QPoint center = pane.contentRect().center();
    const QColor veiled = fadeImage.pixelColor(qRound(center.x() * dpr), qRound(center.y() * dpr));
    QVERIFY2(veiled.red() > 200 && veiled.green() > 50 && veiled.green() < 180,
             qPrintable(QStringLiteral("unexpected fade pixel %1,%2,%3")
                            .arg(veiled.red()).arg(veiled.green()).arg(veiled.blue())));
    QTRY_VERIFY_WITH_TIMEOUT(!bar->property("tabColorTransitionActive").toBool(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(!fade->property("fadeActive").toBool(), 1000);
    QCOMPARE(bar->property("tabColorProgress").toReal(), 1.0);
    QCOMPARE(fade->property("fadeProgress").toReal(), 1.0);
    QVERIFY(!fade->isVisible());
    QCOMPARE(pane.contentRect(), contentBefore);

    // Clicking another tab drives the same colour transition.
    const QRect secondTab = bar->tabRect(1);
    QTest::mouseClick(bar, Qt::LeftButton, Qt::NoModifier, secondTab.center());
    QCOMPARE(pane.currentContentId(), QStringLiteral("second"));
    QVERIFY(bar->property("tabColorTransitionActive").toBool());
    QVERIFY(fade->property("fadeActive").toBool());
    QCOMPARE(pane.contentRect(), contentBefore);
    QTRY_VERIFY_WITH_TIMEOUT(!bar->property("tabColorTransitionActive").toBool(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(!fade->property("fadeActive").toBool(), 1000);
}

void MyAdsTest::closingTabsKeepsWidthsUntilPointerLeaves()
{
    PaneWidget pane(QStringLiteral("pane"));
    for (const QString &id : {QStringLiteral("first"), QStringLiteral("second"),
                              QStringLiteral("third")}) {
        QVERIFY(pane.addContent(id, id, new QLabel));
    }
    pane.resize(450, 250);
    pane.show();
    QVERIFY(QTest::qWaitForWindowExposed(&pane));

    auto *bar = pane.findChild<QTabBar *>();
    QVERIFY(bar);
    const int secondWidth = bar->tabRect(1).width();
    const int thirdWidth = bar->tabRect(2).width();
    const auto moveOverBar = [bar](const QPoint &point) {
        QHoverEvent hover(QEvent::HoverMove, point, bar->mapToGlobal(point), QPoint(-1, -1));
        QCoreApplication::sendEvent(bar, &hover);
    };

    for (int remaining : {2, 1}) {
        auto *button = qobject_cast<QToolButton *>(bar->tabButton(0, QTabBar::RightSide));
        QVERIFY(button);
        moveOverBar(bar->tabRect(0).center());
        QVERIFY(button->isVisible());
        moveOverBar(button->geometry().center());
        button->click();
        QCOMPARE(bar->count(), remaining);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QCOMPARE(bar->tabRect(remaining - 1).width(), thirdWidth);
        if (remaining == 2) QCOMPARE(bar->tabRect(0).width(), secondWidth);
    }

    moveOverBar(QPoint(bar->width() - 1, bar->height() / 2));
    QCOMPARE(bar->tabRect(0).width(), thirdWidth);
    QHoverEvent leave(QEvent::HoverLeave, QPoint(-1, -1), QPoint(-1, -1),
                      QPoint(bar->width() - 1, bar->height() / 2));
    QCoreApplication::sendEvent(bar, &leave);
    QTRY_VERIFY(bar->tabRect(0).width() > thirdWidth);
}

void MyAdsTest::tabAddAnimatesWidthAndText()
{
    PaneWidget pane(QStringLiteral("pane"));
    pane.resize(600, 240);
    QVERIFY(pane.addContent("first", "First", new SolidPage));
    pane.show();
    QVERIFY(QTest::qWaitForWindowExposed(&pane));
    auto *bar = pane.findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    QVERIFY(bar);
    QCOMPARE(bar->property("tabAddDurationMs").toInt(), 140);

    QVERIFY(pane.addContent("second", "Second tab", new SolidPage));
    QVERIFY(bar->property("tabAddAnimationActive").toBool());
    QCOMPARE(bar->property("tabStripAnimationKind").toString(), QStringLiteral("add"));
    // The new tab starts almost collapsed and expands to its preferred width.
    QVERIFY(bar->tabRect(1).width() > 0);
    QVERIFY(bar->tabRect(1).width() < 40);
    const auto darkPixels = [](const QPixmap &pixmap, const QRect &area) {
        const QImage image = pixmap.toImage();
        const qreal dpr = pixmap.devicePixelRatio();
        int dark = 0;
        for (int y = qRound(area.top() * dpr); y < qRound(area.bottom() * dpr); ++y) {
            for (int x = qRound(area.left() * dpr); x < qRound(area.right() * dpr); ++x) {
                if (image.valid(x, y) && image.pixelColor(x, y).lightness() < 130) ++dark;
            }
        }
        return dark;
    };
    const int startDark = darkPixels(bar->grab(), bar->tabRect(1).adjusted(12, 0, -34, 0));
    QTest::qWait(40);
    QVERIFY(bar->property("tabAddAnimationActive").toBool());
    QVERIFY(bar->property("tabAddProgress").toReal() > 0.0);
    QVERIFY(bar->property("tabAddProgress").toReal() < 1.0);
    const int midWidth = bar->tabRect(1).width();
    QVERIFY(midWidth > 40);
    QVERIFY(midWidth < 168);
    QTRY_VERIFY_WITH_TIMEOUT(!bar->property("tabAddAnimationActive").toBool(), 1000);
    QCOMPARE(bar->tabRect(1).width(), 168);
    QCOMPARE(bar->property("tabAddProgress").toReal(), 1.0);
    const int finalDark = darkPixels(bar->grab(), bar->tabRect(1).adjusted(12, 0, -34, 0));
    QVERIFY2(finalDark > startDark + 20,
             qPrintable(QStringLiteral("label did not fade in: %1 -> %2")
                            .arg(startDark).arg(finalDark)));
}

void MyAdsTest::tabCloseAnimatesOnlyAfterAcceptedClose()
{
    PaneWidget pane(QStringLiteral("pane"));
    auto *first = new CloseAwarePage;
    auto *second = new CloseAwarePage;
    second->allowClose = true;
    QVERIFY(pane.addContent("first", "First", first));
    QVERIFY(pane.addContent("second", "Second", second));
    pane.resize(520, 240);
    pane.show();
    QVERIFY(QTest::qWaitForWindowExposed(&pane));
    auto *bar = pane.findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    QVERIFY(bar);
    auto *overlay = bar->findChild<QWidget *>(QStringLiteral("MyAdsTabAnimationOverlay"));
    QVERIFY(overlay);
    QCOMPARE(bar->property("tabCloseDurationMs").toInt(), 120);
    QVERIFY(!overlay->isVisible());
    QVERIFY(!bar->property("tabCloseAnimationActive").toBool());

    // A vetoed close must not start any visual disappearance.
    first->allowClose = false;
    QVERIFY(!pane.removeContent("first"));
    QVERIFY(pane.contentWidget("first"));
    QVERIFY(!bar->property("tabCloseAnimationActive").toBool());
    QVERIFY(!overlay->isVisible());
    QCOMPARE(bar->tabRect(0).width(), 168);

    // Accepted close plays the 120 ms pixel-overlay collapse after removal.
    first->allowClose = true;
    QVERIFY(pane.removeContent("first"));
    QCOMPARE(pane.contentIds(), QStringList({"second"}));
    QVERIFY(bar->property("tabCloseAnimationActive").toBool());
    QCOMPARE(bar->property("tabStripAnimationKind").toString(), QStringLiteral("close"));
    QVERIFY(overlay->isVisible());
    QCOMPARE(overlay->property("animationKind").toString(), QStringLiteral("close"));
    QCOMPARE(overlay->property("animationDurationMs").toInt(), 120);
    QCOMPARE(overlay->property("animationActive").toBool(), true);
    QCOMPARE(overlay->geometry(), bar->rect());
    QVERIFY(overlay->property("animationProgress").toReal() < 1.0);
    QTest::qWait(30);
    QVERIFY(overlay->property("animationProgress").toReal() > 0.0);
    QVERIFY(overlay->property("animationProgress").toReal() < 1.0);
    QTRY_VERIFY_WITH_TIMEOUT(!bar->property("tabCloseAnimationActive").toBool(), 1000);
    QVERIFY(!overlay->isVisible());
    QCOMPARE(bar->property("tabCloseProgress").toReal(), 1.0);
    QCOMPARE(bar->tabRect(0).width(), 168);
}

void MyAdsTest::consecutiveTabCloseKeepsButtonPositionAndReclaimsSmoothly()
{
    PaneWidget pane(QStringLiteral("pane"));
    for (const QString &id : {QStringLiteral("first"), QStringLiteral("second"),
                              QStringLiteral("third")}) {
        QVERIFY(pane.addContent(id, id, new QLabel));
    }
    pane.resize(450, 250);
    pane.show();
    QVERIFY(QTest::qWaitForWindowExposed(&pane));
    auto *bar = pane.findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    QVERIFY(bar);
    auto *overlay = bar->findChild<QWidget *>(QStringLiteral("MyAdsTabAnimationOverlay"));
    QVERIFY(overlay);
    const auto moveOverBar = [bar](const QPoint &point) {
        QHoverEvent hover(QEvent::HoverMove, point, bar->mapToGlobal(point), QPoint(-1, -1));
        QCoreApplication::sendEvent(bar, &hover);
    };
    const int heldWidth = bar->tabRect(0).width();
    auto *firstButton = qobject_cast<QToolButton *>(bar->tabButton(0, QTabBar::RightSide));
    QVERIFY(firstButton);
    moveOverBar(bar->tabRect(0).center());
    moveOverBar(firstButton->geometry().center());
    const QRect stableButton = firstButton->geometry();
    QCOMPARE(bar->property("tabReclaimDurationMs").toInt(), 160);
    QCOMPARE(bar->property("tabCloseDurationMs").toInt(), 120);

    // First close animates.
    firstButton->click();
    QCOMPARE(bar->count(), 2);
    QVERIFY(overlay->isVisible());
    auto *secondButton = qobject_cast<QToolButton *>(bar->tabButton(0, QTabBar::RightSide));
    QVERIFY(secondButton);
    QCOMPARE(secondButton->geometry(), stableButton);

    // Second close while the first is still animating keeps widths held, skips
    // the overlay and leaves the last close button in the exact same spot.
    secondButton->click();
    QCOMPARE(bar->count(), 1);
    QVERIFY(!overlay->isVisible());
    QVERIFY(!bar->property("tabCloseAnimationActive").toBool());
    auto *thirdButton = qobject_cast<QToolButton *>(bar->tabButton(0, QTabBar::RightSide));
    QVERIFY(thirdButton);
    QCOMPARE(thirdButton->geometry(), stableButton);
    QCOMPARE(bar->tabRect(0).width(), heldWidth);

    // Pointer leaves: held width is reclaimed smoothly over 160 ms.
    QHoverEvent leave(QEvent::HoverLeave, QPoint(-1, -1), QPoint(-1, -1),
                      QPoint(bar->width() - 1, bar->height() / 2));
    QCoreApplication::sendEvent(bar, &leave);
    QVERIFY(bar->property("tabReclaimAnimationActive").toBool());
    QCOMPARE(bar->tabRect(0).width(), heldWidth);
    QTest::qWait(40);
    QVERIFY(bar->property("tabReclaimAnimationActive").toBool());
    const int midWidth = bar->tabRect(0).width();
    QVERIFY(midWidth >= heldWidth && midWidth <= 168);
    QVERIFY(bar->property("tabReclaimProgress").toReal() < 1.0);
    QTRY_VERIFY_WITH_TIMEOUT(!bar->property("tabReclaimAnimationActive").toBool(), 1000);
    QCOMPARE(bar->tabRect(0).width(), 168);
    QCOMPARE(bar->property("tabReclaimProgress").toReal(), 1.0);
}

void MyAdsTest::closeButtonFadesInOver90ms()
{
    PaneWidget pane(QStringLiteral("pane"));
    QVERIFY(pane.addContent("first", "First", new QLabel));
    QVERIFY(pane.addContent("second", "Second", new QLabel));
    QVERIFY(pane.setCurrentContentId("first"));
    pane.resize(520, 220);
    pane.show();
    QVERIFY(QTest::qWaitForWindowExposed(&pane));
    auto *bar = pane.findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    QVERIFY(bar);
    QCOMPARE(bar->property("closeButtonFadeDurationMs").toInt(), 90);
    auto *secondButton = qobject_cast<QToolButton *>(bar->tabButton(1, QTabBar::RightSide));
    QVERIFY(secondButton);
    QVERIFY(!secondButton->isVisible());

    const QPoint point = bar->tabRect(1).center();
    QHoverEvent hover(QEvent::HoverMove, point, bar->mapToGlobal(point), QPoint(-1, -1));
    QCoreApplication::sendEvent(bar, &hover);
    QVERIFY(secondButton->isVisible());
    QCOMPARE(secondButton->property("closeButtonFadeDurationMs").toInt(), 90);
    QVERIFY(secondButton->property("closeButtonOpacity").toReal() < 0.5);
    qreal midOpacity = 0.0;
    for (int i = 0; i < 18 && midOpacity <= 0.0; ++i) {
        QTest::qWait(5);
        const qreal opacity = secondButton->property("closeButtonOpacity").toReal();
        if (opacity > 0.0 && opacity < 1.0) midOpacity = opacity;
    }
    QVERIFY(midOpacity > 0.0 && midOpacity < 1.0);
    QTRY_VERIFY_WITH_TIMEOUT(secondButton->property("closeButtonOpacity").toReal() >= 1.0, 1000);
    QCOMPARE(secondButton->property("closeButtonOpacity").toReal(), 1.0);

    // Leaving the strip hides the hover button immediately; hovering again
    // restarts the opacity fade from zero.
    QHoverEvent leave(QEvent::HoverLeave, QPoint(-1, -1), QPoint(-1, -1), point);
    QCoreApplication::sendEvent(bar, &leave);
    QVERIFY(secondButton->isHidden());
    QCoreApplication::sendEvent(bar, &hover);
    QVERIFY(secondButton->isVisible());
    QVERIFY(secondButton->property("closeButtonOpacity").toReal() < 0.5);
    QTRY_VERIFY_WITH_TIMEOUT(secondButton->property("closeButtonOpacity").toReal() >= 1.0, 1000);
}

void MyAdsTest::primaryTabTitleFollowsActivePane()
{
    DockTheme theme;
    theme.primary = QColor(QStringLiteral("#aa00dd"));
    theme.tabFontSize = 19;
    WorkspaceWidget workspace(nullptr, theme);
    auto *left = workspace.rootPane();
    auto *nested = new WorkspaceWidget(nullptr, theme);
    QVERIFY(nested->rootPane()->addContent("nested", "Nested tab", new QLabel));
    QVERIFY(left->addContent("left", "Left tab", nested));
    QVERIFY(left->addContent("second", "Second tab", new QLabel));
    QVERIFY(left->setCurrentContentId("left"));
    auto *right = workspace.split(left, Placement::Right);
    QVERIFY(right);
    QVERIFY(right->addContent("right", "Right tab", new QLabel));
    workspace.resize(600, 300);
    workspace.show();
    setActiveTestWindow(workspace);
    QTRY_VERIFY(workspace.isActiveWindow());

    auto *leftBar = left->findChild<QTabBar *>();
    auto *rightBar = right->findChild<QTabBar *>();
    QVERIFY(leftBar);
    QVERIFY(rightBar);
    auto *nestedBar = nested->rootPane()->findChild<QTabBar *>();
    QVERIFY(nestedBar);
    // Focus ownership decides which pane draws its tab title with the theme
    // primary colour; assert focus routing and tab selection structurally.
    right->focusTabBar();
    QTRY_VERIFY(rightBar->hasFocus());
    QVERIFY(!leftBar->hasFocus());
    QCOMPARE(workspace.theme().primary, theme.primary);
    left->focusTabBar();
    QTRY_VERIFY(leftBar->hasFocus());
    QVERIFY(!rightBar->hasFocus());
    QCOMPARE(leftBar->currentIndex(), 0);
    QCOMPARE(leftBar->count(), 2);
    nested->rootPane()->focusTabBar();
    QTRY_VERIFY(nestedBar->hasFocus());
    QVERIFY(!leftBar->hasFocus());
    QVERIFY(!rightBar->hasFocus());

    QVERIFY(left->setCurrentContentId("second"));
    QCOMPARE(leftBar->currentIndex(), 1);
    QCOMPARE(left->currentContentId(), QStringLiteral("second"));
}

void MyAdsTest::draggingTabFollowsPointer()
{
    DockTheme theme;
    theme.tabFontSize = 19;
    theme.tabSelected = QColor(QStringLiteral("#86b7e0"));
    WorkspaceWidget workspace(nullptr, theme);
    auto *pane = workspace.rootPane();
    QVERIFY(pane->addContent("left", "Left tab", new QLabel));
    QVERIFY(pane->addContent("middle", "Middle tab", new QLabel));
    QVERIFY(pane->addContent("right", "Right tab", new QLabel));
    workspace.resize(600, 300);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    auto *bar = pane->findChild<QTabBar *>();
    QVERIFY(bar);

    bar->setCurrentIndex(1);
    const QRect middle = bar->tabRect(1);
    const QPoint press = middle.center();
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, press);
    auto release = qScopeGuard([bar, press] {
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, press);
    });
    QVERIFY(bar->tabRect(2).right() < bar->width());
    QCOMPARE(bar->count(), 3);
    QCOMPARE(workspace.theme().tabSelected, theme.tabSelected);
    QVERIFY(bar->tabRect(0).left() < middle.left());
    QVERIFY(middle.right() < bar->tabRect(2).left() + bar->tabRect(2).width());
    const int stripBottom = bar->mapTo(pane, QPoint(0, DockTabBarHeight - 1)).y();
    QCOMPARE(pane->contentRect().top() - (stripBottom + 1), DockGap);
    const auto move = [bar](const QPoint &position) {
        QMouseEvent event(QEvent::MouseMove, position, bar->mapToGlobal(position),
                          Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bar, &event);
    };
    for (int dx : {-24, 24}) {
        move(press + QPoint(dx, 0));
        // Dragging within the current gap keeps the tab order stable.
        QCOMPARE(pane->contentIds(), QStringList({"left", "middle", "right"}));
        QCOMPARE(pane->currentContentId(), QStringLiteral("middle"));
    }
    const int boundary = (middle.center().x() + bar->tabRect(2).center().x()) / 2;
    const QPoint beforeBoundary(boundary - 1, press.y());
    const QPoint afterBoundary(boundary + 1, press.y());
    move(beforeBoundary);
    QCOMPARE(pane->contentIds(), QStringList({"left", "middle", "right"}));
    move(afterBoundary);
    QCOMPARE(pane->contentIds(), QStringList({"left", "right", "middle"}));
    move(afterBoundary);
    QCOMPARE(pane->contentIds(), QStringList({"left", "right", "middle"}));
    move(beforeBoundary);
    QCOMPARE(pane->contentIds(), QStringList({"left", "middle", "right"}));

    const QPoint pastLastTab(bar->tabRect(2).right() + 20, press.y());
    QVERIFY(bar->rect().contains(pastLastTab));
    move(pastLastTab);
    QCOMPARE(pane->contentIds(), QStringList({"left", "right", "middle"}));
    QCOMPARE(pane->currentContentId(), QStringLiteral("middle"));
    auto *animation = bar->findChild<QWidget *>(QStringLiteral("MyAdsTabReorderAnimation"));
    QVERIFY(animation && animation->isVisible());
    QVERIFY(animation->testAttribute(Qt::WA_TransparentForMouseEvents));
    const QPoint drop = bar->tabRect(2).center() + QPoint(20, 0);
    move(drop);
    QVERIFY(animation->isVisible());
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("dragging"));
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, drop);
    release.dismiss();
    // The overlay stays up while the tab settles into its slot, then hides.
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("settling"));
    QVERIFY(animation->isVisible());
    QTRY_COMPARE_WITH_TIMEOUT(animation->property("reorderState").toString(),
                              QStringLiteral("idle"), 1000);
    QVERIFY(!animation->isVisible());
    QCOMPARE(pane->contentIds(), QStringList({"left", "right", "middle"}));
}

void MyAdsTest::reorderingCurrentTabKeepsContentWithoutSwitchTransition()
{
    DockTheme theme;
    theme.background = QColor(QStringLiteral("#f0f2f5"));
    WorkspaceWidget workspace(nullptr, theme);
    auto *pane = workspace.rootPane();
    QVERIFY(pane->addContent("left", "Left tab", new SolidPage));
    QVERIFY(pane->addContent("middle", "Middle tab", new SolidPage));
    QVERIFY(pane->addContent("right", "Right tab", new SolidPage));
    workspace.resize(600, 300);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    auto *bar = pane->findChild<QTabBar *>();
    auto *fade = pane->findChild<QWidget *>(QStringLiteral("MyAdsTabContentFade"));
    QVERIFY(bar);
    QVERIFY(fade);
    QVERIFY(pane->setCurrentContentId(QStringLiteral("middle")));
    QTRY_VERIFY_WITH_TIMEOUT(!bar->property("tabColorTransitionActive").toBool(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(!fade->property("fadeActive").toBool(), 1000);

    QSignalSpy contentChanges(pane, &PaneWidget::currentContentChanged);
    const auto move = [bar](const QPoint &position) {
        QMouseEvent event(QEvent::MouseMove, position, bar->mapToGlobal(position),
                          Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bar, &event);
    };
    const QPoint press = bar->tabRect(1).center();
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, press);
    auto release = qScopeGuard([bar, press] {
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, press);
    });
    const int boundary = (bar->tabRect(1).center().x() + bar->tabRect(2).center().x()) / 2;
    move(QPoint(boundary + 1, press.y()));
    QCOMPARE(pane->contentIds(), QStringList({"left", "right", "middle"}));
    QCOMPARE(pane->currentContentId(), QStringLiteral("middle"));
    QVERIFY(!fade->property("fadeActive").toBool());
    QVERIFY(!bar->property("tabColorTransitionActive").toBool());
    QCOMPARE(contentChanges.count(), 0);
    // Give a wrongly started transition time to advance before checking again.
    QTest::qWait(30);
    QVERIFY(!fade->property("fadeActive").toBool());
    QVERIFY(!fade->isVisible());
    QVERIFY(!bar->property("tabColorTransitionActive").toBool());
    QCOMPARE(contentChanges.count(), 0);
}

void MyAdsTest::releasedTabSettlesIntoSlotAndPressInterrupts()
{
    DockTheme theme;
    WorkspaceWidget workspace(nullptr, theme);
    auto *pane = workspace.rootPane();
    QVERIFY(pane->addContent("left", "Left tab", new QLabel));
    QVERIFY(pane->addContent("middle", "Middle tab", new QLabel));
    QVERIFY(pane->addContent("right", "Right tab", new QLabel));
    workspace.resize(600, 300);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    auto *bar = pane->findChild<QTabBar *>();
    QVERIFY(bar);
    auto *animation = bar->findChild<QWidget *>(QStringLiteral("MyAdsTabReorderAnimation"));
    QVERIFY(animation);
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("idle"));

    bar->setCurrentIndex(1);
    const auto move = [bar](const QPoint &position) {
        QMouseEvent event(QEvent::MouseMove, position, bar->mapToGlobal(position),
                          Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bar, &event);
    };

    const QPoint press = bar->tabRect(1).center();
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, press);
    auto release = qScopeGuard([bar, press] {
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, press);
    });
    const QPoint drop = bar->tabRect(2).center() + QPoint(10, 0);
    move(drop);
    QCOMPARE(pane->contentIds(), QStringList({"left", "right", "middle"}));
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("dragging"));
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, drop);
    release.dismiss();
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("settling"));
    QVERIFY(animation->isVisible());
    QTRY_COMPARE_WITH_TIMEOUT(animation->property("reorderState").toString(),
                              QStringLiteral("idle"), 1000);
    QVERIFY(!animation->isVisible());
    QCOMPARE(pane->contentIds(), QStringList({"left", "right", "middle"}));

    // Reorder again, release, then press a tab while it is still settling:
    // the settle animation is interrupted at once and the overlay disappears.
    const int draggedIndex = bar->currentIndex();
    const QRect dragged = bar->tabRect(draggedIndex);
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, dragged.center());
    auto interruptRelease = qScopeGuard([bar, dragged] {
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, dragged.center());
    });
    move(dragged.center() - QPoint(dragged.width(), 0));
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("dragging"));
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier,
                        dragged.center() - QPoint(dragged.width(), 0));
    interruptRelease.dismiss();
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("settling"));
    const QPoint nextPress = bar->tabRect(0).center();
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, nextPress);
    auto finalRelease = qScopeGuard([bar, nextPress] {
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, nextPress);
    });
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("idle"));
    QVERIFY(!animation->isVisible());
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, nextPress);
    finalRelease.dismiss();
    QCOMPARE(animation->property("reorderState").toString(), QStringLiteral("idle"));
    QVERIFY(!animation->isVisible());
}

void MyAdsTest::cancelledTabDragReturnsToOriginalPosition_data()
{
    QTest::addColumn<bool>("reorderFirst");
    QTest::newRow("offset-only") << false;
    QTest::newRow("reordered-before-leaving") << true;
}

void MyAdsTest::cancelledTabDragReturnsToOriginalPosition()
{
    if (QGuiApplication::platformName() != QStringLiteral("offscreen"))
        QSKIP("Run by darkeye_myads_drag_tests with the offscreen drag backend.");
    QFETCH(bool, reorderFirst);
    PaneWidget pane(QStringLiteral("source"));
    auto *first = new QLabel(QStringLiteral("first page"));
    QVERIFY(pane.addContent("first", "First tab", first));
    QVERIFY(pane.addContent("second", "Second tab", new QLabel));
    QVERIFY(pane.addContent("third", "Third tab", new QLabel));
    QVERIFY(pane.setCurrentContentId("first"));
    pane.resize(600, 300);
    pane.show();
    QVERIFY(QTest::qWaitForWindowExposed(&pane));
    auto *bar = pane.findChild<QTabBar *>();
    QVERIFY(bar);
    const QStringList originalOrder = pane.contentIds();
    QWidget *closeButton = bar->tabButton(0, QTabBar::RightSide);
    QVERIFY(closeButton);
    const QRect originalButtonGeometry = closeButton->geometry();
    const QRect originalTab = bar->tabRect(0);
    const QPoint press = originalTab.center();
    const int overlap = bar->style()->pixelMetric(QStyle::PM_TabBarTabOverlap, nullptr, bar);
    QVERIFY(overlap >= 7);
    QVERIFY(originalTab.isValid());
    QVERIFY(closeButton->isVisible());
    QVERIFY(closeButton->geometry().center().x() > originalTab.left());
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, press);
    const auto releaseOnExit = qScopeGuard([bar] {
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, bar->tabRect(0).center());
    });
    const auto move = [bar](const QPoint &position) {
        QMouseEvent event(QEvent::MouseMove, position, bar->mapToGlobal(position),
                          Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bar, &event);
    };
    move(reorderFirst ? bar->tabRect(2).center() : press + QPoint(20, 0));
    if (reorderFirst) QVERIFY(pane.contentIds() != originalOrder);
    if (!reorderFirst) QCOMPARE(closeButton->geometry(), originalButtonGeometry);
    auto *animation = bar->findChild<QWidget *>(QStringLiteral("MyAdsTabReorderAnimation"));
    QVERIFY(animation && animation->isVisible());

    // Some offscreen drag backends return immediately. Cancel the drag via a
    // timer without depending on captured preview pixmaps.
    QTimer cancelTimer;
    cancelTimer.setSingleShot(true);
    connect(&cancelTimer, &QTimer::timeout, &pane, [] { QDrag::cancel(); });
    cancelTimer.start(10);
    QSignalSpy finished(&pane, &PaneWidget::dragFinished);
    move(QPoint(press.x(), bar->height() + 40));
    cancelTimer.stop();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!pane.findChild<QWidget *>(QStringLiteral("MyAdsDetachedTabPreview")));
    QCOMPARE(pane.contentIds(), originalOrder);
    QCOMPARE(pane.currentContentId(), QStringLiteral("first"));
    QCOMPARE(pane.contentWidget("first"), first);
    QCOMPARE(finished.count(), 1);
    QVERIFY(!animation->isVisible());
    QTRY_COMPARE(closeButton->geometry(), originalButtonGeometry);
    // A later ordinary click must still work after cancellation.
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, bar->tabRect(0).center());
    QTest::mouseClick(bar, Qt::LeftButton, Qt::NoModifier, bar->tabRect(1).center());
    QCOMPARE(pane.currentContentId(), QStringLiteral("second"));
}

void MyAdsTest::tabMenuClosesOnlyEligibleTabs()
{
    PaneWidget pane(QStringLiteral("test"));
    QVERIFY(!pane.createTabContextMenu(QStringLiteral("missing")));
    QVERIFY(pane.addContent(QStringLiteral("left"), QStringLiteral("Left"), new QLabel));
    QVERIFY(pane.addContent(QStringLiteral("anchor"), QStringLiteral("Anchor"), new QLabel));
    QVERIFY(pane.addContent(QStringLiteral("protected"), QStringLiteral("Protected"),
                            new QLabel, {}, false));
    QVERIFY(pane.addContent(QStringLiteral("right"), QStringLiteral("Right"), new QLabel));
    QVERIFY(pane.setCurrentContentId(QStringLiteral("left")));
    QSignalSpy emptied(&pane, &PaneWidget::paneEmpty);
    std::unique_ptr<QMenu> menu(pane.createTabContextMenu(QStringLiteral("anchor")));
    auto *closeRight = menu->findChild<QAction *>(QStringLiteral("closeTabsToRight"));
    QVERIFY(closeRight && closeRight->isEnabled());
    closeRight->trigger();
    QCOMPARE(pane.contentIds(), QStringList({QStringLiteral("left"), QStringLiteral("anchor"),
                                           QStringLiteral("protected")}));
    QCOMPARE(pane.currentContentId(), QStringLiteral("left"));
    menu.reset(pane.createTabContextMenu(QStringLiteral("anchor")));
    QVERIFY(!menu->findChild<QAction *>(QStringLiteral("closeTabsToRight"))->isEnabled());
    menu->findChild<QAction *>(QStringLiteral("closeOtherTabs"))->trigger();
    QCOMPARE(pane.contentIds(), QStringList({QStringLiteral("anchor"), QStringLiteral("protected")}));
    QCOMPARE(emptied.count(), 0);
    menu.reset(pane.createTabContextMenu(QStringLiteral("anchor")));
    QVERIFY(!menu->findChild<QAction *>(QStringLiteral("closeOtherTabs"))->isEnabled());
}

void MyAdsTest::tabMenuMovesLastTabToAnotherGroup()
{
    WorkspaceWidget workspace;
    PaneWidget *source = workspace.rootPane();
    auto *payload = new QLabel(QStringLiteral("kept"));
    QVERIFY(workspace.fillPane(source, {
        .contentId = QStringLiteral("payload"),
        .widget = payload,
        .title = QStringLiteral("Payload"),
        .closeable = false,
    }));
    std::unique_ptr<QMenu> menu(source->createTabContextMenu(QStringLiteral("payload")));
    auto *moveMenu = menu->findChild<QMenu *>(QStringLiteral("moveTabToGroup"));
    QVERIFY(moveMenu && !moveMenu->isEnabled());
    PaneWidget *target = workspace.split(source, Placement::Right);
    QVERIFY(workspace.fillPane(target, {
        .contentId = QStringLiteral("other"),
        .widget = new QLabel,
        .title = QStringLiteral("Other"),
    }));
    const QString targetId = target->paneId();
    QSignalSpy moved(&workspace, &WorkspaceWidget::contentMoved);
    menu.reset(source->createTabContextMenu(QStringLiteral("payload")));
    moveMenu = menu->findChild<QMenu *>(QStringLiteral("moveTabToGroup"));
    QVERIFY(moveMenu && moveMenu->isEnabled());
    QCOMPARE(moveMenu->actions().size(), 1);
    QCOMPARE(moveMenu->actions().first()->data().toString(), targetId);
    moveMenu->actions().first()->trigger();
    QCOMPARE(workspace.panes().size(), 1);
    QCOMPARE(workspace.activePane(), target);
    QCOMPARE(target->currentContentId(), QStringLiteral("payload"));
    QCOMPARE(target->contentWidget(QStringLiteral("payload")), payload);
    QVERIFY(!target->isContentCloseable(QStringLiteral("payload")));
    QCOMPARE(moved.count(), 1);
}

void MyAdsTest::pageCanVetoCloseButtonAndAllowRetry()
{
    WorkspaceWidget workspace;
    PaneWidget *pane = workspace.rootPane();
    auto *page = new CloseAwarePage;
    QVERIFY(pane->addContent(QStringLiteral("edit"), QStringLiteral("Edit"), page));
    QSignalSpy emptied(pane, &PaneWidget::paneEmpty);
    auto *tabs = pane->findChild<QTabBar *>();
    auto *button = qobject_cast<QToolButton *>(tabs->tabButton(0, QTabBar::RightSide));
    QVERIFY(button);
    button->click();
    QCOMPARE(page->requests, 1);
    QCOMPARE(pane->contentWidget(QStringLiteral("edit")), page);
    QCOMPARE(pane->currentContentId(), QStringLiteral("edit"));
    QCOMPARE(emptied.count(), 0);
    page->allowClose = true;
    button->click();
    QCOMPARE(page->requests, 2);
    QCOMPARE(pane->contentCount(), 0);
    QCOMPARE(emptied.count(), 1);

    auto *protectedPage = new CloseAwarePage;
    protectedPage->allowClose = true;
    QVERIFY(pane->addContent(QStringLiteral("protected"), QStringLiteral("Protected"),
                             protectedPage, {}, false));
    QVERIFY(!pane->removeContent(QStringLiteral("protected")));
    QCOMPARE(protectedPage->requests, 0);
    QVERIFY(!pane->removeContent(QStringLiteral("missing")));
}

void MyAdsTest::closedPagesAreDeletedAfterTheCurrentEvent()
{
    PaneWidget pane("test");
    QPointer<CloseAwarePage> page = new CloseAwarePage;
    page->setAttribute(Qt::WA_DeleteOnClose);
    QVERIFY(pane.addContent("edit", "Edit", page));
    QVERIFY(!pane.removeContent("edit"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(page);
    page->allowClose = true;
    QVERIFY(pane.removeContent("edit"));
    QVERIFY(page); // No synchronous destruction in the button's event handler.
    QCOMPARE(pane.contentCount(), 0);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(page.isNull());
}

void MyAdsTest::paneUsesPageAndContentColors()
{
    WorkspaceWidget workspace;
    workspace.setObjectName(QStringLiteral("mainWorkspace"));
    workspace.resize(400, 300);
    auto *pane = workspace.rootPane();
    workspace.show();
    QCoreApplication::processEvents();

    auto *bar = pane->findChild<QTabBar *>();
    QVERIFY(bar);
    const int tabBarEnd = bar->mapTo(pane, QPoint(0, DockTabBarHeight)).y();
    QCOMPARE(pane->contentRect().top() - tabBarEnd, DockGap);

    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        const auto tokens = darkeye::ThemeService::tokens(theme);
        const auto dockTheme = dockThemeFromTokens(tokens);
        workspace.applyTheme(dockTheme);
        const QColor pageColor(tokens.pageBackground);
        const QColor contentColor(tokens.background);
        QVERIFY(pageColor != contentColor);
        // Theme adapter and workspace keep the page (tab strip) and content
        // colours distinct; pane geometry leaves the tab gap between them.
        QCOMPARE(workspace.theme().background, contentColor);
        QCOMPARE(workspace.theme().tabBarBackground, pageColor);
        QCOMPARE(workspace.theme().primary, QColor(tokens.primary));
        QCOMPARE(workspace.theme().border, QColor(tokens.borderDivider));
        QVERIFY(dockTheme.splitterLine().isValid());

        QVERIFY(workspace.fillPane(pane, {.contentId = "page", .widget = new QWidget}));
        QCOMPARE(pane->contentCount(), 1);
        QVERIFY(bar->isVisible());
        QVERIFY(!bar->tabRect(0).isEmpty());
        QVERIFY(pane->contentRect().contains(pane->contentWidget("page")->geometry().center()));
        QVERIFY(pane->contentRect().top() > bar->mapTo(pane, bar->tabRect(0).bottomLeft()).y());

        QVERIFY(pane->removeContent("page"));
        QCOMPARE(workspace.panes(), QList<PaneWidget *>{pane});
        QCOMPARE(pane->contentCount(), 0);
        QVERIFY(!bar->isVisible() || bar->count() == 0);
    }
}

void MyAdsTest::retainedPagesSurviveClosingTheirPane()
{
    WorkspaceWidget workspace;
    PaneWidget *left = workspace.rootPane();
    PaneWidget *right = workspace.split(left, Placement::Right);
    QVERIFY(left->addContent("anchor", "Anchor", new QLabel));
    QPointer<PaneWidget> oldRight(right);
    auto retained = std::make_unique<QLabel>(QStringLiteral("reusable"));
    const ContentConfig config{
        .contentId = "retained",
        .widget = retained.get(),
        .closePolicy = ClosePolicy::KeepAlive,
    };
    QVERIFY(workspace.fillPane(left, config));
    QVERIFY(workspace.moveContent(left->paneId(), "retained", right->paneId(), DropZone::Center));
    QCOMPARE(right->contentClosePolicy("retained"), ClosePolicy::KeepAlive);
    QVERIFY(right->removeContent("retained"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(oldRight.isNull());
    QVERIFY(!retained->parentWidget());
    QVERIFY(retained->isHidden());
    QVERIFY(workspace.fillPane(left, config));
    QCOMPARE(left->contentWidget("retained"), retained.get());
    QVERIFY(left->removeContent("retained"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!retained->parentWidget());
}

void MyAdsTest::bulkCloseStopsOnVeto_data()
{
    QTest::addColumn<QString>("actionName");
    QTest::newRow("other") << QStringLiteral("closeOtherTabs");
    QTest::newRow("right") << QStringLiteral("closeTabsToRight");
}

void MyAdsTest::bulkCloseStopsOnVeto()
{
    QFETCH(QString, actionName);
    PaneWidget pane(QStringLiteral("test"));
    QVERIFY(pane.addContent(QStringLiteral("anchor"), QStringLiteral("Anchor"), new QLabel));
    auto *saved = new CloseAwarePage;
    saved->allowClose = true;
    auto *cancelled = new CloseAwarePage;
    auto *later = new CloseAwarePage;
    later->allowClose = true;
    QVERIFY(pane.addContent(QStringLiteral("saved"), QStringLiteral("Saved"), saved));
    QVERIFY(pane.addContent(QStringLiteral("cancelled"), QStringLiteral("Cancelled"), cancelled));
    QVERIFY(pane.addContent(QStringLiteral("later"), QStringLiteral("Later"), later));
    QVERIFY(pane.setCurrentContentId(QStringLiteral("cancelled")));
    std::unique_ptr<QMenu> menu(pane.createTabContextMenu(QStringLiteral("anchor")));
    menu->findChild<QAction *>(actionName)->trigger();
    QCOMPARE(saved->requests, 1);
    QCOMPARE(cancelled->requests, 1);
    QCOMPARE(later->requests, 0);
    QCOMPARE(pane.contentIds(), QStringList({QStringLiteral("anchor"),
        QStringLiteral("cancelled"), QStringLiteral("later")}));
    QCOMPARE(pane.currentContentId(), QStringLiteral("cancelled"));
    cancelled->allowClose = true;
    menu.reset(pane.createTabContextMenu(QStringLiteral("anchor")));
    menu->findChild<QAction *>(actionName)->trigger();
    QCOMPARE(pane.contentIds(), QStringList({QStringLiteral("anchor")}));
}

void MyAdsTest::closeRequestRejectsReentryAndRevalidatesOwnership()
{
    WorkspaceWidget workspace;
    PaneWidget *source = workspace.rootPane();
    PaneWidget *target = workspace.split(source, Placement::Right);
    // Keep the source alive even after its edit tab is moved.
    QVERIFY(source->addContent(QStringLiteral("anchor"), QStringLiteral("Anchor"), new QLabel));
    auto *page = new CloseAwarePage;
    page->allowClose = true;
    QVERIFY(source->addContent(QStringLiteral("edit"), QStringLiteral("Edit"), page));
    page->onRequest = [&] {
        QVERIFY(!source->removeContent(QStringLiteral("edit")));
        QVERIFY(workspace.moveContent(source->paneId(), QStringLiteral("edit"),
                                      target->paneId(), DropZone::Center));
        QVERIFY(!target->removeContent(QStringLiteral("edit")));
    };
    QVERIFY(!source->removeContent(QStringLiteral("edit")));
    QCOMPARE(page->requests, 1);
    QCOMPARE(target->contentWidget(QStringLiteral("edit")), page);
    // Moving and rebuilding retain the page's close behavior without asking again.
    PaneWidget *bottom = workspace.split(target, Placement::Bottom);
    QVERIFY(bottom);
    QCOMPARE(page->requests, 1);
    page->onRequest = {};
    page->allowClose = false;
    QVERIFY(!target->removeContent(QStringLiteral("edit")));
    QCOMPARE(page->requests, 2);
    page->allowClose = true;
    QVERIFY(target->removeContent(QStringLiteral("edit")));
}

void MyAdsTest::workspacePreservesContentWhileSplitting()
{
    WorkspaceWidget workspace;
    PaneWidget *root = workspace.rootPane();
    QPointer<PaneWidget> rootGuard(root);
    const ContentConfig first{
        .contentId = QStringLiteral("list"),
        .widget = new QLabel(QStringLiteral("A")),
        .title = QStringLiteral("列表"),
        .closeable = false,
    };
    QVERIFY(workspace.fillPane(root, first));
    QWidget *originalWidget = root->contentWidget(QStringLiteral("list"));
    PaneWidget *right = workspace.split(root, Placement::Right, 35);
    QVERIFY(right);
    QCOMPARE(workspace.pane(QStringLiteral("pane_1")), root);
    QCOMPARE(workspace.findPaneByContentId(QStringLiteral("list"))->contentWidget(
                 QStringLiteral("list")), originalWidget);
    QCOMPARE(workspace.layoutTree().root()->sizes, QList<int>({650, 350}));
    workspace.show();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QVERIFY(rootGuard);
    QCOMPARE(rootGuard->contentCount(), 1);
    QVERIFY(rootGuard->isVisible());

    PaneWidget *bottom = workspace.split(rootGuard, Placement::Bottom);
    QVERIFY(bottom);
    const ContentConfig second{
        .contentId = QStringLiteral("search"),
        .widget = new QLabel(QStringLiteral("B")),
        .title = QStringLiteral("搜索结果"),
    };
    QVERIFY(workspace.fillPane(rootGuard, second));
    QCoreApplication::processEvents();
    QCOMPARE(rootGuard->contentCount(), 2);
    QTabBar *tabBar = rootGuard->findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    QVERIFY(tabBar);
    QVERIFY(tabBar->isVisible());
    QCOMPARE(tabBar->height(), DockTabBarHeight + DockGap);
    QCOMPARE(tabBar->tabRect(0).height(), DockTabBarHeight);
}

void MyAdsTest::workspaceBatchesProgrammaticSplits()
{
    WorkspaceWidget workspace;
    QSignalSpy layoutChanges(&workspace, &WorkspaceWidget::layoutChanged);
    PaneWidget *root = workspace.rootPane();

    workspace.beginLayoutUpdate();
    PaneWidget *basic = workspace.split(root, Placement::Right, 70);
    PaneWidget *tag = workspace.split(basic, Placement::Right, 25);
    PaneWidget *text = workspace.split(basic, Placement::Bottom, 42);
    PaneWidget *fanart = workspace.split(tag, Placement::Bottom, 20);
    PaneWidget *force = workspace.split(tag, Placement::Right, 50);
    PaneWidget *actress = workspace.split(root, Placement::Bottom, 50);
    PaneWidget *editor = workspace.split(force, Placement::Bottom, 40);

    QVERIFY(basic);
    QVERIFY(tag);
    QVERIFY(text);
    QVERIFY(fanart);
    QVERIFY(force);
    QVERIFY(actress);
    QVERIFY(editor);
    QCOMPARE(layoutChanges.size(), 0);

    workspace.endLayoutUpdate();
    QCOMPARE(layoutChanges.size(), 1);
    QCOMPARE(workspace.panes().size(), 8);
    QCOMPARE(workspace.pane(root->paneId()), root);
    QCOMPARE(workspace.pane(editor->paneId()), editor);
}

void MyAdsTest::workspaceMovesTabsAcrossPanes()
{
    WorkspaceWidget workspace;
    PaneWidget *left = workspace.rootPane();
    const ContentConfig first{.contentId = QStringLiteral("one"), .widget = new QLabel(QStringLiteral("one"))};
    const ContentConfig second{.contentId = QStringLiteral("two"), .widget = new QLabel(QStringLiteral("two"))};
    QVERIFY(workspace.fillPane(left, first));
    QVERIFY(workspace.fillPane(left, second));
    PaneWidget *right = workspace.split(left, Placement::Right);
    QCOMPARE(workspace.layoutTree().root()->sizes, QList<int>({500, 500}));
    const ContentConfig third{.contentId = QStringLiteral("three"), .widget = new QLabel(QStringLiteral("three"))};
    QVERIFY(workspace.fillPane(right, third));
    QVERIFY(workspace.moveContent(QStringLiteral("pane_1"), QStringLiteral("one"),
                                  right->paneId(), DropZone::Center));
    QCOMPARE(workspace.pane(right->paneId())->contentIds(),
             QStringList({QStringLiteral("three"), QStringLiteral("one")}));
    QVERIFY(workspace.moveContent(QStringLiteral("pane_1"), QStringLiteral("two"),
                                  right->paneId(), DropZone::RootBottom));
    QVERIFY(!workspace.pane(QStringLiteral("pane_1")));
    QCOMPARE(workspace.layoutTree().paneIds().size(), 2);
    QVERIFY(workspace.findPaneByContentId(QStringLiteral("two")));
}

void MyAdsTest::workspaceSavesAndRestoresContent()
{
    QTemporaryDir directory;
    WorkspaceWidget source;
    PaneWidget *root = source.rootPane();
    const ContentConfig list{
        .contentId = QStringLiteral("movie_list"),
        .widget = new QLabel(QStringLiteral("list")),
        .title = QStringLiteral("影片列表"),
        .closeable = false,
    };
    QVERIFY(source.fillPane(root, list));
    PaneWidget *detailPane = source.split(root, Placement::Right, 30);
    detailPane->setIconOnly(true);
    const ContentConfig detail{
        .contentId = QStringLiteral("movie_detail"),
        .widget = new QLabel(QStringLiteral("detail")),
        .title = QStringLiteral("影片详情"),
    };
    QVERIFY(source.fillPane(detailPane, detail));
    const ContentConfig auxiliary{
        .contentId = QStringLiteral("detail_aux"),
        .widget = new QLabel(QStringLiteral("auxiliary")),
        .title = QStringLiteral("附加资料"),
    };
    QVERIFY(source.fillPane(detailPane, auxiliary));
    QVERIFY(detailPane->setCurrentContentId(QStringLiteral("movie_detail")));
    const QString path = directory.filePath(QStringLiteral("workspace.json"));
    QString error;
    QVERIFY2(source.saveLayout(path,
        [](const PaneWidget *pane, const QString &id) {
            return QJsonObject{{QStringLiteral("content_id"), id},
                               {QStringLiteral("title"), pane->contentTitle(id)},
                               {QStringLiteral("closeable"), pane->isContentCloseable(id)}};
        }, {}, &error), qPrintable(error));

    WorkspaceWidget restored;
    QVERIFY2(restored.loadLayout(path,
        [](const QJsonObject &value) -> std::optional<ContentConfig> {
            const QString id = value.value(QStringLiteral("content_id")).toString();
            return ContentConfig{
                .contentId = id,
                .widget = new QLabel(id),
                .title = value.value(QStringLiteral("title")).toString(),
                .closeable = value.value(QStringLiteral("closeable")).toBool(true),
            };
        }, &error), qPrintable(error));
    QCOMPARE(restored.layoutTree().paneIds(), source.layoutTree().paneIds());
    QVERIFY(restored.findPaneByContentId(QStringLiteral("movie_list")));
    PaneWidget *restoredDetail = restored.findPaneByContentId(QStringLiteral("movie_detail"));
    QVERIFY(restoredDetail);
    QVERIFY(restoredDetail->iconOnly());
    QCOMPARE(restoredDetail->contentIds(), QStringList({QStringLiteral("movie_detail"),
                                                        QStringLiteral("detail_aux")}));
    QCOMPARE(restoredDetail->currentContentId(), QStringLiteral("movie_detail"));
}

void MyAdsTest::sidebarsToggleAndCollapseOnFocusLoss()
{
    WorkspaceWidget workspace;
    workspace.resize(1000, 500);
    auto *center = workspace.rootPane();
    auto *left = workspace.sidebarPane(SidebarSide::Left);
    auto *right = workspace.sidebarPane(SidebarSide::Right);
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Left));
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Right));
    QCOMPARE(left->contentCount(), 0);
    QCOMPARE(right->contentCount(), 0);

    auto *editor = new QLineEdit;
    QVERIFY(workspace.fillPane(left, {.contentId = "editor", .widget = editor}));
    workspace.show();
    setActiveTestWindow(workspace);
    QTRY_VERIFY(workspace.isActiveWindow());

    workspace.toggleSidebar(SidebarSide::Left);
    QVERIFY(left->isVisible());
    QCOMPARE(workspace.activePane(), left);
    center->focusTabBar();
    QCoreApplication::processEvents();
    QVERIFY(left->isVisible());
    workspace.toggleSidebar(SidebarSide::Right);
    QVERIFY(right->isVisible());
    QTRY_VERIFY(left->mapTo(&workspace, QPoint(left->width(), 0)).x() <=
                center->mapTo(&workspace, QPoint()).x());
    QTRY_VERIFY(center->mapTo(&workspace, QPoint(center->width(), 0)).x() <=
                right->mapTo(&workspace, QPoint()).x());
    workspace.toggleSidebar(SidebarSide::Right);
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Right));

    editor->setFocus();
    QTRY_VERIFY(editor->hasFocus());
    workspace.setSidebarAutoCollapse(SidebarSide::Left, true);
    left->focusTabBar();
    QCoreApplication::processEvents();
    QVERIFY(left->isVisible());
    center->focusTabBar();
    QTRY_VERIFY(!workspace.isSidebarOpen(SidebarSide::Left));
    QCOMPARE(workspace.activePane(), center);

    workspace.toggleSidebar(SidebarSide::Left);
    QVERIFY(left->isVisible());
    QCOMPARE(left->contentWidget(QStringLiteral("editor")), editor);
    editor->setFocus();
    QTRY_VERIFY(editor->hasFocus());

    workspace.toggleSidebar(SidebarSide::Right);
    auto *rightTabs = right->findChild<QTabBar *>();
    QVERIFY(rightTabs);
    QTRY_VERIFY(!workspace.isSidebarOpen(SidebarSide::Left));
    QVERIFY(workspace.isSidebarOpen(SidebarSide::Right));
    QCOMPARE(workspace.activePane(), right);
    QVERIFY(rightTabs->hasFocus());

    center->focusTabBar();
    QCoreApplication::processEvents();
    QVERIFY(workspace.isSidebarOpen(SidebarSide::Right));

    workspace.toggleSidebar(SidebarSide::Right);
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Right));
    QCOMPARE(workspace.activePane(), center);
    QCOMPARE(QApplication::focusWidget(), center->findChild<QTabBar *>());
}

void MyAdsTest::sidebarToggleAnimatesWidth()
{
    WorkspaceWidget workspace;
    workspace.resize(1000, 500);
    workspace.show();
    setActiveTestWindow(workspace);
    QTRY_VERIFY(workspace.isActiveWindow());
    auto *splitter = workspace.findChild<QSplitter *>(QStringLiteral("MyAdsSidebarSplitter"));
    auto *leftHost = workspace.findChild<QWidget *>(QStringLiteral("MyAdsLeftSidebar"));
    QVERIFY(splitter && leftHost);
    const auto widthRatio = [splitter](int index) {
        const auto sizes = splitter->sizes();
        return double(sizes.at(index)) / (sizes.at(0) + sizes.at(1) + sizes.at(2));
    };
    QCOMPARE(splitter->sizes().first(), 0);
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Left));

    // Opening reports the logical state immediately while the width slides in.
    workspace.setSidebarOpen(SidebarSide::Left, true);
    QVERIFY(workspace.isSidebarOpen(SidebarSide::Left));
    QVERIFY(!leftHost->isHidden());
    QVERIFY(widthRatio(0) < 0.05);
    QTRY_VERIFY(widthRatio(0) > 0.0 && widthRatio(0) < 0.215);
    QTRY_VERIFY(qAbs(widthRatio(0) - 0.22) < 0.01);

    // Closing keeps the host alive until the width has collapsed, then hides it.
    const int openWidth = splitter->sizes().first();
    workspace.setSidebarOpen(SidebarSide::Left, false);
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Left));
    QVERIFY(!leftHost->isHidden());
    QTRY_VERIFY(splitter->sizes().first() > 0 && splitter->sizes().first() < openWidth);
    QTRY_VERIFY(leftHost->isHidden());
    QTRY_COMPARE(splitter->sizes().first(), 0);

    // Reversing mid-animation continues from the current width.
    workspace.setSidebarOpen(SidebarSide::Left, true);
    QTRY_VERIFY(splitter->sizes().first() > 0);
    workspace.setSidebarOpen(SidebarSide::Left, false);
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Left));
    QTRY_VERIFY(leftHost->isHidden());
    QTRY_COMPARE(splitter->sizes().first(), 0);

    // Right sidebar animates symmetrically.
    workspace.setSidebarOpen(SidebarSide::Right, true);
    QVERIFY(workspace.isSidebarOpen(SidebarSide::Right));
    QTRY_VERIFY(widthRatio(2) > 0.0 && widthRatio(2) < 0.215);
    QTRY_VERIFY(qAbs(widthRatio(2) - 0.22) < 0.01);
    workspace.setSidebarOpen(SidebarSide::Right, false);
    QTRY_COMPARE(splitter->sizes().constLast(), 0);
}

void MyAdsTest::sidebarTabsSurviveLayoutRestore_data()
{
    QTest::addColumn<bool>("legacyPaneIds");
    QTest::newRow("sidebar-trees") << false;
    QTest::newRow("legacy-pane-ids") << true;
}

void MyAdsTest::sidebarTabsSurviveLayoutRestore()
{
    QFETCH(bool, legacyPaneIds);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("layout.json"));
    WorkspaceWidget workspace;
    auto *root = workspace.rootPane();
    auto *right = workspace.sidebarPane(SidebarSide::Right);
    const auto id = QStringLiteral("sidebar-tab");
    auto *widget = new QLabel;
    QVERIFY(workspace.fillPane(root, {.contentId = id, .widget = widget}));
    QVERIFY(workspace.moveContent(root->paneId(), id, right->paneId(), DropZone::Center));
    QCOMPARE(right->contentWidget(id), widget);
    QCOMPARE(workspace.layoutTree().paneIds(), QList<QString>{root->paneId()});
    workspace.toggleSidebar(SidebarSide::Right);
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Right));
    QVERIFY(workspace.saveLayout(path, [](const PaneWidget *, const QString &contentId) {
        return QJsonObject{{QStringLiteral("content_id"), contentId}};
    }));

    auto saved = loadLayoutFile(path);
    auto sidebars = saved.value(QStringLiteral("sidebars")).toObject();
    QVERIFY(sidebars.value(QStringLiteral("left")).isObject());
    QVERIFY(sidebars.value(QStringLiteral("right")).isObject());
    if (legacyPaneIds) {
        sidebars.insert(QStringLiteral("left"), workspace.sidebarPane(SidebarSide::Left)->paneId());
        sidebars.insert(QStringLiteral("right"), right->paneId());
        saved.insert(QStringLiteral("sidebars"), sidebars);
        QVERIFY(saveLayoutAtomic(path, saved));
    }

    QVERIFY(workspace.loadLayout(path, [widget](const QJsonObject &descriptor) {
        return ContentConfig{
            .contentId = descriptor.value(QStringLiteral("content_id")).toString(),
            .widget = widget,
        };
    }));
    right = workspace.sidebarPane(SidebarSide::Right);
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Right));
    QCOMPARE(workspace.findPaneByContentId(id), right);
    QCOMPARE(right->contentWidget(id), widget);

    workspace.toggleSidebar(SidebarSide::Right);
    root = workspace.rootPane();
    QVERIFY(workspace.moveContent(right->paneId(), id, root->paneId(), DropZone::Center));
    QCOMPARE(root->contentWidget(id), widget);
    QCOMPARE(workspace.sidebarPane(SidebarSide::Right), right);
    QCOMPARE(right->contentCount(), 0);
}

void MyAdsTest::sidebarWidthsAreRestoredAsRatios()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("layout.json"));
    WorkspaceWidget workspace;
    workspace.resize(1000, 500);
    workspace.show();
    workspace.toggleSidebar(SidebarSide::Left);
    workspace.toggleSidebar(SidebarSide::Right);
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    QCoreApplication::processEvents();
    auto *splitter = workspace.findChild<QSplitter *>(QStringLiteral("MyAdsSidebarSplitter"));
    QVERIFY(splitter);
    const auto widthRatio = [splitter](int index) {
        const auto sizes = splitter->sizes();
        return double(sizes.at(index)) / (sizes.at(0) + sizes.at(1) + sizes.at(2));
    };
    QTRY_VERIFY(qAbs(widthRatio(0) - 0.22) < 0.01);
    QTRY_VERIFY(qAbs(widthRatio(2) - 0.22) < 0.01);

    auto *handle = splitter->handle(1);
    const QPoint start = handle->rect().center();
    const QPoint globalStart = handle->mapToGlobal(start);
    QMouseEvent press(QEvent::MouseButtonPress, start, globalStart,
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(handle, &press);
    QMouseEvent move(QEvent::MouseMove, start + QPoint(100, 0), globalStart + QPoint(100, 0),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(handle, &move);
    const double savedRatio = widthRatio(0);
    QVERIFY2(savedRatio > 0.28, qPrintable(QString::number(savedRatio)));
    QMouseEvent release(QEvent::MouseButtonRelease, handle->rect().center(),
                        globalStart + QPoint(100, 0), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(handle, &release);
    workspace.toggleSidebar(SidebarSide::Left);
    workspace.resize(1400, 500);
    workspace.toggleSidebar(SidebarSide::Left);
    QTRY_VERIFY(qAbs(widthRatio(0) - savedRatio) < 0.01);
    QTRY_VERIFY(qAbs(widthRatio(2) - 0.22) < 0.01);

    QVERIFY(workspace.saveLayout(path));
    WorkspaceWidget restored;
    QVERIFY(restored.loadLayout(path));
    restored.resize(900, 500);
    restored.show();
    restored.toggleSidebar(SidebarSide::Left);
    auto *restoredLeft = restored.sidebarPane(SidebarSide::Left);
    QTRY_VERIFY(qAbs(double(restoredLeft->width()) / (restored.width() - splitter->handleWidth())
                     - savedRatio) < 0.01);
}

void MyAdsTest::sidebarSplitsVertically_data()
{
    QTest::addColumn<bool>("left");
    QTest::newRow("left-top") << true;
    QTest::newRow("right-bottom") << false;
}

void MyAdsTest::sidebarSplitsVertically()
{
    QFETCH(bool, left);
    const auto side = left ? SidebarSide::Left : SidebarSide::Right;
    const QString residentId = QStringLiteral("resident");
    const QString movingId = QStringLiteral("moving");
    WorkspaceWidget workspace;
    workspace.resize(1000, 600);
    workspace.show();
    setActiveTestWindow(workspace);
    QTRY_VERIFY(workspace.isActiveWindow());
    workspace.toggleSidebar(side);
    auto *sidebar = workspace.sidebarPane(side);
    auto *center = workspace.rootPane();
    auto *editor = new QLineEdit;
    QVERIFY(workspace.fillPane(sidebar, {.contentId = residentId, .widget = editor}));
    QVERIFY(workspace.fillPane(center, {.contentId = movingId, .widget = new QLabel}));
    QVERIFY(!workspace.split(sidebar, Placement::Left));
    QVERIFY(!workspace.split(sidebar, Placement::Right));
    for (const auto zone : {DropZone::Left, DropZone::Right, DropZone::RootLeft, DropZone::RootRight})
        QVERIFY(!workspace.moveContent(center->paneId(), movingId, sidebar->paneId(), zone));
    QCOMPARE(workspace.findPaneByContentId(movingId), center);

    const auto body = sidebar->contentRect();
    const QPoint dropPosition(body.center().x(),
                              left ? body.top() + body.height() / 8 : body.bottom() - body.height() / 8);
    QMimeData mime;
    mime.setData(MyAdsTabMimeType, QJsonDocument(QJsonObject{
        {"pane_id", center->paneId()}, {"content_id", movingId}}).toJson());
    QDragEnterEvent enter(QPointF(dropPosition), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(sidebar, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(dropPosition, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(sidebar, &drop);
    QVERIFY(drop.isAccepted());
    auto *moved = workspace.findPaneByContentId(movingId);
    QVERIFY(moved && moved != sidebar && workspace.isSidebar(moved));
    QCOMPARE(workspace.panes(), QList<PaneWidget *>{center});
    QCOMPARE(workspace.sidebarPane(side), left ? moved : sidebar);
    auto *splitter = qobject_cast<QSplitter *>(moved->parentWidget());
    QVERIFY(splitter);
    QCOMPARE(splitter->orientation(), Qt::Vertical);
    QCOMPARE(splitter->widget(left ? 0 : 1), moved);
    QTRY_COMPARE(moved->width(), sidebar->width());

    workspace.setSidebarAutoCollapse(side, true);
    editor->setFocus();
    QTRY_VERIFY(editor->hasFocus());
    QCoreApplication::processEvents();
    QVERIFY(workspace.isSidebarOpen(side));
    center->focusTabBar();
    QTRY_VERIFY(!workspace.isSidebarOpen(side));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("layout.json"));
    QVERIFY(workspace.saveLayout(path, [](const PaneWidget *, const QString &id) {
        return QJsonObject{{QStringLiteral("content_id"), id}};
    }));
    QVERIFY(workspace.loadLayout(path, [](const QJsonObject &descriptor) {
        return ContentConfig{
            .contentId = descriptor.value(QStringLiteral("content_id")).toString(),
            .widget = new QLabel,
        };
    }));
    QVERIFY(!workspace.isSidebarOpen(side));
    workspace.toggleSidebar(side);
    sidebar = workspace.findPaneByContentId(residentId);
    moved = workspace.findPaneByContentId(movingId);
    QVERIFY(sidebar && moved && sidebar != moved);
    QCOMPARE(workspace.sidebarPane(side), left ? moved : sidebar);
    QVERIFY(moved->removeContent(movingId));
    QCOMPARE(workspace.sidebarPane(side), sidebar);
    QCoreApplication::processEvents();
    QVERIFY(workspace.isSidebarOpen(side));
}

void MyAdsTest::unsupportedLayoutDoesNotDestroyWorkspace_data()
{
    QTest::addColumn<QJsonObject>("document");
    LayoutTree tree;
    tree.addPaneToRoot(QStringLiteral("one"));
    auto layout = tree.toJson();
    const auto versionKey = QStringLiteral("schema_version");
    const auto layoutKey = QStringLiteral("layout");
    QTest::newRow("unknown-version") << QJsonObject{{versionKey, 999}, {layoutKey, layout}};
    QTest::newRow("missing-version") << QJsonObject{{layoutKey, layout}};
    layout.insert(versionKey, LayoutTree::SchemaVersion);
    QTest::newRow("bare-tree") << layout;
    layout.remove(versionKey);
    layout.remove(QStringLiteral("size_ratios"));
    layout.insert(QStringLiteral("sizes"), QJsonArray{100});
    QTest::newRow("legacy-sizes") << QJsonObject{{versionKey, LayoutTree::SchemaVersion}, {layoutKey, layout}};
}

void MyAdsTest::unsupportedLayoutDoesNotDestroyWorkspace()
{
    QFETCH(QJsonObject, document);
    QTemporaryDir directory;
    WorkspaceWidget workspace;
    const ContentConfig content{.contentId = QStringLiteral("keep"), .widget = new QLabel(QStringLiteral("keep"))};
    QVERIFY(workspace.fillPane(workspace.rootPane(), content));
    const QString path = directory.filePath(QStringLiteral("unsupported.json"));
    QString error;
    QVERIFY(saveLayoutAtomic(path, document, &error));
    QVERIFY(!workspace.loadLayout(path, {}, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(workspace.findPaneByContentId(QStringLiteral("keep")));
}

void MyAdsTest::invalidLayoutDoesNotDestroyWorkspace()
{
    QTemporaryDir directory;
    WorkspaceWidget workspace;
    const ContentConfig content{.contentId = QStringLiteral("keep"), .widget = new QLabel(QStringLiteral("keep"))};
    QVERIFY(workspace.fillPane(workspace.rootPane(), content));
    const QString path = directory.filePath(QStringLiteral("invalid.json"));
    QString error;
    QVERIFY(saveLayoutAtomic(path,
        QJsonObject{{QStringLiteral("schema_version"), 1},
                    {QStringLiteral("layout"), QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("pane")},
                        {QStringLiteral("pane_id"), QStringLiteral("not_a_root")}}}}, &error));
    QVERIFY(!workspace.loadLayout(path, {}, &error));
    QVERIFY(workspace.findPaneByContentId(QStringLiteral("keep")));
}

void MyAdsTest::factoryFailurePreservesWorkspace_data()
{
    QTest::addColumn<int>("failureKind");
    QTest::newRow("exception") << 0;
    QTest::newRow("non-standard-exception") << 1;
    QTest::newRow("duplicate-widget") << 2;
    QTest::newRow("insertion-failure") << 3;
}

void MyAdsTest::factoryFailurePreservesWorkspace()
{
    QFETCH(int, failureKind);
    QTemporaryDir directory;
    WorkspaceWidget source;
    const ContentConfig content{.contentId = QStringLiteral("saved"), .widget = new QLabel(QStringLiteral("saved"))};
    QVERIFY(source.fillPane(source.rootPane(), content));
    QVERIFY(source.fillPane(source.rootPane(), {.contentId = "second", .widget = new QLabel}));
    QVERIFY(source.fillPane(source.rootPane(), {.contentId = "third", .widget = new QLabel}));
    const QString path = directory.filePath(QStringLiteral("factory.json"));
    QString error;
    QVERIFY(source.saveLayout(path, [](const PaneWidget *, const QString &id) {
        return QJsonObject{{QStringLiteral("content_id"), id}};
    }, {}, &error));

    WorkspaceWidget restored;
    auto *left = restored.rootPane();
    auto *right = restored.split(left, Placement::Right, 30);
    QPointer<QWidget> original = new QLabel("keep");
    QVERIFY(restored.fillPane(left, {.contentId = "keep", .widget = original}));
    QVERIFY(restored.fillPane(left, {.contentId = "other", .widget = new QLabel}));
    QVERIFY(left->setCurrentContentId("keep"));
    right->setIconOnly(true);
    restored.setActivePane(right);
    const QJsonObject originalTree = restored.layoutTree().toJson();
    const QStringList originalOrder = left->contentIds();
    QSignalSpy changes(&restored, &WorkspaceWidget::layoutChanged);
    QWidget externalOwner;
    QPointer<QWidget> preparedPage;
    int calls = 0;
    bool originalUntouched = true;
    QVERIFY(!restored.loadLayout(path,
        [&](const QJsonObject &) -> std::optional<ContentConfig> {
            ++calls;
            originalUntouched = originalUntouched && restored.rootPane() == left &&
                left->contentIds() == originalOrder && left->contentWidget("keep") == original;
            if (calls == 1) {
                preparedPage = new QLabel("temporary", failureKind == 3 ? &externalOwner : nullptr);
                return ContentConfig{.contentId = "new", .widget = preparedPage};
            }
            if (calls == 2) return ContentConfig{.contentId = "reused", .widget = original};
            if (failureKind == 1) throw 42;
            if (failureKind == 2) return ContentConfig{.contentId = "duplicate", .widget = original};
            if (failureKind == 3) return ContentConfig{.contentId = " ", .widget = new QLabel};
            throw std::runtime_error("factory failed");
        }, &error));
    QCOMPARE(calls, 3);
    QVERIFY(originalUntouched);
    QVERIFY(!error.isEmpty());
    if (failureKind == 0) QCOMPARE(error, QStringLiteral("factory failed"));
    QCOMPARE(restored.layoutTree().toJson(), originalTree);
    QCOMPARE(restored.rootPane(), left);
    QCOMPARE(left->contentIds(), originalOrder);
    QCOMPARE(left->currentContentId(), QStringLiteral("keep"));
    QCOMPARE(left->contentWidget("keep"), original.data());
    QCOMPARE(restored.activePane(), right);
    QVERIFY(right->iconOnly());
    QCOMPARE(changes.count(), 0);
    if (failureKind == 3) {
        QVERIFY(preparedPage);
        QCOMPARE(preparedPage->parentWidget(), &externalOwner);
    } else {
        QVERIFY(preparedPage.isNull());
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(original);
    QCOMPARE(left->contentWidget("keep"), original.data());
}

void MyAdsTest::restoredWorkspaceReusesPagesAndKeepsCallbacks()
{
    QTemporaryDir directory;
    WorkspaceWidget workspace;
    auto *left = workspace.rootPane();
    auto *right = workspace.split(left, Placement::Right);
    QPointer<QWidget> page = new QLabel("reused");
    QVERIFY(workspace.fillPane(left, {
        .contentId = "keep", .widget = page, .closePolicy = ClosePolicy::KeepAlive,
    }));
    QVERIFY(workspace.fillPane(right, {.contentId = "other", .widget = new QLabel}));
    const QString path = directory.filePath("reuse.json");
    QString error;
    QVERIFY(workspace.saveLayout(path, [](const PaneWidget *, const QString &id) {
        return QJsonObject{{"content_id", id}};
    }, {}, &error));
    QPointer<PaneWidget> oldPane(left);
    QVERIFY2(workspace.loadLayout(path, [&](const QJsonObject &descriptor)
        -> std::optional<ContentConfig> {
        const QString id = descriptor.value("content_id").toString();
        return ContentConfig{
            .contentId = id,
            .widget = id == "keep" ? page.data() : new QLabel,
            .closePolicy = ClosePolicy::KeepAlive,
        };
    }, &error), qPrintable(error));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(oldPane.isNull());
    QVERIFY(page);
    left = workspace.findPaneByContentId("keep");
    right = workspace.findPaneByContentId("other");
    QVERIFY(left && right);
    QCOMPARE(left->contentWidget("keep"), page.data());
    QCOMPARE(left->contentClosePolicy("keep"), ClosePolicy::KeepAlive);
    auto *splitter = workspace.findChild<QSplitter *>(QStringLiteral("MyAdsSplitter"));
    QVERIFY(splitter);
    workspace.resize(800, 400);
    workspace.show();
    QCoreApplication::processEvents();
    splitter->setSizes({200, 600});
    QVERIFY(QMetaObject::invokeMethod(splitter, "splitterMoved", Qt::DirectConnection,
        Q_ARG(int, 200), Q_ARG(int, 1)));
    QCOMPARE(workspace.layoutTree().root()->sizes, splitter->sizes());
    // The adopted panes must dispatch their menus to the surviving workspace.
    QSignalSpy moved(&workspace, &WorkspaceWidget::contentMoved);
    std::unique_ptr<QMenu> menu(left->createTabContextMenu("keep"));
    auto *moveMenu = menu->findChild<QMenu *>(QStringLiteral("moveTabToGroup"));
    QVERIFY(moveMenu && moveMenu->actions().size() == 1);
    moveMenu->actions().first()->trigger();
    QCOMPARE(moved.count(), 1);
    QCOMPARE(workspace.findPaneByContentId("keep"), right);
    QCOMPARE(right->contentWidget("keep"), page.data());
}

void MyAdsTest::layoutReplacementChecksOnlyRemovedPages()
{
    WorkspaceWidget workspace;
    auto *root = workspace.rootPane();
    auto *sidebar = workspace.sidebarPane(SidebarSide::Right);
    QPointer<CloseAwarePage> removed = new CloseAwarePage;
    removed->allowClose = true;
    auto *reused = new CloseAwarePage;
    auto retained = std::make_unique<CloseAwarePage>();
    auto detached = std::make_unique<QLabel>();
    QVERIFY(workspace.fillPane(root, {.contentId = "removed", .widget = removed}));
    QVERIFY(workspace.fillPane(root, {.contentId = "reused", .widget = reused, .closeable = false}));
    QVERIFY(workspace.fillPane(sidebar, {
        .contentId = "retained", .widget = retained.get(), .closePolicy = ClosePolicy::KeepAlive,
    }));
    QVERIFY(!workspace.isSidebarOpen(SidebarSide::Right));

    LayoutTree tree;
    tree.addPaneToRoot("destination");
    const QJsonObject layout{
        {"schema_version", LayoutTree::SchemaVersion},
        {"layout", tree.toJson()},
        {"pane_contents", QJsonObject{{"destination", QJsonArray{
            QJsonObject{{"content_id", "fresh"}}, QJsonObject{{"content_id", "reused"}},
            QJsonObject{{"content_id", "detached"}}
        }}}}
    };
    QPointer<QWidget> freshPage;
    const auto factory = [&](const QJsonObject &descriptor) {
        const auto id = descriptor.value("content_id").toString();
        if (id == "reused")
            return ContentConfig{.contentId = id, .widget = reused, .closeable = false};
        if (id == "detached")
            return ContentConfig{.contentId = id, .widget = detached.get(), .closePolicy = ClosePolicy::KeepAlive};
        freshPage = new QLabel;
        return ContentConfig{.contentId = id, .widget = freshPage};
    };
    retained->onRequest = [&] {
        QVERIFY(!workspace.resetToSingleEmptyPane());
        QVERIFY(!workspace.requestWindowClose());
    };

    QSignalSpy closed(&workspace, &WorkspaceWidget::contentClosed);
    QSignalSpy changes(&workspace, &WorkspaceWidget::layoutChanged);
    QString error;
    QVERIFY(!workspace.restoreLayout(layout, factory, &error));
    QVERIFY(error.isEmpty());
    QVERIFY(freshPage.isNull());
    QVERIFY(!detached->parentWidget());
    QCOMPARE(workspace.rootPane(), root);
    QCOMPARE(root->contentIds(), (QStringList{"removed", "reused"}));
    QCOMPARE(root->currentContentId(), QStringLiteral("reused"));
    QCOMPARE(workspace.sidebarPane(SidebarSide::Right), sidebar);
    QCOMPARE(sidebar->contentWidget("retained"), retained.get());
    QCOMPARE(removed->requests, 1);
    QCOMPARE(reused->requests, 0);
    QCOMPARE(retained->requests, 1);
    QCOMPARE(closed.size(), 0);
    QCOMPARE(changes.size(), 0);

    retained->allowClose = true;
    QVERIFY2(workspace.restoreLayout(layout, factory, &error), qPrintable(error));
    QCOMPARE(workspace.rootPane()->contentWidget("reused"), reused);
    QCOMPARE(workspace.rootPane()->contentWidget("detached"), detached.get());
    QCOMPARE(reused->requests, 0);
    QCOMPARE(retained->requests, 2);
    QVERIFY(retained->isHidden());
    QVERIFY(!retained->parentWidget());
    QVERIFY(removed);
    QCOMPARE(removed->requests, 2);
    QCOMPARE(closed.size(), 2);
    QCOMPARE(closed.at(0).at(0).toString(), QStringLiteral("removed"));
    QCOMPARE(closed.at(1).at(0).toString(), QStringLiteral("retained"));
    QCOMPARE(changes.size(), 1);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(removed.isNull());
    QVERIFY(workspace.fillPane(workspace.rootPane(), {
        .contentId = "retained", .widget = retained.get(), .closePolicy = ClosePolicy::KeepAlive,
    }));
}

void MyAdsTest::resetAndWindowCloseSharePageChecks()
{
    WorkspaceWidget workspace;
    auto *root = workspace.rootPane();
    QPointer<CloseAwarePage> page = new CloseAwarePage;
    QVERIFY(workspace.fillPane(root, {.contentId = "editor", .widget = page, .closeable = false}));
    QVERIFY(!workspace.requestWindowClose());
    QVERIFY(!workspace.resetToSingleEmptyPane());
    QCOMPARE(page->requests, 2);
    QCOMPARE(workspace.rootPane(), root);
    QCOMPARE(root->contentWidget("editor"), page.data());

    page->allowClose = true;
    QVERIFY(workspace.requestWindowClose());
    QCOMPARE(page->requests, 3);
    QCOMPARE(root->contentWidget("editor"), page.data());
    page->onRequest = [&] {
        QVERIFY(workspace.fillPane(root, {.contentId = "opened-during-prompt"}));
    };
    QVERIFY(!workspace.resetToSingleEmptyPane());
    QCOMPARE(page->requests, 4);
    QCOMPARE(root->contentCount(), 2);
    page->onRequest = {};
    QVERIFY(workspace.resetToSingleEmptyPane());
    QCOMPARE(page->requests, 5);
    QCOMPARE(workspace.panes().size(), 1);
    QCOMPARE(workspace.rootPane()->contentCount(), 0);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(page.isNull());
}

void MyAdsTest::tabStripJoinsSplitterAcrossNestedPanes()
{
    DockTheme theme;
    theme.border = QColor(QStringLiteral("#7941a5"));
    WorkspaceWidget workspace(nullptr, theme);
    PaneWidget *left = workspace.rootPane();
    PaneWidget *right = workspace.split(left, Placement::Right);
    QVERIFY(right);
    PaneWidget *editor = workspace.split(right, Placement::Bottom);
    QVERIFY(editor);
    auto *page = new QWidget;
    auto *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    auto *nested = new WorkspaceWidget(page, theme);
    pageLayout->addWidget(nested);
    PaneWidget *basic = nested->split(nested->rootPane(), Placement::Bottom);
    QVERIFY(basic);
    QVERIFY(workspace.fillPane(editor, {
        .contentId = QStringLiteral("editor"), .widget = page, .title = QStringLiteral("编辑"),
    }));
    QCOMPARE(workspace.layout()->contentsMargins(), QMargins(2, 2, 2, 2));
    QCOMPARE(nested->layout()->contentsMargins(), QMargins());

    workspace.resize(800, 600);
    workspace.show();
    QCoreApplication::processEvents();

    auto *horizontal = qobject_cast<QSplitter *>(left->parentWidget());
    QVERIFY(horizontal);
    auto *vertical = qobject_cast<QSplitter *>(right->parentWidget());
    QVERIFY(vertical);
    QCOMPARE(horizontal->handleWidth(), 2 * DockGap + 1);
    QCOMPARE(vertical->handleWidth(), 2 * DockGap + 1);
    const auto *handle = horizontal->handle(1);
    QVERIFY(handle->isVisible());
    const int divider = handle->mapTo(&workspace, handle->rect().center()).x();
    const auto stripBottom = [&workspace](const PaneWidget *pane) {
        return pane->mapTo(&workspace, QPoint(0, DockTabBarHeight - 1)).y();
    };
    QVERIFY(left->mapTo(&workspace, QPoint()).x() < divider);
    QVERIFY(right->mapTo(&workspace, QPoint()).x() > divider);
    QCOMPARE(right->mapTo(&workspace, QPoint()).x() - (divider + 1), DockGap);
    const auto *verticalHandle = vertical->handle(1);
    QVERIFY(verticalHandle->isVisible());
    const QPoint verticalGap = verticalHandle->mapTo(&workspace, verticalHandle->rect().center());
    QVERIFY(right->mapTo(&workspace, right->rect().center()).y() < verticalGap.y());
    QVERIFY(editor->mapTo(&workspace, editor->rect().center()).y() > verticalGap.y());
    QCOMPARE(stripBottom(left), stripBottom(right));
    QCOMPARE(nested->mapTo(&workspace, QPoint()).x(), editor->mapTo(&workspace, QPoint()).x());
    const int basicLeft = basic->mapTo(&workspace, QPoint()).x();
    QVERIFY(basicLeft >= divider);
    QVERIFY(basicLeft <= editor->mapTo(&workspace, QPoint(editor->width() - 8, 0)).x());
    QVERIFY(stripBottom(basic) >= stripBottom(editor));

    const int oldEditorTop = editor->mapTo(&workspace, QPoint()).y();
    const int oldEditorBottom = stripBottom(editor);
    vertical->setSizes({160, 360});
    QCoreApplication::processEvents();
    QVERIFY(stripBottom(editor) != oldEditorBottom);
    QVERIFY(editor->mapTo(&workspace, QPoint()).y() != oldEditorTop);
    QCOMPARE(nested->height(), editor->contentRect().height());
    QVERIFY(editor->mapTo(&workspace, editor->rect().center()).y() > verticalGap.y());
    QVERIFY(basic->mapTo(&workspace, basic->rect().center()).y() >= editor->contentRect().top());
}

void MyAdsTest::nestedSplitterResizesBeforeRelease()
{
    WorkspaceWidget workspace;
    PaneWidget *left = workspace.rootPane();
    QVERIFY(workspace.split(left, Placement::Right));
    PaneWidget *bottom = workspace.split(left, Placement::Bottom);
    QVERIFY(bottom);
    workspace.resize(800, 600);
    workspace.show();
    QCoreApplication::processEvents();

    auto *splitter = qobject_cast<QSplitter *>(left->parentWidget());
    QVERIFY(splitter);
    QSplitterHandle *handle = splitter->handle(1);
    QVERIFY(handle);
    const QPoint press = handle->rect().center();
    const QPoint global = handle->mapToGlobal(press);
    const int oldHeight = left->height();
    QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, press);
    const QPoint offset(0, 50);
    QMouseEvent move(QEvent::MouseMove, press + offset, global + offset, Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(handle, &move);
    QVERIFY(left->height() > oldHeight);
    QVERIFY(bottom->height() > 0);
    QCOMPARE(workspace.layoutTree().root()->children.first()->sizes, splitter->sizes());
    QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, handle->rect().center());
}

void MyAdsTest::hitTestingMatchesPythonZones()
{
    const QRect rectangle(0, 0, 100, 100);
    QCOMPARE(WorkspaceWidget::hitTest(rectangle, QPoint(50, 50)), DropZone::Center);
    QCOMPARE(WorkspaceWidget::hitTest(rectangle, QPoint(50, 10)), DropZone::Top);
    QCOMPARE(WorkspaceWidget::hitTest(rectangle, QPoint(50, 90)), DropZone::Bottom);
    QCOMPARE(WorkspaceWidget::hitTest(rectangle, QPoint(10, 50)), DropZone::Left);
    QCOMPARE(WorkspaceWidget::hitTest(rectangle, QPoint(90, 50)), DropZone::Right);
}

void MyAdsTest::previewGeometryMatchesPythonOverlay()
{
    const QRect paneArea(17, 23, 101, 81);
    QCOMPARE(WorkspaceWidget::previewRectForZone(paneArea, DropZone::Center), paneArea);
    QCOMPARE(WorkspaceWidget::previewRectForZone(paneArea, DropZone::Left),
             QRect(17, 23, 50, 81));
    QCOMPARE(WorkspaceWidget::previewRectForZone(paneArea, DropZone::Right),
             QRect(67, 23, 51, 81));
    QCOMPARE(WorkspaceWidget::previewRectForZone(paneArea, DropZone::Top),
             QRect(17, 23, 101, 40));
    QCOMPARE(WorkspaceWidget::previewRectForZone(paneArea, DropZone::Bottom),
             QRect(17, 63, 101, 41));
}

void MyAdsTest::dockPreviewMorphsWithinPane()
{
    WorkspaceWidget workspace;
    workspace.resize(900, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    PaneWidget *pane = workspace.rootPane();
    QWidget *preview = nullptr;
    for (QWidget *child : workspace.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        if (child->testAttribute(Qt::WA_TransparentForMouseEvents)) preview = child;
    QVERIFY(preview);
    const int duration = preview->property("previewDurationMs").toInt();
    QVERIFY(duration >= 100 && duration <= 140);
    QVERIFY(!preview->property("previewTransitionActive").toBool());

    const QRect area(pane->mapTo(&workspace, QPoint()), pane->size());
    const QRect leftRect = WorkspaceWidget::previewRectForZone(area, DropZone::Left);
    const QRect centerRect = WorkspaceWidget::previewRectForZone(area, DropZone::Center);
    const QRect rightRect = WorkspaceWidget::previewRectForZone(area, DropZone::Right);

    // Entering a dock area fades the overlay in while reporting the real target.
    workspace.showDropPreview(pane, DropZone::Left);
    QVERIFY(preview->isVisible());
    QCOMPARE(preview->property("previewRect").toRect(), leftRect);
    QVERIFY(preview->property("previewTransitionActive").toBool());
    QVERIFY(preview->property("previewOpacity").toReal() < 1.0);
    QTRY_VERIFY_WITH_TIMEOUT(preview->property("previewOpacity").toReal() > 0.0 &&
                             preview->property("previewOpacity").toReal() < 1.0, 1000);
    QTRY_VERIFY_WITH_TIMEOUT(!preview->property("previewTransitionActive").toBool(), 1000);
    QCOMPARE(preview->property("previewOpacity").toReal(), 1.0);
    QCOMPARE(preview->property("previewDisplayRect").toRectF(), QRectF(leftRect));

    // Switching direction in the same pane interpolates geometry continuously.
    workspace.showDropPreview(pane, DropZone::Center);
    QCOMPARE(preview->property("previewRect").toRect(), centerRect);
    QVERIFY(preview->property("previewTransitionActive").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(
        preview->property("previewDisplayRect").toRectF() != QRectF(leftRect) &&
        preview->property("previewDisplayRect").toRectF() != QRectF(centerRect), 1000);
    const QRectF halfway = preview->property("previewDisplayRect").toRectF();
    QVERIFY(halfway.width() > leftRect.width() && halfway.width() < centerRect.width());
    QCOMPARE(preview->property("previewOpacity").toReal(), 1.0);
    QTRY_VERIFY_WITH_TIMEOUT(!preview->property("previewTransitionActive").toBool(), 1000);
    QCOMPARE(preview->property("previewDisplayRect").toRectF(), QRectF(centerRect));

    workspace.showDropPreview(pane, DropZone::Right);
    QCOMPARE(preview->property("previewRect").toRect(), rightRect);
    QTRY_VERIFY_WITH_TIMEOUT(
        preview->property("previewDisplayRect").toRectF() != QRectF(centerRect) &&
        preview->property("previewDisplayRect").toRectF() != QRectF(rightRect), 1000);
    const QRectF moving = preview->property("previewDisplayRect").toRectF();
    QVERIFY(moving.left() > centerRect.left() && moving.left() < rightRect.left());
    QTRY_VERIFY_WITH_TIMEOUT(!preview->property("previewTransitionActive").toBool(), 1000);
    QCOMPARE(preview->property("previewDisplayRect").toRectF(), QRectF(rightRect));
    QCOMPARE(preview->property("previewRect").toRect(), rightRect);

    // Repeated samples for the same zone do not restart the transition.
    workspace.showDropPreview(pane, DropZone::Right);
    QVERIFY(!preview->property("previewTransitionActive").toBool());
    workspace.hideDropPreview();
    QVERIFY(!preview->isVisible());
}

void MyAdsTest::dockPreviewFadesAcrossPanes()
{
    WorkspaceWidget workspace;
    workspace.resize(1000, 600);
    PaneWidget *left = workspace.rootPane();
    QVERIFY(workspace.fillPane(left, {.contentId = "left_content", .widget = new QLabel("left")}));
    PaneWidget *right = workspace.split(left, Placement::Right);
    QVERIFY(workspace.fillPane(right, {.contentId = "right_content", .widget = new QLabel("right")}));
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    QCoreApplication::processEvents();
    QWidget *preview = nullptr;
    for (QWidget *child : workspace.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        if (child->testAttribute(Qt::WA_TransparentForMouseEvents)) preview = child;
    QVERIFY(preview);

    const QRect leftArea(left->mapTo(&workspace, QPoint()), left->size());
    const QRect rightArea(right->mapTo(&workspace, QPoint()), right->size());
    const QRect leftRect = WorkspaceWidget::previewRectForZone(leftArea, DropZone::Left);
    const QRect rightRect = WorkspaceWidget::previewRectForZone(rightArea, DropZone::Right);
    QVERIFY(leftRect != rightRect);

    workspace.showDropPreview(left, DropZone::Left);
    QTRY_VERIFY_WITH_TIMEOUT(!preview->property("previewTransitionActive").toBool(), 1000);
    QCOMPARE(preview->property("previewDisplayRect").toRectF(), QRectF(leftRect));

    // Crossing into another pane fades the old rectangle out before fading the
    // new one in; the overlay never stretches a rectangle across the workspace.
    workspace.showDropPreview(right, DropZone::Right);
    QCOMPARE(preview->property("previewRect").toRect(), rightRect);
    QVERIFY(preview->property("previewTransitionActive").toBool());
    bool sawOldFade = false;
    bool sawNewFade = false;
    for (int i = 0; i < 200 && preview->property("previewTransitionActive").toBool(); ++i) {
        const QRectF displayed = preview->property("previewDisplayRect").toRectF();
        const qreal opacity = preview->property("previewOpacity").toReal();
        QVERIFY2(displayed == QRectF(leftRect) || displayed == QRectF(rightRect),
                 qPrintable(QStringLiteral("unexpected intermediate rect %1,%2 %3x%4")
                                .arg(displayed.x()).arg(displayed.y())
                                .arg(displayed.width()).arg(displayed.height())));
        if (displayed == QRectF(leftRect) && opacity < 1.0) sawOldFade = true;
        if (displayed == QRectF(rightRect) && opacity < 1.0) sawNewFade = true;
        QTest::qWait(5);
    }
    QVERIFY(!preview->property("previewTransitionActive").toBool());
    QVERIFY(sawOldFade);
    QVERIFY(sawNewFade);
    QCOMPARE(preview->property("previewOpacity").toReal(), 1.0);
    QCOMPARE(preview->property("previewDisplayRect").toRectF(), QRectF(rightRect));
    QCOMPARE(preview->property("previewRect").toRect(), rightRect);
}

void MyAdsTest::dockPreviewSeparatesInsertionAndRegionTransitions()
{
    WorkspaceWidget workspace;
    workspace.resize(900, 500);
    PaneWidget *pane = workspace.rootPane();
    QVERIFY(workspace.fillPane(pane, {.contentId = "moving", .widget = new QLabel("moving")}));
    QVERIFY(workspace.fillPane(pane, {.contentId = "other", .widget = new QLabel("other")}));
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    QCoreApplication::processEvents();
    auto *bar = pane->findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    QVERIFY(bar);
    QWidget *preview = nullptr;
    for (QWidget *child : workspace.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        if (child->testAttribute(Qt::WA_TransparentForMouseEvents)) preview = child;
    QVERIFY(preview);

    QMimeData mime;
    mime.setData(MyAdsTabMimeType, QJsonDocument(QJsonObject{
        {"pane_id", pane->paneId()}, {"content_id", "moving"}}).toJson());
    const QPoint local = bar->tabRect(1).center();
    QDragEnterEvent enter(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &move);
    QVERIFY(move.isAccepted());
    QVERIFY(preview->isVisible());
    QVERIFY(preview->property("insertionPreview").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!preview->property("previewTransitionActive").toBool(), 1000);
    QCOMPARE(preview->property("previewInsertionOpacity").toReal(), 1.0);
    QCOMPARE(preview->property("previewZoneOpacity").toReal(), 0.0);
    const QRect insertionRect = preview->property("previewRect").toRect();
    QCOMPARE(preview->property("previewInsertionRect").toRectF(), QRectF(insertionRect));
    QCOMPARE(preview->property("previewDisplayRect").toRectF(), QRectF(insertionRect));

    // The region rectangle starts its own fade-in at its final geometry while
    // the insertion marker fades out independently at its own geometry.
    workspace.showDropPreview(pane, DropZone::Left);
    const QRect paneArea(pane->mapTo(&workspace, QPoint()), pane->size());
    const QRect leftRect = WorkspaceWidget::previewRectForZone(paneArea, DropZone::Left);
    QCOMPARE(preview->property("insertionPreview").toBool(), false);
    QCOMPARE(preview->property("previewRect").toRect(), leftRect);
    QVERIFY(preview->property("previewTransitionActive").toBool());
    bool sawBothFading = false;
    for (int i = 0; i < 200 && preview->property("previewTransitionActive").toBool(); ++i) {
        const qreal insertion = preview->property("previewInsertionOpacity").toReal();
        const qreal zone = preview->property("previewZoneOpacity").toReal();
        if (insertion > 0.0 && insertion < 1.0) {
            QCOMPARE(preview->property("previewInsertionRect").toRectF(), QRectF(insertionRect));
        }
        if (zone > 0.0) {
            QCOMPARE(preview->property("previewZoneRect").toRectF(), QRectF(leftRect));
        }
        if (insertion > 0.0 && insertion < 1.0 && zone > 0.0 && zone < 1.0)
            sawBothFading = true;
        QTest::qWait(5);
    }
    QVERIFY(!preview->property("previewTransitionActive").toBool());
    QVERIFY(sawBothFading);
    QCOMPARE(preview->property("previewInsertionOpacity").toReal(), 0.0);
    QCOMPARE(preview->property("previewZoneOpacity").toReal(), 1.0);
    QCOMPARE(preview->property("previewZoneRect").toRectF(), QRectF(leftRect));
    QCOMPARE(preview->property("previewDisplayRect").toRectF(), QRectF(leftRect));
}

void MyAdsTest::activePaneFollowsUserInteraction()
{
    WorkspaceWidget workspace;
    PaneWidget *left = workspace.rootPane();
    auto *leftContent = new QLabel(QStringLiteral("left"));
    const ContentConfig content{.contentId = QStringLiteral("left_content"), .widget = leftContent};
    QVERIFY(workspace.fillPane(left, content));
    PaneWidget *right = workspace.split(left, Placement::Right);
    QCOMPARE(workspace.activePane(), right);

    QTest::mouseClick(leftContent, Qt::LeftButton);
    QCOMPARE(workspace.activePane(), left);
    PaneWidget *bottom = workspace.split(workspace.activePane(), Placement::Bottom);
    QVERIFY(bottom);
    QCOMPARE(workspace.activePane(), bottom);
}

void MyAdsTest::dropsTabsAtInsertionLine_data()
{
    QTest::addColumn<int>("gap");
    QTest::addColumn<bool>("rtl");
    QTest::addColumn<int>("targetCount");
    QTest::addColumn<bool>("blank");
    for (bool rtl : {false, true})
        for (int gap = 0; gap <= 3; ++gap)
            QTest::newRow(qPrintable(QStringLiteral("%1-gap-%2")
                .arg(rtl ? "rtl" : "ltr").arg(gap))) << gap << rtl << 3 << false;
    QTest::newRow("blank-strip") << 3 << false << 3 << true;
    QTest::newRow("empty-strip") << 0 << false << 0 << true;
}

void MyAdsTest::dropsTabsAtInsertionLine()
{
    QFETCH(int, gap);
    QFETCH(bool, rtl);
    QFETCH(int, targetCount);
    QFETCH(bool, blank);
    WorkspaceWidget workspace;
    workspace.setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
    workspace.resize(1000, 500);
    PaneWidget *source = workspace.rootPane();
    const QString sourceId = source->paneId();
    auto *page = new CloseAwarePage;
    QVERIFY(workspace.fillPane(source, {
        .contentId = "moving", .widget = page, .closeable = false, .closePolicy = ClosePolicy::KeepAlive,
    }));
    PaneWidget *target = workspace.split(source, Placement::Right);
    const QStringList original = QStringList{"a", "b", "c"}.mid(0, targetCount);
    for (const QString &id : original)
        QVERIFY(workspace.fillPane(target, {.contentId = id, .widget = new QLabel(id)}));
    workspace.show();
    QCoreApplication::processEvents();
    auto *bar = target->findChild<QTabBar *>("MyAdsTabBar");
    QVERIFY(bar);
    // Use the first/second half of a real tab, not an implementation-derived
    // marker coordinate, to verify before/after placement.
    const int tabIndex = qMin(gap, 2);
    const QRect tab = bar->tabRect(tabIndex);
    const bool after = gap == 3;
    const int offset = (after != rtl) ? tab.width() * 3 / 4 : tab.width() / 4;
    const QPoint local = blank ? QPoint(bar->width() - 8, bar->height() / 2)
                               : QPoint(tab.left() + offset, tab.center().y());
    const QPoint global = bar->mapToGlobal(local);
    QCOMPARE(target->tabInsertionIndex(global), gap);

    QWidget *preview = nullptr;
    for (QWidget *child : workspace.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        if (child->testAttribute(Qt::WA_TransparentForMouseEvents)) preview = child;
    QVERIFY(preview);
    QMimeData mime;
    mime.setData(MyAdsTabMimeType, QJsonDocument(QJsonObject{
        {"pane_id", sourceId}, {"content_id", "moving"}}).toJson());
    QDragEnterEvent enter(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &move);
    QVERIFY(move.isAccepted());
    QVERIFY(preview->isVisible());
    const QRect marker = target->tabInsertionRect(gap);
    QCOMPARE(marker.width(), workspace.theme().previewBorderWidth);
    // The preview overlay identifies itself as the insertion line rather than
    // a pane split, with geometry and outline from the workspace theme.
    QVERIFY(preview->property("insertionPreview").toBool());
    QCOMPARE(preview->property("previewRect").toRect(),
             QRect(target->mapTo(&workspace, marker.topLeft()), marker.size()));
    QCOMPARE(preview->property("previewOutline").value<QColor>(), workspace.theme().dropOutline);
    QDragLeaveEvent leave;
    QApplication::sendEvent(bar, &leave);
    QVERIFY(!preview->isVisible());
    QDragEnterEvent reenter(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &reenter);
    QDropEvent drop(local, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &drop);
    QVERIFY(drop.isAccepted());
    QVERIFY(!preview->isVisible());
    QStringList expected = original;
    expected.insert(gap, "moving");
    QCOMPARE(target->contentIds(), expected);
    QCOMPARE(target->currentContentId(), QString("moving"));
    QCOMPARE(target->contentWidget("moving"), page);
    QCOMPARE(target->contentClosePolicy("moving"), ClosePolicy::KeepAlive);
    QVERIFY(!target->isContentCloseable("moving"));
    QCOMPARE(page->requests, 0);
    QCOMPARE(workspace.panes().size(), 1);
    QCOMPARE(workspace.activePane(), target);
}

void MyAdsTest::selfDropOnPaneBodyIsRejectedAndDismissesPreview()
{
    // Dropping a tab onto its own pane body is a no-op. The whole-pane preview
    // must be dismissed with the rejected drop and the source pane must hide
    // the floating tab preview immediately instead of waiting for the native
    // drag loop to unwind (macOS keeps it alive for its slide-back animation).
    DockTheme theme;
    theme.previewAlpha = 255;
    WorkspaceWidget workspace(nullptr, theme);
    workspace.resize(800, 500);
    PaneWidget *pane = workspace.rootPane();
    const QString paneId = pane->paneId();
    auto *first = new QLabel(QStringLiteral("first"));
    auto *second = new QLabel(QStringLiteral("second"));
    QVERIFY(workspace.fillPane(pane, {.contentId = "first", .widget = first}));
    QVERIFY(workspace.fillPane(pane, {.contentId = "second", .widget = second}));
    QVERIFY(pane->setCurrentContentId("first"));
    workspace.show();
    QCoreApplication::processEvents();

    QWidget *preview = nullptr;
    for (QWidget *child : workspace.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        if (child->testAttribute(Qt::WA_TransparentForMouseEvents)) preview = child;
    QVERIFY(preview);
    const QRect paneArea(pane->mapTo(&workspace, QPoint()), pane->size());
    QMimeData mime;
    mime.setData(MyAdsTabMimeType, QJsonDocument(QJsonObject{
        {"pane_id", paneId}, {"content_id", "first"}}).toJson());
    const QPoint local = first->rect().center();
    QDragEnterEvent enter(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(first, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(first, &move);
    QVERIFY(move.isAccepted());
    QVERIFY(preview->isVisible());
    QCOMPARE(preview->property("previewRect").toRect(), paneArea);
    QSignalSpy moved(&workspace, &WorkspaceWidget::contentMoved);
    QSignalSpy finished(pane, &PaneWidget::dragFinished);
    QDropEvent drop(local, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(first, &drop);
    QVERIFY(!drop.isAccepted());
    QVERIFY(!preview->isVisible());
    QCOMPARE(pane->contentIds(), QStringList({"first", "second"}));
    QCOMPARE(pane->currentContentId(), QStringLiteral("first"));
    QCOMPARE(workspace.panes().size(), 1);
    QCOMPARE(moved.count(), 0);
    QCOMPARE(finished.count(), 0);
    // The tab bar's floating preview hook stays a safe no-op after the drag.
    pane->hideDetachedTabPreview();
}

void MyAdsTest::docksThroughGraphicsView_data()
{
    QTest::addColumn<int>("zone");
    QTest::newRow("center") << int(DropZone::Center);
    QTest::newRow("pane-right") << int(DropZone::Right);
    QTest::newRow("root-bottom") << int(DropZone::RootBottom);
}

void MyAdsTest::docksThroughGraphicsView()
{
    QFETCH(int, zone);
    DockTheme theme;
    theme.previewAlpha = 255;
    WorkspaceWidget workspace(nullptr, theme);
    workspace.resize(800, 600);
    PaneWidget *source = workspace.rootPane();
    const QString sourceId = source->paneId();
    QVERIFY(workspace.fillPane(source, {.contentId = "moving", .widget = new QLabel("moving")}));
    QVERIFY(workspace.fillPane(source, {.contentId = "stay", .widget = new QLabel("stay")}));
    PaneWidget *target = workspace.split(source, Placement::Right);
    const QString targetId = target->paneId();
    auto *view = new QGraphicsView;
    auto *scene = new QGraphicsScene(view);
    scene->addText("tag selector");
    view->setScene(scene);
    QVERIFY(workspace.fillPane(target, {.contentId = "tags", .widget = view}));
    workspace.show();
    QCoreApplication::processEvents();

    QWidget *preview = nullptr;
    for (QWidget *child : workspace.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        if (child->testAttribute(Qt::WA_TransparentForMouseEvents)) preview = child;
    QVERIFY(preview);
    QWidget *receiver = view->viewport();
    QPoint global = target->mapToGlobal(target->rect().center());
    if (DropZone(zone) == DropZone::Right)
        global = target->mapToGlobal(QPoint(target->width() * 9 / 10, target->height() / 2));
    if (DropZone(zone) == DropZone::RootBottom)
        global = workspace.mapToGlobal(QPoint(workspace.width() * 6 / 10, workspace.height() - 12));
    const QPoint local = receiver->mapFromGlobal(global);
    QVERIFY(receiver->rect().contains(local));
    QMimeData mime;
    mime.setData(MyAdsTabMimeType, QJsonDocument(QJsonObject{
        {"pane_id", sourceId}, {"content_id", "moving"}}).toJson());
    QDragEnterEvent enter(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(receiver, &enter);
    QVERIFY(enter.isAccepted());
    const QRect originalTargetRect(target->mapTo(&workspace, QPoint()), target->size());
    const QJsonObject originalLayout = workspace.layoutTree().toJson();
    QDragMoveEvent move(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(receiver, &move);
    QVERIFY(move.isAccepted());
    QVERIFY(preview->isVisible());
    QCOMPARE(QRect(target->mapTo(&workspace, QPoint()), target->size()), originalTargetRect);
    QCOMPARE(workspace.layoutTree().toJson(), originalLayout);
    QVERIFY(preview->findChildren<PaneWidget *>().isEmpty());
    const QMargins workspaceMargins = workspace.layout()->contentsMargins();
    const QRect rootArea = workspace.rect().adjusted(
        workspaceMargins.left(), workspaceMargins.top(),
        -workspaceMargins.right(), -workspaceMargins.bottom());
    const QRect area = DropZone(zone) == DropZone::RootBottom ? rootArea : originalTargetRect;
    QCOMPARE(preview->property("insertionPreview").toBool(), false);
    QCOMPARE(preview->property("previewRect").toRect(),
             WorkspaceWidget::previewRectForZone(area, DropZone(zone)));
    QCOMPARE(preview->property("previewFill").value<QColor>(), theme.primary);
    QCOMPARE(preview->property("previewOutline").value<QColor>(), theme.dropOutline);
    QCOMPARE(workspace.findPaneByContentId("moving"), source);
    QDragLeaveEvent leave;
    QApplication::sendEvent(receiver, &leave);
    QVERIFY(!preview->isVisible());
    QDragEnterEvent reenter(QPointF(local), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(receiver, &reenter);
    QVERIFY(reenter.isAccepted());
    QDropEvent drop(local, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(receiver, &drop);
    QVERIFY(drop.isAccepted());
    QCOMPARE(drop.dropAction(), Qt::MoveAction);
    QVERIFY(!preview->isVisible());
    PaneWidget *destination = workspace.findPaneByContentId("moving");
    QVERIFY(destination);
    QCOMPARE(destination->paneId() == targetId, DropZone(zone) == DropZone::Center);
    QCOMPARE(workspace.panes().size(), DropZone(zone) == DropZone::Center ? 2 : 3);
    QCOMPARE(workspace.pane(sourceId)->contentIds(), QStringList{"stay"});
    QCOMPARE(workspace.findPaneByContentId("tags")->contentWidget("tags"), view);
}

void MyAdsTest::preservesChildDropsAndRejectsInvalidDockData()
{
    class DropReceiver final : public QWidget {
    public:
        DropReceiver() { setAcceptDrops(true); }
        int received = 0;
    protected:
        void dragEnterEvent(QDragEnterEvent *event) override {
            ++received;
            event->acceptProposedAction();
        }
    };
    WorkspaceWidget workspace;
    WorkspaceWidget otherWorkspace;
    auto *child = new DropReceiver;
    QVERIFY(workspace.fillPane(workspace.rootPane(), {.contentId = "keep", .widget = child}));
    workspace.resize(400, 300);
    workspace.show();
    QCoreApplication::processEvents();
    QMimeData mime;
    mime.setText("ordinary child drag");
    QDragEnterEvent ordinary(QPointF(child->rect().center()), Qt::CopyAction, &mime,
                             Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(child, &ordinary);
    QVERIFY(ordinary.isAccepted());
    QCOMPARE(child->received, 1);
    QDragLeaveEvent leave;
    QApplication::sendEvent(child, &leave);

    mime.setData(MyAdsTabMimeType, "invalid json");
    QDragEnterEvent invalid(QPointF(child->rect().center()), Qt::MoveAction, &mime,
                            Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(child, &invalid);
    QVERIFY(!invalid.isAccepted());
    QCOMPARE(child->received, 1);
    QVERIFY(workspace.findPaneByContentId("keep"));
    QCOMPARE(otherWorkspace.rootPane()->contentCount(), 0);
}

void MyAdsTest::splitAnimatesFromPlacementEdge_data()
{
    QTest::addColumn<int>("placement");
    QTest::newRow("left") << static_cast<int>(Placement::Left);
    QTest::newRow("right") << static_cast<int>(Placement::Right);
    QTest::newRow("top") << static_cast<int>(Placement::Top);
    QTest::newRow("bottom") << static_cast<int>(Placement::Bottom);
}

void MyAdsTest::splitAnimatesFromPlacementEdge()
{
    QFETCH(int, placement);
    const auto place = static_cast<Placement>(placement);
    const bool horizontal = place == Placement::Left || place == Placement::Right;
    WorkspaceWidget workspace;
    workspace.resize(800, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    PaneWidget *root = workspace.rootPane();
    QVERIFY(workspace.fillPane(root, {.contentId = QStringLiteral("page"),
                                      .widget = new QLabel(QStringLiteral("page"))}));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());
    const QRect oldRect(root->mapTo(&workspace, QPoint(0, 0)), root->size());
    const int durationMs = overlay->property("layoutTransitionDurationMs").toInt();
    QVERIFY(durationMs >= 180 && durationMs <= 220);

    PaneWidget *created = workspace.split(root, place, 30);
    QVERIFY(created);
    const QString rootId = root->paneId();
    const QString createdId = created->paneId();
    const QRect rootFinal(root->mapTo(&workspace, QPoint(0, 0)), root->size());
    const QRect createdFinal(created->mapTo(&workspace, QPoint(0, 0)), created->size());
    QVERIFY(createdFinal.isValid());
    QVERIFY(rootFinal != oldRect);
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
    QCOMPARE(modes.value(rootId).toString(), QStringLiteral("snapshot"));
    QCOMPARE(modes.value(createdId).toString(), QStringLiteral("snapshot"));
    const QVariantMap from = layoutTransitionMap(overlay, "layoutTransitionFromRects");
    const QVariantMap finalRects = layoutTransitionMap(overlay, "layoutTransitionFinalRects");
    const QRectF rootFrom = from.value(rootId).toRectF();
    const QRectF rootTo = finalRects.value(rootId).toRectF();
    const QRectF createdFrom = from.value(createdId).toRectF();
    const QRectF createdTo = finalRects.value(createdId).toRectF();
    QCOMPARE(rootFrom, QRectF(oldRect));
    QCOMPARE(rootTo, QRectF(rootFinal));
    QCOMPARE(createdTo, QRectF(createdFinal));
    const qreal eps = 0.01;
    if (place == Placement::Right) {
        QCOMPARE(rootFinal.left(), oldRect.left());
        QVERIFY(rootFinal.width() < oldRect.width());
        QVERIFY(rootFinal.right() < oldRect.right());
        QCOMPARE(createdFrom.width(), 0.0);
        QVERIFY(qAbs(createdFrom.right() - createdTo.right()) < eps);
        QVERIFY(qAbs(createdFrom.top() - createdTo.top()) < eps);
        QVERIFY(qAbs(createdFrom.height() - createdTo.height()) < eps);
        QVERIFY(createdFrom.left() > rootFinal.right());
    } else if (place == Placement::Left) {
        QCOMPARE(rootFinal.right(), oldRect.right());
        QVERIFY(rootFinal.width() < oldRect.width());
        QVERIFY(rootFinal.left() > oldRect.left());
        QCOMPARE(createdFrom.width(), 0.0);
        QVERIFY(qAbs(createdFrom.left() - createdTo.left()) < eps);
        QVERIFY(qAbs(createdFrom.top() - createdTo.top()) < eps);
        QVERIFY(qAbs(createdFrom.height() - createdTo.height()) < eps);
        QVERIFY(createdTo.right() < rootFinal.left());
    } else if (place == Placement::Top) {
        // A new pane above pushes the target down: its bottom edge stays put.
        QCOMPARE(rootFinal.bottom(), oldRect.bottom());
        QVERIFY(rootFinal.height() < oldRect.height());
        QVERIFY(rootFinal.top() > oldRect.top());
        QCOMPARE(createdFrom.height(), 0.0);
        QVERIFY(qAbs(createdFrom.top() - createdTo.top()) < eps);
        QVERIFY(qAbs(createdFrom.left() - createdTo.left()) < eps);
        QVERIFY(qAbs(createdFrom.width() - createdTo.width()) < eps);
        QVERIFY(createdTo.bottom() < rootFinal.top());
    } else {
        // A new pane below pushes the target up: its top edge stays put.
        QCOMPARE(rootFinal.top(), oldRect.top());
        QVERIFY(rootFinal.height() < oldRect.height());
        QVERIFY(rootFinal.bottom() < oldRect.bottom());
        QCOMPARE(createdFrom.height(), 0.0);
        QVERIFY(qAbs(createdFrom.bottom() - createdTo.bottom()) < eps);
        QVERIFY(qAbs(createdFrom.left() - createdTo.left()) < eps);
        QVERIFY(qAbs(createdFrom.width() - createdTo.width()) < eps);
        QVERIFY(createdFrom.top() > rootFinal.bottom());
    }

    // Compare the same visible tabs before and during the resize, even when
    // the pane moves down or right to make room for its new neighbour.
    const QSize sampleSize(160, DockTabBarHeight);
    const QImage initialTabs = overlay->grab(QRect(oldRect.topLeft(), sampleSize)).toImage();
    bool sawRootIntermediate = false;
    bool sawCreatedIntermediate = false;
    for (int i = 0; i < 200 && overlay->property("layoutTransitionActive").toBool(); ++i) {
        const QVariantMap current = layoutTransitionMap(overlay, "layoutTransitionRects");
        const QRectF rootNow = current.value(rootId).toRectF();
        const QRectF createdNow = current.value(createdId).toRectF();
        if (horizontal) {
            if (rootNow.width() < rootFrom.width() - eps && rootNow.width() > rootTo.width() + eps)
                sawRootIntermediate = true;
            if (createdNow.width() > createdFrom.width() + eps &&
                createdNow.width() < createdTo.width() - eps)
                sawCreatedIntermediate = true;
        } else {
            if (rootNow.height() < rootFrom.height() - eps && rootNow.height() > rootTo.height() + eps)
                sawRootIntermediate = true;
            if (createdNow.height() > createdFrom.height() + eps &&
                createdNow.height() < createdTo.height() - eps)
                sawCreatedIntermediate = true;
        }
        if (sawRootIntermediate && sawCreatedIntermediate) {
            const QRect sample(rootNow.topLeft().toPoint(), sampleSize);
            QCOMPARE(overlay->grab(sample).toImage(), initialTabs);
            break;
        }
        QTest::qWait(5);
    }
    QVERIFY(sawRootIntermediate);
    QVERIFY(sawCreatedIntermediate);
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    QVERIFY(!overlay->isVisible());
    const QVariantMap settled = layoutTransitionMap(overlay, "layoutTransitionRects");
    QCOMPARE(settled.value(rootId).toRectF(), rootTo);
    QCOMPARE(settled.value(createdId).toRectF(), createdTo);
    QCOMPARE(QRect(root->mapTo(&workspace, QPoint(0, 0)), root->size()), rootFinal);
    QCOMPARE(QRect(created->mapTo(&workspace, QPoint(0, 0)), created->size()), createdFinal);
}

void MyAdsTest::layoutTransitionSkipsHiddenWorkspace()
{
    WorkspaceWidget workspace;
    PaneWidget *root = workspace.rootPane();
    QVERIFY(workspace.fillPane(root, {.contentId = QStringLiteral("page"),
                                      .widget = new QLabel(QStringLiteral("page"))}));
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    PaneWidget *sibling = workspace.split(root, Placement::Right);
    QVERIFY(sibling);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());
    QVERIFY(overlay->isHidden());

    workspace.resize(700, 500);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    QCoreApplication::processEvents();
    PaneWidget *bottom = workspace.split(root, Placement::Bottom);
    QVERIFY(bottom);
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    QVERIFY(overlay->isHidden());
}

void MyAdsTest::closingLastTabCollapsesPaneIntoNeighbour()
{
    WorkspaceWidget workspace;
    PaneWidget *left = workspace.rootPane();
    QVERIFY(workspace.fillPane(left, {.contentId = QStringLiteral("left_page"),
                                      .widget = new QLabel(QStringLiteral("left"))}));
    PaneWidget *right = workspace.split(left, Placement::Right);
    QVERIFY(workspace.fillPane(right, {.contentId = QStringLiteral("right_page"),
                                       .widget = new QLabel(QStringLiteral("right"))}));
    workspace.resize(800, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());

    const QString leftId = left->paneId();
    const QString rightId = right->paneId();
    const QRect leftOld(left->mapTo(&workspace, QPoint(0, 0)), left->size());
    const QRect rightOld(right->mapTo(&workspace, QPoint(0, 0)), right->size());
    QPointer<PaneWidget> leftGuard(left);
    QVERIFY(left->removeContent(QStringLiteral("left_page")));
    const QRect rightFinal(right->mapTo(&workspace, QPoint(0, 0)), right->size());
    QVERIFY(rightFinal.width() > rightOld.width());
    QVERIFY(rightFinal.left() < rightOld.left());
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QVariantMap finalRects = layoutTransitionMap(overlay, "layoutTransitionFinalRects");
    QVERIFY(finalRects.contains(leftId));
    QCOMPARE(finalRects.value(rightId).toRectF(), QRectF(rightFinal));
    const QRectF removedTarget = finalRects.value(leftId).toRectF();
    // The empty pane collapses toward its outer left edge while the right
    // neighbour grows leftwards over the old space.
    QCOMPARE(removedTarget.width(), 0.0);
    QVERIFY(qAbs(removedTarget.x() - leftOld.left()) < 0.01);
    QCOMPARE(removedTarget.height(), qreal(leftOld.height()));
    const QVariantMap from = layoutTransitionMap(overlay, "layoutTransitionFromRects");
    QCOMPARE(from.value(leftId).toRectF(), QRectF(leftOld));
    QCOMPARE(from.value(rightId).toRectF(), QRectF(rightOld));
    const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
    QCOMPARE(modes.value(leftId).toString(), QStringLiteral("snapshot"));
    QCOMPARE(modes.value(rightId).toString(), QStringLiteral("snapshot"));

    bool sawShrinkingEmptyPane = false;
    bool sawGrowingNeighbour = false;
    for (int i = 0; i < 200 && overlay->property("layoutTransitionActive").toBool(); ++i) {
        const QVariantMap current = layoutTransitionMap(overlay, "layoutTransitionRects");
        const QRectF emptyNow = current.value(leftId).toRectF();
        const QRectF neighbourNow = current.value(rightId).toRectF();
        if (emptyNow.width() > 0.5 && emptyNow.width() < leftOld.width() - 0.5)
            sawShrinkingEmptyPane = true;
        if (neighbourNow.width() > rightOld.width() + 0.5 &&
            neighbourNow.width() < rightFinal.width() - 0.5)
            sawGrowingNeighbour = true;
        QTest::qWait(5);
    }
    QVERIFY(sawShrinkingEmptyPane);
    QVERIFY(sawGrowingNeighbour);
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    QVERIFY(overlay->isHidden());
    QVERIFY(!workspace.pane(leftId));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!leftGuard);
    QCOMPARE(QRect(right->mapTo(&workspace, QPoint(0, 0)), right->size()), rightFinal);
}

void MyAdsTest::mergingTabCollapsesSourceAndCrossfadesTarget()
{
    WorkspaceWidget workspace;
    PaneWidget *left = workspace.rootPane();
    QVERIFY(workspace.fillPane(left, {.contentId = QStringLiteral("left_page"),
                                      .widget = new QLabel(QStringLiteral("left"))}));
    PaneWidget *right = workspace.split(left, Placement::Right);
    QVERIFY(workspace.fillPane(right, {.contentId = QStringLiteral("right_page"),
                                       .widget = new QLabel(QStringLiteral("right"))}));
    workspace.resize(800, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());

    const QString leftId = left->paneId();
    const QString rightId = right->paneId();
    const QRect leftOld(left->mapTo(&workspace, QPoint(0, 0)), left->size());
    const QRect rightOld(right->mapTo(&workspace, QPoint(0, 0)), right->size());
    QVERIFY(workspace.moveContent(leftId, QStringLiteral("left_page"), rightId, DropZone::Center));
    QCOMPARE(right->contentIds(), QStringList({QStringLiteral("right_page"),
                                               QStringLiteral("left_page")}));
    const QRect rightFinal(right->mapTo(&workspace, QPoint(0, 0)), right->size());
    QVERIFY(rightFinal.width() > rightOld.width());
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QVariantMap from = layoutTransitionMap(overlay, "layoutTransitionFromRects");
    const QVariantMap finalRects = layoutTransitionMap(overlay, "layoutTransitionFinalRects");
    QCOMPARE(from.value(leftId).toRectF(), QRectF(leftOld));
    QCOMPARE(from.value(rightId).toRectF(), QRectF(rightOld));
    QCOMPARE(finalRects.value(rightId).toRectF(), QRectF(rightFinal));
    const QRectF removedTarget = finalRects.value(leftId).toRectF();
    QCOMPARE(removedTarget.width(), 0.0);
    QVERIFY(qAbs(removedTarget.x() - leftOld.left()) < 0.01);
    const QStringList crossfades = overlay->property("layoutTransitionCrossfades").toStringList();
    QVERIFY(crossfades.contains(rightId));
    QVERIFY(!crossfades.contains(leftId));
    const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
    QCOMPARE(modes.value(leftId).toString(), QStringLiteral("snapshot"));
    QCOMPARE(modes.value(rightId).toString(), QStringLiteral("snapshot"));

    bool sawTargetIntermediate = false;
    for (int i = 0; i < 200 && overlay->property("layoutTransitionActive").toBool(); ++i) {
        const QVariantMap current = layoutTransitionMap(overlay, "layoutTransitionRects");
        const QRectF targetNow = current.value(rightId).toRectF();
        if (targetNow.width() > rightOld.width() + 0.5 &&
            targetNow.width() < rightFinal.width() - 0.5)
            sawTargetIntermediate = true;
        QTest::qWait(5);
    }
    QVERIFY(sawTargetIntermediate);
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    QVERIFY(!workspace.pane(leftId));
    QVERIFY(workspace.pane(rightId));
    QCOMPARE(right->contentIds(), QStringList({QStringLiteral("right_page"),
                                               QStringLiteral("left_page")}));
    QCOMPARE(QRect(right->mapTo(&workspace, QPoint(0, 0)), right->size()), rightFinal);
}

void MyAdsTest::heavyPageUsesPlaceholderTransition()
{
    WorkspaceWidget workspace;
    PaneWidget *left = workspace.rootPane();
    auto *heavy = new QLabel(QStringLiteral("heavy"));
    heavy->setProperty("myadsHeavyLayout", true);
    QVERIFY(workspace.fillPane(left, {.contentId = QStringLiteral("heavy_page"), .widget = heavy}));
    PaneWidget *right = workspace.split(left, Placement::Right);
    QVERIFY(workspace.fillPane(right, {.contentId = QStringLiteral("light_page"),
                                       .widget = new QLabel(QStringLiteral("light"))}));
    workspace.resize(900, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());

    const QString leftId = left->paneId();
    const QString rightId = right->paneId();
    PaneWidget *bottom = workspace.split(left, Placement::Bottom);
    QVERIFY(bottom);
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
    QCOMPARE(modes.value(leftId).toString(), QStringLiteral("placeholder"));
    QCOMPARE(modes.value(bottom->paneId()).toString(), QStringLiteral("snapshot"));
    QVERIFY(!modes.contains(rightId));
    QVERIFY(overlay->property("layoutTransitionCrossfades").toStringList().isEmpty());
    const QVariantMap from = layoutTransitionMap(overlay, "layoutTransitionFromRects");
    const QVariantMap finalRects = layoutTransitionMap(overlay, "layoutTransitionFinalRects");
    const QRectF leftFrom = from.value(leftId).toRectF();
    const QRectF leftTo = finalRects.value(leftId).toRectF();
    QVERIFY(leftTo.height() < leftFrom.height());
    bool sawIntermediate = false;
    for (int i = 0; i < 200 && overlay->property("layoutTransitionActive").toBool(); ++i) {
        const QRectF now = layoutTransitionMap(overlay, "layoutTransitionRects").value(leftId).toRectF();
        if (now.height() < leftFrom.height() - 0.5 && now.height() > leftTo.height() + 0.5)
            sawIntermediate = true;
        QTest::qWait(5);
    }
    QVERIFY(sawIntermediate);
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    QVERIFY(overlay->isHidden());
}

void MyAdsTest::heavyQrhiPagesUsePlaceholderWithoutGrabbing()
{
    const auto grabs = [](const PaneWidget *pane) {
        return pane->property("layoutSnapshotGrabCount").toInt();
    };
    const auto verifySplit = [&grabs](QWidget *content, const QString &expectedMode,
                                      bool expectGrab) {
        WorkspaceWidget workspace;
        PaneWidget *left = workspace.rootPane();
        QVERIFY(workspace.fillPane(left, {.contentId = QStringLiteral("page"), .widget = content}));
        PaneWidget *right = workspace.split(left, Placement::Right);
        QVERIFY(workspace.fillPane(right, {.contentId = QStringLiteral("light"),
                                           .widget = new QLabel(QStringLiteral("light"))}));
        workspace.resize(900, 600);
        workspace.show();
        QVERIFY(QTest::qWaitForWindowExposed(&workspace));
        QCoreApplication::processEvents();
        QWidget *overlay = layoutTransitionOverlay(workspace);
        QVERIFY(overlay);
        QVERIFY(!overlay->property("layoutTransitionActive").toBool());

        left->setProperty("layoutSnapshotGrabCount", 0);
        const QString leftId = left->paneId();
        PaneWidget *bottom = workspace.split(left, Placement::Bottom);
        QVERIFY(bottom);
        QVERIFY(overlay->property("layoutTransitionActive").toBool());
        const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
        QCOMPARE(modes.value(leftId).toString(), expectedMode);
        if (expectGrab) QVERIFY(grabs(left) > 0);
        else QCOMPARE(grabs(left), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    };

    // Real QRhiWidget root: before-capture, changed-pane and entering-pane branches.
    {
        // Before-capture branch: the old heavy pane becomes a placeholder.
        auto *root = new QRhiWidget;
        root->setApi(QRhiWidget::Api::Null);
        WorkspaceWidget workspace;
        PaneWidget *left = workspace.rootPane();
        QVERIFY(workspace.fillPane(left, {.contentId = QStringLiteral("rhi"), .widget = root}));
        PaneWidget *right = workspace.split(left, Placement::Right);
        QVERIFY(workspace.fillPane(right, {.contentId = QStringLiteral("light"),
                                           .widget = new QLabel(QStringLiteral("light"))}));
        workspace.resize(900, 600);
        workspace.show();
        QVERIFY(QTest::qWaitForWindowExposed(&workspace));
        QCoreApplication::processEvents();
        QWidget *overlay = layoutTransitionOverlay(workspace);
        QVERIFY(overlay);
        const QString leftId = left->paneId();
        left->setProperty("layoutSnapshotGrabCount", 0);
        PaneWidget *bottom = workspace.split(left, Placement::Bottom);
        QVERIFY(bottom);
        QVERIFY(overlay->property("layoutTransitionActive").toBool());
        const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
        QCOMPARE(modes.value(leftId).toString(), QStringLiteral("placeholder"));
        QCOMPARE(grabs(left), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    }
    {
        // Changed-pane branch: merging the heavy page into a light pane must not
        // grab the heavy content for the new snapshot. The one allowed grab is
        // the pre-change snapshot of the light pane.
        auto *root = new QRhiWidget;
        root->setApi(QRhiWidget::Api::Null);
        WorkspaceWidget workspace;
        PaneWidget *left = workspace.rootPane();
        QVERIFY(workspace.fillPane(left, {.contentId = QStringLiteral("rhi"), .widget = root}));
        PaneWidget *right = workspace.split(left, Placement::Right);
        QVERIFY(workspace.fillPane(right, {.contentId = QStringLiteral("light"),
                                           .widget = new QLabel(QStringLiteral("light"))}));
        workspace.resize(900, 600);
        workspace.show();
        QVERIFY(QTest::qWaitForWindowExposed(&workspace));
        QCoreApplication::processEvents();
        QWidget *overlay = layoutTransitionOverlay(workspace);
        QVERIFY(overlay);
        const QString leftId = left->paneId();
        const QString rightId = right->paneId();
        right->setProperty("layoutSnapshotGrabCount", 0);
        QVERIFY(workspace.moveContent(leftId, QStringLiteral("rhi"), rightId, DropZone::Center));
        QVERIFY(overlay->property("layoutTransitionActive").toBool());
        const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
        QCOMPARE(modes.value(rightId).toString(), QStringLiteral("placeholder"));
        QCOMPARE(grabs(right), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    }
    {
        // Entering-pane branch: splitting the heavy page into a new root pane
        // also avoids grabbing the heavy content.
        auto *root = new QRhiWidget;
        root->setApi(QRhiWidget::Api::Null);
        WorkspaceWidget workspace;
        PaneWidget *left = workspace.rootPane();
        QVERIFY(workspace.fillPane(left, {.contentId = QStringLiteral("rhi"), .widget = root}));
        workspace.resize(900, 600);
        workspace.show();
        QVERIFY(QTest::qWaitForWindowExposed(&workspace));
        QCoreApplication::processEvents();
        QWidget *overlay = layoutTransitionOverlay(workspace);
        QVERIFY(overlay);
        const QString leftId = left->paneId();
        left->setProperty("layoutSnapshotGrabCount", 0);
        QVERIFY(workspace.moveContent(leftId, QStringLiteral("rhi"), leftId, DropZone::RootBottom));
        PaneWidget *heavyPane = workspace.findPaneByContentId(QStringLiteral("rhi"));
        QVERIFY(heavyPane);
        QVERIFY(heavyPane != left);
        QVERIFY(overlay->property("layoutTransitionActive").toBool());
        const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
        QCOMPARE(modes.value(heavyPane->paneId()).toString(), QStringLiteral("placeholder"));
        QCOMPARE(grabs(left), 0);
        QCOMPARE(grabs(heavyPane), 0);
    }

    verifySplit(new NestedRhiPage, QStringLiteral("placeholder"), false);
    verifySplit(new QLabel(QStringLiteral("plain")), QStringLiteral("snapshot"), true);

    auto *marked = new QLabel(QStringLiteral("marked"));
    marked->setProperty("myadsHeavyLayout", true);
    verifySplit(marked, QStringLiteral("placeholder"), false);
}

void MyAdsTest::rootSplitRedistributesWorkspace()
{
    WorkspaceWidget workspace;
    PaneWidget *left = workspace.rootPane();
    QVERIFY(workspace.fillPane(left, {.contentId = QStringLiteral("moving_page"),
                                      .widget = new QLabel(QStringLiteral("moving"))}));
    PaneWidget *right = workspace.split(left, Placement::Right);
    QVERIFY(workspace.fillPane(right, {.contentId = QStringLiteral("right_page"),
                                       .widget = new QLabel(QStringLiteral("right"))}));
    workspace.resize(800, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());

    const QString leftId = left->paneId();
    const QString rightId = right->paneId();
    const QRect leftOld(left->mapTo(&workspace, QPoint(0, 0)), left->size());
    const QRect rightOld(right->mapTo(&workspace, QPoint(0, 0)), right->size());
    QVERIFY(workspace.moveContent(leftId, QStringLiteral("moving_page"), rightId, DropZone::RootBottom));
    PaneWidget *destination = workspace.findPaneByContentId(QStringLiteral("moving_page"));
    QVERIFY(destination);
    const QString destinationId = destination->paneId();
    QVERIFY(destinationId != leftId && destinationId != rightId);
    QVERIFY(!workspace.pane(leftId));
    const QRect rightFinal(right->mapTo(&workspace, QPoint(0, 0)), right->size());
    const QRect destinationFinal(destination->mapTo(&workspace, QPoint(0, 0)), destination->size());
    QVERIFY(destinationFinal.top() > rightFinal.top());
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
    QCOMPARE(modes.value(leftId).toString(), QStringLiteral("snapshot"));
    QCOMPARE(modes.value(rightId).toString(), QStringLiteral("snapshot"));
    QCOMPARE(modes.value(destinationId).toString(), QStringLiteral("snapshot"));
    const QVariantMap from = layoutTransitionMap(overlay, "layoutTransitionFromRects");
    const QVariantMap finalRects = layoutTransitionMap(overlay, "layoutTransitionFinalRects");
    QCOMPARE(from.value(leftId).toRectF(), QRectF(leftOld));
    QCOMPARE(from.value(rightId).toRectF(), QRectF(rightOld));
    QCOMPARE(finalRects.value(rightId).toRectF(), QRectF(rightFinal));
    // The new root pane grows up from the bottom workspace edge.
    const QRectF destinationFrom = from.value(destinationId).toRectF();
    const QRectF destinationTo = finalRects.value(destinationId).toRectF();
    QCOMPARE(destinationFrom.height(), 0.0);
    QVERIFY(qAbs(destinationFrom.bottom() - destinationTo.bottom()) < 0.01);
    QVERIFY(qAbs(destinationFrom.width() - destinationTo.width()) < 0.01);
    QVERIFY(qAbs(destinationFrom.x() - destinationTo.x()) < 0.01);
    const QRectF removedTarget = finalRects.value(leftId).toRectF();
    QCOMPARE(removedTarget.width(), 0.0);
    QVERIFY(qAbs(removedTarget.x() - leftOld.left()) < 0.01);
    // Every previously visible pane participates in the redistribution.
    QCOMPARE(finalRects.size(), 3);

    bool sawRightIntermediate = false;
    bool sawDestinationIntermediate = false;
    for (int i = 0; i < 200 && overlay->property("layoutTransitionActive").toBool(); ++i) {
        const QVariantMap current = layoutTransitionMap(overlay, "layoutTransitionRects");
        const QRectF rightNow = current.value(rightId).toRectF();
        const QRectF destinationNow = current.value(destinationId).toRectF();
        if (rightNow.width() > rightOld.width() + 0.5 &&
            rightNow.width() < rightFinal.width() - 0.5)
            sawRightIntermediate = true;
        if (destinationNow.height() > 0.5 &&
            destinationNow.height() < destinationFinal.height() - 0.5)
            sawDestinationIntermediate = true;
        QTest::qWait(5);
    }
    QVERIFY(sawRightIntermediate);
    QVERIFY(sawDestinationIntermediate);
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    QVERIFY(overlay->isHidden());
    QCOMPARE(QRect(right->mapTo(&workspace, QPoint(0, 0)), right->size()), rightFinal);
    QCOMPARE(QRect(destination->mapTo(&workspace, QPoint(0, 0)), destination->size()),
             destinationFinal);
}

void MyAdsTest::consecutiveSplitsRestartTransitionFromCommittedLayout()
{
    WorkspaceWidget workspace;
    workspace.resize(800, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    PaneWidget *root = workspace.rootPane();
    QVERIFY(workspace.fillPane(root, {.contentId = QStringLiteral("page"),
                                      .widget = new QLabel(QStringLiteral("page"))}));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);

    PaneWidget *right = workspace.split(root, Placement::Right);
    QVERIFY(right);
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QString rootId = root->paneId();
    const QString rightId = right->paneId();
    const QVariantMap firstFinal = layoutTransitionMap(overlay, "layoutTransitionFinalRects");
    QVERIFY(firstFinal.contains(rootId) && firstFinal.contains(rightId));

    // Interrupt with a second split: the new transition starts from the
    // already-committed geometry of the first one.
    PaneWidget *bottom = workspace.split(right, Placement::Bottom);
    QVERIFY(bottom);
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QString bottomId = bottom->paneId();
    const QVariantMap secondFrom = layoutTransitionMap(overlay, "layoutTransitionFromRects");
    QCOMPARE(secondFrom.value(rightId).toRectF(), firstFinal.value(rightId).toRectF());
    QVERIFY(secondFrom.contains(bottomId));
    QCOMPARE(secondFrom.value(bottomId).toRectF().height(), 0.0);
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    QCOMPARE(workspace.layoutTree().paneIds().size(), 3);
    QVERIFY(overlay->isHidden());
    QCOMPARE(layoutTransitionMap(overlay, "layoutTransitionFinalRects").value(bottomId).toRectF(),
             QRectF(QRect(bottom->mapTo(&workspace, QPoint(0, 0)), bottom->size())));
}

void MyAdsTest::batchedSplitsAnimateSingleTransition()
{
    WorkspaceWidget workspace;
    workspace.resize(800, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    PaneWidget *root = workspace.rootPane();
    QVERIFY(workspace.fillPane(root, {.contentId = QStringLiteral("page"),
                                      .widget = new QLabel(QStringLiteral("page"))}));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    const QRect rootOld(root->mapTo(&workspace, QPoint(0, 0)), root->size());

    workspace.beginLayoutUpdate();
    PaneWidget *right = workspace.split(root, Placement::Right);
    PaneWidget *bottom = workspace.split(right, Placement::Bottom);
    QVERIFY(right);
    QVERIFY(bottom);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());
    workspace.endLayoutUpdate();
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QString rootId = root->paneId();
    const QStringList ids = overlay->property("layoutTransitionPaneIds").toStringList();
    QCOMPARE(ids.size(), 3);
    QVERIFY(ids.contains(rootId));
    QVERIFY(ids.contains(right->paneId()));
    QVERIFY(ids.contains(bottom->paneId()));
    const QVariantMap from = layoutTransitionMap(overlay, "layoutTransitionFromRects");
    QCOMPARE(from.value(rootId).toRectF(), QRectF(rootOld));
    QCOMPARE(from.value(right->paneId()).toRectF().width(), 0.0);
    QCOMPARE(from.value(bottom->paneId()).toRectF().height(), 0.0);
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1000);
    const QVariantMap finalRects = layoutTransitionMap(overlay, "layoutTransitionFinalRects");
    QCOMPARE(finalRects.value(rootId).toRectF(),
             QRectF(QRect(root->mapTo(&workspace, QPoint(0, 0)), root->size())));
    QCOMPARE(finalRects.value(right->paneId()).toRectF(),
             QRectF(QRect(right->mapTo(&workspace, QPoint(0, 0)), right->size())));
    QCOMPARE(finalRects.value(bottom->paneId()).toRectF(),
             QRectF(QRect(bottom->mapTo(&workspace, QPoint(0, 0)), bottom->size())));
}

void MyAdsTest::motionOffSkipsLayoutSnapshotsAndClearsOverlay()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    WorkspaceWidget workspace;
    workspace.resize(900, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    PaneWidget *root = workspace.rootPane();
    QVERIFY(workspace.fillPane(root, {.contentId = QStringLiteral("page"),
                                      .widget = new QLabel(QStringLiteral("page"))}));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);

    PaneWidget *right = workspace.split(root, Placement::Right);
    QVERIFY(right);
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    // Switching preference stops the old driver and clears the temporary overlay.
    Motion::setLevel(MotionLevel::Off);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());
    QVERIFY(overlay->isHidden());
    QCOMPARE(workspace.layoutTree().paneIds().size(), 2);

    for (auto *pane : workspace.panes())
        pane->setProperty("layoutSnapshotGrabCount", 0);
    PaneWidget *bottom = workspace.split(right, Placement::Bottom);
    QVERIFY(bottom);
    QCOMPARE(workspace.layoutTree().paneIds().size(), 3);
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());
    QVERIFY(overlay->isHidden());
    for (auto *pane : workspace.panes())
        QCOMPARE(pane->property("layoutSnapshotGrabCount").toInt(), 0);
    QCOMPARE(workspace.property("layoutSnapshotGrabCount").toInt(), 0);
    QCOMPARE(workspace.property("layoutSnapshotPhysicalPixels").toLongLong(), 0);
    QCOMPARE(workspace.property("layoutSnapshotPlaceholderCount").toInt(), 0);
    QCoreApplication::processEvents();
    QVERIFY(right->width() > 0 && right->height() > 0);
    QVERIFY(bottom->width() > 0 && bottom->height() > 0);
}

void MyAdsTest::splitSnapshotsScopeAffectedPanesAndBudget()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });

    for (const int paneCount : {2, 4, 8}) {
        WorkspaceWidget workspace;
        workspace.resize(1000, 700);
        workspace.show();
        QVERIFY(QTest::qWaitForWindowExposed(&workspace));
        QWidget *overlay = layoutTransitionOverlay(workspace);
        QVERIFY(overlay);
        PaneWidget *root = workspace.rootPane();
        QVERIFY(workspace.fillPane(root, {.contentId = QStringLiteral("page_0"),
                                          .widget = new QLabel(QStringLiteral("page 0"))}));
        QList<PaneWidget *> panes{root};
        for (int i = 1; i < paneCount; ++i) {
            PaneWidget *anchorPane = panes.at(panes.size() - 1);
            PaneWidget *created = workspace.split(
                anchorPane, (i % 2 == 1) ? Placement::Right : Placement::Bottom);
            QVERIFY(created);
            QVERIFY(workspace.fillPane(created, {
                .contentId = QStringLiteral("page_%1").arg(i),
                .widget = new QLabel(QStringLiteral("page %1").arg(i))}));
            panes.append(created);
            QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1500);
        }
        QCOMPARE(workspace.panes().size(), paneCount);
        QCoreApplication::processEvents();

        for (auto *pane : workspace.panes())
            pane->setProperty("layoutSnapshotGrabCount", 0);
        PaneWidget *target = panes.first();
        // Split in the opposite orientation from the target's parent splitter
        // so only the target and the entering pane are provably affected.
        PaneWidget *created = workspace.split(target, Placement::Bottom);
        QVERIFY(created);
        QVERIFY(overlay->property("layoutTransitionActive").toBool());
        const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
        QCOMPARE(modes.value(target->paneId()).toString(), QStringLiteral("snapshot"));
        QCOMPARE(modes.value(created->paneId()).toString(), QStringLiteral("snapshot"));
        QCOMPARE(modes.size(), 2);
        for (auto *pane : workspace.panes()) {
            if (pane == target || pane == created) continue;
            // Known unrelated panes in the 2/4/8-pane workspace are not grabbed.
            QCOMPARE(pane->property("layoutSnapshotGrabCount").toInt(), 0);
        }
        QVERIFY(target->property("layoutSnapshotGrabCount").toInt() > 0);
        QVERIFY(created->property("layoutSnapshotGrabCount").toInt() > 0);
        QCOMPARE(workspace.property("layoutSnapshotGrabCount").toInt(), 2);
        QCOMPARE(workspace.property("layoutSnapshotPlaceholderCount").toInt(), 0);
        const qint64 physical = workspace.property("layoutSnapshotPhysicalPixels").toLongLong();
        QVERIFY(physical > 0);
        QVERIFY(physical <= workspace.layoutSnapshotPixelBudget());
        QCOMPARE(workspace.property("layoutSnapshotBudgetPixels").toLongLong(),
                 WorkspaceWidget::DefaultLayoutSnapshotPixelBudget);
        QVERIFY(workspace.property("layoutSnapshotDurationMs").toLongLong() >= 0);
        qInfo().noquote() << QStringLiteral("layout snapshot scope panes=%1 grabs=%2 pixels=%3 placeholders=%4 durationMs=%5 budget=%6")
            .arg(paneCount + 1)
            .arg(workspace.property("layoutSnapshotGrabCount").toInt())
            .arg(physical)
            .arg(workspace.property("layoutSnapshotPlaceholderCount").toInt())
            .arg(workspace.property("layoutSnapshotDurationMs").toLongLong())
            .arg(workspace.layoutSnapshotPixelBudget());
        QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1500);
        QCOMPARE(workspace.layoutTree().paneIds().size(), paneCount + 1);
        QCOMPARE(QRect(target->mapTo(&workspace, QPoint(0, 0)), target->size()),
                 layoutTransitionMap(overlay, "layoutTransitionFinalRects")
                     .value(target->paneId()).toRectF().toRect());

        // A follow-up merge on the created pane keeps the normal final layout.
        QVERIFY(workspace.fillPane(created, {.contentId = QStringLiteral("merged"),
                                             .widget = new QLabel(QStringLiteral("merged"))}));
        QCoreApplication::processEvents();
        QVERIFY(workspace.moveContent(created->paneId(), QStringLiteral("merged"),
                                      target->paneId(), DropZone::Center));
        QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1500);
        QCOMPARE(workspace.layoutTree().paneIds().size(), paneCount);
        QVERIFY(workspace.findPaneByContentId(QStringLiteral("merged")) == target);
    }

    // Small budget: before+after combined cost exceeds the limit, so both
    // grabs fall back to themed placeholders and the final layout still commits.
    WorkspaceWidget workspace;
    workspace.resize(800, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    PaneWidget *root = workspace.rootPane();
    QVERIFY(workspace.fillPane(root, {.contentId = QStringLiteral("page"),
                                      .widget = new QLabel(QStringLiteral("page"))}));
    QCoreApplication::processEvents();
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    QCOMPARE(workspace.layoutSnapshotPixelBudget(), WorkspaceWidget::DefaultLayoutSnapshotPixelBudget);
    workspace.setLayoutSnapshotPixelBudget(64);
    QCOMPARE(workspace.layoutSnapshotPixelBudget(), qint64(64));
    root->setProperty("layoutSnapshotGrabCount", 0);
    PaneWidget *right = workspace.split(root, Placement::Right);
    QVERIFY(right);
    QVERIFY(overlay->property("layoutTransitionActive").toBool());
    const QVariantMap modes = layoutTransitionMap(overlay, "layoutTransitionModes");
    for (auto it = modes.cbegin(); it != modes.cend(); ++it)
        QCOMPARE(it.value().toString(), QStringLiteral("placeholder"));
    QCOMPARE(modes.size(), 2);
    QCOMPARE(root->property("layoutSnapshotGrabCount").toInt(), 0);
    QCOMPARE(right->property("layoutSnapshotGrabCount").toInt(), 0);
    QCOMPARE(workspace.property("layoutSnapshotGrabCount").toInt(), 0);
    QCOMPARE(workspace.property("layoutSnapshotPhysicalPixels").toLongLong(), 0);
    QVERIFY(workspace.property("layoutSnapshotPlaceholderCount").toInt() >= 2);
    QCOMPARE(workspace.property("layoutSnapshotBudgetPixels").toLongLong(), qint64(64));
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1500);
    QCOMPARE(workspace.layoutTree().paneIds().size(), 2);
    QCoreApplication::processEvents();
    QVERIFY(root->width() > 0 && right->width() > 0);

    // A moderate budget caps physical before+after pixels instead of exceeding it.
    workspace.setLayoutSnapshotPixelBudget(5'000'000);
    QList<PaneWidget *> panes = workspace.panes();
    for (auto *pane : panes) pane->setProperty("layoutSnapshotGrabCount", 0);
    PaneWidget *bottom = workspace.split(panes.first(), Placement::Bottom);
    QVERIFY(bottom);
    const qint64 used = workspace.property("layoutSnapshotPhysicalPixels").toLongLong();
    QVERIFY(used <= 5'000'000);
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("layoutTransitionActive").toBool(), 1500);
}

void MyAdsTest::motionTiersDropPreviewTabsAndBatchedSplit()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });

    WorkspaceWidget workspace;
    workspace.resize(900, 600);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));
    PaneWidget *root = workspace.rootPane();
    QVERIFY(workspace.fillPane(root, {.contentId = QStringLiteral("page"),
                                      .widget = new QLabel(QStringLiteral("page"))}));
    QCoreApplication::processEvents();
    QWidget *preview = nullptr;
    for (QWidget *child : workspace.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        if (child->objectName().isEmpty() && child->testAttribute(Qt::WA_TransparentForMouseEvents))
            preview = child;
    if (!preview) {
        for (QWidget *child : workspace.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
            if (child->testAttribute(Qt::WA_TransparentForMouseEvents)
                && child->property("previewOpacity").isValid()) preview = child;
    }
    QVERIFY(preview);
    const auto runningPreviewAnimations = [preview] {
        int count = 0;
        for (auto *animation : preview->findChildren<QVariantAnimation *>()) {
            if (animation->state() == QAbstractAnimation::Running) {
                ++count;
                if (animation->duration() > 100) return 1000;
            }
        }
        return count;
    };

    // Full starts its preview transition; switching to Reduced/Off cancels the
    // old tween and settles on the current static target.
    workspace.showDropPreview(root, DropZone::Left);
    QVERIFY(preview->property("previewTransitionActive").toBool());
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(!preview->property("previewTransitionActive").toBool());
    QCOMPARE(preview->property("previewOpacity").toReal(), 1.0);
    QCOMPARE(preview->property("previewDisplayRect").toRectF(),
             QRectF(preview->property("previewRect").toRect()));
    QVERIFY(runningPreviewAnimations() == 0);
    workspace.hideDropPreview();

    // Reduced follows with a short feedback (<=100ms), not a full 120ms tween.
    Motion::setLevel(MotionLevel::Reduced);
    workspace.showDropPreview(root, DropZone::Center);
    if (preview->property("previewTransitionActive").toBool()) {
        const int running = runningPreviewAnimations();
        QVERIFY(running >= 0 && running <= 4);
        QTRY_VERIFY_WITH_TIMEOUT(!preview->property("previewTransitionActive").toBool(), 1000);
    }
    QCOMPARE(preview->property("previewDisplayRect").toRectF(),
             QRectF(preview->property("previewRect").toRect()));
    workspace.hideDropPreview();

    // Off uses only the static drop target with no newly started animation.
    Motion::setLevel(MotionLevel::Off);
    const QRect paneArea(root->mapTo(&workspace, QPoint()), root->size());
    const QRect leftRect = WorkspaceWidget::previewRectForZone(paneArea, DropZone::Left);
    workspace.showDropPreview(root, DropZone::Left);
    QVERIFY(preview->isVisible());
    QVERIFY(!preview->property("previewTransitionActive").toBool());
    QCOMPARE(preview->property("previewOpacity").toReal(), 1.0);
    QCOMPARE(preview->property("previewRect").toRect(), leftRect);
    QCOMPARE(preview->property("previewDisplayRect").toRectF(), QRectF(leftRect));
    QVERIFY(runningPreviewAnimations() == 0);
    workspace.hideDropPreview();

    // Batched split: Full batch begins, then switches Off before split. The
    // lazy capture path must also skip grabs and leave no overlay, while the
    // final layout still applies.
    Motion::setLevel(MotionLevel::Full);
    QWidget *overlay = layoutTransitionOverlay(workspace);
    QVERIFY(overlay);
    root->setProperty("layoutSnapshotGrabCount", 0);
    workspace.beginLayoutUpdate();
    Motion::setLevel(MotionLevel::Off);
    PaneWidget *right = workspace.split(root, Placement::Right);
    PaneWidget *bottom = workspace.split(right, Placement::Bottom);
    QVERIFY(right && bottom);
    QCOMPARE(root->property("layoutSnapshotGrabCount").toInt(), 0);
    QCOMPARE(right->property("layoutSnapshotGrabCount").toInt(), 0);
    QCOMPARE(workspace.property("layoutSnapshotGrabCount").toInt(), 0);
    QCOMPARE(workspace.property("layoutSnapshotPhysicalPixels").toLongLong(), 0);
    workspace.endLayoutUpdate();
    QVERIFY(!overlay->property("layoutTransitionActive").toBool());
    QVERIFY(overlay->isHidden());
    QCOMPARE(workspace.panes().size(), 3);
    QCoreApplication::processEvents();
    QVERIFY(root->width() > 0 && right->width() > 0 && bottom->height() > 0);

    // Tab reorder gestures obey Off/Reduced: Off applies the order immediately
    // without a reorder overlay; Reduced keeps only <=100ms animation feedback.
    PaneWidget *pane = root;
    QVERIFY(pane->addContent(QStringLiteral("second"), QStringLiteral("Second"), new QLabel));
    QVERIFY(pane->addContent(QStringLiteral("third"), QStringLiteral("Third"), new QLabel));
    workspace.resize(700, 420);
    QCoreApplication::processEvents();
    auto *bar = pane->findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    QVERIFY(bar);
    auto *reorder = bar->findChild<QWidget *>(QStringLiteral("MyAdsTabReorderAnimation"));
    QVERIFY(reorder);
    const auto dragTab = [bar](const QPoint &from, const QPoint &to, bool release) {
        QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, from);
        QMouseEvent move(QEvent::MouseMove, to, bar->mapToGlobal(to),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bar, &move);
        if (release) QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, to);
    };
    const int boundary = (bar->tabRect(0).center().x() + bar->tabRect(1).center().x()) / 2;
    const QPoint firstCenter = bar->tabRect(0).center();
    const QPoint pastSecond(boundary + 2, firstCenter.y());
    const QStringList beforeOrder = pane->contentIds();
    Motion::setLevel(MotionLevel::Off);
    dragTab(firstCenter, pastSecond, true);
    QVERIFY(pane->contentIds() != beforeOrder);
    QCOMPARE(reorder->property("reorderState").toString(), QStringLiteral("idle"));
    QVERIFY(!reorder->isVisible());

    const QStringList reducedBefore = pane->contentIds();
    Motion::setLevel(MotionLevel::Reduced);
    const int reducedBoundary = (bar->tabRect(0).center().x() + bar->tabRect(1).center().x()) / 2;
    const QPoint reducedFrom = bar->tabRect(0).center();
    const QPoint reducedTo(reducedBoundary + 2, reducedFrom.y());
    dragTab(reducedFrom, reducedTo, false);
    QVERIFY(pane->contentIds() != reducedBefore);
    if (reorder->isVisible()) {
        for (auto *animation : reorder->findChildren<QVariantAnimation *>())
            if (animation->state() == QAbstractAnimation::Running)
                QVERIFY(animation->duration() <= 100);
    }
    // Runtime switch during the drag/settle cancels it immediately.
    Motion::setLevel(MotionLevel::Off);
    QCOMPARE(reorder->property("reorderState").toString(), QStringLiteral("idle"));
    QVERIFY(!reorder->isVisible());
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, reducedTo);
}

void MyAdsTest::layoutPlaceholderDetectionNeedsNoWindow()
{
    // A real QRhiWidget with the Null backend, nested derived canvas, plain
    // widget and explicit markers are classified without creating/showing a
    // window or waiting for expose.
    auto *rootRhi = new QRhiWidget;
    rootRhi->setApi(QRhiWidget::Api::Null);
    QVERIFY(!rootRhi->windowHandle());
    QVERIFY(WorkspaceWidget::usesLayoutPlaceholder(rootRhi));

    NestedRhiPage nested;
    QVERIFY(!nested.windowHandle());
    QVERIFY(WorkspaceWidget::usesLayoutPlaceholder(&nested));

    QLabel plain(QStringLiteral("plain"));
    QVERIFY(!plain.windowHandle());
    QVERIFY(!WorkspaceWidget::usesLayoutPlaceholder(&plain));

    auto *marked = new QLabel(QStringLiteral("marked"));
    marked->setProperty("myadsHeavyLayout", true);
    QVERIFY(WorkspaceWidget::usesLayoutPlaceholder(marked));
    auto *transition = new QLabel(QStringLiteral("transition"));
    transition->setProperty("myadsLayoutTransition", QStringLiteral("placeholder"));
    QVERIFY(WorkspaceWidget::usesLayoutPlaceholder(transition));
    delete marked;
    delete transition;
    delete rootRhi;
}

QTEST_MAIN(MyAdsTest)
#include "MyAdsTest.moc"

