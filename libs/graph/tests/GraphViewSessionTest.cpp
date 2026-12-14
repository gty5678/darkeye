#include "graph/GraphStore.h"
#include "graph/GraphViewSession.h"
#include <QCoreApplication>
#include <iostream>

using darkeye::graph::GraphDeltaOperation;
using darkeye::graph::GraphEdge;
using darkeye::graph::GraphFilterMode;
using darkeye::graph::GraphNode;
using darkeye::graph::GraphStore;
using darkeye::graph::GraphViewSession;

namespace {

bool hasNode(const darkeye::graph::GraphViewSnapshot &snapshot, const QString &id)
{
    for (const auto &node : snapshot.nodes) {
        if (node.node.id == id) {
            return true;
        }
    }
    return false;
}

bool testRemovedExpansion()
{
    GraphStore store;
    store.upsertNode({"x", "X", {}});
    GraphViewSession view(store);
    view.setExpandedNodes({"x"});
    (void)view.reload();
    store.removeNode("x");
    const auto delta = view.refresh();
    return delta.size() == 1 && delta.front().type == GraphDeltaOperation::Type::RemoveNode;
}

bool testFiltersAndInducedEdges()
{
    GraphStore store({"reference", "series", "hub:", 4});
    store.replace({{"a1", "Actor", "actress"},
                   {"w1", "Work 1", "work"},
                   {"w2", "Work 2", "work"},
                   {"w3", "Work 3", "work"}},
                  {{"a1", "w1", "cast"},
                   {"w1", "w2", "reference"},
                   {"w2", "w3", "series"}});

    GraphViewSession session(store);
    const auto all = session.snapshot();
    session.setFilterMode(GraphFilterMode::Ego);
    session.setEgoCenter("w1");
    session.setEgoRadius(1);
    const auto ego = session.snapshot();
    if (ego.nodes.size() != 3 || ego.edges.size() != 2 || !hasNode(ego, "a1")
        || !hasNode(ego, "w2") || hasNode(ego, "w3")) {
        std::cerr << "ego filtering did not produce the expected induced graph\n";
        return false;
    }

    session.setEgoRadius(0);
    const auto egoCenterOnly = session.snapshot();
    if (egoCenterOnly.nodes.size() != 1 || egoCenterOnly.edges.size() != 0
        || !hasNode(egoCenterOnly, "w1")) {
        std::cerr << "zero-radius ego filtering must retain only its center node\n";
        return false;
    }
    if (egoCenterOnly.nodes.front().radius != all.nodes[1].radius
        || ego.nodes[2].radius != all.nodes[2].radius
        || all.nodes[1].radius <= all.nodes[0].radius) {
        std::cerr << "radii must reflect full-graph degrees regardless of the visible edges\n";
        return false;
    }

    session.setFilterMode(GraphFilterMode::Neighborhood);
    session.setSeeds(QSet<QString>{"w1"}, "work", "actress");
    const auto favorite = session.snapshot();
    if (favorite.nodes.size() != 2 || favorite.edges.size() != 1
        || !hasNode(favorite, "a1") || hasNode(favorite, "w2")) {
        std::cerr << "favorite filtering did not retain only favorite works and actresses\n";
        return false;
    }
    return true;
}

bool testSeriesPreservesBusinessDepth()
{
    const QString center = QStringLiteral("hub:2");
    GraphStore store({"reference", "series", "hub:", 4});
    store.replace({{center, "Series", "series"}, {"a1", "Actor", "actress"},
                   {"w1", "Work 1", "work"}, {"w2", "Work 2", "work"},
                   {"w3", "Work 3", "work"}, {"w4", "Work 4", "work"},
                   {"w5", "Work 5", "work"}, {"w6", "Work 6", "work"}},
                  {{"w1", center, "series"}, {"w2", center, "series"}, {"w3", center, "series"},
                   {"w5", center, "series"}, {"w6", center, "series"},
                   {"w2", "a1", "cast"}, {"w3", "w4", "reference"}});
    GraphViewSession session(store);
    const auto all = session.snapshot();

    session.setFilterMode(GraphFilterMode::Ego);
    session.setEgoCenter("w1");
    session.setEgoRadius(1);
    const auto first = session.snapshot();
    if (first.nodes.size() != 6 || first.edges.size() != 5 || !hasNode(first, center)
        || !hasNode(first, "w2") || !hasNode(first, "w3")) {
        std::cerr << "series peers must appear at business depth one with a shared center\n";
        return false;
    }
    session.setEgoRadius(2);
    if (session.snapshot().nodes != all.nodes || session.snapshot().edges != all.edges) {
        std::cerr << "relations of series peers must appear at business depth two\n";
        return false;
    }
    session.setEgoCenter("a1");
    session.setEgoRadius(1);
    const auto castOnly = session.snapshot();
    if (hasNode(castOnly, center) || hasNode(castOnly, "w1") || !hasNode(castOnly, "w2")) {
        std::cerr << "cast and series hops must count separately\n";
        return false;
    }
    session.setEgoRadius(2);
    if (!hasNode(session.snapshot(), "w3") || hasNode(session.snapshot(), "w4")) {
        std::cerr << "series peers of a cast work must be exactly two hops from its actress\n";
        return false;
    }

    session.setFilterMode(GraphFilterMode::Neighborhood);
    session.setSeeds({"w1", "w2"}, "work", "actress");
    const auto filtered = session.snapshot();
    if (!hasNode(filtered, center) || hasNode(filtered, "w3") || filtered.edges.size() != 3) {
        std::cerr << "work filters must show membership only for visible works\n";
        return false;
    }
    session.setSeeds({"w1"}, "work", "actress");
    const auto single = session.snapshot();
    if (single.nodes.size() != 1 || !single.edges.isEmpty()) return false;
    session.setExpandedNodes({"w1"});
    const auto expanded = session.snapshot();
    if (expanded.nodes != first.nodes || expanded.edges != first.edges) {
        std::cerr << "expanding a work must add its series peers without taking a second hop\n";
        return false;
    }
    return true;
}

bool testSmallSeriesUseDirectEdges()
{
    const QString center = QStringLiteral("hub:2");
    GraphStore store({"reference", "series", "hub:", 4});
    store.upsertNode({center, "Series", "series"});
    GraphViewSession session(store);
    session.setFilterMode(GraphFilterMode::Ego);
    session.setEgoCenter("w1");
    session.setEgoRadius(1);

    for (int size = 1; size <= 5; ++size) {
        const QString id = QStringLiteral("w%1").arg(size);
        store.upsertNode({id, id, "work"});
        store.upsertEdge({id, center, "series"});
        const auto snapshot = session.reload();
        const bool useCenter = size > 4;
        const int expectedEdges = useCenter ? size : size * (size - 1) / 2;
        if (!hasNode(snapshot, id) || hasNode(snapshot, center) != useCenter
            || snapshot.nodes.size() != size + useCenter || snapshot.edges.size() != expectedEdges) {
            std::cerr << "series drawing must switch from direct edges to a center at five works\n";
            return false;
        }
        if (size == 4 && !snapshot.edges.contains({"w2", "w4", "series"})) return false;
    }

    // A filtered subset of a large series retains the center. If the series itself
    // shrinks, the incremental update replaces the spokes with direct edges.
    session.setFilterMode(GraphFilterMode::Neighborhood);
    session.setSeeds({"w1", "w2", "w3"}, "work", "actress");
    if (!hasNode(session.reload(), center)) return false;

    store.removeNode("w5");
    const auto delta = session.refresh();
    const auto reduced = session.snapshot();
    if (hasNode(reduced, center) || reduced.nodes.size() != 3 || reduced.edges.size() != 3
        || !reduced.edges.contains({"w1", "w3", "series"})) return false;

    int addedEdges = 0;
    int removedEdges = 0;
    bool removedCenter = false;
    for (const auto &op : delta) {
        addedEdges += op.type == GraphDeltaOperation::Type::AddEdge;
        removedEdges += op.type == GraphDeltaOperation::Type::RemoveEdge;
        removedCenter |= op.type == GraphDeltaOperation::Type::RemoveNode && op.node.node.id == center;
    }
    return addedEdges == 3 && removedEdges == 3 && removedCenter;
}

bool testIncrementalDelta()
{
    GraphStore store({"reference", "series", "hub:", 4});
    store.replace({{"w1", "Work 1", "work"},
                   {"a1", "Actor", "actress"},
                   {"w2", "Work 2", "work"}},
                  {});
    GraphViewSession session(store);
    (void)session.reload();

    (void)store.upsertEdge({"w1", "a1", "cast"});
    const auto delta = session.refresh();
    bool sawEdgeAdd = false;
    bool sawNodeUpdate = false;
    for (const auto &operation : delta) {
        sawEdgeAdd |= operation.type == GraphDeltaOperation::Type::AddEdge;
        sawNodeUpdate |= operation.type == GraphDeltaOperation::Type::UpdateNode;
    }
    if (!sawEdgeAdd || !sawNodeUpdate) {
        std::cerr << "topology changes must emit an edge and affected radius updates\n";
        return false;
    }
    return true;
}

bool testParallelRelationsInDelta()
{
    const GraphEdge series{"w1", "w2", "series"};
    const GraphEdge outgoing{"w1", "w2", "reference"};
    const GraphEdge incoming{"w2", "w1", "reference"};
    GraphStore store({"reference", "series", "hub:", 4});
    store.replace({{"w1", "Work 1", "work"}, {"w2", "Work 2", "work"}}, {series});
    GraphViewSession session(store);
    (void)session.reload();
    if (!store.upsertEdge(outgoing) || !store.upsertEdge(incoming)
        || store.upsertEdge(outgoing) || store.upsertEdge({"w2", "w1", "series"})) {
        std::cerr << "directed and undirected relations were not deduplicated correctly\n";
        return false;
    }
    int added = 0;
    for (const auto &op : session.refresh()) {
        if (op.type == GraphDeltaOperation::Type::AddEdge
            && (op.edge == outgoing || op.edge == incoming)) {
            ++added;
        }
    }
    if (added != 2 || session.snapshot().edges.size() != 3 || !store.removeEdge(outgoing)) {
        std::cerr << "parallel relations did not survive snapshot and delta conversion\n";
        return false;
    }
    int removed = 0;
    for (const auto &op : session.refresh()) {
        if (op.type == GraphDeltaOperation::Type::RemoveEdge && op.edge == outgoing) {
            ++removed;
        }
    }
    const auto remaining = session.snapshot().edges;
    if (removed != 1 || remaining.size() != 2 || !remaining.contains(series)
        || !remaining.contains(incoming) || store.neighbors(*store.indexOf("w1")).size() != 1) {
        std::cerr << "deleting one directed relation affected its parallel relations\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    return testRemovedExpansion() && testFiltersAndInducedEdges() && testSeriesPreservesBusinessDepth()
            && testSmallSeriesUseDirectEdges() && testIncrementalDelta() && testParallelRelationsInDelta()
        ? 0
        : 1;
}
