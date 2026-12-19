#include "QtTestEntry.h"
#include "TemporaryDatabases.h"

#include "database/SchemaManager.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/PrivateRepository.h"
#include "database/repositories/StatisticsRepository.h"
#include "database/repositories/WorkRepository.h"
#include "darkeye_ui/components/Charts.h"
#include "ui/pages/PersonalDataPanels.h"
#include "ui/pages/StatisticsChartPage.h"
#include "ui/pages/ActressBirthplacePage.h"
#include "ui/components/WorkFilter.h"
#include "ui/components/WorkTagSelector.h"
#include "ui/components/StatsOverviewCards.h"
#include "darkeye_ui/theme/ThemeService.h"

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QLabel>
#include <QLayout>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QSqlError>
#include <QScopeGuard>
#include <QTimer>
#include "motion/Motion.h"
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

namespace
{

// Two actresses, three works, duplicated watch records, and one actress
// related to two works: actress 1 -> works 1,2; actress 2 -> works 2,3.
bool seedWorkActressWeights(darkeye::test::TemporaryDatabases &databases, QString *error)
{
    const auto run = [error](QSqlQuery &query, const QString &sql) {
        if (query.exec(sql)) return true;
        *error = query.lastError().text();
        return false;
    };
    QSqlQuery publicSeed(databases.publicConnection.database());
    if (!run(publicSeed, QStringLiteral(
            "INSERT INTO actress(actress_id, birthday, height, waist, hip, cup, debut_date) VALUES "
            "(1, '1990-01-01', 160, 60, 85, 'C', '2015-01-01'), "
            "(2, '1992-01-01', 165, 65, 90, 'D', '2018-01-01')")))
        return false;
    if (!run(publicSeed, QStringLiteral(
            "INSERT INTO work(work_id, serial_number, release_date) VALUES "
            "(1, 'W-1', '2018-01-01'), (2, 'W-2', '2020-01-01'), (3, 'W-3', '2021-01-01')")))
        return false;
    if (!run(publicSeed, QStringLiteral(
            "INSERT INTO work_actress_relation(work_id, actress_id) VALUES (1,1),(2,1),(2,2),(3,2)")))
        return false;

    QSqlQuery privateSeed(databases.privateConnection.database());
    if (!run(privateSeed, QStringLiteral(
            "INSERT INTO favorite_work(work_id, serial_number) VALUES (1, 'W-1'), (2, 'W-2')")))
        return false;
    if (!run(privateSeed, QStringLiteral(
            "INSERT INTO favorite_actress(actress_id, jp_name) VALUES (2, 'Actress Two')")))
        return false;
    return run(privateSeed, QStringLiteral(
        "INSERT INTO masturbation(work_id, serial_number, start_time, rating) VALUES "
        "(1, 'W-1', '2025-01-01 10:00', 5), (1, 'W-1', '2025-01-02 10:00', 5), "
        "(2, 'W-2', '2025-01-03 10:00', 5), "
        "(3, 'W-3', '2025-01-04 10:00', 5), (3, 'W-3', '2025-01-05 10:00', 5), "
        "(3, 'W-3', '2025-01-06 10:00', 5)"));
}

} // namespace

class StatisticsRepositoryTest final : public QObject
{
    Q_OBJECT

private slots:
    void reproducesOverviewAndPersonalStatistics();
    void workToActressWeightMappingFollowsScopeRules();
    void workToActressRelationFailureReportsSqlError();
    void rendersPersonalDataPanels();
    void heatmapKeepsCommittedContentAcrossRequests();
    void heatmapAsyncSourceHintAndOutOfOrderCompletion();
    void shootingAgeHistogramKeepsBarsVisibleUnderCurve();
    void birthplaceMapCountsAndListsActressesByPrefecture();
    void workChartFollowsWorkTagQuery_data();
    void workChartFollowsWorkTagQuery();
    void summaryCardsAnimateSmallChangesWithoutChangingRealText();
    void barChartAnimatesSameScaleFadesAndInterrupts();
    void leaderboardRowsUseStablePrefectureIds();
};

void StatisticsRepositoryTest::birthplaceMapCountsAndListsActressesByPrefecture()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto motionRestore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO actress(actress_id, birthplace) VALUES "
        "(1, '冲绳县'), (2, '日本 沖縄県那覇市'), (3, '横浜市'), "
        "(4, '東京都/大阪府'), (5, NULL), (6, '非公開'), (7, '未填寫')")));
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO actress_name(actress_id, jp, name_type) VALUES "
        "(1, 'Okinawa One', 1), (1, 'Alternate Name', 0), (2, 'Okinawa Two', 1)")));

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::ActressBirthplacePage page(connection.database(), themes);
    page.resize(1100, 680);
    page.show();
    auto *chart = page.captureContent();
    QTRY_COMPARE(chart->accessibleName(), QStringLiteral("出身地分布"));
    QVERIFY(chart->accessibleDescription().contains(QStringLiteral("已定位 3 / 7 人 · 未知或未公开 3 · 其他或未识别 1")));
    QCoreApplication::processEvents();

    // Project a point on Okinawa's main island from the nationwide GeoJSON bounds.
    const QRectF viewport = QRectF(chart->rect()).adjusted(8, 8, -8, -8);
    const QRectF japan(QPointF(122.93826 * .8, -45.55682), QPointF(153.98607 * .8, -24.04588));
    const qreal scale = qMin(viewport.width() / japan.width(), viewport.height() / japan.height());
    const QPoint island = (viewport.center() + (QPointF(127.91 * .8, -26.49) - japan.center()) * scale).toPoint();
    const auto wheelAt = [chart, island](int delta) {
        QWheelEvent event(island, chart->mapToGlobal(island), {}, {0, delta},
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(chart, &event);
        QVERIFY(event.isAccepted());
    };
    // The chart exposes its view-model state as properties; these assertions
    // replace pixel comparisons of window grabs.
    QCOMPARE(chart->property("chartPoints").toLongLong(), 2);
    QVERIFY(!chart->property("chartEmpty").toBool());
    QVERIFY(chart->property("chartMessage").toString().isEmpty());
    QCOMPARE(chart->property("mapZoom").toDouble(), 1.0);
    QCOMPARE(chart->property("mapOffset").toPointF(), QPointF());
    QCOMPARE(chart->property("mapHoveredPrefecture").toInt(), -1);
    QCOMPARE(chart->property("mapSelectedPrefecture").toInt(), -1);

    QTest::mouseMove(chart, island);
    const int islandPrefecture = chart->property("mapHoveredPrefecture").toInt();
    QVERIFY(islandPrefecture >= 0);
    QCOMPARE(chart->property("mapZoom").toDouble(), 1.0);
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(chart, &leave);
    QCOMPARE(chart->property("mapHoveredPrefecture").toInt(), -1);
    QCOMPARE(chart->property("mapZoom").toDouble(), 1.0);
    QCOMPARE(chart->property("mapOffset").toPointF(), QPointF());

    auto *sidebar = page.findChild<QWidget *>(QStringLiteral("BirthplaceSidebar"));
    QVERIFY(sidebar);
    QVERIFY(chart->width() >= page.width() * .65);
    QVERIFY(chart->width() <= page.width() * .75);
    QPushButton *reset = sidebar->findChild<QPushButton *>();
    QVERIFY(reset);
    QListWidget *ranking = nullptr;
    QListWidget *names = nullptr;
    for (auto *list : sidebar->findChildren<QListWidget *>()) {
        if (list->accessibleName() == QStringLiteral("地区排名"))
            ranking = list;
        else
            names = list;
    }
    QVERIFY(ranking);
    QVERIFY(names);
    QCOMPARE(ranking->count(), 2);
    QCOMPARE(ranking->item(0)->text(), QStringLiteral("沖縄県 · 2 人"));
    QCOMPARE(ranking->item(1)->text(), QStringLiteral("神奈川県 · 1 人"));

    wheelAt(240);
    const qreal zoomedFactor = chart->property("mapZoom").toDouble();
    QVERIFY(zoomedFactor > 1.0);
    const QPointF zoomedOffset = chart->property("mapOffset").toPointF();
    const QPoint dragged = island - QPoint(20, 0);
    QTest::mousePress(chart, Qt::LeftButton, Qt::NoModifier, island);
    QMouseEvent move(QEvent::MouseMove, dragged, chart->mapToGlobal(dragged),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(chart, &move);
    QTest::mouseRelease(chart, Qt::LeftButton, Qt::NoModifier, dragged);
    QVERIFY(chart->property("mapOffset").toPointF() != zoomedOffset);
    QCOMPARE(chart->property("mapZoom").toDouble(), zoomedFactor);
    QCOMPARE(ranking->currentRow(), -1);
    QTest::mouseClick(reset, Qt::LeftButton);
    QApplication::sendEvent(chart, &leave);
    QCOMPARE(chart->property("mapZoom").toDouble(), 1.0);
    QCOMPARE(chart->property("mapOffset").toPointF(), QPointF());

    QSignalSpy opened(&page, &darkeye::ActressBirthplacePage::actressDetailRequested);
    QTest::mouseClick(chart, Qt::LeftButton, Qt::NoModifier, island);
    QApplication::sendEvent(chart, &leave);
    QCOMPARE(chart->property("mapSelectedPrefecture").toInt(), islandPrefecture);
    QVERIFY(!page.selectedActressIds().isEmpty());
    QVERIFY(!page.findChild<QDialog *>());
    QCOMPARE(ranking->currentRow(), 0);
    QVERIFY(names->isVisible());

    QTest::mouseClick(chart, Qt::LeftButton, Qt::NoModifier, viewport.topLeft().toPoint() + QPoint(10, 10));
    QCOMPARE(chart->property("mapSelectedPrefecture").toInt(), -1);
    QVERIFY(page.selectedActressIds().isEmpty());
    QCOMPARE(chart->property("mapZoom").toDouble(), 1.0);
    QCOMPARE(chart->property("mapOffset").toPointF(), QPointF());
    QCOMPARE(ranking->currentRow(), -1);
    QVERIFY(ranking->selectedItems().isEmpty());
    QVERIFY(names->isHidden());
    QCOMPARE(names->count(), 0);

    QTest::mouseClick(chart, Qt::LeftButton, Qt::NoModifier, island);
    wheelAt(240);
    QTest::mouseClick(reset, Qt::LeftButton);
    QApplication::sendEvent(chart, &leave);
    QCOMPARE(chart->property("mapSelectedPrefecture").toInt(), islandPrefecture);
    QCOMPARE(chart->property("mapZoom").toDouble(), 1.0);
    QCOMPARE(chart->property("mapOffset").toPointF(), QPointF());
    QCOMPARE(page.selectedActressIds().size(), 2);
    QCOMPARE(ranking->currentRow(), 0);
    QCOMPARE(names->count(), 2);
    QCOMPARE(names->item(0)->text(), QStringLiteral("Okinawa One"));
    QCOMPARE(names->item(1)->text(), QStringLiteral("Okinawa Two"));
    QTest::mouseClick(names->viewport(), Qt::LeftButton, Qt::NoModifier,
                      names->visualItemRect(names->item(1)).center());
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.takeFirst().at(0).toLongLong(), 2);

    ranking->setCurrentRow(1);
    QCOMPARE(names->accessibleName(), QStringLiteral("神奈川県 · 1 人"));
    ranking->setCurrentRow(0);
    names->setFocus();
    QTest::keyClick(names, Qt::Key_Return);
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.takeFirst().at(0).toLongLong(), 1);

    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace='東京都' WHERE actress_id=5")));
    page.refresh();
    QCOMPARE(ranking->currentRow(), 0);
    QCOMPARE(ranking->count(), 3);
    QCOMPARE(names->count(), 2);
    QVERIFY(chart->accessibleDescription().contains(QStringLiteral("已定位 4 / 7 人 · 未知或未公开 2 · 其他或未识别 1")));

    // Stable prefecture codes drive a 200ms color transition; rapid refresh
    // continues from visible values and re-targets to the latest data.
    QVERIFY(chart->property("mapColorAnimating").toBool());
    QCOMPARE(chart->property("mapColorDurationMs").toInt(), 200);
    QCOMPARE(chart->property("mapColorProgress").toDouble(), 0.0);
    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace='北海道' WHERE actress_id=5")));
    page.refresh();
    QVERIFY(chart->property("mapColorAnimating").toBool());
    QTRY_COMPARE_WITH_TIMEOUT(chart->property("mapColorProgress").toDouble(), 1.0, 1500);
    QTRY_VERIFY_WITH_TIMEOUT(!chart->property("mapColorAnimating").toBool(), 1000);
    const auto displayedCounts = chart->property("mapDisplayCounts").toList();
    QCOMPARE(displayedCounts.size(), 47);
    QCOMPARE(displayedCounts.at(0).toDouble(), 1.0);   // 北海道 code 01
    QCOMPARE(displayedCounts.at(12).toDouble(), 0.0);  // 東京都 code 13
    QCOMPARE(displayedCounts.at(46).toDouble(), 2.0);  // 沖縄県 code 47
    QVERIFY(chart->accessibleDescription().contains(QStringLiteral("已定位 4 / 7 人")));

    // Runtime Full -> Reduced settles an in-flight map color transition to the
    // latest target immediately without leaving the old tween active.
    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace='福岡県' WHERE actress_id=5")));
    page.refresh();
    QVERIFY(chart->property("mapColorAnimating").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(chart->property("mapColorProgress").toDouble() > 0.1, 1000);
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(!chart->property("mapColorAnimating").toBool());
    QCOMPARE(chart->property("mapColorProgress").toDouble(), 1.0);
    QCOMPARE(chart->property("mapDisplayCounts").toList().at(39).toDouble(), 1.0); // 福岡県 code 40
    QCOMPARE(chart->property("mapDisplayCounts").toList().at(0).toDouble(), 0.0);
    Motion::setLevel(MotionLevel::Full);

    // Hiding the page settles an in-flight map transition with the latest
    // target; restoring it shows final colors without stale tweening.
    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace='宮城県' WHERE actress_id=5")));
    page.refresh();
    QVERIFY(chart->property("mapColorAnimating").toBool());
    page.hide();
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(!chart->property("mapColorAnimating").toBool(), 1000);
    QCOMPARE(chart->property("mapColorProgress").toDouble(), 1.0);
    QCOMPARE(chart->property("mapDisplayCounts").toList().at(3).toDouble(), 1.0); // 宮城県 code 04
    page.show();
    QCoreApplication::processEvents();
    QVERIFY(!chart->property("mapColorAnimating").toBool());
    QCOMPARE(chart->property("mapDisplayCounts").toList().at(3).toDouble(), 1.0);

    // Motion off commits final colors immediately with zero duration.
    Motion::setLevel(MotionLevel::Off);
    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace='大阪府' WHERE actress_id=5")));
    page.refresh();
    QVERIFY(!chart->property("mapColorAnimating").toBool());
    QCOMPARE(chart->property("mapColorProgress").toDouble(), 1.0);
    QCOMPARE(chart->property("mapColorDurationMs").toInt(), 0);
    const auto immediateCounts = chart->property("mapDisplayCounts").toList();
    QCOMPARE(immediateCounts.at(26).toDouble(), 1.0);  // 大阪府 code 27
    QCOMPARE(immediateCounts.at(0).toDouble(), 0.0);

    // Empty data fades every prefecture to zero without changing the map kind.
    Motion::setLevel(MotionLevel::Full);
    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace=NULL")));
    page.refresh();
    QCOMPARE(chart->property("chartPoints").toLongLong(), 0);
    QVERIFY(chart->accessibleDescription().contains(QStringLiteral("已定位 0 / 7 人")));
    QTRY_VERIFY_WITH_TIMEOUT(!chart->property("mapColorAnimating").toBool(), 1500);
    for (const auto &value : chart->property("mapDisplayCounts").toList())
        QCOMPARE(value.toDouble(), 0.0);
}

void StatisticsRepositoryTest::workChartFollowsWorkTagQuery_data()
{
    QTest::addColumn<QString>("metricName");
    QTest::newRow("release-years") << QStringLiteral("作品发行趋势");
    QTest::newRow("shooting-age") << QStringLiteral("拍摄年龄分布");
}

void StatisticsRepositoryTest::workChartFollowsWorkTagQuery()
{
    QFETCH(QString, metricName);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    darkeye::SqliteConnection connection;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error),
             qPrintable(error));

    QSqlQuery seed(connection.database());
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag (tag_name) VALUES ('统计标签甲')")));
    const qint64 firstTag = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag (tag_name) VALUES ('统计标签乙')")));
    const qint64 secondTag = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO actress (actress_id, birthday) VALUES (1,'2000-01-01')")));
    darkeye::WorkRepository works(connection.database());
    darkeye::Work first;
    first.serialNumber = QStringLiteral("CHART-001");
    first.releaseDate = QStringLiteral("2020-01-01");
    const auto firstId = works.insertComplete(first, {1}, {}, {firstTag}, &error);
    QVERIFY2(firstId.has_value(), qPrintable(error));
    darkeye::Work second;
    second.serialNumber = QStringLiteral("CHART-002");
    second.releaseDate = QStringLiteral("2021-01-01");
    const auto secondId = works.insertComplete(second, {1}, {}, {secondTag}, &error);
    QVERIFY2(secondId.has_value(), qPrintable(error));

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::WorkFilter filter(connection.database(), {}, themes);
    filter.initialize();
    filter.resetToPublicLibrary(darkeye::WorkSortOrder::SerialAscending);
    auto *tags = filter.findChild<darkeye::WorkTagSelector *>();
    QVERIFY(tags);
    tags->setSelectedIds({firstTag, secondTag});
    const auto findCombo = [](QWidget &widget, const auto &matches) -> QComboBox * {
        for (auto *combo : widget.findChildren<QComboBox *>())
            if (matches(combo)) return combo;
        return nullptr;
    };
    auto *match = findCombo(filter, [](const QComboBox *combo) {
        return combo->property("workControlId").toString() == QStringLiteral("WorkTagMatchSelector");
    });
    QVERIFY(match);

    darkeye::StatisticsChartPage page(connection.database(), {}, themes, nullptr, &filter);
    page.resize(900, 600);
    page.show();
    auto *chart = page.captureContent();
    QVERIFY(chart);
    auto *metric = findCombo(page, [](const QComboBox *combo) {
        return combo->accessibleName() == QStringLiteral("统计项");
    });
    QVERIFY(metric);
    const int metricIndex = metric->findText(metricName);
    QVERIFY(metricIndex >= 0);
    metric->setCurrentIndex(metricIndex);
    auto *scope = findCombo(page, [](const QComboBox *combo) {
        return combo->accessibleName() == QStringLiteral("统计范围");
    });
    QVERIFY(scope);
    const int queryScope = scope->findText(QStringLiteral("当前作品筛选"));
    QVERIFY(queryScope >= 0);
    scope->setCurrentIndex(queryScope);
    QVERIFY(works.matchingWorkIds(filter.search()).isEmpty());
    QVERIFY(chart->property("chartEmpty").toBool());
    QCOMPARE(chart->property("chartPoints").toLongLong(), 0);
    QVERIFY(chart->property("chartMessage").toString().isEmpty());

    match->setCurrentText(QStringLiteral("包含任一所选标签"));
    QVERIFY(filter.flush());
    QCOMPARE(works.matchingWorkIds(filter.search()), (QSet<qint64>{*firstId, *secondId}));
    QCOMPARE(chart->property("chartPoints").toLongLong(), 2);
    QVERIFY(!chart->property("chartEmpty").toBool());
    QVERIFY(chart->property("chartMessage").toString().isEmpty());

    tags->setSelectedIds({firstTag});
    QVERIFY(filter.flush());
    QCOMPARE(works.matchingWorkIds(filter.search()), (QSet<qint64>{*firstId}));
    QCOMPARE(chart->property("chartPoints").toLongLong(), 1);
    QVERIFY(!chart->property("chartEmpty").toBool());
    QVERIFY(chart->property("chartMessage").toString().isEmpty());

    tags->setSelectedIds({firstTag, secondTag});
    match->setCurrentText(QStringLiteral("排除所有所选标签"));
    QVERIFY(filter.flush());
    QVERIFY(works.matchingWorkIds(filter.search()).isEmpty());
    QVERIFY(chart->property("chartEmpty").toBool());
    QCOMPARE(chart->property("chartPoints").toLongLong(), 0);
    QVERIFY(chart->property("chartMessage").toString().isEmpty());
}

void StatisticsRepositoryTest::reproducesOverviewAndPersonalStatistics()
{
    darkeye::test::TemporaryDatabases databases;
    QString errorMessage;
    QVERIFY2(databases.initialize(&errorMessage), qPrintable(errorMessage));

    darkeye::PersonRepository people(databases.publicConnection.database());
    const auto actressId = people.create(darkeye::PersonKind::Actress,
                                         QStringLiteral("统计演员"),
                                         QStringLiteral("統計女優"), &errorMessage);
    QVERIFY2(actressId.has_value(), qPrintable(errorMessage));
    const auto actorId = people.create(darkeye::PersonKind::Actor, QStringLiteral("统计男演员"),
                                       QStringLiteral("統計男優"), &errorMessage);
    QVERIFY2(actorId.has_value(), qPrintable(errorMessage));
    darkeye::WorkRepository works(databases.publicConnection.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("STATS-001");
    work.releaseDate = QStringLiteral("2020-01-01");
    work.director = QStringLiteral("统计导演");
    const auto workId = works.insertComplete(work, {*actressId}, {*actorId}, {}, &errorMessage);
    QVERIFY2(workId.has_value(), qPrintable(errorMessage));
    const auto unwatchedId = works.insertSerial(QStringLiteral("STATS-002"), &errorMessage);
    QVERIFY2(unwatchedId.has_value(), qPrintable(errorMessage));

    darkeye::PrivateRepository privateData(databases.privateConnection.database());
    QVERIFY(privateData.addFavoriteWork(*workId, work.serialNumber, &errorMessage));
    QVERIFY(privateData.addFavoriteWork(*unwatchedId, QStringLiteral("STATS-002"), &errorMessage));
    QVERIFY(privateData.addFavoriteActress(*actressId, QStringLiteral("統計女優"), &errorMessage));
    darkeye::StatisticsRepository statistics(databases.publicConnection.database(),
                                              databases.privateConnection.database());
    QVERIFY(!statistics.favoriteUnwatchedSalesCycle(&errorMessage).has_value());
    const QString now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    QVERIFY(privateData.addMasturbationRecord(*workId, work.serialNumber, now,
                                              QStringLiteral("tool"), 5, QString(), &errorMessage));
    QVERIFY(privateData.addSexualArousalRecord(QStringLiteral("2020-01-02 06:00"), QString(),
                                               &errorMessage));

    const auto overview = statistics.overview(&errorMessage);
    QVERIFY2(overview.has_value(), qPrintable(errorMessage));
    QCOMPARE(overview->workCount, 2);
    QCOMPARE(overview->actressCount, 1);
    QCOMPARE(overview->actorCount, 1);
    QCOMPARE(overview->favoriteWorkCount, 2);
    QCOMPARE(overview->favoriteActressCount, 1);
    const auto top = statistics.topActress(30, &errorMessage);
    QVERIFY2(top.has_value(), qPrintable(errorMessage));
    QCOMPARE(top->actressId, *actressId);
    QCOMPARE(top->name, QStringLiteral("统计演员"));
    QCOMPARE(top->recordCount, 1);
    QCOMPARE(statistics.recordCountInDays(90, darkeye::PersonalRecordKind::Masturbation,
                                          &errorMessage),
             1);
    QCOMPARE(statistics.favoriteUnwatchedSalesCycle(&errorMessage), std::optional<int>(90));
    QCOMPARE(statistics.earliestRecordYear(&errorMessage), 2020);

    QSqlQuery fixture(databases.publicConnection.database());
    QVERIFY2(fixture.exec(QStringLiteral("UPDATE actress SET birthday='2000-01-01'")),
             qPrintable(fixture.lastError().text()));
    QVERIFY(fixture.exec(QStringLiteral("INSERT INTO maker (jp_name) VALUES ('统计制作商')")));
    QVERIFY(fixture.exec(QStringLiteral("UPDATE work SET maker_id=(SELECT MAX(maker_id) FROM maker)")));

    // Soft deletion must exclude works in every work chart scope, even when
    // favorites and historical records still reference the deleted work.
    for (const bool deleted : {false, true, false})
    {
        QVERIFY(works.setDeleted(*workId, deleted, &errorMessage));
        const auto current = statistics.overview(&errorMessage);
        QVERIFY2(current.has_value(), qPrintable(errorMessage));
        QCOMPARE(current->workCount, deleted ? 1 : 2);
        QCOMPARE(current->recentThirtyDays, deleted ? 1 : 2);
        QCOMPARE(statistics.workAddedDates(&errorMessage).size(), deleted ? 1 : 2);
        const auto selectedYears = statistics.workReleaseYears(QSet<qint64>{*workId}, &errorMessage);
        QCOMPARE(selectedYears.size(), deleted ? 0 : 1);
        if (!selectedYears.isEmpty()) {
            QCOMPARE(selectedYears.first().label, QStringLiteral("2020"));
            QCOMPARE(selectedYears.first().value, 1.0);
        }
        QVERIFY(statistics.workReleaseYears(QSet<qint64>{*unwatchedId}, &errorMessage).isEmpty());
        QVERIFY(statistics.workReleaseYears(QSet<qint64>{}, &errorMessage).isEmpty());
        for (int scope = -1; scope <= 2; ++scope)
        {
            errorMessage.clear();
            const auto years = statistics.workReleaseYears(scope, &errorMessage);
            QCOMPARE(years.size(), deleted ? 0 : 1);
            if (!years.isEmpty()) QCOMPARE(years.first().value, 1.0);
            QCOMPARE(statistics.topDirectors(scope, &errorMessage).size(), deleted ? 0 : 1);
            const auto makers = statistics.topMakers(scope, &errorMessage);
            QCOMPARE(makers.size(), deleted && scope >= 1 ? 0 : 1);
            if (!makers.isEmpty()) QCOMPARE(makers.first().value, scope <= 0 ? (deleted ? 1.0 : 2.0)
                                                                     : (deleted ? 0.0 : 1.0));
            QCOMPARE(statistics.workActressAges(scope, &errorMessage).size(), deleted ? 0 : 1);
            QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
        }
    }
    const QString historicalTime =
        QDateTime::currentDateTime().addYears(-2).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    QVERIFY(privateData.addMasturbationRecord(*workId, work.serialNumber, historicalTime,
                                              QStringLiteral("tool"), 5, QString(), &errorMessage));
    const auto historicalTop = statistics.topActress(std::nullopt, &errorMessage);
    QVERIFY2(historicalTop.has_value(), qPrintable(errorMessage));
    QCOMPARE(historicalTop->actressId, *actressId);
    QCOMPARE(historicalTop->recordCount, 2);
    const auto lastYearTop = statistics.topActress(365, &errorMessage);
    QVERIFY2(lastYearTop.has_value(), qPrintable(errorMessage));
    QCOMPARE(lastYearTop->recordCount, 1);

    QVERIFY(fixture.exec(QStringLiteral(
        "UPDATE actress_name SET zh_tw='統計演員', ko='배우 이름' WHERE name_type=1")));
    const QMap<QString, QString> rankingNames{
        {QStringLiteral("zh_CN"), QStringLiteral("统计演员")},
        {QStringLiteral("zh_TW"), QStringLiteral("統計演員")},
        {QStringLiteral("ja"), QStringLiteral("統計女優")},
        {QStringLiteral("ko"), QStringLiteral("배우 이름")},
    };
    for (auto locale = rankingNames.cbegin(); locale != rankingNames.cend(); ++locale) {
        const auto ranking = statistics.mostRecordedActresses(&errorMessage, locale.key());
        QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
        QCOMPARE(ranking.size(), 1);
        QCOMPARE(ranking.first().label, locale.value());
        QCOMPARE(ranking.first().value, 2.0);
    }
    QVERIFY(fixture.exec(QStringLiteral("UPDATE actress_name SET ko=NULL")));
    const auto fallback = statistics.mostRecordedActresses(&errorMessage, QStringLiteral("ko"));
    QCOMPARE(fallback.size(), 1);
    QCOMPARE(fallback.first().label, QStringLiteral("統計女優"));
    QCOMPARE(fallback.first().value, 2.0);

}

void StatisticsRepositoryTest::workToActressWeightMappingFollowsScopeRules()
{
    darkeye::test::TemporaryDatabases databases;
    QString error;
    QVERIFY2(databases.initialize(&error), qPrintable(error));
    QVERIFY2(seedWorkActressWeights(databases, &error), qPrintable(error));

    darkeye::StatisticsRepository statistics(databases.publicConnection.database(),
                                              databases.privateConnection.database());
    const auto heights = [&](int scope) {
        error.clear();
        QMap<QString, qreal> mapped;
        for (const auto &value : statistics.actressHeights(scope, &error))
            mapped.insert(QString::number(value.value), value.weight);
        return mapped;
    };
    const auto debutYears = [&](int scope) {
        error.clear();
        QMap<QString, qreal> mapped;
        for (const auto &value : statistics.actressDebutYears(scope, &error))
            mapped.insert(value.label, value.value);
        return mapped;
    };
    const auto cups = [&](int scope) {
        error.clear();
        QMap<QString, qreal> mapped;
        for (const auto &value : statistics.cupDistribution(scope, &error))
            mapped.insert(value.label, value.value);
        return mapped;
    };
    const auto waistHips = [&](int scope) {
        error.clear();
        QMap<QString, qreal> mapped;
        for (const auto &value : statistics.waistHipDistribution(scope, &error))
            mapped.insert(QStringLiteral("%1x%2").arg(qRound(value.waist)).arg(qRound(value.hip)),
                          value.weight);
        return mapped;
    };

    const QMap<QString, qreal> allHeights{{QStringLiteral("160"), 1.0}, {QStringLiteral("165"), 1.0}};
    const QMap<QString, qreal> favoriteHeights{{QStringLiteral("165"), 1.0}};
    const QMap<QString, qreal> debutAll{{QStringLiteral("2015"), 1.0}, {QStringLiteral("2016"), 0.0},
                                         {QStringLiteral("2017"), 0.0}, {QStringLiteral("2018"), 1.0}};
    const QMap<QString, qreal> debutFavorite{{QStringLiteral("2018"), 1.0}};
    const QMap<QString, qreal> debutWeighted{{QStringLiteral("2015"), 3.0}, {QStringLiteral("2016"), 0.0},
                                              {QStringLiteral("2017"), 0.0}, {QStringLiteral("2018"), 4.0}};
    const QMap<QString, qreal> allCups{{QStringLiteral("C"), 1.0}, {QStringLiteral("D"), 1.0}};
    const QMap<QString, qreal> favoriteCups{{QStringLiteral("D"), 1.0}};
    const QMap<QString, qreal> weightedCups{{QStringLiteral("C"), 3.0}, {QStringLiteral("D"), 4.0}};
    const QMap<QString, qreal> allWaistHips{{QStringLiteral("60x85"), 1.0}, {QStringLiteral("65x90"), 1.0}};
    const QMap<QString, qreal> favoriteWaistHips{{QStringLiteral("65x90"), 1.0}};
    const QMap<QString, qreal> weightedWaistHips{{QStringLiteral("60x85"), 3.0}, {QStringLiteral("65x90"), 4.0}};

    // scope -1: public, every actress counted once.
    QCOMPARE(heights(-1), allHeights);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(debutYears(-1), debutAll);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(cups(-1), allCups);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(waistHips(-1), allWaistHips);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // scope 0: favorite actresses only, counted once.
    QCOMPARE(heights(0), favoriteHeights);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(debutYears(0), debutFavorite);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(cups(0), favoriteCups);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(waistHips(0), favoriteWaistHips);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // scope 1: recorded works. Heights keep per-actress accumulated work
    // weights (actress 1: works 1+2, actress 2: works 2+3); the other three
    // charts count each actress once.
    QCOMPARE(heights(1), (QMap<QString, qreal>{{QStringLiteral("160"), 2.0}, {QStringLiteral("165"), 2.0}}));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(debutYears(1), debutAll);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(cups(1), allCups);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(waistHips(1), allWaistHips);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // scope 2: recorded works weighted by watch count.
    QCOMPARE(heights(2), (QMap<QString, qreal>{{QStringLiteral("160"), 3.0}, {QStringLiteral("165"), 4.0}}));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(debutYears(2), debutWeighted);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(cups(2), weightedCups);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(waistHips(2), weightedWaistHips);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    for (const auto &value : statistics.waistHipDistribution(2, &error))
        QCOMPARE(value.ratio, value.waist / value.hip);

    // A valid empty relation set is not an error: scopes -1/0 are unaffected
    // and scopes 1/2 return empty results with no error message.
    QSqlQuery publicSeed(databases.publicConnection.database());
    QVERIFY2(publicSeed.exec(QStringLiteral("DELETE FROM work_actress_relation")),
             qPrintable(publicSeed.lastError().text()));
    QCOMPARE(heights(-1), allHeights);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(debutYears(-1), debutAll);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(cups(-1), allCups);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(waistHips(-1), allWaistHips);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(heights(0), favoriteHeights);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(debutYears(0), debutFavorite);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(cups(0), favoriteCups);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(waistHips(0), favoriteWaistHips);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    for (const int scope : {1, 2}) {
        QVERIFY(heights(scope).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(debutYears(scope).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(cups(scope).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(waistHips(scope).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
}

void StatisticsRepositoryTest::workToActressRelationFailureReportsSqlError()
{
    darkeye::test::TemporaryDatabases databases;
    QString error;
    QVERIFY2(databases.initialize(&error), qPrintable(error));
    QVERIFY2(seedWorkActressWeights(databases, &error), qPrintable(error));

    QSqlQuery publicSeed(databases.publicConnection.database());
    QVERIFY2(publicSeed.exec(QStringLiteral(
                 "ALTER TABLE work_actress_relation RENAME TO work_actress_relation_offline")),
             qPrintable(publicSeed.lastError().text()));

    darkeye::StatisticsRepository statistics(databases.publicConnection.database(),
                                              databases.privateConnection.database());

    // Scopes that do not consult the relation table keep working.
    for (const int scope : {-1, 0}) {
        error.clear();
        QVERIFY(!statistics.actressHeights(scope, &error).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        error.clear();
        QVERIFY(!statistics.actressDebutYears(scope, &error).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        error.clear();
        QVERIFY(!statistics.cupDistribution(scope, &error).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        error.clear();
        QVERIFY(!statistics.waistHipDistribution(scope, &error).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }

    for (const int scope : {1, 2}) {
        // An unavailable relation table is reported as a concrete SQL failure
        // instead of being disguised as an empty result.
        error.clear();
        QVERIFY(statistics.actressHeights(scope, &error).isEmpty());
        QVERIFY2(error.contains(QStringLiteral("work_actress_relation")), qPrintable(error));

        error.clear();
        QVERIFY(statistics.actressDebutYears(scope, &error).isEmpty());
        QVERIFY2(error.contains(QStringLiteral("work_actress_relation")), qPrintable(error));

        // Behavior change: cupDistribution used to ignore the relation query
        // failure and return empty without an error message.
        error.clear();
        QVERIFY(statistics.cupDistribution(scope, &error).isEmpty());
        QVERIFY2(error.contains(QStringLiteral("work_actress_relation")), qPrintable(error));

        error.clear();
        QVERIFY(statistics.waistHipDistribution(scope, &error).isEmpty());
        QVERIFY2(error.contains(QStringLiteral("work_actress_relation")), qPrintable(error));

        // A null error pointer returns safely without dereferencing it.
        QVERIFY(statistics.actressHeights(scope, nullptr).isEmpty());
        QVERIFY(statistics.actressDebutYears(scope, nullptr).isEmpty());
        QVERIFY(statistics.cupDistribution(scope, nullptr).isEmpty());
        QVERIFY(statistics.waistHipDistribution(scope, nullptr).isEmpty());
    }
}

void StatisticsRepositoryTest::heatmapKeepsCommittedContentAcrossRequests()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::test::TemporaryDatabases databases;
    QString error;
    QVERIFY2(databases.initialize(&error), qPrintable(error));
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application);
    darkeye::ThemeService themes(*application);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::PrivateRepository repository(databases.privateConnection.database());
    QVERIFY(repository.addMasturbationRecord(0, QString(), QStringLiteral("2025-01-15 10:00"),
                                             QString(), 3, QString(), &error));
    QVERIFY(repository.addLoveMakingRecord(QStringLiteral("2025-01-16 10:00"), 3,
                                           QString(), &error));
    QVERIFY(repository.addSexualArousalRecord(QStringLiteral("2020-03-01 06:00"),
                                              QString(), &error));

    auto *page = new darkeye::RecordHeatmapPage(
        databases.publicConnection.database(), databases.privateConnection.database(), themes);
    page->resize(1000, 420);
    page->show();
    QCoreApplication::processEvents();
    auto *title = page->findChild<QLabel *>(QStringLiteral("RecordHeatmapTitle"));
    auto *status = page->findChild<QLabel *>(QStringLiteral("RecordHeatmapStatus"));
    auto *stack = page->findChild<QStackedWidget *>();
    auto *heatmap = page->findChild<QWidget *>(QStringLiteral("PersonalRecordHeatmap"));
    QVERIFY(title && status && stack && heatmap);
    auto *chart = static_cast<darkeye::CalendarHeatmap *>(
        page->findChild<QWidget *>(QStringLiteral("PersonalRecordHeatmap")));
    QVERIFY(chart);
    const int currentYear = QDate::currentDate().year();
    QTRY_VERIFY_WITH_TIMEOUT(!page->isHeatmapWaiting(), 1500);
    QCoreApplication::processEvents();
    QCOMPARE(chart->year(), currentYear);
    QVERIFY(title->text() != QStringLiteral("加载中..."));
    QCOMPARE(stack->currentWidget(), static_cast<QWidget *>(heatmap));
    QVERIFY(page->heatmapError().isEmpty());
    QVERIFY(page->lastHeatmapQueryMs() >= 0);

    // Switching years keeps the committed chart and title visible, never
    // flashing the initial loading placeholder.
    QPushButton *year2025 = nullptr;
    QPushButton *year2024 = nullptr;
    QPushButton *year2020 = nullptr;
    for (auto *button : page->findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("2025")) year2025 = button;
        if (button->text() == QStringLiteral("2024")) year2024 = button;
        if (button->text() == QStringLiteral("2020")) year2020 = button;
    }
    QVERIFY(year2025 && year2020);
    const QString committedTitle = title->text();
    const int committedYear = chart->year();
    year2025->click();
    QCOMPARE(stack->currentWidget(), static_cast<QWidget *>(heatmap));
    QCOMPARE(title->text(), committedTitle);
    QCOMPARE(chart->year(), committedYear);
    QVERIFY(page->isHeatmapWaiting());
    if (year2024) year2024->click();
    year2020->click();
    year2025->click();
    QTRY_COMPARE(chart->year(), 2025);
    QCOMPARE(page->currentHeatmapYear(), 2025);
    QCOMPARE(title->text(), QStringLiteral("撸管1次在当年中"));
    QCOMPARE(chart->data().value(QDate(2025, 1, 15)), 1);
    QCOMPARE(chart->data().size(), 1);
    QVERIFY(page->heatmapError().isEmpty());

    // Same-year metric change updates title and chart together.
    auto *nextKind = page->findChild<QPushButton *>(QStringLiteral("RecordKindNext"));
    QVERIFY(nextKind);
    nextKind->click();
    QCOMPARE(stack->currentWidget(), static_cast<QWidget *>(heatmap));
    QTRY_COMPARE(title->text(), QStringLiteral("做爱1次在当年中"));
    QCOMPARE(page->currentRecordKindIndex(), 1);
    QCOMPARE(chart->data().value(QDate(2025, 1, 16)), 1);

    // Empty result remains distinguishable from a failed query.
    year2020->click();
    QTRY_COMPARE(chart->year(), 2020);
    QCOMPARE(title->text(), QStringLiteral("做爱0次在当年中"));
    QVERIFY(chart->data().isEmpty());
    QVERIFY(page->heatmapError().isEmpty());
    QVERIFY(!status->isVisible());

    QSqlQuery sql(databases.privateConnection.database());
    QVERIFY(sql.exec(QStringLiteral("ALTER TABLE masturbation RENAME TO masturbation_missing")));
    page->findChild<QPushButton *>(QStringLiteral("RecordKindPrevious"))->click();
    QTRY_VERIFY(!page->heatmapError().isEmpty());
    QVERIFY(status->isVisible());
    QCOMPARE(status->text(), QStringLiteral("加载失败"));
    // The last committed chart/title stay intact on failure.
    QCOMPARE(chart->year(), 2020);
    QCOMPARE(title->text(), QStringLiteral("做爱0次在当年中"));
    QVERIFY(sql.exec(QStringLiteral("ALTER TABLE masturbation_missing RENAME TO masturbation")));

    // Destroying the page with a queued request must not touch stale state.
    year2025->click();
    delete page;
    QCoreApplication::processEvents();
    QVERIFY(true);
}

void StatisticsRepositoryTest::heatmapAsyncSourceHintAndOutOfOrderCompletion()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::test::TemporaryDatabases databases;
    QString error;
    QVERIFY2(databases.initialize(&error), qPrintable(error));
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application);
    darkeye::ThemeService themes(*application);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::PrivateRepository repository(databases.privateConnection.database());
    QVERIFY(repository.addSexualArousalRecord(QStringLiteral("2020-03-01 06:00"),
                                              QString(), &error));

    struct PendingQuery {
        int year = 0;
        int kind = 0;
        darkeye::RecordHeatmapPage::HeatmapQueryCompletion completion;
    };
    QList<PendingQuery> pending;
    auto *page = new darkeye::RecordHeatmapPage(
        databases.publicConnection.database(), databases.privateConnection.database(), themes);
    page->setHeatmapQueryLoaderForTesting(
        [&pending](int year, int kind,
                   darkeye::RecordHeatmapPage::HeatmapQueryCompletion completion) {
        pending.append({year, kind, std::move(completion)});
    });
    page->resize(1000, 420);
    page->show();
    QCoreApplication::processEvents();
    QVERIFY(!pending.isEmpty());
    {
        auto initial = pending.takeFirst();
        initial.completion({}, QString(), 5);
    }
    QCoreApplication::processEvents();
    auto *status = page->findChild<QLabel *>(QStringLiteral("RecordHeatmapStatus"));
    auto *title = page->findChild<QLabel *>(QStringLiteral("RecordHeatmapTitle"));
    auto *chart = static_cast<darkeye::CalendarHeatmap *>(
        page->findChild<QWidget *>(QStringLiteral("PersonalRecordHeatmap")));
    QVERIFY(status && title && chart);
    struct VisibilitySpy final : QObject {
        int shows = 0;
        bool eventFilter(QObject *, QEvent *event) override {
            if (event->type() == QEvent::Show) ++shows;
            return false;
        }
    } visibility;
    status->installEventFilter(&visibility);
    const int currentYear = QDate::currentDate().year();
    QTRY_VERIFY(!page->isHeatmapWaiting());
    QCOMPARE(chart->year(), currentYear);
    QVERIFY(!status->isVisible());

    QPushButton *year2020 = nullptr;
    for (auto *button : page->findChildren<QPushButton *>())
        if (button->text() == QStringLiteral("2020")) year2020 = button;
    QVERIFY(year2020);

    // 50ms completion never flashes the 200ms waiting hint.
    year2020->click();
    QCoreApplication::processEvents();
    QCOMPARE(pending.size(), 1);
    {
        auto request = pending.takeFirst();
        QCOMPARE(request.year, 2020);
        auto completion = std::move(request.completion);
        QTimer::singleShot(50, page, [completion = std::move(completion)]() mutable {
            completion({{QDate(2020, 3, 1), 3}}, QString(), 50);
        });
    }
    QTest::qWait(30);
    QVERIFY(page->isHeatmapWaiting());
    QVERIFY(!status->isVisible());
    QTRY_COMPARE_WITH_TIMEOUT(chart->year(), 2020, 1000);
    QCOMPARE(title->text(), QStringLiteral("撸管3次在当年中"));
    QVERIFY(!status->isVisible());
    QCOMPARE(visibility.shows, 0);
    QCOMPARE(page->lastHeatmapQueryMs(), 50);

    // 250ms source shows the lightweight hint while the UI event loop stays
    // responsive; the previously committed title/chart remain visible.
    auto *nextKind = page->findChild<QPushButton *>(QStringLiteral("RecordKindNext"));
    QVERIFY(nextKind);
    nextKind->click();
    QCoreApplication::processEvents();
    QCOMPARE(pending.size(), 1);
    bool eventLoopTick = false;
    {
        auto request = pending.takeFirst();
        QTimer::singleShot(60, page, [&eventLoopTick] { eventLoopTick = true; });
        auto completion = std::move(request.completion);
        QTimer::singleShot(250, page, [completion = std::move(completion)]() mutable {
            completion({{QDate(2020, 3, 1), 4}}, QString(), 250);
        });
    }
    QVERIFY(!status->isVisible());
    QVERIFY(title->text() != QStringLiteral("加载中..."));
    const int showsBefore = visibility.shows;
    QTRY_COMPARE_WITH_TIMEOUT(title->text(), QStringLiteral("做爱4次在当年中"), 1000);
    QCoreApplication::processEvents();
    QVERIFY(eventLoopTick);
    QVERIFY(visibility.shows > showsBefore);
    QVERIFY(!status->isVisible());
    QCOMPARE(chart->data().value(QDate(2020, 3, 1)), 4);
    QCOMPARE(page->lastHeatmapQueryMs(), 250);
    QVERIFY(!page->isHeatmapWaiting());

    // A->B->C out-of-order completion: only the latest request may touch
    // title, chart, error/status or pending state.
    pending.clear();
    nextKind->click();
    nextKind->click();
    nextKind->click();
    QCOMPARE(pending.size(), 3);
    auto requestA = pending.takeAt(0);
    auto requestB = pending.takeAt(0);
    auto requestC = pending.takeAt(0);
    requestB.completion({{QDate(2020, 4, 4), 9}}, QString(), 20);
    QCoreApplication::processEvents();
    QVERIFY(page->isHeatmapWaiting());
    QCOMPARE(title->text(), QStringLiteral("做爱4次在当年中"));
    QCOMPARE(chart->data().value(QDate(2020, 3, 1)), 4);
    requestA.completion({}, QStringLiteral("stale failure"), 30);
    QCoreApplication::processEvents();
    QVERIFY(page->isHeatmapWaiting());
    QVERIFY(page->heatmapError().isEmpty());
    QCOMPARE(title->text(), QStringLiteral("做爱4次在当年中"));
    QVERIFY(!status->isVisible());
    requestC.completion({{QDate(2020, 5, 5), 2}}, QString(), 40);
    QCoreApplication::processEvents();
    QTRY_VERIFY(!page->isHeatmapWaiting());
    QCOMPARE(title->text(), QStringLiteral("做爱2次在当年中"));
    QCOMPARE(chart->data().size(), 1);
    QCOMPARE(chart->data().value(QDate(2020, 5, 5)), 2);
    QVERIFY(page->heatmapError().isEmpty());
    QVERIFY(!status->isVisible());
    QCOMPARE(page->lastHeatmapQueryMs(), 40);

    // Destroying the page before a delayed completion returns cannot write back.
    pending.clear();
    nextKind->click();
    QCoreApplication::processEvents();
    QVERIFY(!pending.isEmpty());
    auto delayed = pending.takeFirst();
    QPointer<darkeye::RecordHeatmapPage> guard(page);
    delete page;
    delayed.completion({{QDate(2020, 6, 6), 1}}, QString(), 10);
    QCoreApplication::processEvents();
    QVERIFY(guard.isNull());
}

void StatisticsRepositoryTest::shootingAgeHistogramKeepsBarsVisibleUnderCurve()
{
    darkeye::SqliteConnection publicConnection;
    QString error;
    QVERIFY2(publicConnection.open(QStringLiteral(":memory:"), false, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 publicConnection, darkeye::DatabaseKind::Public, &error),
             qPrintable(error));
    QSqlQuery fixture(publicConnection.database());
    QVERIFY(fixture.exec(QStringLiteral("INSERT INTO actress (actress_id, birthday) VALUES (1,'2000-01-01')")));
    QVERIFY(fixture.exec(QStringLiteral("INSERT INTO work (work_id, serial_number, release_date) "
                                        "VALUES (1,'STATS-001','2020-07-01')")));
    QVERIFY(fixture.exec(QStringLiteral("INSERT INTO work_actress_relation (work_id, actress_id) VALUES (1,1)")));

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::StatisticsChartPage page(publicConnection.database(), QSqlDatabase(), themes);
    page.resize(900, 600);
    page.show();
    auto *chart = page.captureContent();
    QVERIFY(chart);
    QComboBox *selector = nullptr;
    for (auto *combo : page.findChildren<QComboBox *>()) {
        if (combo->accessibleName() == QStringLiteral("统计项")) {
            selector = combo;
            break;
        }
    }
    QVERIFY(selector);
    const int shootingAge = selector->findText(QStringLiteral("拍摄年龄分布"));
    QVERIFY(shootingAge >= 0);
    selector->setCurrentIndex(shootingAge);
    QApplication::processEvents();

    // The histogram contains exactly one weighted age point in the 72-bin
    // range, which the chart paints as a bar under the age curve.
    QVERIFY(!chart->property("chartEmpty").toBool());
    QCOMPARE(chart->property("chartPoints").toLongLong(), 1);
    QCOMPARE(chart->property("histogramBins").toInt(), 72);
    QVERIFY(chart->property("chartMessage").toString().isEmpty());
}

void StatisticsRepositoryTest::rendersPersonalDataPanels()
{
    darkeye::test::TemporaryDatabases databases;
    QString errorMessage;
    QVERIFY2(databases.initialize(&errorMessage), qPrintable(errorMessage));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application);
    darkeye::ThemeService themes(*application);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::LibraryOverviewPage overview(databases.publicConnection.database(), databases.privateConnection.database(), themes);
    darkeye::TopActressesPage favorites(databases.publicConnection.database(), databases.privateConnection.database(),
                                       themes, databases.directory.path());
    darkeye::RecordHeatmapPage heatmap(databases.publicConnection.database(), databases.privateConnection.database(), themes);
    for (auto *panel : {static_cast<QWidget *>(&overview), static_cast<QWidget *>(&favorites),
                        static_cast<QWidget *>(&heatmap)}) {
        panel->resize(1200, 320);
        panel->show();
    }
    QApplication::processEvents();

    const auto counts = overview.findChildren<QWidget *>(QStringLiteral("StatisticsOverviewCard"));
    QCOMPARE(counts.size(), 7);
    const auto *firstCount = overview.findChild<QLabel *>(QStringLiteral("StatisticValue_0"));
    QVERIFY(firstCount);
    QCOMPARE(firstCount->text(), QStringLiteral("0"));
    QCOMPARE(firstCount->font().pixelSize(), 26);
    auto *countCard = firstCount->parentWidget();
    QCOMPARE(countCard->objectName(), QStringLiteral("StatisticsOverviewCard"));
    QCOMPARE(countCard->maximumWidth(), 148);
    QCOMPARE(countCard->sizePolicy().verticalPolicy(), QSizePolicy::Fixed);
    QVERIFY(countCard->width() > 0 && countCard->height() > 0);

    QVERIFY(heatmap.findChild<QWidget *>(QStringLiteral("PersonalRecordHeatmap")));
    QVERIFY(heatmap.findChild<QPushButton *>(QStringLiteral("RecordKindPrevious")));
    QVERIFY(heatmap.findChild<QPushButton *>(QStringLiteral("RecordKindNext")));
    QVERIFY(heatmap.findChild<QWidget *>(QStringLiteral("RecordYearButtonList")));
    const auto cards = favorites.findChildren<QWidget *>(QStringLiteral("PersonalSummaryCard"));
    QCOMPARE(cards.size(), 4);
    bool hasHistoricalCard = false;
    for (auto *label : favorites.findChildren<QLabel *>())
    {
        if (label->text() == QStringLiteral("历史最喜欢的女优"))
            hasHistoricalCard = true;
    }
    QVERIFY(hasHistoricalCard);
    for (auto *card : cards) {
        QVERIFY(card->graphicsEffect() == nullptr);
        QCOMPARE(card->size(), QSize(186, 266));
        // The soft shadow reserves its own margin around the 170x250 card body
        // and relies on a translucent top-level surface instead of a painted
        // opaque corner.
        QVERIFY(card->testAttribute(Qt::WA_TranslucentBackground));
        QVERIFY(!card->autoFillBackground());
        QVERIFY(card->layout() != nullptr);
        const QMargins margins = card->layout()->contentsMargins();
        QVERIFY(margins.left() >= 8 && margins.top() >= 8);
        QVERIFY(margins.right() >= 8 && margins.bottom() >= 8);
        const QRect body = card->rect().adjusted(8, 8, -8, -8);
        QCOMPARE(body.size(), QSize(170, 250));
        for (auto *child : card->findChildren<QWidget *>(Qt::FindDirectChildrenOnly))
            QVERIFY2(body.contains(child->geometry()), qPrintable(child->objectName()));
    }
    const QString previewPath = qEnvironmentVariable("DARKEYE_TEST_SNAPSHOT_PATH");
    if (!previewPath.isEmpty()) QVERIFY(overview.grab().save(previewPath));

    overview.resize(620, 112);
    auto *overviewScroll = overview.findChild<QScrollArea *>();
    QVERIFY(overviewScroll);
    QVERIFY(overviewScroll->widgetResizable());
    // Overview cards stack vertically, so a short window scrolls vertically
    // while the content width stays inside the viewport (no horizontal range).
    QTRY_VERIFY(overviewScroll->verticalScrollBar()->maximum() > 0);
    QCOMPARE(overviewScroll->horizontalScrollBar()->maximum(), 0);
    QVERIFY(overviewScroll->widget()->height() > overviewScroll->viewport()->height());
    QVERIFY(overviewScroll->widget()->width() <= overviewScroll->viewport()->width());
}

void StatisticsRepositoryTest::summaryCardsAnimateSmallChangesWithoutChangingRealText()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::test::TemporaryDatabases databases;
    QString error;
    QVERIFY2(databases.initialize(&error), qPrintable(error));
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application);
    darkeye::ThemeService themes(*application);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::WorkRepository works(databases.publicConnection.database());
    darkeye::StatsOverviewCards cards(databases.publicConnection.database(),
                                      databases.privateConnection.database(), themes);
    cards.show();
    auto *label = cards.findChild<QLabel *>(QStringLiteral("StatisticValue_0"));
    QVERIFY(label);
    QCOMPARE(label->text(), QStringLiteral("0"));
    auto addWork = [&](const QString &serial) {
        return works.insertSerial(serial, &error).has_value();
    };
    QVERIFY(addWork(QStringLiteral("SUM-1")));
    cards.refresh();
    // Copy/accessibility text is the true target immediately; only paint
    // shows the intermediate rounded number.
    QCOMPARE(label->text(), QStringLiteral("1"));
    QVERIFY(label->property("statisticAnimating").toBool());
    QCOMPARE(label->property("statisticDurationMs").toInt(), 150);
    QCOMPARE(label->property("statisticDisplayedValue").toDouble(), 0.0);
    QTRY_COMPARE_WITH_TIMEOUT(label->property("statisticProgress").toDouble(), 1.0, 1000);
    QTRY_COMPARE_WITH_TIMEOUT(label->property("statisticDisplayedValue").toDouble(), 1.0, 1000);
    QVERIFY(!label->property("statisticAnimating").toBool());

    // Interrupting a small change retargets from the current displayed value.
    QVERIFY(addWork(QStringLiteral("SUM-2")));
    cards.refresh();
    QCOMPARE(label->text(), QStringLiteral("2"));
    QVERIFY(label->property("statisticAnimating").toBool());
    QVERIFY(addWork(QStringLiteral("SUM-3")));
    cards.refresh();
    QCOMPARE(label->text(), QStringLiteral("3"));
    QVERIFY(label->property("statisticAnimating").toBool());
    const double mid = label->property("statisticDisplayedValue").toDouble();
    QVERIFY(mid >= 1.0 && mid <= 3.0);
    QTRY_COMPARE_WITH_TIMEOUT(label->property("statisticDisplayedValue").toDouble(), 3.0, 1000);

    // A large jump updates directly without intermediate values.
    for (int i = 4; i <= 8; ++i)
        QVERIFY(addWork(QStringLiteral("SUM-%1").arg(i)));
    cards.refresh();
    QCOMPARE(label->text(), QStringLiteral("8"));
    QVERIFY(!label->property("statisticAnimating").toBool());
    QCOMPARE(label->property("statisticDurationMs").toInt(), 0);
    QCOMPARE(label->property("statisticDisplayedValue").toDouble(), 8.0);

    // Motion off commits immediately.
    Motion::setLevel(MotionLevel::Off);
    QVERIFY(addWork(QStringLiteral("SUM-9")));
    cards.refresh();
    QCOMPARE(label->text(), QStringLiteral("9"));
    QVERIFY(!label->property("statisticAnimating").toBool());
    QCOMPARE(label->property("statisticDurationMs").toInt(), 0);
    QCOMPARE(label->property("statisticDisplayedValue").toDouble(), 9.0);

    // Hiding during a small change finishes silently with the latest value.
    Motion::setLevel(MotionLevel::Full);
    QVERIFY(addWork(QStringLiteral("SUM-10")));
    cards.refresh();
    QVERIFY(label->property("statisticAnimating").toBool());
    cards.hide();
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(!label->property("statisticAnimating").toBool(), 500);
    QCOMPARE(label->property("statisticProgress").toDouble(), 1.0);
    QCOMPARE(label->property("statisticDisplayedValue").toDouble(), 10.0);
    QCOMPARE(label->text(), QStringLiteral("10"));

    // Runtime Full -> Reduced finishes the in-flight number animation to the
    // formal target without intermediate painted text lingering.
    cards.show();
    QCoreApplication::processEvents();
    Motion::setLevel(MotionLevel::Full);
    QVERIFY(addWork(QStringLiteral("SUM-11")));
    cards.refresh();
    QCOMPARE(label->text(), QStringLiteral("11"));
    QVERIFY(label->property("statisticAnimating").toBool());
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(!label->property("statisticAnimating").toBool());
    QCOMPARE(label->property("statisticProgress").toDouble(), 1.0);
    QCOMPARE(label->property("statisticDisplayedValue").toDouble(), 11.0);
    QCOMPARE(label->text(), QStringLiteral("11"));
}

void StatisticsRepositoryTest::barChartAnimatesSameScaleFadesAndInterrupts()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::test::TemporaryDatabases databases;
    QString error;
    QVERIFY2(databases.initialize(&error), qPrintable(error));
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application);
    darkeye::ThemeService themes(*application);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    QSqlQuery seed(databases.publicConnection.database());
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES('统计动画甲')")));
    const qint64 tagA = seed.lastInsertId().toLongLong();
    QVERIFY(seed.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES('统计动画乙')")));
    const qint64 tagB = seed.lastInsertId().toLongLong();
    darkeye::WorkRepository works(databases.publicConnection.database());
    const auto addWork = [&](const QString &serial, const QString &date, qint64 tagId) {
        darkeye::Work work;
        work.serialNumber = serial;
        work.releaseDate = date;
        return works.insertComplete(work, {}, {}, {tagId}, &error).has_value();
    };
    QVERIFY(addWork(QStringLiteral("BAR-1"), QStringLiteral("2020-01-01"), tagA));
    QVERIFY(addWork(QStringLiteral("BAR-2"), QStringLiteral("2020-02-01"), tagA));
    QVERIFY(addWork(QStringLiteral("BAR-3"), QStringLiteral("2021-01-01"), tagB));
    QVERIFY(addWork(QStringLiteral("BAR-4"), QStringLiteral("2021-02-01"), tagA));

    darkeye::WorkFilter filter(databases.publicConnection.database(), {}, themes);
    filter.initialize();
    filter.resetToPublicLibrary(darkeye::WorkSortOrder::SerialAscending);
    auto *tags = filter.findChild<darkeye::WorkTagSelector *>();
    QVERIFY(tags);
    tags->setSelectedIds({tagA, tagB});
    const auto findCombo = [](QWidget &widget, const auto &matches) -> QComboBox * {
        for (auto *combo : widget.findChildren<QComboBox *>())
            if (matches(combo)) return combo;
        return nullptr;
    };
    auto *match = findCombo(filter, [](const QComboBox *combo) {
        return combo->property("workControlId").toString() == QStringLiteral("WorkTagMatchSelector");
    });
    QVERIFY(match);
    match->setCurrentText(QStringLiteral("包含任一所选标签"));
    QVERIFY(filter.flush());

    darkeye::StatisticsChartPage page(databases.publicConnection.database(),
                                      databases.privateConnection.database(), themes, nullptr, &filter);
    page.resize(900, 600);
    page.show();
    auto *chart = page.captureContent();
    QVERIFY(chart);
    auto *scope = findCombo(page, [](const QComboBox *combo) {
        return combo->accessibleName() == QStringLiteral("统计范围");
    });
    QVERIFY(scope);
    const int currentQuery = scope->findText(QStringLiteral("当前作品筛选"));
    QVERIFY(currentQuery >= 0);
    scope->setCurrentIndex(currentQuery);
    QCoreApplication::processEvents();
    QCOMPARE(chart->property("chartPoints").toLongLong(), 2);
    QVERIFY(!chart->property("chartEmpty").toBool());
    QVERIFY(!chart->property("chartBarAnimating").toBool());

    // Same categories and scale interpolate bar heights over 180ms.
    tags->setSelectedIds({tagA});
    QVERIFY(filter.flush());
    QVERIFY(chart->property("chartBarAnimating").toBool());
    QCOMPARE(chart->property("chartBarDurationMs").toInt(), 180);
    QVERIFY(!chart->property("chartBarFade").toBool());
    QCOMPARE(chart->property("chartBarProgress").toDouble(), 0.0);
    QCOMPARE(chart->property("chartBarDrawnValues").toList(),
             (QVariantList{2.0, 2.0}));
    QTRY_COMPARE_WITH_TIMEOUT(chart->property("chartBarProgress").toDouble(), 1.0, 1500);
    QTRY_COMPARE_WITH_TIMEOUT(chart->property("chartBarDrawnValues").toList(),
                               (QVariantList{2.0, 1.0}), 1000);
    QCOMPARE(chart->property("chartPoints").toLongLong(), 2);

    // Interrupt mid-interpolation with another target: final values are exact.
    tags->setSelectedIds({tagA, tagB});
    QVERIFY(filter.flush());
    QVERIFY(chart->property("chartBarAnimating").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(chart->property("chartBarProgress").toDouble() > 0.1, 1000);
    tags->setSelectedIds({tagA});
    QVERIFY(filter.flush());
    QVERIFY(chart->property("chartBarAnimating").toBool());
    QTRY_COMPARE_WITH_TIMEOUT(chart->property("chartBarDrawnValues").toList(),
                               (QVariantList{2.0, 1.0}), 1500);
    QTRY_VERIFY_WITH_TIMEOUT(!chart->property("chartBarAnimating").toBool(), 1000);

    // Runtime Full -> Reduced finishes an in-flight bar interpolation to the
    // exact target and stops the old animation driver.
    tags->setSelectedIds({tagA, tagB});
    QVERIFY(filter.flush());
    QVERIFY(chart->property("chartBarAnimating").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(chart->property("chartBarProgress").toDouble() > 0.1, 1000);
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(!chart->property("chartBarAnimating").toBool());
    QCOMPARE(chart->property("chartBarProgress").toDouble(), 1.0);
    QCOMPARE(chart->property("chartBarDrawnValues").toList(),
             (QVariantList{2.0, 2.0}));
    Motion::setLevel(MotionLevel::Full);

    // Adding another 2020 work with all tags changes the axis scale; the
    // chart fades instead of interpolating heights against different axes.
    QVERIFY(addWork(QStringLiteral("BAR-5"), QStringLiteral("2020-03-01"), tagB));
    page.refreshWorkQuery();
    QVERIFY(chart->property("chartBarAnimating").toBool());
    QVERIFY(chart->property("chartBarFade").toBool());
    QCOMPARE(chart->property("chartBarDurationMs").toInt(), 180);
    QTRY_COMPARE_WITH_TIMEOUT(chart->property("chartBarDrawnValues").toList(),
                               (QVariantList{3.0, 2.0}), 1500);

    // Empty scope result clears the chart without leaving animation active.
    const int favoriteScope = scope->findText(QStringLiteral("收藏库内"));
    QVERIFY(favoriteScope >= 0);
    scope->setCurrentIndex(favoriteScope);
    QCoreApplication::processEvents();
    QVERIFY(chart->property("chartEmpty").toBool());
    QCOMPARE(chart->property("chartPoints").toLongLong(), 0);
    QVERIFY(!chart->property("chartBarAnimating").toBool());

    // Motion off presents the final bars directly with zero duration.
    scope->setCurrentIndex(currentQuery);
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(!chart->property("chartBarAnimating").toBool(), 1000);
    Motion::setLevel(MotionLevel::Off);
    tags->setSelectedIds({tagA});
    QVERIFY(filter.flush());
    QVERIFY(!chart->property("chartBarAnimating").toBool());
    QCOMPARE(chart->property("chartBarDurationMs").toInt(), 0);
    QCOMPARE(chart->property("chartBarProgress").toDouble(), 1.0);
    QCOMPARE(chart->property("chartBarDrawnValues").toList(),
             (QVariantList{2.0, 1.0}));

    // Hidden page finishes its pending transition with the latest values.
    Motion::setLevel(MotionLevel::Full);
    tags->setSelectedIds({tagA, tagB});
    QVERIFY(filter.flush());
    QVERIFY(chart->property("chartBarAnimating").toBool());
    page.hide();
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(!chart->property("chartBarAnimating").toBool(), 500);
    QCOMPARE(chart->property("chartBarProgress").toDouble(), 1.0);
    QCOMPARE(chart->property("chartBarDrawnValues").toList(),
             (QVariantList{3.0, 2.0}));
}

void StatisticsRepositoryTest::leaderboardRowsUseStablePrefectureIds()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO actress(actress_id, birthplace) VALUES "
        "(1,'沖縄県'),(2,'沖縄県'),(3,'神奈川県'),(4,NULL)")));
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO actress_name(actress_id, jp, name_type) VALUES "
        "(1,'Okinawa One',1),(2,'Okinawa Two',1),(3,'Kanagawa One',1),(4,'Kanagawa Two',1)")));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::ActressBirthplacePage page(connection.database(), themes);
    page.resize(1100, 680);
    page.show();
    auto *chart = page.captureContent();
    QVERIFY(chart);
    QCoreApplication::processEvents();
    QListWidget *ranking = nullptr;
    for (auto *list : page.findChildren<QListWidget *>())
        if (list->accessibleName() == QStringLiteral("地区排名")) ranking = list;
    QVERIFY(ranking);
    QTRY_COMPARE(ranking->count(), 2);
    QVERIFY(!ranking->property("rankingAnimationActive").toBool());
    const int kanagawaId = ranking->item(1)->data(Qt::UserRole).toInt();
    QCOMPARE(kanagawaId, 13); // prefecture code 14 - 1
    const QRect kanagawaOldRect = ranking->visualItemRect(ranking->item(1));
    ranking->setCurrentRow(1);
    QCOMPARE(ranking->currentItem()->data(Qt::UserRole).toInt(), kanagawaId);
    QCOMPARE(page.selectedActressIds().size(), 1);

    // Counts change so Kanagawa overtakes Okinawa; rows move over ~180ms while
    // the selected entity stays selected and item text is always true data.
    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace='神奈川県' WHERE actress_id=4")));
    page.refresh();
    QCOMPARE(ranking->count(), 2);
    QCOMPARE(ranking->item(0)->data(Qt::UserRole).toInt(), kanagawaId);
    QCOMPARE(ranking->item(0)->text(), QStringLiteral("神奈川県 · 2 人"));
    QCOMPARE(ranking->currentRow(), 0);
    QCOMPARE(ranking->currentItem()->data(Qt::UserRole).toInt(), kanagawaId);
    QCOMPARE(page.selectedActressIds().size(), 2);
    QVERIFY(ranking->property("rankingAnimationActive").toBool());
    QCOMPARE(ranking->property("rankingAnimationDurationMs").toInt(), 180);
    QVERIFY(ranking->property("rankingAnimationProgress").toDouble() < 1.0);
    const QVariantMap initialRects = ranking->property("rankingRowRects").toMap();
    QVERIFY(initialRects.contains(QString::number(kanagawaId)));
    QCOMPARE(initialRects.value(QString::number(kanagawaId)).toRectF().y(),
             qreal(kanagawaOldRect.y()));
    QTest::qWait(40);
    const double midProgress = ranking->property("rankingAnimationProgress").toDouble();
    QVERIFY(midProgress > 0.0 && midProgress < 1.0);
    const QRectF midRect = ranking->property("rankingRowRects").toMap()
                               .value(QString::number(kanagawaId)).toRectF();
    const QRectF finalRect = QRectF(ranking->visualItemRect(ranking->item(0)));
    QVERIFY(midRect.y() < kanagawaOldRect.y());
    QVERIFY(midRect.y() > finalRect.y());
    QTRY_VERIFY_WITH_TIMEOUT(!ranking->property("rankingAnimationActive").toBool(), 1500);
    QCOMPARE(ranking->property("rankingAnimationProgress").toDouble(), 1.0);
    QCOMPARE(ranking->item(0)->text(), QStringLiteral("神奈川県 · 2 人"));
    QCOMPARE(ranking->currentItem()->data(Qt::UserRole).toInt(), kanagawaId);

    // A user press interrupts the row transition immediately; hit testing and
    // selection then use the committed row order.
    QVERIFY(query.exec(QStringLiteral(
        "UPDATE actress SET birthplace=NULL WHERE actress_id=4")));
    page.refresh();
    QVERIFY(ranking->property("rankingAnimationActive").toBool());
    const QPoint rowCenter = ranking->visualItemRect(ranking->item(0)).center();
    QTest::mousePress(ranking->viewport(), Qt::LeftButton, Qt::NoModifier, rowCenter);
    QVERIFY(!ranking->property("rankingAnimationActive").toBool());
    QCOMPARE(ranking->property("rankingAnimationProgress").toDouble(), 1.0);
    QTest::mouseRelease(ranking->viewport(), Qt::LeftButton, Qt::NoModifier, rowCenter);
    QCOMPARE(ranking->currentItem()->data(Qt::UserRole).toInt(), 46); // Okinawa row 0

    // Reduced keeps only short feedback; Off updates directly; runtime switch
    // cancels an in-flight Full transition.
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(query.exec(QStringLiteral(
        "UPDATE actress SET birthplace='神奈川県' WHERE actress_id IN (1,4)")));
    page.refresh();
    QCOMPARE(ranking->item(0)->data(Qt::UserRole).toInt(), kanagawaId);
    QVERIFY(ranking->property("rankingAnimationActive").toBool());
    QCOMPARE(ranking->property("rankingAnimationDurationMs").toInt(), 100);
    QTRY_VERIFY_WITH_TIMEOUT(!ranking->property("rankingAnimationActive").toBool(), 1000);

    Motion::setLevel(MotionLevel::Full);
    QVERIFY(query.exec(QStringLiteral(
        "UPDATE actress SET birthplace='沖縄県' WHERE actress_id IN (1,4)")));
    page.refresh();
    QVERIFY(ranking->property("rankingAnimationActive").toBool());
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(!ranking->property("rankingAnimationActive").toBool());
    QCOMPARE(ranking->property("rankingAnimationProgress").toDouble(), 1.0);
    QCOMPARE(ranking->item(0)->data(Qt::UserRole).toInt(), 46);

    Motion::setLevel(MotionLevel::Off);
    QVERIFY(query.exec(QStringLiteral(
        "UPDATE actress SET birthplace='神奈川県' WHERE actress_id IN (1,4)")));
    page.refresh();
    QVERIFY(!ranking->property("rankingAnimationActive").toBool());
    QCOMPARE(ranking->property("rankingAnimationDurationMs").toInt(), 0);
    QCOMPARE(ranking->item(0)->data(Qt::UserRole).toInt(), kanagawaId);

    // Empty ranking clears rows without leaving an animation active.
    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace=NULL")));
    page.refresh();
    QCOMPARE(ranking->count(), 0);
    QVERIFY(!ranking->property("rankingAnimationActive").toBool());
    QCOMPARE(ranking->property("rankingAnimationProgress").toDouble(), 1.0);
}

DARKEYE_TEST_MAIN(StatisticsRepositoryTest, QApplication)
#include "StatisticsRepositoryTest.moc"
