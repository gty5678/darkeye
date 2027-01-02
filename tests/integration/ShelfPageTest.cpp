#include "QtTestEntry.h"
#include "BuildIdentity.h"
#include "services/media/SpineThumbnail.h"

#include "darkeye_ui/theme/ThemeService.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/PrivateRepository.h"
#include "database/repositories/WorkRepository.h"
#include "database/repositories/PersonRepository.h"
#include "ui/components/DvdShelfView.h"
#include "ui/components/ShopSceneWidget.h"
#include "ui/components/FanartStripWidget.h"
#include "ui/components/WorkTagSelector.h"
#include "ui/components/WorkFilter.h"
#include "ui/pages/ShelfPage.h"
#include "settings/Settings.h"

#include <QAbstractButton>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QMessageBox>
#include <QAction>
#include <QContextMenuEvent>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QFileInfo>
#include <QFont>
#include <algorithm>
#include <cmath>
#include <functional>
#include <QSysInfo>
#include <QFile>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QToolButton>
#include <QWheelEvent>
#include <QTextCursor>
#include <QSqlQuery>
#include "dvd_scene/DvdSceneWidget.h"
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

template<typename T>
T *findWorkFilterControl(QWidget &page, const char *id)
{
    for (auto *control : page.findChildren<T *>())
        if (control->property("workControlId").toString() == QLatin1String(id))
            return control;
    return nullptr;
}

class ShelfPageTest final : public QObject
{
    Q_OBJECT

private slots:
    void overviewNavigatesFilteredShelf();
    void spineThumbnailsPersistAcrossReads();
    void initialOffsetFramesShelf_data();
    void initialOffsetFramesShelf();
    void filtersAndLoadsVirtualizedShelf();
    void themeChangesUseThemedEnvironmentBackground();
    void clickingDiscPlaysLinkedVideo();
    void nativeRenderingAndActions();
    void tagFiltersCurrentShelfAndNavigationFollowsHistory();
    void rightDragRotatesWithoutContextMenu();
    void wheelReturnDefersGraphRefresh();
    void existingShelfVisualProbe();
    void scrollPerformanceProbe();
    void formalHostVisualGate();
    void filtersByPrivateScope();
    void heartTogglesPersistedFavorite_data();
    void heartTogglesPersistedFavorite();
    void deletingExpandedWorkResetsScene_data();
    void deletingExpandedWorkResetsScene();
    void routeJumpReplacesAnAlreadyExpandedWork();
    void routeJumpKeepsExcludedWorksOutOfResults_data();
    void routeJumpKeepsExcludedWorksOutOfResults();

private:
    Q_INVOKABLE void captureVideoUrl(const QUrl &url) { m_openedVideo = url; }
    QUrl m_openedVideo;
};

void ShelfPageTest::spineThumbnailsPersistAcrossReads()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString source = temp.filePath("cover.png");
    const QDir cache(temp.filePath("cache"));
    QImage sleeve(200, 120, QImage::Format_RGB32);
    sleeve.fill(Qt::red);
    QVERIFY(sleeve.save(source));
    darkeye::ensureSpineThumbnail(source, cache.path());
    const auto files = cache.entryList(QDir::Files);
    QCOMPARE(files.size(), 1);
    QFile stored(cache.filePath(files.front()));
    QVERIFY(stored.open(QIODevice::ReadWrite));
    QVERIFY(stored.setFileTime(QDateTime::fromSecsSinceEpoch(1600000000), QFileDevice::FileModificationTime));
    stored.close();
    const auto timestamp = QFileInfo(stored).lastModified();
    QCOMPARE(darkeye::loadSpineThumbnail(source, cache.path()).pixelColor(0, 0), QColor(Qt::red));
    QCOMPARE(QFileInfo(stored).lastModified(), timestamp);
    QImage replacement(300, 160, QImage::Format_RGB32);
    replacement.fill(Qt::cyan);
    QVERIFY(replacement.save(source));
    QCOMPARE(darkeye::loadSpineThumbnail(source, cache.path()).pixelColor(0, 0), QColor(Qt::cyan));
    QCOMPARE(cache.entryList(QDir::Files), files);
}

void ShelfPageTest::overviewNavigatesFilteredShelf()
{
    QTemporaryDir covers;
    QVERIFY(covers.isValid());
    QImage cover(100, 67, QImage::Format_RGB32);
    cover.fill(Qt::green);
    {
        QPainter painter(&cover);
        painter.fillRect(QRect(47, 0, 6, 67), Qt::magenta);
    }
    QVERIFY(cover.save(covers.filePath("sample.png")));
    darkeye::DvdShelfView view({}, {}, covers.path(), {});
    view.resize(800, 600);
    view.show();
    QList<darkeye::WorkSummary> works;
    for (int i = 0; i < 300; ++i) {
        darkeye::WorkSummary work;
        work.id = i + 1;
        work.imageUrl = QStringLiteral("sample.png");
        works.append(work);
    }
    view.setWorks(works);
    auto *overview = view.findChild<QSlider *>();
    auto *scene = view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(overview && scene);
    QTRY_VERIFY(overview->isVisible());
    QCOMPARE(overview->orientation(), Qt::Horizontal);
    QTRY_COMPARE(scene->geometry(), view.contentsRect());
    QVERIFY(scene->geometry().contains(overview->geometry()));
    QCOMPARE(scene->geometry().bottom() - overview->geometry().bottom(), 2);
    QCOMPARE(view.childAt(overview->geometry().center()), overview);
    QCOMPARE(overview->maximum(), 299);
    QTest::mouseClick(overview, Qt::LeftButton, {}, QPoint(overview->width() - 1, 5));
    QVERIFY(qAbs(view.shelfOffset() - 299 * 0.0145) < 0.0001);
    // The overview strip asynchronously renders spine thumbnails; wait for
    // its published readiness state instead of sampling rendered pixels.
    QTRY_VERIFY(overview->property("stripReady").toBool());
    QVERIFY(overview->width() > 0 && overview->height() > 0);
    // Resizing must keep the published strip available through every repaint.
    for (int width : {840, 760, 800}) {
        view.resize(width, 600);
        QCOMPARE(overview->width(), width - 4);
        overview->repaint();
        QVERIFY(overview->property("stripReady").toBool());
    }
    const QPoint right(overview->width() - 2, overview->height() / 2);
    QTest::mousePress(overview, Qt::LeftButton, {}, right);
    QTest::mouseMove(overview, overview->rect().center());
    QTest::mouseRelease(overview, Qt::LeftButton, {}, overview->rect().center());
    QVERIFY(qAbs(overview->value() - 150) <= 2);
    scene->scrollToIndex(73);
    QCOMPARE(overview->value(), 73);
    auto *canvas = scene->renderWidget();
    QTest::keyClick(canvas, Qt::Key_Right);
    QTRY_COMPARE(overview->value(), 74);
    QTest::keyClick(canvas, Qt::Key_Left);
    QTRY_COMPARE(overview->value(), 73);
    QTest::keyClick(canvas, Qt::Key_Home);
    QTRY_COMPARE(overview->value(), 0);
    QTest::keyClick(canvas, Qt::Key_End);
    QTRY_COMPARE(overview->value(), 299);

    view.setWorks(works.mid(0, 12));
    QCOMPARE(overview->maximum(), 11);
    QTRY_COMPARE(overview->width(), 48);
    QCOMPARE(overview->geometry().center().x(), view.rect().center().x());
    view.resize(1000, 600);
    QTRY_COMPARE(overview->geometry().center().x(), view.rect().center().x());
    QCOMPARE(overview->width(), 48);
    view.setWorks(works);
    QTRY_COMPARE(overview->width(), view.width() - 4);
    QTRY_VERIFY(overview->property("stripReady").toBool());
    QImage replacement(200, 120, QImage::Format_RGB32);
    replacement.fill(Qt::cyan);
    QVERIFY(replacement.save(covers.filePath("sample.png")));
    view.setWorks(works);
    // This replacement has a three-slot aspect ratio. All 300 items share the file.
    QCOMPARE(scene->items().first().caseSize, darkeye::dvd_scene::CaseSize::Triple);
    QVERIFY(qAbs(scene->offsetAt(299) - (299 * 0.0395 + 0.0125)) < 0.0001);
    // Replacing the cover invalidates the strip; it republishes readiness
    // after regenerating the visible spine thumbnails.
    QTRY_VERIFY(overview->property("stripReady").toBool());

    view.resize(1100, 600);
    QTRY_VERIFY(scene->canExpand());
    const QPoint dragStart(overview->width() - 2, overview->height() / 2);
    QVERIFY(view.openWork(300));
    QTRY_VERIFY(scene->isFullyExpanded());
    QVERIFY(overview->isEnabled());
    QCOMPARE(view.childAt(overview->geometry().topLeft() + dragStart), overview);
    QTest::mousePress(overview, Qt::LeftButton, {}, dragStart);
    QVERIFY(scene->isExpanded());
    QTest::mouseMove(overview, overview->rect().center());
    QVERIFY(!scene->isExpanded());
    QVERIFY(qAbs(overview->value() - 150) <= 2);
    const QPoint left(overview->width() / 4, dragStart.y());
    QTest::mouseMove(overview, left);
    QTest::mouseRelease(overview, Qt::LeftButton, {}, left);
    QVERIFY(qAbs(overview->value() - 75) <= 2);
    QTRY_VERIFY(scene->selectedId().isEmpty());
    QVERIFY(qAbs(view.shelfOffset() - (overview->value() * 0.0395 + 0.0125)) < 0.0001);

    view.setWorks({});
    QVERIFY(overview->isHidden());
}

void ShelfPageTest::themeChangesUseThemedEnvironmentBackground()
{
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::DvdShelfView view({}, {}, {}, {});
    view.bindTheme(themes);
    view.resize(640, 400);
    view.show();
    auto *scene = view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene);
    auto *renderer = scene->renderWidget();
    QVERIFY(renderer->lighting().environmentBackground);
    QVERIFY(renderer->lighting().toneMapping);
    QVERIFY(!renderer->lighting().displayClearColor);
    const QString lightEnvironment = renderer->environmentSource();
    QVERIFY(!lightEnvironment.isEmpty());
    QVERIFY(lightEnvironment.endsWith(QStringLiteral("lebombo_1k.hdr"), Qt::CaseInsensitive));
    QVERIFY(renderer->clearColor().isValid());
    for (const auto theme : {darkeye::ThemeId::Green, darkeye::ThemeId::Dark, darkeye::ThemeId::Light}) {
        QVERIFY(themes.setTheme(theme));
        QVERIFY(renderer->lighting().environmentBackground);
        const QString environment = renderer->environmentSource();
        // Dark uses the fireplace HDR. Light and Green share the Lebombo HDR.
        if (theme == darkeye::ThemeId::Dark) {
            QVERIFY(!environment.isEmpty());
            QVERIFY(environment.endsWith(QStringLiteral("fireplace_1k.hdr"), Qt::CaseInsensitive));
            QVERIFY(environment != lightEnvironment);
        } else {
            QCOMPARE(environment, lightEnvironment);
        }
    }
}

void ShelfPageTest::wheelReturnDefersGraphRefresh()
{
    darkeye::DvdShelfView view({}, {}, {}, {});
    darkeye::WorkSummary work;
    work.id = 1;
    darkeye::WorkSummary nextWork;
    nextWork.id = 2;
    view.setWorks({work, nextWork});
    view.resize(1280, 800);
    view.show();
    auto *scene = view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene);
    QVERIFY(view.openWork(work.id));
    QTRY_VERIFY(scene->isFullyExpanded());
    QCOMPARE(view.focusedWorkId(), work.id);

    auto *renderer = scene->renderWidget();
    scene->setMotionRenderPixelBudget(640*400);
    QTRY_VERIFY(renderer->fixedColorBufferSize().isEmpty());
    QSignalSpy graphContext(&view, &darkeye::DvdShelfView::graphContextChanged);
    qint64 selectedAtRefresh = work.id;
    connect(&view, &darkeye::DvdShelfView::graphContextChanged, &view, [&] {
        selectedAtRefresh = view.currentWorkId();
    });
    const QPoint center = renderer->rect().center();
    QWheelEvent wheel(center, renderer->mapToGlobal(center), {}, {0, -120},
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(renderer, &wheel);
    QVERIFY(view.isReturningToShelf());
    QVERIFY(scene->shelfTargetOffset() > 0);
    QCOMPARE(view.focusedWorkId(), 0);
    QCOMPARE(graphContext.count(), 0);
    QTRY_COMPARE(graphContext.count(), 1);
    QCOMPARE(selectedAtRefresh, 0);
    QVERIFY(!view.isReturningToShelf());
    QTRY_COMPARE(scene->shelfOffset(),scene->shelfTargetOffset());
    QTRY_VERIFY(renderer->fixedColorBufferSize().isEmpty());
}

void ShelfPageTest::rightDragRotatesWithoutContextMenu()
{
    darkeye::DvdShelfView view({}, {}, {}, {});
    darkeye::WorkSummary work;
    work.id=1;
    view.setWorks({work});
    QVERIFY(view.openWork(1));
    auto *scene=view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene);
    auto *menu=view.findChild<QMenu *>("ShelfContextMenu");
    QVERIFY(menu);
    // Cocoa can request a context menu immediately on right-button press.
    // Only a stationary right click should open the context menu.
    auto *canvas=scene->renderWidget();
    QSignalSpy menuOpened(menu,&QMenu::aboutToShow);
    const QPoint press(100,100);
    QTest::mousePress(canvas,Qt::RightButton,Qt::NoModifier,press);
    QContextMenuEvent mouseContext(QContextMenuEvent::Mouse,press,canvas->mapToGlobal(press));
    QTimer::singleShot(0,menu,&QMenu::hide); // Keep a regression from blocking the test.
    QApplication::sendEvent(canvas,&mouseContext);
    QCOMPARE(menuOpened.count(),0);
    const auto beforeRotation=canvas->camera().yaw;
    const QPoint dragged=press+QPoint(QApplication::startDragDistance()+30,0);
    QMouseEvent move(QEvent::MouseMove,dragged,canvas->mapToGlobal(dragged),
                     Qt::NoButton,Qt::RightButton,Qt::NoModifier);
    QApplication::sendEvent(canvas,&move);
    QTest::mouseRelease(canvas,Qt::RightButton,Qt::NoModifier,dragged);
    QApplication::processEvents();
    QVERIFY(canvas->camera().yaw<beforeRotation);
    QCOMPARE(menuOpened.count(),0);
    // A stationary click still opens exactly one menu after release.
    QTest::mousePress(canvas,Qt::RightButton,Qt::NoModifier,press);
    QApplication::sendEvent(canvas,&mouseContext);
    QTest::mouseRelease(canvas,Qt::RightButton,Qt::NoModifier,press);
    QTimer::singleShot(0,menu,&QMenu::hide);
    QApplication::processEvents();
    QCOMPARE(menuOpened.count(),1);
}

void ShelfPageTest::initialOffsetFramesShelf_data()
{
    QTest::addColumn<int>("workCount");
    QTest::addColumn<int>("viewportWidth");
    QTest::newRow("empty") << 0 << 1200;
    QTest::newRow("single") << 1 << 1200;
    QTest::newRow("short-shelf") << 8 << 1200;
    QTest::newRow("fits-wide-screen") << 30 << 1200;
    QTest::newRow("fills-narrow-screen") << 30 << 600;
    QTest::newRow("virtualized-shelf") << 100 << 1200;
}

void ShelfPageTest::initialOffsetFramesShelf()
{
    QFETCH(int, workCount);
    QFETCH(int, viewportWidth);
    darkeye::DvdShelfView view({}, {}, {}, {});
    for (const auto *widget : view.findChildren<QWidget *>())
        QVERIFY(!widget->inherits("QQuickWidget"));
    auto *scene=view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene != nullptr);
    view.setFixedSize(viewportWidth, 600);
    view.show();
    QTest::qWait(100);
    QList<darkeye::WorkSummary> works;
    for (int index = 0; index < workCount; ++index)
    {
        darkeye::WorkSummary work;
        work.id = index + 1;
        works.append(work);
    }
    view.setWorks(works);
    QTest::qWait(100);
    QCOMPARE(view.shelfTargetOffset(), view.shelfOffset());
    QCOMPARE(scene->itemCount(),workCount);
    QVERIFY(scene->visibleItemCount()<=60);
    if (workCount == 0)
    {
        QCOMPARE(view.shelfOffset(), 0.0);
        return;
    }
    auto projectX = [scene](qreal x) {
        const auto p=scene->renderWidget()->camera().project(QVector3D(float(x-scene->shelfOffset()),0.1f,0),scene->renderWidget()->size());
        return p?p->x():qQNaN();
    };
    const qreal left = projectX(-0.0067071);
    const qreal right = projectX((workCount - 1) * 0.0145 + 0.0067071);
    const qreal actualWidth = scene->renderWidget()->width();
    if (right <= actualWidth + 0.1)
        QVERIFY(qAbs(left + right - actualWidth) < 0.2);
    else
        QVERIFY(qAbs(left) < 0.2);

    // A wider first layout must reframe the collection while it is still
    // untouched. Explicit scrolling then preserves the offset across resizes.
    view.setFixedSize(2400, 600);
    QTest::qWait(100);
    const qreal wideLeft = projectX(-0.0067071);
    const qreal wideRight = projectX((workCount - 1) * 0.0145 + 0.0067071);
    QVERIFY(qAbs(wideLeft + wideRight - scene->renderWidget()->width()) < 0.2 || qAbs(wideLeft) < 0.2);
    view.setShelfOffset(view.shelfOffset());
    const qreal scrolledOffset = view.shelfOffset();
    view.setFixedSize(600, 600);
    QCOMPARE(view.shelfOffset(), scrolledOffset);
    view.setWorks(works.mid(0, 1));
    QCOMPARE(view.shelfOffset(), 0.0);
}

void ShelfPageTest::filtersAndLoadsVirtualizedShelf()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(temporaryDirectory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    darkeye::WorkRepository repository(connection.database());
    darkeye::Work first;
    first.serialNumber = QStringLiteral("SHELF-001");
    first.chineseTitle = QStringLiteral("书架目标");
    first.notes = QStringLiteral("保留");
    QVERIFY(repository.insertComplete(first, {}, {}, {}, &error).has_value());
    darkeye::Work second;
    second.serialNumber = QStringLiteral("SHELF-002");
    second.chineseTitle = QStringLiteral("另一作品");
    QVERIFY(repository.insertComplete(second, {}, {}, {}, &error).has_value());

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::ShelfPage page(connection.database(), {}, themes);
    page.initialize();
    page.resize(1280,800);
    page.show();
    page.findChild<darkeye::WorkTagSelector *>()->clearSelection();
    page.refresh();
    auto *count = findWorkFilterControl<QLabel>(page, "WorkCountLabel");
    auto *view = page.findChild<darkeye::DvdShelfView *>(QStringLiteral("DvdShelfView"));
    auto *serial = page.findChild<QLineEdit *>();
    QVERIFY(count != nullptr);
    QVERIFY(view != nullptr);
    QVERIFY(serial != nullptr);
    for (const auto *widget : view->findChildren<QWidget *>())
        QVERIFY(!widget->inherits("QQuickWidget"));
    auto *scene=view->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene != nullptr);
    QCOMPARE(scene->itemCount(),2);
    QCOMPARE(count->text(), QStringLiteral("过滤总数:2"));

    serial->setText(QStringLiteral("002"));
    QTRY_COMPARE(count->text(), QStringLiteral("过滤总数:1"));

    auto *filter = page.findChild<darkeye::WorkFilter *>();
    QVERIFY(filter && filter->isHidden());
    QCOMPARE(serial->text(), QStringLiteral("002"));

    darkeye::Work third;
    third.serialNumber = QStringLiteral("NEW-002");
    QVERIFY(repository.insertComplete(third, {}, {}, {}, &error).has_value());
    QCOMPARE(scene->itemCount(), 1);
    page.refreshManually();
    QCOMPARE(scene->itemCount(), 2);
    QCOMPARE(serial->text(), QStringLiteral("002"));
}

void ShelfPageTest::clickingDiscPlaysLinkedVideo()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto previousDataDir = qgetenv("DARKEYE_DATA_DIR");
    QVERIFY(qputenv("DARKEYE_DATA_DIR", QFile::encodeName(directory.path())));
    const auto restoreDataDir = qScopeGuard([previousDataDir] {
        if (previousDataDir.isNull()) qunsetenv("DARKEYE_DATA_DIR");
        else qputenv("DARKEYE_DATA_DIR", previousDataDir);
    });
    const auto videoPath = directory.filePath("local-video.mp4");
    QFile video(videoPath);
    QVERIFY(video.open(QIODevice::WriteOnly));
    video.close();

    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath("public.db"), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    darkeye::Work work;
    work.serialNumber = QStringLiteral("DISC-001");
    work.videoUrl = videoPath;
    const auto id = darkeye::WorkRepository(connection.database()).insertComplete(work, {}, {}, {}, &error);
    QVERIFY2(id.has_value(), qPrintable(error));

    darkeye::ThemeService themes(*qApp);
    darkeye::ShelfPage page(connection.database(), {}, themes, directory.path(), {});
    page.resize(1000, 600);
    page.initialize();
    page.show();
    QVERIFY(page.showWork(*id));
    auto *scene = page.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene);
    QTRY_VERIFY(scene->isFullyExpanded());
    const auto disc = scene->selectedDiscCenter();
    QVERIFY(disc);
    auto *canvas = scene->renderWidget();
    const auto click = disc->toPoint() + QPoint(20, -30);
    QCOMPARE(page.childAt(canvas->mapTo(&page, click)), canvas);

    m_openedVideo.clear();
    QDesktopServices::setUrlHandler(QStringLiteral("file"), this, "captureVideoUrl");
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, click);
    QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    QCOMPARE(m_openedVideo, QUrl::fromLocalFile(videoPath));
    QVERIFY(scene->isFullyExpanded());
}

void ShelfPageTest::nativeRenderingAndActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage cover(4096,2560,QImage::Format_RGBA8888);
    cover.fill(QColor("#c45b35"));
    {
        QPainter painter(&cover);
        painter.setPen(Qt::white);
        painter.setFont(QFont(QStringLiteral("Arial"),80,QFont::Bold));
        painter.drawText(QRect(2048,0,2048,2560),Qt::AlignCenter,QStringLiteral("HIGH RESOLUTION\nCOVER 2048+"));
        painter.fillRect(QRect(1952,0,200,2560),QColor("#163953"));
        const QString spine=QStringLiteral("SPINE 1024");
        for(int i=0;i<spine.size();++i)
            painter.drawText(QRect(1952,120+i*220,200,220),Qt::AlignCenter,spine.mid(i,1));
    }
    const auto sourceCover=qEnvironmentVariable("DARKEYE_SHELF_TEST_COVER");
    if(!sourceCover.isEmpty()) QVERIFY(cover.load(sourceCover));
    QVERIFY(cover.save(directory.filePath("cover.jpg"),"JPG",95));
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath("public.db"),false,&error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection,darkeye::DatabaseKind::Public,&error));
    darkeye::WorkRepository repository(connection.database());
    darkeye::Work work;
    work.serialNumber=QStringLiteral("NATIVE-001");
    work.chineseTitle=QStringLiteral("原生书架渲染验证");
    work.chineseStory=QStringLiteral("这段简介应显示在展开的盒盖内，跟随 DVD 位置，而不是弹出右侧详情栏。");
    work.releaseDate=QStringLiteral("2026-10-23");
    work.director=QStringLiteral("测试导演");
    work.imageUrl=QStringLiteral("cover.jpg");
    work.fanartJson=darkeye::FanartStripWidget::toJson({
        {"https://example.invalid/1.jpg",{},{}},{"https://example.invalid/2.jpg",{},{}},
        {"https://example.invalid/3.jpg",{},{}}});
    darkeye::PersonRepository people(connection.database());
    const auto actress=people.create(darkeye::PersonKind::Actress,QStringLiteral("测试女优"),{},&error);
    const auto actor=people.create(darkeye::PersonKind::Actor,QStringLiteral("测试男优"),{},&error);
    QVERIFY(actress); QVERIFY(actor);
    QSqlQuery tag(connection.database());
    QVERIFY(tag.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES('展示标签')")));
    const auto tagId=tag.lastInsertId().toLongLong();
    const auto id=repository.insertComplete(work,{*actress},{*actor},{tagId},&error);
    QVERIFY(id.has_value());
    auto *application=qobject_cast<QApplication *>(QCoreApplication::instance());
    darkeye::ThemeService themes(*application);
    darkeye::ShelfPage page(connection.database(),{},themes,directory.path(),{});
    page.setFixedSize(1280,800);
    page.initialize(); page.show();
    auto *view=page.findChild<darkeye::DvdShelfView *>();
    QVERIFY(view);
    for (const auto *widget : view->findChildren<QWidget *>())
        QVERIFY(!widget->inherits("QQuickWidget"));
    auto *scene=view->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene);
    // This test drives the scene API and overlay controls. Keep the physical
    // desktop pointer from injecting canvas selections during those checks.
    scene->renderWidget()->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *info=view->findChild<QScrollArea *>("ShelfCoverInfo");
    QVERIFY(info);
    auto *externalNavigation = view->findChild<QToolButton *>(QStringLiteral("ShelfExternalNavigation"));
    QVERIFY(externalNavigation);
    QVERIFY(!externalNavigation->isVisible());
    const int shelfWidth=scene->width();
    page.findChild<darkeye::WorkTagSelector *>()->clearSelection();
    QVERIFY(page.showWork(*id));
    QVERIFY(info->isHidden());
    QTRY_VERIFY(scene->isExpanded());
    QTRY_COMPARE(scene->pendingCovers(),0);
    QTest::qWait(550);
    QTRY_VERIFY(scene->isFullyExpanded());
    QTRY_VERIFY(info->isVisible());
    const auto discPoseMatches=[&](float angle) {
        for(const auto &part:scene->renderWidget()->scene()->renderItems()) {
            const auto *node=scene->renderWidget()->scene()->node(part.node);
            const auto *parent=node?scene->renderWidget()->scene()->node(node->parent):nullptr;
            if(parent && parent->name=="disc")
                return std::abs(QQuaternion::dotProduct(parent->transform.rotation,
                    QQuaternion::fromAxisAndAngle(1,0,0,angle)))>0.99999f;
        }
        return false;
    };
    QTRY_VERIFY(discPoseMatches(30));
    auto *coverActions=view->findChild<QWidget *>("ShelfCoverActions");
    QVERIFY(coverActions && coverActions->isVisible());
    const auto spineCenter=scene->selectedSpineCenter();
    QVERIFY(spineCenter);
    QVERIFY(QLineF(coverActions->geometry().center(),*spineCenter).length()<2);
    {
        const QByteArray previousDataDir = qgetenv("DARKEYE_DATA_DIR");
        qputenv("DARKEYE_DATA_DIR", QFile::encodeName(directory.path()));
        const auto restoreDataDir = qScopeGuard([previousDataDir] {
            if (previousDataDir.isNull())
                qunsetenv("DARKEYE_DATA_DIR");
            else
                qputenv("DARKEYE_DATA_DIR", previousDataDir);
        });
        QFile config(directory.filePath(QStringLiteral("crawler_nav_buttons.json")));
        QVERIFY(config.open(QIODevice::WriteOnly));
        const QByteArray contents = R"([{"name":"Test site","url":"https://example.invalid/{serial}"}])";
        QCOMPARE(config.write(contents), contents.size());
        config.close();

        QVERIFY(externalNavigation->isVisible());
        QTest::mouseClick(externalNavigation, Qt::LeftButton);
        auto *dialog = qobject_cast<QDialog *>(QApplication::activePopupWidget());
        QVERIFY(dialog && dialog->parentWidget() == view);
        QPushButton *site = nullptr;
        for (auto *button : dialog->findChildren<QPushButton *>()) {
            if (button->text() == QStringLiteral("Test site"))
                site = button;
        }
        QVERIFY(site);
        m_openedVideo.clear();
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "captureVideoUrl");
        const auto resetUrlHandler = qScopeGuard([] {
            QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
        });
        QTest::mouseClick(site, Qt::LeftButton);
        QCOMPARE(m_openedVideo, QUrl(QStringLiteral("https://example.invalid/") + work.serialNumber));
        const QPoint outside = page.mapFromGlobal(dialog->mapToGlobal(QPoint(-8, dialog->height() / 2)));
        QVERIFY(page.rect().contains(outside));
        QTest::mouseClick(page.windowHandle(), Qt::LeftButton, Qt::NoModifier, outside);
        QTRY_VERIFY(!QApplication::activePopupWidget());
    }
    const auto infoText=[&] {
        QString result;
        for(auto *label:info->findChildren<QLabel *>()) result+=label->text();
        for(auto *button:info->findChildren<QToolButton *>()) result+=button->text();
        return result;
    };
    const auto text=infoText();
    QVERIFY(text.contains(work.chineseTitle));
    QVERIFY(text.contains(work.chineseStory));
    QVERIFY(text.contains(work.serialNumber));
    QVERIFY(text.contains(QStringLiteral("测试女优")));
    QVERIFY(text.contains(QStringLiteral("测试男优")));
    QVERIFY(text.contains(QStringLiteral("展示标签")));
    QVERIFY(info->findChild<QToolButton *>("actress"+QString::number(*actress))->styleSheet().contains("background:#ffffff"));
    auto *fanart=view->findChild<QWidget *>("ShelfFanartOverlay");
    QVERIFY(fanart && fanart->isVisible());
    const auto front=scene->selectedFrontRect();
    QVERIFY(front);
    QVERIFY(front->adjusted(-1,-1,1,1).contains(info->geometry()));
    // Short native desktops may need the available cover height and scrolling.
    if (info->verticalScrollBar()->maximum()==0)
        QVERIFY(info->height()<front->height()*0.8);
    const auto clickLink=[&](const QString &label) {
        for(auto *button:info->findChildren<QToolButton *>()) {
            if(button->text()!=label) continue;
            if(!button->isVisible()) return false;
            QTest::mouseClick(button,Qt::LeftButton); return true;
        }
        return false;
    };
    QSignalSpy actressLink(&page,&darkeye::ShelfPage::actressRequested);
    QSignalSpy actorLink(&page,&darkeye::ShelfPage::actorRequested);
    QVERIFY(clickLink(QStringLiteral("测试女优")));
    QCOMPARE(actressLink.count(),1); QCOMPARE(actressLink.first().first().toLongLong(),*actress);
    QVERIFY(clickLink(QStringLiteral("测试男优")));
    QCOMPARE(actorLink.count(),1); QCOMPARE(actorLink.first().first().toLongLong(),*actor);
    {
        const auto previousLocale = qApp->property(darkeye::settings::activeInterfaceLocaleProperty);
        const auto restoreLocale = qScopeGuard([previousLocale, view] {
            qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, previousLocale);
            view->refresh_expanded_work_meta(0);
        });
        auto actressDetails = people.findDetails(darkeye::PersonKind::Actress, *actress, &error);
        QVERIFY2(actressDetails.has_value(), qPrintable(error));
        actressDetails->names.first().korean = QStringLiteral("여배우 이름");
        QVERIFY2(people.updateDetails(*actressDetails, &error), qPrintable(error));
        qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, QStringLiteral("ko"));
        view->refresh_expanded_work_meta(0);
        auto *chip = info->findChild<QToolButton *>("actress" + QString::number(*actress));
        QVERIFY(chip);
        QCOMPARE(chip->text(), QStringLiteral("여배우 이름"));
    }
    auto *title=info->findChild<QLabel *>("ShelfCoverTitle");
    QVERIFY(title && title->isVisible());
    QCOMPARE(title->cursor().shape(),Qt::ArrowCursor);
    // A metadata refresh replaces the scroll area's content. Wait for the
    // title to be laid out on the visible DVD front before forwarding a click.
    info->ensureWidgetVisible(title);
    QTRY_VERIFY(scene->isFullyExpanded() && title->visibleRegion().contains(title->rect().center()));
    const auto clickPoint = title->rect().center();
    const auto currentFront = scene->selectedFrontRect();
    QVERIFY(currentFront && currentFront->contains(
        scene->renderWidget()->mapFromGlobal(title->mapToGlobal(clickPoint))));
    QTest::mouseClick(title, Qt::LeftButton, Qt::NoModifier, clickPoint);
    QVERIFY(!scene->isExpanded());
    QVERIFY(info->isHidden());
    QTRY_VERIFY(scene->isNearlyClosed());
    scene->toggleOpen();
    QTRY_VERIFY(scene->isFullyExpanded());
    const auto image=scene->renderWidget()->grabFramebuffer();
    QVERIFY(!image.isNull());
    QVERIFY(scene->renderWidget()->lastError().isEmpty());
    QVERIFY(scene->renderWidget()->statistics().geometryCount>0);
    QCOMPARE(scene->renderWidget()->sampleCount(),1);
    QCOMPARE(scene->renderWidget()->statistics().samples,4);
    const auto lighting=scene->renderWidget()->lighting();
    QVERIFY(lighting.imageBasedLighting && lighting.ambientOcclusion && !lighting.shadows && lighting.toneMapping);
    QCOMPARE(lighting.environmentRotation,155.0f);
    QCOMPARE(lighting.exposure,0.95f);
    QCOMPARE(lighting.environmentIntensity,0.86f);
    QCOMPARE(lighting.aoRadius,0.006f);
    QCOMPARE(lighting.aoStrength,1.10f);
    QVERIFY(!lighting.keyLightCameraRelative);
    QVERIFY(lighting.keyLightDirection.x()<0 && lighting.keyLightDirection.y()>0 && lighting.keyLightDirection.z()>0);
    bool coverLoaded=false;
    int shellPanels=0;
    for(const auto &item:scene->renderWidget()->scene()->renderItems()) {
        if(item.material && item.material->name=="trans") {
            QCOMPARE(item.material->baseColor,QVector4D(0.81f,0.835f,0.85f,1));
            QCOMPARE(item.material->transmission,0.0f);
            QCOMPARE(item.material->alphaMode,darkeye::render3d::Material::AlphaMode::Opaque);
            ++shellPanels;
        }
        if(item.material && item.material->name=="cover" && item.material->baseColorTexture) {
            const auto &texture=*item.material->baseColorTexture;
            coverLoaded |= texture.source==directory.filePath("cover.jpg");
            QVERIFY(texture.image.width()>=std::min(2048,cover.width()));
        }
    }
    QVERIFY(coverLoaded);
    // The front, spine and back use the shell material.
    QCOMPARE(shellPanels,3);
    // The floating info panel, action bar and fanart strip are transparent
    // overlays that let the 3D scene show through; assert their transparency
    // contract structurally instead of comparing composited pixels.
    QVERIFY(info->testAttribute(Qt::WA_TranslucentBackground)
            || info->styleSheet().contains(QStringLiteral("transparent")));
    QVERIFY(!info->viewport()->autoFillBackground());
    QVERIFY(!coverActions->autoFillBackground());
    QVERIFY(coverActions->styleSheet().contains(QStringLiteral("transparent")));
    auto *fanartScroll=fanart->findChild<QScrollArea *>();
    QVERIFY(fanartScroll);
    QVERIFY(!fanartScroll->autoFillBackground());
    QVERIFY(!fanartScroll->viewport()->autoFillBackground());
    if (fanartScroll->widget()) QVERIFY(!fanartScroll->widget()->autoFillBackground());
    QVERIFY(view->findChild<QWidget *>(QStringLiteral("ShelfFanartOverlay")) != nullptr);
    bool discCoverLoaded=false;
    for(const auto &item:scene->renderWidget()->scene()->renderItems())
        if(item.material && item.material->name=="disc-cover") {
            QVERIFY(item.material->baseColorTexture);
            QCOMPARE(item.material->baseColorTexture->source,directory.filePath("cover.jpg"));
            discCoverLoaded=true;
        }
    QVERIFY(discCoverLoaded);
    if(sourceCover.isEmpty()) {
        const auto center=scene->selectedDiscCenter();
        QVERIFY(center);
        const auto sample=*center+QPointF(70,-70);
        const auto color=image.pixelColor(qRound(sample.x()*image.width()/scene->renderWidget()->width()),
            qRound(sample.y()*image.height()/scene->renderWidget()->height()));
        QVERIFY2(color.red()>color.green()+20 && color.green()>color.blue()+10,"The visible disc face must contain the orange front artwork instead of a white material");
    }
    QCOMPARE(scene->width(),shelfWidth);
    QVERIFY(view->findChild<QScrollArea *>("ShelfWorkPanel")==nullptr);
    const auto camera=scene->renderWidget()->camera();
    const auto viewport=scene->renderWidget()->size();
    for(const auto &item:scene->renderWidget()->scene()->renderItems()) {
        for(const auto &vertex:item.mesh->vertices) {
            const auto point=camera.project(item.world.map(QVector3D(vertex.position[0],vertex.position[1],vertex.position[2])),viewport);
            QVERIFY(point.has_value());
            QVERIFY(point->x()>=0 && point->x()<=viewport.width());
            QVERIFY(point->y()>=0 && point->y()<=viewport.height());
        }
    }
    QSignalSpy edit(&page,&darkeye::ShelfPage::editRequested);
    auto *editButton=view->findChild<QAction *>("ShelfEdit");
    QVERIFY(editButton);
    auto *menu=view->findChild<QMenu *>("ShelfContextMenu");
    QVERIFY(menu);
    QTimer::singleShot(0,menu,[menu,editButton] { editButton->trigger(); menu->hide(); });
    QContextMenuEvent context(QContextMenuEvent::Keyboard,QPoint(20,20),scene->renderWidget()->mapToGlobal(QPoint(20,20)));
    QApplication::sendEvent(scene->renderWidget(),&context);
    QCOMPARE(edit.count(),1); QCOMPARE(edit.first().first().toLongLong(),*id);
    const auto artifacts=qEnvironmentVariable("DARKEYE_SHELF_ARTIFACTS");
    if(!artifacts.isEmpty()) {
        QDir().mkpath(artifacts);
        QVERIFY(page.grab().save(QDir(artifacts).filePath("shelf-native-open.png")));
    }
    auto longWork=repository.findById(*id,&error);
    QVERIFY(longWork);
    longWork->videoUrl="local-video.mp4";
    QVERIFY(repository.updateDetails(*longWork,&error));
    view->refresh_expanded_work_meta(0);
    QTRY_VERIFY(discPoseMatches(0));
    QVERIFY(scene->isExpanded());
    QCOMPARE(scene->selectedId(),QString::number(*id));
    longWork->videoUrl.clear();
    QVERIFY(repository.updateDetails(*longWork,&error));
    view->refresh_expanded_work_meta(0);
    QTRY_VERIFY(discPoseMatches(30));
    longWork->chineseTitle=QStringLiteral("完整作品信息的双行标题，用于验证原来的盒内信息排版与可用空间。").repeated(3);
    longWork->chineseStory=QStringLiteral("很长的简介应在六行内省略，保留演员和作品标签的位置。").repeated(100);
    QSqlQuery metadata(connection.database());
    QVERIFY(metadata.exec("INSERT INTO maker(jp_name) VALUES('测试制作商')"));
    longWork->makerId=metadata.lastInsertId().toLongLong();
    QVERIFY(metadata.exec("INSERT INTO label(jp_name) VALUES('测试厂牌')"));
    longWork->labelId=metadata.lastInsertId().toLongLong();
    QVERIFY(metadata.exec("INSERT INTO series(cn_name) VALUES('测试系列')"));
    longWork->seriesId=metadata.lastInsertId().toLongLong();
    for(int i=0;i<8;++i) {
        metadata.prepare("INSERT INTO tag(tag_name) VALUES(?)");
        metadata.addBindValue(QStringLiteral("完整标签%1").arg(i)); QVERIFY(metadata.exec());
        const auto newTag=metadata.lastInsertId();
        metadata.prepare("INSERT INTO work_tag_relation(work_id,tag_id) VALUES(?,?)");
        metadata.addBindValue(*id); metadata.addBindValue(newTag); QVERIFY(metadata.exec());
    }
    QVERIFY(repository.updateDetails(*longWork,&error));
    view->refresh_expanded_work_meta(0);
    QVERIFY(infoText().size()<longWork->chineseStory.size());
    QTRY_COMPARE(info->verticalScrollBar()->maximum(),qMax(0,info->widget()->height()-info->viewport()->height()));
    for(auto *label:info->findChildren<QLabel *>())
        if(label->wordWrap()) QVERIFY(label->height()>=label->heightForWidth(label->width()));
    QVERIFY(infoText().contains(QStringLiteral("测试制作商")));
    QVERIFY(infoText().contains(QStringLiteral("完整标签7")));
    if(!artifacts.isEmpty())
        QVERIFY(page.grab().save(QDir(artifacts).filePath("shelf-native-full-info.png")));
    // Keep enough room for the case to stay open during the overlay resize.
    page.setFixedSize(1000,600);
    QTRY_VERIFY(info->isVisible());
    const auto resizedFront=scene->selectedFrontRect();
    QVERIFY(resizedFront);
    // The transparent layout margins can extend past the paper, just as in
    // QML; all visible text/chips must remain inside it and the page viewport.
    QVERIFY(resizedFront->adjusted(-1,-1,1,1).contains(info->geometry().adjusted(12,12,-12,-12)));
    QVERIFY(view->rect().contains(info->geometry()));
    QCOMPARE(info->verticalScrollBar()->maximum(),qMax(0,info->widget()->height()-info->viewport()->height()));
    struct CoverLayoutEvents : QObject {
        int restacks = 0;
        bool eventFilter(QObject *, QEvent *event) override
        {
            if (event->type() == QEvent::ZOrderChange) ++restacks;
            return false;
        }
    } coverEvents;
    info->installEventFilter(&coverEvents);
    const QPointer<QWidget> coverContent = info->widget();
    const QRect coverGeometry = info->geometry();
    auto *scrollBar = info->verticalScrollBar();
    scrollBar->setValue(scrollBar->maximum());
    const int scrollPosition = scrollBar->value();
    for (int i = 0; i < 8; ++i)
        scene->setShelfOffset(scene->shelfOffset(),true);
    QCOMPARE(info->widget(),coverContent.data());
    QCOMPARE(info->geometry(),coverGeometry);
    QCOMPARE(scrollBar->value(),scrollPosition);
    QCOMPARE(coverEvents.restacks,0);
    info->removeEventFilter(&coverEvents);
    QVERIFY(view->findChild<QScrollArea *>("ShelfWorkPanel")==nullptr);
    page.setFixedSize(1280,800);
    QTest::qWait(100);
    auto *close=view->findChild<QAction *>("ShelfToggleOpen");
    QVERIFY(close); close->trigger();
    QVERIFY(!scene->isExpanded());
    QVERIFY(info->isHidden());
    QVERIFY(coverActions->isHidden());
    QTest::qWait(550);
    if(sourceCover.isEmpty()) {
        // Read back the final closed frame, after the animation and pending
        // resize/render events have settled on slower high-DPI configurations.
        const auto closedArtworkVisible=[&] {
            const auto closed=scene->renderWidget()->grabFramebuffer();
            const auto bounds=scene->selectedFrontRect();
            if(!bounds || closed.isNull()) return false;
            const auto sample=bounds->topLeft()+QPointF(bounds->width()*0.25,bounds->height()*0.25);
            const auto color=closed.pixelColor(qRound(sample.x()*closed.width()/scene->renderWidget()->width()),
                qRound(sample.y()*closed.height()/scene->renderWidget()->height()));
            return color.red()>color.green()+20 && color.green()>color.blue()+10;
        };
        QTRY_VERIFY_WITH_TIMEOUT(closedArtworkVisible(),3000);
    }
    if(!artifacts.isEmpty())
        QVERIFY(page.grab().save(QDir(artifacts).filePath("shelf-native-closed.png")));
    view->findChild<QAction *>("ShelfReturn")->trigger();
    QTRY_COMPARE(view->currentWorkId(),qint64(0));
    QVERIFY(view->findChild<QScrollArea *>("ShelfWorkPanel")==nullptr);
    QVERIFY(!scene->isExpanded());
    QTRY_COMPARE(scene->pendingCovers(),0);
    for(const auto &item:scene->renderWidget()->scene()->renderItems()) {
        if(item.material && item.material->name=="cover" && item.material->baseColorTexture) {
            QVERIFY(item.material->baseColorTexture->image.width()>=std::min(1024,cover.width()));
            QCOMPARE(item.material->baseColorTexture->maxAnisotropy,8);
        }
    }
    if(!artifacts.isEmpty())
        QVERIFY(page.grab().save(QDir(artifacts).filePath("shelf-native-spines.png")));
    QVERIFY(!view->findChild<QWidget *>("ShelfRelationGraphOverlay"));
}

void ShelfPageTest::scrollPerformanceProbe()
{
    const auto output=qEnvironmentVariable("DARKEYE_SHELF_PERF_OUTPUT");
    if(output.isEmpty()) QSKIP("Optional production-material shelf performance probe");
    QTemporaryDir covers;
    const bool uniqueCovers=qEnvironmentVariableIsSet("DARKEYE_SHELF_PERF_UNIQUE_COVERS");
    if(uniqueCovers) {
        QVERIFY(covers.isValid());
        QImage image(1024,2048,QImage::Format_RGB32);
        for(int i=0;i<96;++i) {
            image.fill(QColor::fromHsv((i*37)%360,150,220));
            QVERIFY(image.save(covers.filePath(QStringLiteral("cover-%1.jpg").arg(i)),"JPG",95));
        }
    }
    QList<darkeye::WorkSummary> works;
    for(int i=0;i<1000;++i) {
        darkeye::WorkSummary work; work.id=i+1;
        if(uniqueCovers) work.imageUrl=covers.filePath(QStringLiteral("cover-%1.jpg").arg(i%96));
        works.append(work);
    }
    QJsonArray measurements;
    QString actualBackend, actualDeviceName, actualDeviceType;
    QString actualDeviceId, actualVendorId;
    for(const auto &name:QStringList{"production","full","no-ibl","no-ao","no-shadows","shadow-on","single-sample","lower-resolution"}) {
        darkeye::DvdShelfView view({}, {}, {}, {});
        auto *scene=view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
        QVERIFY(scene);
        auto *canvas=scene->renderWidget();
        view.resize(1280,800);
        view.setWorks(works);
        view.show();
        QTRY_VERIFY(canvas->statistics().submittedFrames > 0);
        QTest::qWait(600);
        const auto fullLighting=canvas->lighting();
        const int fullSamples=canvas->sceneSampleCount();
        const auto fullSize=canvas->statistics().pixelSize;
        if(name!="production") scene->setMotionRenderPixelBudget(0);
        auto lighting=fullLighting;
        lighting.imageBasedLighting=name!="no-ibl" && fullLighting.imageBasedLighting;
        lighting.ambientOcclusion=name!="no-ao" && fullLighting.ambientOcclusion;
        // Production keeps shadows=false. "shadow-on" explicitly exercises the
        // shadow cost without changing the production host or "full" baseline.
        lighting.shadows=name=="shadow-on"?true:(name!="no-shadows" && fullLighting.shadows);
        canvas->setLighting(lighting);
        canvas->setSceneSampleCount(name=="single-sample"?1:fullSamples);
        if(name=="lower-resolution") canvas->setFixedColorBufferSize(fullSize*0.67);
        QVERIFY(view.openWork(400));
        QTRY_VERIFY(scene->isFullyExpanded());
        QElapsedTimer clock;
        QVector<double> cpu,intervals;
        qint64 previous=0;
        const auto connection=connect(canvas,&QRhiWidget::frameSubmitted,&view,[&] {
            const auto time=clock.nsecsElapsed();
            if(previous) intervals.append((time-previous)/1e6);
            previous=time;
            cpu.append(canvas->statistics().cpuFrameMs);
        });
        QTimer driver;
        driver.setTimerType(Qt::PreciseTimer);
        const auto scroll=[scene] { scene->scrollShelf(2); };
        driver.setInterval(65);
        connect(&driver,&QTimer::timeout,&view,scroll);
        const auto firstFrame=canvas->statistics().submittedFrames;
        const auto firstUploads=canvas->statistics().textureUploads;
        const auto firstBytes=canvas->statistics().textureUploadBytes;
        const auto firstBindings=canvas->statistics().materialBindingBuilds;
        clock.start(); scroll(); driver.start();
        QTest::qWait(2200);
        driver.stop(); disconnect(connection);
        const double seconds=clock.nsecsElapsed()/1e9;
        std::sort(cpu.begin(),cpu.end()); std::sort(intervals.begin(),intervals.end());
        const auto percentile=[](const QVector<double> &values) {
            return values.isEmpty()?0:values[std::min(values.size()-1,qsizetype(values.size()*0.95))];
        };
        const auto s=canvas->statistics();
        actualBackend=s.backend;
        actualDeviceName=s.deviceName;
        actualDeviceType=s.deviceType;
        actualDeviceId=QString::number(s.deviceId);
        actualVendorId=QString::number(s.vendorId);
        const auto details=QStringLiteral("%1: %2 frames, offset %3, target %4, surface %5x%6")
            .arg(name).arg(s.submittedFrames-firstFrame).arg(scene->shelfOffset())
            .arg(scene->shelfTargetOffset()).arg(s.pixelSize.width()).arg(s.pixelSize.height());
        QVERIFY2(!intervals.isEmpty(),qPrintable(details));
        measurements.append(QJsonObject{{"variant",name},{"submissionFps",(s.submittedFrames-firstFrame)/seconds},
            {"p95CpuMs",percentile(cpu)},{"p95FrameIntervalMs",percentile(intervals)},
            {"drawCalls",s.drawCalls},{"visiblePrimitives",s.visibleItems},{"transmissionPasses",s.transmissionPasses},
            {"width",s.pixelSize.width()},{"height",s.pixelSize.height()},{"samples",s.samples},
            {"textureUploads",double(s.textureUploads-firstUploads)},
            {"uploadMiB",(s.textureUploadBytes-firstBytes)/1048576.0},
            {"materialBindingBuilds",double(s.materialBindingBuilds-firstBindings)},
            {"textureMiB",s.textureBytes/1048576.0},
            {"shadows",lighting.shadows},{"ibl",lighting.imageBasedLighting},
            {"ao",lighting.ambientOcclusion},
            {"shadowWorldTexel",double(s.shadowWorldTexel)},
            {"gpuTimeMs",QJsonValue::Null}});
        QTRY_VERIFY(!view.isReturningToShelf());
    }
    QFile file(output); QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(QJsonObject{
        {"measurements",measurements},
        {"uniqueCovers",uniqueCovers},
        {"backend",actualBackend},
        {"backendSource",QStringLiteral("QRhi::backendName() via RhiSceneWidget::statistics()")},
        {"deviceName",actualDeviceName},
        {"deviceType",actualDeviceType},
        {"deviceId",actualDeviceId},
        {"vendorId",actualVendorId},
        {"qtVersion",QString::fromLatin1(qVersion())},
        {"os",QSysInfo::prettyProductName()},
        {"kernel",QSysInfo::kernelVersion()},
        {"architecture",QSysInfo::currentCpuArchitecture()},
        {"driverVersion",QJsonValue::Null},
        {"driverVersionUnavailableReason",QStringLiteral("QRhiDriverInfo does not expose a driver version.")},
        {"gpuTimeMs",QJsonValue::Null},
        {"gpuTimeUnavailableReason",QStringLiteral("QRhi public API exposes no portable GPU timestamp query.")},
        {"gpuMemoryBytes",QJsonValue::Null},
        {"gpuMemoryUnavailableReason",QStringLiteral("Driver allocation totals are not exposed by QRhi; textureMiB is an estimate.")},
        {"note","Production shelf model/materials/HDR, 1000 items, 60 resident. Submission FPS, not presentation FPS or GPU time. shadow-on explicitly overrides production shadows=false; production/full stay shadows=false. GPU time/memory are null (not measured)."}}).toJson());
}


void ShelfPageTest::formalHostVisualGate()
{
    const auto output = qEnvironmentVariable("DARKEYE_RENDER3D_GATE_OUTPUT");
    if (output.isEmpty())
        QSKIP("Optional synthetic formal-host visual/performance gate");
    QVERIFY(!QFileInfo::exists(QDir(output).filePath(QStringLiteral("manifest.json"))));
    QVERIFY(QDir().mkpath(output));

    const int warmupMs = qEnvironmentVariableIsSet("DARKEYE_GATE_WARMUP_MS")
        ? qEnvironmentVariableIntValue("DARKEYE_GATE_WARMUP_MS") : 2000;
    const int roundMs = qEnvironmentVariableIsSet("DARKEYE_GATE_ROUND_MS")
        ? qEnvironmentVariableIntValue("DARKEYE_GATE_ROUND_MS") : 10000;
    const int roundCount = qEnvironmentVariableIsSet("DARKEYE_GATE_ROUNDS")
        ? qEnvironmentVariableIntValue("DARKEYE_GATE_ROUNDS") : 3;
    QVERIFY(warmupMs >= 0 && roundMs >= 100 && roundCount >= 1);

    QTemporaryDir syntheticCovers;
    QVERIFY(syntheticCovers.isValid());
    QStringList coverPaths;
    QJsonArray coverDigests;
    for (int index = 0; index < 12; ++index) {
        QImage image(512, 320, QImage::Format_RGBA8888);
        image.fill(QColor::fromHsv((index * 31) % 360, 145, 190));
        QPainter painter(&image);
        painter.fillRect(246, 0, 20, 320, QColor(QStringLiteral("#17202f")));
        painter.setPen(Qt::white);
        painter.setFont(QFont(QStringLiteral("Arial"), 20, QFont::Bold));
        painter.drawText(QRect(0, 0, 245, 320), Qt::AlignCenter,
            QStringLiteral("SYNTHETIC\nP0 COVER %1").arg(index));
        painter.drawText(QRect(267, 0, 245, 320), Qt::AlignCenter,
            QStringLiteral("HOST GATE\n%1 / 12").arg(index + 1));
        painter.end();
        const QString name = QStringLiteral("synthetic-cover-%1.png").arg(index);
        const QString path = syntheticCovers.filePath(name);
        QVERIFY(image.save(path));
        coverPaths.append(path);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        coverDigests.append(QJsonObject{
            {QStringLiteral("name"), name},
            {QStringLiteral("sha256"), QString::fromLatin1(
                QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex())}});
    }
    QList<darkeye::WorkSummary> works;
    for (int index = 0; index < 60; ++index) {
        darkeye::WorkSummary work;
        work.id = index + 1;
        work.serialNumber = QStringLiteral("SYN-%1").arg(index + 1, 4, 10, QLatin1Char('0'));
        work.chineseTitle = QStringLiteral("Synthetic host gate %1").arg(index + 1);
        work.imageUrl = QFileInfo(coverPaths[index % coverPaths.size()]).fileName();
        works.append(work);
    }
    // The cover directory is the temporary directory, not the absolute paths.
    QStringList relativeCoverPaths;
    for (const auto &path : coverPaths) relativeCoverPaths.append(QFileInfo(path).fileName());

    QApplication *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application);
    darkeye::ThemeService themes(*application);
    themes.setTheme(darkeye::ThemeId::Light);

    const auto percentileValue = [](const QVector<double> &values, double fraction) -> QJsonValue {
        if (values.isEmpty()) return QJsonValue::Null;
        auto sorted = values;
        std::sort(sorted.begin(), sorted.end());
        const int index = std::clamp(int(std::ceil(sorted.size() * fraction)) - 1, 0, int(sorted.size()) - 1);
        return sorted[index];
    };
    const auto roiMetrics = [](const QImage &image) {
        struct Area { const char *name; double x, y, w, h; };
        const Area areas[] = {
            {"full", 0, 0, 1, 1}, {"center", 0.25, 0.25, 0.5, 0.5},
            {"left", 0, 0, 0.5, 1}, {"right", 0.5, 0, 0.5, 1},
            {"lower", 0, 0.62, 1, 0.38}};
        QJsonObject result;
        for (const auto &area : areas) {
            const int x0 = std::clamp(int(area.x * image.width()), 0, image.width());
            const int y0 = std::clamp(int(area.y * image.height()), 0, image.height());
            const int x1 = std::clamp(int((area.x + area.w) * image.width()), x0 + 1, image.width());
            const int y1 = std::clamp(int((area.y + area.h) * image.height()), y0 + 1, image.height());
            double sum = 0;
            int minimum = 255, maximum = 0, count = 0;
            for (int y = y0; y < y1; y += 2) for (int x = x0; x < x1; x += 2) {
                const auto color = image.pixelColor(x, y);
                const int luma = (color.red() + color.green() + color.blue()) / 3;
                sum += luma;
                minimum = std::min(minimum, luma);
                maximum = std::max(maximum, luma);
                ++count;
            }
            result.insert(QString::fromLatin1(area.name), QJsonObject{
                {"x", x0}, {"y", y0}, {"width", x1 - x0}, {"height", y1 - y0},
                {"meanLuma", count ? QJsonValue(sum / count) : QJsonValue(QJsonValue::Null)},
                {"minLuma", count ? minimum : -1}, {"maxLuma", count ? maximum : -1}});
        }
        return result;
    };

    QJsonArray scenarioEntries;
    QJsonArray measurementEntries;
    const auto saveScenario = [&](const QImage &image, const QString &name,
                                  QJsonObject metadata, const QString &host) -> bool {
        const QString filePath = QDir(output).filePath(name + QStringLiteral(".png"));
        if (QFileInfo::exists(filePath) || !image.save(filePath, "PNG")) return false;
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly)) return false;
        const auto digest = QString::fromLatin1(
            QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex());
        metadata["host"] = host;
        metadata["scenario"] = name;
        metadata["file"] = name + QStringLiteral(".png");
        metadata["sha256"] = digest;
        metadata["width"] = image.width();
        metadata["height"] = image.height();
        metadata["roi"] = roiMetrics(image);
        scenarioEntries.append(metadata);
        return true;
    };

    for (const auto &[physicalWidth, physicalHeight] : {std::pair{1280, 720}, {1920, 1080}}) {
        const QString sizeName = QStringLiteral("%1x%2").arg(physicalWidth).arg(physicalHeight);
        darkeye::DvdShelfView view({}, {}, syntheticCovers.path(), {});
        view.bindTheme(themes);
        view.setWorks(works);
        view.setWindowFlag(Qt::WindowStaysOnTopHint, true);
        view.show();
        view.raise();
        view.activateWindow();
        auto *scene = view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
        QVERIFY(scene);
        auto *canvas = scene->renderWidget();
        const qreal dpr = canvas->devicePixelRatioF();
        view.resize(std::max(400, qRound(physicalWidth / dpr)),
                    std::max(300, qRound(physicalHeight / dpr)));
        QTRY_VERIFY(canvas->statistics().submittedFrames > 0);
        QTRY_COMPARE_WITH_TIMEOUT(scene->pendingCovers(), 0, 15000);
        const auto &stats = canvas->statistics();
        QCOMPARE(stats.samples, 4);
        const auto defaultLighting = canvas->lighting();
        QVERIFY(!defaultLighting.keyLightClearcoat);
        QVERIFY(!defaultLighting.shadows);
        QVERIFY(defaultLighting.ambientOcclusion);
        QVERIFY(defaultLighting.imageBasedLighting);
        QCOMPARE(defaultLighting.exposure, 0.95f);

        const auto waitFor = [&](const std::function<bool()> &predicate, int timeoutMs) {
            QElapsedTimer timer;
            timer.start();
            while (!predicate() && timer.elapsed() < timeoutMs) QTest::qWait(5);
            return predicate();
        };

        // Scroll, pull-out and open/close trajectories are sampled separately
        // with warm-up plus three rounds of the configured duration.
        for (const QString &mode : {QStringLiteral("scroll"), QStringLiteral("pull"), QStringLiteral("open")}) {
            QVector<double> allIntervals, allCpu;
            quint64 totalFrames = 0;
            int totalGestures = 0;
            double totalDuration = 0;
            bool modeValid = true;
            QStringList issues;
            QJsonArray roundEntries;
            scene->setMotionLevel(darkeye::motion::MotionLevel::Full);
            scene->returnToShelf();
            QVERIFY(waitFor([&] { return scene->state() == darkeye::dvd_scene::DvdInteractionController::State::Idle; }, 4000));
            scene->scrollToIndex(15);
            const auto runRound = [&](bool warmUp) {
                view.raise();
                QElapsedTimer clock;
                clock.start();
                QVector<double> intervals, cpu, gestures;
                qint64 previous = 0;
                const auto connection = connect(canvas, &QRhiWidget::frameSubmitted, &view, [&] {
                    const qint64 now = clock.nsecsElapsed();
                    if (previous) intervals.append(double(now - previous) / 1e6);
                    previous = now;
                    cpu.append(canvas->statistics().cpuFrameMs);
                });
                const quint64 startFrames = canvas->statistics().submittedFrames;
                if (mode == QStringLiteral("scroll")) {
                    scene->scrollToIndex(15);
                    int ticks = 0;
                    int direction = 1;
                    QTimer driver;
                    driver.setTimerType(Qt::PreciseTimer);
                    driver.setInterval(65);
                    connect(&driver, &QTimer::timeout, &view, [scene, &ticks, &direction] {
                        if (ticks > 0 && ticks % 3 == 0) direction = -direction;
                        scene->scrollShelf(0.5f * direction);
                        ++ticks;
                    });
                    driver.start();
                    QElapsedTimer elapsed;
                    elapsed.start();
                    while (elapsed.elapsed() < roundMs) QTest::qWait(5);
                    driver.stop();
                } else {
                    const QString itemId = QString::number(works.at(15).id);
                    QElapsedTimer elapsed;
                    elapsed.start();
                    int guard = 0;
                    while (elapsed.elapsed() < roundMs && guard++ < 200) {
                        QElapsedTimer gesture;
                        gesture.start();
                        const auto focused = [&] {
                            return scene->state() == darkeye::dvd_scene::DvdInteractionController::State::Focused;
                        };
                        if (!scene->focusItem(itemId)
                            || !waitFor(focused, 8000)) {
                            // One retry after settling handles a transition that
                            // was still finishing under a loaded host.
                            scene->returnToShelf();
                            waitFor([&] { return scene->state() == darkeye::dvd_scene::DvdInteractionController::State::Idle; }, 8000);
                            if (!scene->focusItem(itemId) || !waitFor(focused, 8000)) {
                                modeValid = false; issues.append(QStringLiteral("focus_timeout")); break;
                            }
                        }
                        if (mode == QStringLiteral("open")) {
                            scene->toggleOpen();
                            if (!waitFor([&] { return scene->isFullyExpanded(); }, 8000)) {
                                modeValid = false; issues.append(QStringLiteral("open_timeout")); break;
                            }
                        }
                        scene->returnToShelf();
                        if (!waitFor([&] { return scene->state() == darkeye::dvd_scene::DvdInteractionController::State::Idle; }, 8000)) {
                            modeValid = false; issues.append(QStringLiteral("return_timeout")); break;
                        }
                        gestures.append(double(gesture.nsecsElapsed()) / 1e6);
                    }
                }
                disconnect(connection);
                const double seconds = double(clock.nsecsElapsed()) / 1e9;
                const quint64 frames = canvas->statistics().submittedFrames - startFrames;
                QJsonObject round;
                round["durationSeconds"] = seconds;
                round["frameSubmissions"] = double(frames);
                round["frameSubmissionHz"] = seconds > 0 ? QJsonValue(double(frames) / seconds) : QJsonValue::Null;
                round["frameIntervalSamples"] = int(intervals.size());
                round["cpuSubmissionSamples"] = int(cpu.size());
                round["gestureSamples"] = int(gestures.size());
                round["p50CpuSubmissionMs"] = percentileValue(cpu, 0.50);
                round["p95CpuSubmissionMs"] = percentileValue(cpu, 0.95);
                round["p50FrameIntervalMs"] = percentileValue(intervals, 0.50);
                round["p95FrameIntervalMs"] = percentileValue(intervals, 0.95);
                round["p50GestureMs"] = percentileValue(gestures, 0.50);
                round["p95GestureMs"] = percentileValue(gestures, 0.95);
                const bool valid = frames >= 2 && !cpu.isEmpty() && !intervals.isEmpty()
                    && (mode == QStringLiteral("scroll") || !gestures.isEmpty());
                round["valid"] = valid;
                if (!valid && !warmUp) {
                    modeValid = false;
                    issues.append(QStringLiteral("insufficient_samples"));
                }
                if (!warmUp) {
                    totalFrames += frames;
                    totalDuration += seconds;
                    totalGestures += int(gestures.size());
                    allIntervals += intervals;
                    allCpu += cpu;
                    roundEntries.append(round);
                }
            };
            runRound(true);
            for (int round = 0; round < roundCount; ++round) runRound(false);
            QJsonObject measurement;
            measurement["mode"] = mode;
            measurement["physicalWidth"] = stats.pixelSize.width() > 0 ? stats.pixelSize.width() : physicalWidth;
            measurement["physicalHeight"] = stats.pixelSize.height() > 0 ? stats.pixelSize.height() : physicalHeight;
            measurement["requestedPhysicalWidth"] = physicalWidth;
            measurement["requestedPhysicalHeight"] = physicalHeight;
            measurement["dpr"] = dpr;
            measurement["samples"] = stats.samples;
            measurement["warmupMs"] = warmupMs;
            measurement["roundMs"] = roundMs;
            measurement["roundsRequested"] = roundCount;
            measurement["frameSubmissions"] = double(totalFrames);
            measurement["frameSubmissionHz"] = totalDuration > 0 ? QJsonValue(double(totalFrames) / totalDuration) : QJsonValue::Null;
            measurement["frameIntervalSamples"] = int(allIntervals.size());
            measurement["cpuSubmissionSamples"] = int(allCpu.size());
            measurement["gestureCount"] = totalGestures;
            measurement["p50CpuSubmissionMs"] = percentileValue(allCpu, 0.50);
            measurement["p95CpuSubmissionMs"] = percentileValue(allCpu, 0.95);
            measurement["p50FrameIntervalMs"] = percentileValue(allIntervals, 0.50);
            measurement["p95FrameIntervalMs"] = percentileValue(allIntervals, 0.95);
            measurement["rounds"] = roundEntries;
            measurement["valid"] = modeValid;
            measurement["issues"] = QJsonArray::fromStringList(issues);
            measurement["gpuTimeMs"] = QJsonValue::Null;
            measurement["gpuMemoryBytes"] = QJsonValue::Null;
            measurementEntries.append(measurement);
            QVERIFY2(modeValid, qPrintable(QStringLiteral("%1 %2: %3 frames=%4 intervals=%5 cpu=%6")
                .arg(sizeName, mode, issues.join(QStringLiteral(",")))
                .arg(totalFrames).arg(allIntervals.size()).arg(allCpu.size())));
        }

        // Deterministic state captures use explicit motion Off, not sleeps as a
        // pose oracle. Every state change settles the logical state immediately.
        scene->setMotionLevel(darkeye::motion::MotionLevel::Off);
        scene->returnToShelf();
        scene->scrollToIndex(15);
        canvas->update();
        QImage image = canvas->grabFramebuffer();
        QVERIFY2(!image.isNull(), "formal shelf light capture failed");
        QVERIFY(saveScenario(image, QStringLiteral("shelf-light-%1").arg(sizeName),
            QJsonObject{{"theme", QStringLiteral("light")},
                {"environment", canvas->environmentSource()},
                {"keyCoat", canvas->lighting().keyLightClearcoat},
                {"motionLevel", QStringLiteral("off")},
                {"pose", QStringLiteral("shelf-index-15")}}, QStringLiteral("DvdShelfView")));
        const auto captureInteraction = [&](const QString &theme, const QString &suffix) {
            const QString selectedId = QString::number(works.at(15).id);
            QVERIFY(scene->focusItem(selectedId));
            QCOMPARE(scene->state(), darkeye::dvd_scene::DvdInteractionController::State::Focused);
            canvas->update();
            image = canvas->grabFramebuffer();
            QVERIFY(!image.isNull());
            QVERIFY(saveScenario(image, QStringLiteral("focused-closed-%1").arg(sizeName + suffix),
                QJsonObject{{"theme", theme},
                    {"environment", canvas->environmentSource()},
                    {"keyCoat", canvas->lighting().keyLightClearcoat},
                    {"motionLevel", QStringLiteral("off")},
                    {"selectedId", selectedId},
                    {"pose", QStringLiteral("focused-closed")}}, QStringLiteral("DvdShelfView")));
            scene->toggleOpen();
            QVERIFY(scene->isFullyExpanded());
            canvas->update();
            image = canvas->grabFramebuffer();
            QVERIFY(!image.isNull());
            QVERIFY(saveScenario(image, QStringLiteral("opened-%1").arg(sizeName + suffix),
                QJsonObject{{"theme", theme},
                    {"environment", canvas->environmentSource()},
                    {"keyCoat", canvas->lighting().keyLightClearcoat},
                    {"motionLevel", QStringLiteral("off")},
                    {"selectedId", selectedId},
                    {"pose", QStringLiteral("fully-expanded")}}, QStringLiteral("DvdShelfView")));
            scene->returnToShelf();
            QCOMPARE(scene->state(), darkeye::dvd_scene::DvdInteractionController::State::Idle);
            canvas->update();
            image = canvas->grabFramebuffer();
            QVERIFY(!image.isNull());
            QVERIFY(saveScenario(image, QStringLiteral("returned-%1").arg(sizeName + suffix),
                QJsonObject{{"theme", theme},
                    {"environment", canvas->environmentSource()},
                    {"keyCoat", canvas->lighting().keyLightClearcoat},
                    {"motionLevel", QStringLiteral("off")},
                    {"pose", QStringLiteral("returned-idle")}}, QStringLiteral("DvdShelfView")));
        };
        captureInteraction(QStringLiteral("light"), {});
        themes.setTheme(darkeye::ThemeId::Dark);
        QTest::qWait(60);
        scene->scrollToIndex(15);
        canvas->update();
        image = canvas->grabFramebuffer();
        QVERIFY(!image.isNull());
        QVERIFY(saveScenario(image, QStringLiteral("shelf-dark-%1").arg(sizeName),
            QJsonObject{{"theme", QStringLiteral("dark")},
                {"environment", canvas->environmentSource()},
                {"keyCoat", canvas->lighting().keyLightClearcoat},
                {"motionLevel", QStringLiteral("off")},
                {"pose", QStringLiteral("shelf-index-15")}}, QStringLiteral("DvdShelfView")));
        captureInteraction(QStringLiteral("dark"), QStringLiteral("-dark"));
        themes.setTheme(darkeye::ThemeId::Light);
        QTest::qWait(60);

        darkeye::ShopSceneWidget shop;
        shop.setCoverPaths(coverPaths);
        shop.show();
        auto *shopCanvas = shop.canvas();
        shop.resize(std::max(400, qRound(physicalWidth / shopCanvas->devicePixelRatioF())),
                    std::max(300, qRound(physicalHeight / shopCanvas->devicePixelRatioF())));
        QTRY_VERIFY(shopCanvas->statistics().submittedFrames > 0);
        QVERIFY(waitFor([&] {
            int ready = 0;
            const auto required = shop.coverPaths();
            for (const auto &item : shopCanvas->scene()->renderItems())
                if (item.material && item.material->name == QStringLiteral("pic")
                    && item.material->baseColorTexture
                    && required.contains(item.material->baseColorTexture->source)) ++ready;
            return ready >= std::min<int>(int(required.size()), 6);
        }, 15000));
        shopCanvas->update();
        QTest::qWait(30);
        image = shopCanvas->grabFramebuffer();
        QVERIFY2(!image.isNull(), "formal shop capture failed");
        const auto shopLighting = shopCanvas->lighting();
        QVERIFY(!shopLighting.keyLightClearcoat);
        QVERIFY(!shopLighting.shadows && !shopLighting.ambientOcclusion);
        QCOMPARE(shopCanvas->sampleCount(), 1);
        QCOMPARE(shopCanvas->statistics().samples, 4);
        QVERIFY(saveScenario(image, QStringLiteral("shop-%1").arg(sizeName),
            QJsonObject{{"theme", QStringLiteral("light")},
                {"environment", shopCanvas->environmentSource()},
                {"samples", shopCanvas->statistics().samples},
                {"keyCoat", shopLighting.keyLightClearcoat},
                {"shadows", shopLighting.shadows},
                {"ambientOcclusion", shopLighting.ambientOcclusion},
                {"environmentRotation", shopLighting.environmentRotation},
                {"keyLightIntensity", shopLighting.keyLightIntensity},
                {"pose", QStringLiteral("home-rows-default")}}, QStringLiteral("ShopSceneWidget")));
        const auto localPath=qEnvironmentVariable("DARKEYE_SHOP_PROBE_HDR");
        if(!localPath.isEmpty()) {
            auto room=std::make_shared<darkeye::render3d::ReflectionProbe>();
            room->id=QStringLiteral("shop-room");
            // The shop rows are centered near world Y=1, not the origin.
            room->center={0,1,0};
            room->lower={-1,0.4f,-0.5f};
            room->upper={1,1.6f,1};
            room->blendDistance=0.1f;
            room->map=darkeye::render3d::EnvironmentMap::loadHdr(localPath);
            QVERIFY(room->valid());
            auto local=shopLighting;
            local.probe=room;
            shopCanvas->setLighting(local);
            const auto reflected=shopCanvas->grabFramebuffer();
            QVERIFY(shopCanvas->statistics().probeBytes>0);
            // At DPR 1 the five-row 1080p layout moves the camera past
            // the front wall. A resident probe must then give exactly IBL.
            const auto eye=shopCanvas->camera().position();
            bool inside=true;
            for(int axis=0;axis<3;++axis)
                inside=inside && eye[axis]>room->lower[axis] && eye[axis]<room->upper[axis];
            if(inside) QVERIFY(reflected!=image);
            else QCOMPARE(reflected,image);
            QVERIFY(saveScenario(reflected,QStringLiteral("shop-probe-%1").arg(sizeName),
                QJsonObject{{"eyeInside",inside},{"eyeZ",eye.z()},
                            {"probeBytes",double(shopCanvas->statistics().probeBytes)}},
                QStringLiteral("ShopSceneWidget")));
            shopCanvas->setLighting(shopLighting);
            QCOMPARE(shopCanvas->grabFramebuffer(),image);
            // A row change rebuilds the synthetic back panel. Revoke the
            // published room, even though the canvas and global HDR survive.
            shopCanvas->setLighting(local);
            const int oldCapacity=shop.coverCapacity();
            shop.resize(shop.width(),shop.height()+220);
            QTRY_VERIFY(shop.coverCapacity()!=oldCapacity);
            QVERIFY(!shopCanvas->lighting().probe);
            (void)shopCanvas->grabFramebuffer();
            QCOMPARE(shopCanvas->statistics().probeBytes,0);
        }
        view.hide();
        shop.hide();
        QCoreApplication::processEvents();
    }

    QJsonObject manifest;
    manifest["schemaVersion"] = 2;
    manifest["kind"] = QStringLiteral("render3d-p0-formal-host-gate");
    manifest["build"] = QJsonObject{
        {"commit", QString::fromUtf8(darkeyeBuildIdentity().commit)},
        {"dirty", darkeyeBuildIdentity().dirty},
        {"patchSummary", QString::fromUtf8(darkeyeBuildIdentity().patchSummary)},
        {"source", QStringLiteral("build-time git rev-parse HEAD + git status/diff")}};
    manifest["qtVersion"] = QString::fromLatin1(qVersion());
    manifest["os"] = QSysInfo::prettyProductName();
    manifest["kernel"] = QSysInfo::kernelVersion();
    manifest["architecture"] = QSysInfo::currentCpuArchitecture();
    manifest["syntheticCovers"] = coverDigests;
    manifest["datasetDigest"] = QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(coverDigests).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
    manifest["benchmarkConfig"] = QJsonObject{{"warmupMs", warmupMs}, {"roundMs", roundMs},
        {"rounds", roundCount}};
    manifest["measurements"] = measurementEntries;
    manifest["scenarios"] = scenarioEntries;
    manifest["overwroteExistingFiles"] = false;
    manifest["note"] = QStringLiteral(
        "Synthetic covers only; DvdShelfView production defaults and ShopSceneWidget defaults. "
        "Deterministic state captures use motion Off; trajectory measurements use Full motion. "
        "CPU submission and frame intervals are not GPU time or presentation FPS. "
        "GPU time/driver memory remain null; use PIX/Xcode GPU Capture for real GPU timings.");
    const auto manifestPath = QDir(output).filePath(QStringLiteral("manifest.json"));
    QVERIFY2(!QFileInfo::exists(manifestPath), "Refusing to overwrite existing formal gate manifest");
    QFile manifestFile(manifestPath);
    QVERIFY(manifestFile.open(QIODevice::WriteOnly));
    manifestFile.write(QJsonDocument(manifest).toJson());
    manifestFile.close();
}

void ShelfPageTest::existingShelfVisualProbe()
{
    const auto database=qEnvironmentVariable("DARKEYE_SHELF_TEST_DATABASE");
    if(database.isEmpty()) QSKIP("Optional read-only check of an existing shelf");
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(database,true,&error),qPrintable(error));
    darkeye::WorkSearch search; search.limit=0;
    const auto works=darkeye::WorkRepository(connection.database()).search(search,&error);
    QVERIFY2(error.isEmpty(),qPrintable(error)); QVERIFY(!works.isEmpty());
    darkeye::DvdShelfView view(connection.database(),{},
        QFileInfo(database).dir().filePath("workcovers"),QFileInfo(database).dir().filePath("fanart"));
    view.resize(1032,730); view.show(); view.setWorks(works);
    auto *scene=view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QCOMPARE(scene->itemCount(),works.size());
    QVERIFY(view.openWork(works.first().id));
    QTRY_VERIFY(scene->isFullyExpanded());
    QTRY_COMPARE_WITH_TIMEOUT(scene->pendingCovers(),0,30000);
    auto *info=view.findChild<QScrollArea *>("ShelfCoverInfo");
    QVERIFY(info->isVisible());
    bool loaded=false;
    for(const auto &item:scene->renderWidget()->scene()->renderItems())
        if(item.material && item.material->baseColorTexture)
            loaded|=item.material->baseColorTexture->source.endsWith(works.first().imageUrl);
    QVERIFY(loaded);
    const auto artifacts=qEnvironmentVariable("DARKEYE_SHELF_ARTIFACTS");
    auto *canvas=scene->renderWidget();
    QJsonArray captured;
    const auto saveNew=[&](const QString &name) {
        QVERIFY(QDir().mkpath(artifacts));
        const auto path=QDir(artifacts).filePath(name);
        QVERIFY2(!QFileInfo::exists(path),qPrintable(QStringLiteral("Refusing to overwrite ")+path));
        const auto image=view.grab().toImage();
        QVERIFY(image.save(path));
        captured.append(QJsonObject{{"file",name},{"width",image.width()},{"height",image.height()},
            {"pixelWidth",canvas->statistics().pixelSize.width()},
            {"pixelHeight",canvas->statistics().pixelSize.height()},
            {"dpr",canvas->devicePixelRatioF()},{"samples",canvas->statistics().samples}});
    };
    if(!artifacts.isEmpty()) saveNew(QStringLiteral("existing-shelf-open.png"));
    scene->toggleOpen(); QTest::qWait(550);
    if(!artifacts.isEmpty()) {
        saveNew(QStringLiteral("existing-shelf-closed.png"));
        const auto lighting=canvas->lighting();
        QJsonObject manifest;
        manifest["schemaVersion"]=2;
        manifest["kind"]=QStringLiteral("render3d-p0-existing-shelf-probe");
        manifest["qtVersion"]=QString::fromLatin1(qVersion());
        manifest["os"]=QSysInfo::prettyProductName();
        manifest["backend"]=canvas->statistics().backend;
        manifest["deviceName"]=canvas->statistics().deviceName;
        manifest["environmentSource"]=canvas->environmentSource();
        manifest["samples"]=canvas->statistics().samples;
        manifest["dpr"]=canvas->devicePixelRatioF();
        manifest["lighting"]=QJsonObject{{"hdrBackground",lighting.environmentBackground},
            {"ibl",lighting.imageBasedLighting},{"ao",lighting.ambientOcclusion},
            {"shadows",lighting.shadows},{"toneMapping",lighting.toneMapping},
            {"exposure",lighting.exposure},{"environmentIntensity",lighting.environmentIntensity},
            {"environmentRotation",lighting.environmentRotation}};
        manifest["scenarios"]=captured;
        manifest["note"]=QStringLiteral("Optional read-only probe of a caller-supplied existing shelf database; private library covers are not synthetic test fixtures. Output directory must be new/empty.");
        const auto manifestPath=QDir(artifacts).filePath(QStringLiteral("existing-shelf-manifest.json"));
        QVERIFY2(!QFileInfo::exists(manifestPath),qPrintable(QStringLiteral("Refusing to overwrite ")+manifestPath));
        QFile manifestFile(manifestPath);
        QVERIFY(manifestFile.open(QIODevice::WriteOnly));
        manifestFile.write(QJsonDocument(manifest).toJson());
        manifestFile.close();
    }
    // Exercise cover replacement on the loaded shelf without changing the
    // caller's database, cover files or the read-only probe's screenshots.
    QTemporaryDir replacement;
    QVERIFY(replacement.isValid());
    QImage marker(256,128,QImage::Format_RGB32);
    marker.fill(QColor(32,184,146));
    const auto path=replacement.filePath("replacement.png");
    QVERIFY(marker.save(path));
    auto changed=works;
    changed.first().imageUrl=path;
    changed.first().image2Url.clear();
    view.setWorks(changed,true);
    const auto hasReplacement=[&] {
        for(const auto &item:canvas->scene()->renderItems()) {
            if(!item.material || !item.material->baseColorTexture) continue;
            const auto &texture=*item.material->baseColorTexture;
            if(texture.source==path && !texture.image.isNull()
                && texture.image.pixelColor(texture.image.rect().center())==marker.pixelColor(0,0))
                return true;
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasReplacement(),15000);
    scene->returnToShelf();
    QTRY_COMPARE_WITH_TIMEOUT(scene->state(),darkeye::dvd_scene::DvdInteractionController::State::Idle,8000);
    QVERIFY(view.openWork(changed.first().id));
    QTRY_VERIFY_WITH_TIMEOUT(scene->isFullyExpanded(),8000);
    QTRY_VERIFY_WITH_TIMEOUT(hasReplacement(),15000);
    QVERIFY(canvas->lastError().isEmpty());
}

void ShelfPageTest::filtersByPrivateScope()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QString error;
    QVERIFY(publicConnection.open(temporaryDirectory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(privateConnection.open(temporaryDirectory.filePath(QStringLiteral("private.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicConnection, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private, &error));
    darkeye::WorkRepository works(publicConnection.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("FAVORITE-001");
    const auto id = works.insertComplete(work, {}, {}, {}, &error);
    QVERIFY(id.has_value());
    work.serialNumber = QStringLiteral("FAVORITE-002");
    const auto secondId = works.insertComplete(work, {}, {}, {}, &error);
    QVERIFY(secondId.has_value());
    darkeye::PrivateRepository privateRepository(privateConnection.database());
    QVERIFY(privateRepository.addFavoriteWork(*id, QStringLiteral("FAVORITE-001"), &error));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::ShelfPage page(publicConnection.database(), privateConnection.database(), themes);
    page.initialize();
    page.resize(1280,800);
    page.show();
    auto *scope = findWorkFilterControl<QComboBox>(page, "WorkScopeSelector");
    auto *count = findWorkFilterControl<QLabel>(page, "WorkCountLabel");
    QVERIFY(scope != nullptr);
    QVERIFY(count != nullptr);
    page.findChild<darkeye::WorkTagSelector *>()->clearSelection();
    scope->setCurrentText(QStringLiteral("收藏库范围"));
    QTRY_COMPARE(count->text(), QStringLiteral("过滤总数:1"));
    auto *scene = page.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene);
    QVERIFY(page.showWork(*id, false));
    QTRY_COMPARE(scene->state(), darkeye::dvd_scene::DvdInteractionController::State::Focused);
    QCOMPARE(page.focusedWorkId(), *id);
    QCOMPARE(page.expandedWorkId(), 0);
    QVERIFY(page.showWork(*id));
    QTRY_COMPARE(page.expandedWorkId(), *id);
    QVERIFY(privateRepository.addFavoriteWork(*secondId, work.serialNumber, &error));
    page.refreshCurrentFavorite();
    QCOMPARE(page.filteredWorkIds(), (QSet<qint64>{*id,*secondId}));
    QCOMPARE(page.expandedWorkId(), *id);
    QVERIFY(privateRepository.removeFavoriteWork(*id, &error));
    page.refreshCurrentFavorite();
    QCOMPARE(page.filteredWorkIds(), QSet<qint64>{*secondId});
    QCOMPARE(page.currentWorkId(), 0);
    scope->setCurrentText(QStringLiteral("已撸过"));
    QTRY_COMPARE(count->text(), QStringLiteral("过滤总数:0"));
}

void ShelfPageTest::heartTogglesPersistedFavorite_data()
{
    QTest::addColumn<int>("workCount");
    QTest::addColumn<bool>("initialFavorite");
    QTest::newRow("add-favorite") << 1 << false;
    QTest::newRow("remove-favorite") << 1 << true;
    QTest::newRow("virtualized-work") << 80 << false;
}

void ShelfPageTest::heartTogglesPersistedFavorite()
{
    QFETCH(int, workCount);
    QFETCH(bool, initialFavorite);
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection publicConnection, privateConnection;
    QString error;
    QVERIFY(publicConnection.open(temporaryDirectory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(privateConnection.open(temporaryDirectory.filePath(QStringLiteral("private.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicConnection, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private, &error));
    darkeye::WorkRepository works(publicConnection.database());
    darkeye::PrivateRepository favorites(privateConnection.database());
    qint64 workId = 0;
    QString serial;
    for (int index = 0; index < workCount; ++index)
    {
        darkeye::Work work;
        work.serialNumber = QStringLiteral("HEART-%1").arg(index, 3, 10, QLatin1Char('0'));
        const auto id = works.insertComplete(work, {}, {}, {}, &error);
        QVERIFY(id.has_value());
        workId = *id;
        serial = work.serialNumber;
    }
    if (initialFavorite) QVERIFY(favorites.addFavoriteWork(workId, serial, &error));
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::ShelfPage page(publicConnection.database(), privateConnection.database(), themes);
    page.initialize();
    page.resize(1280,800);
    page.show();
    auto *view = page.findChild<darkeye::DvdShelfView *>();
    QVERIFY(view != nullptr);
    darkeye::WorkSearch search;
    search.limit = 0;
    search.order = darkeye::WorkSortOrder::SerialAscending;
    view->setWorks(works.search(search, &error));
    QVERIFY(view->openWork(workId));
    auto *scene=view->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene != nullptr);
    QTRY_VERIFY(scene->isExpanded());
    const int virtualIndex = workCount - 1;
    QCOMPARE(scene->selectedId(),QString::number(workId));
    QCOMPARE(virtualIndex, workCount - 1);
    QCOMPARE(view->expandedWorkFavorited(), initialFavorite);
    QSignalSpy stateChanged(view, &darkeye::DvdShelfView::expandedWorkFavoritedChanged);
    QSignalSpy favoriteChanged(&page, &darkeye::ShelfPage::favoriteChanged);
    auto *favoriteButton=view->findChild<QAction *>("ShelfFavorite");
    QVERIFY(favoriteButton);
    favoriteButton->trigger();
    QCOMPARE(favorites.isFavoriteWork(workId, &error), !initialFavorite);
    QCOMPARE(view->expandedWorkFavorited(), !initialFavorite);
    QCOMPARE(stateChanged.count(), 1);
    QCOMPARE(favoriteChanged.count(), 1);
    QCOMPARE(favoriteChanged.first().at(0).toLongLong(), workId);
    QCOMPARE(favoriteChanged.first().at(1).toBool(), !initialFavorite);
    QVERIFY(scene->isExpanded());
    view->on_heart_clicked(virtualIndex);
    QCOMPARE(favorites.isFavoriteWork(workId, &error), initialFavorite);
    QCOMPARE(view->expandedWorkFavorited(), initialFavorite);
    QCOMPARE(favoriteChanged.count(), 2);
    // Match Python: consult the database even when another page changed it.
    if (initialFavorite) QVERIFY(favorites.removeFavoriteWork(workId, &error));
    else QVERIFY(favorites.addFavoriteWork(workId, serial, &error));
    view->on_heart_clicked(virtualIndex);
    QCOMPARE(favorites.isFavoriteWork(workId, &error), initialFavorite);
    QCOMPARE(view->expandedWorkFavorited(), initialFavorite);
    QCOMPARE(favoriteChanged.count(), 3);
    view->refresh_expanded_favorite_state(virtualIndex);
    QCOMPARE(view->expandedWorkFavorited(), initialFavorite);
    view->on_heart_clicked(-1);
    view->on_heart_clicked(workCount);
    QCOMPARE(favoriteChanged.count(), 3);
}

void ShelfPageTest::deletingExpandedWorkResetsScene_data()
{
    QTest::addColumn<int>("workCount");
    QTest::newRow("first-work") << 3;
    QTest::newRow("scrolled-work") << 100;
    QTest::newRow("last-work") << 1;
}

void ShelfPageTest::deletingExpandedWorkResetsScene()
{
    QFETCH(int, workCount);
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(temporaryDirectory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    darkeye::WorkRepository repository(connection.database());
    qint64 deletedId = 0;
    qint64 remainingId = 0;
    for (int index = 0; index < workCount; ++index)
    {
        darkeye::Work work;
        work.serialNumber = QStringLiteral("DELETE-%1").arg(index, 3, 10, QLatin1Char('0'));
        const auto id = repository.insertComplete(work, {}, {}, {}, &error);
        QVERIFY(id.has_value());
        if (index == 0) remainingId = *id;
        if (index == workCount - 1) deletedId = *id;
    }

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::ShelfPage page(connection.database(), {}, themes);
    page.initialize();
    page.setFixedSize(1280,800);
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page));
    auto *view = page.findChild<darkeye::DvdShelfView *>();
    auto *count = findWorkFilterControl<QLabel>(page, "WorkCountLabel");
    QVERIFY(view != nullptr);
    QVERIFY(count != nullptr);
    auto *scene=view->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene != nullptr);
    page.findChild<darkeye::WorkTagSelector *>()->clearSelection();
    QVERIFY(page.showWork(deletedId));
    auto *sort = findWorkFilterControl<QComboBox>(page, "WorkSortSelector");
    QVERIFY(sort != nullptr);
    sort->setCurrentText(QStringLiteral("番号顺序"));
    page.refresh();
    QVERIFY(view->openWork(deletedId));
    QTRY_VERIFY2(scene->isExpanded(), qPrintable(QStringLiteral("selected=%1 state=%2 canExpand=%3 frames=%4")
        .arg(scene->selectedId()).arg(int(scene->state())).arg(scene->canExpand())
        .arg(scene->renderWidget()->statistics().submittedFrames)));
    if (workCount == 100) QVERIFY(view->shelfOffset() > 1.0);
    QSignalSpy offsetChanged(view, &darkeye::DvdShelfView::shelfOffsetChanged);
    QSignalSpy deleted(&page, &darkeye::ShelfPage::workDeleted);
    // Confirm the actual delete dialog against a temporary database only.
    QTimer::singleShot(0, &page, [] {
        for (QWidget *widget : QApplication::topLevelWidgets())
            if (auto *dialog = qobject_cast<QMessageBox *>(widget))
                dialog->button(QMessageBox::Yes)->click();
    });
    view->on_delete_clicked(workCount-1);
    QCOMPARE(deleted.count(), 1);
    QCOMPARE(deleted.first().first().toLongLong(), deletedId);
    const qreal shelfLength = qMax(0,scene->itemCount()-1)*0.0145;
    QVERIFY(view->shelfOffset() >= 0.0);
    QVERIFY(view->shelfOffset() <= shelfLength + 1e-5);
    if (workCount == 100) QVERIFY(view->shelfOffset() > 1.0);
    QCOMPARE(view->shelfOffset(), view->shelfTargetOffset());
    QCOMPARE(offsetChanged.isEmpty(),workCount==1);
    QVERIFY(scene->selectedId().isEmpty());
    QVERIFY(!scene->isExpanded());
    QCOMPARE(view->currentWorkId(), qint64(0));
    QVERIFY(view->expandedWorkCode().isEmpty());
    QCOMPARE(count->text(), workCount == 1 ? QStringLiteral("过滤总数:0")
                                         : QStringLiteral("过滤总数:%1").arg(workCount - 1));
    page.refresh();
    QTest::qWait(700);
    QVERIFY(!scene->isExpanded());
    QCOMPARE(scene->itemCount(),workCount-1);
    QCOMPARE(scene->visibleItemCount()>0,workCount>1);
    QVERIFY(!view->openWork(deletedId));
    if (workCount > 1)
    {
        QVERIFY(view->openWork(remainingId));
        QTRY_COMPARE(view->currentWorkId(), remainingId);
    }
}

void ShelfPageTest::tagFiltersCurrentShelfAndNavigationFollowsHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath("public.db"), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery tag(connection.database());
    QVERIFY(tag.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES('测试标签')")));
    const auto tagId = tag.lastInsertId().toLongLong();
    darkeye::WorkRepository repository(connection.database());
    const auto insert = [&](const QString &code, const QList<qint64> &tags) {
        darkeye::Work work;
        work.serialNumber = code;
        return repository.insertComplete(work, {}, {}, tags, &error);
    };
    const auto first = insert("BROWSE-001", {tagId});
    const auto second = insert("BROWSE-002", {tagId});
    const auto excluded = insert("BROWSE-003", {});
    const auto third = insert("BROWSE-004", {tagId});
    QVERIFY(first && second && excluded && third);

    darkeye::ThemeService themes(*qApp);
    darkeye::ShelfPage page(connection.database(), {}, themes);
    page.resize(1280, 800);
    page.initialize();
    page.show();
    page.resetWorkFilters();
    auto *view = page.findChild<darkeye::DvdShelfView *>();
    QVERIFY(view);
    auto *scene = view->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    auto *info = view->findChild<QScrollArea *>("ShelfCoverInfo");
    QVERIFY(scene && info);
    scene->renderWidget()->setAttribute(Qt::WA_TransparentForMouseEvents);
    QTRY_COMPARE(page.filteredWorks().size(), 4);
    QVERIFY(scene->focusItem(QString::number(*excluded)));
    QTRY_VERIFY(scene->state() == darkeye::dvd_scene::DvdInteractionController::State::Focused);
    scene->toggleOpen();
    QTRY_VERIFY(info->isVisible());
    scene->returnToShelf();
    QTRY_COMPARE(page.currentWorkId(), 0);
    QVERIFY(page.showWork(*first));
    QTRY_VERIFY(info->isVisible());
    const auto button = [&](const QString &name) { return info->findChild<QToolButton *>(name); };
    auto *tagButton = button(QStringLiteral("tag%1").arg(tagId));
    QVERIFY(tagButton);
    QTest::mouseClick(tagButton, Qt::LeftButton);
    const QSet<qint64> matching{*first, *second, *third};
    QTRY_COMPARE(page.filteredWorkIds(), matching);
    QCOMPARE(page.currentWorkId(), *first);
    QVERIFY(info->isVisible());

    QVERIFY(page.showWork(*second));
    QTRY_VERIFY(info->isVisible());
    auto *previous = view->findChild<QToolButton *>(QStringLiteral("ShelfPreviousWork"));
    auto *next = view->findChild<QToolButton *>(QStringLiteral("ShelfNextWork"));
    QVERIFY(previous && next);
    QVERIFY(previous->isVisible() && next->isVisible());
    QVERIFY(previous->text().isEmpty() && next->text().isEmpty());
    QCOMPARE(previous->toolTip(), QStringLiteral("上一个查看的作品"));
    QCOMPARE(next->toolTip(), QStringLiteral("下一个查看的作品"));
    QCOMPARE(previous->accessibleName(), previous->toolTip());
    QCOMPARE(next->accessibleName(), next->toolTip());
    QVERIFY(!previous->icon().pixmap(20, 20).isNull() && !next->icon().pixmap(20, 20).isNull());
    const auto caseBounds = scene->selectedCaseRect();
    QVERIFY(caseBounds);
    const auto offset = scene->renderWidget()->mapTo(view, QPoint());
    const auto box = caseBounds->translated(offset);
    QVERIFY(previous->geometry().center().x() < box.left());
    QVERIFY(next->geometry().center().x() > box.right());
    QVERIFY(previous->isEnabled());
    QVERIFY(!next->isEnabled());
    auto *canvas = scene->renderWidget();
    canvas->setFocus();
    QTest::keyClick(canvas, Qt::Key_Down);
    QCOMPARE(page.expandedWorkId(), *second);
    QTest::keyClick(canvas, Qt::Key_Up);
    QTRY_COMPARE(page.expandedWorkId(), *first);
    QTRY_VERIFY(info->isVisible());
    QVERIFY(previous->isEnabled() && next->isEnabled());
    QTest::mouseClick(previous, Qt::LeftButton);
    QTRY_COMPARE(page.expandedWorkId(), *excluded);
    QTRY_VERIFY(info->isVisible());
    QVERIFY(!previous->isEnabled());
    QVERIFY(next->isEnabled());
    QTest::keyClick(canvas, Qt::Key_Up);
    QCOMPARE(page.expandedWorkId(), *excluded);
    QCOMPARE(page.filteredWorkIds(), matching);
    QTest::keyClick(canvas, Qt::Key_Down);
    QTRY_COMPARE(page.expandedWorkId(), *first);
    QTRY_VERIFY(info->isVisible());
    QTest::mouseClick(next, Qt::LeftButton);
    QTRY_COMPARE(page.expandedWorkId(), *second);
    QTRY_VERIFY(info->isVisible());
    QTest::mouseClick(previous, Qt::LeftButton);
    QTRY_COMPARE(page.expandedWorkId(), *first);
    QTRY_VERIFY(info->isVisible());
    QVERIFY(page.showWork(*third));
    QTRY_VERIFY(info->isVisible());
    QCOMPARE(page.expandedWorkId(), *third);
    QVERIFY(previous->isEnabled());
    QVERIFY(!next->isEnabled());
    scene->returnToShelf();
    QTRY_COMPARE(page.currentWorkId(), 0);
    QCOMPARE(scene->itemCount(), matching.size());
    QVERIFY(previous->isHidden() && next->isHidden());

    QVERIFY(repository.setDeleted(*first, true, &error));
    QVERIFY(repository.setDeleted(*excluded, true, &error));
    page.refreshFromWorkspace(false, false);
    QVERIFY(page.showWork(*third));
    QTRY_COMPARE(page.currentWorkId(), *third);
    QTRY_VERIFY(scene->isFullyExpanded());
    QTRY_VERIFY(info->isVisible());
    QVERIFY(!previous->isEnabled() && !next->isEnabled());
}

void ShelfPageTest::routeJumpReplacesAnAlreadyExpandedWork()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(temporaryDirectory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    darkeye::WorkRepository repository(connection.database());
    qint64 firstId = -1;
    qint64 secondId = -1;
    QString firstSerial;
    QString secondSerial;
    // These adjacent entries both occupy local delegate index 30 after
    // virtualization.  That is the case which previously retained the old
    // delegate's frozen cover when a route jump arrived.
    for (int index = 0; index < 100; ++index)
    {
        darkeye::Work work;
        work.serialNumber = QStringLiteral("ROUTE-%1").arg(index, 3, 10, QLatin1Char('0'));
        const auto id = repository.insertComplete(work, {}, {}, {}, &error);
        QVERIFY(id.has_value());
        if (index == 40) { firstId = *id; firstSerial = work.serialNumber; }
        if (index == 41) { secondId = *id; secondSerial = work.serialNumber; }
    }

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::ShelfPage page(connection.database(), {}, themes);
    page.initialize();
    page.resize(1280,800);
    page.show();
    auto *view = page.findChild<darkeye::DvdShelfView *>(QStringLiteral("DvdShelfView"));
    QVERIFY(view != nullptr);

    auto *tags = page.findChild<darkeye::WorkTagSelector *>();
    QVERIFY(tags);
    tags->clearSelection();
    QTRY_COMPARE(page.filteredWorks().size(), 100);
    view->setShelfOffset(0);
    const auto originalOrder = page.filteredWorks();
    QVERIFY(page.showWork(firstId));
    QTRY_COMPARE(view->expandedWorkCode(), firstSerial);
    QCOMPARE(page.filteredWorks().first().id, originalOrder.first().id);
    QTest::qWait(600);
    QVERIFY(page.showWork(secondId));
    QTRY_COMPARE(view->expandedWorkCode(), secondSerial);
    // Allow the first delayed expand callback to run; it must not restore the
    // previous work after a new route request has arrived.
    QTest::qWait(650);
    QCOMPARE(view->expandedWorkCode(), secondSerial);
    auto *coverInfo=view->findChild<QScrollArea *>("ShelfCoverInfo");
    QVERIFY(coverInfo);
    QCOMPARE(coverInfo->findChild<QToolButton *>("ShelfCode")->text(),secondSerial);

    auto *scene = view->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene);
    auto *renderer = scene->renderWidget();
    QSignalSpy recovered(renderer, &darkeye::render3d::RhiSceneWidget::renderingRecovered);
    emit renderer->renderFailed();
    QVERIFY(!renderer->lastError().isEmpty());
    QTRY_VERIFY(!recovered.isEmpty());
    QVERIFY(renderer->lastError().isEmpty());
    QVERIFY(view->findChild<QLabel *>(QStringLiteral("ShelfSceneError"))->isHidden());
    const qreal jumpedShelfOffset = view->shelfTargetOffset();
    QVERIFY(jumpedShelfOffset > 0);
    scene->returnToShelf();
    QTRY_COMPARE(view->currentWorkId(), 0);
    QCOMPARE(view->shelfTargetOffset(), jumpedShelfOffset);
    QCOMPARE(view->shelfOffset(), jumpedShelfOffset);
    QVERIFY(page.showWork(secondId));
    QTRY_COMPARE(page.expandedWorkId(), secondId);

    auto updated = repository.findById(secondId, &error);
    QVERIFY(updated.has_value());
    updated->chineseTitle = QStringLiteral("采集后的新标题");
    QVERIFY(repository.updateDetails(*updated, &error));
    QSignalSpy expandedChanged(&page, &darkeye::ShelfPage::expandedWorkChanged);
    page.refreshFromWorkspace(false, false);
    QCOMPARE(view->expandedWorkTitle(), updated->chineseTitle);
    QCOMPARE(page.expandedWorkId(), secondId);
    QCOMPARE(view->expandedWorkCode(), secondSerial);
    QVERIFY(expandedChanged.isEmpty());

    scene->toggleOpen();
    QCOMPARE(page.expandedWorkId(), 0);
    page.refreshFromWorkspace(false, false);
    QCOMPARE(page.focusedWorkId(), secondId);
    QCOMPARE(page.expandedWorkId(), 0);

    scene->returnToShelf();
    QTRY_COMPARE(page.currentWorkId(), 0);
    const auto shelfOffset = view->shelfOffset();
    const auto shelfTargetOffset = view->shelfTargetOffset();
    page.refreshFromWorkspace(false, false);
    QCOMPARE(page.currentWorkId(), 0);
    QCOMPARE(view->shelfOffset(), shelfOffset);
    QCOMPARE(view->shelfTargetOffset(), shelfTargetOffset);

    auto *titleFilter = findWorkFilterControl<QLineEdit>(page, "WorkTitleFilter");
    QVERIFY(titleFilter);
    titleFilter->setText(updated->chineseTitle);
    QVERIFY(page.showWork(secondId));
    QTRY_COMPARE(page.expandedWorkId(), secondId);
    updated->chineseTitle = QStringLiteral("移出筛选结果的新标题");
    QVERIFY(repository.updateDetails(*updated, &error));
    page.refreshFromWorkspace(false, false);
    QVERIFY(page.filteredWorks().isEmpty());
    QCOMPARE(page.expandedWorkId(), 0);
    QCOMPARE(page.currentWorkId(), 0);
    QCOMPARE(scene->itemCount(), 0);
}

void ShelfPageTest::routeJumpKeepsExcludedWorksOutOfResults_data()
{
    QTest::addColumn<bool>("waitForFilter");
    QTest::newRow("pending-filter") << false;
    QTest::newRow("applied-filter") << true;
}

void ShelfPageTest::routeJumpKeepsExcludedWorksOutOfResults()
{
    QFETCH(bool, waitForFilter);
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection connection;
    darkeye::SqliteConnection privateConnection;
    QString error;
    QVERIFY(connection.open(temporaryDirectory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(privateConnection.open(temporaryDirectory.filePath(QStringLiteral("private.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private, &error));
    darkeye::WorkRepository repository(connection.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("ROUTE-FILTER-001");
    const auto id = repository.insertComplete(work, {}, {}, {}, &error);
    QVERIFY(id.has_value());

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::ShelfPage page(connection.database(), privateConnection.database(), themes);
    page.initialize();
    page.resize(1280,800);
    page.show();
    auto *serial = page.findChild<QLineEdit *>();
    auto *scope = findWorkFilterControl<QComboBox>(page, "WorkScopeSelector");
    auto *sort = findWorkFilterControl<QComboBox>(page, "WorkSortSelector");
    auto *count = findWorkFilterControl<QLabel>(page, "WorkCountLabel");
    auto *view = page.findChild<darkeye::DvdShelfView *>(QStringLiteral("DvdShelfView"));
    QVERIFY(serial != nullptr);
    QVERIFY(scope != nullptr);
    QVERIFY(sort != nullptr);
    QVERIFY(count != nullptr);
    QVERIFY(view != nullptr);
    scope->setCurrentIndex(1);
    sort->setCurrentIndex(3);
    serial->setText(QStringLiteral("no-match"));
    if (waitForFilter) QTest::qWait(100);

    QVERIFY(!page.showWork(*id));
    QCOMPARE(serial->text(), QStringLiteral("no-match"));
    QCOMPARE(scope->currentIndex(), 1);
    QCOMPARE(sort->currentIndex(), 3);
    QCOMPARE(count->text(), QStringLiteral("过滤总数:0"));
    QVERIFY(page.filteredWorks().isEmpty());
    QCOMPARE(page.expandedWorkId(), 0);

}

DARKEYE_TEST_MAIN(ShelfPageTest, QApplication)
#include "ShelfPageTest.moc"
