#include "graph/GraphManager.h"

#include <QMetaObject>
#include <QMutexLocker>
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

bool GraphManager::WorkerConnection::load(GraphStore &store, QString &error, qint64 workId) const
{
    bool succeeded = false;
    const QString connectionName =
        (workId ? QStringLiteral("graph_incremental_%1") : QStringLiteral("graph_initialize_%1"))
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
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
        if (!database.open()) {
            error = database.lastError().text();
        } else {
            GraphRepository repository(database);
            succeeded = workId ? repository.syncWork(store, workId, &error)
                               : repository.load(store, &error);
        }
        database.close();
        database = {};
    }
    QSqlDatabase::removeDatabase(connectionName);
    return succeeded;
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
    {
        QMutexLocker lock(&m_initializationMutex);
        if (m_initialized || m_initializing) {
            return;
        }
        m_initializing = true;
    }

    QPointer<GraphManager> target(this);
    QThreadPool::globalInstance()->start(
        [target, connection = m_connection]() mutable
        {
            GraphStore store;
            QString error;
            const bool succeeded = connection.load(store, error);

            if (target) {
                QMetaObject::invokeMethod(
                    target.data(),
                    [target, store = std::move(store), succeeded, error = std::move(error)]() mutable
                    {
                        if (target) {
                            target->finishScheduledInitialize(std::move(store), succeeded,
                                                            std::move(error));
                        }
                    },
                    Qt::QueuedConnection);
            }
        });
}

bool GraphManager::refresh(QString *errorMessage)
{
    QString localError;
    if (!m_repository.load(m_store, &localError)) {
        if (errorMessage != nullptr) {
            *errorMessage = localError;
        }
        emit loadFailed(localError);
        return false;
    }
    ++m_fullRefreshGeneration;
    emit graphChanged();
    return true;
}

void GraphManager::scheduleRefreshWork(qint64 workId)
{
    if (workId <= 0) {
        return;
    }
    bool startWorker = false;
    {
        QMutexLocker lock(&m_scheduledRefreshMutex);
        m_pendingWorkRefreshes.insert(workId);
        if (!m_scheduledRefreshActive) {
            m_scheduledRefreshActive = true;
            startWorker = true;
        }
    }
    if (startWorker) {
        QMetaObject::invokeMethod(this, &GraphManager::startNextScheduledRefresh,
                                  Qt::QueuedConnection);
    }
}

void GraphManager::startNextScheduledRefresh()
{
    if (!m_initialized) {
        scheduleInitialize();
        return;
    }

    qint64 workId = 0;
    {
        QMutexLocker lock(&m_scheduledRefreshMutex);
        if (m_pendingWorkRefreshes.isEmpty()) {
            m_scheduledRefreshActive = false;
            return;
        }
        auto next = m_pendingWorkRefreshes.cbegin();
        workId = *next;
        m_pendingWorkRefreshes.remove(workId);
    }

    GraphStore workerStore = m_store;
    const auto refreshGeneration = m_fullRefreshGeneration;
    QPointer<GraphManager> target(this);

    QThreadPool::globalInstance()->start(
        [target, workId, workerStore = std::move(workerStore), connection = m_connection, refreshGeneration]() mutable
        {
            QString error;
            const bool succeeded = connection.load(workerStore, error, workId);

            if (target) {
                QMetaObject::invokeMethod(
                    target.data(),
                    [target, store = std::move(workerStore), succeeded, error = std::move(error),
                     refreshGeneration]() mutable
                    {
                        if (target) {
                            target->finishScheduledRefresh(std::move(store), succeeded,
                                                         std::move(error), refreshGeneration);
                        }
                    },
                    Qt::QueuedConnection);
            }
        });
}

void GraphManager::finishScheduledInitialize(GraphStore store, bool succeeded,
                                             QString errorMessage)
{
    bool acceptResult = false;
    {
        QMutexLocker lock(&m_initializationMutex);
        m_initializing = false;
        // A caller may have performed a synchronous initialization while the
        // worker was loading.  Preserve that newer main-thread result rather
        // than replacing it with the worker's older snapshot.
        acceptResult = !m_initialized;
    }
    if (succeeded && acceptResult) {
        m_store = std::move(store);
        m_initialized = true;
        emit initialized();
        emit graphChanged();
    } else if (!succeeded && acceptResult) {
        emit loadFailed(errorMessage);
    }

    bool hasPendingRefresh = false;
    {
        QMutexLocker lock(&m_scheduledRefreshMutex);
        hasPendingRefresh = m_scheduledRefreshActive && !m_pendingWorkRefreshes.isEmpty();
        if (!succeeded && acceptResult && m_scheduledRefreshActive) {
            m_scheduledRefreshActive = false;
        }
    }
    if (hasPendingRefresh) {
        QMetaObject::invokeMethod(this, &GraphManager::startNextScheduledRefresh,
                                  Qt::QueuedConnection);
    }
}

void GraphManager::finishScheduledRefresh(GraphStore store, bool succeeded, QString errorMessage,
                                          quint64 refreshGeneration)
{
    // A full reload supersedes a worker snapshot taken before that reload.
    if (refreshGeneration == m_fullRefreshGeneration) {
        if (succeeded) {
            m_store = std::move(store);
            emit graphChanged();
        } else {
            emit loadFailed(errorMessage);
        }
    }

    bool startNext = false;
    {
        QMutexLocker lock(&m_scheduledRefreshMutex);
        if (m_pendingWorkRefreshes.isEmpty()) {
            m_scheduledRefreshActive = false;
        } else {
            startNext = true;
        }
    }
    if (startNext) {
        QMetaObject::invokeMethod(this, &GraphManager::startNextScheduledRefresh,
                                  Qt::QueuedConnection);
    }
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
