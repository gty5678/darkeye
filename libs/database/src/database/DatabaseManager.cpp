#include "database/DatabaseManager.h"

#include "database/DatabaseBackupService.h"
#include "database/SchemaManager.h"
#include "database/SqlScriptRunner.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryFile>

namespace darkeye {
namespace {

bool seedError(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
    return false;
}

bool copySeedImages(const QDir &source, const QString &destination, QString *errorMessage)
{
    const QStringList images = source.entryList({QStringLiteral("seed-*")}, QDir::Files);
    if (images.isEmpty())
        return true;
    if (!QDir().mkpath(destination))
        return seedError(errorMessage, QStringLiteral("无法创建演员头像目录：%1").arg(destination));

    for (const QString &image : images) {
        const QString target = QDir(destination).filePath(image);
        QFile seedImage(source.filePath(image));
        if (!seedImage.open(QIODevice::ReadOnly))
            return seedError(errorMessage, QStringLiteral("无法读取初始头像：%1").arg(seedImage.fileName()));
        const QByteArray contents = seedImage.readAll();
        if (seedImage.error() != QFileDevice::NoError)
            return seedError(errorMessage, QStringLiteral("无法读取初始头像：%1").arg(seedImage.fileName()));

        QFile existing(target);
        if (existing.exists()) {
            if (existing.open(QIODevice::ReadOnly) && existing.readAll() == contents)
                continue;
            return seedError(errorMessage, QStringLiteral("演员头像文件已存在且内容不同：%1").arg(target));
        }

        QTemporaryFile staged(QDir(destination).filePath(QStringLiteral(".seed-image-XXXXXX")));
        if (!staged.open() || staged.write(contents) != contents.size() || !staged.flush())
            return seedError(errorMessage, QStringLiteral("无法写入演员头像：%1（%2）")
                                               .arg(target, staged.errorString()));
        if (!staged.rename(target))
            return seedError(errorMessage, QStringLiteral("无法保存演员头像：%1（%2）")
                                               .arg(target, staged.errorString()));
        staged.setAutoRemove(false);
    }
    return true;
}

bool createSeededPublicDatabase(const settings::Paths &paths, const QString &databasePath,
                                QString *errorMessage)
{
    const QDir seedDirectory(QDir(paths.configDirectory()).filePath(QStringLiteral("people-seed")));
    QFile script(seedDirectory.filePath(QStringLiteral("Init-people.sql")));
    if (!script.exists())
        return true;
    if (!script.open(QIODevice::ReadOnly | QIODevice::Text))
        return seedError(errorMessage, QStringLiteral("无法打开初始人物 SQL：%1").arg(script.errorString()));
    const QString sql = QString::fromUtf8(script.readAll());
    if (script.error() != QFileDevice::NoError)
        return seedError(errorMessage, QStringLiteral("无法读取初始人物 SQL：%1").arg(script.errorString()));
    if (sql.trimmed().isEmpty())
        return true;

    const QDir directory = QFileInfo(databasePath).absoluteDir();
    if (!QDir().mkpath(directory.absolutePath()))
        return seedError(errorMessage, QStringLiteral("无法创建数据库目录：%1").arg(directory.absolutePath()));

    // Publish the database only after the seed and its referenced images are ready.
    QTemporaryFile staged(directory.filePath(QStringLiteral(".public-seed-XXXXXX")));
    if (!staged.open())
        return seedError(errorMessage, QStringLiteral("无法创建临时公库：%1").arg(staged.errorString()));
    const QString stagedPath = staged.fileName();
    staged.close();

    SqliteConnection connection;
    if (!connection.open(stagedPath, false, errorMessage)
        || !SqlScriptRunner::execute(connection.database(), QStringLiteral("PRAGMA journal_mode=DELETE"), errorMessage)
        || !SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, errorMessage)
        || !SqlScriptRunner::execute(connection.database(), sql, errorMessage))
        return false;
    connection.close();

    if (!copySeedImages(QDir(seedDirectory.filePath(QStringLiteral("actressimages"))),
                        paths.actressImageDirectory(), errorMessage)
        || !copySeedImages(QDir(seedDirectory.filePath(QStringLiteral("actorimages"))),
                           paths.actorImageDirectory(), errorMessage))
        return false;

    if (!staged.rename(databasePath))
        return seedError(errorMessage, QStringLiteral("无法保存初始化后的公库：%1（%2）")
                                           .arg(databasePath, staged.errorString()));
    staged.setAutoRemove(false);
    return true;
}

} // namespace

bool DatabaseManager::initialize(const settings::Paths &paths, QString *errorMessage)
{
    const QString publicPath = paths.publicDatabase();
    if (!QFileInfo::exists(publicPath) && !createSeededPublicDatabase(paths, publicPath, errorMessage))
        return false;
    if (!prepareDatabase(m_publicConnection, publicPath,
                         paths.publicBackupDirectory(), DatabaseKind::Public,
                         errorMessage)) {
        return false;
    }
    if (!prepareDatabase(m_privateConnection, paths.privateDatabase(),
                         paths.privateBackupDirectory(), DatabaseKind::Private,
                         errorMessage)) {
        m_publicConnection.close();
        return false;
    }
    return true;
}

bool DatabaseManager::initialize(QString *errorMessage)
{
    return initialize(settings::Paths{}, errorMessage);
}

SqliteConnection &DatabaseManager::publicConnection() noexcept
{
    return m_publicConnection;
}

SqliteConnection &DatabaseManager::privateConnection() noexcept
{
    return m_privateConnection;
}

bool DatabaseManager::prepareDatabase(SqliteConnection &connection,
                                      const QString &databasePath,
                                      const QString &backupDirectory,
                                      DatabaseKind kind,
                                      QString *errorMessage)
{
    const bool existedBeforeOpen = QFileInfo::exists(databasePath);
    if (!QDir().mkpath(QFileInfo(databasePath).absolutePath())) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("无法创建数据库目录：%1")
                                .arg(QFileInfo(databasePath).absolutePath());
        }
        return false;
    }
    if (!connection.open(databasePath, false, errorMessage)) {
        return false;
    }

    const QStringList userTables = connection.database().tables(QSql::Tables).filter(
        QRegularExpression(QStringLiteral("^(?!sqlite_).+")));
    if (existedBeforeOpen && !userTables.isEmpty()) {
        const QString currentVersion = connection.schemaVersion(errorMessage).trimmed();
        if (currentVersion != SchemaManager::requiredVersion(kind)
            || (kind == DatabaseKind::Public && (SchemaManager::needsWorkV3Upgrade(connection)
                                                 || SchemaManager::needsActressBirthplaceUpgrade(connection)
                                                 || SchemaManager::needsPersonAvatarLockUpgrade(connection)
                                                 || SchemaManager::needsTagLanguageUpgrade(connection)
                                                 || SchemaManager::needsTagGroupRemoval(connection)
                                                 || SchemaManager::needsTagTypeLanguageUpgrade(connection)
                                                 || SchemaManager::needsMakerNameUpgrade(connection)
                                                 || SchemaManager::needsLabelNameUpgrade(connection)))) {
            const QString baseName = QFileInfo(databasePath).completeBaseName();
            const QString stamp = QDateTime::currentDateTime().toString(
                QStringLiteral("yyyyMMdd-HHmmsszzz"));
            const QString backupPath = QDir(backupDirectory).filePath(
                QStringLiteral("%1-pre-migration-%2.db").arg(baseName, stamp));
            if (!DatabaseBackupService::createConsistentBackup(connection, backupPath,
                                                               errorMessage)) {
                connection.close();
                return false;
            }
            qInfo() << "Created pre-migration database backup" << backupPath;
        }
    }

    if (!SchemaManager::migrateToCurrent(connection, kind, errorMessage)) {
        connection.close();
        return false;
    }
    return true;
}

} // namespace darkeye
