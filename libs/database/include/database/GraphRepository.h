#pragma once

#include "graph/GraphStore.h"

#include <QSqlDatabase>

namespace darkeye::graph {

inline QString seriesCenterId(qint64 seriesId)
{
    return QStringLiteral("series:%1").arg(seriesId);
}

inline bool isSeriesCenter(const QString &nodeId)
{
    return nodeId.startsWith(QStringLiteral("series:"));
}

inline GraphRules projectionRules()
{
    return {QStringLiteral("reference"), QStringLiteral("series"), QStringLiteral("series:"), 4};
}

/** Loads the relationship graph from Darkeye's public and private databases. */
class GraphRepository final
{
public:
    GraphRepository(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase = {});

    bool load(GraphStore &store, QString *errorMessage = nullptr) const;
    // Private worker data. Apply only after all reads in the batch succeed.
    struct WorkPatch {
        QString sourceId;
        QVector<GraphNode> nodes;
        QVector<GraphEdge> edges;
        void apply(GraphStore &store) const;
    };
    bool readWork(WorkPatch &patch, qint64 workId, QString *errorMessage) const;
    /** Synchronize one work and its derived relationship edges without rebuilding the graph. */
    bool syncWork(GraphStore &store, qint64 workId, QString *errorMessage = nullptr) const;
    [[nodiscard]] QSet<QString> favoriteWorkNodeIds(QString *errorMessage = nullptr) const;
    /** Return the database image filename for an actress/work graph node. */
    [[nodiscard]] QString imagePathForNode(const QString &nodeId, const QString &coverDirectory = {}) const;

private:
    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
};

} // namespace darkeye::graph
