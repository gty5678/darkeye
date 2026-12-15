#pragma once

#include "database/repositories/ReferenceRepository.h"
#include <QSet>

namespace darkeye
{
class ReferenceBatchService final
{
public:
    explicit ReferenceBatchService(QSqlDatabase database) : m_database(database) {}

    bool saveReferences(ReferenceKind kind, const QSet<qint64> &removed,
                        const QList<ReferenceRecord> &edits, QString *error);
    bool saveMakerPrefixes(const QSet<qint64> &removed, const QList<MakerPrefixRecord> &edits, QString *error);

private:
    QSqlDatabase m_database;
};
} // namespace darkeye
