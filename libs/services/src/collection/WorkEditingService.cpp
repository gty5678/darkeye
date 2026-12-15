#include "services/collection/WorkEditingService.h"
#include "services/media/WorkCoverStorage.h"
#include "database/ResourceJournal.h"
#include "database/SqliteConnection.h"
#include "database/Transaction.h"
#include "database/repositories/WorkRepository.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>
#include <QRegularExpression>

namespace darkeye {
namespace {

bool generatedCover(const QString &name)
{
    // Both the older hyphenated UUID and Qt's compact Id128 form are in existing libraries.
    static const QRegularExpression pattern(QStringLiteral(
        "^(?:cover-)?(?:[0-9a-f]{32}|[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12})[.]jpg$"),
        QRegularExpression::CaseInsensitiveOption);
    return pattern.match(name).hasMatch();
}

void cleanFile(const WorkEditRequest &request, QSqlDatabase database, const QString &name,
               const QString &directory, QStringList &warnings)
{
    if (name.isEmpty()) return;
    const QFileInfo target(QDir(directory).filePath(name));
    if (!target.exists() && !target.isSymLink()) return;
    if (name != QFileInfo(name).fileName() || !isManagedImagePath(directory, target.absoluteFilePath())) {
        warnings.append(QStringLiteral("保留库藏目录外或链接资源：%1").arg(name));
        return;
    }

    // Serialize the reference check and unlink against other SQLite writers.
    Transaction lock(database, Transaction::Mode::Immediate);
    QString error;
    if (!lock.isActive(&error)) {
        warnings.append(error);
        return;
    }
    const auto referenced = WorkRepository(database).referencesImageFile(
        target.absoluteFilePath(), request.coverDirectory, request.fanartDirectory, 0, &error);
    if (!referenced) warnings.append(error);
    else if (!*referenced && !QFile::remove(target.absoluteFilePath()))
        warnings.append(QStringLiteral("无法删除图片：%1").arg(target.absoluteFilePath()));
}

bool persistEdit(const WorkEditRequest &r, WorkRepository &repository, WorkEditResult &result,
                 QStringList &createdCovers, QStringList &createdFanart)
{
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
    if (!import(r.originalCover, work.serialNumber.toUpper(), work.imageUrl)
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
    } else if (!repository.updateComplete(work, r.actressIds, r.actorIds, r.tagIds, &error,
                   r.expectedSerial, r.privateDatabasePath,
                   r.sourcesEdited ? std::optional(r.coverSources) : std::nullopt,
                   r.fanart ? &r.work.fanartJson : nullptr, !r.fanart,
                   r.alternateCover ? &r.work.image2Url : nullptr, r.pendingSources, r.prioritySource,
                   !r.originalCover, r.originalCover ? &r.work.imageUrl : nullptr)) {
        return false;
    }
    if (const auto saved = repository.findById(work.id, &error)) {
        work = *saved;
    } else {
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
    WorkRepository repository(connection.database());
    QStringList createdCovers, createdFanart;
    result.committed = persistEdit(request, repository, result, createdCovers, createdFanart);
    QStringList coverCandidates, fanartCandidates;
    if (result.committed) {
        // Original images may have been supplied as unmanaged library files.
        // Keep them for the read-only consistency scan when provenance is unknown.
        if (request.originalCover && generatedCover(request.work.imageUrl))
            coverCandidates.append(request.work.imageUrl);
        if (request.alternateCover && generatedCover(request.work.image2Url))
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
        cleanFile(request, connection.database(), name, request.coverDirectory, result.warnings);
    for (const auto &name : fanartCandidates)
        cleanFile(request, connection.database(), name, request.fanartDirectory, result.warnings);
    return result;
}
} // namespace darkeye
