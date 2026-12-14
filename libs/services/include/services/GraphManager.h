#pragma once

#include "database/GraphRepository.h"

#include <QObject>

namespace darkeye::graph {

/**
 * Application-wide counterpart of Python's GraphManager.
 *
 * It owns the unfiltered topology. Views never query the database directly:
 * they create GraphViewSessions over store() and react to graphChanged().
 */
class GraphManager final : public QObject
{
    Q_OBJECT

public:
    explicit GraphManager(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase = {},
                          QObject *parent = nullptr);

    // Synchronous helpers for connection-local fixtures only. GUI callers use schedule*.
    bool initialize(QString *errorMessage = nullptr);
    /** Start the initial full graph load on a worker thread.  Repeated calls coalesce. */
    void scheduleInitialize();
    bool refresh(QString *errorMessage = nullptr);
    void scheduleFullRefresh();
    void invalidatePresentation() { emit presentationChanged(); }
    /** Queue a background incremental refresh; duplicate work IDs are coalesced. */
    void scheduleRefreshWork(qint64 workId);
    /**
     * Apply an interactive topology edit to the currently loaded graph.
     *
     * These edits deliberately live in the graph session only: database-backed
     * relationship changes enter through scheduled refreshes, while the settings-panel
     * tools can safely experiment with a graph without inventing database
     * records for arbitrary node ids.
     */
    bool upsertRuntimeNode(GraphNode node);
    bool removeRuntimeNode(const QString &nodeId);
    bool upsertRuntimeEdge(GraphEdge edge);
    bool removeRuntimeEdge(const QString &sourceId, const QString &targetId);
    [[nodiscard]] bool isInitialized() const noexcept;
    // Independent of initialization: queued, running or failed invalidations.
    [[nodiscard]] bool isStale() const noexcept { return m_stale; }
    [[nodiscard]] QString lastError() const { return m_lastError; }
    [[nodiscard]] const GraphStore &store() const noexcept;
    [[nodiscard]] QSet<QString> favoriteWorkNodeIds(QString *errorMessage = nullptr) const;
    /** Resolve the database image filename for a graph node on the UI thread. */
    [[nodiscard]] QString imagePathForNode(const QString &nodeId, const QString &coverDirectory = {}) const;
    /** Public database file path, used to locate the adjacent image directories. */
    [[nodiscard]] QString publicDatabasePath() const;

signals:
    void initialized();
    void graphChanged();
    void presentationChanged();
    void loadFailed(const QString &errorMessage);

private:
    void queueRefresh();
    void startNextScheduledRefresh();

    struct Result {
        GraphStore store;
        QVector<GraphRepository::WorkPatch> patches;
        QString error;
        bool succeeded = false;
    };
    GraphRepository m_repository;
    GraphStore m_store{projectionRules()};
    struct WorkerConnection {
        QString driverName;
        QString databaseName;
        QString connectOptions;
        QString hostName;
        QString userName;
        QString password;
        int port;

        Result load(const QSet<qint64> &ids) const;
    };
    WorkerConnection m_connection;
    // Owner thread only. A full request supersedes older jobs, never later IDs.
    QSet<qint64> m_pendingWorkRefreshes;
    // Dormant until the next external request, including arrivals during a load.
    QSet<qint64> m_failedIds;
    bool m_fullFailed = false;
    bool m_stale = false;
    QString m_lastError;
    bool m_fullPending = false;
    bool m_fullRunning = false;
    bool m_busy = false;
    bool m_initialized = false;
    quint64 m_fullRefreshGeneration = 0;
};

} // namespace darkeye::graph
