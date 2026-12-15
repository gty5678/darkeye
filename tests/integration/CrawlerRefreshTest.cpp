#include "QtTestEntry.h"

#include "crawler/CrawlerScheduler.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/WorkRepository.h"
#include "services/capture/CrawlerPersistenceService.h"
#include "settings/Settings.h"
#include "ui/components/CrawlerFieldSelector.h"
#include "ui/pages/InboxPage.h"

#include <QAbstractItemModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QScopeGuard>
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
    void chineseFieldsFollowInterfaceLanguage_data();
    void chineseFieldsFollowInterfaceLanguage();
    void reusesMakerWhenCrawledNameMatchesAlias();
    void cleansRawTagsAndAppliesTitleMappings();
    void recrawlKeepsDownloadedFanart();
    void savesPlatformIdsAndCoverSources();
};

void CrawlerRefreshTest::chineseFieldsFollowInterfaceLanguage_data()
{
    QTest::addColumn<QString>("locale");
    QTest::addColumn<bool>("includesChinese");
    QTest::newRow("simplified-chinese") << QStringLiteral("zh_CN") << true;
    QTest::newRow("traditional-chinese") << QStringLiteral("zh_TW") << false;
    QTest::newRow("japanese") << QStringLiteral("ja") << false;
    QTest::newRow("korean") << QStringLiteral("ko") << false;
}

void CrawlerRefreshTest::chineseFieldsFollowInterfaceLanguage()
{
    using namespace darkeye;
    QFETCH(QString, locale);
    QFETCH(bool, includesChinese);
    const char *localeProperty = settings::activeInterfaceLocaleProperty;
    const QVariant originalLocale = qApp->property(localeProperty);
    const auto restoreLocale = qScopeGuard([&] { qApp->setProperty(localeProperty, originalLocale); });
    qApp->setProperty(localeProperty, locale);

    const QString chineseTitleKey = QStringLiteral("cn_title");
    const QString chineseStoryKey = QStringLiteral("cn_story");
    const QString japaneseTitleKey = QStringLiteral("jp_title");
    CrawlerFieldSelector selector;
    selector.selectAll();
    const auto fields = selector.selectedFields();
    QCOMPARE(fields.size(), includesChinese ? 15 : 13);
    QCOMPARE(fields.contains(chineseTitleKey), includesChinese);
    QCOMPARE(fields.contains(chineseStoryKey), includesChinese);
    QVERIFY(fields.contains(japaneseTitleKey));

    QTemporaryDir directory;
    SqliteConnection connection;
    QString error;
    const QString path = directory.filePath(QStringLiteral("public.db"));
    QVERIFY2(connection.open(path, false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error),
             qPrintable(error));
    CrawlerPersistenceService persistence(path, {}, {}, TranslationSettings{});
    QSignalSpy finished(&persistence, &CrawlerPersistenceService::finished);
    WorkRepository works(connection.database());
    const QString title = QStringLiteral("简体标题");
    const QString story = QStringLiteral("简体故事");
    const QString japaneseTitle = QStringLiteral("日本語のタイトル");
    const QJsonObject payload{{chineseTitleKey, title}, {chineseStoryKey, story},
                              {japaneseTitleKey, japaneseTitle}};

    const QString existingSerial = QStringLiteral("TEST-001");
    const QString existingTitle = QStringLiteral("原有标题");
    const QString existingStory = QStringLiteral("原有故事");
    qApp->setProperty(localeProperty, QStringLiteral("zh_CN"));
    persistence.persist(existingSerial, {{chineseTitleKey, existingTitle}, {chineseStoryKey, existingStory}},
                        {chineseTitleKey, chineseStoryKey});
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(finished.takeFirst().at(1).toBool());

    qApp->setProperty(localeProperty, locale);
    const QString newSerial = QStringLiteral("TEST-002");
    persistence.persist(newSerial, payload, {});
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(finished.takeFirst().at(1).toBool());
    const auto newId = works.findIdBySerial(newSerial);
    QVERIFY(newId.has_value());
    const auto newWork = works.findById(*newId);
    QVERIFY(newWork.has_value());
    QCOMPARE(newWork->chineseTitle, includesChinese ? title : QString{});
    QCOMPARE(newWork->chineseStory, includesChinese ? story : QString{});
    QCOMPARE(newWork->japaneseTitle, japaneseTitle);

    persistence.persist(existingSerial, payload, {chineseTitleKey, chineseStoryKey, japaneseTitleKey});
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(finished.takeFirst().at(1).toBool());
    const auto existingId = works.findIdBySerial(existingSerial);
    QVERIFY(existingId.has_value());
    const auto existingWork = works.findById(*existingId);
    QVERIFY(existingWork.has_value());
    QCOMPARE(existingWork->chineseTitle, includesChinese ? title : existingTitle);
    QCOMPARE(existingWork->chineseStory, includesChinese ? story : existingStory);
    QCOMPARE(existingWork->japaneseTitle, japaneseTitle);
}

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

void CrawlerRefreshTest::reusesMakerWhenCrawledNameMatchesAlias()
{
    using namespace darkeye;
    QTemporaryDir directory;
    SqliteConnection connection;
    QString error;
    const QString path = directory.filePath(QStringLiteral("public.db"));
    QVERIFY2(connection.open(path, false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error),
             qPrintable(error));

    ReferenceRepository references(connection.database());
    const auto makerId = references.create(
        {.kind = ReferenceKind::Maker, .japaneseName = QStringLiteral("Canonical Maker"),
         .aliases = QStringLiteral("Other Name, Old Maker , Long Old Maker")}, &error);
    QVERIFY2(makerId.has_value(), qPrintable(error));
    const auto makerCount = references.list(ReferenceKind::Maker).size();
    QVERIFY(!references.findByName(ReferenceKind::Maker, QStringLiteral("Old")).has_value());

    CrawlerPersistenceService persistence(path, {}, {}, TranslationSettings{});
    QSignalSpy finished(&persistence, &CrawlerPersistenceService::finished);
    persistence.persist(QStringLiteral("ALIAS-001"),
                        {{QStringLiteral("maker"), QStringLiteral("Old Maker")}},
                        {QStringLiteral("maker")});
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY2(finished.first().at(1).toBool(), qPrintable(finished.first().at(2).toString()));

    WorkRepository works(connection.database());
    const auto workId = works.findIdBySerial(QStringLiteral("ALIAS-001"), &error);
    QVERIFY2(workId.has_value(), qPrintable(error));
    const auto details = works.findDetailsById(*workId, &error);
    QVERIFY2(details.has_value(), qPrintable(error));
    QCOMPARE(details->work.makerId, makerId);
    QCOMPARE(references.list(ReferenceKind::Maker).size(), makerCount);

    QVERIFY(references.create(
        {.kind = ReferenceKind::Maker, .japaneseName = QStringLiteral("Conflicting Maker"),
         .aliases = QStringLiteral("Old Maker")}, &error).has_value());
    finished.clear();
    persistence.persist(QStringLiteral("ALIAS-002"),
                        {{QStringLiteral("maker"), QStringLiteral("Old Maker")}},
                        {QStringLiteral("maker")});
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY(!finished.first().at(1).toBool());
    QVERIFY(!works.findIdBySerial(QStringLiteral("ALIAS-002")).has_value());
    QCOMPARE(references.list(ReferenceKind::Maker).size(), makerCount + 1);

    const auto exactId = references.create(
        {.kind = ReferenceKind::Maker, .japaneseName = QStringLiteral("Old Maker")}, &error);
    QVERIFY(exactId.has_value());
    QCOMPARE(references.findByName(ReferenceKind::Maker, QStringLiteral("Old Maker")), exactId);
}

void CrawlerRefreshTest::cleansRawTagsAndAppliesTitleMappings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    const QString path = directory.filePath(QStringLiteral("public.db"));
    QVERIFY(connection.open(path, false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    darkeye::ReferenceRepository references(connection.database());
    const QString canonical = QStringLiteral("Test canonical tag");
    const QString alias = QStringLiteral("Test tag alias");
    QVERIFY2(references.createTag({.name = canonical, .aliases = {alias}}, &error),
             qPrintable(error));
    const auto tagCount = references.listTags().size();
    const QString newTag = QStringLiteral("New crawler tag");
    const QJsonArray rawTags{alias, canonical, QStringLiteral("  2026  "),
                             QStringLiteral("4時間以上作品"), QStringLiteral(" "),
                             QJsonValue::Null, newTag, newTag};

    darkeye::CrawlerPersistenceService persistence(path, {}, {}, darkeye::TranslationSettings{});
    QSignalSpy finished(&persistence, &darkeye::CrawlerPersistenceService::finished);
    persistence.persist(QStringLiteral("MAPPED-001"),
        {{QStringLiteral("jp_title"), QStringLiteral("内射")},
         {QStringLiteral("tag_list"), rawTags}},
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
    names.sort();
    QStringList expected{canonical, newTag, QStringLiteral("中出")};
    expected.sort();
    QCOMPARE(names, expected);
    QCOMPARE(references.listTags().size(), tagCount + 1);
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
    QVERIFY(!finished.last().at(1).toBool());
    QVERIFY(!finished.last().at(2).toString().isEmpty());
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
    QVERIFY(!finished.last().at(1).toBool());
    QVERIFY(!finished.last().at(2).toString().isEmpty());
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

    const QString fanzaCover = QStringLiteral(
        "https://awsimgsrc.dmm.co.jp/pics_dig/digital/video/1start00237/1start00237pl.jpg");
    QVERIFY2(repository.appendCoverSources(*id, serial, {fanzaCover}, &error), qPrintable(error));
    QCOMPARE(readSources(), QStringList({first, second, third, fanzaCover}));
    persistence.persist(serial, {{QStringLiteral("fanza_video_id"), QStringLiteral("1start00237")},
                                 {QStringLiteral("fanza_dvd_id"), QStringLiteral("1start237")},
                                 {QStringLiteral("cover_url_list"), QJsonArray{fanzaCover, second, fanzaCover}}},
                        coverOnly);
    QTRY_COMPARE(finished.count(), 6);
    QVERIFY(!finished.last().at(1).toBool());
    QVERIFY(!finished.last().at(2).toString().isEmpty());
    QCOMPARE(readSources(), QStringList({fanzaCover, first, second, third}));
}

DARKEYE_TEST_MAIN(CrawlerRefreshTest, QApplication)
#include "CrawlerRefreshTest.moc"
