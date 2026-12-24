#include "database/repositories/CrawlTaskRepository.h"
#include "database/DatabaseMaintenanceService.h"
#include "database/Transaction.h"
#include "domain/SerialNumber.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace darkeye
{
namespace
{
bool execute(QSqlQuery &q, const QString &sql, const QVariantList &values, QString &error)
{
    if (q.prepare(sql)) {
        for (const auto &value : values)
            q.addBindValue(value);
        if (q.exec()) return true;
    }
    error = q.lastError().text();
    return false;
}

QString encode(const CrawlTask &task)
{
    return QString::fromUtf8(QJsonDocument(task.descriptor()).toJson(QJsonDocument::Compact));
}

CrawlTask decode(const QSqlQuery &q)
{
    const auto data = QJsonDocument::fromJson(q.value(1).toByteArray()).object();
    CrawlTask task;
    task.taskId = q.value(0).toString();
    task.serialNumber = CrawlTask::normalize(data["serial"].toString());
    task.withGui = data["gui"].toBool();
    for (const auto &value : data["fields"].toArray())
        task.selectedFields.insert(value.toString());
    task.payload = data["payload"].toObject();
    task.retryCount = data["retries"].toInt();
    task.coverOnly = data["cover_only"].toBool();
    task.reviewReason = data["review"].toString();
    task.confirmBeforeWrite = data["preview"].toBool();
    task.lastError = data["last_error"].toString();
    task.interrupted = data["interrupted"].toBool();
    task.status = q.value(2).toString();
    task.claimed = q.value(3).toBool();
    const auto mode = data["update_mode"].toString();
    if (task.reviewReason.isEmpty() && (!data["fields"].isArray() || !data["gui"].isBool()
        || !CrawlTask::validFields(task.selectedFields)
        || mode != (task.selectedFields.isEmpty() ? "all" : "selected")
        || (task.coverOnly && task.payload.isEmpty())))
        task.reviewReason = QStringLiteral("采集范围或进度不明确，请核对后重新提交");
    return task;
}

const QString columns = QStringLiteral("SELECT task_id, descriptor, status, claimed FROM crawl_queue ");
const QString pending = QStringLiteral("status IN ('queued','running','retry','review')");
}

QString CrawlTask::normalize(const QString &serial)
{
    return darkeye::serial::normalizeNumber(serial.trimmed().toUpper());
}

bool CrawlTask::validFields(const QSet<QString> &fields)
{
    static const QSet<QString> allowed{"cover","fanart","jp_title","cn_title","jp_story","cn_story",
        "director","release_date","runtime","actor","actress","tag","maker","label","series","hidden_info"};
    return allowed.contains(fields);
}

QJsonObject CrawlTask::descriptor() const
{
    QStringList names(selectedFields.begin(), selectedFields.end());
    names.sort();
    return {{"serial", serialNumber}, {"gui", withGui}, {"fields", QJsonArray::fromStringList(names)},
            {"update_mode", names.isEmpty() ? "all" : "selected"}, {"payload", payload},
            {"retries", retryCount}, {"cover_only", coverOnly}, {"review", reviewReason},
            {"interrupted", interrupted}, {"preview", confirmBeforeWrite}, {"last_error", lastError}};
}

bool CrawlTaskRepository::ready(QString &error) const
{
    QSqlQuery q(m_db);
    return execute(q, columns + "WHERE 0", {}, error);
}

bool CrawlTaskRepository::initialize(const QStringList &legacy, QString &error)
{
    QSqlQuery q(m_db);
    if (!execute(q, "SELECT type FROM sqlite_master WHERE name='crawl_task'", {}, error))
        return false;
    const auto oldType = q.next() ? q.value(0).toString() : QString{};
    q.finish();
    const bool migrating = oldType == "table";
    const bool upgrading = oldType == "view";
    if (upgrading && !ready(error)) return false;
    if (migrating || upgrading) {
        const auto backup = DatabaseMaintenanceService::createBackup(m_db,
            QFileInfo(m_db.databaseName()).dir().filePath("private_backup"), "before-crawl-queue");
        if (!backup.succeeded) {
            error = backup.message;
            return false;
        }
    }
    Transaction tx(m_db, Transaction::Mode::Immediate);
    if (!tx.isActive(&error)) return false;
    if (!execute(q, "CREATE TABLE IF NOT EXISTS crawl_queue (task_id TEXT PRIMARY KEY,"
                    "serial TEXT NOT NULL, position INTEGER NOT NULL, descriptor TEXT NOT NULL,"
                    "status TEXT NOT NULL CHECK(status IN ('queued','running','retry','review',"
                    "'succeeded','failed','cancelled')),claimed INTEGER NOT NULL DEFAULT 0,"
                    "updated INTEGER NOT NULL DEFAULT(unixepoch()))", {}, error)
        || !execute(q, "CREATE UNIQUE INDEX IF NOT EXISTS crawl_pending_serial ON crawl_queue(serial) WHERE "
                    + pending, {}, error))
        return false;
    if (!execute(q, "CREATE INDEX IF NOT EXISTS crawl_order ON crawl_queue(position)", {}, error)
        || !execute(q, "CREATE INDEX IF NOT EXISTS crawl_history ON crawl_queue(updated DESC) "
                        "WHERE status IN ('succeeded','failed','cancelled')", {}, error)
        || !execute(q, "CREATE TRIGGER IF NOT EXISTS crawl_trim AFTER UPDATE OF status ON crawl_queue "
                       "WHEN NEW.status IN ('succeeded','failed','cancelled') BEGIN "
                       "DELETE FROM crawl_queue WHERE rowid IN (SELECT rowid FROM crawl_queue "
                       "WHERE status IN ('succeeded','failed','cancelled') "
                       "ORDER BY updated DESC,rowid DESC LIMIT -1 OFFSET 500); END", {}, error))
        return false;
    if (migrating) {
        if (!execute(q, "SELECT task_id,descriptor,'queued',0 FROM crawl_task ORDER BY position,rowid", {}, error))
            return false;
        while (q.next()) {
            auto task = decode(q);
            if (task.taskId.isEmpty() || task.serialNumber.isEmpty()) {
                error = QStringLiteral("旧任务缺少 ID 或番号，已中止迁移");
                return false;
            }
            if (!task.payload.isEmpty() && !task.coverOnly && task.reviewReason.isEmpty())
                task.reviewReason = QStringLiteral("旧任务已有采集结果，请核对入库状态");
            if (!task.reviewReason.isEmpty()) task.status = "review";
            if (!insert(task, false, error)) return false;
        }
        if (q.lastError().isValid()) { error = q.lastError().text(); return false; }
        q.finish();
        if (!execute(q, "DROP TABLE crawl_task", {}, error)) return false;
    } else if (upgrading) {
        // The previous queue migration already imported these tasks. Never replay the archive.
        if (!execute(q, "DROP VIEW crawl_task", {}, error)
            || !execute(q, "DROP TABLE IF EXISTS crawl_task_legacy", {}, error))
            return false;
    }
    for (const auto &raw : legacy) {
        CrawlTask task;
        task.serialNumber = CrawlTask::normalize(raw);
        if (task.serialNumber.isEmpty()) continue;
        if (!execute(q, "SELECT 1 FROM crawl_queue WHERE serial=?", {task.serialNumber}, error)) return false;
        if (q.next()) continue;
        task.taskId = QUuid::createUuid().toString();
        task.status = "review";
        task.reviewReason = QStringLiteral("旧任务缺少字段范围，请重新提交");
        if (!insert(task, false, error)) return false;
    }
    // A private checkpoint may lag a committed public transaction. Reconcile by task ID.
    if (!execute(q, "UPDATE crawl_queue SET status='queued', descriptor=json_set(descriptor,"
                    "'$.interrupted',json('true')) WHERE status='running'", {}, error)
        || !execute(q, "UPDATE crawl_queue SET status='queued' WHERE status='retry'", {}, error))
        return false;
    return tx.commit(&error);
}

QList<CrawlTask> CrawlTaskRepository::list(bool pendingOnly, int limit, QString &error) const
{
    QSqlQuery q(m_db);
    const auto active = columns + "WHERE " + pending + " ORDER BY position,rowid";
    // Limit the two sections independently so recent completions never hide queued tasks.
    const auto sql = pendingOnly ? active
        : "SELECT * FROM (" + active + " LIMIT ?) UNION ALL SELECT * FROM (" + columns
          + "WHERE status IN ('succeeded','failed','cancelled') ORDER BY updated DESC,rowid DESC LIMIT ?)";
    if (!execute(q, sql, pendingOnly ? QVariantList{} : QVariantList{limit, limit}, error))
        return {};
    QList<CrawlTask> tasks;
    while (q.next()) {
        auto task = decode(q);
        if (task.serialNumber.isEmpty() || task.taskId.isEmpty()) {
            error = QStringLiteral("任务记录损坏");
            return {};
        }
        tasks.append(task);
    }
    if (q.lastError().isValid()) error = q.lastError().text();
    return tasks;
}

std::optional<CrawlTask> CrawlTaskRepository::find(const QString &id, QString &error) const
{
    QSqlQuery q(m_db);
    if (!execute(q, columns + "WHERE task_id=?", {id}, error) || !q.next()) return {};
    return decode(q);
}

bool CrawlTaskRepository::insert(const CrawlTask &task, bool prepend, QString &error)
{
    QSqlQuery q(m_db);
    const QString position = prepend ? "min(position)-1" : "max(position)+1";
    return execute(q, "INSERT INTO crawl_queue(task_id,serial,descriptor,status,position) "
                      "SELECT ?,?,?,?,coalesce(" + position + ",0) FROM crawl_queue",
                   {task.taskId, task.serialNumber, encode(task), task.status}, error);
}

bool CrawlTaskRepository::submit(CrawlTask &task, bool prepend, bool resubmit, QString &error)
{
    task.serialNumber = CrawlTask::normalize(task.serialNumber);
    if (task.serialNumber.isEmpty() || !CrawlTask::validFields(task.selectedFields)) {
        error = "INVALID_PARAMS";
        return false;
    }
    Transaction tx(m_db, Transaction::Mode::Immediate);
    if (!tx.isActive(&error)) return false;
    QSqlQuery q(m_db);
    if (!execute(q, columns + "WHERE serial=? AND " + pending, {task.serialNumber}, error)) return false;
    if (q.next()) {
        auto prior = decode(q);
        q.finish();
        if (resubmit && prior.status == "review") {
            if (!execute(q, "UPDATE crawl_queue SET status='cancelled',updated=unixepoch() WHERE task_id=?",
                         {prior.taskId}, error)) return false;
        } else {
            if (prior.withGui != task.withGui || prior.confirmBeforeWrite != task.confirmBeforeWrite
                || prior.selectedFields != task.selectedFields) {
                error = "CONFLICT";
                return false;
            }
            task = prior;
            if (resubmit && task.status == "retry") {
                if (!execute(q, "UPDATE crawl_queue SET status='queued' WHERE task_id=?", {task.taskId}, error))
                    return false;
                task.status = "queued";
            }
            if (prepend && task.status == "queued"
                && !execute(q, "UPDATE crawl_queue SET position=(SELECT min(position)-1 FROM crawl_queue) "
                               "WHERE task_id=?", {task.taskId}, error)) return false;
            return tx.commit(&error);
        }
    }
    task.taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return insert(task, prepend, error) && tx.commit(&error);
}

bool CrawlTaskRepository::claim(const QString &id, QString &error)
{
    Transaction tx(m_db, Transaction::Mode::Immediate);
    if (!tx.isActive(&error)) return false;
    QSqlQuery q(m_db);
    if (!execute(q, "UPDATE crawl_queue SET status='running',claimed=1,updated=unixepoch() "
                    "WHERE task_id=? AND status='queued' AND task_id=(SELECT task_id FROM crawl_queue "
                    "WHERE status='queued' ORDER BY position,rowid LIMIT 1)", {id}, error))
        return false;
    return q.numRowsAffected() == 1 && tx.commit(&error);
}

bool CrawlTaskRepository::checkpoint(const CrawlTask &task, QString &error)
{
    QSqlQuery q(m_db);
    if (!execute(q, "UPDATE crawl_queue SET status=?,descriptor=?,updated=unixepoch() "
                    "WHERE task_id=? AND status='running'", {task.status, encode(task), task.taskId}, error))
        return false;
    if (q.numRowsAffected() == 1) return true;
    error = QStringLiteral("任务状态已变化");
    return false;
}

bool CrawlTaskRepository::cancel(const QString &id, QString &error)
{
    QSqlQuery q(m_db);
    return execute(q, "UPDATE crawl_queue SET status='cancelled',updated=unixepoch() "
                      "WHERE task_id=? AND status='queued' AND claimed=0", {id}, error)
        && q.numRowsAffected() == 1;
}

bool CrawlTaskRepository::clear(const QStringList &ids, QString &error)
{
    Transaction tx(m_db, Transaction::Mode::Immediate);
    if (!tx.isActive(&error)) return false;
    QSqlQuery q(m_db);
    for (const auto &id : ids)
        if (!execute(q, "UPDATE crawl_queue SET status='cancelled',updated=unixepoch() "
                        "WHERE task_id=? AND status IN ('queued','retry','review')", {id}, error))
            return false;
    return tx.commit(&error);
}

bool CrawlTaskRepository::retry(QString &error)
{
    QSqlQuery q(m_db);
    return execute(q, "UPDATE crawl_queue SET status='queued' WHERE status='retry'", {}, error);
}
} // namespace darkeye
