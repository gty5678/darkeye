#include "crawler/CrawlerScheduler.h"

#include "crawler/CollectorClient.h"
#include "database/Transaction.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlError>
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
    connect(&m_scheduleTimer, &QTimer::timeout, this, &CrawlerScheduler::onScheduleTimeout);
    connect(m_collector, &CollectorClient::requestFinished, this,
            &CrawlerScheduler::onCollectorFinished);

    m_taskStoreReady = m_taskDatabase.isValid() && restoreTasks(unfinishedSerials);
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
    QSqlQuery query(m_taskDatabase);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS crawl_task ("
            "task_id TEXT PRIMARY KEY, position INTEGER NOT NULL, descriptor TEXT NOT NULL)"))
        || !query.exec(QStringLiteral("SELECT task_id, descriptor FROM crawl_task ORDER BY position")))
    {
        m_taskStoreError = query.lastError().text();
        return false;
    }
    while (query.next())
    {
        const auto stored = QJsonDocument::fromJson(query.value(1).toByteArray()).object();
        const QString serial = stored.value(QStringLiteral("serial")).toString();
        if (serial.isEmpty())
        {
            m_taskStoreError = QStringLiteral("采集任务记录无效");
            return false;
        }
        QSet<QString> fields;
        for (const auto &field : stored.value(QStringLiteral("fields")).toArray())
            fields.insert(field.toString());
        QueueItem item{serial, stored.value(QStringLiteral("gui")).toBool(), fields,
                       query.value(0).toString()};
        item.payload = stored.value(QStringLiteral("payload")).toObject();
        item.retryCount = stored.value(QStringLiteral("retries")).toInt();
        item.coverOnly = stored.value(QStringLiteral("cover_only")).toBool();
        item.reviewReason = stored.value(QStringLiteral("review")).toString();
        if (stored.value(QStringLiteral("update_mode")).toString() == QStringLiteral("selected")
            && fields.isEmpty())
            item.reviewReason = QStringLiteral("采集字段记录无效，请重新提交");
        item.state = item.payload.isEmpty() ? CrawlWorkflowState::Queued : CrawlWorkflowState::Persisting;
        m_unfinishedTasks.insert(serial, item);
        if (item.reviewReason.isEmpty())
            m_queue.enqueue(serial);
    }
    query.finish();
    bool imported = false;
    for (const QString &value : legacySerials)
    {
        const QString serial = normalizedSerial(value);
        if (serial.isEmpty() || m_unfinishedTasks.contains(serial))
            continue;
        QueueItem item{serial, false, {}, QUuid::createUuid().toString()};
        item.reviewReason = QStringLiteral("旧任务缺少字段范围，请重新提交");
        m_unfinishedTasks.insert(serial, item);
        imported = true;
    }
    return !imported || saveTasks();
}

bool CrawlerScheduler::saveTasks()
{
    Transaction transaction(m_taskDatabase, Transaction::Mode::Immediate);
    if (!transaction.isActive(&m_taskStoreError))
        return false;
    QSqlQuery query(m_taskDatabase);
    if (!query.exec(QStringLiteral("DELETE FROM crawl_task"))
        || !query.prepare(QStringLiteral("INSERT INTO crawl_task VALUES (?, ?, ?)")))
    {
        m_taskStoreError = query.lastError().text();
        return false;
    }
    QStringList ordered;
    if (!m_currentSerial.isEmpty() && m_unfinishedTasks.contains(m_currentSerial))
        ordered.append(m_currentSerial);
    ordered.append(m_queue);
    QStringList remaining = m_unfinishedTasks.keys();
    remaining.sort();
    QSet<QString> seen;
    int position = 0;
    ordered.append(remaining);
    for (const QString &serial : std::as_const(ordered))
    {
        if (seen.contains(serial))
            continue;
        seen.insert(serial);
        const QueueItem &item = m_unfinishedTasks[serial];
        QJsonArray fields;
        for (const QString &field : item.selectedFields)
            fields.append(field);
        const QJsonObject descriptor{
            {QStringLiteral("serial"), serial}, {QStringLiteral("gui"), item.withGui},
            {QStringLiteral("fields"), fields}, {QStringLiteral("payload"), item.payload},
            {QStringLiteral("update_mode"), item.selectedFields.isEmpty() ? QStringLiteral("all")
                                                                          : QStringLiteral("selected")},
            {QStringLiteral("state"), static_cast<int>(item.state)},
            {QStringLiteral("retries"), item.retryCount},
            {QStringLiteral("cover_only"), item.coverOnly},
            {QStringLiteral("review"), item.reviewReason},
        };
        query.bindValue(0, item.taskId);
        query.bindValue(1, position++);
        query.bindValue(2, QString::fromUtf8(QJsonDocument(descriptor).toJson(QJsonDocument::Compact)));
        if (!query.exec())
        {
            m_taskStoreError = query.lastError().text();
            return false;
        }
    }
    query.finish();
    return transaction.commit(&m_taskStoreError);
}

void CrawlerScheduler::enqueue(const QStringList &serialNumbers, bool withGui,
                               const QSet<QString> &selectedFields, bool prepend)
{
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
    if (clearQueue)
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
    QStringList suspended;
    for (const auto &item : m_unfinishedTasks)
    {
        if (m_queue.contains(item.serialNumber) || m_activeTasks.contains(item.serialNumber))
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
    item.state = item.payload.isEmpty() ? CrawlWorkflowState::Crawling : CrawlWorkflowState::Persisting;
    m_currentSerial = serial;
    if (!publishUnfinished())
    {
        m_currentSerial.clear();
        m_queue.prepend(serial);
        emit queueChanged();
        return;
    }
    m_lastScheduleMilliseconds = QDateTime::currentMSecsSinceEpoch();
    m_workFetchBusy = true;
    const CrawlTaskSnapshot task{serial, item.state, item.withGui, item.selectedFields};
    m_activeTasks.insert(serial, task);
    const QueueItem started = item;
    if (started.payload.isEmpty())
    {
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
    item->state = CrawlWorkflowState::Persisting;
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
    return serialNumber.trimmed();
}

void CrawlerScheduler::scheduleNext(int delayMilliseconds)
{
    if (m_paused || m_queue.isEmpty())
        return;
    if (delayMilliseconds < 0)
        delayMilliseconds = QRandomGenerator::global()->bounded(
            minimumIntervalMilliseconds, maximumIntervalMilliseconds + 1);
    m_scheduleTimer.start(delayMilliseconds);
}

bool CrawlerScheduler::publishUnfinished()
{
    if (m_taskDatabase.isValid())
    {
        if (m_taskStoreReady && saveTasks())
            return true;
        m_scheduleTimer.stop();
        m_paused = true;
        emit pausedChanged(true);
        emit taskStoreFailed(m_taskStoreError);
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
