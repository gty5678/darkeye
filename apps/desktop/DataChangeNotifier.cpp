#include "DataChangeNotifier.h"
#include "services/graph/GraphManager.h"

#include <QTimer>
#include <QThread>
#include <utility>

namespace darkeye
{

void DataChangeNotifier::publish(WorkspaceChanges flags, qint64 workId)
{
    DataChangeSet changes;
    changes.add(flags, workId);
    enqueue(changes);
}

void DataChangeNotifier::observe(const QSqlDatabase &publicDb, const QSqlDatabase &privateDb)
{
    const QSet<QString> sources{DatabaseChanges::identity(publicDb), DatabaseChanges::identity(privateDb)};
    connect(&DatabaseChanges::instance(), &DatabaseChanges::committed, this,
            [this, sources](const QString &source, const DataChangeSet &changes) {
        if (!source.isEmpty() && sources.contains(source)) enqueue(changes);
    });
}

void DataChangeNotifier::connectGraph(graph::GraphManager *graphManager)
{
    connect(this, &DataChangeNotifier::pagesUpdated, graphManager, [graphManager](const DataChangeSet &batch) {
        if (batch.has(WorkFavoritesChanged) || batch.has(ActressFavoritesChanged)
            || batch.has(ResourcesChanged) || batch.has(ActressMetadataChanged))
            graphManager->invalidatePresentation();
        if (batch.fullGraph()) {
            graphManager->scheduleFullRefresh();
        } else {
            for (qint64 workId : batch.workIds)
                graphManager->scheduleRefreshWork(workId);
        }
    });
}

void DataChangeNotifier::enqueue(const DataChangeSet &changes)
{
    if (!changes.flags) return;
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, changes] { enqueue(changes); }, Qt::QueuedConnection);
        return;
    }
    if (!m_pending.flags) {
        QTimer::singleShot(0, this, [this] {
            const auto batch = std::exchange(m_pending, {});
            emit changed(batch);
            emit pagesUpdated(batch);
        });
    }
    m_pending.merge(changes);
}

void DataChangeNotifier::unsubscribe(QObject *receiver)
{
    if (receiver) disconnect(this, &DataChangeNotifier::changed, receiver, nullptr);
}

} // namespace darkeye
