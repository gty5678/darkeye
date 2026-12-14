#pragma once

#include "database/DataChangeSet.h"

namespace darkeye
{
namespace graph { class GraphManager; }

class DataChangeNotifier final : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    void observe(const QSqlDatabase &publicDb, const QSqlDatabase &privateDb);
    void connectGraph(graph::GraphManager *graphManager);
    void enqueue(const DataChangeSet &changes);
    void publish(WorkspaceChanges flags, qint64 workId = 0);
    void unsubscribe(QObject *receiver);

signals:
    void changed(const DataChangeSet &changes);
    // Synchronous subscribers have run. Async pages publish selection when ready.
    void pagesUpdated(const DataChangeSet &changes);

private:
    DataChangeSet m_pending;
};

} // namespace darkeye
