#pragma once

#include "domain/Work.h"
#include "services/media/FanartFiles.h"
#include <optional>

namespace darkeye {

struct WorkEditRequest {
    Work work;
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
    QStringList coverSources;
    QString error;
    QStringList warnings;
};

WorkEditResult saveWorkEdit(const WorkEditRequest &request);

} // namespace darkeye
