#include "DataChangeNotifier.h"

#include <QTimer>
#include <utility>

namespace darkeye
{

void DataChangeNotifier::publish(WorkspaceChanges flags, qint64 workId)
{
    if (!flags) return;
    if (!m_pending.flags) {
        QTimer::singleShot(0, this, [this] {
            const auto batch = std::exchange(m_pending, {});
            emit changed(batch);
            emit pagesUpdated(batch);
        });
    }
    m_pending.flags |= flags;
    if (!flags.testFlag(WorksChanged)) return;
    if (workId <= 0) {
        m_pending.allWorks = true;
        m_pending.workIds.clear();
    } else if (!m_pending.allWorks) {
        m_pending.workIds.insert(workId);
    }
}

void DataChangeNotifier::unsubscribe(QObject *receiver)
{
    if (receiver) disconnect(this, &DataChangeNotifier::changed, receiver, nullptr);
}

} // namespace darkeye
