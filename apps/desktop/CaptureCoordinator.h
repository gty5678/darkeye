#pragma once

#include "DataChangeNotifier.h"
#include "services/graph/GraphManager.h"
#include "crawler/CrawlerScheduler.h"
#include "crawler/CollectorNavigationClient.h"
#include "services/capture/ActressSyncService.h"
#include "services/capture/CrawlerPersistenceService.h"
#include "settings/Paths.h"

namespace darkeye
{
class LocalApiServer;

class CaptureCoordinator final : public QObject
{
    Q_OBJECT
public:
    CaptureCoordinator(QSqlDatabase publicDb, QSqlDatabase privateDb, const settings::Paths &paths,
                       QObject *parent = nullptr);
    void attach(LocalApiServer &api);
    void stop();
    void enqueueActressSyncs(const QList<qint64> &ids);
    void openManualActressCapture(qint64 id, const QUrl &url);

    CrawlerScheduler &scheduler() const { return *m_crawlerScheduler; }
    CrawlerPersistenceService &persistence() const { return *m_crawlerPersistence; }

signals:
    void confirmationRequested(const QString &serial, const QJsonObject &payload, const QSet<QString> &fields);
    void previewRequested(const QString &serial, const QJsonObject &payload, const QSet<QString> &fields);
    void persistenceFailed(const QString &serial, const QString &error);
    void navigationFailed();

private:
    void startNextActressSync();
    QString m_settingsFile;
    CrawlerScheduler *m_crawlerScheduler;
    CrawlerPersistenceService *m_crawlerPersistence;
    ActressSyncService *m_backgroundActressSync;
    CollectorNavigationClient m_navigation;
    QQueue<qint64> m_pendingActressSyncs;
    QSet<qint64> m_pendingActressSyncIds;
    QMetaObject::Connection m_submission;
    bool m_stopped = false;
};

class DesktopRuntime final : public QObject
{
public:
    DesktopRuntime(QSqlDatabase publicDb, QSqlDatabase privateDb, const settings::Paths &paths,
                   QObject *parent = nullptr)
        : QObject(parent), changes(this), graph(publicDb, privateDb, this),
          capture(publicDb, privateDb, paths, this)
    {
        changes.observe(publicDb, privateDb);
        changes.connectGraph(&graph);
    }

    ~DesktopRuntime() override { capture.stop(); }

    DataChangeNotifier changes;
    graph::GraphManager graph;
    CaptureCoordinator capture;
};
} // namespace darkeye
