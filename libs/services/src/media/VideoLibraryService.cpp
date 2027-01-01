#include "database/Transaction.h"
#include "services/media/VideoLibraryService.h"

#include "utils/MediaUtils.h"

#include <QMap>
#include <QFileInfo>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>

namespace darkeye {
namespace {
QStringList cleanPaths(const QString &value)
{
    QStringList result;
    QSet<QString> seen;
    for (const QString &part : value.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString path = part.trimmed();
        if (!path.isEmpty() && !seen.contains(path)) {
            seen.insert(path);
            result.append(path);
        }
    }
    return result;
}

void collectScanDetails(const QList<utils::VideoFile> &videos,
                        VideoLibraryScanResult &result)
{
    result.scannedFiles = videos.size();
    for (const utils::VideoFile &video : videos) {
        if (!video.serial)
            result.filesWithoutSerial.append({QFileInfo(video.path).completeBaseName(), video.path});
    }
}
}

VideoLibraryService::VideoLibraryService(QSqlDatabase database)
    : m_database(std::move(database))
{
}

VideoLibraryScanResult VideoLibraryService::scanMissingSerials(const QStringList &folders,
    const VideoScanCallbacks &callbacks)
{
    VideoLibraryScanResult result;
    if (!m_database.isOpen()) {
        result.errorMessage = QStringLiteral("公共数据库尚未打开");
        return result;
    }
    const QList<utils::VideoFile> videos = utils::collectVideos(folders, {}, callbacks.cancelled, callbacks.onVideo);
    if (callbacks.stopped()) return {};
    if (callbacks.onMatching) callbacks.onMatching();
    collectScanDetails(videos, result);
    QSet<QString> existing;
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT serial_number FROM work"))) {
        result.errorMessage = query.lastError().text();
        return result;
    }
    while (query.next()) {
        if (callbacks.stopped()) return {};
        existing.insert(query.value(0).toString());
    }
    QSet<QString> seen;
    for (const utils::VideoFile &video : videos) {
        if (callbacks.stopped()) return {};
        if (video.serial && !existing.contains(*video.serial) && !seen.contains(*video.serial)) {
            seen.insert(*video.serial);
            result.missingSerials.append(*video.serial);
        }
    }
    result.succeeded = true;
    return result;
}

VideoLibraryScanResult VideoLibraryService::synchronizeVideoUrls(const QStringList &folders,
    const VideoScanCallbacks &callbacks)
{
    VideoLibraryScanResult result;
    if (!m_database.isOpen()) {
        result.errorMessage = QStringLiteral("公共数据库尚未打开");
        return result;
    }
    const QList<utils::VideoFile> videos = utils::collectVideos(folders, {}, callbacks.cancelled, callbacks.onVideo);
    if (callbacks.stopped()) return {};
    if (callbacks.onMatching) callbacks.onMatching();
    collectScanDetails(videos, result);

    QMap<QString, qint64> workBySerial;
    QSqlQuery works(m_database);
    if (!works.exec(QStringLiteral(
            "SELECT serial_number, work_id FROM work WHERE IFNULL(is_deleted,0)=0"))) {
        result.errorMessage = works.lastError().text();
        return result;
    }
    while (works.next()) {
        if (callbacks.stopped()) return {};
        workBySerial.insert(works.value(0).toString(), works.value(1).toLongLong());
    }

    if (works.lastError().isValid()) {
        result.errorMessage = works.lastError().text();
        return result;
    }
    QMap<qint64, QStringList> pathsByWork;
    for (const utils::VideoFile &video : videos) {
        if (callbacks.stopped()) return {};
        if (!video.serial) continue;
        const auto found = workBySerial.constFind(*video.serial);
        if (found == workBySerial.cend()) {
            ++result.unmatchedSerials;
            continue;
        }
        QStringList &paths = pathsByWork[*found];
        if (!paths.contains(video.path)) paths.append(video.path);
    }

    Transaction transaction(m_database);
    if (!transaction.isActive(&result.errorMessage)) return result;
    int updatedWorks = 0;
    QSet<qint64> seenWorkIds;
    QSqlQuery select(m_database);
    select.prepare(QStringLiteral("SELECT video_url FROM work WHERE work_id=?"));
    QSqlQuery update(m_database);
    update.prepare(QStringLiteral("UPDATE work SET video_url=? WHERE work_id=?"));
    for (auto it = pathsByWork.cbegin(); it != pathsByWork.cend(); ++it) {
        if (callbacks.stopped()) return {};
        select.bindValue(0, it.key());
        if (!select.exec() || !select.next()) {
            result.errorMessage = select.lastError().isValid() ? select.lastError().text()
                : QStringLiteral("同步视频路径时作品已变更");
            return result;
        }
        seenWorkIds.insert(it.key());
        const QString newValue = it.value().join(QLatin1Char(','));
        if (cleanPaths(select.value(0).toString()).join(QLatin1Char(',')) == newValue) continue;
        update.bindValue(0, newValue);
        update.bindValue(1, it.key());
        if (!update.exec()) {
            result.errorMessage = update.lastError().text();
            return result;
        }
        updatedWorks += qMax<qint64>(0, update.numRowsAffected());
    }

    if (callbacks.stopped()) return {};
    QString clearSql = QStringLiteral(
        "UPDATE work SET video_url=NULL WHERE video_url IS NOT NULL AND TRIM(video_url)<>''");
    if (!seenWorkIds.isEmpty()) {
        QStringList placeholders;
        for (qsizetype index = 0; index < seenWorkIds.size(); ++index)
            placeholders.append(QStringLiteral("?"));
        clearSql += QStringLiteral(" AND work_id NOT IN (%1)").arg(placeholders.join(QLatin1Char(',')));
    }
    QSqlQuery clear(m_database);
    clear.prepare(clearSql);
    int bind = 0;
    for (qint64 id : seenWorkIds) clear.bindValue(bind++, id);
    if (!clear.exec()) {
        result.errorMessage = clear.lastError().text();
        return result;
    }
    updatedWorks += qMax<qint64>(0, clear.numRowsAffected());
    if (callbacks.stopped()) return {};
    if (updatedWorks > 0) DatabaseChanges::record(m_database, WorkMetadataChanged);
    if (!transaction.commit(&result.errorMessage)) return result;
    result.updatedWorks = updatedWorks;
    result.succeeded = true;
    return result;
}

} // namespace darkeye
