#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QVector>

#include <optional>
#include <utility>

namespace darkeye::graph {

struct GraphNode
{
    QString id;
    QString label;
    QString group;

    bool operator==(const GraphNode &) const = default;
};

struct GraphEdge
{
    QString sourceId;
    QString targetId;
    QString type;

    bool operator==(const GraphEdge &) const = default;
};

// Optional conventions for typed edges and one-hop membership hubs.
struct GraphRules
{
    QString directedType;
    QString membershipType;
    QString hubPrefix;
    int cliqueLimit = 0;

    bool isDirected(const QString &type) const { return !type.isEmpty() && type == directedType; }
    bool isHub(const QString &id) const { return !hubPrefix.isEmpty() && id.startsWith(hubPrefix); }
};

class GraphStore
{
public:
    GraphStore() = default;
    explicit GraphStore(GraphRules rules) : m_rules(std::move(rules)) {}
    const GraphRules &rules() const { return m_rules; }
    void replace(const QVector<GraphNode> &nodes, const QVector<GraphEdge> &edges);

    bool upsertNode(GraphNode node);
    bool removeNode(const QString &nodeId);
    bool upsertEdge(GraphEdge edge);
    bool removeEdge(const QString &sourceId, const QString &targetId);
    bool removeEdge(const GraphEdge &edge);

    [[nodiscard]] bool containsNode(const QString &nodeId) const;
    [[nodiscard]] QVector<GraphNode> nodes() const;
    [[nodiscard]] QVector<GraphEdge> edges() const;
    [[nodiscard]] QVector<int> activeNodeIndexes() const;
    // Physical adjacency is used for direct, typed relationships and rendering.
    [[nodiscard]] QVector<int> neighbors(int nodeIndex) const;
    [[nodiscard]] int neighborCount(int nodeIndex) const;
    // Share expandedHubs across one traversal to enumerate each hub at most once.
    [[nodiscard]] QVector<int> logicalNeighbors(int nodeIndex, QSet<int> &expandedHubs) const;
    [[nodiscard]] QVector<GraphEdge> incidentEdges(int nodeIndex) const;
    [[nodiscard]] const GraphNode *nodeAt(int nodeIndex) const;
    [[nodiscard]] std::optional<int> indexOf(const QString &nodeId) const;

private:
    struct NodeRecord
    {
        GraphNode node;
        bool active = true;
    };

    struct EdgeRecord
    {
        int source = -1;
        int target = -1;
        QString type;
    };

    [[nodiscard]] static quint64 edgeKey(int first, int second);

    GraphRules m_rules;
    QVector<NodeRecord> m_nodes;
    QHash<QString, int> m_indexById;
    QHash<quint64, QVector<EdgeRecord>> m_edges;
    QVector<QSet<int>> m_adjacency;
};

} // namespace darkeye::graph
