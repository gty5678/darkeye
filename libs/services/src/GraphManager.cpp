#include "services/GraphManager.h"

#include <QMetaObject>
#include <QFutureWatcher>
#include <QPromise>
#include <QPointer>
#include <QSqlError>
#include <QThreadPool>
#include <QUuid>

#include <utility>

namespace darkeye::graph {

GraphManager::GraphManager(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                           QObject *parent)
    : QObject(parent), m_repository(publicDatabase, privateDatabase),
      m_connection{publicDatabase.driverName(), publicDatabase.databaseName(),
                   publicDatabase.connectOptions(), publicDatabase.hostName(),
                   publicDatabase.userName(), publicDatabase.password(), publicDatabase.port()}
{
}

GraphManager::Result GraphManager::WorkerConnection::load(const QSet<qint64> &ids) const
{
    Result result;
    const QString connectionName = QStringLiteral("graph_%1").arg(QUuid::createUuid().toString());
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(driverName, connectionName);
        database.setDatabaseName(databaseName);
        database.setConnectOptions(connectOptions);
        database.setHostName(hostName);
        database.setUserName(userName);
        database.setPassword(password);
        if (port >= 0) {
            database.setPort(port);
        }
        if (!database.open() || !database.transaction()) {
            result.error = database.lastError().text();
        } else {
            GraphRepository repository(database);
            bool ok = true;
            if (ids.isEmpty()) {
                ok = repository.load(result.store, &result.error);
            } else {
                for (auto id : ids) {
                    GraphRepository::WorkPatch patch;
                    if (!repository.readWork(patch, id, &result.error)) {
                        ok = false;
                        break;
                    }
                    result.patches.append(std::move(patch));
                }
            }
            result.succeeded = ok && database.commit();
            if (!result.succeeded) {
                if (result.error.isEmpty()) result.error = database.lastError().text();
                database.rollback();
            }
        }
        database.close();
        database = {};
    }
    QSqlDatabase::removeDatabase(connectionName);
    return result;
}

bool GraphManager::initialize(QString *errorMessage)
{
    if (m_initialized) {
        return true;
    }
    if (!refresh(errorMessage)) {
        return false;
    }
    m_initialized = true;
    emit initialized();
    return true;
}

void GraphManager::scheduleInitialize()
{
    if (!m_initialized && !m_fullRunning && !m_fullPending) scheduleFullRefresh();
}

void GraphManager::scheduleFullRefresh()
{
    ++m_fullRefreshGeneration;
    m_fullPending = true;
    queueRefresh();
}

bool GraphManager::refresh(QString *errorMessage)
{
    QString localError;
    if (!m_repository.load(m_store, &localError)) {
        if (errorMessage != nullptr) {
            *errorMessage = localError;
        }
        m_fullFailed = m_stale = true;
        m_lastError = localError;
        emit loadFailed(localError);
        return false;
    }
    ++m_fullRefreshGeneration;
    // A synchronous full snapshot also covers requests queued before it.
    m_pendingWorkRefreshes.clear();
    m_failedIds.clear();
    m_fullPending = m_fullFailed = m_stale = false;
    m_lastError.clear();
    emit graphChanged();
    return true;
}

void GraphManager::scheduleRefreshWork(qint64 workId)
{
    if (workId <= 0) return;
    m_pendingWorkRefreshes.insert(workId);
    queueRefresh();
}

void GraphManager::queueRefresh()
{
    m_stale = true;
    if (m_busy) return;
    m_busy = true;
    QMetaObject::invokeMethod(this, &GraphManager::startNextScheduledRefresh, Qt::QueuedConnection);
}

void GraphManager::startNextScheduledRefresh()
{
    if (!m_fullPending && m_pendingWorkRefreshes.isEmpty()) {
        m_busy = false;
        return;
    }
    // Drain only the requests visible at dispatch. Later arrivals stay pending.
    auto ids = std::exchange(m_pendingWorkRefreshes, {});
    m_fullRunning = m_fullPending || m_fullFailed || !m_initialized;
    m_fullPending = m_fullFailed = false;
    if (m_fullRunning) ids.clear();
    else ids.unite(m_failedIds);
    m_failedIds.clear();
    const auto generation = m_fullRefreshGeneration;

    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, generation, ids] {
        auto result = watcher->future().takeResult();
        watcher->deleteLater();
        const bool full = std::exchange(m_fullRunning, false);
        QPointer<GraphManager> guard(this);
        if (generation == m_fullRefreshGeneration) {
            if (!result.succeeded) {
                // Keep the failed scope separate: it must not wake the queue itself.
                m_fullFailed = full;
                m_failedIds = ids;
                m_lastError = result.error.isEmpty() ? tr("关系图加载失败") : result.error;
                emit loadFailed(m_lastError);
            } else {
                if (full) {
                    m_store = std::move(result.store);
                } else {
                    for (const auto &patch : std::as_const(result.patches)) patch.apply(m_store);
                }
                m_stale = m_fullPending || !m_pendingWorkRefreshes.isEmpty();
                if (!m_stale) m_lastError.clear();
                if (!std::exchange(m_initialized, true)) emit initialized();
                if (guard) emit graphChanged();
            }
        }
        if (!guard) return;
        m_busy = false;
        if (m_fullPending || !m_pendingWorkRefreshes.isEmpty()) queueRefresh();
    });
    QPromise<Result> promise;
    promise.start();
    watcher->setFuture(promise.future());
    // The job owns only connection parameters and result data. Destruction of
    // the watcher disconnects delivery without racing a worker-side QObject call.
    QThreadPool::globalInstance()->start(
        [connection = m_connection, ids = std::move(ids), promise = std::move(promise)]() mutable {
            promise.addResult(connection.load(ids));
            promise.finish();
        });
}

bool GraphManager::upsertRuntimeNode(GraphNode node)
{
    if (!m_store.upsertNode(std::move(node))) {
        return false;
    }
    emit graphChanged();
    return true;
}

bool GraphManager::removeRuntimeNode(const QString &nodeId)
{
    if (!m_store.removeNode(nodeId)) {
        return false;
    }
    emit graphChanged();
    return true;
}

bool GraphManager::upsertRuntimeEdge(GraphEdge edge)
{
    if (!m_store.upsertEdge(std::move(edge))) {
        return false;
    }
    emit graphChanged();
    return true;
}

bool GraphManager::removeRuntimeEdge(const QString &sourceId, const QString &targetId)
{
    if (!m_store.removeEdge(sourceId, targetId)) {
        return false;
    }
    emit graphChanged();
    return true;
}

bool GraphManager::isInitialized() const noexcept
{
    return m_initialized;
}

const GraphStore &GraphManager::store() const noexcept
{
    return m_store;
}

QSet<QString> GraphManager::favoriteWorkNodeIds(QString *errorMessage) const
{
    return m_repository.favoriteWorkNodeIds(errorMessage);
}

QString GraphManager::imagePathForNode(const QString &nodeId, const QString &coverDirectory) const
{
    return m_repository.imagePathForNode(nodeId, coverDirectory);
}

QString GraphManager::publicDatabasePath() const
{
    return m_connection.databaseName;
}

} // namespace darkeye::graph
