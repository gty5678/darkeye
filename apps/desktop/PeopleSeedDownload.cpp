#include "PeopleSeedDownload.h"
#include "ResourceDownload.h"

#include "database/DatabaseManager.h"

#include <QtCore/private/qzipreader_p.h>

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>


namespace darkeye {
namespace {

constexpr qint64 maxArchiveSize = 32 * 1024 * 1024;
constexpr qint64 maxManifestSize = 16 * 1024;
const auto downloadOrigin = QStringLiteral("https://darkeye.win");
const auto archiveNamePattern = QRegularExpression(QStringLiteral("\\Apeople-seed-[0-9a-f]{64}\\.zip\\z"));
const auto hashPattern = QRegularExpression(QStringLiteral("\\A[0-9a-f]{64}\\z"));

QString translate(const char *source)
{
    return QCoreApplication::translate("Darkeye", source);
}

bool unpack(const QByteArray &bytes, const QDir &staging)
{
    const auto sqlFile = QStringLiteral("Init-people.sql");
    const QRegularExpression avatar(QStringLiteral(
        "\\A(?:actorimages|actressimages)/seed-([0-9a-f]{64})\\.[a-z0-9]{1,8}\\z"));
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly))
        return false;
    QZipReader zip(&buffer);
    const auto entries = zip.fileInfoList();
    if (zip.status() != QZipReader::NoError || entries.size() > 2048)
        return false;

    QSet<QString> seen;
    qint64 remaining = 64 * 1024 * 1024;
    for (const auto &entry : entries) {
        const QString &path = entry.filePath;
        const auto imageMatch = avatar.match(path);
        const bool sql = path == sqlFile;
        if (!entry.isFile || entry.isDir || entry.isSymLink || (!sql && !imageMatch.hasMatch())
            || seen.contains(path) || entry.size <= 0 || entry.size > remaining
            || (sql && entry.size > 1024 * 1024))
            return false;
        seen.insert(path);
        remaining -= entry.size;
        const QByteArray data = zip.fileData(path);
        if (data.size() != entry.size
            || (!sql && QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()
                           != imageMatch.captured(1).toLatin1()))
            return false;
        QFile file(staging.filePath(path));
        if (!staging.mkpath(QFileInfo(file).path()) || !file.open(QIODevice::WriteOnly)
            || file.write(data) != data.size() || !file.flush())
            return false;
    }
    return seen.contains(sqlFile);
}

bool fetchAndImport(const QSqlDatabase &database, const settings::Paths &paths,
                    QWidget *parent, QString &error)
{
    if (!DatabaseManager::peopleLibraryEmpty(database)) {
        error = translate("人物库已有资料，无法导入初始人物。");
        return false;
    }

    QNetworkAccessManager network;
    // Match tools/publish_people_seed.py. Database v4 only added crawl_receipt.
    const QString schema = QStringLiteral("3");
    const QString base = downloadOrigin + QStringLiteral("/data/people-seed/v") + schema + QLatin1Char('/');
    const auto manifest = downloadResource(network, QUrl(base + QStringLiteral("latest.json")),
                                           maxManifestSize, translate("初始人物资料"),
                                           translate("正在获取初始人物资料清单…"), parent, error);
    if (!manifest)
        return false;

    const auto metadata = QJsonDocument::fromJson(*manifest).object();
    const QString archive = metadata.value(QStringLiteral("archive")).toString();
    const QString hash = metadata.value(QStringLiteral("sha256")).toString();
    const qint64 size = metadata.value(QStringLiteral("size")).toInteger();
    if (metadata.value(QStringLiteral("schema")).toString() != schema
        || !archiveNamePattern.match(archive).hasMatch() || !hashPattern.match(hash).hasMatch()
        || archive != QStringLiteral("people-seed-") + hash + QStringLiteral(".zip")
        || size <= 0 || size > maxArchiveSize) {
        error = translate("初始人物资料清单无效，或与当前版本不兼容。");
        return false;
    }

    const auto bytes = downloadResource(network, QUrl(base + archive), size, translate("初始人物资料"),
                                        translate("正在下载初始人物资料…"), parent, error);
    if (!bytes)
        return false;
    if (bytes->size() != size
        || QCryptographicHash::hash(*bytes, QCryptographicHash::Sha256).toHex() != hash.toLatin1()) {
        error = translate("初始人物资料校验失败。");
        return false;
    }

    QTemporaryDir staging;
    if (!staging.isValid() || !unpack(*bytes, QDir(staging.path()))) {
        error = translate("无法解压初始人物资料。");
        return false;
    }
    return DatabaseManager::importPeopleSeed(database, paths, staging.path(), &error);
}

} // namespace

bool downloadInitialPeople(const QSqlDatabase &database, const settings::Paths &paths,
                           QWidget *parent)
{
    for (;;) {
        QString error;
        if (fetchAndImport(database, paths, parent, error))
            return true;
        if (error.isEmpty())
            return false;
        if (QMessageBox::warning(parent, translate("无法下载或导入初始人物资料"), error,
                                 QMessageBox::Retry | QMessageBox::Cancel,
                                 QMessageBox::Cancel) != QMessageBox::Retry)
            return false;
    }
}

} // namespace darkeye
