#include "QtTestEntry.h"

#include "crawler/CrawlerScheduler.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/WorkRepository.h"
#include "services/CrawlerPersistenceService.h"
#include "ui/pages/InboxPage.h"

#include <QAbstractItemModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

class CrawlerRefreshTest final : public QObject
{
    Q_OBJECT
private slots:
    void retainsHistoryAndAvoidsUnchangedRebuilds();
    void snapshotRepairsMissedQueueSignal();
    void publishesCommittedChangesOnly();
    void persistsWholeTitleMappedTags();
    void recrawlKeepsDownloadedFanart();
    void savesPlatformIdsAndCoverSources();
};

void CrawlerRefreshTest::retainsHistoryAndAvoidsUnchangedRebuilds()
{
    darkeye::CrawlerScheduler scheduler(QUrl(QStringLiteral("http://127.0.0.1:1")));
    scheduler.pause();
    darkeye::CrawlerPersistenceService persistence({}, {}, {}, darkeye::TranslationSettings{});
    darkeye::InboxPage page(scheduler, persistence);
    page.initialize();
    page.resize(180, 400);
    page.show();
    auto *completed = page.findChild<QListWidget *>(QStringLiteral("inboxCompletedList"));
    QVERIFY(completed);
    for (int index = 0; index < 60; ++index)
        persistence.finished(QStringLiteral("TEST-%1").arg(index), true, {});
    QCOMPARE(completed->count(), 60);
    auto *scrollArea = page.findChild<QScrollArea *>();
    QVERIFY(scrollArea);
    QTRY_VERIFY(completed->isVisible());
    QTRY_COMPARE(scrollArea->horizontalScrollBar()->maximum(), 0);
    auto *row = completed->itemWidget(completed->item(0));
    QTRY_VERIFY(row->width() <= completed->viewport()->width());
    completed->doItemsLayout();
    QVERIFY(completed->verticalScrollBar()->maximum() > 0);
    completed->verticalScrollBar()->setValue(completed->verticalScrollBar()->maximum() / 2);
    const int position = completed->verticalScrollBar()->value();
    QSignalSpy resets(completed->model(), &QAbstractItemModel::modelReset);
    auto *timer = page.findChild<QTimer *>(QStringLiteral("inboxSnapshotTimer"));
    QVERIFY(timer);
    QCOMPARE(timer->interval(), 1000);
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    scheduler.queueChanged();
    QCOMPARE(resets.count(), 0);
    QCOMPARE(completed->verticalScrollBar()->value(), position);
    persistence.finished(QStringLiteral("TEST-60"), true, {});
    QCOMPARE(completed->count(), 61);
    QCOMPARE(completed->verticalScrollBar()->value(), position);
    resets.clear();
    persistence.completenessChanged(QStringLiteral("TEST-0"), {{QStringLiteral("cover"), true}});
    QVERIFY(resets.count() > 0);
    QCOMPARE(completed->verticalScrollBar()->value(), position);
    resets.clear();
    persistence.completenessChanged(QStringLiteral("TEST-0"), {{QStringLiteral("cover"), true}});
    QCOMPARE(resets.count(), 0);
}

void CrawlerRefreshTest::snapshotRepairsMissedQueueSignal()
{
    darkeye::CrawlerScheduler scheduler(QUrl(QStringLiteral("http://127.0.0.1:1")));
    scheduler.pause();
    darkeye::CrawlerPersistenceService persistence({}, {}, {}, darkeye::TranslationSettings{});
    darkeye::InboxPage page(scheduler, persistence);
    page.initialize();
    auto *pending = page.findChild<QListWidget *>(QStringLiteral("inboxPendingList"));
    QVERIFY(pending);
    {
        const QSignalBlocker blocker(&scheduler);
        scheduler.enqueue({QStringLiteral("TEST-001")});
        scheduler.pause();
    }
    QCOMPARE(pending->count(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(pending->count(), 1, 2500);
    QVERIFY(pending->item(0)->text().contains(QStringLiteral("TEST-001")));
    QSignalSpy resets(pending->model(), &QAbstractItemModel::modelReset);
    scheduler.queueChanged();
    QCOMPARE(resets.count(), 0);
}

void CrawlerRefreshTest::publishesCommittedChangesOnly()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    const QString databasePath = directory.filePath(QStringLiteral("public.db"));
    QVERIFY(connection.open(databasePath, false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    darkeye::CrawlerPersistenceService persistence(databasePath, {}, {}, darkeye::TranslationSettings{});
    QSignalSpy works(&persistence, &darkeye::CrawlerPersistenceService::worksChanged);
    QSignalSpy actresses(&persistence, &darkeye::CrawlerPersistenceService::actressesChanged);
    QSignalSpy actors(&persistence, &darkeye::CrawlerPersistenceService::actorsChanged);
    QSignalSpy finished(&persistence, &darkeye::CrawlerPersistenceService::finished);
    bool committedAtSignal = false;
    connect(&persistence, &darkeye::CrawlerPersistenceService::worksChanged, this, [&] {
        committedAtSignal = darkeye::WorkRepository(connection.database())
            .findIdBySerial(QStringLiteral("TEST-001")).has_value();
    });
    persistence.persist(QStringLiteral("TEST-001"),
                        {{QStringLiteral("cn_title"), QStringLiteral("Title")}},
                        {QStringLiteral("cn_title")});
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY(finished.first().at(1).toBool());
    QVERIFY(committedAtSignal);
    QCOMPARE(works.count(), 1);
    QCOMPARE(actresses.count(), 1);
    QCOMPARE(actors.count(), 1);

    darkeye::CrawlerPersistenceService invalid(directory.filePath(QStringLiteral("missing.db")),
                                               {}, {}, darkeye::TranslationSettings{});
    QSignalSpy invalidChanges(&invalid, &darkeye::CrawlerPersistenceService::worksChanged);
    QSignalSpy failed(&invalid, &darkeye::CrawlerPersistenceService::finished);
    invalid.persist(QStringLiteral("TEST-002"), {}, {QStringLiteral("cn_title")});
    QTRY_COMPARE(failed.count(), 1);
    QVERIFY(!failed.first().at(1).toBool());
    QCOMPARE(invalidChanges.count(), 0);
}

void CrawlerRefreshTest::persistsWholeTitleMappedTags()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    const QString path = directory.filePath(QStringLiteral("public.db"));
    QVERIFY(connection.open(path, false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    darkeye::CrawlerPersistenceService persistence(path, {}, {}, darkeye::TranslationSettings{});
    QSignalSpy finished(&persistence, &darkeye::CrawlerPersistenceService::finished);
    persistence.persist(QStringLiteral("MAPPED-001"),
        {{QStringLiteral("jp_title"), QStringLiteral("内射")}},
        {QStringLiteral("jp_title"), QStringLiteral("tag")});
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY2(finished.first().at(1).toBool(), qPrintable(finished.first().at(2).toString()));
    darkeye::WorkRepository works(connection.database());
    const auto id = works.findIdBySerial(QStringLiteral("MAPPED-001"), &error);
    QVERIFY(id.has_value());
    const auto details = works.findDetailsById(*id, &error);
    QVERIFY(details.has_value());
    QStringList names;
    for (const auto &tag : details->tags) names.append(tag.name);
    QVERIFY(names.contains(QStringLiteral("中出")));
    QVERIFY(!names.contains(QStringLiteral("中")));
    QVERIFY(!names.contains(QStringLiteral("出")));
}

void CrawlerRefreshTest::recrawlKeepsDownloadedFanart()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    const QString path = directory.filePath(QStringLiteral("public.db"));
    QVERIFY(connection.open(path, false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    darkeye::Work work;
    work.serialNumber = QStringLiteral("IPX-247");
    work.fanartJson = QString::fromUtf8(QJsonDocument(QJsonArray{QJsonObject{
        {QStringLiteral("url"), QStringLiteral("https://example.test/old.jpg")},
        {QStringLiteral("file"), QStringLiteral("IPX-247-fanart-1.jpg")}
    }}).toJson(QJsonDocument::Compact));
    darkeye::WorkRepository repository(connection.database());
    const auto id = repository.insertComplete(work, {}, {}, {}, &error);
    QVERIFY(id);

    darkeye::CrawlerPersistenceService persistence(path, {}, {}, darkeye::TranslationSettings{});
    QSignalSpy finished(&persistence, &darkeye::CrawlerPersistenceService::finished);
    const QJsonArray urls{QStringLiteral("https://example.test/new.jpg"),
                          QStringLiteral("https://example.test/old.jpg")};
    persistence.persist(work.serialNumber, {{QStringLiteral("fanart_url_list"), urls}},
                        {QStringLiteral("fanart")});
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY2(finished.first().at(1).toBool(), qPrintable(finished.first().at(2).toString()));
    const auto saved = repository.findById(*id);
    QVERIFY(saved);
    const auto entries = QJsonDocument::fromJson(saved->fanartJson.toUtf8()).array();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.at(0).toObject().value(QStringLiteral("file")).toString(),
             QStringLiteral("IPX-247-fanart-1.jpg"));
    QCOMPARE(entries.at(1).toObject().value(QStringLiteral("url")), urls.at(0));
}

void CrawlerRefreshTest::savesPlatformIdsAndCoverSources()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("public.db"));
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(path, false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public,
                                                            &error));
    darkeye::WorkRepository repository(connection.database());
    darkeye::CrawlerPersistenceService persistence(path, {}, {}, darkeye::TranslationSettings{});
    QSignalSpy finished(&persistence, &darkeye::CrawlerPersistenceService::finished);
    QSignalSpy downloads(&persistence, &darkeye::CrawlerPersistenceService::coverDownloadStarted);
    const QString serial = QStringLiteral("START-237");
    const QString first = QStringLiteral("https://example.test/z.jpg");
    const QString second = QStringLiteral("https://example.test/a.jpg");
    const QSet<QString> hiddenOnly{QStringLiteral("hidden_info")};
    const QSet<QString> coverOnly{QStringLiteral("cover")};
    persistence.persist(serial, {{QStringLiteral("fanza_video_id"), QStringLiteral("1start00237")},
                                 {QStringLiteral("fanza_dvd_id"), QStringLiteral("1start237")},
                                 {QStringLiteral("duga_id"), QStringLiteral("sodcreate-8581")},
                                 {QStringLiteral("mgs_id"), QStringLiteral("107START-237")},
                                 {QStringLiteral("cover_url_list"), QJsonArray{first, second, first}}},
                        hiddenOnly);
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY2(finished.last().at(1).toBool(), qPrintable(finished.last().at(2).toString()));
    const auto id = repository.findIdBySerial(serial);
    QVERIFY(id);
    const auto work = repository.findById(*id);
    QVERIFY(work);
    QCOMPARE(work->fanzaVideoId, QStringLiteral("1start00237"));
    QCOMPARE(work->fanzaDvdId, QStringLiteral("1start237"));
    QCOMPARE(work->dugaId, QStringLiteral("sodcreate-8581"));
    QCOMPARE(work->mgsId, QStringLiteral("107START-237"));

    const auto readSources = [&repository, id]() {
        const auto details = repository.findDetailsById(*id);
        return details ? details->coverSourceUrls : QStringList{};
    };
    QVERIFY(readSources().isEmpty());
    QCOMPARE(downloads.count(), 0);

    const QString third = QStringLiteral("https://example.test/m.jpg");
    persistence.persist(serial, {{QStringLiteral("mgs_id"), QStringLiteral("updated-mgs")},
                                 {QStringLiteral("cover_url_list"), QJsonArray{first, second, first}}},
                        coverOnly);
    QTRY_COMPARE(finished.count(), 2);
    QVERIFY2(finished.last().at(1).toBool(), qPrintable(finished.last().at(2).toString()));
    const auto updated = repository.findById(*id);
    QVERIFY(updated);
    QCOMPARE(updated->fanzaVideoId, work->fanzaVideoId);
    QCOMPARE(updated->mgsId, work->mgsId);
    QCOMPARE(readSources(), QStringList({first, second}));
    QCOMPARE(downloads.count(), 1);
    QCOMPARE(downloads.last().at(1).toInt(), 2);

    persistence.persist(serial, {{QStringLiteral("mgs_id"), QStringLiteral("updated-mgs")},
                                 {QStringLiteral("cover_url_list"), QJsonArray{third}}},
                        hiddenOnly);
    QTRY_COMPARE(finished.count(), 3);
    QVERIFY2(finished.last().at(1).toBool(), qPrintable(finished.last().at(2).toString()));
    QCOMPARE(repository.findById(*id)->mgsId, QStringLiteral("updated-mgs"));
    QCOMPARE(readSources(), QStringList({first, second}));
    QCOMPARE(downloads.count(), 1);

    persistence.persist(serial, {{QStringLiteral("cover_url_list"), QJsonArray{second, third}}},
                        coverOnly);
    QTRY_COMPARE(finished.count(), 4);
    QVERIFY2(finished.last().at(1).toBool(), qPrintable(finished.last().at(2).toString()));
    QCOMPARE(readSources(), QStringList({first, second, third}));

    persistence.persist(serial, {{QStringLiteral("fanza_video_id"), QStringLiteral("updated-video")},
                                 {QStringLiteral("fanza_dvd_id"), QStringLiteral(" ")},
                                 {QStringLiteral("duga_id"), QStringLiteral("updated-duga")},
                                 {QStringLiteral("mgs_id"), QStringLiteral(" updated-again ")}}, {});
    QTRY_COMPARE(finished.count(), 5);
    QVERIFY2(finished.last().at(1).toBool(), qPrintable(finished.last().at(2).toString()));
    const auto refreshed = repository.findById(*id);
    QVERIFY(refreshed);
    QCOMPARE(refreshed->fanzaVideoId, QStringLiteral("updated-video"));
    QCOMPARE(refreshed->fanzaDvdId, work->fanzaDvdId);
    QCOMPARE(refreshed->dugaId, QStringLiteral("updated-duga"));
    QCOMPARE(refreshed->mgsId, QStringLiteral("updated-again"));
}

DARKEYE_TEST_MAIN(CrawlerRefreshTest, QApplication)
#include "CrawlerRefreshTest.moc"
