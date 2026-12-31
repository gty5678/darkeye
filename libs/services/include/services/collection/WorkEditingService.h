#pragma once

#include "domain/Work.h"
#include "services/media/FanartFiles.h"
#include <QSqlDatabase>
#include <optional>

namespace darkeye {

struct WorkEditRequest {
    Work work;
    std::optional<Work> original;
    std::optional<WorkRelations> originalRelations;
    std::optional<QStringList> expectedCoverSourceUrls;
    QString expectedSerial;
    QString databasePath, privateDatabasePath, coverDirectory, fanartDirectory;
    QList<qint64> actressIds, actorIds, tagIds;
    // nullopt keeps the resource, an empty value clears it.
    std::optional<QString> originalCover, alternateCover;
    std::optional<QList<FanartEntry>> fanart;
    QSet<QString> stagedJpegs;
    QStringList coverSources, pendingSources;
    bool sourcesEdited = false;
    QString prioritySource;
};

struct WorkEditResult {
    bool committed = false;
    Work work;
    WorkRelations relations;
    QStringList coverSources;
    QString error;
    QStringList warnings;
};

WorkEditResult saveWorkEdit(const WorkEditRequest &request);
WorkEditResult saveWorkEdit(QSqlDatabase database, const WorkEditRequest &request);

} // namespace darkeye
