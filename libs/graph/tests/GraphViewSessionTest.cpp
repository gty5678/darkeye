#include "graph/GraphManager.h"
#include "graph/GraphRepository.h"
#include "graph/GraphStore.h"
#include "graph/GraphViewSession.h"
#include "graph/SeriesRelations.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>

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

QString edgeType(const GraphStore &store, const QString &first, const QString &second)
{
    for (const GraphEdge &edge : store.edges()) {
        if ((edge.sourceId == first && edge.targetId == second)
            || (edge.sourceId == second && edge.targetId == first)) {
            return edge.type;
        }
    }
    return {};
}

bool testFiltersAndInducedEdges()
{
    GraphStore store;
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

    session.setFilterMode(GraphFilterMode::FavoriteWorks);
    session.setFavoriteWorkIds(QSet<QString>{"w1"});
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
    const QString center = darkeye::graph::seriesCenterId(2);
    GraphStore store;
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

    session.setFilterMode(GraphFilterMode::FilteredWorks);
    session.setFilteredWorkIds({"w1", "w2"});
    const auto filtered = session.snapshot();
    if (!hasNode(filtered, center) || hasNode(filtered, "w3") || filtered.edges.size() != 3) {
        std::cerr << "work filters must show membership only for visible works\n";
        return false;
    }
    session.setFilteredWorkIds({"w1"});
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
    const QString center = darkeye::graph::seriesCenterId(2);
    GraphStore store;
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
    session.setFilterMode(GraphFilterMode::FilteredWorks);
    session.setFilteredWorkIds({"w1", "w2", "w3"});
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
    GraphStore store;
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
    GraphStore store;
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

bool testInteractiveGraphEditsEmitUsableDeltas()
{
    darkeye::graph::GraphManager manager({}, {});
    int changes = 0;
    QObject::connect(&manager, &darkeye::graph::GraphManager::graphChanged,
                     [&changes] { ++changes; });
    GraphViewSession session(manager.store());
    (void)session.reload();

    if (!manager.upsertRuntimeNode({"custom-1", "Custom", "custom"})
        || !manager.upsertRuntimeNode({"custom-2", "Other", "custom"})
        || !manager.upsertRuntimeEdge({"custom-1", "custom-2", "custom"})) {
        std::cerr << "interactive graph edits were rejected\n";
        return false;
    }
    const auto addDelta = session.refresh();
    bool sawNode = false;
    bool sawEdge = false;
    for (const auto &operation : addDelta) {
        sawNode |= operation.type == GraphDeltaOperation::Type::AddNode;
        sawEdge |= operation.type == GraphDeltaOperation::Type::AddEdge;
    }
    if (changes != 3 || !sawNode || !sawEdge
        || !manager.removeRuntimeEdge("custom-1", "custom-2")
        || !manager.removeRuntimeNode("custom-1")) {
        std::cerr << "interactive graph edits did not emit the expected state changes\n";
        return false;
    }
    const auto removeDelta = session.refresh();
    bool sawRemovedNode = false;
    bool sawRemovedEdge = false;
    for (const auto &operation : removeDelta) {
        sawRemovedNode |= operation.type == GraphDeltaOperation::Type::RemoveNode;
        sawRemovedEdge |= operation.type == GraphDeltaOperation::Type::RemoveEdge;
    }
    return sawRemovedNode && sawRemovedEdge;
}

bool testRepositoryBuildsAndUpdatesSeriesCenters()
{
    const QString connectionName = QStringLiteral("graph_repository_test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(QStringLiteral(":memory:"));
        if (!database.open()) {
            std::cerr << "could not open in-memory SQLite database\n";
            return false;
        }
        QSqlQuery query(database);
        const QStringList statements = {
            QStringLiteral("CREATE TABLE actress (actress_id INTEGER PRIMARY KEY)"),
            QStringLiteral("CREATE TABLE actress_name (actress_id INTEGER, cn TEXT, jp TEXT)"),
            QStringLiteral("CREATE TABLE work (work_id INTEGER PRIMARY KEY, serial_number TEXT, notes TEXT, series_id INTEGER, is_deleted INTEGER)"),
            QStringLiteral("CREATE TABLE series (series_id INTEGER PRIMARY KEY, cn_name TEXT, jp_name TEXT)"),
            QStringLiteral("CREATE TABLE work_actress_relation (work_id INTEGER, actress_id INTEGER)"),
            QStringLiteral("INSERT INTO actress VALUES (1)"),
            QStringLiteral("INSERT INTO actress_name VALUES (1, '演员一', '')"),
            QStringLiteral("INSERT INTO series VALUES (2, '系列二', '二番目'), (3, '', '三番目')"),
            QStringLiteral("INSERT INTO work VALUES (10, 'AAA-001', '关联 [[BBB-002]] [[BBB-002|重复]]', 2, 0)"),
            QStringLiteral("INSERT INTO work VALUES (11, 'BBB-002', '回链 [[AAA-001]]', 2, 0)"),
            QStringLiteral("INSERT INTO work VALUES (13, 'OTHER-013', '', 2, 0)"),
            QStringLiteral("INSERT INTO work VALUES (14, 'DELETED-014', '', 2, 1)"),
            QStringLiteral("INSERT INTO work VALUES (15, 'OTHER-015', '', 2, 0)"),
            QStringLiteral("INSERT INTO work_actress_relation VALUES (10, 1)"),
        };
        for (const QString &statement : statements) {
            if (!query.exec(statement)) {
                std::cerr << "could not build graph repository fixture\n";
                return false;
            }
        }

        darkeye::graph::GraphRepository repository(database);
        GraphStore store;
        QString error;
        const QString oldCenter = darkeye::graph::seriesCenterId(2);
        const QString newCenter = darkeye::graph::seriesCenterId(3);
        if (!repository.load(store, &error) || store.nodes().size() != 6
            || store.edges().size() != 7 || !store.containsNode(oldCenter)
            || store.nodeAt(*store.indexOf(oldCenter))->label != QStringLiteral("系列二")) {
            std::cerr << "repository did not create the expected work, actress and induced edges\n";
            return false;
        }
        const auto relations = store.edges();
        if (!relations.contains({"w10", "w11", "reference"})
            || !relations.contains({"w11", "w10", "reference"})
            || !relations.contains({"w10", oldCenter, "series"})
            || !relations.contains({"w11", oldCenter, "series"})
            || !relations.contains({"w13", oldCenter, "series"})
            || !relations.contains({"w15", oldCenter, "series"})
            || relations.contains({"w10", "w11", "series"})) {
            std::cerr << "repository must keep both reference directions alongside series\n";
            return false;
        }
        const QStringList mutations = {
            QStringLiteral("INSERT INTO actress VALUES (2)"),
            QStringLiteral("INSERT INTO actress_name VALUES (2, '演员二', '')"),
            QStringLiteral("INSERT INTO work VALUES (12, 'CCC-003', '', 3, 0)"),
            QStringLiteral("DELETE FROM work_actress_relation WHERE work_id=10"),
            QStringLiteral("INSERT INTO work_actress_relation VALUES (10, 2)"),
            QStringLiteral("UPDATE work SET notes='关联 [[CCC-003]]', series_id=3 WHERE work_id=10"),
        };
        for (const QString &statement : mutations) {
            if (!query.exec(statement)) {
                std::cerr << "could not mutate graph repository fixture\n";
                return false;
            }
        }
        if (!repository.syncWork(store, 10, &error)
            || !store.containsNode(QStringLiteral("a2"))
            || !edgeType(store, QStringLiteral("w10"), QStringLiteral("a1")).isEmpty()
            || edgeType(store, QStringLiteral("w10"), QStringLiteral("a2")) != QStringLiteral("cast")
            || !store.edges().contains({"w11", "w10", "reference"})
            || store.edges().contains({"w10", "w11", "reference"})
            || store.edges().contains({"w10", oldCenter, "series"})
            || !store.edges().contains({"w11", oldCenter, "series"})
            || !store.edges().contains({"w10", "w12", "reference"})
            || !store.edges().contains({"w10", newCenter, "series"})
            || !store.edges().contains({"w12", newCenter, "series"})
            || store.nodeAt(*store.indexOf(newCenter))->label != QStringLiteral("三番目")) {
            std::cerr << "single-work synchronization did not reconcile cast, reference and series relations\n";
            return false;
        }
        if (!query.exec(QStringLiteral("UPDATE work SET notes='[[RENAMED-001]]' WHERE work_id=12"))
            || !query.exec(QStringLiteral("UPDATE work SET serial_number='RENAMED-001' WHERE work_id=10"))
            || !repository.syncWork(store, 10, &error)
            || store.edges().contains({"w11", "w10", "reference"})
            || !store.edges().contains({"w12", "w10", "reference"})) {
            std::cerr << "renaming a serial must re-resolve incoming references\n";
            return false;
        }
        if (!query.exec(QStringLiteral("UPDATE work SET is_deleted=1 WHERE work_id=10"))
            || !repository.syncWork(store, 10, &error)
            || store.containsNode(QStringLiteral("w10"))) {
            std::cerr << "single-work synchronization did not prune a deleted work\n";
            return false;
        }
        GraphViewSession view(store);
        if (hasNode(view.snapshot(), newCenter)
            || !query.exec(QStringLiteral("UPDATE work SET is_deleted=1 WHERE work_id=12"))
            || !repository.syncWork(store, 12, &error) || store.containsNode(newCenter)
            || !query.exec(QStringLiteral("UPDATE work SET is_deleted=0 WHERE work_id=10"))
            || !repository.syncWork(store, 10, &error) || !store.containsNode(newCenter)
            || hasNode(view.snapshot(), newCenter)) {
            std::cerr << "single and empty series must be hidden, and restoration must recover membership\n";
            return false;
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return true;
}

bool testScheduledWorkRefreshIsCoalesced()
{
    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid()) {
        std::cerr << "could not create incremental graph test directory\n";
        return false;
    }
    const QString connectionName = QStringLiteral("graph_incremental_queue_test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(temporaryDirectory.filePath(QStringLiteral("graph.sqlite")));
        if (!database.open()) {
            std::cerr << "could not open incremental graph database\n";
            return false;
        }
        QSqlQuery query(database);
        const QStringList statements = {
            QStringLiteral("CREATE TABLE actress (actress_id INTEGER PRIMARY KEY)"),
            QStringLiteral("CREATE TABLE actress_name (actress_id INTEGER, cn TEXT, jp TEXT)"),
            QStringLiteral("CREATE TABLE work (work_id INTEGER PRIMARY KEY, serial_number TEXT, notes TEXT, series_id INTEGER, is_deleted INTEGER)"),
            QStringLiteral("CREATE TABLE series (series_id INTEGER PRIMARY KEY, cn_name TEXT, jp_name TEXT)"),
            QStringLiteral("CREATE TABLE work_actress_relation (work_id INTEGER, actress_id INTEGER)"),
            QStringLiteral("INSERT INTO actress VALUES (1)"),
            QStringLiteral("INSERT INTO actress_name VALUES (1, '演员一', '')"),
            QStringLiteral("INSERT INTO work VALUES (10, 'QUEUE-001', '', 0, 0)"),
        };
        for (const QString &statement : statements) {
            if (!query.exec(statement)) {
                std::cerr << "could not build incremental graph fixture\n";
                return false;
            }
        }

        darkeye::graph::GraphManager manager(database);
        QString error;
        if (!manager.initialize(&error)) {
            std::cerr << "could not initialize incremental graph manager\n";
            return false;
        }
        if (!query.exec(QStringLiteral("INSERT INTO work_actress_relation VALUES (10, 1)"))) {
            std::cerr << "could not mutate incremental graph fixture\n";
            return false;
        }
        int changeCount = 0;
        QObject::connect(&manager, &darkeye::graph::GraphManager::graphChanged,
                         [&changeCount] { ++changeCount; });
        manager.scheduleRefreshWork(10);
        manager.scheduleRefreshWork(10);
        manager.scheduleRefreshWork(10);

        QEventLoop eventLoop;
        QTimer::singleShot(1000, &eventLoop, &QEventLoop::quit);
        eventLoop.exec();
        if (changeCount != 1 || edgeType(manager.store(), QStringLiteral("w10"),
                                         QStringLiteral("a1")) != QStringLiteral("cast")) {
            std::cerr << "scheduled incremental graph refresh was not coalesced\n";
            return false;
        }
        // Let the worker finish without delivering its queued result, then load a newer graph.
        manager.scheduleRefreshWork(10);
        QCoreApplication::sendPostedEvents(&manager, QEvent::MetaCall);
        if (!QThreadPool::globalInstance()->waitForDone(5000)
            || !query.exec(QStringLiteral("INSERT INTO actress VALUES (2)"))
            || !manager.refresh(&error)) {
            std::cerr << "could not reload the graph while an incremental result was queued\n";
            return false;
        }
        QCoreApplication::sendPostedEvents(&manager, QEvent::MetaCall);
        if (changeCount != 2 || !manager.store().containsNode(QStringLiteral("a2"))) {
            std::cerr << "an older incremental result overwrote the full graph reload\n";
            return false;
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return true;
}

bool testScheduledInitializeIsAsynchronousAndCoalesced()
{
    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid()) {
        std::cerr << "could not create initialization graph test directory\n";
        return false;
    }
    const QString connectionName = QStringLiteral("graph_initialize_queue_test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(temporaryDirectory.filePath(QStringLiteral("graph.sqlite")));
        if (!database.open()) {
            std::cerr << "could not open initialization graph database\n";
            return false;
        }
        QSqlQuery query(database);
        const QStringList statements = {
            QStringLiteral("CREATE TABLE actress (actress_id INTEGER PRIMARY KEY)"),
            QStringLiteral("CREATE TABLE actress_name (actress_id INTEGER, cn TEXT, jp TEXT)"),
            QStringLiteral("CREATE TABLE work (work_id INTEGER PRIMARY KEY, serial_number TEXT, notes TEXT, series_id INTEGER, is_deleted INTEGER)"),
            QStringLiteral("CREATE TABLE series (series_id INTEGER PRIMARY KEY, cn_name TEXT, jp_name TEXT)"),
            QStringLiteral("CREATE TABLE work_actress_relation (work_id INTEGER, actress_id INTEGER)"),
            QStringLiteral("INSERT INTO work VALUES (10, 'ASYNC-001', '', 0, 0)"),
        };
        for (const QString &statement : statements) {
            if (!query.exec(statement)) {
                std::cerr << "could not build initialization graph fixture\n";
                return false;
            }
        }

        darkeye::graph::GraphManager manager(database);
        int initializedCount = 0;
        QEventLoop eventLoop;
        QObject::connect(&manager, &darkeye::graph::GraphManager::initialized,
                         [&initializedCount, &eventLoop] {
                             ++initializedCount;
                             eventLoop.quit();
                         });
        manager.scheduleInitialize();
        manager.scheduleInitialize();
        QTimer::singleShot(1000, &eventLoop, &QEventLoop::quit);
        eventLoop.exec();
        if (!manager.isInitialized() || initializedCount != 1
            || !manager.store().containsNode(QStringLiteral("w10"))) {
            std::cerr << "scheduled graph initialization was not coalesced\n";
            return false;
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    return testFiltersAndInducedEdges() && testSeriesPreservesBusinessDepth()
            && testSmallSeriesUseDirectEdges() && testIncrementalDelta() && testParallelRelationsInDelta()
            && testInteractiveGraphEditsEmitUsableDeltas()
            && testRepositoryBuildsAndUpdatesSeriesCenters()
            && testScheduledInitializeIsAsynchronousAndCoalesced()
            && testScheduledWorkRefreshIsCoalesced()
        ? 0
        : 1;
}
