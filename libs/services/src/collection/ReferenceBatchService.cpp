#include "services/collection/ReferenceBatchService.h"
#include "database/Transaction.h"

namespace darkeye
{
bool ReferenceBatchService::saveReferences(ReferenceKind kind, const QSet<qint64> &removed,
                                           const QList<ReferenceRecord> &edits, QString *error)
{
    Transaction transaction(m_database);
    if (!transaction.isActive(error)) return false;
    ReferenceRepository references(m_database);
    for (qint64 id : removed)
        if (!references.remove(kind, id, error)) return false;
    for (const auto &record : edits) {
        if (record.kind != kind) {
            if (error) *error = QStringLiteral("分类类型不匹配");
            return false;
        }
        if (record.id == 0 ? !references.create(record, error) : !references.update(record, error))
            return false;
    }
    return transaction.commit(error);
}

bool ReferenceBatchService::saveMakerPrefixes(const QSet<qint64> &removed,
                                              const QList<MakerPrefixRecord> &edits, QString *error)
{
    Transaction transaction(m_database);
    if (!transaction.isActive(error)) return false;
    ReferenceRepository references(m_database);
    for (qint64 id : removed)
        if (!references.removeMakerPrefix(id, error)) return false;
    for (const auto &record : edits) {
        if (record.id == 0 ? !references.createMakerPrefix(record.prefix, record.makerId, error)
                           : !references.updateMakerPrefix(record, error))
            return false;
    }
    return transaction.commit(error);
}
} // namespace darkeye
