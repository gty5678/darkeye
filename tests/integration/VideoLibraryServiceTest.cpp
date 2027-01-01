#include "QtTestEntry.h"

#include "database/SqliteConnection.h"
#include "database/DataChangeSet.h"
#include "services/media/VideoLibraryService.h"

#include <QFile>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

class VideoLibraryServiceTest final : public QObject
{
    Q_OBJECT

private slots:
    void scansMissingSerialsAndSynchronizesPaths();
};

void VideoLibraryServiceTest::scansMissingSerialsAndSynchronizesPaths()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(temporary.filePath(QStringLiteral("video.db")), false, &error),
             qPrintable(error));
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral(
        "CREATE TABLE work(work_id INTEGER PRIMARY KEY, serial_number TEXT, "
        "video_url TEXT, is_deleted INTEGER DEFAULT 0)")));
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO work VALUES(1,'SONE-979','old-a.mp4',0),"
        "(2,'START-451','old-b.mp4',0),(3,'DELETED-1','old-d.mp4',1)")));

    const QString first = temporary.filePath(QStringLiteral("SONE-979-a.mp4"));
    const QString second = temporary.filePath(QStringLiteral("SONE-979-b.mkv"));
    const QString missing = temporary.filePath(QStringLiteral("NOPE-123.mp4"));
    const QString unknown = temporary.filePath(QStringLiteral("holiday.avi"));
    for (const QString &path : {first, second, missing, unknown}) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }

    darkeye::VideoLibraryService service(connection.database());
    const darkeye::VideoLibraryScanResult scan = service.scanMissingSerials({temporary.path()});
    QVERIFY2(scan.succeeded, qPrintable(scan.errorMessage));
    QCOMPARE(scan.scannedFiles, 4);
    QCOMPARE(scan.filesWithoutSerial.size(), 1);
    QCOMPARE(scan.missingSerials, QStringList({QStringLiteral("NOPE-123")}));

    QSignalSpy commits(&darkeye::DatabaseChanges::instance(), &darkeye::DatabaseChanges::committed);
    int count = 0;
    darkeye::VideoScanCallbacks callbacks;
    callbacks.onVideo = [&] { ++count; };
    callbacks.cancelled = [&] { return count >= 2; };
    QVERIFY(!service.scanMissingSerials({temporary.path()}, callbacks).succeeded);
    QCOMPARE(count, 2);
    count = 0;
    QVERIFY(!service.synchronizeVideoUrls({temporary.path()}, callbacks).succeeded);
    QCOMPARE(count, 2);
    QCOMPARE(commits.size(), 0);
    QVERIFY(query.exec("SELECT COUNT(*) FROM work WHERE video_url LIKE 'old-%'"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 3);
    query.finish();
    // Request cancellation after observing an uncommitted update on the same connection.
    bool sawWrite = false;
    callbacks.cancelled = [&] {
        QSqlQuery probe(connection.database());
        sawWrite = probe.exec("SELECT video_url FROM work WHERE work_id=1") && probe.next()
            && probe.value(0).toString() != QStringLiteral("old-a.mp4");
        return sawWrite;
    };
    QVERIFY(!service.synchronizeVideoUrls({temporary.path()}, callbacks).succeeded);
    QVERIFY(sawWrite);
    QCOMPARE(commits.size(), 0);
    QVERIFY(query.exec("SELECT COUNT(*) FROM work WHERE video_url LIKE 'old-%'"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 3);
    query.finish();
    QVERIFY(query.exec("CREATE TRIGGER reject_clear BEFORE UPDATE ON work WHEN NEW.video_url IS NULL "
                       "BEGIN SELECT RAISE(ABORT, 'reject'); END"));
    const auto failed = service.synchronizeVideoUrls({temporary.path()});
    QVERIFY(!failed.succeeded);
    QCOMPARE(failed.updatedWorks, 0);
    QCOMPARE(commits.size(), 0);
    QVERIFY(query.exec("SELECT video_url FROM work WHERE work_id=1"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("old-a.mp4"));
    query.finish();
    QVERIFY(query.exec("DROP TRIGGER reject_clear"));
    const darkeye::VideoLibraryScanResult sync =
        service.synchronizeVideoUrls({temporary.path()});
    QVERIFY2(sync.succeeded, qPrintable(sync.errorMessage));
    QCOMPARE(sync.scannedFiles, 4);
    QCOMPARE(sync.unmatchedSerials, 1);
    QCOMPARE(sync.updatedWorks, 3);
    QCOMPARE(commits.size(), 1);
    const auto batch = commits.first()[1].value<darkeye::DataChangeSet>();
    QVERIFY(batch.has(darkeye::WorkMetadataChanged) && !batch.fullGraph());
    const auto repeated = service.synchronizeVideoUrls({temporary.path()});
    QVERIFY(repeated.succeeded);
    QCOMPARE(repeated.updatedWorks, 0);
    QCOMPARE(commits.size(), 1);

    QVERIFY(query.exec(QStringLiteral("SELECT video_url FROM work WHERE work_id=1")));
    QVERIFY(query.next());
    const QStringList stored = query.value(0).toString().split(QLatin1Char(','));
    QCOMPARE(stored.size(), 2);
    QVERIFY(stored.contains(QFileInfo(first).canonicalFilePath()));
    QVERIFY(stored.contains(QFileInfo(second).canonicalFilePath()));
    QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM work WHERE video_url IS NOT NULL")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 1);
}

DARKEYE_TEST_MAIN(VideoLibraryServiceTest, QCoreApplication)
#include "VideoLibraryServiceTest.moc"
