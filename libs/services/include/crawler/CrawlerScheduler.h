#pragma once

#include "database/repositories/CrawlTaskRepository.h"
#include <QLockFile>
#include <memory>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QQueue>
#include <QSet>
#include <QSqlDatabase>
#include <QString>
#include <QTimer>
#include <QUrl>

namespace darkeye
{

class CollectorClient;
enum class CollectorRequestKind;

enum class CrawlWorkflowState
{
    Queued,
    Crawling,
    Persisting,
};

struct CrawlTaskSnapshot final
{
    QString serialNumber;
    CrawlWorkflowState state = CrawlWorkflowState::Queued;
    bool withGui = false;
    QSet<QString> selectedFields;
};

class CrawlerScheduler final : public QObject
{
    Q_OBJECT

public:
    explicit CrawlerScheduler(QUrl workApiBaseUrl, const QStringList &unfinishedSerials = {},
                              QObject *parent = nullptr, QSqlDatabase taskDatabase = {});

    void enqueue(const QStringList &serialNumbers, bool withGui = false,
                 const QSet<QString> &selectedFields = {}, bool prepend = false);
    void pause(bool clearQueue = false);
    void resume();
    void complete(const QString &serialNumber, bool succeeded);
    void recordFailure(const QString &serialNumber, const QString &reason);
    void requireReview(const QString &serialNumber, const QString &reason);
    [[nodiscard]] CrawlTask currentTask() const { return m_unfinishedTasks.value(m_currentSerial); }
    void checkpointCover(const QString &serialNumber);
    [[nodiscard]] bool hasTaskStore() const noexcept;

    [[nodiscard]] bool isPaused() const noexcept;
    [[nodiscard]] bool canRetryIdleTasks() const;
    [[nodiscard]] int queuedCount() const noexcept;
    [[nodiscard]] QStringList pendingSerials() const;
    [[nodiscard]] QList<CrawlTaskSnapshot> activeTasks() const;

signals:
    void backgroundWorkSubmitted(const QString &serialNumber);
    void queueChanged();
    void taskStoreFailed(const QString &errorMessage);
    void coverRetryRequested(const QString &serialNumber, const QJsonObject &data);
    void pausedChanged(bool paused);
    void unfinishedSerialsChanged(const QStringList &serialNumbers);
    void taskStateChanged(const darkeye::CrawlTaskSnapshot &task);
    void workFetched(const QString &serialNumber, const QJsonObject &data,
                     const QSet<QString> &selectedFields, bool withGui);
    void workFailed(const QString &serialNumber, const QString &errorMessage);

private:
    void onScheduleTimeout();
    void onCollectorFinished(quint64 requestId, CollectorRequestKind kind, bool succeeded,
                             const QJsonObject &payload, const QString &errorMessage,
                             int httpStatus);

    using QueueItem = CrawlTask;
    bool refreshQueue();
    void discover();
    void storeFailure();
    std::unique_ptr<QLockFile> m_executorLock;
    QTimer m_discoveryTimer;
    qint64 m_nextRequest = 0;

    [[nodiscard]] static QString normalizedSerial(const QString &serialNumber);
    void scheduleNext(int delayMilliseconds = -1);
    bool publishUnfinished();
    bool restoreTasks(const QStringList &legacySerials);

    void dispatchResult(const QueueItem &item);
    void finishCurrent(const QString &serialNumber, bool succeeded);

    CollectorClient *m_collector = nullptr;
    QQueue<QString> m_queue;
    QHash<QString, CrawlTaskSnapshot> m_activeTasks;
    QHash<QString, QueueItem> m_unfinishedTasks;
    QSqlDatabase m_taskDatabase;
    bool m_taskStoreReady = false;
    QString m_taskStoreError;
    QTimer m_scheduleTimer;
    qint64 m_lastScheduleMilliseconds = 0;
    int m_prependPriorityTicks = 0;
    bool m_paused = false;
    bool m_workFetchBusy = false;
    QString m_currentSerial;
    quint64 m_currentRequestId = 0;
    QString m_currentRequestTaskId;
};

} // namespace darkeye

Q_DECLARE_METATYPE(darkeye::CrawlWorkflowState)
Q_DECLARE_METATYPE(darkeye::CrawlTaskSnapshot)
