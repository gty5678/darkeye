#pragma once

#include <QSet>
#include <QString>

namespace darkeye::graph {

inline QString seriesCenterId(qint64 seriesId)
{
    return QStringLiteral("series:%1").arg(seriesId);
}

inline bool isSeriesCenter(const QString &nodeId)
{
    return nodeId.startsWith(QStringLiteral("series:"));
}

// A membership hop through a series center costs one step between works.
// Expand each center once per traversal to avoid reconstructing the clique.
template <typename Adjacent, typename IsSeries, typename Visit>
void visitLogicalNeighbors(int index, const Adjacent &adjacent, const IsSeries &isSeries,
                           QSet<int> &expandedSeries, const Visit &visit)
{
    if (isSeries(index)) expandedSeries.insert(index);
    for (int neighbor : adjacent(index)) {
        if (!isSeries(neighbor)) {
            visit(neighbor);
        } else if (!expandedSeries.contains(neighbor)) {
            expandedSeries.insert(neighbor);
            for (int member : adjacent(neighbor)) {
                if (member != index) visit(member);
            }
        }
    }
}

} // namespace darkeye::graph
