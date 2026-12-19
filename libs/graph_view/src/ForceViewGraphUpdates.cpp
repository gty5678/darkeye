#include "ForceViewRhiWidget.h"
#include "graph/GraphStore.h"

#include <QSet>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <utility>

// The flags accumulate across all updates in a batch.
bool ForceViewRhiWidget::updateNodeAttributes(int index, const QString& label, float radius,
                                               const QColor& color, bool& labelsChanged,
                                               bool& radiiChanged)
{
    bool changed = false;
    if (!label.isEmpty() && m_labels[index] != label) {
        m_labels[index] = label;
        labelsChanged = true;
        changed = true;
    }
    if (std::isfinite(radius) && radius > 0.0f && m_showRadiiBase[index] != radius) {
        m_showRadiiBase[index] = radius;
        radiiChanged = true;
        changed = true;
    }
    if (color.isValid() && m_nodeColors[index] != color) {
        m_nodeColors[index] = color;
        changed = true;
    }
    return changed;
}

void ForceViewRhiWidget::appendNodeState(const QString& nodeId, float x, float y, const QString& label,
                                             float radius, const QColor& color)
{
    ++m_physicsState->nNodes;
    m_physicsState->pos.push_back(x);
    m_physicsState->pos.push_back(y);
    m_physicsState->vel.push_back(0.0f);
    m_physicsState->vel.push_back(0.0f);
    m_physicsState->mass.push_back(1.0f);
    m_physicsState->dragging.push_back(0);
    m_physicsState->dragPos.push_back(x);
    m_physicsState->dragPos.push_back(y);
    m_physicsState->syncRenderPosFromPos();

    m_ids.append(nodeId);
    m_labels.append(label.isEmpty() ? nodeId : label);
    m_showRadiiBase.append((std::isfinite(radius) && radius > 0.0f) ? radius : 7.0f);
    m_nodeColors.append(color.isValid() ? color : m_baseColor);
}

void ForceViewRhiWidget::add_node_runtime(const QString& nodeId,
                                          float x,
                                          float y,
                                          const QString& label,
                                          float radius,
                                          const QColor& color)
{
    if (!m_physicsState || nodeId.isEmpty()) {
        return;
    }
    if (m_ids.contains(nodeId)) {
        return;
    }
    stopSimThread();

    appendNodeState(nodeId, x, y, label, radius, color);
    invalidateTextLayoutForLabels();
    updateFactor();
    rebuildNeighborsFromEdges();
    rebuildSimulation();
    reheatSimulation();
}

void ForceViewRhiWidget::update_node_runtime(const QString& nodeId,
                                             const QString& label,
                                             float radius,
                                             const QColor& color)
{
    const int index = m_ids.indexOf(nodeId);
    if (!m_physicsState || index < 0) {
        return;
    }
    m_gpuDescriptionsDirty = true;

    bool labelsChanged = false;
    bool radiiChanged = false;
    updateNodeAttributes(index, label, radius, color, labelsChanged, radiiChanged);
    if (labelsChanged) {
        invalidateTextLayoutForLabels();
    }
    if (radiiChanged) {
        updateFactor();
    }
    requestCanvasUpdate();
}

void ForceViewRhiWidget::resetInteractionStateForGraphMutation()
{
    if (m_physicsState) {
        for (auto& flags : m_physicsState->dragging) flags &= ~PhysicsState::PointerDrag;
    }
    const int n = m_physicsState ? std::max(0, m_physicsState->nNodes) : 0;
    m_hoverIndex = -1;
    m_lastHoverIndex = -1;
    m_outgoingHoverIndex = -1;
    m_hoverGlobal = 0.0f;
    m_selectionGlobal = 0.0f;
    m_adjacencyGlobal = 0.0f;
    m_dimGlobal = 0.0f;
    m_feedbackAnimating = false;
    m_selectedIndex = -1;
    m_lastSelectedIndex = -1;
    m_outgoingSelectionIndex = -1;
    m_dragging = false;
    m_pressedButton = Qt::NoButton;
    m_isPanning = false;
    m_dragOffsetX = 0.0f;
    m_dragOffsetY = 0.0f;
    m_neighborMask.assign(static_cast<size_t>(n), 0);
    m_lastNeighborMask.assign(static_cast<size_t>(n), 0);
    m_selectionMask.assign(static_cast<size_t>(n), 0);
    m_lastSelectionMask.assign(static_cast<size_t>(n), 0);
    m_lastDimEdges.clear();
    m_lastHighlightEdges.clear();
    setCursor(Qt::ArrowCursor);
}

bool ForceViewRhiWidget::removeNodeInternal(int indexToRemove, bool restartAfterChange)
{
    if (!m_physicsState || indexToRemove < 0 || indexToRemove >= m_physicsState->nNodes) {
        return false;
    }
    if (m_ids[indexToRemove] == m_locatedNodeId) clearLocatedNode();
    if (restartAfterChange) {
        stopSimThread();
    }
    const int n = m_physicsState->nNodes;
    auto erasePair = [indexToRemove](std::vector<float>& values) {
        values.erase(values.begin() + 2 * indexToRemove, values.begin() + 2 * indexToRemove + 2);
    };
    erasePair(m_physicsState->pos);
    erasePair(m_physicsState->vel);
    erasePair(m_physicsState->dragPos);
    m_physicsState->mass.erase(m_physicsState->mass.begin() + indexToRemove);
    m_physicsState->dragging.erase(m_physicsState->dragging.begin() + indexToRemove);
    std::vector<int> newEdges;
    QStringList newTypes;
    newEdges.reserve(m_physicsState->edges.size());
    for (int e = 0; e < m_physicsState->edgeCount(); ++e) {
        int s = m_physicsState->edges[2 * e];
        int d = m_physicsState->edges[2 * e + 1];
        if (s == indexToRemove || d == indexToRemove) {
            continue;
        }
        if (s > indexToRemove) {
            --s;
        }
        if (d > indexToRemove) {
            --d;
        }
        newEdges.push_back(s);
        newEdges.push_back(d);
        newTypes.append(m_edgeTypes[e]);
    }
    m_physicsState->nNodes = n - 1;
    m_physicsState->edges = std::move(newEdges);
    m_edgeTypes = std::move(newTypes);
    m_physicsState->syncRenderPosFromPos();

    m_ids.removeAt(indexToRemove);
    m_labels.removeAt(indexToRemove);
    m_showRadiiBase.removeAt(indexToRemove);
    m_nodeColors.removeAt(indexToRemove);
    if (restartAfterChange) {
        invalidateTextLayoutForLabels();
        updateFactor();
        resetInteractionStateForGraphMutation();
        rebuildNeighborsFromEdges();
        rebuildSimulation();
        reheatSimulation();
    }
    return true;
}

void ForceViewRhiWidget::remove_node_runtime(const QString& nodeId)
{
    const int idx = m_ids.indexOf(nodeId);
    if (idx >= 0) {
        removeNodeInternal(idx);
    }
}

void ForceViewRhiWidget::add_edge_runtime(const QString& uNodeId, const QString& vNodeId)
{
    apply_diff_runtime({QVariantMap{{"op", "add_edge"}, {"u", uNodeId}, {"v", vNodeId}}});
}

void ForceViewRhiWidget::remove_edge_runtime(const QString& uNodeId, const QString& vNodeId)
{
    apply_diff_runtime({QVariantMap{{"op", "del_edge"}, {"u", uNodeId}, {"v", vNodeId}}});
}

void ForceViewRhiWidget::apply_diff_runtime(const QVariantList& diffList, bool preserveLayout)
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, diffList, preserveLayout]() {
            apply_diff_runtime(diffList, preserveLayout);
        }, Qt::QueuedConnection);
        return;
    }
    if (!m_physicsState || diffList.isEmpty()) {
        return;
    }

    bool stopped = false;
    auto ensureStopped = [this, &stopped]() {
        if (!stopped) {
            stopSimThread();
            stopped = true;
        }
    };
    bool changed = false;
    bool topologyChanged = false;
    bool labelsChanged = false;
    bool radiiChanged = false;
    QSet<QString> addedNodes;

    for (const QVariant& item : diffList) {
        const QVariantMap map = item.toMap();
        const QString op = map.value(QStringLiteral("op")).toString();
        if (op == QStringLiteral("add_node")) {
            const QVariantMap attr = map.value(QStringLiteral("attr")).toMap();
            const QString nodeId = map.value(QStringLiteral("id")).toString();
            if (nodeId.isEmpty() || m_ids.contains(nodeId)) {
                continue;
            }

            const float x = map.value(QStringLiteral("x"), 0.0f).toFloat();
            const float y = map.value(QStringLiteral("y"), 0.0f).toFloat();
            const float radius = attr.value(QStringLiteral("radius"), 7.0f).toFloat();
            const QColor color = attr.value(QStringLiteral("color")).value<QColor>();
            const QString label = attr.value(QStringLiteral("label")).toString();

            ensureStopped();
            appendNodeState(nodeId, x, y, label, radius, color);
            if (preserveLayout) addedNodes.insert(nodeId);
            changed = true;
            topologyChanged = true;
            labelsChanged = true;
            radiiChanged = true;
        } else if (op == QStringLiteral("del_node") || op == QStringLiteral("remove_node")) {
            const int idx = m_ids.indexOf(map.value(QStringLiteral("id")).toString());
            if (idx >= 0) {
                ensureStopped();
            }
            if (idx >= 0 && removeNodeInternal(idx, false)) {
                changed = true;
                topologyChanged = true;
                labelsChanged = true;
                radiiChanged = true;
            }
        } else if (op == QStringLiteral("update_node")) {
            const int index = m_ids.indexOf(map.value(QStringLiteral("id")).toString());
            if (index < 0) {
                continue;
            }
            const QVariantMap attr = map.value(QStringLiteral("attr")).toMap();
            const QString label = attr.value(QStringLiteral("label")).toString();
            const float radius = attr.value(QStringLiteral("radius"),
                                            m_showRadiiBase[index]).toFloat();
            const QColor color = attr.value(QStringLiteral("color")).value<QColor>();
            if (updateNodeAttributes(index, label, radius, color, labelsChanged, radiiChanged))
                changed = true;
        } else if (op == QStringLiteral("add_edge") || op == QStringLiteral("del_edge")
                   || op == QStringLiteral("remove_edge")) {
            const int u = m_ids.indexOf(map.value(QStringLiteral("u")).toString());
            const int v = m_ids.indexOf(map.value(QStringLiteral("v")).toString());
            if (u < 0 || v < 0 || u == v) {
                continue;
            }
            const QVariantMap attr = map.value(QStringLiteral("attr")).toMap();
            const QString type = attr.value(QStringLiteral("type")).toString();
            const bool add = op == QStringLiteral("add_edge");
            const bool matchAllTypes = !add && !attr.contains(QStringLiteral("type"));
            const bool directed = m_rules.isDirected(type);
            auto matches = [&](int e) {
                const int s = m_physicsState->edges[2 * e];
                const int d = m_physicsState->edges[2 * e + 1];
                return (matchAllTypes || m_edgeTypes[e] == type)
                    && ((s == u && d == v) || (!directed && s == v && d == u));
            };

            auto &edges = m_physicsState->edges;
            if (add) {
                bool exists = false;
                for (int e = 0; e < m_physicsState->edgeCount() && !exists; ++e) {
                    exists = matches(e);
                }
                if (exists) {
                    continue;
                }
                ensureStopped();
                edges.push_back(u);
                edges.push_back(v);
                m_edgeTypes.append(type);
            } else {
                int write = 0;
                for (int e = 0; e < m_physicsState->edgeCount(); ++e) {
                    if (matches(e)) {
                        ensureStopped();
                        continue;
                    }
                    if (write != e) {
                        edges[2 * write] = edges[2 * e];
                        edges[2 * write + 1] = edges[2 * e + 1];
                        m_edgeTypes[write] = m_edgeTypes[e];
                    }
                    ++write;
                }
                if (write == m_physicsState->edgeCount()) {
                    continue;
                }
                edges.resize(2 * write);
                m_edgeTypes.resize(write);
            }
            changed = true;
            topologyChanged = true;
        }
    }

    if (!changed) {
        return;
    }
    m_gpuDescriptionsDirty = true;

    if (labelsChanged) {
        invalidateTextLayoutForLabels();
        if (preserveLayout) rebuildLabelLayoutCache();
    }
    if (radiiChanged) {
        updateFactor();
    }
    if (topologyChanged) {
        resetInteractionStateForGraphMutation();
        rebuildNeighborsFromEdges();
        if (preserveLayout && !addedNodes.isEmpty()) {
            // Walk outward from the retained nodes. Each new node appears
            // near a visible neighbor, including when several hops are added.
            std::vector<int> frontier;
            frontier.reserve(m_ids.size());
            for (int i = 0; i < m_ids.size(); ++i) {
                if (!addedNodes.contains(m_ids[i])) frontier.push_back(i);
            }
            auto& positions = m_physicsState->pos;
            constexpr float goldenAngle = 2.39996323f;
            const float spacing = std::max(m_linkDistance, 20.0f);
            for (size_t i = 0; i < frontier.size(); ++i) {
                const int source = frontier[i];
                int placed = 0;
                for (int neighbor : m_neighbors[source]) {
                    if (!addedNodes.remove(m_ids[neighbor])) continue;
                    const float angle = goldenAngle * (i * 3 + placed);
                    const float distance = spacing * std::sqrt(1.0f + placed / 4.0f);
                    const float x = positions[2 * source] + distance * std::cos(angle);
                    const float y = positions[2 * source + 1] + distance * std::sin(angle);
                    positions[2 * neighbor] = x;
                    positions[2 * neighbor + 1] = y;
                    m_physicsState->setDragPos(neighbor, x, y);
                    frontier.push_back(neighbor);
                    ++placed;
                }
            }
            m_physicsState->syncRenderPosFromPos();
        }
        rebuildSimulation();
        if (preserveLayout) m_initialFitTimer.stop();
        reheatSimulation();
    } else {
        requestCanvasUpdate();
    }
}
