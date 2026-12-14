#include "CaptureCoordinator.h"
#include "http/LocalApiServer.h"

namespace darkeye
{
CaptureCoordinator::CaptureCoordinator(QSqlDatabase publicDb, QSqlDatabase privateDb,
                                       const settings::Paths &paths, DataChangeNotifier &changes, QObject *parent)
    : QObject(parent), m_changes(changes), m_settingsFile(paths.settingsFile())
{
    CrawlerSettings crawlerSettings = settings::crawler(m_settingsFile);
    m_crawlerScheduler = new CrawlerScheduler(
        crawlerSettings.workApiBaseUrl, crawlerSettings.unfinishedSerials, this, privateDb);
    if (m_crawlerScheduler->hasTaskStore() && !crawlerSettings.unfinishedSerials.isEmpty())
    {
        crawlerSettings.unfinishedSerials.clear();
        settings::saveCrawler(crawlerSettings, m_settingsFile);
    }
    m_crawlerPersistence = new CrawlerPersistenceService(
        publicDb.databaseName(), paths.workCoverDirectory(),
        crawlerSettings.coverFetchApiUrl, this);
    m_backgroundActressSync = new ActressSyncService(
        publicDb, crawlerSettings.actressApiBaseUrl, paths.actressImageDirectory(),
        crawlerSettings.coverFetchApiUrl, this);
    connect(m_crawlerScheduler, &CrawlerScheduler::coverRetryRequested,
            m_crawlerPersistence, &CrawlerPersistenceService::persistCover);
    connect(m_crawlerPersistence, &CrawlerPersistenceService::coverDownloadStarted,
            m_crawlerScheduler, &CrawlerScheduler::checkpointCover);
    connect(m_crawlerScheduler, &CrawlerScheduler::workFetched, this,
            [this](const QString &serial, const QJsonObject &payload,
                   const QSet<QString> &fields, bool withGui)
            {
                if (!withGui)
                {
                    m_crawlerPersistence->persist(serial, payload, fields);
                    return;
                }
                emit previewRequested(serial, payload, fields);
            });
    connect(m_crawlerPersistence, &CrawlerPersistenceService::finished, this,
            [this](const QString &serial, bool succeeded, const QString &errorMessage)
            {
                if (!succeeded && errorMessage.contains(QStringLiteral("UNIQUE constraint failed"),
                                                         Qt::CaseInsensitive))
                    m_crawlerScheduler->requireReview(serial, QStringLiteral("数据冲突，请确认后重新提交"));
                if (!succeeded)
                    emit persistenceFailed(serial, errorMessage);
                m_crawlerScheduler->complete(serial, succeeded);
            });
    connect(m_crawlerPersistence, &CrawlerPersistenceService::workPersisted, this,
            [this] { m_changes.publish(WorkspaceChanges(TagsChanged) | ReferencesChanged); });
    connect(m_crawlerPersistence, &CrawlerPersistenceService::worksChanged,
            this, [this] { m_changes.publish(WorksChanged); });
    connect(m_crawlerPersistence, &CrawlerPersistenceService::actressesChanged,
            this, [this] { m_changes.publish(ActressesChanged); });
    connect(m_crawlerPersistence, &CrawlerPersistenceService::actorsChanged,
            this, [this] { m_changes.publish(ActorsChanged); });
    connect(m_backgroundActressSync, &ActressSyncService::actressesChanged,
            this, [this] { m_changes.publish(ActressesChanged); });
    connect(m_crawlerPersistence, &CrawlerPersistenceService::actressesCreated, this,
            &CaptureCoordinator::enqueueActressSyncs);
    connect(m_backgroundActressSync, &ActressSyncService::finished, this,
            [this](const ActressSyncResult &result)
            {
                m_pendingActressSyncIds.remove(result.actressId);
                if (!result.succeeded && !result.errorMessage.isEmpty())
                    qWarning() << "Automatic actress enrichment failed" << result.actressId
                               << result.errorMessage;
                startNextActressSync();
            });
    connect(&m_navigation, &CollectorNavigationClient::navigationFailed, this, &CaptureCoordinator::navigationFailed);
}

void CaptureCoordinator::attach(LocalApiServer &api)
{
    if (m_stopped) return;
    disconnect(m_submission);
    m_submission = connect(&api, &LocalApiServer::captureOneReceived, this, [this](const QString &serial) {
        if (!m_stopped) m_crawlerScheduler->enqueue({serial});
    });
}

void CaptureCoordinator::stop()
{
    if (m_stopped) return;
    m_stopped = true;
    disconnect(m_submission);
    // Preserve unfinished tasks for the next process, including cover checkpoints.
    m_crawlerScheduler->pause();
    m_pendingActressSyncs.clear();
    m_pendingActressSyncIds.clear();
}

void CaptureCoordinator::openManualActressCapture(qint64 id, const QUrl &url)
{
    if (!m_stopped) m_navigation.openActress(settings::crawler(m_settingsFile).workApiBaseUrl, id, url);
}

void CaptureCoordinator::startNextActressSync()
{
    if (m_stopped || m_backgroundActressSync->isBusy())
        return;
    while (!m_pendingActressSyncs.isEmpty())
    {
        const qint64 actressId = m_pendingActressSyncs.dequeue();
        if (m_backgroundActressSync->start(actressId))
            return;
        // No valid Japanese name or an unavailable endpoint: do not leave the
        // id permanently blocked from future enrichment attempts.
        m_pendingActressSyncIds.remove(actressId);
    }
}

void CaptureCoordinator::enqueueActressSyncs(const QList<qint64> &actressIds)
{
    if (m_stopped) return;
    for (const qint64 actressId : actressIds)
    {
        if (actressId > 0 && !m_pendingActressSyncIds.contains(actressId))
        {
            m_pendingActressSyncIds.insert(actressId);
            m_pendingActressSyncs.enqueue(actressId);
        }
    }
    startNextActressSync();
}

} // namespace darkeye
