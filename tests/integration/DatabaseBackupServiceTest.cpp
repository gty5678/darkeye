#include "QtTestEntry.h"

#include "database/DatabaseBackupService.h"
#include "database/DataChangeSet.h"
#include "database/DatabaseMaintenanceService.h"
#include "database/ResourceJournal.h"
#include "database/SchemaManager.h"

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <filesystem>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

class DatabaseBackupServiceTest final : public QObject
{
    Q_OBJECT

private slots:
    void managedImageBoundaries()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString root = temp.filePath("images");
        QVERIFY(darkeye::isManagedImagePath(root, root + "/nested/new.jpg"));
        QVERIFY(QDir().mkpath(root + "/nested"));
        QVERIFY(darkeye::isManagedImagePath(root, root + "/nested/new.jpg"));
        QVERIFY(!darkeye::isManagedImagePath(root, root));
        QVERIFY(!darkeye::isManagedImagePath({}, root + "/new.jpg"));
        QVERIFY(!darkeye::isManagedImagePath(root, {}));
        QVERIFY(!darkeye::isManagedImagePath(root, root + "/nested"));
        QVERIFY(!darkeye::isManagedImagePath(root + "/missing", root + "/missing-other/new.jpg"));
        const QString otherCase = temp.filePath("IMAGES");
        QCOMPARE(darkeye::isManagedImagePath(root, otherCase + "/new.jpg"), QFileInfo(otherCase).exists());
        QVERIFY(!darkeye::isManagedImagePath(root, root + "/nested/../new.jpg"));
        QVERIFY(!darkeye::isManagedImagePath(root, root + "-other/new.jpg"));
        QVERIFY(!darkeye::isManagedImagePath(root, temp.filePath("outside.jpg")));
        QVERIFY(!darkeye::isManagedImagePath(root, root + "/new.jpg:stream"));
        QFile file(root + "/file");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QVERIFY(!darkeye::isManagedImagePath(file.fileName(), file.fileName() + "/new.jpg"));
        QVERIFY(!darkeye::isManagedImagePath(root, file.fileName() + "/new.jpg"));
    }

#ifdef Q_OS_MACOS
    void managedImageSystemAlias()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString real = QFileInfo(temp.path()).canonicalFilePath();
        if (!real.startsWith("/private/var/"))
            QSKIP("System temporary directory is outside /private/var");
        const QString alias = real.sliced(QStringLiteral("/private").size());
        QFile file(alias + "/new.jpg");
        QVERIFY(darkeye::isManagedImagePath(real, file.fileName()));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QVERIFY(darkeye::isManagedImagePath(alias, real + "/new.jpg"));
    }
#endif

#ifdef Q_OS_UNIX
    void managedImageInaccessible()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString child = temp.filePath("locked");
        QVERIFY(QDir().mkdir(child));
        QVERIFY(QFile::setPermissions(child, {}));
        const bool readable = QFileInfo(child).isReadable();
        const bool allowed = darkeye::isManagedImagePath(temp.path(), child + "/new.jpg");
        QVERIFY(QFile::setPermissions(child, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        if (readable) QSKIP("Current account can read mode 000 directories");
        QVERIFY(!allowed);
    }
#endif

    void managedImageDirectoryAlias()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(QDir().mkpath(temp.filePath("real/images")));
        const QString alias = temp.filePath("alias");
#ifdef Q_OS_WIN
        QProcess junction;
        junction.setWorkingDirectory(temp.path());
        junction.start("cmd.exe", {"/d", "/c", "mklink", "/J", "alias", "real"});
        if (!junction.waitForFinished() || junction.exitCode() != 0)
            QSKIP("Cannot create a junction on this volume");
#else
        if (!QFile::link(temp.filePath("real"), alias))
            QSKIP("Cannot create a directory symlink on this volume");
#endif
        const QString root = alias + "/images";
        QFile image(root + "/new.jpg");
        QVERIFY(!darkeye::isManagedImagePath(alias, image.fileName()));
        QVERIFY(!darkeye::isManagedImagePath(temp.path(), image.fileName()));
        QVERIFY(darkeye::isManagedImagePath(root, image.fileName()));
        QVERIFY(image.open(QIODevice::WriteOnly));
        image.close();
        QVERIFY(darkeye::isManagedImagePath(root, image.fileName()));
        QVERIFY(darkeye::isManagedImagePath(root, QFileInfo(image).canonicalFilePath()));
        QVERIFY(darkeye::isManagedImagePath(QFileInfo(root).canonicalFilePath(), image.fileName()));
        QVERIFY(image.remove());
        QVERIFY(QDir().rmdir(temp.filePath("real/images")));
        QVERIFY(QDir().rmdir(temp.filePath("real")));
        QVERIFY(!darkeye::isManagedImagePath(temp.path(), image.fileName()));
        QVERIFY(!darkeye::isManagedImagePath(root, image.fileName()));
    }

    void managedImageReentry()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString root = temp.filePath("images");
        QVERIFY(QDir().mkpath(root));
        const QString link = root + "/back";
#ifdef Q_OS_WIN
        QProcess junction;
        junction.setWorkingDirectory(root);
        junction.start("cmd.exe", {"/d", "/c", "mklink", "/J", "back", ".."});
        if (!junction.waitForFinished() || junction.exitCode() != 0)
            QSKIP("Cannot create a junction on this volume");
#else
        if (!QFile::link(temp.path(), link))
            QSKIP("Cannot create a directory symlink on this volume");
#endif
        const bool escaped = darkeye::isManagedImagePath(root, link + "/outside.jpg");
        const bool reentered = darkeye::isManagedImagePath(root, link + "/images/new.jpg");
#ifdef Q_OS_WIN
        QVERIFY(QDir().rmdir(link));
#else
        QVERIFY(QFile::remove(link));
#endif
        QVERIFY(!escaped);
        QVERIFY(!reentered);
    }

    void managedImageFileLink()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile target(temp.filePath("outside.jpg"));
        QVERIFY(target.open(QIODevice::WriteOnly));
        target.close();
        const QString root = temp.filePath("images");
        QVERIFY(QDir().mkpath(root));
        const QFileInfo link(root + "/link.jpg");
        std::error_code error;
        std::filesystem::create_symlink(QFileInfo(target).filesystemFilePath(), link.filesystemFilePath(), error);
        if (error)
            QSKIP("Cannot create a file symlink on this volume");
        QVERIFY(!darkeye::isManagedImagePath(root, link.filePath()));
        QVERIFY(target.remove());
        QVERIFY(!darkeye::isManagedImagePath(root, link.filePath()));
    }

    void rejectsBackupWithoutTargetIdentity()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        darkeye::SqliteConnection source;
        QVERIFY(source.open(root.filePath("live.db"), false));
        QSqlQuery q(source.database());
        QVERIFY(q.exec("CREATE TABLE shared(id INTEGER)"));
        const auto path = root.filePath("partial.db");
        QVERIFY(darkeye::DatabaseBackupService::createConsistentBackup(source, path));
        for (const auto &name : {QStringLiteral("work"), QStringLiteral("favorite_work")}) {
            QVERIFY(q.exec("CREATE TABLE " + name + "(id INTEGER)"));
            QVERIFY(!darkeye::DatabaseMaintenanceService::restoreBackup(source.database(), path).succeeded);
            QVERIFY(q.exec("DROP TABLE " + name));
        }
    }

    void restoresReorderedColumnsByName()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        darkeye::SqliteConnection source;
        QVERIFY(source.open(root.filePath("live.db"), false));
        QSqlQuery q(source.database());
        QVERIFY(q.exec("CREATE TABLE sample(a TEXT, b TEXT)"));
        QVERIFY(q.exec("INSERT INTO sample VALUES('first','second')"));
        QVERIFY(q.exec("ANALYZE"));
        const auto path = root.filePath("backup.db");
        QVERIFY(darkeye::DatabaseBackupService::createConsistentBackup(source, path));
        QVERIFY(q.exec("DROP TABLE sample"));
        QVERIFY(q.exec("CREATE TABLE sample(b TEXT, a TEXT)"));
        const auto result = darkeye::DatabaseMaintenanceService::restoreBackup(source.database(), path);
        QVERIFY2(result.succeeded, qPrintable(result.message));
        QVERIFY(q.exec("SELECT a,b FROM sample"));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("first"));
        QCOMPARE(q.value(1).toString(), QStringLiteral("second"));
    }

    void protectsBackupWithUnknownTable()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        darkeye::SqliteConnection source;
        QVERIFY(source.open(root.filePath("live.db"), false));
        QSqlQuery q(source.database());
        QVERIFY(q.exec("CREATE TABLE shared(id INTEGER)"));
        QVERIFY(q.exec("CREATE TABLE extra(id INTEGER)"));
        QVERIFY(q.exec("INSERT INTO extra VALUES(7)"));
        const auto path = root.filePath("backup #1.db");
        QVERIFY(darkeye::DatabaseBackupService::createConsistentBackup(source, path));
        QVERIFY(q.exec("DROP TABLE extra"));
        QVERIFY(q.exec("INSERT INTO shared VALUES(1)"));
        QFile backup(path);
        QVERIFY(backup.open(QIODevice::ReadOnly));
        const auto before = backup.readAll();
        const auto result = darkeye::DatabaseMaintenanceService::restoreBackup(source.database(), path);
        QVERIFY(backup.seek(0));
        QCOMPARE(backup.readAll(), before);
        QVERIFY(!result.succeeded);
        QVERIFY(q.exec("SELECT id FROM shared"));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);
    }

    void snapshotFailurePreservesLiveData_data()
    {
        QTest::addColumn<QString>("fault");
        for (const auto *name : {"blocked", "missing", "truncated", "database"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }

    void snapshotFailurePreservesLiveData()
    {
        QFETCH(QString, fault);
        QTemporaryDir root;
        QVERIFY(root.isValid());
        darkeye::SqliteConnection source;
        QVERIFY(source.open(root.filePath("live.db"), false));
        QSqlQuery q(source.database());
        QVERIFY(q.exec("CREATE TABLE sample(id INTEGER)"));
        QVERIFY(q.exec("INSERT INTO sample VALUES(1)"));
        const auto covers = root.filePath("covers");
        const auto fanart = root.filePath("fanart");
        QVERIFY(QDir().mkpath(covers));
        QFile image(covers + "/one.jpg");
        QVERIFY(image.open(QIODevice::WriteOnly));
        QCOMPARE(image.write("old"), 3);
        image.close();
        using Service = darkeye::DatabaseMaintenanceService;
        const auto snapshot = Service::createPublicSnapshot(source.database(), root.path(),
                                                           covers, covers, covers, covers);
        QVERIFY2(snapshot.succeeded, qPrintable(snapshot.message));
        QVERIFY(q.exec("UPDATE sample SET id=2"));
        QVERIFY(image.open(QIODevice::WriteOnly));
        QCOMPARE(image.write("live"), 4);
        image.close();
        const QDir dir(snapshot.outputPath);
        if (fault == "blocked") {
            QFile blocker(fanart);
            QVERIFY(blocker.open(QIODevice::WriteOnly));
        } else if (fault == "missing") {
            QVERIFY(QDir(dir.filePath("fanart")).removeRecursively());
        } else if (fault == "truncated") {
            QVERIFY(QFile::resize(dir.filePath("fanart/one.jpg"), 1));
        } else {
            QVERIFY(q.exec("DROP TABLE sample"));
            QVERIFY(q.exec("CREATE TABLE sample(id INTEGER, other INTEGER)"));
            QVERIFY(q.exec("INSERT INTO sample VALUES(2,3)"));
        }
        const auto result = Service::restorePublicSnapshot(source.database(), dir.filePath("meta.json"),
            covers, fanart, root.filePath("actresses"), root.filePath("actors"));
        QVERIFY(!result.succeeded);
        QVERIFY(q.exec("SELECT id FROM sample"));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 2);
        QVERIFY(image.open(QIODevice::ReadOnly));
        QCOMPARE(image.readAll(), QByteArray("live"));
        QVERIFY(!QFileInfo::exists(fanart + "/one.jpg"));
    }

    void createsReadableConsistentBackup();
    void automaticBackupsOnlyCopyDatabasesAndTrimOldCopies();
    void refusesToOverwriteExistingBackup();
    void restoresBackupIntoOpenDatabase();
    void createsPythonCompatibleSnapshot();
    void restoresVersionOneSnapshot_data();
    void restoresVersionOneSnapshot();
    void rejectsForeignKeyCorruptionWithoutChangingData();
    void restoresFailedCopyAtomically();
    void refusesRestoreInsideTransaction();
    void restoresCompleteDatabase_data();
    void restoresCompleteDatabase();
};

void DatabaseBackupServiceTest::createsReadableConsistentBackup()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QDir root(temporaryDirectory.path());
    const QString sourcePath = root.filePath(QStringLiteral("source.db"));
    const QString backupPath = root.filePath(QStringLiteral("backups/source.db"));

    darkeye::SqliteConnection source;
    QString errorMessage;
    QVERIFY2(source.open(sourcePath, false, &errorMessage), qPrintable(errorMessage));
    QSqlQuery createQuery(source.database());
    QVERIFY(createQuery.exec(QStringLiteral("CREATE TABLE item(value TEXT NOT NULL)")));
    QVERIFY(createQuery.exec(QStringLiteral("INSERT INTO item(value) VALUES('preserved')")));

    QVERIFY2(darkeye::DatabaseBackupService::createConsistentBackup(
                 source, backupPath, &errorMessage),
             qPrintable(errorMessage));
    QVERIFY(QFileInfo(backupPath).size() > 0);

    darkeye::SqliteConnection backup;
    QVERIFY2(backup.open(backupPath, true, &errorMessage), qPrintable(errorMessage));
    QSqlQuery readQuery(backup.database());
    QVERIFY(readQuery.exec(QStringLiteral("SELECT value FROM item")));
    QVERIFY(readQuery.next());
    QCOMPARE(readQuery.value(0).toString(), QStringLiteral("preserved"));
}

void DatabaseBackupServiceTest::automaticBackupsOnlyCopyDatabasesAndTrimOldCopies()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    darkeye::SqliteConnection publicDatabase;
    darkeye::SqliteConnection privateDatabase;
    QVERIFY(publicDatabase.open(root.filePath(QStringLiteral("public.db")), false));
    QVERIFY(privateDatabase.open(root.filePath(QStringLiteral("private.db")), false));
    QSqlQuery publicQuery(publicDatabase.database());
    QSqlQuery privateQuery(privateDatabase.database());
    QVERIFY(publicQuery.exec(QStringLiteral("CREATE TABLE work(value TEXT)")));
    QVERIFY(publicQuery.exec(QStringLiteral("INSERT INTO work VALUES('public')")));
    QVERIFY(privateQuery.exec(QStringLiteral("CREATE TABLE favorite_work(value TEXT)")));
    QVERIFY(privateQuery.exec(QStringLiteral("INSERT INTO favorite_work VALUES('private')")));

    const QString publicBackupDirectory = root.filePath(QStringLiteral("public_backup"));
    const QString privateBackupDirectory = root.filePath(QStringLiteral("private_backup"));
    QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("workcovers"))));
    QFile cover(root.filePath(QStringLiteral("workcovers/cover.jpg")));
    QVERIFY(cover.open(QIODevice::WriteOnly));
    QCOMPARE(cover.write("image"), qint64(5));
    cover.close();

    const auto manual = darkeye::DatabaseMaintenanceService::createBackup(
        publicDatabase.database(), publicBackupDirectory, QStringLiteral("darkeye-public"));
    QVERIFY2(manual.succeeded, qPrintable(manual.message));

    constexpr int keepCount = 2;
    int totalRemoved = 0;
    darkeye::DatabaseMaintenanceResult last;
    for (int index = 0; index < 4; ++index)
    {
        last = darkeye::DatabaseMaintenanceService::createAutomaticBackups(
            publicDatabase.database(), privateDatabase.database(), publicBackupDirectory,
            privateBackupDirectory, keepCount);
        QVERIFY2(last.succeeded, qPrintable(last.message));
        QCOMPARE(last.outputPaths.size(), 2);
        totalRemoved += last.removedBackups;
    }
    QCOMPARE(totalRemoved, 4);

    const auto databaseFiles = [](const QString &directory) {
        return QDir(directory).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    };
    const auto autoBackupCount = [](const QString &directory, const QString &prefix) {
        return QDir(directory)
            .entryList({prefix + QStringLiteral("-backup-*.db")}, QDir::Files)
            .size();
    };

    const QStringList publicFiles = databaseFiles(publicBackupDirectory);
    const QStringList privateFiles = databaseFiles(privateBackupDirectory);
    QCOMPARE(publicFiles.size(), keepCount + 1);
    QCOMPARE(privateFiles.size(), keepCount);
    QCOMPARE(autoBackupCount(publicBackupDirectory, QStringLiteral("darkeye-public-auto")),
             keepCount);
    QCOMPARE(autoBackupCount(privateBackupDirectory, QStringLiteral("darkeye-private-auto")),
             keepCount);
    for (const QString &name : publicFiles + privateFiles)
        QVERIFY2(name.endsWith(QStringLiteral(".db")), qPrintable(name));
    QVERIFY(QFileInfo::exists(manual.outputPath));
    QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("workcovers/cover.jpg"))));

    for (const QString &path : last.outputPaths)
    {
        QVERIFY2(QFileInfo::exists(path), qPrintable(path));
        darkeye::SqliteConnection backup;
        QString error;
        QVERIFY2(backup.open(path, true, &error), qPrintable(error));
        QSqlQuery query(backup.database());
        QVERIFY(query.exec(QStringLiteral("SELECT value FROM %1")
                               .arg(path.contains(QStringLiteral("private-auto"))
                                        ? QStringLiteral("favorite_work") : QStringLiteral("work"))));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toString(),
                 path.contains(QStringLiteral("private-auto"))
                     ? QStringLiteral("private") : QStringLiteral("public"));
    }
}

void DatabaseBackupServiceTest::refusesToOverwriteExistingBackup()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QDir root(temporaryDirectory.path());
    const QString sourcePath = root.filePath(QStringLiteral("source.db"));
    const QString backupPath = root.filePath(QStringLiteral("source-backup.db"));

    darkeye::SqliteConnection source;
    QString errorMessage;
    QVERIFY2(source.open(sourcePath, false, &errorMessage), qPrintable(errorMessage));
    QSqlQuery query(source.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE item(value TEXT)")));
    QVERIFY2(darkeye::DatabaseBackupService::createConsistentBackup(
                 source, backupPath, &errorMessage),
             qPrintable(errorMessage));
    QVERIFY(!darkeye::DatabaseBackupService::createConsistentBackup(
        source, backupPath, &errorMessage));
    QVERIFY(errorMessage.contains(QStringLiteral("拒绝覆盖")));
}

void DatabaseBackupServiceTest::restoresBackupIntoOpenDatabase()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString databasePath = root.filePath(QStringLiteral("source.db"));
    darkeye::SqliteConnection source;
    QString errorMessage;
    QVERIFY2(source.open(databasePath, false, &errorMessage), qPrintable(errorMessage));
    QSqlQuery query(source.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE sample(value TEXT)")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO sample VALUES('before')")));

    const auto backup = darkeye::DatabaseMaintenanceService::createBackup(
        source.database(), root.filePath(QStringLiteral("backups")), QStringLiteral("test"));
    QVERIFY2(backup.succeeded, qPrintable(backup.message));
    QVERIFY(query.exec(QStringLiteral("UPDATE sample SET value='after'")));

    const auto restored = darkeye::DatabaseMaintenanceService::restoreBackup(
        source.database(), backup.outputPath);
    QVERIFY2(restored.succeeded, qPrintable(restored.message));
    QVERIFY(query.exec(QStringLiteral("SELECT value FROM sample")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("before"));
}

void DatabaseBackupServiceTest::createsPythonCompatibleSnapshot()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    darkeye::SqliteConnection source;
    QString error;
    QVERIFY2(source.open(root.filePath(QStringLiteral("source.db")), false, &error), qPrintable(error));
    QSqlQuery query(source.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE sample(value TEXT)")));
    QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("covers/nested"))));
    QFile cover(root.filePath(QStringLiteral("covers/nested/cover.jpg")));
    QVERIFY(cover.open(QIODevice::WriteOnly));
    QCOMPARE(cover.write("image"), qint64(5));
    cover.close();
    QCoreApplication::setApplicationVersion(QStringLiteral("test-version"));
    const auto snapshot = darkeye::DatabaseMaintenanceService::createPublicSnapshot(
        source.database(), root.filePath(QStringLiteral("snapshots")),
        root.filePath(QStringLiteral("covers")), root.filePath(QStringLiteral("fanart")),
        root.filePath(QStringLiteral("actresses")), root.filePath(QStringLiteral("actors")));
    QVERIFY2(snapshot.succeeded, qPrintable(snapshot.message));
    QFile meta(QDir(snapshot.outputPath).filePath(QStringLiteral("meta.json")));
    QVERIFY(meta.open(QIODevice::ReadOnly));
    const QJsonObject metadata = QJsonDocument::fromJson(meta.readAll()).object();
    QCOMPARE(metadata.value(QStringLiteral("version")).toInt(), 1);
    QVERIFY(!metadata.contains(QStringLiteral("database")));
    QVERIFY(!metadata.value(QStringLiteral("created_at")).toString().isEmpty());
    QCOMPARE(metadata.value(QStringLiteral("app_version")).toString(), QStringLiteral("test-version"));
    const QJsonObject db = metadata.value(QStringLiteral("db")).toObject();
    QCOMPARE(db.value(QStringLiteral("type")).toString(), QStringLiteral("sqlite"));
    const QFileInfo dbFile(QDir(snapshot.outputPath).filePath(db.value(QStringLiteral("file")).toString()));
    QVERIFY(dbFile.isFile());
    QCOMPARE(db.value(QStringLiteral("size")).toInteger(), dbFile.size());
    const QJsonArray resources = metadata.value(QStringLiteral("resources")).toArray();
    const QStringList names = {QStringLiteral("actorimages"), QStringLiteral("actressimages"),
                               QStringLiteral("workcovers"), QStringLiteral("fanart")};
    QCOMPARE(resources.size(), names.size());
    for (int i = 0; i < names.size(); ++i)
    {
        const QJsonObject resource = resources.at(i).toObject();
        QCOMPARE(resource.value(QStringLiteral("name")).toString(), names.at(i));
        QCOMPARE(resource.value(QStringLiteral("path")).toString(), names.at(i));
        QCOMPARE(resource.value(QStringLiteral("file_count")).toInteger(), qint64(i == 2 ? 1 : 0));
        QCOMPARE(resource.value(QStringLiteral("total_size")).toInteger(), qint64(i == 2 ? 5 : 0));
    }
}

void DatabaseBackupServiceTest::restoresVersionOneSnapshot_data()
{
    QTest::addColumn<QByteArray>("metadataJson");
    QTest::newRow("python") << QByteArray(R"({"version":1,"db":{"file":"snapshot.db","type":"sqlite","size":0},"resources":[{"name":"workcovers","path":"workcovers","file_count":1,"total_size":5}]})");
    QTest::newRow("legacy-cpp") << QByteArray(R"({"version":1,"database":"snapshot.db","resources":["workcovers","fanart","actressimages","actorimages"]})");
}

void DatabaseBackupServiceTest::restoresVersionOneSnapshot()
{
    QFETCH(QByteArray, metadataJson);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    darkeye::SqliteConnection source;
    QString error;
    QVERIFY2(source.open(root.filePath(QStringLiteral("source.db")), false, &error), qPrintable(error));
    QSqlQuery query(source.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE sample(value TEXT)")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO sample VALUES('snapshot')")));
    QVERIFY2(darkeye::DatabaseBackupService::createConsistentBackup(
                 source, root.filePath(QStringLiteral("snapshot.db")), &error), qPrintable(error));
    QVERIFY(query.exec(QStringLiteral("UPDATE sample SET value='changed'")));
    QFile meta(root.filePath(QStringLiteral("meta.json")));
    QVERIFY(meta.open(QIODevice::WriteOnly));
    QCOMPARE(meta.write(metadataJson), qint64(metadataJson.size()));
    meta.close();
    const QStringList names = {QStringLiteral("workcovers"), QStringLiteral("fanart"),
                               QStringLiteral("actressimages"), QStringLiteral("actorimages")};
    for (const QString &name : names)
    {
        QVERIFY(QDir().mkpath(root.filePath(name)));
        QFile image(root.filePath(name + QStringLiteral("/image.jpg")));
        QVERIFY(image.open(QIODevice::WriteOnly));
        QCOMPARE(image.write("image"), qint64(5));
    }
    const auto restored = darkeye::DatabaseMaintenanceService::restorePublicSnapshot(
        source.database(), meta.fileName(), root.filePath(QStringLiteral("restored/workcovers")),
        root.filePath(QStringLiteral("restored/fanart")), root.filePath(QStringLiteral("restored/actressimages")),
        root.filePath(QStringLiteral("restored/actorimages")));
    QVERIFY2(restored.succeeded, qPrintable(restored.message));
    QVERIFY(query.exec(QStringLiteral("SELECT value FROM sample")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("snapshot"));
    for (const QString &name : names)
    {
        QFile image(root.filePath(QStringLiteral("restored/") + name + QStringLiteral("/image.jpg")));
        QVERIFY(image.open(QIODevice::ReadOnly));
        QCOMPARE(image.readAll(), QByteArray("image"));
    }
}

void DatabaseBackupServiceTest::rejectsForeignKeyCorruptionWithoutChangingData()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    darkeye::SqliteConnection source;
    QVERIFY(source.open(root.filePath(QStringLiteral("source.db")), false));
    QSqlQuery query(source.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE parent(id INTEGER PRIMARY KEY)")));
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE child(parent_id INTEGER REFERENCES parent(id))")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO parent VALUES(1)")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO child VALUES(1)")));
    const QString backupPath = root.filePath(QStringLiteral("corrupt.db"));
    QVERIFY(darkeye::DatabaseBackupService::createConsistentBackup(source, backupPath));
    {
        darkeye::SqliteConnection backup;
        QVERIFY(backup.open(backupPath, false));
        QSqlQuery corrupt(backup.database());
        QVERIFY(corrupt.exec(QStringLiteral("PRAGMA foreign_keys=OFF")));
        QVERIFY(corrupt.exec(QStringLiteral("UPDATE child SET parent_id=999")));
    }
    const auto result = darkeye::DatabaseMaintenanceService::restoreBackup(source.database(), backupPath);
    QVERIFY2(!result.succeeded, "Restore must reject orphaned foreign keys");
    QVERIFY(query.exec(QStringLiteral("SELECT parent_id FROM child")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 1);
    query.finish();
    QVERIFY(query.exec(QStringLiteral("PRAGMA foreign_key_check")));
    QVERIFY(!query.next());
    QVERIFY(!query.exec(QStringLiteral("INSERT INTO child VALUES(999)")));
}

void DatabaseBackupServiceTest::restoresFailedCopyAtomically()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    darkeye::SqliteConnection source;
    QVERIFY(source.open(root.filePath(QStringLiteral("source.db")), false));
    QSqlQuery query(source.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE first(value TEXT)")));
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE second(value TEXT NOT NULL)")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO first VALUES('backup')")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO second VALUES('backup')")));
    const QString backupPath = root.filePath(QStringLiteral("incompatible.db"));
    QVERIFY(darkeye::DatabaseBackupService::createConsistentBackup(source, backupPath));
    {
        darkeye::SqliteConnection backup;
        QVERIFY(backup.open(backupPath, false));
        QSqlQuery change(backup.database());
        QVERIFY(change.exec(QStringLiteral("ALTER TABLE second ADD COLUMN extra TEXT")));
    }
    QVERIFY(query.exec(QStringLiteral("UPDATE first SET value='current'")));
    const auto result = darkeye::DatabaseMaintenanceService::restoreBackup(source.database(), backupPath);
    QVERIFY(!result.succeeded);
    QVERIFY(query.exec(QStringLiteral("SELECT value FROM first")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("current"));
    query.finish();
    QVERIFY(query.exec(QStringLiteral("PRAGMA foreign_keys")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 1);
    query.finish();
    QVERIFY(source.database().transaction());
    QVERIFY(source.database().rollback());
    QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM pragma_database_list WHERE name='restore_source'")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 0);
}

void DatabaseBackupServiceTest::refusesRestoreInsideTransaction()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    darkeye::SqliteConnection source;
    QVERIFY(source.open(root.filePath(QStringLiteral("source.db")), false));
    QSqlQuery query(source.database());
    QVERIFY(query.exec(QStringLiteral("CREATE TABLE item(value TEXT)")));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO item VALUES('backup')")));
    const QString backupPath = root.filePath(QStringLiteral("backup.db"));
    QVERIFY(darkeye::DatabaseBackupService::createConsistentBackup(source, backupPath));
    QVERIFY(source.database().transaction());
    QVERIFY(query.exec(QStringLiteral("UPDATE item SET value='pending'")));
    QVERIFY(!darkeye::DatabaseMaintenanceService::restoreBackup(source.database(), backupPath).succeeded);
    QVERIFY(query.exec(QStringLiteral("SELECT value FROM item")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("pending"));
    query.finish();
    QVERIFY(source.database().rollback());
    QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM pragma_database_list WHERE name='restore_source'")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 0);
}

void DatabaseBackupServiceTest::restoresCompleteDatabase_data()
{
    QTest::addColumn<bool>("isPublic");
    QTest::newRow("public") << true;
    QTest::newRow("private") << false;
}

void DatabaseBackupServiceTest::restoresCompleteDatabase()
{
    QFETCH(bool, isPublic);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(root.filePath(QStringLiteral("source.db")), false, &error));
    const auto kind = isPublic ? darkeye::DatabaseKind::Public : darkeye::DatabaseKind::Private;
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(connection, kind, &error), qPrintable(error));
    QSqlQuery query(connection.database());
    const QString table = isPublic ? QStringLiteral("work") : QStringLiteral("favorite_work");
    QVERIFY(query.exec(isPublic ? QStringLiteral("INSERT INTO work(serial_number) VALUES('RESTORE-001')")
                               : QStringLiteral("INSERT INTO favorite_work(work_id,serial_number) VALUES(42,'RESTORE-001')")));
    const auto backup = darkeye::DatabaseMaintenanceService::createBackup(
        connection.database(), root.filePath(QStringLiteral("backups")), QStringLiteral("complete"));
    QVERIFY2(backup.succeeded, qPrintable(backup.message));
    QVERIFY(query.exec(QStringLiteral("DELETE FROM %1").arg(table)));
    QSignalSpy commits(&darkeye::DatabaseChanges::instance(), &darkeye::DatabaseChanges::committed);
    const auto restored = darkeye::DatabaseMaintenanceService::restoreBackup(connection.database(), backup.outputPath);
    QCOMPARE(commits.size(), 1);
    QCOMPARE(commits.first()[0].toString(), darkeye::DatabaseChanges::identity(connection.database()));
    const auto batch = commits.first()[1].value<darkeye::DataChangeSet>();
    QCOMPARE(batch.allWorks, isPublic);
    QCOMPARE(batch.allResources, isPublic);
    QCOMPARE(batch.has(darkeye::PersonalRecordsChanged), !isPublic);
    QVERIFY2(restored.succeeded, qPrintable(restored.message));
    QVERIFY2(darkeye::SchemaManager::validateCurrentSchema(connection, kind, &error), qPrintable(error));
    QVERIFY(query.exec(QStringLiteral("SELECT serial_number FROM %1").arg(table)));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("RESTORE-001"));
    QVERIFY(!query.next());
    QVERIFY(query.exec(isPublic ? QStringLiteral("INSERT INTO work(serial_number) VALUES('RESTORE-002')")
                               : QStringLiteral("INSERT INTO favorite_work(work_id,serial_number) VALUES(43,'RESTORE-002')")));
}

DARKEYE_TEST_MAIN(DatabaseBackupServiceTest, QCoreApplication)
#include "DatabaseBackupServiceTest.moc"
