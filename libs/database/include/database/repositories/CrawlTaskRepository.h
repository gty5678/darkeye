#pragma once

#include <QJsonObject>
#include <QSet>
#include <QSqlDatabase>
#include <QStringList>
#include <optional>

namespace darkeye
{
struct CrawlTask final
{
    QString serialNumber;
    bool withGui = false;
    QSet<QString> selectedFields;
    QString taskId;
    QJsonObject payload;
    int retryCount = 0;
    bool coverOnly = false;
    QString reviewReason;
    QString status = "queued";
    bool claimed = false;
    bool interrupted = false;
    bool confirmBeforeWrite = false;
    QString lastError;

    QJsonObject descriptor() const;
    static QString normalize(const QString &serial);
    static bool validFields(const QSet<QString> &fields);
};

class CrawlTaskRepository final
{
public:
    explicit CrawlTaskRepository(QSqlDatabase db) : m_db(db) {}
    // SchemaManager calls this inside the private v2 -> v3 migration transaction.
    bool importLegacyTable(QString &error);
    // Only the desktop executor, holding the queue lock, may recover running tasks.
    bool initialize(const QStringList &legacy, QString &error);
    bool ready(QString &error) const;
    QList<CrawlTask> list(bool pendingOnly, int limit, QString &error) const;
    std::optional<CrawlTask> find(const QString &id, QString &error) const;
    bool submit(CrawlTask &task, bool prepend, bool resubmit, QString &error);
    bool claim(const QString &id, QString &error);
    bool checkpoint(const CrawlTask &task, QString &error);
    bool cancel(const QString &id, QString &error);
    bool clear(const QStringList &ids, QString &error);
    bool retry(QString &error);
private:
    bool insert(const CrawlTask &task, bool prepend, QString &error);
    QSqlDatabase m_db;
};
} // namespace darkeye
