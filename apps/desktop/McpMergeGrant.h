#pragma once

#include "database/repositories/TagMergeService.h"
#include <QDeadlineTimer>

namespace darkeye
{
// In-memory only. A grant is restricted to one category in one GUI session.
struct McpMergeGrant final
{
    QString session;
    QString fileStamp;
    qint64 category = 0;
    QDeadlineTimer deadline;
    int sourcesLeft = 100;
    int rowsLeft = 10000;

    bool permits(const TagMergePlan &plan, const QString &currentSession,
                 const QString &currentStamp) const
    {
        if (session.isEmpty() || session != currentSession || fileStamp != currentStamp
            || category <= 0 || deadline.hasExpired() || plan.hasWarnings || !plan.warnings.isEmpty()
            || plan.sources.isEmpty() || plan.targets.isEmpty() || plan.sources.size() > 30
            || plan.sources.size() > sourcesLeft || plan.sourceRelationRows > 2000
            || plan.sourceRelationRows > rowsLeft)
            return false;
        for (const auto &source : plan.sources)
            if (source.typeId != category || source.typeName.isEmpty()
                || source.relation != "equivalent" || source.detailDiff)
                return false;
        for (const auto &target : plan.targets)
            if (target.typeId != category || target.typeName.isEmpty())
                return false;
        return true;
    }
};
}
