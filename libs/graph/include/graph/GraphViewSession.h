#pragma once

#include "graph/GraphStore.h"

#include <QHash>
#include <QSet>

namespace darkeye::graph {

enum class GraphFilterMode
{
    All,
    Empty,
    Ego,
    Neighborhood,
};

struct GraphViewNode
{
    GraphNode node;
    float radius = 7.0F;

    bool operator==(const GraphViewNode &) const = default;
};

struct GraphViewSnapshot
{
    QVector<GraphViewNode> nodes;
    QVector<GraphEdge> edges;
};

struct GraphDeltaOperation
{
    enum class Type
    {
        AddNode,
        UpdateNode,
        RemoveNode,
        AddEdge,
        RemoveEdge,
    };

    Type type;
    GraphViewNode node;
    GraphEdge edge;
};

using GraphDelta = QVector<GraphDeltaOperation>;

/**
 * Per-view filter state over a shared GraphStore.
 *
 * The session does no rendering and has no QObject dependency. A future Qt/Python
 * bridge can own one session per ForceViewRhiWidget and pass its snapshots or
 * deltas to the rendering library without rebuilding NetworkX subgraphs.
 */
class GraphViewSession
{
public:
    explicit GraphViewSession(const GraphStore &store);

    void setFilterMode(GraphFilterMode mode);
    void setEgoCenter(QString nodeId);
    void setEgoRadius(int radius);
    bool setSeeds(QSet<QString> ids, QString seedGroup, QString neighborGroup);
    void setExpandedNodes(QSet<QString> nodeIds);
    [[nodiscard]] const QSet<QString> &expandedNodes() const { return m_expandedNodes; }
    [[nodiscard]] GraphFilterMode filterMode() const noexcept;

    [[nodiscard]] GraphViewSnapshot snapshot() const;
    [[nodiscard]] GraphViewSnapshot reload();
    [[nodiscard]] GraphDelta refresh();

private:
    [[nodiscard]] QSet<int> filteredNodeIndexes() const;
    using EdgeKey = QPair<QPair<QString, QString>, QString>;
    [[nodiscard]] EdgeKey edgeKey(const GraphEdge &edge) const;
    [[nodiscard]] static QHash<QString, GraphViewNode>
    nodeMap(const GraphViewSnapshot &snapshot);
    [[nodiscard]] QHash<EdgeKey, GraphEdge>
    edgeMap(const GraphViewSnapshot &snapshot) const;

    const GraphStore &m_store;
    GraphFilterMode m_filterMode = GraphFilterMode::All;
    QString m_egoCenterId;
    int m_egoRadius = 1;
    QSet<QString> m_seeds;
    QString m_seedGroup;
    QString m_neighborGroup;
    QSet<QString> m_expandedNodes;
    bool m_loaded = false;
    GraphViewSnapshot m_previous;
};

} // namespace darkeye::graph
