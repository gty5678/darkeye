#include "database/Transaction.h"
#include "database/DatabaseMaintenanceService.h"
#include "database/SqlScriptRunner.h"
#include "database/ResourceJournal.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUrl>
#include <QSqlError>
#include <QSqlQuery>
#include <QtCore/private/qzipwriter_p.h>

#include <algorithm>

namespace darkeye
{
namespace
{

constexpr auto automaticPublicPrefix = "darkeye-public-auto";
constexpr auto automaticPrivatePrefix = "darkeye-private-auto";

struct AutomaticBackupEntry
{
    QFileInfo info;
    QString timestamp;
    int suffix = 1;
};

int pruneAutomaticBackups(const QString &directory, const QString &prefix, int keepCount,
                          QStringList &warnings)
{
    const QDir dir(directory);
    const QRegularExpression expression(
        QStringLiteral("^%1-backup-(\\d{4}-\\d{2}-\\d{2}-\\d{2}-\\d{2}-\\d{2})(?:-(\\d+))?\\.db$")
            .arg(QRegularExpression::escape(prefix)));
    QList<AutomaticBackupEntry> backups;
    const QStringList names = dir.entryList({prefix + QStringLiteral("-backup-*.db")}, QDir::Files);
    for (const QString &name : names)
    {
        const QFileInfo info(dir.filePath(name));
        if (!info.isFile() || info.isSymLink()) continue;
        const auto match = expression.match(name);
        if (!match.hasMatch()) continue;
        backups.append({info, match.captured(1), qMax(1, match.captured(2).toInt())});
    }
    if (backups.size() <= keepCount) return 0;
    std::sort(backups.begin(), backups.end(),
              [](const AutomaticBackupEntry &left, const AutomaticBackupEntry &right) {
                  const QDateTime leftModified = left.info.lastModified();
                  const QDateTime rightModified = right.info.lastModified();
                  if (leftModified != rightModified) return leftModified < rightModified;
                  if (left.timestamp != right.timestamp) return left.timestamp < right.timestamp;
                  return left.suffix < right.suffix;
              });
    int removed = 0;
    const int removeCount = backups.size() - keepCount;
    for (int index = 0; index < removeCount; ++index)
    {
        const QString path = backups.at(index).info.absoluteFilePath();
        if (QFile::remove(path)) ++removed;
        else warnings.append(QStringLiteral("无法清理旧自动备份：%1").arg(path));
    }
    return removed;
}

QString timestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HH-mm-ss"));
}

QString quotedIdentifier(const QString &value)
{
    QString escaped = value;
    escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

bool copyTree(const QString &source, const QString &destination, QString *errorMessage)
{
    const QDir sourceDir(source);
    if (!sourceDir.exists()) return true;
    if (!QDir().mkpath(destination))
    {
        if (errorMessage) *errorMessage = QStringLiteral("无法创建目录：%1").arg(destination);
        return false;
    }

    QDirIterator iterator(source, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (iterator.hasNext())
    {
        const QString sourceFile = iterator.next();
        const QString relativePath = sourceDir.relativeFilePath(sourceFile);
        const QString destinationFile = QDir(destination).filePath(relativePath);
        if (!QDir().mkpath(QFileInfo(destinationFile).absolutePath()))
        {
            if (errorMessage) *errorMessage = QStringLiteral("无法创建目录：%1")
                                                .arg(QFileInfo(destinationFile).absolutePath());
            return false;
        }
        QFile::remove(destinationFile);
        if (!QFile::copy(sourceFile, destinationFile))
        {
            if (errorMessage) *errorMessage = QStringLiteral("无法复制文件：%1").arg(sourceFile);
            return false;
        }
    }
    return true;
}

QStringList userTables(QSqlDatabase database, const QString &schema = {})
{
    const QString prefix = schema.isEmpty() ? QString() : schema + QLatin1Char('.');
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT name FROM %1sqlite_master WHERE type='table' "
                                   "AND (name NOT GLOB 'sqlite_*' OR name='sqlite_sequence')").arg(prefix)))
        return {};
    QStringList tables;
    while (query.next()) tables.append(query.value(0).toString());
    return tables;
}

QStringList tableColumns(QSqlDatabase database, const QString &schema, const QString &table)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("PRAGMA %1.table_info(%2)").arg(schema, quotedIdentifier(table))))
        return {};
    QStringList columns;
    while (query.next()) columns.append(query.value(1).toString());
    return columns;
}

DatabaseMaintenanceResult failure(const QString &message)
{
    return {.succeeded = false, .message = message};
}

} // namespace

DatabaseMaintenanceResult DatabaseMaintenanceService::createBackup(
    QSqlDatabase database, const QString &backupDirectory, const QString &prefix)
{
    if (!database.isOpen()) return failure(QStringLiteral("数据库尚未打开。"));
    if (!QDir().mkpath(backupDirectory))
        return failure(QStringLiteral("无法创建备份目录：%1").arg(backupDirectory));

    QString name = QStringLiteral("%1-backup-%2.db").arg(prefix, timestamp());
    QString backupPath = QDir(backupDirectory).filePath(name);
    for (int suffix = 2; QFileInfo::exists(backupPath); ++suffix) {
        name = QStringLiteral("%1-backup-%2-%3.db").arg(prefix, timestamp()).arg(suffix);
        backupPath = QDir(backupDirectory).filePath(name);
    }
    QString escapedPath = QFileInfo(backupPath).absoluteFilePath();
    escapedPath.replace(QLatin1Char('\''), QStringLiteral("''"));
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("VACUUM main INTO '%1'").arg(escapedPath)))
        return failure(QStringLiteral("数据库备份失败：%1").arg(query.lastError().text()));
    QFileInfo backupInfo(backupPath);
    if (!backupInfo.isFile() || backupInfo.size() <= 0)
        return failure(QStringLiteral("数据库备份未生成有效文件：%1").arg(backupPath));
    return {.succeeded = true,
            .message = QStringLiteral("本地备份成功。"),
            .outputPath = backupPath};
}

DatabaseMaintenanceResult DatabaseMaintenanceService::createAutomaticBackups(
    QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
    const QString &publicBackupDirectory, const QString &privateBackupDirectory,
    int retentionCount)
{
    const int keepCount = qBound(1, retentionCount, 100);
    QStringList created;
    QStringList errors;
    QStringList warnings;
    QStringList completed;
    int removed = 0;
    const auto run = [&](QSqlDatabase &database, const QString &directory, const QString &prefix,
                         const QString &label) {
        if (!database.isOpen())
        {
            errors.append(QStringLiteral("%1尚未打开").arg(label));
            return;
        }
        const auto backup = createBackup(database, directory, prefix);
        if (!backup.succeeded)
        {
            errors.append(backup.message);
            return;
        }
        created.append(backup.outputPath);
        completed.append(QStringLiteral("%1：%2").arg(label, QFileInfo(backup.outputPath).fileName()));
        removed += pruneAutomaticBackups(directory, prefix, keepCount, warnings);
    };
    run(publicDatabase, publicBackupDirectory, QString::fromLatin1(automaticPublicPrefix),
        QStringLiteral("公共库"));
    run(privateDatabase, privateBackupDirectory, QString::fromLatin1(automaticPrivatePrefix),
        QStringLiteral("私有库"));

    DatabaseMaintenanceResult result;
    result.outputPaths = created;
    result.removedBackups = removed;
    if (!created.isEmpty()) result.outputPath = created.constFirst();
    if (!errors.isEmpty())
    {
        result.succeeded = false;
        result.message = QStringLiteral("自动备份未完成：%1").arg(errors.join(QStringLiteral("；")));
        if (!completed.isEmpty())
            result.message += QStringLiteral("。已成功：%1").arg(completed.join(QStringLiteral("；")));
        return result;
    }
    result.succeeded = true;
    result.message = QStringLiteral("自动备份完成：%1").arg(completed.join(QStringLiteral("；")));
    if (removed > 0)
        result.message += QStringLiteral("；已清理 %1 个旧自动备份").arg(removed);
    if (!warnings.isEmpty())
        result.message += QStringLiteral("；%1").arg(warnings.join(QStringLiteral("；")));
    return result;
}

DatabaseMaintenanceResult DatabaseMaintenanceService::restoreBackup(QSqlDatabase database,
                                                                     const QString &backupPath)
{
    if (!database.isOpen()) return failure(QStringLiteral("数据库尚未打开。"));
    if (!QFileInfo(backupPath).isFile())
        return failure(QStringLiteral("备份文件不存在：%1").arg(backupPath));

    QSqlQuery pragma(database);
    if (!pragma.exec(QStringLiteral("PRAGMA foreign_keys")) || !pragma.next())
        return failure(QStringLiteral("无法读取外键设置。"));
    const bool foreignKeysEnabled = pragma.value(0).toBool();
    pragma.finish();
    const auto restoreForeignKeys = [&] {
        pragma.exec(foreignKeysEnabled ? QStringLiteral("PRAGMA foreign_keys=ON")
                                      : QStringLiteral("PRAGMA foreign_keys=OFF"));
    };
    if (!pragma.exec(QStringLiteral("PRAGMA foreign_keys=OFF")))
        return failure(QStringLiteral("无法暂停外键约束。"));
    // Begin before ATTACH: a caller-owned transaction must remain untouched,
    // and must not acquire an attachment that cannot be detached until it ends.
    if (!database.transaction())
    {
        restoreForeignKeys();
        return failure(QStringLiteral("无法开始恢复事务：%1").arg(database.lastError().text()));
    }
    QSqlQuery attach(database);
    attach.prepare(QStringLiteral("ATTACH DATABASE ? AS restore_source"));
    if (database.connectOptions().split(u';').contains(QStringLiteral("QSQLITE_OPEN_URI"))) {
        auto url = QUrl::fromLocalFile(QFileInfo(backupPath).absoluteFilePath());
        url.setQuery(QStringLiteral("mode=ro"));
        attach.addBindValue(url.toString(QUrl::FullyEncoded));
    } else {
        attach.addBindValue(backupPath);
    }
    if (!attach.exec())
    {
        const QString error = attach.lastError().text();
        database.rollback();
        restoreForeignKeys();
        return failure(QStringLiteral("无法打开备份：%1").arg(error));
    }
    const auto detach = [&database] {
        QSqlQuery query(database);
        query.exec(QStringLiteral("DETACH DATABASE restore_source"));
    };
    const auto fail = [&](const QString &message) {
        database.rollback();
        detach();
        restoreForeignKeys();
        return failure(message);
    };
    const QStringList tables = userTables(database, QStringLiteral("restore_source"));
    if (tables.isEmpty())
        return fail(QStringLiteral("备份中没有可恢复的数据表。"));
    const auto targets = userTables(database, QStringLiteral("main"));
    for (const auto &marker : {QStringLiteral("work"), QStringLiteral("favorite_work")}) {
        if (targets.contains(marker) && !tables.contains(marker))
            return fail(QStringLiteral("备份类型与目标数据库不匹配，缺少表：%1").arg(marker));
    }
    for (const auto &table : tables) {
        if (!targets.contains(table))
            return fail(QStringLiteral("当前数据库缺少备份中的表：%1").arg(table));
    }
    bool seedTagTypeTranslations = false;
    bool restoreLegacyCoverUrls = false;
    bool restoreLegacyFanart = false;
    const bool hasFanartTable = database.tables(QSql::Tables).contains(QStringLiteral("work_fanart"));
    for (const QString &table : tables)
    {
        const QString identifier = quotedIdentifier(table);
        QStringList addedColumns;
        if (table == QStringLiteral("actor_name") || table == QStringLiteral("actress_name"))
            addedColumns = {QStringLiteral("zh_tw"), QStringLiteral("ko")};
        else if (table == QStringLiteral("actress"))
            addedColumns = {QStringLiteral("birthplace"), QStringLiteral("avatar_locked")};
        else if (table == QStringLiteral("actor"))
            addedColumns = {QStringLiteral("avatar_locked")};
        else if (table == QStringLiteral("tag"))
            addedColumns = {QStringLiteral("name_language")};
        else if (table == QStringLiteral("tag_type"))
            addedColumns = {QStringLiteral("name_ja"), QStringLiteral("name_zh_tw"),
                            QStringLiteral("name_ko")};
        else if (table == QStringLiteral("work"))
            addedColumns = {QStringLiteral("zh_tw_title"), QStringLiteral("zh_tw_story"),
                            QStringLiteral("ko_title"), QStringLiteral("ko_story"),
                            QStringLiteral("image2_url"), QStringLiteral("fanza_video_id"),
                            QStringLiteral("fanza_dvd_id"), QStringLiteral("duga_id"),
                            QStringLiteral("mgs_id")};
        const bool hasSingleName = table == QStringLiteral("maker") || table == QStringLiteral("label");
        const bool isCoverSource = table == QStringLiteral("work_cover_source");
        if (isCoverSource)
            addedColumns = {QStringLiteral("position")};
        // Match by column name even when backup and destination column order differs.
        auto expected = tableColumns(database, QStringLiteral("main"), table);
        auto source = tableColumns(database, QStringLiteral("restore_source"), table);
        if (table == QStringLiteral("work")) {
            if (!expected.contains(QStringLiteral("fcover_url")))
                restoreLegacyCoverUrls = source.removeAll(QStringLiteral("fcover_url")) > 0;
            if (hasFanartTable && !expected.contains(QStringLiteral("fanart")))
                restoreLegacyFanart = source.removeAll(QStringLiteral("fanart")) > 0;
        }
        if (table == QStringLiteral("tag") && !expected.contains(QStringLiteral("group_id")))
            source.removeAll(QStringLiteral("group_id"));
        if (isCoverSource && !expected.contains(QStringLiteral("source")))
            source.removeAll(QStringLiteral("source"));
        const bool hasLegacyChineseName = hasSingleName && !expected.contains(QStringLiteral("cn_name"))
            && source.removeAll(QStringLiteral("cn_name")) > 0;
        if (table == QStringLiteral("tag_type"))
            seedTagTypeTranslations = expected.contains(QStringLiteral("name_ja"))
                && expected.contains(QStringLiteral("name_zh_tw"))
                && expected.contains(QStringLiteral("name_ko"))
                && !source.contains(QStringLiteral("name_ja"))
                && !source.contains(QStringLiteral("name_zh_tw"))
                && !source.contains(QStringLiteral("name_ko"));
        for (const QString &column : addedColumns)
            if (!source.contains(column)) expected.removeAll(column);
        if (expected.isEmpty() || QSet<QString>(expected.cbegin(), expected.cend())
            != QSet<QString>(source.cbegin(), source.cend()))
            return fail(QStringLiteral("备份的字段与当前数据库不兼容：%1").arg(table));
        QStringList values;
        for (QString &column : expected) {
            const bool useLegacyName = hasLegacyChineseName && column == QStringLiteral("jp_name");
            column = quotedIdentifier(column);
            values.append(useLegacyName
                ? QStringLiteral("CASE WHEN NULLIF(TRIM(jp_name, char(9, 10, 11, 12, 13, 32, 12288)), '') "
                                 "IS NULL THEN cn_name ELSE jp_name END")
                : column);
        }
        const auto insert = QStringLiteral("INSERT INTO main.%1(%2) SELECT %3 FROM restore_source.%1")
            .arg(identifier, expected.join(u','), values.join(u','));
        QSqlQuery query(database);
        if (!query.exec(QStringLiteral("DELETE FROM main.%1").arg(identifier)) || !query.exec(insert))
            return fail(QStringLiteral("恢复失败：%1").arg(query.lastError().text()));
    }
    if (tables.contains(QStringLiteral("work"))
        && database.tables(QSql::Tables).contains(QStringLiteral("work_cover_source"))) {
        QSqlQuery covers(database);
        if (!tables.contains(QStringLiteral("work_cover_source"))
            && !covers.exec(QStringLiteral("DELETE FROM main.work_cover_source")))
            return fail(QStringLiteral("恢复封面来源失败：%1").arg(covers.lastError().text()));
        if (restoreLegacyCoverUrls && !covers.exec(QStringLiteral(
                "INSERT INTO main.work_cover_source(work_id, url) "
                "SELECT work_id, fcover_url FROM restore_source.work WHERE trim(fcover_url) <> '' "
                "ON CONFLICT(work_id, url) DO NOTHING")))
            return fail(QStringLiteral("恢复封面来源失败：%1").arg(covers.lastError().text()));
    }
    if (hasFanartTable && tables.contains(QStringLiteral("work"))
        && !tables.contains(QStringLiteral("work_fanart"))) {
        QSqlQuery fanart(database);
        if (!fanart.exec(QStringLiteral("DELETE FROM main.work_fanart")))
            return fail(QStringLiteral("恢复剧照失败：%1").arg(fanart.lastError().text()));
        if (restoreLegacyFanart) {
            QString error;
            const auto script = SqlScriptRunner::readResource(
                QStringLiteral(":/sql/public/v2-v3/migrate-work-fanart.sql"), &error);
            if (!script || !SqlScriptRunner::execute(database, script->arg(QStringLiteral("restore_source")), &error))
                return fail(QStringLiteral("恢复剧照失败：%1").arg(error));
        }
    }
    QString translationError;
    if (seedTagTypeTranslations
        && !SqlScriptRunner::executeResource(database, QStringLiteral(":/sql/tag-type-translations.sql"),
                                             &translationError))
        return fail(QStringLiteral("恢复标签类型译名失败：%1").arg(translationError));
    // Re-enabling foreign_keys does not validate rows inserted while it was off.
    // Validate the restored data before committing so corruption rolls back.
    {
        QSqlQuery check(database);
        if (!check.exec(QStringLiteral("PRAGMA main.foreign_key_check")))
            return fail(QStringLiteral("恢复外键检查失败：%1").arg(check.lastError().text()));
        if (check.next())
        {
            check.finish();
            return fail(QStringLiteral("备份包含无效的外键关联，已取消恢复。"));
        }
    }
    if (!database.commit())
        return fail(QStringLiteral("恢复提交失败：%1").arg(database.lastError().text()));
    detach();
    restoreForeignKeys();
    QSqlQuery checkpoint(database);
    checkpoint.exec(QStringLiteral("PRAGMA wal_checkpoint(FULL)"));
    if (targets.contains(QStringLiteral("work")))
        DatabaseChanges::record(database, WorkspaceChanges(WorksChanged) | ActressesChanged
                                | ActorsChanged | TagsChanged | ReferencesChanged | ResourcesChanged);
    else if (targets.contains(QStringLiteral("favorite_work")))
        DatabaseChanges::record(database, WorkspaceChanges(WorkFavoritesChanged)
                                | ActressFavoritesChanged | PersonalRecordsChanged);
    return {.succeeded = true, .message = QStringLiteral("数据库恢复完成。")};
}

DatabaseMaintenanceResult DatabaseMaintenanceService::backupAndVacuum(
    QSqlDatabase publicDatabase, QSqlDatabase privateDatabase, const QString &publicBackupDirectory,
    const QString &privateBackupDirectory)
{
    const auto publicBackup = createBackup(publicDatabase, publicBackupDirectory,
                                           QStringLiteral("darkeye-public-pre-vacuum"));
    if (!publicBackup.succeeded) return publicBackup;
    const auto privateBackup = createBackup(privateDatabase, privateBackupDirectory,
                                            QStringLiteral("darkeye-private-pre-vacuum"));
    if (!privateBackup.succeeded) return privateBackup;

    for (const QSqlDatabase &database : {publicDatabase, privateDatabase})
    {
        QSqlQuery query(database);
        if (!query.exec(QStringLiteral("VACUUM")))
            return failure(QStringLiteral("清理数据库碎片失败：%1").arg(query.lastError().text()));
    }
    return {.succeeded = true,
            .message = QStringLiteral("公共库和私库已备份并完成碎片整理。")};
}

DatabaseMaintenanceResult DatabaseMaintenanceService::createPublicSnapshot(
    QSqlDatabase database, const QString &snapshotRoot, const QString &workCoversDirectory,
    const QString &fanartDirectory, const QString &actressImagesDirectory,
    const QString &actorImagesDirectory)
{
    const QString snapshotDirectory = QDir(snapshotRoot).filePath(
        QStringLiteral("snapshot-%1").arg(timestamp()));
    if (QFileInfo::exists(snapshotDirectory) || QFileInfo::exists(snapshotDirectory + QStringLiteral(".zip")))
        return failure(QStringLiteral("拒绝覆盖已有快照：%1").arg(snapshotDirectory));
    if (!QDir().mkpath(snapshotDirectory))
        return failure(QStringLiteral("无法创建快照目录：%1").arg(snapshotDirectory));

    auto backup = createBackup(database, snapshotDirectory, QStringLiteral("public"));
    if (!backup.succeeded) return backup;
    const QList<QPair<QString, QString>> resources = {
        {actorImagesDirectory, QStringLiteral("actorimages")},
        {actressImagesDirectory, QStringLiteral("actressimages")},
        {workCoversDirectory, QStringLiteral("workcovers")},
        {fanartDirectory, QStringLiteral("fanart")},
    };
    QJsonArray resourceInfo;
    for (const auto &[source, name] : resources)
    {
        QString errorMessage;
        const QString resourceDirectory = QDir(snapshotDirectory).filePath(name);
        if (!copyTree(source, resourceDirectory, &errorMessage))
            return failure(errorMessage);
        qint64 fileCount = 0;
        qint64 totalSize = 0;
        QDirIterator iterator(resourceDirectory, QDir::Files | QDir::Hidden,
                              QDirIterator::Subdirectories);
        while (iterator.hasNext())
        {
            iterator.next();
            ++fileCount;
            totalSize += iterator.fileInfo().size();
        }
        resourceInfo.append(QJsonObject{
            {QStringLiteral("name"), name},
            {QStringLiteral("path"), name},
            {QStringLiteral("file_count"), fileCount},
            {QStringLiteral("total_size"), totalSize},
        });
    }
    QJsonObject metadata;
    metadata.insert(QStringLiteral("version"), 1);
    metadata.insert(QStringLiteral("created_at"), QDateTime::currentDateTime().toString(Qt::ISODate));
    metadata.insert(QStringLiteral("app_version"), QCoreApplication::applicationVersion());
    metadata.insert(QStringLiteral("db"), QJsonObject{
        {QStringLiteral("file"), QFileInfo(backup.outputPath).fileName()},
        {QStringLiteral("type"), QStringLiteral("sqlite")},
        {QStringLiteral("size"), QFileInfo(backup.outputPath).size()},
    });
    metadata.insert(QStringLiteral("resources"), resourceInfo);
    QFile meta(QDir(snapshotDirectory).filePath(QStringLiteral("meta.json")));
    if (!meta.open(QIODevice::WriteOnly)) return failure(QStringLiteral("无法写入快照元数据。"));
    const QByteArray metadataJson = QJsonDocument(metadata).toJson(QJsonDocument::Indented);
    if (meta.write(metadataJson) != metadataJson.size() || !meta.flush())
        return failure(QStringLiteral("无法写入快照元数据。"));
    return {.succeeded = true, .message = QStringLiteral("公共库完整快照成功。"),
            .outputPath = snapshotDirectory};
}

DatabaseMaintenanceResult DatabaseMaintenanceService::compressPublicSnapshot(const QString &snapshotDirectory)
{
    const QDir directory(snapshotDirectory);
    if (!directory.exists() || !QFileInfo(directory.filePath(QStringLiteral("meta.json"))).isFile())
        return failure(QStringLiteral("快照目录或元数据不存在：%1").arg(snapshotDirectory));
    const QString archivePath = QFileInfo(snapshotDirectory).absoluteFilePath() + QStringLiteral(".zip");
    if (QFileInfo::exists(archivePath))
        return failure(QStringLiteral("拒绝覆盖已有 ZIP：%1").arg(archivePath));

    // Commit only after all entries and the central directory have been written.
    QTemporaryFile output(archivePath + QStringLiteral(".XXXXXX"));
    if (!output.open())
        return {.message = QStringLiteral("无法创建快照 ZIP：%1").arg(output.errorString()),
                .outputPath = snapshotDirectory};
    QZipWriter archive(&output);
    archive.setCompressionPolicy(QZipWriter::AlwaysCompress);
    // Qt's writer emits classic ZIP, so never publish a truncated ZIP64-sized backup.
    constexpr qint64 zipSizeLimit = 0xffffffffLL;
    int entryCount = 0;
    QDirIterator iterator(directory.absolutePath(), QDir::Files | QDir::Hidden,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext())
    {
        QFile file(iterator.next());
        if (++entryCount >= 65535 || QFileInfo(file).size() >= zipSizeLimit
            || output.pos() >= zipSizeLimit)
            return {.message = QStringLiteral("快照超过当前 ZIP 容量（4 GiB 或 65534 个文件），本地快照已保留。"),
                    .outputPath = snapshotDirectory};
        if (!file.open(QIODevice::ReadOnly))
            return {.message = QStringLiteral("无法读取快照文件：%1").arg(file.fileName()),
                    .outputPath = snapshotDirectory};
        archive.addFile(QDir::fromNativeSeparators(directory.relativeFilePath(file.fileName())), &file);
        if (file.error() != QFileDevice::NoError || archive.status() != QZipWriter::NoError)
            return {.message = QStringLiteral("快照 ZIP 压缩失败：%1").arg(file.fileName()),
                    .outputPath = snapshotDirectory};
    }
    archive.close();
    if (output.size() >= zipSizeLimit)
        return {.message = QStringLiteral("快照 ZIP 超过 4 GiB，本地快照已保留。"),
                .outputPath = snapshotDirectory};
    if (archive.status() != QZipWriter::NoError || !output.rename(archivePath))
        return {.message = QStringLiteral("无法保存快照 ZIP：%1").arg(archivePath),
                .outputPath = snapshotDirectory};
    output.setAutoRemove(false);
    return {.succeeded = true, .message = QStringLiteral("本地完整快照及 ZIP 压缩成功。"),
            .outputPath = archivePath};
}

DatabaseMaintenanceResult DatabaseMaintenanceService::restorePublicSnapshot(
    QSqlDatabase database, const QString &metaPath, const QString &workCoversDirectory,
    const QString &fanartDirectory, const QString &actressImagesDirectory,
    const QString &actorImagesDirectory)
{
    QFile meta(metaPath);
    if (!meta.open(QIODevice::ReadOnly)) return failure(QStringLiteral("无法读取快照元数据。"));
    const QJsonDocument document = QJsonDocument::fromJson(meta.readAll());
    if (!document.isObject() || document.object().value(QStringLiteral("version")).toInt() != 1)
        return failure(QStringLiteral("不支持的快照元数据。"));
    const QDir snapshotDirectory(QFileInfo(metaPath).absolutePath());
    const QJsonObject metadata = document.object();
    // Older C++ snapshots also used version 1, with a top-level database field.
    const QString databaseName = metadata.contains(QStringLiteral("db"))
        ? metadata.value(QStringLiteral("db")).toObject().value(QStringLiteral("file")).toString()
        : metadata.value(QStringLiteral("database")).toString();
    if (databaseName.isEmpty()) return failure(QStringLiteral("快照元数据缺少 db.file 信息。"));
    const QFileInfo backup(snapshotDirectory.filePath(databaseName));
    const auto expectedSize = metadata.value("db").toObject().value("size").toInteger();
    if (backup.fileName() != databaseName || !backup.isFile() || backup.isSymLink()
        || (expectedSize > 0 && backup.size() != expectedSize))
        return failure(QStringLiteral("快照数据库缺失或大小不符。"));

    const QList<QPair<QString, QString>> resources = {
        {QStringLiteral("workcovers"), workCoversDirectory}, {QStringLiteral("fanart"), fanartDirectory},
        {QStringLiteral("actressimages"), actressImagesDirectory}, {QStringLiteral("actorimages"), actorImagesDirectory},
    };
    // Stage every replacement first. Keep unrelated local images untouched.
    ResourceJournal staging(database);
    if (!staging.isValid()) return failure(QStringLiteral("无法创建快照恢复记录"));
    struct Replacement {
        QString staged;
        QString target;
        QString original;
        bool saved = false;
        bool installed = false;
    };
    QList<Replacement> files;
    for (const auto &[name, destination] : resources) {
        const QDir source(snapshotDirectory.filePath(name));
        qint64 count = 0;
        qint64 size = 0;
        if (QFileInfo(source.path()).isSymLink())
            return failure(QStringLiteral("快照资源目录无效：%1").arg(name));
        QDirIterator it(source.path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const auto path = it.next();
            const auto relative = source.relativeFilePath(path);
            const auto target = QDir(destination).absoluteFilePath(relative);
            const QFileInfo info(target);
            if (!isManagedImagePath(destination, target) || destination.isEmpty() || it.fileInfo().isSymLink() || info.isSymLink()
                || (info.exists() && !info.isFile()) || !QDir().mkpath(info.absolutePath()))
                return failure(QStringLiteral("无法恢复图片：%1").arg(target));
            const auto root = QFileInfo(destination).canonicalFilePath();
            const auto parent = QFileInfo(info.absolutePath()).canonicalFilePath();
            if (root.isEmpty() || parent != QDir::cleanPath(QDir(root).filePath(QFileInfo(relative).path())))
                return failure(QStringLiteral("无法恢复图片：%1").arg(target));
            const auto staged = staging.filePath(QString::number(files.size()));
            if (!QFile::copy(path, staged))
                return failure(QStringLiteral("无法暂存图片：%1").arg(path));
            QString error;
            if (!staging.add(name, relative, target, staged, &error)) return failure(error);
            files.append(Replacement{staged, target, staged + ".old"});
            ++count;
            size += QFileInfo(staged).size();
        }
        for (const auto &entry : metadata.value("resources").toArray()) {
            if (entry.isString() && entry.toString() == name && !source.exists())
                return failure(QStringLiteral("快照图片目录缺失：%1").arg(name));
            const auto resource = entry.toObject();
            if (resource.value("name").toString() != name) continue;
            if (resource.value("file_count").toInteger(-1) != count
                || resource.value("total_size").toInteger(-1) != size)
                return failure(QStringLiteral("快照图片数量或大小不符：%1").arg(name));
        }
    }

    QString journalError;
    if (!staging.prepare(&journalError)) return failure(journalError);
    const auto rollback = [&](QString message) {
        bool ok = true;
        for (auto it = files.rbegin(); it != files.rend(); ++it) {
            if (it->installed && !QFile::remove(it->target)) ok = false;
            if (it->saved && !QFile::rename(it->original, it->target)) ok = false;
        }
        if (!ok) {
            staging.preserve();
            message += QStringLiteral("；图片回滚不完整，请保留临时目录：%1").arg(staging.filePath("operation.json"));
        }
        return failure(message);
    };
    for (auto &file : files) {
        if (QFileInfo::exists(file.target)) {
            if (!QFile::rename(file.target, file.original))
                return rollback(QStringLiteral("无法备份图片：%1").arg(file.target));
            file.saved = true;
        }
        if (!QFile::rename(file.staged, file.target))
            return rollback(QStringLiteral("无法写入图片：%1").arg(file.target));
        file.installed = true;
    }
    const auto restored = restoreBackup(database, backup.absoluteFilePath());
    if (!restored.succeeded) return rollback(restored.message);
    return {.succeeded = true, .message = QStringLiteral("公共库及图片快照恢复完成。")};
}

DatabaseMaintenanceResult DatabaseMaintenanceService::inspectLibraryImages(
    QSqlDatabase database, const QString &coverDirectory, const QString &fanartDirectory,
    const QString &actressDirectory, const QString &actorDirectory)
{
    const ResourceDirectories roots{{"workcovers", coverDirectory}, {"fanart", fanartDirectory},
        {"actressimages", actressDirectory}, {"actorimages", actorDirectory}};
    QStringList details = ResourceJournal::inspect(database, roots);
    QSet<QString> referenced, missing;
    const auto key = [](QString path) {
        path = QDir::cleanPath(path);
#ifdef Q_OS_WIN
        path = path.toCaseFolded();
#endif
        return path;
    };
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral(
        "SELECT 'workcovers', image_url FROM work UNION ALL SELECT 'workcovers', image2_url FROM work "
        "UNION ALL SELECT 'fanart', local_file FROM work_fanart UNION ALL SELECT 'actressimages', image_urlA "
        "FROM actress UNION ALL SELECT 'actorimages', image_url FROM actor")))
        return failure(query.lastError().text());
    while (query.next()) {
        const QString group = query.value(0).toString();
        const QString value = query.value(1).toString().trimmed();
        const QUrl url(value);
        if (value.isEmpty() || url.scheme() == "http" || url.scheme() == "https") continue;
        const QString local = url.isLocalFile() ? url.toLocalFile() : value;
        if (roots.value(group).isEmpty()) continue;
        QString path = QDir(roots.value(group)).absoluteFilePath(local);
        if (group == "fanart" && !QFileInfo::exists(path)) {
            const auto legacy = QDir(coverDirectory).absoluteFilePath(local);
            if (QFileInfo(legacy).isFile()) path = legacy;
        }
        referenced.insert(key(path));
        if (!QFileInfo(path).isFile()) missing.insert(key(path));
    }
    if (query.lastError().isValid()) return failure(query.lastError().text());
    for (const auto &path : missing) details.append(QStringLiteral("缺失：%1").arg(path));
    int extra = 0;
    for (const auto &root : roots) {
        if (root.isEmpty() || !isManagedImagePath(root, QDir(root).absoluteFilePath("probe"))) continue;
        QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo file(it.next());
            if (!isManagedImagePath(root, file.absoluteFilePath())) continue;
            if (file.fileName().startsWith(".import-") || file.suffix() == "old") {
                details.append(QStringLiteral("暂存或备份：%1").arg(file.absoluteFilePath()));
            } else if (QStringList{"jpg", "jpeg", "png", "webp"}.contains(file.suffix().toLower())
                       && !referenced.contains(key(file.absoluteFilePath()))) {
                ++extra;
                details.append(QStringLiteral("未找到引用：%1").arg(file.absoluteFilePath()));
            }
        }
    }
    details.sort();
    details.prepend(QStringLiteral("缺失 %1 个，未找到引用 %2 个。").arg(missing.size()).arg(extra));
    return {.succeeded = true, .message = details.join(u'\n'),
            .missingFiles = int(missing.size()), .extraFiles = extra};
}

DatabaseMaintenanceResult DatabaseMaintenanceService::checkImageConsistency(
    QSqlDatabase database, const QString &directory, const QString &table, const QString &column)
{
    QSet<QString> referencedFiles;
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT %1 FROM %2 WHERE %1 IS NOT NULL AND %1 != ''")
                        .arg(quotedIdentifier(column), quotedIdentifier(table))))
        return failure(QStringLiteral("读取图片记录失败：%1").arg(query.lastError().text()));
    while (query.next())
    {
        const QString path = query.value(0).toString();
        if (!path.isEmpty()) referencedFiles.insert(QFileInfo(path).fileName());
    }
    QSet<QString> localFiles;
    QDirIterator iterator(directory, QDir::Files, QDirIterator::Subdirectories);
    while (iterator.hasNext()) localFiles.insert(QFileInfo(iterator.next()).fileName());
    const int missing = (referencedFiles - localFiles).size();
    const int extra = (localFiles - referencedFiles).size();
    return {.succeeded = true,
            .message = QStringLiteral("%1：缺失 %2 个，多余 %3 个。").arg(table).arg(missing).arg(extra),
            .missingFiles = missing, .extraFiles = extra};
}

DatabaseMaintenanceResult DatabaseMaintenanceService::rebuildPrivateLinks(
    QSqlDatabase publicDatabase, const QString &privateDatabasePath)
{
    if (!publicDatabase.isOpen()) return failure(QStringLiteral("公共数据库尚未打开。"));
    if (!QFileInfo(privateDatabasePath).isFile())
        return failure(QStringLiteral("私有数据库不存在：%1").arg(privateDatabasePath));
    QSqlQuery attach(publicDatabase);
    attach.prepare(QStringLiteral("ATTACH DATABASE ? AS private_db"));
    attach.addBindValue(privateDatabasePath);
    if (!attach.exec()) return failure(QStringLiteral("无法附加私有库：%1").arg(attach.lastError().text()));
    const auto detach = [&publicDatabase] { QSqlQuery(publicDatabase).exec(QStringLiteral("DETACH DATABASE private_db")); };
    Transaction transaction(publicDatabase);
    if (!transaction.isActive())
    {
        detach();
        return failure(QStringLiteral("无法开始重建事务：%1").arg(transaction.errorString()));
    }
    int createdWorks = 0;
    int createdActresses = 0;
    const auto fail = [&](const QString &error) {
        transaction.rollback();
        detach();
        return failure(error);
    };
    QSqlQuery actresses(publicDatabase);
    if (!actresses.exec(QStringLiteral("SELECT favorite_actress_id, actress_id, jp_name FROM private_db.favorite_actress")))
        return fail(actresses.lastError().text());
    while (actresses.next())
    {
        const qint64 favoriteId = actresses.value(0).toLongLong();
        const qint64 oldId = actresses.value(1).toLongLong();
        const QString japaneseName = actresses.value(2).toString();
        if (japaneseName.isEmpty()) continue;
        QSqlQuery find(publicDatabase);
        find.prepare(QStringLiteral("SELECT actress_id FROM actress_name WHERE jp=? LIMIT 1"));
        find.addBindValue(japaneseName);
        if (!find.exec()) return fail(find.lastError().text());
        qint64 newId = 0;
        if (find.next()) newId = find.value(0).toLongLong();
        else
        {
            QSqlQuery insertActress(publicDatabase);
            if (!insertActress.exec(QStringLiteral("INSERT INTO actress DEFAULT VALUES"))) return fail(insertActress.lastError().text());
            newId = insertActress.lastInsertId().toLongLong();
            QSqlQuery insertName(publicDatabase);
            insertName.prepare(QStringLiteral("INSERT INTO actress_name(actress_id,name_type,cn,jp) VALUES(?,1,?,?)"));
            insertName.addBindValue(newId); insertName.addBindValue(japaneseName); insertName.addBindValue(japaneseName);
            if (!insertName.exec()) return fail(insertName.lastError().text());
            ++createdActresses;
            DatabaseChanges::record(publicDatabase, ActressesChanged);
        }
        if (newId != oldId)
        {
            QSqlQuery update(publicDatabase);
            update.prepare(QStringLiteral("UPDATE private_db.favorite_actress SET actress_id=? WHERE favorite_actress_id=?"));
            update.addBindValue(newId); update.addBindValue(favoriteId);
            if (!update.exec()) return fail(update.lastError().text());
            if (update.numRowsAffected() > 0)
                transaction.recordAttached(privateDatabasePath, ActressFavoritesChanged);
        }
    }
    const auto rebuildWorkTable = [&](const QString &table, const QString &primaryKey) -> QString {
        QSqlQuery rows(publicDatabase);
        if (!rows.exec(QStringLiteral("SELECT %1, work_id, serial_number FROM private_db.%2")
                           .arg(quotedIdentifier(primaryKey), quotedIdentifier(table)))) return rows.lastError().text();
        while (rows.next())
        {
            const qint64 recordId = rows.value(0).toLongLong();
            const qint64 oldId = rows.value(1).toLongLong();
            const QString serial = rows.value(2).toString();
            if (serial.isEmpty()) continue;
            QSqlQuery find(publicDatabase);
            find.prepare(QStringLiteral("SELECT work_id FROM work WHERE serial_number=? LIMIT 1"));
            find.addBindValue(serial);
            if (!find.exec()) return find.lastError().text();
            qint64 newId = 0;
            if (find.next()) newId = find.value(0).toLongLong();
            else
            {
                QSqlQuery insert(publicDatabase);
                insert.prepare(QStringLiteral("INSERT INTO work(serial_number) VALUES(?)"));
                insert.addBindValue(serial);
                if (!insert.exec()) return insert.lastError().text();
                newId = insert.lastInsertId().toLongLong();
                ++createdWorks;
                DatabaseChanges::record(publicDatabase, WorksChanged, newId);
            }
            if (newId != oldId)
            {
                QSqlQuery update(publicDatabase);
                update.prepare(QStringLiteral("UPDATE private_db.%1 SET work_id=? WHERE %2=?")
                                   .arg(quotedIdentifier(table), quotedIdentifier(primaryKey)));
                update.addBindValue(newId); update.addBindValue(recordId);
                if (!update.exec()) return update.lastError().text();
                if (update.numRowsAffected() > 0)
                    transaction.recordAttached(privateDatabasePath, table == QStringLiteral("favorite_work")
                        ? WorkFavoritesChanged : PersonalRecordsChanged);
            }
        }
        return {};
    };
    if (const QString error = rebuildWorkTable(QStringLiteral("favorite_work"), QStringLiteral("favorite_work_id")); !error.isEmpty()) return fail(error);
    if (const QString error = rebuildWorkTable(QStringLiteral("masturbation"), QStringLiteral("masturbation_id")); !error.isEmpty()) return fail(error);
    if (!transaction.commit()) return fail(transaction.errorString());
    detach();
    return {.succeeded = true,
            .message = QStringLiteral("私库关联已重建。"),
            .createdWorks = createdWorks,
            .createdActresses = createdActresses};
}

} // namespace darkeye
