#include "database/DataChangeSet.h"
#include <QSignalSpy>
#include "QtTestEntry.h"

#include "ui/pages/NfoImport.h"
#include "services/collection/WorkEditingService.h"
#include "ui/pages/NfoExport.h"
#include <QXmlStreamReader>
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/WorkRepository.h"
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace darkeye;
namespace
{
bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
bool image(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QImage value(8, 8, QImage::Format_RGB32);
    value.fill(Qt::red);
    return value.save(path);
}
enum class EntryImportResult { Imported, PreflightFailed, NotActionable, WriteFailed };
struct EntryImportOutcome
{
    EntryImportResult result = EntryImportResult::PreflightFailed;
    QString message;
    explicit operator bool() const { return result == EntryImportResult::Imported; }
};
EntryImportOutcome importEntryAsDesktop(QSqlDatabase database, const QString &path, bool mdcz,
                                        const settings::Paths &paths,
                                        nfo::ImportMode mode = nfo::ImportMode::AddOnly)
{
    EntryImportOutcome outcome;
    const auto entries = nfo::preflight(database, {path}, mdcz, mode, &outcome.message);
    if (entries.isEmpty() || !outcome.message.isEmpty()) {
        outcome.result = EntryImportResult::PreflightFailed;
        return outcome;
    }
    const auto &entry = entries.first();
    if (!entry.actionable) {
        outcome.result = EntryImportResult::NotActionable;
        outcome.message = entry.message;
        return outcome;
    }
    outcome.result = nfo::applyEntry(database, entry, mdcz, mode, paths, &outcome.message)
        ? EntryImportResult::Imported : EntryImportResult::WriteFailed;
    return outcome;
}
}
class NfoImportTest final : public QObject
{
    Q_OBJECT
private slots:
    void reportsEveryFileAndRetriesOnlyFailures()
    {
        nfo::ImportReport report;
        using Outcome = nfo::ImportReport::Outcome;
        nfo::ImportEntry entry;
        entry.status = nfo::Status::New;
        for (int i = 0; i < 12; ++i) {
            entry.path = QString::number(i) + ".nfo";
            report.append(entry, Outcome::Failed, "write failed");
        }
        entry.path = "warning.nfo";
        report.append(entry, Outcome::Updated, "cover warning");
        entry.path = "cancelled.nfo";
        report.append(entry, Outcome::Pending);
        entry.path = "existing.nfo";
        entry.status = nfo::Status::Existing;
        report.append(entry, Outcome::Skipped);
        entry.path = "invalid.nfo";
        entry.status = nfo::Status::Invalid;
        entry.message = "bad XML";
        report.append(entry, Outcome::Skipped);
        QCOMPARE(report.lines.size(), 16);
        QCOMPARE(report.failed, 12);
        QCOMPARE(report.retryFiles.size(), 13);
        QVERIFY(report.lines.at(11).contains("11.nfo"));
        QVERIFY(report.lines.at(12).contains("cover warning"));
        QVERIFY(report.lines.last().contains("bad XML"));
        QCOMPARE(report.retryFiles.last(), entry.path);
        QVERIFY(!report.retryFiles.contains("warning.nfo"));
        QVERIFY(!report.retryFiles.contains("cancelled.nfo"));
    }

    void serialAndRoot_data();
    void serialAndRoot();
    void invalidSerialLeavesLibraryUntouched();
    void exportProfiles_data();
    void exportProfiles();
    void dates_data();
    void dates();
    void directChildrenAndSceneSources();
    void relativeImagesUseWorkingDirectory();
    void blockedImages_data();
    void blockedImages();
    void reusesMakerAlias();
    void mdczCastCreationAndFallback();
    void mdczFanartMigration();
    void preflightAndImportModes();
    void stalePlanAndRollback();
};

void NfoImportTest::exportProfiles_data()
{
    QTest::addColumn<int>("profile");
    QTest::newRow("Kodi") << int(nfo::ExportFormat::Kodi);
    QTest::newRow("MediaServer") << int(nfo::ExportFormat::MediaServer);
    QTest::newRow("Jvedio") << int(nfo::ExportFormat::Jvedio);
    QTest::newRow("MDCZ") << int(nfo::ExportFormat::Mdcz);
}

void NfoImportTest::exportProfiles()
{
    QFETCH(int, profile);
    const auto format = nfo::ExportFormat(profile);
    WorkDetails details;
    details.work.serialNumber = "TEST-01";
    details.work.japaneseTitle = "A & B <映画>";
    details.seriesName = "シリーズ";
    details.actresses.append({1, "女優"});
    details.actors.append({2, "男優"});
    QTemporaryDir temp;
    const settings::Paths paths(temp.path(), temp.path());
    details.coverSourceUrls.append(temp.filePath("source.jpg"));
    QVERIFY(image(details.coverSourceUrls.first()));
    const QString path = temp.filePath("TEST-01.nfo");
    QString error;
    QVERIFY2(nfo::exportWork(details, format, paths, path, "ja", &error), qPrintable(error));
    details.work.japaneseTitle = "overwrite";
    QVERIFY(!nfo::exportWork(details, format, paths, path, "ja", &error));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QXmlStreamReader xml(&file);
    QStringList cast;
    QString title, serial, series;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        if (xml.name() == u"title") title = xml.readElementText();
        else if (xml.name() == u"uniqueid") serial = xml.readElementText();
        else if (xml.name() == u"actor" && xml.readNextStartElement()) cast.append(xml.readElementText());
        else if (xml.name() == u"set") {
            if (format != nfo::ExportFormat::MediaServer) QVERIFY(xml.readNextStartElement());
            series = xml.readElementText();
        }
    }
    QVERIFY(!xml.hasError());
    QCOMPARE(title, QString("A & B <映画>"));
    QCOMPARE(serial, details.work.serialNumber);
    QCOMPARE(cast, QStringList({"女優", "男優"}));
    QCOMPARE(series, details.seriesName);
    if (format != nfo::ExportFormat::MediaServer) {
        SqliteConnection connection;
        QVERIFY2(connection.open(temp.filePath("public.db"), false, &error), qPrintable(error));
        QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error), qPrintable(error));
        const auto importedEntry = importEntryAsDesktop(connection.database(), path,
            format == nfo::ExportFormat::Mdcz, paths);
        QVERIFY2(importedEntry, qPrintable(importedEntry.message));
        WorkRepository works(connection.database());
        const auto id = works.findIdBySerial(serial);
        QVERIFY(id);
        const auto imported = works.findDetailsById(*id, &error, "ja");
        QVERIFY2(imported, qPrintable(error));
        QCOMPARE(imported->seriesName, series);
        QCOMPARE(imported->work.imageUrl, serial + ".jpg");
        const auto importedCover = QDir(paths.workCoverDirectory()).filePath(imported->work.imageUrl);
        QVERIFY(!QImage(importedCover).isNull());
        WorkEditRequest request;
        request.work = imported->work;
        request.coverDirectory = paths.workCoverDirectory();
        request.fanartDirectory = paths.fanartDirectory();
        request.originalCover = QString();
        const auto result = saveWorkEdit(connection.database(), request);
        QVERIFY2(result.committed, qPrintable(result.error));
        QVERIFY(!QFileInfo::exists(importedCover));
        QVERIFY(QFileInfo::exists(details.coverSourceUrls.first()));
    }
}

void NfoImportTest::serialAndRoot_data()
{
    QTest::addColumn<QByteArray>("xml");
    QTest::addColumn<bool>("mdcz");
    QTest::addColumn<QString>("serial");
    QTest::addColumn<QString>("error");
    QTest::newRow("previous Kodi export") << QByteArray("<movie><uniqueid type='darkeye'>A-1</uniqueid></movie>") << false << QStringLiteral("A-1") << QString{};
    QTest::newRow("invalid filename") << QByteArray("<movie><id>ABC?01</id></movie>") << false << QString{} << QStringLiteral("文件名");
    QTest::newRow("series separator") << QByteArray("<movie><num>ABC/01</num></movie>") << true << QString{} << QStringLiteral("文件名");
    QTest::newRow("33 ordinary rejects uniqueid") << QByteArray("<movie><uniqueid>A-1</uniqueid></movie>") << false << QString{} << QStringLiteral("缺少番号");
    QTest::newRow("33 id precedes num") << QByteArray("<movie><num>B-1</num><id>A-1</id></movie>") << false << QStringLiteral("A-1") << QString{};
    QTest::newRow("33 empty id falls back num") << QByteArray("<movie><id> </id><num>a-1</num></movie>") << false << QStringLiteral("A-1") << QString{};
    QTest::newRow("34 default priority") << QByteArray("<movie><uniqueid>B-1</uniqueid><uniqueid default=' TRUE '>a-1</uniqueid></movie>") << true << QStringLiteral("A-1") << QString{};
    QTest::newRow("34 empty default skipped") << QByteArray("<movie><uniqueid default='true'> </uniqueid><uniqueid>B-1</uniqueid><uniqueid>A-1</uniqueid></movie>") << true << QStringLiteral("B-1") << QString{};
    QTest::newRow("34 first valid default") << QByteArray("<movie><uniqueid default='true'>B-1</uniqueid><uniqueid default='true'>A-1</uniqueid></movie>") << true << QStringLiteral("B-1") << QString{};
    QTest::newRow("34 id overrides default") << QByteArray("<movie><uniqueid default='true'>B-1</uniqueid><num>C-1</num><id>A-1</id></movie>") << true << QStringLiteral("A-1") << QString{};
    QTest::newRow("35 ordinary wrong root") << QByteArray("<root><movie><id>A-1</id></movie></root>") << false << QString{} << QStringLiteral("根元素");
    QTest::newRow("35 mdcz wrong root") << QByteArray("<root><id>A-1</id></root>") << true << QString{} << QStringLiteral("根元素");
    QTest::newRow("35 namespaced root") << QByteArray("<movie xmlns='urn:other'><id>A-1</id></movie>") << true << QString{} << QStringLiteral("根元素");
    QTest::newRow("nested id excluded") << QByteArray("<movie><other><id>A-1</id></other></movie>") << true << QString{} << QStringLiteral("缺少番号");
    QTest::newRow("malformed trailing XML") << QByteArray("<movie><id>A-1</id></movie><other/>") << false << QString{} << QStringLiteral("XML 解析失败");
}
void NfoImportTest::serialAndRoot()
{
    QFETCH(QByteArray, xml); QFETCH(bool, mdcz); QFETCH(QString, serial); QFETCH(QString, error);
    QTemporaryDir temp;
    const QString path = temp.filePath(QStringLiteral("movie.nfo"));
    QVERIFY(writeFile(path, xml));
    QString message;
    const auto parsed = nfo::parseNfo(path, mdcz, &message);
    if (error.isEmpty()) { QVERIFY2(parsed.has_value(), qPrintable(message)); QCOMPARE(parsed->serial, serial); }
    else { QVERIFY(!parsed); QVERIFY2(message.contains(error), qPrintable(message)); }
}
void NfoImportTest::invalidSerialLeavesLibraryUntouched()
{
    QTemporaryDir temp;
    settings::Paths paths(temp.path(), temp.filePath("data"));
    SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(temp.filePath("public.db"), false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error), qPrintable(error));
    const QString path = temp.filePath("movie.nfo");
    QVERIFY(image(temp.filePath("fanart.jpg")));
    QVERIFY(writeFile(path, "<movie><id>TEST?01</id><studio>Test Maker</studio></movie>"));
    const auto invalidImport = importEntryAsDesktop(connection.database(), path, true, paths);
    QVERIFY(!invalidImport);
    QVERIFY2(invalidImport.result == EntryImportResult::NotActionable, qPrintable(invalidImport.message));
    QVERIFY2(invalidImport.message.contains(QStringLiteral("文件名")), qPrintable(invalidImport.message));
    QVERIFY(!WorkRepository(connection.database()).findIdBySerial("TEST?01"));
    QVERIFY(!ReferenceRepository(connection.database()).findByName(ReferenceKind::Maker, "Test Maker"));
    QVERIFY(QDir(paths.workCoverDirectory()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
}

void NfoImportTest::dates_data()
{
    QTest::addColumn<QByteArray>("fields"); QTest::addColumn<bool>("mdcz"); QTest::addColumn<QString>("expected");
    const QByteArray all("<release>2001-01-01</release><releasedate>2002-02-02</releasedate><premiered>2003-03-03</premiered>");
    QTest::newRow("36 ordinary priority") << all << false << QStringLiteral("2003-03-03");
    QTest::newRow("36 mdcz priority") << all << true << QStringLiteral("2003-03-03");
    const QByteArray fallback("<release>2001-01-01</release><releasedate>2002-02-02</releasedate><premiered> </premiered>");
    QTest::newRow("36 ordinary fallback") << fallback << false << QStringLiteral("2001-01-01");
    QTest::newRow("36 mdcz fallback") << fallback << true << QStringLiteral("2002-02-02");
    QTest::newRow("36 ordinary ignores releasedate") << QByteArray("<releasedate>2002-02-02</releasedate>") << false << QString{};
    QTest::newRow("36 first premiered only") << QByteArray("<premiered/><premiered>2003-03-03</premiered><release>2001-01-01</release>") << false << QStringLiteral("2001-01-01");
}
void NfoImportTest::dates()
{
    QFETCH(QByteArray, fields); QFETCH(bool, mdcz); QFETCH(QString, expected);
    QTemporaryDir temp;
    const QString path = temp.filePath(QStringLiteral("movie.nfo"));
    QVERIFY(writeFile(path, "<movie><id>A-1</id>" + fields + "</movie>"));
    QString error;
    const auto parsed = nfo::parseNfo(path, mdcz, &error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(parsed->releaseDate, expected);
}
void NfoImportTest::directChildrenAndSceneSources()
{
    QTemporaryDir temp;
    const QString path = temp.filePath(QStringLiteral("movie.nfo"));
    QVERIFY(writeFile(path, R"(<movie><id>A-1</id><image>stray</image>
        <fanart><thumb>fanart</thumb><thumb preview="preview"/></fanart>
        <other><image>nested</image><mdcz><scene_images><image>nested-mdcz</image></scene_images></mdcz></other>
        <mdcz><image>stray-mdcz</image><scene_images><image>scene-1</image><other><image>nested-scene</image></other><image>scene-2</image></scene_images></mdcz>
        <mdcz><scene_images><image>second-mdcz</image></scene_images></mdcz></movie>)"));
    QString error;
    const auto ordinary = nfo::parseNfo(path, false, &error);
    const auto mdcz = nfo::parseNfo(path, true, &error);
    QVERIFY(ordinary); QVERIFY(mdcz);
    QCOMPARE(ordinary->fanart.size(), 2); QCOMPARE(ordinary->fanart[0].url, QStringLiteral("fanart")); QCOMPARE(ordinary->fanart[1].url, QStringLiteral("preview"));
    QCOMPARE(mdcz->fanart.size(), 2); QCOMPARE(mdcz->fanart[0].url, QStringLiteral("scene-1")); QCOMPARE(mdcz->fanart[1].url, QStringLiteral("scene-2"));
}
void NfoImportTest::relativeImagesUseWorkingDirectory()
{
    QTemporaryDir temp;
    QVERIFY(image(temp.filePath(QStringLiteral("nfo/cover.jpg"))));
    const QString path = temp.filePath(QStringLiteral("nfo/movie.nfo"));
    const QByteArray content("<movie><id>A-1</id><thumb>cover.jpg</thumb></movie>");
    QVERIFY(writeFile(path, content));
    const QString oldDirectory = QDir::currentPath();
    struct Restore { QString path; ~Restore() { QDir::setCurrent(path); } } restore{oldDirectory};
    QVERIFY(QDir::setCurrent(temp.path()));
    QString error;
    const auto parsed = nfo::parseNfo(path, false, &error);
    QVERIFY(parsed);
    QVERIFY(nfo::pickCover(*parsed).isEmpty()); // Only NFO-adjacent image exists.
    QVERIFY(image(temp.filePath(QStringLiteral("cover.jpg"))));
    QCOMPARE(nfo::pickCover(*parsed), QDir::current().filePath(QStringLiteral("cover.jpg")));
    QCOMPARE(nfo::resolveLocalImage(temp.filePath(QStringLiteral("nfo/cover.jpg"))), temp.filePath(QStringLiteral("nfo/cover.jpg")));
}
void NfoImportTest::blockedImages_data()
{
    QTest::addColumn<QString>("url"); QTest::addColumn<bool>("blocked");
    QTest::newRow("38 https") << QStringLiteral("https://www.javsee.in/a.jpg") << true;
    QTest::newRow("38 http mixed case") << QStringLiteral(" HTTP://WWW.JAVSEE.IN/a.jpg ") << true;
    QTest::newRow("38 literal Python prefix") << QStringLiteral("https://www.javsee.in.example/a.jpg") << true;
    QTest::newRow("38 without www follows Python") << QStringLiteral("https://javsee.in/a.jpg") << false;
    QTest::newRow("38 another host") << QStringLiteral("https://example.test/a.jpg") << false;
}
void NfoImportTest::blockedImages()
{
    QFETCH(QString, url); QFETCH(bool, blocked);
    QCOMPARE(nfo::isBlockedImage(url), blocked);
}
void NfoImportTest::reusesMakerAlias()
{
    QTemporaryDir temp;
    settings::Paths paths(temp.path(), temp.filePath(QStringLiteral("data")));
    SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(temp.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error),
             qPrintable(error));
    ReferenceRepository references(connection.database());
    const auto makerId = references.create(
        {.kind = ReferenceKind::Maker, .japaneseName = QStringLiteral("NFO Maker"),
         .aliases = QStringLiteral("Another Name, Former Maker")}, &error);
    QVERIFY2(makerId.has_value(), qPrintable(error));
    const auto makerCount = references.list(ReferenceKind::Maker).size();
    const QString path = temp.filePath(QStringLiteral("movie.nfo"));
    QVERIFY(writeFile(path, "<movie><id>NFO-001</id><studio>Former Maker</studio></movie>"));
    const auto imported = importEntryAsDesktop(connection.database(), path, false, paths);
    QVERIFY2(imported, qPrintable(imported.message));

    WorkRepository works(connection.database());
    const auto workId = works.findIdBySerial(QStringLiteral("NFO-001"));
    QVERIFY(workId.has_value());
    const auto work = works.findById(*workId);
    QVERIFY(work.has_value());
    QCOMPARE(work->makerId, makerId);
    QCOMPARE(references.list(ReferenceKind::Maker).size(), makerCount);
}

void NfoImportTest::mdczCastCreationAndFallback()
{
    QTemporaryDir temp;
    settings::Paths paths(temp.path(), QDir(temp.path()).filePath(QStringLiteral("data")));
    SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(temp.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error), qPrintable(error));
    const QString maleName = QStringLiteral("NfoMaleExportOnly");
    QVERIFY(writeFile(QDir(paths.configDirectory()).filePath(QStringLiteral("actors_cn_jp_export.json")), QJsonDocument(QJsonArray{maleName}).toJson()));
    const QString path = temp.filePath(QStringLiteral("movie.nfo"));
    QVERIFY(writeFile(path, "<movie><id>MDCZ-1</id><actor><name>NfoMaleExportOnly</name></actor></movie>"));
    const auto mdczImport = importEntryAsDesktop(connection.database(), path, true, paths);
    QVERIFY2(mdczImport, qPrintable(mdczImport.message));
    PersonRepository people(connection.database());
    QVERIFY(people.findByName(PersonKind::Actress, maleName));
    QVERIFY(!people.findByName(PersonKind::Actor, maleName));
    // Ordinary imports still use the exported male-name set.
    QVERIFY(writeFile(path, "<movie><id>ORD-1</id><actor><name>NfoMaleExportOther</name></actor><thumb>https://www.javsee.in/cover.jpg</thumb></movie>"));
    QVERIFY(writeFile(QDir(paths.configDirectory()).filePath(QStringLiteral("actors_cn_jp_export.json")), "[\"NfoMaleExportOther\"]"));
    const auto ordinaryImport = importEntryAsDesktop(connection.database(), path, false, paths);
    QVERIFY2(ordinaryImport, qPrintable(ordinaryImport.message));
    QVERIFY(people.findByName(PersonKind::Actor, QStringLiteral("NfoMaleExportOther")));
    WorkRepository works(connection.database());
    const auto ordinaryId = works.findIdBySerial(QStringLiteral("ORD-1"));
    QVERIFY(ordinaryId); const auto ordinary = works.findById(*ordinaryId); QVERIFY(ordinary); QVERIFY(ordinary->imageUrl.isEmpty());
    // Existing male actors retain their table in MDCZ.
    QVERIFY(people.create(PersonKind::Actor, QStringLiteral("ExistingMale"), QStringLiteral("ExistingMale")));
    QVERIFY(writeFile(path, "<movie><id>MDCZ-2</id><actor><name>ExistingMale</name></actor></movie>"));
    const auto existingMaleImport = importEntryAsDesktop(connection.database(), path, true, paths);
    QVERIFY2(existingMaleImport, qPrintable(existingMaleImport.message));
    QVERIFY(!people.findByName(PersonKind::Actress, QStringLiteral("ExistingMale")));
    // A rejected actress insertion exercises Python's actor fallback.
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_new_actress BEFORE INSERT ON actress BEGIN SELECT RAISE(FAIL, 'test rejection'); END")));
    QVERIFY(writeFile(path, "<movie><id>MDCZ-3</id><actor><name>FallbackMale</name></actor></movie>"));
    const auto fallbackImport = importEntryAsDesktop(connection.database(), path, true, paths);
    QVERIFY2(fallbackImport, qPrintable(fallbackImport.message));
    QVERIFY(people.findByName(PersonKind::Actor, QStringLiteral("FallbackMale")));
}
void NfoImportTest::mdczFanartMigration()
{
    QTemporaryDir temp;
    settings::Paths paths(temp.filePath(QStringLiteral("app")), QDir(temp.filePath(QStringLiteral("app"))).filePath(QStringLiteral("data")));
    SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(temp.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error), qPrintable(error));
    const QString path = temp.filePath(QStringLiteral("movie/movie.nfo"));
    QVERIFY(writeFile(path, R"(<movie><id>MDCZ-40</id><fanart><thumb>https://example.test/ignored.jpg</thumb></fanart>
        <image>https://example.test/stray.jpg</image><mdcz><scene_images>
        <image>https://example.test/unmatched.jpg</image><image>https://example.test/matched.jpg</image>
        <image>https://example.test/matched.jpg</image><image>https://example.test/remote.jpg</image>
        </scene_images></mdcz></movie>)"));
    const QString matched = temp.filePath(QStringLiteral("movie/extrafanart/matched.jpg"));
    const QString fallback = temp.filePath(QStringLiteral("movie/extrafanart/a.png"));
    QVERIFY(image(matched)); QVERIFY(image(fallback));
    const QByteArray matchedBytes = readFile(matched), fallbackBytes = readFile(fallback);
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral(
        "CREATE TRIGGER reject_work BEFORE INSERT ON work "
        "BEGIN SELECT RAISE(ABORT, 'test failure'); END")));
    const auto rejected = importEntryAsDesktop(connection.database(), path, true, paths);
    QVERIFY(!rejected);
    QVERIFY2(rejected.result == EntryImportResult::WriteFailed, qPrintable(rejected.message));
    QVERIFY(QFileInfo::exists(matched));
    QVERIFY(QFileInfo::exists(fallback));
    QCOMPARE(readFile(matched), matchedBytes);
    QCOMPARE(readFile(fallback), fallbackBytes);
    QVERIFY(QDir(paths.fanartDirectory()).entryList(QDir::Files).isEmpty());
    QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_work")));
    error.clear();
    const auto imported = importEntryAsDesktop(connection.database(), path, true, paths);
    QVERIFY2(imported, qPrintable(imported.message));
    WorkRepository works(connection.database());
    const auto id = works.findIdBySerial(QStringLiteral("MDCZ-40")); QVERIFY(id);
    const auto work = works.findById(*id); QVERIFY(work);
    const auto fanart = QJsonDocument::fromJson(work->fanartJson.toUtf8()).array();
    QCOMPARE(fanart.size(), 3);
    QCOMPARE(fanart[0].toObject().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.test/matched.jpg"));
    QCOMPARE(fanart[0].toObject().value(QStringLiteral("file")).toString(), QStringLiteral("MDCZ-40-fanart-1.jpg"));
    QCOMPARE(fanart[1].toObject().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.test/unmatched.jpg"));
    QCOMPARE(fanart[1].toObject().value(QStringLiteral("file")).toString(), QStringLiteral("MDCZ-40-fanart-2.jpg"));
    QCOMPARE(fanart[2].toObject().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.test/remote.jpg"));
    QCOMPARE(fanart[2].toObject().value(QStringLiteral("file")).toString(), QString{});
    QVERIFY(QFileInfo::exists(matched)); QVERIFY(QFileInfo::exists(fallback));
    QCOMPARE(readFile(matched), matchedBytes);
    QCOMPARE(readFile(fallback), fallbackBytes);
    QVERIFY(QFileInfo::exists(QDir(paths.fanartDirectory()).filePath(QStringLiteral("MDCZ-40-fanart-1.jpg"))));
    QVERIFY(QFileInfo::exists(QDir(paths.fanartDirectory()).filePath(QStringLiteral("MDCZ-40-fanart-2.jpg"))));
}
void NfoImportTest::preflightAndImportModes()
{
    QTemporaryDir temp;
    const settings::Paths paths(temp.path(), temp.filePath("data"));
    SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(temp.filePath("public.db"), false, &error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error), qPrintable(error));
    const auto database = connection.database();
    WorkRepository works(database);
    PersonRepository people(database);
    const auto existingCast = people.create(PersonKind::Actress, "Local cast", "Local cast");
    QVERIFY(existingCast);
    const auto id = works.insertComplete({.serialNumber = "BATCH-1", .director = "----",
        .chineseTitle = "Local translation", .japaneseTitle = "Local title"}, {*existingCast}, {}, {}, &error);
    QVERIFY2(id, qPrintable(error));
    QSqlQuery relation(database);
    QVERIFY(relation.exec("UPDATE work_actress_relation SET job='Local role'"));
    QVERIFY(relation.exec("SELECT work_actress_relation_id FROM work_actress_relation"));
    QVERIFY(relation.next());
    const auto relationId = relation.value(0).toLongLong();
    relation.finish();

    const QString existing = temp.filePath("existing.nfo");
    const QString fresh = temp.filePath("new.nfo");
    const QString invalid = temp.filePath("invalid.nfo");
    const QString duplicate = temp.filePath("duplicate.nfo");
    QVERIFY(writeFile(existing, "<movie><id>batch-1</id><title>NFO title</title><director>NFO director</director>"
        "<plot>NFO plot</plot><studio>New studio</studio><actor><name>New cast</name></actor></movie>"));
    QVERIFY(writeFile(fresh, "<movie><id>BATCH-2</id><title>New work</title></movie>"));
    QVERIFY(writeFile(invalid, "<movie>"));
    QVERIFY(writeFile(duplicate, "<movie><id>batch-2</id><title>Duplicate work</title></movie>"));

    using nfo::ImportMode;
    using nfo::Status;
    const auto preview = nfo::preflight(database, {existing, fresh, invalid, duplicate}, false,
                                        ImportMode::Preview, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(preview.size(), 4);
    QCOMPARE(preview.at(0).status, Status::Conflict);
    QCOMPARE(preview.at(1).status, Status::Conflict);
    QCOMPARE(preview.at(2).status, Status::Invalid);
    QCOMPARE(preview.at(3).status, Status::Conflict);
    QVERIFY(preview.at(1).message.contains(duplicate));
    for (const auto &entry : preview)
        QVERIFY(!entry.actionable);
    QSignalSpy committed(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    QVERIFY(!nfo::applyEntry(database, preview.at(0), false, ImportMode::Preview, paths, &error));
    QCOMPARE(committed.size(), 0);
    QVERIFY(!people.findByName(PersonKind::Actress, "New cast"));
    QVERIFY(!ReferenceRepository(database).findByName(ReferenceKind::Maker, "New studio"));
    QVERIFY(!works.findIdBySerial("BATCH-2"));
    QCOMPARE(works.findById(*id)->director, QString("----"));

    const auto add = nfo::preflight(database, {existing, fresh, fresh}, false, ImportMode::AddOnly, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(add.size(), 2);
    QVERIFY(!add.at(0).actionable);
    QVERIFY(add.at(1).actionable);
    QVERIFY2(nfo::applyEntry(database, add.at(1), false, ImportMode::AddOnly, paths, &error), qPrintable(error));
    QCOMPARE(committed.size(), 1);
    QVERIFY(committed.first().at(1).value<DataChangeSet>().has(WorksChanged));
    const auto added = works.findIdBySerial("BATCH-2");
    QVERIFY(added);
    QCOMPARE(committed.first().at(1).value<DataChangeSet>().workIds, QSet<qint64>{*added});
    QVERIFY(!nfo::applyEntry(database, add.at(0), false, ImportMode::AddOnly, paths, &error));
    QCOMPARE(committed.size(), 1);
    error.clear();

    const auto fill = nfo::preflight(database, {existing}, false, ImportMode::FillMissing, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY2(nfo::applyEntry(database, fill.first(), false, ImportMode::FillMissing, paths, &error), qPrintable(error));
    auto details = works.findDetailsById(*id);
    QVERIFY(details);
    QCOMPARE(details->work.japaneseTitle, QString("Local title"));
    QCOMPARE(details->work.director, QString("NFO director"));
    QCOMPARE(details->work.japaneseStory, QString("NFO plot"));
    QCOMPARE(details->makerName, QString("New studio"));
    QCOMPARE(details->actresses.size(), 1);

    const auto merge = nfo::preflight(database, {existing}, false, ImportMode::Merge, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY2(nfo::applyEntry(database, merge.first(), false, ImportMode::Merge, paths, &error), qPrintable(error));
    details = works.findDetailsById(*id);
    QVERIFY(details);
    QCOMPARE(details->work.japaneseTitle, QString("NFO title"));
    QCOMPARE(details->work.chineseTitle, QString("Local translation"));
    QCOMPARE(details->actresses.size(), 2);
    QVERIFY(relation.exec("SELECT work_actress_relation_id, job FROM work_actress_relation WHERE job IS NOT NULL"));
    QVERIFY(relation.next());
    QCOMPARE(relation.value(0).toLongLong(), relationId);
    QCOMPARE(relation.value(1).toString(), QString("Local role"));
    relation.finish();
    const auto repeated = nfo::preflight(database, {existing}, false, ImportMode::Merge, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(!repeated.first().actionable);
}

void NfoImportTest::stalePlanAndRollback()
{
    QTemporaryDir temp;
    const settings::Paths paths(temp.path(), temp.filePath("data"));
    SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(temp.filePath("public.db"), false, &error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error), qPrintable(error));
    const auto database = connection.database();
    const QString nfoPath = temp.filePath("new.nfo");
    const QString cover = temp.filePath("sample.jpg");
    QVERIFY(image(cover));
    QVERIFY(writeFile(nfoPath, QString("<movie><id>ROLL-1</id><studio>New studio</studio><thumb>%1</thumb>"
        "<actor><name>New cast</name></actor></movie>").arg(cover).toUtf8()));
    const auto mode = nfo::ImportMode::FillMissing;
    const auto plan = nfo::preflight(database, {nfoPath}, false, mode, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(plan.first().actionable);
    QVERIFY(QDir(paths.workCoverDirectory()).entryList(QDir::Files).isEmpty());

    QSqlQuery query(database);
    QVERIFY(query.exec("CREATE TRIGGER reject_import BEFORE INSERT ON work "
                       "BEGIN SELECT RAISE(ABORT, 'test failure'); END"));
    QVERIFY(!nfo::applyEntry(database, plan.first(), false, mode, paths, &error));
    QVERIFY(!ReferenceRepository(database).findByName(ReferenceKind::Maker, "New studio"));
    QVERIFY(!PersonRepository(database).findByName(PersonKind::Actress, "New cast"));
    QVERIFY(QDir(paths.workCoverDirectory()).entryList(QDir::Files).isEmpty());
    QVERIFY(query.exec("DROP TRIGGER reject_import"));

    WorkRepository works(database);
    const auto id = works.insertComplete({.serialNumber = "ROLL-1", .japaneseTitle = "Concurrent title"},
                                         {}, {}, {});
    QVERIFY(id);
    QVERIFY(!nfo::applyEntry(database, plan.first(), false, mode, paths, &error));
    const auto work = works.findById(*id);
    QVERIFY(work);
    QVERIFY(!work->makerId);
    QVERIFY(work->imageUrl.isEmpty());
}

DARKEYE_TEST_MAIN(NfoImportTest, QCoreApplication)
#include "NfoImportTest.moc"
