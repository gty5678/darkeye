#include "services/collection/WorkEditingService.h"
#include "services/media/WorkCoverStorage.h"
#include "../media/ManagedImages_p.h"
#include "database/SqliteConnection.h"
#include "database/repositories/WorkRepository.h"

#include "database/Transaction.h"
#include <QDir>
#include <QSqlQuery>
#include <QSqlError>
#include <QFileInfo>
#include <QUuid>

namespace darkeye {
namespace {

bool persistEdit(const WorkEditRequest &r, QSqlDatabase database, WorkEditResult &result,
                 QStringList &createdCovers, QStringList &createdFanart)
{
    WorkRepository repository(database);
    auto &work = result.work;
    auto &error = result.error;
    if (r.fanart) {
        QList<FanartEntry> entries;
        if (!fanart::finalize(r.fanartDirectory, work.serialNumber, *r.fanart, r.stagedJpegs,
                              &entries, &createdFanart, &error))
            return false;
        fanart::sortNumberedEntries(work.serialNumber, entries);
        work.fanartJson = fanart::toJson(entries);
    }
    const auto import = [&](const std::optional<QString> &source, const QString &name, QString &path) {
        if (!source) return true;
        if (!importJpeg(r.coverDirectory, *source, name, QStringLiteral("封面"), &path, &error, true))
            return false;
        if (!path.isEmpty()) createdCovers.append(path);
        return true;
    };
    const QString preferred = work.serialNumber.toUpper() + QStringLiteral(".jpg");
    const bool replace = work.id > 0 && r.originalCover && !r.originalCover->isEmpty()
        && work.imageUrl == preferred && (r.expectedSerial.isEmpty() || r.expectedSerial == work.serialNumber)
        && QFileInfo::exists(QDir(r.coverDirectory).filePath(preferred));
    if ((!replace && !import(r.originalCover, work.serialNumber.toUpper(), work.imageUrl))
        || !import(r.alternateCover, QStringLiteral("cover-") + QUuid::createUuid().toString(QUuid::Id128),
                   work.image2Url))
        return false;

    result.coverSources = r.coverSources + r.pendingSources;
    result.coverSources.removeDuplicates();
    if (!r.prioritySource.isEmpty()) {
        result.coverSources.removeAll(r.prioritySource);
        result.coverSources.prepend(r.prioritySource);
    }
    if (work.id <= 0) {
        const auto id = repository.insertComplete(work, r.actressIds, r.actorIds, r.tagIds,
                                                  &error, result.coverSources);
        if (!id) return false;
        work.id = *id;
    } else {
        WorkRepository::Update update{.work = work, .actressIds = r.actressIds, .actorIds = r.actorIds, .tagIds = r.tagIds};
        update.expectedSerial = r.expectedSerial;
        update.original = r.original;
        update.originalRelations = r.originalRelations;
        update.expectedCoverSourceUrls = r.expectedCoverSourceUrls;
        update.privateDatabasePath = r.privateDatabasePath;
        if (r.sourcesEdited) update.coverSourceUrls = r.coverSources;
        update.additionalCoverSourceUrls = r.pendingSources;
        update.priorityCoverSourceUrl = r.prioritySource;
        if (r.fanart) {
            update.fanart = work.fanartJson;
            update.expectedFanart = r.work.fanartJson;
        }
        if (r.originalCover) {
            update.originalCover = work.imageUrl;
            update.expectedOriginalCover = r.work.imageUrl;
        }
        if (r.alternateCover)
            update.alternateCover = WorkRepository::Update::AlternateCover{r.work.image2Url, work.image2Url};
        if (replace) {
            Transaction tx(database, Transaction::Mode::Immediate);
            if (!tx.isActive(&error) || !repository.updateComplete(update, &error)) return false;
            // A pending download cannot detect a manual edit by comparing unchanged filenames.
            QSqlQuery cancel(database);
            cancel.prepare("UPDATE crawl_receipt SET cover_pending=0 WHERE work_id=? AND cover_pending=1");
            cancel.addBindValue(work.id);
            if (!cancel.exec()) {
                error = cancel.lastError().text();
                return false;
            }
            if (!media::replaceOriginalCover(database, tx, work.id, r.coverDirectory, preferred,
                                             *r.originalCover, &error)) return false;
        } else if (!repository.updateComplete(update, &error)) return false;
    }
    if (const auto saved = repository.findDetailsById(work.id, &error)) {
        work = saved->work;
        result.relations = saved->relations();
        result.coverSources = saved->coverSourceUrls;
    } else {
        result.relations = {r.actressIds, r.actorIds, r.tagIds};
        result.warnings.append(error);
        error.clear();
    }
    return true;
}
} // namespace

WorkEditResult saveWorkEdit(const WorkEditRequest &request)
{
    WorkEditResult result;
    result.work = request.work;
    SqliteConnection connection;
    if (!connection.open(request.databasePath, false, &result.error)) return result;
    return saveWorkEdit(connection.database(), request);
}

WorkEditResult saveWorkEdit(QSqlDatabase database, const WorkEditRequest &request)
{
    WorkEditResult result;
    result.work = request.work;
    QStringList createdCovers, createdFanart;
    result.committed = persistEdit(request, database, result, createdCovers, createdFanart);
    QStringList coverCandidates, fanartCandidates;
    if (result.committed) {
        // Original images may have been supplied as unmanaged library files.
        // Keep them for the read-only consistency scan when provenance is unknown.
        if (request.originalCover && request.work.imageUrl != result.work.imageUrl)
            coverCandidates.append(request.work.imageUrl);
        if (request.alternateCover)
            coverCandidates.append(request.work.image2Url);
        QList<FanartEntry> oldEntries, savedEntries;
        if (request.fanart && fanart::parseJson(request.work.fanartJson, &oldEntries)
            && fanart::parseJson(result.work.fanartJson, &savedEntries)) {
            QSet<QString> retained;
            for (const auto &entry : savedEntries) retained.insert(entry.file);
            for (const auto &entry : oldEntries)
                if (!retained.contains(entry.file)) fanartCandidates.append(entry.file);
        }
    } else {
        coverCandidates = createdCovers;
        for (const auto &path : createdFanart) fanartCandidates.append(QFileInfo(path).fileName());
    }
    coverCandidates.removeDuplicates();
    fanartCandidates.removeDuplicates();
    for (const auto &name : coverCandidates)
        media::cleanImage(database, name, request.coverDirectory, request.fanartDirectory,
                          media::ImageRoot::Cover, result.warnings);
    for (const auto &name : fanartCandidates)
        media::cleanImage(database, name, request.coverDirectory, request.fanartDirectory,
                          media::ImageRoot::Fanart, result.warnings);
    return result;
}
} // namespace darkeye
