#include "graph/GraphViewSession.h"
#include "graph/SeriesRelations.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace darkeye::graph {

GraphViewSession::GraphViewSession(const GraphStore &store)
    : m_store(store)
{
}

void GraphViewSession::setFilterMode(GraphFilterMode mode)
{
    m_filterMode = mode;
}

void GraphViewSession::setEgoCenter(QString nodeId)
{
    m_egoCenterId = std::move(nodeId);
}

void GraphViewSession::setEgoRadius(int radius)
{
    m_egoRadius = std::max(0, radius);
}

void GraphViewSession::setFavoriteWorkIds(QSet<QString> workIds)
{
    m_favoriteWorkIds = std::move(workIds);
}

bool GraphViewSession::setFilteredWorkIds(QSet<QString> workIds)
{
    if (m_filteredWorkIds == workIds) return false;
    m_filteredWorkIds = std::move(workIds);
    return true;
}

bool GraphViewSession::setFilteredActressIds(QSet<QString> actressIds)
{
    if (m_filteredActressIds == actressIds) return false;
    m_filteredActressIds = std::move(actressIds);
    return true;
}

void GraphViewSession::setExpandedNodes(QSet<QString> nodeIds)
{
    m_expandedNodes = std::move(nodeIds);
}

GraphFilterMode GraphViewSession::filterMode() const noexcept
{
    return m_filterMode;
}

QSet<int> GraphViewSession::filteredNodeIndexes() const
{
    if (m_filterMode == GraphFilterMode::Empty) {
        return {};
    }
    if (m_filterMode == GraphFilterMode::All) {
        const QVector<int> activeIndexes = m_store.activeNodeIndexes();
        return QSet<int>(activeIndexes.cbegin(), activeIndexes.cend());
    }
    const bool filterActresses = m_filterMode == GraphFilterMode::FilteredActresses;
    if (filterActresses || m_filterMode == GraphFilterMode::FavoriteWorks
        || m_filterMode == GraphFilterMode::FilteredWorks) {
        const auto &ids = filterActresses ? m_filteredActressIds
            : (m_filterMode == GraphFilterMode::FavoriteWorks ? m_favoriteWorkIds : m_filteredWorkIds);
        const QString seedGroup = filterActresses ? QStringLiteral("actress") : QStringLiteral("work");
        const QString neighborGroup = filterActresses ? QStringLiteral("work") : QStringLiteral("actress");
        const QChar seedPrefix = filterActresses ? u'a' : u'w';
        const QChar neighborPrefix = filterActresses ? u'w' : u'a';
        QSet<int> result;
        for (const QString &id : ids) {
            const auto index = m_store.indexOf(id);
            const GraphNode *node = index.has_value() ? m_store.nodeAt(*index) : nullptr;
            if (node == nullptr || (node->group != seedGroup && !node->id.startsWith(seedPrefix))) {
                continue;
            }
            result.insert(*index);
            for (const int neighbor : m_store.neighbors(*index)) {
                const GraphNode *neighborNode = m_store.nodeAt(neighbor);
                if (neighborNode != nullptr
                    && (neighborNode->group == neighborGroup
                        || neighborNode->id.startsWith(neighborPrefix))) {
                    result.insert(neighbor);
                }
            }
        }
        return result;
    }

    const auto center = m_store.indexOf(m_egoCenterId);
    if (!center.has_value() || m_store.nodeAt(*center) == nullptr) {
        return {};
    }
    QSet<int> result{*center};
    std::queue<std::pair<int, int>> pending;
    pending.emplace(*center, 0);
    QSet<int> expandedSeries;
    while (!pending.empty()) {
        const auto [index, depth] = pending.front();
        pending.pop();
        if (depth >= m_egoRadius) {
            continue;
        }
        for (const int neighbor : m_store.logicalNeighbors(index, expandedSeries)) {
            if (!result.contains(neighbor)) {
                result.insert(neighbor);
                pending.emplace(neighbor, depth + 1);
            }
        }
    }
    return result;
}

GraphViewSnapshot GraphViewSession::snapshot() const
{
    QSet<int> visible = filteredNodeIndexes();
    QSet<int> expandedSeries;
    for (const QString &nodeId : m_expandedNodes) {
        const auto index = m_store.indexOf(nodeId);
        if (!index) continue;
        visible.insert(*index);
        for (const int neighbor : m_store.logicalNeighbors(*index, expandedSeries)) {
            visible.insert(neighbor);
        }
    }

    if (visible.isEmpty()) return {};

    constexpr int maxDirectSeriesSize = 4;
    const auto edges = m_store.edges();
    QHash<int, QVector<QString>> visibleSeriesMembers;
    for (const auto &edge : edges) {
        if (edge.type != QStringLiteral("series")) continue;
        const bool sourceIsCenter = isSeriesCenter(edge.sourceId);
        const QString &center = sourceIsCenter ? edge.sourceId : edge.targetId;
        if (!isSeriesCenter(center)) continue;
        const QString &member = sourceIsCenter ? edge.targetId : edge.sourceId;
        if (visible.contains(*m_store.indexOf(member))) {
            visibleSeriesMembers[*m_store.indexOf(center)].append(member);
        }
    }

    // The full membership determines the representation even in filtered views.
    visible.removeIf([this, &visibleSeriesMembers](int index) {
        const auto &id = m_store.nodeAt(index)->id;
        if (!isSeriesCenter(id)) return false;
        if (m_store.neighborCount(index) <= maxDirectSeriesSize) return true;
        return visibleSeriesMembers.value(index).size() < 2
            && (m_filterMode != GraphFilterMode::Ego || id != m_egoCenterId);
    });
    QVector<GraphEdge> visibleEdges;
    for (auto it = visibleSeriesMembers.begin(); it != visibleSeriesMembers.end(); ++it) {
        auto &members = it.value();
        if (members.size() < 2) continue;
        if (m_store.neighborCount(it.key()) > maxDirectSeriesSize) {
            visible.insert(it.key());
            continue;
        }
        std::sort(members.begin(), members.end());
        for (qsizetype first = 0; first < members.size(); ++first) {
            for (qsizetype second = first + 1; second < members.size(); ++second) {
                visibleEdges.append({members[first], members[second], QStringLiteral("series")});
            }
        }
    }

    if (visible.isEmpty()) {
        return {};
    }
    QVector<int> orderedIndexes = visible.values();
    std::sort(orderedIndexes.begin(), orderedIndexes.end(), [this](int left, int right) {
        return m_store.nodeAt(left)->id < m_store.nodeAt(right)->id;
    });

    QHash<int, int> degrees;
    for (const GraphEdge &edge : edges) {
        const auto source = m_store.indexOf(edge.sourceId);
        const auto target = m_store.indexOf(edge.targetId);
        if (!source.has_value() || !target.has_value()) {
            continue;
        }
        const bool sourceVisible = visible.contains(*source);
        const bool targetVisible = visible.contains(*target);
        if (sourceVisible) {
            degrees[*source] += edge.type == QStringLiteral("series") && isSeriesCenter(edge.targetId)
                ? m_store.neighborCount(*target) - 1 : 1;
        }
        if (targetVisible) {
            degrees[*target] += edge.type == QStringLiteral("series") && isSeriesCenter(edge.sourceId)
                ? m_store.neighborCount(*source) - 1 : 1;
        }
        if (sourceVisible && targetVisible) {
            visibleEdges.append(edge);
        }
    }
    std::sort(visibleEdges.begin(), visibleEdges.end(), [](const GraphEdge &left,
                                                            const GraphEdge &right) {
        return edgeKey(left) < edgeKey(right);
    });

    GraphViewSnapshot result;
    result.edges = std::move(visibleEdges);
    result.nodes.reserve(orderedIndexes.size());
    // A fixed scale keeps radii stable across filters and unrelated topology changes.
    constexpr int saturationDegree = 100;
    const float maxLogDegree = std::log1p(static_cast<float>(saturationDegree));
    for (const int index : orderedIndexes) {
        const int degree = std::min(degrees.value(index, 0), saturationDegree);
        const float radius = 4.0F + 6.0F * std::log1p(static_cast<float>(degree)) / maxLogDegree;
        result.nodes.append({*m_store.nodeAt(index), radius});
    }
    return result;
}

GraphViewSnapshot GraphViewSession::reload()
{
    m_previous = snapshot();
    m_loaded = true;
    return m_previous;
}

GraphDelta GraphViewSession::refresh()
{
    const GraphViewSnapshot current = snapshot();
    if (!m_loaded) {
        m_previous = {};
        m_loaded = true;
    }

    const auto previousNodes = nodeMap(m_previous);
    const auto currentNodes = nodeMap(current);
    const auto previousEdges = edgeMap(m_previous);
    const auto currentEdges = edgeMap(current);
    GraphDelta delta;

    for (auto it = previousEdges.cbegin(); it != previousEdges.cend(); ++it) {
        if (!currentEdges.contains(it.key())) {
            delta.append({GraphDeltaOperation::Type::RemoveEdge, {}, it.value()});
        }
    }
    for (auto it = previousNodes.cbegin(); it != previousNodes.cend(); ++it) {
        if (!currentNodes.contains(it.key())) {
            delta.append({GraphDeltaOperation::Type::RemoveNode, it.value(), {}});
        }
    }
    for (auto it = currentNodes.cbegin(); it != currentNodes.cend(); ++it) {
        const auto previous = previousNodes.constFind(it.key());
        if (previous == previousNodes.cend()) {
            delta.append({GraphDeltaOperation::Type::AddNode, it.value(), {}});
        } else if (previous.value() != it.value()) {
            delta.append({GraphDeltaOperation::Type::UpdateNode, it.value(), {}});
        }
    }
    for (auto it = currentEdges.cbegin(); it != currentEdges.cend(); ++it) {
        const auto previous = previousEdges.constFind(it.key());
        if (previous == previousEdges.cend()) {
            delta.append({GraphDeltaOperation::Type::AddEdge, {}, it.value()});
        }
    }

    m_previous = current;
    return delta;
}

GraphViewSession::EdgeKey GraphViewSession::edgeKey(const GraphEdge &edge)
{
    if (!GraphEdge::isDirected(edge.type) && edge.targetId < edge.sourceId) {
        return {{edge.targetId, edge.sourceId}, edge.type};
    }
    return {{edge.sourceId, edge.targetId}, edge.type};
}

QHash<QString, GraphViewNode>
GraphViewSession::nodeMap(const GraphViewSnapshot &snapshot)
{
    QHash<QString, GraphViewNode> result;
    for (const GraphViewNode &node : snapshot.nodes) {
        result.insert(node.node.id, node);
    }
    return result;
}

QHash<GraphViewSession::EdgeKey, GraphEdge>
GraphViewSession::edgeMap(const GraphViewSnapshot &snapshot)
{
    QHash<GraphViewSession::EdgeKey, GraphEdge> result;
    for (const GraphEdge &edge : snapshot.edges) {
        result.insert(edgeKey(edge), edge);
    }
    return result;
}

} // namespace darkeye::graph
