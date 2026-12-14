#include "PeopleSeedDownload.h"

#include "database/DatabaseManager.h"
#include "database/SchemaManager.h"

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
#include <QNetworkReply>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>

#include <optional>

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

std::optional<QByteArray> download(QNetworkAccessManager &network, const QUrl &url,
                                   qint64 limit, const QString &label, QWidget *parent, QString &error)
{
    QProgressDialog progress(label, translate("取消"), 0, 0, parent);
    progress.setWindowTitle(translate("初始人物资料"));
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    QObject::connect(&progress, &QProgressDialog::canceled, &progress, &QDialog::reject);

    QByteArray bytes;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    auto *reply = network.get(request);
    reply->setReadBufferSize(64 * 1024);
    QObject::connect(reply, &QNetworkReply::readyRead, &progress, [&] {
        if (reply->bytesAvailable() > limit - bytes.size()) {
            error = translate("初始人物资料下载大小超出限制。");
            reply->abort();
            return;
        }
        bytes.append(reply->readAll());
    });
    QObject::connect(reply, &QNetworkReply::downloadProgress, &progress, [&](qint64 received, qint64 total) {
        if (total > 0 && total <= limit) {
            progress.setRange(0, static_cast<int>(total));
            progress.setValue(static_cast<int>(received));
        }
    });
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, &progress, &QDialog::accept,
                     Qt::QueuedConnection);
    deadline.start(120000);
    const bool completed = progress.exec() == QDialog::Accepted && reply->isFinished();
    reply->disconnect(&progress);
    if (!completed) {
        error.clear();
        reply->abort();
    } else if (reply->error() != QNetworkReply::NoError && error.isEmpty()) {
        error = reply->errorString();
    } else if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
               && error.isEmpty()) {
        error = translate("资料服务器返回了意外响应（HTTP %1）。")
                    .arg(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt());
    }
    delete reply;
    if (!completed || !error.isEmpty())
        return std::nullopt;
    return bytes;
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
    const QString schema = SchemaManager::requiredVersion(DatabaseKind::Public);
    const QString base = downloadOrigin + QStringLiteral("/data/people-seed/v") + schema + QLatin1Char('/');
    const auto manifest = download(network, QUrl(base + QStringLiteral("latest.json")),
                                   maxManifestSize, translate("正在获取初始人物资料清单…"), parent, error);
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

    const auto bytes = download(network, QUrl(base + archive), size,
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
