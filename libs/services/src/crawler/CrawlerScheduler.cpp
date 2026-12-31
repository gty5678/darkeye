#include "crawler/CrawlerScheduler.h"

#include "crawler/CollectorClient.h"
#include <QFileInfo>

#include <QDateTime>
#include <QJsonArray>
#include <QSqlQuery>
#include <QUuid>
#include <QRandomGenerator>
#include <algorithm>
#include <utility>

namespace darkeye
{

namespace
{

constexpr int minimumIntervalMilliseconds = 12'000;
constexpr int maximumIntervalMilliseconds = 18'000;

} // namespace

CrawlerScheduler::CrawlerScheduler(QUrl workApiBaseUrl, const QStringList &unfinishedSerials,
                                   QObject *parent, QSqlDatabase taskDatabase)
    : QObject(parent), m_collector(new CollectorClient(std::move(workApiBaseUrl), {}, {}, this)),
      m_taskDatabase(std::move(taskDatabase))
{
    qRegisterMetaType<CrawlTaskSnapshot>();
    qRegisterMetaType<CrawlWorkflowState>();
    m_scheduleTimer.setSingleShot(true);
    m_scheduleTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_scheduleTimer, &QTimer::timeout, this, &CrawlerScheduler::onScheduleTimeout);
    connect(m_collector, &CollectorClient::requestFinished, this,
            &CrawlerScheduler::onCollectorFinished);

    m_taskStoreReady = m_taskDatabase.isValid() && restoreTasks(unfinishedSerials);
    if (m_taskStoreReady) {
        connect(&m_discoveryTimer, &QTimer::timeout, this, [this, version = qint64(-1)]() mutable {
            QSqlQuery query(m_taskDatabase);
            if (!query.exec("PRAGMA data_version") || !query.next()) return;
            const auto current = query.value(0).toLongLong();
            query.finish();
            if (current == version) return;
            version = current;
            discover();
        });
        m_discoveryTimer.start(2000);
    }
    if (!m_taskDatabase.isValid())
    {
        for (const QString &value : unfinishedSerials)
        {
            const QString serial = normalizedSerial(value);
            if (serial.isEmpty() || m_unfinishedTasks.contains(serial))
                continue;
            m_unfinishedTasks.insert(serial, {serial, false, {}, QUuid::createUuid().toString()});
            m_queue.enqueue(serial);
        }
    }
    m_paused = !m_unfinishedTasks.isEmpty() || !m_taskStoreError.isEmpty();
    if (!m_taskStoreError.isEmpty())
        QTimer::singleShot(0, this, [this] { emit taskStoreFailed(m_taskStoreError); });
}

bool CrawlerScheduler::hasTaskStore() const noexcept { return m_taskStoreReady; }

bool CrawlerScheduler::restoreTasks(const QStringList &legacySerials)
{
    if (m_taskDatabase.databaseName() != ":memory:") {
        const auto path = QFileInfo(m_taskDatabase.databaseName()).canonicalFilePath();
        if (path.isEmpty()) {
            m_taskStoreError = QStringLiteral("无法定位任务数据库");
            return false;
        }
        m_executorLock = std::make_unique<QLockFile>(path + ".crawler.lock");
        m_executorLock->setStaleLockTime(0);
        if (!m_executorLock->tryLock()) {
            m_taskStoreError = QStringLiteral("其他桌面进程正在管理此队列");
            return false;
        }
    }
    return CrawlTaskRepository(m_taskDatabase).initialize(legacySerials, m_taskStoreError)
        && refreshQueue();
}

bool CrawlerScheduler::refreshQueue()
{
    m_taskStoreError.clear();
    const auto tasks = CrawlTaskRepository(m_taskDatabase).list(true, 0, m_taskStoreError);
    if (!m_taskStoreError.isEmpty()) return false;
    QQueue<QString> queue;
    QHash<QString, QueueItem> unfinished;
    for (const auto &task : tasks) {
        const auto &serial = task.serialNumber;
        if (task.status == "running") {
            if (m_currentSerial == serial)
                unfinished.insert(serial, m_unfinishedTasks.value(serial));
            continue;
        }
        unfinished.insert(serial, task);
        if (task.status == "queued")
            queue.enqueue(serial);
    }
    m_unfinishedTasks.swap(unfinished);
    m_queue.swap(queue);
    return true;
}

void CrawlerScheduler::storeFailure()
{
    m_scheduleTimer.stop();
    m_discoveryTimer.stop();
    m_paused = true;
    m_taskStoreReady = false;
    emit pausedChanged(true);
    emit taskStoreFailed(m_taskStoreError);
}

void CrawlerScheduler::discover()
{
    const auto previous = pendingSerials();
    if (!refreshQueue()) {
        storeFailure();
        return;
    }
    if (previous != pendingSerials()) emit queueChanged();
    if (!m_paused && !m_workFetchBusy && !m_queue.isEmpty() && !m_scheduleTimer.isActive())
        scheduleNext(0);
}

void CrawlerScheduler::enqueue(const QStringList &serialNumbers, bool withGui,
                               const QSet<QString> &selectedFields, bool prepend)
{
    if (m_taskDatabase.isValid()) {
        if (!m_taskStoreReady) {
            emit taskStoreFailed(m_taskStoreError);
            return;
        }
        auto ordered = serialNumbers;
        if (prepend) std::reverse(ordered.begin(), ordered.end());
        bool accepted = false;
        for (const auto &value : std::as_const(ordered)) {
            CrawlTask task{normalizedSerial(value), withGui, selectedFields};
            if (task.serialNumber.isEmpty()) continue;
            QString error;
            if (!CrawlTaskRepository(m_taskDatabase).submit(task, prepend, true, error)) {
                emit taskStoreFailed(error == "CONFLICT"
                    ? tr("%1 已有不同采集范围的任务").arg(task.serialNumber) : error);
                continue;
            }
            if (!task.withGui && !task.confirmBeforeWrite && task.payload.isEmpty())
                emit backgroundWorkSubmitted(task.serialNumber);
            accepted = true;
        }
        if (!accepted) return;
        if (m_paused) {
            m_paused = false;
            emit pausedChanged(false);
        }
        discover();
        return;
    }
    QStringList batch;
    QSet<QString> seen;
    for (const QString &value : serialNumbers)
    {
        const QString serial = normalizedSerial(value);
        if (serial.isEmpty() || seen.contains(serial) || m_activeTasks.contains(serial)
            || (!prepend && m_queue.contains(serial)))
            continue;
        seen.insert(serial);
        QueueItem &item = m_unfinishedTasks[serial];
        if (item.taskId.isEmpty() || item.withGui != withGui || item.selectedFields != selectedFields
            || (!item.reviewReason.isEmpty() && item.payload.isEmpty()))
            item = {serial, withGui, selectedFields, QUuid::createUuid().toString()};
        item.reviewReason.clear();
        batch.append(serial);
    }
    if (batch.isEmpty())
        return;

    if (prepend)
    {
        for (auto iterator = batch.crbegin(); iterator != batch.crend(); ++iterator)
        {
            m_queue.removeAll(*iterator);
            m_queue.prepend(*iterator);
        }
        m_prependPriorityTicks = qMax(0, batch.size() - 1) + (m_workFetchBusy ? 1 : 0);
    }
    else
    {
        for (const QString &serial : std::as_const(batch))
            m_queue.enqueue(serial);
    }
    if (!publishUnfinished())
        return;
    if (!withGui)
        for (const auto &serial : std::as_const(batch))
            if (m_unfinishedTasks.value(serial).payload.isEmpty())
                emit backgroundWorkSubmitted(serial);
    emit queueChanged();

    if (m_paused)
    {
        m_paused = false;
        emit pausedChanged(false);
    }
    if (prepend)
    {
        m_scheduleTimer.stop();
        scheduleNext(0);
    }
    else if (!m_scheduleTimer.isActive())
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        scheduleNext(qMax<qint64>(0, minimumIntervalMilliseconds - (now - m_lastScheduleMilliseconds)));
    }
}

void CrawlerScheduler::pause(bool clearQueue)
{
    m_paused = true;
    m_scheduleTimer.stop();
    if (clearQueue && m_taskDatabase.isValid()) {
        if (!m_taskStoreReady) return;
        QStringList ids;
        for (const auto &item : std::as_const(m_unfinishedTasks))
            if (!m_activeTasks.contains(item.serialNumber)) ids.append(item.taskId);
        if (!CrawlTaskRepository(m_taskDatabase).clear(ids, m_taskStoreError) || !refreshQueue()) {
            storeFailure();
            return;
        }
        emit queueChanged();
    } else if (clearQueue)
    {
        m_queue.clear();
        for (auto it = m_unfinishedTasks.begin(); it != m_unfinishedTasks.end();)
        {
            if (m_activeTasks.contains(it.key()))
                ++it;
            else
                it = m_unfinishedTasks.erase(it);
        }
        m_prependPriorityTicks = 0;
        publishUnfinished();
        emit queueChanged();
    }
    emit pausedChanged(true);
}

void CrawlerScheduler::resume()
{
    if (m_taskDatabase.isValid()) {
        if (!m_taskStoreReady) {
            emit taskStoreFailed(m_taskStoreError);
            return;
        }
        if (!CrawlTaskRepository(m_taskDatabase).retry(m_taskStoreError)) {
            storeFailure();
            return;
        }
        m_paused = false;
        emit pausedChanged(false);
        discover();
        return;
    }
    if (!m_paused && !canRetryIdleTasks())
        return;
    if (!publishUnfinished())
        return;
    QStringList remaining = m_unfinishedTasks.keys();
    remaining.sort();
    for (const QString &serial : std::as_const(remaining))
    {
        if (!m_queue.contains(serial) && !m_activeTasks.contains(serial)
            && m_unfinishedTasks[serial].reviewReason.isEmpty())
            m_queue.enqueue(serial);
    }
    m_paused = false;
    emit pausedChanged(false);
    emit queueChanged();
    if (!m_queue.isEmpty() && !m_scheduleTimer.isActive())
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        scheduleNext(qMax<qint64>(0, minimumIntervalMilliseconds - (now - m_lastScheduleMilliseconds)));
    }
}

void CrawlerScheduler::complete(const QString &serialNumber, bool succeeded)
{
    finishCurrent(normalizedSerial(serialNumber), succeeded);
}

bool CrawlerScheduler::isPaused() const noexcept { return m_paused; }

bool CrawlerScheduler::canRetryIdleTasks() const
{
    return m_queue.isEmpty() && m_activeTasks.isEmpty()
        && std::any_of(m_unfinishedTasks.cbegin(), m_unfinishedTasks.cend(),
                       [](const QueueItem &item) { return item.reviewReason.isEmpty(); });
}
int CrawlerScheduler::queuedCount() const noexcept { return m_queue.size(); }

void CrawlerScheduler::recordFailure(const QString &serial, const QString &reason)
{
    if (m_activeTasks.contains(serial))
        m_unfinishedTasks[serial].lastError = reason;
}

void CrawlerScheduler::requireReview(const QString &serial, const QString &reason)
{
    if (m_activeTasks.contains(serial))
        m_unfinishedTasks[serial].reviewReason = reason;
}

void CrawlerScheduler::checkpointCover(const QString &serial)
{
    auto item = m_unfinishedTasks.find(serial);
    if (item == m_unfinishedTasks.end() || !m_activeTasks.contains(serial))
        return;
    item->coverOnly = true;
    publishUnfinished();
}

QStringList CrawlerScheduler::pendingSerials() const
{
    QStringList serials = m_queue;
    const QSet<QString> queued(m_queue.begin(), m_queue.end());
    QStringList suspended;
    for (const auto &item : m_unfinishedTasks)
    {
        if (queued.contains(item.serialNumber) || m_activeTasks.contains(item.serialNumber))
            continue;
        const QString reason = item.reviewReason.isEmpty() ? QStringLiteral("等待重试") : item.reviewReason;
        suspended.append(QStringLiteral("%1 · %2").arg(item.serialNumber, reason));
    }
    suspended.sort();
    serials.append(suspended);
    return serials;
}

QList<CrawlTaskSnapshot> CrawlerScheduler::activeTasks() const { return m_activeTasks.values(); }

void CrawlerScheduler::onScheduleTimeout()
{
    if (m_paused || m_queue.isEmpty())
        return;
    if (m_workFetchBusy)
        return; // Completion will schedule the next queued item.

    const QString serial = m_queue.dequeue();
    QueueItem &item = m_unfinishedTasks[serial];
    if (m_taskStoreReady) {
        m_taskStoreError.clear();
        if (!CrawlTaskRepository(m_taskDatabase).claim(item.taskId, m_taskStoreError)) {
            if (!m_taskStoreError.isEmpty()) storeFailure();
            else {
                discover(); // CLI cancellation won the race.
                emit queueChanged();
            }
            return;
        }
        item.status = "running";
        item.claimed = true;
    }
    const auto state = item.payload.isEmpty() ? CrawlWorkflowState::Crawling : CrawlWorkflowState::Persisting;
    m_currentSerial = serial;
    if (!m_taskDatabase.isValid()) publishUnfinished();
    m_lastScheduleMilliseconds = QDateTime::currentMSecsSinceEpoch();
    m_workFetchBusy = true;
    const CrawlTaskSnapshot task{serial, state, item.withGui, item.selectedFields};
    m_activeTasks.insert(serial, task);
    const QueueItem started = item;
    if (!started.reviewReason.isEmpty() || (started.interrupted && started.withGui && !started.payload.isEmpty())) {
        if (started.reviewReason.isEmpty()) requireReview(serial, tr("预览被中断，请核对后重新提交"));
        finishCurrent(serial, false);
        return;
    }
    if (started.payload.isEmpty())
    {
        m_nextRequest = m_lastScheduleMilliseconds + QRandomGenerator::global()->bounded(
            minimumIntervalMilliseconds, maximumIntervalMilliseconds + 1);
        m_currentRequestTaskId = started.taskId;
        m_currentRequestId = m_collector->fetchWork(serial);
    }
    emit queueChanged();
    emit taskStateChanged(task);
    if (!started.payload.isEmpty())
        dispatchResult(started);
}

void CrawlerScheduler::dispatchResult(const QueueItem &item)
{
    if (item.coverOnly && !item.withGui)
        emit coverRetryRequested(item.serialNumber, item.payload);
    else
        emit workFetched(item.serialNumber, item.payload,
                         item.coverOnly ? QSet<QString>{QStringLiteral("cover")} : item.selectedFields,
                         item.withGui);
}

void CrawlerScheduler::onCollectorFinished(quint64 requestId, CollectorRequestKind kind, bool succeeded,
                                           const QJsonObject &payload,
                                           const QString &errorMessage, int httpStatus)
{
    if (kind != CollectorRequestKind::Work || requestId != m_currentRequestId || requestId == 0)
        return;
    const QString serial = m_currentSerial;
    auto item = m_unfinishedTasks.find(serial);
    if (item == m_unfinishedTasks.end() || item->taskId != m_currentRequestTaskId)
        return;
    m_currentRequestId = 0;
    m_currentRequestTaskId.clear();

    const QJsonObject sites = payload.value(QStringLiteral("per_site")).toObject();
    for (const auto &site : sites)
    {
        const QString detail = site.toObject().value(QStringLiteral("detail")).toString();
        if (detail.contains(QStringLiteral("crawler_resource_paused"))
            || detail.contains(QStringLiteral("crawler_circuit_open")))
        {
            pause();
            if (payload.value(QStringLiteral("ok")).toBool())
                emit workFailed(serial, detail);
            break;
        }
    }

    QJsonObject data = payload.value(QStringLiteral("data")).toObject();
    if (!succeeded || !payload.value(QStringLiteral("ok")).toBool() || data.isEmpty())
    {
        const QString detail = errorMessage.isEmpty()
            ? payload.value(QStringLiteral("error")).toString(
                  QStringLiteral("Collector 请求失败（HTTP %1）").arg(httpStatus))
            : errorMessage;
        for (const auto &site : sites)
        {
            if (site.toObject().value(QStringLiteral("status")).toString() == QStringLiteral("Ambiguous"))
            {
                item->reviewReason = QStringLiteral("采集结果有歧义，请确认后重新提交");
                break;
            }
        }
        recordFailure(serial, detail);
        finishCurrent(serial, false);
        emit workFailed(serial, detail);
        return;
    }
    // Older AVBase extensions only return the IDs in per_site.avbase.
    QJsonObject avbase = payload.value(QStringLiteral("per_site")).toObject()
                             .value(QStringLiteral("avbase")).toObject();
    if (avbase.contains(QStringLiteral("status")))
    {
        avbase = avbase.value(QStringLiteral("ok")).toBool()
            ? avbase.value(QStringLiteral("data")).toObject()
            : QJsonObject{};
    }
    for (const QString &key : {QStringLiteral("fanza_video_id"), QStringLiteral("fanza_dvd_id"),
                               QStringLiteral("duga_id"), QStringLiteral("mgs_id")})
    {
        if (!data.value(key).toString().trimmed().isEmpty())
            continue;
        for (const QJsonValue &value : avbase.value(key + u's').toArray())
        {
            const QString id = value.toString().trimmed();
            if (!id.isEmpty())
            {
                data.insert(key, id);
                break;
            }
        }
    }
    item->interrupted = false;
    item->payload = data;
    if (!publishUnfinished())
    {
        finishCurrent(serial, false);
        return;
    }
    m_activeTasks[serial].state = CrawlWorkflowState::Persisting;
    const CrawlTaskSnapshot task = m_activeTasks.value(serial);
    const QueueItem captured = *item;
    emit taskStateChanged(task);
    dispatchResult(captured);
}

QString CrawlerScheduler::normalizedSerial(const QString &serialNumber)
{
    return CrawlTask::normalize(serialNumber);
}

void CrawlerScheduler::scheduleNext(int delayMilliseconds)
{
    if (m_paused || m_queue.isEmpty())
        return;
    if (delayMilliseconds < 0)
        delayMilliseconds = QRandomGenerator::global()->bounded(
            minimumIntervalMilliseconds, maximumIntervalMilliseconds + 1);
    if (m_taskStoreReady && m_unfinishedTasks.value(m_queue.head()).payload.isEmpty())
        delayMilliseconds = qMax<qint64>(delayMilliseconds,
            m_nextRequest - QDateTime::currentMSecsSinceEpoch());
    m_scheduleTimer.start(delayMilliseconds);
}

bool CrawlerScheduler::publishUnfinished()
{
    if (m_taskDatabase.isValid())
    {
        if (m_taskStoreReady && !m_currentSerial.isEmpty()
            && CrawlTaskRepository(m_taskDatabase).checkpoint(currentTask(), m_taskStoreError))
            return true;
        storeFailure();
        return false;
    }
    QStringList serials = m_unfinishedTasks.keys();
    serials.sort();
    emit unfinishedSerialsChanged(serials);
    return true;
}

void CrawlerScheduler::finishCurrent(const QString &serial, bool succeeded)
{
    if (serial != m_currentSerial || m_activeTasks.remove(serial) == 0)
        return;
    if (m_taskDatabase.isValid()) {
        auto &task = m_unfinishedTasks[serial];
        if (!succeeded) ++task.retryCount;
        if (succeeded) task.lastError.clear();
        task.status = succeeded ? "succeeded" : !task.reviewReason.isEmpty() ? "review"
                    : task.retryCount >= 3 ? "failed" : "retry";
        if (m_taskStoreReady) publishUnfinished();
        m_currentSerial.clear();
        m_currentRequestId = 0;
        m_currentRequestTaskId.clear();
        m_workFetchBusy = false;
        if (m_taskStoreReady) discover();
        emit queueChanged();
        return;
    }
    m_currentSerial.clear();
    m_currentRequestId = 0;
    m_currentRequestTaskId.clear();
    m_workFetchBusy = false;
    if (succeeded)
        m_unfinishedTasks.remove(serial);
    else
        ++m_unfinishedTasks[serial].retryCount;
    publishUnfinished();
    emit queueChanged();
    if (!m_paused && !m_queue.isEmpty())
    {
        if (m_prependPriorityTicks > 0)
        {
            --m_prependPriorityTicks;
            scheduleNext(0);
        }
        else
        {
            scheduleNext();
        }
    }
}

} // namespace darkeye
