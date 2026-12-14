#include "database/GraphRepository.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSqlRecord>
#include <QStringList>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>

#include <utility>

namespace darkeye::graph {
namespace {

bool execute(QSqlQuery &query, const QString &statement, QString *errorMessage)
{
    if (query.exec(statement)) {
        return true;
    }
    if (errorMessage != nullptr) {
        *errorMessage = query.lastError().text();
    }
    return false;
}

bool readFailed(const QSqlQuery &query, QString *errorMessage)
{
    if (!query.lastError().isValid()) return false;
    if (errorMessage) *errorMessage = query.lastError().text();
    return true;
}

QString workNodeId(qint64 workId)
{
    return QStringLiteral("w%1").arg(workId);
}

QString actressNodeId(qint64 actressId)
{
    return QStringLiteral("a%1").arg(actressId);
}

GraphNode seriesCenter(qint64 seriesId, const QString &name)
{
    const QString trimmed = name.trimmed();
    const QString label = trimmed.isEmpty()
        ? QCoreApplication::translate("Darkeye", "系列 %1").arg(seriesId) : trimmed;
    return {seriesCenterId(seriesId), label, QStringLiteral("series")};
}

void removeEmptySeriesCenters(GraphStore &store, const QSet<QString> &centers)
{
    for (const auto &id : centers) {
        const auto index = store.indexOf(id);
        if (index && store.neighborCount(*index) == 0) store.removeNode(id);
    }
}

} // namespace

GraphRepository::GraphRepository(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase)
    : m_publicDatabase(std::move(publicDatabase)), m_privateDatabase(std::move(privateDatabase))
{
}

bool GraphRepository::load(GraphStore &store, QString *errorMessage) const
{
    if (!m_publicDatabase.isOpen()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("公共数据库尚未打开。");
        }
        return false;
    }

    QVector<GraphNode> nodes;
    QVector<GraphEdge> edges;
    QHash<QString, QString> workNodeBySerial;
    QSet<qint64> seriesSeen;

    QSqlQuery actressQuery(m_publicDatabase);
    if (!execute(actressQuery, QStringLiteral(
            "SELECT a.actress_id, COALESCE("
            "(SELECT n.cn FROM actress_name n WHERE n.actress_id=a.actress_id "
            " AND n.cn IS NOT NULL AND n.cn<>'' LIMIT 1), "
            "(SELECT n.jp FROM actress_name n WHERE n.actress_id=a.actress_id "
            " AND n.jp IS NOT NULL AND n.jp<>'' LIMIT 1), '') "
            "FROM actress a"), errorMessage)) {
        return false;
    }
    while (actressQuery.next()) {
        const qint64 actressId = actressQuery.value(0).toLongLong();
        const QString id = actressNodeId(actressId);
        nodes.append({id, actressQuery.value(1).toString().trimmed().isEmpty()
                               ? id : actressQuery.value(1).toString(),
                      QStringLiteral("actress")});
    }

    QSqlQuery workQuery(m_publicDatabase);
    if (!execute(workQuery, QStringLiteral(
            "SELECT w.work_id, w.serial_number, w.notes, w.series_id, "
            "COALESCE(NULLIF(TRIM(s.cn_name), ''), s.jp_name) FROM work w "
            "LEFT JOIN series s ON s.series_id=w.series_id WHERE IFNULL(w.is_deleted, 0)=0"), errorMessage)) {
        return false;
    }
    struct WorkNote { QString sourceId; QString notes; };
    QVector<WorkNote> notes;
    while (workQuery.next()) {
        const qint64 workId = workQuery.value(0).toLongLong();
        const QString serial = workQuery.value(1).toString();
        const QString id = workNodeId(workId);
        nodes.append({id, serial.isEmpty() ? id : serial, QStringLiteral("work")});
        if (!serial.isEmpty()) {
            workNodeBySerial.insert(serial, id);
        }
        notes.append({id, workQuery.value(2).toString()});
        bool seriesOk = false;
        const qint64 seriesId = workQuery.value(3).toLongLong(&seriesOk);
        if (seriesOk && seriesId > 1) {
            if (!seriesSeen.contains(seriesId)) {
                seriesSeen.insert(seriesId);
                nodes.append(seriesCenter(seriesId, workQuery.value(4).toString()));
            }
            edges.append({id, seriesCenterId(seriesId), QStringLiteral("series")});
        }
    }

    QSqlQuery relationQuery(m_publicDatabase);
    if (!execute(relationQuery, QStringLiteral(
            "SELECT relation.work_id, relation.actress_id "
            "FROM work_actress_relation relation "
            "JOIN work ON work.work_id=relation.work_id "
            "WHERE IFNULL(work.is_deleted, 0)=0"), errorMessage)) {
        return false;
    }
    while (relationQuery.next()) {
        edges.append({workNodeId(relationQuery.value(0).toLongLong()),
                      actressNodeId(relationQuery.value(1).toLongLong()),
                      QStringLiteral("cast")});
    }

    static const QRegularExpression wikilink(
        QStringLiteral(R"(\[\[([^\]|]+)(?:\|[^\]]*)?\]\])"));
    for (const WorkNote &work : notes) {
        auto links = wikilink.globalMatch(work.notes);
        while (links.hasNext()) {
            const QString targetSerial = links.next().captured(1).trimmed();
            const auto target = workNodeBySerial.constFind(targetSerial);
            if (target != workNodeBySerial.cend() && *target != work.sourceId) {
                edges.append({work.sourceId, *target, QStringLiteral("reference")});
            }
        }
    }

    if (readFailed(actressQuery, errorMessage) || readFailed(workQuery, errorMessage)
        || readFailed(relationQuery, errorMessage)) return false;
    store = GraphStore(projectionRules());
    store.replace(nodes, edges);
    return true;
}

bool GraphRepository::syncWork(GraphStore &store, qint64 workId, QString *errorMessage) const
{
    WorkPatch patch;
    if (!readWork(patch, workId, errorMessage)) return false;
    patch.apply(store);
    return true;
}

bool GraphRepository::readWork(WorkPatch &patch, qint64 workId, QString *errorMessage) const
{
    if (!m_publicDatabase.isOpen()) {
        if (errorMessage) *errorMessage = QStringLiteral("公共数据库尚未打开。");
        return false;
    }
    const QString sourceId = workNodeId(workId);
    QSqlQuery workQuery(m_publicDatabase);
    workQuery.prepare(QStringLiteral(
        "SELECT w.serial_number, w.notes, w.series_id, IFNULL(w.is_deleted, 0), "
        "COALESCE(NULLIF(TRIM(s.cn_name), ''), s.jp_name) FROM work w "
        "LEFT JOIN series s ON s.series_id=w.series_id WHERE w.work_id=?"));
    workQuery.addBindValue(workId);
    if (!workQuery.exec()) {
        if (errorMessage != nullptr) {
            *errorMessage = workQuery.lastError().text();
        }
        return false;
    }
    patch = {sourceId, {}, {}};
    if (!workQuery.next()) return !readFailed(workQuery, errorMessage);
    if (workQuery.value(3).toInt() != 0) return true;

    const QString serial = workQuery.value(0).toString();
    const QString notes = workQuery.value(1).toString();
    bool seriesOk = false;
    const qint64 seriesId = workQuery.value(2).toLongLong(&seriesOk);
    const QString label = serial.isEmpty() ? sourceId : serial;
    QVector<GraphNode> nodes{{sourceId, label, QStringLiteral("work")}};
    QVector<GraphEdge> edges;

    QSqlQuery castQuery(m_publicDatabase);
    castQuery.prepare(QStringLiteral(
        "SELECT a.actress_id, COALESCE("
        "(SELECT n.cn FROM actress_name n WHERE n.actress_id=a.actress_id "
        " AND n.cn IS NOT NULL AND n.cn<>'' LIMIT 1), "
        "(SELECT n.jp FROM actress_name n WHERE n.actress_id=a.actress_id "
        " AND n.jp IS NOT NULL AND n.jp<>'' LIMIT 1), '') "
        "FROM work_actress_relation relation "
        "JOIN actress a ON a.actress_id=relation.actress_id "
        "WHERE relation.work_id=?"));
    castQuery.addBindValue(workId);
    if (!castQuery.exec()) {
        if (errorMessage != nullptr) {
            *errorMessage = castQuery.lastError().text();
        }
        return false;
    }
    while (castQuery.next()) {
        const QString actressId = actressNodeId(castQuery.value(0).toLongLong());
        const QString name = castQuery.value(1).toString();
        nodes.append({actressId, name.trimmed().isEmpty() ? actressId : name,
                      QStringLiteral("actress")});
        edges.append({sourceId, actressId, QStringLiteral("cast")});
    }

    static const QRegularExpression wikilink(
        QStringLiteral(R"(\[\[([^\]|]+)(?:\|[^\]]*)?\]\])"));
    if (readFailed(castQuery, errorMessage)) return false;
    auto links = wikilink.globalMatch(notes);
    while (links.hasNext()) {
        const QString targetSerial = links.next().captured(1).trimmed();
        QSqlQuery targetQuery(m_publicDatabase);
        targetQuery.prepare(QStringLiteral(
            "SELECT work_id, serial_number FROM work "
            "WHERE serial_number=? AND IFNULL(is_deleted, 0)=0 LIMIT 1"));
        targetQuery.addBindValue(targetSerial);
        if (!targetQuery.exec()) {
            if (errorMessage != nullptr) {
                *errorMessage = targetQuery.lastError().text();
            }
            return false;
        }
        if (!targetQuery.next()) {
            if (readFailed(targetQuery, errorMessage)) return false;
            continue;
        }
        const QString targetId = workNodeId(targetQuery.value(0).toLongLong());
        if (targetId == sourceId) {
            continue;
        }
        const QString targetLabel = targetQuery.value(1).toString();
        nodes.append({targetId, targetLabel.isEmpty() ? targetId : targetLabel,
                      QStringLiteral("work")});
        edges.append({sourceId, targetId, QStringLiteral("reference")});
    }

    // Re-resolve incoming links against the current serial, including restored works.
    if (!serial.isEmpty()) {
        QSqlQuery incoming(m_publicDatabase);
        incoming.prepare(QStringLiteral(
            "SELECT work_id, serial_number, notes FROM work "
            "WHERE work_id<>? AND IFNULL(is_deleted, 0)=0 AND instr(notes, ?) > 0"));
        incoming.addBindValue(workId);
        incoming.addBindValue(serial);
        if (!incoming.exec()) {
            if (errorMessage != nullptr) {
                *errorMessage = incoming.lastError().text();
            }
            return false;
        }
        while (incoming.next()) {
            auto references = wikilink.globalMatch(incoming.value(2).toString());
            while (references.hasNext()) {
                if (references.next().captured(1).trimmed() == serial) {
                    const QString id = workNodeId(incoming.value(0).toLongLong());
                    const QString incomingLabel = incoming.value(1).toString();
                    nodes.append({id, incomingLabel.isEmpty() ? id : incomingLabel,
                                  QStringLiteral("work")});
                    edges.append({id, sourceId, QStringLiteral("reference")});
                    break;
                }
            }
        }
        if (readFailed(incoming, errorMessage)) return false;
    }

    if (seriesOk && seriesId > 1) {
        QSqlQuery seriesQuery(m_publicDatabase);
        seriesQuery.prepare(QStringLiteral(
            "SELECT work_id, serial_number FROM work "
            "WHERE series_id=? AND IFNULL(is_deleted, 0)=0 ORDER BY work_id"));
        seriesQuery.addBindValue(seriesId);
        if (!seriesQuery.exec()) {
            if (errorMessage != nullptr) {
                *errorMessage = seriesQuery.lastError().text();
            }
            return false;
        }
        const auto center = seriesCenter(seriesId, workQuery.value(4).toString());
        nodes.append(center);
        while (seriesQuery.next()) {
            const QString id = workNodeId(seriesQuery.value(0).toLongLong());
            const QString seriesLabel = seriesQuery.value(1).toString();
            nodes.append({id, seriesLabel.isEmpty() ? id : seriesLabel, QStringLiteral("work")});
            edges.append({id, center.id, QStringLiteral("series")});
        }
        if (readFailed(seriesQuery, errorMessage)) return false;
    }

    patch.nodes = std::move(nodes);
    patch.edges = std::move(edges);
    return true;
}

void GraphRepository::WorkPatch::apply(GraphStore &store) const
{
    const auto sourceIndex = store.indexOf(sourceId);
    const auto previousEdges = sourceIndex ? store.incidentEdges(*sourceIndex) : QVector<GraphEdge>{};
    QSet<QString> previousCenters;
    for (const auto &edge : previousEdges) {
        const QString &other = edge.sourceId == sourceId ? edge.targetId : edge.sourceId;
        if (isSeriesCenter(other)) previousCenters.insert(other);
    }
    if (nodes.isEmpty()) {
        store.removeNode(sourceId);
        removeEmptySeriesCenters(store, previousCenters);
        return;
    }
    for (const GraphEdge &edge : previousEdges) {
        if (edge.type == QStringLiteral("cast") || edge.type == QStringLiteral("series")
            || store.rules().isDirected(edge.type)) {
            store.removeEdge(edge);
        }
    }
    for (const GraphNode &node : nodes) {
        store.upsertNode(node);
    }
    for (const GraphEdge &edge : edges) {
        if (isSeriesCenter(edge.targetId) && edge.sourceId != sourceId) {
            // A sibling may already have moved in the database while its refresh is queued.
            for (const auto &existing : store.incidentEdges(*store.indexOf(edge.sourceId))) {
                const QString &other = existing.sourceId == edge.sourceId
                    ? existing.targetId : existing.sourceId;
                if (other != edge.targetId && isSeriesCenter(other)) {
                    store.removeEdge(existing);
                    previousCenters.insert(other);
                }
            }
        }
        store.upsertEdge(edge);
    }
    removeEmptySeriesCenters(store, previousCenters);
}

QSet<QString> GraphRepository::favoriteWorkNodeIds(QString *errorMessage) const
{
    QSet<QString> result;
    if (!m_privateDatabase.isOpen()) {
        return result;
    }
    QSqlQuery query(m_privateDatabase);
    if (!execute(query, QStringLiteral("SELECT work_id FROM favorite_work "
                                      "WHERE work_id IS NOT NULL"), errorMessage)) {
        return {};
    }
    while (query.next()) {
        result.insert(workNodeId(query.value(0).toLongLong()));
    }
    return result;
}

QString GraphRepository::imagePathForNode(const QString &nodeId, const QString &coverDirectory) const
{
    if (!m_publicDatabase.isOpen() || nodeId.size() < 2) return {};

    bool ok = false;
    const qint64 id = nodeId.mid(1).toLongLong(&ok);
    if (!ok || id <= 0) return {};

    QSqlQuery query(m_publicDatabase);
    const bool isWork = nodeId.startsWith(QLatin1Char('w'));
    if (isWork) {
        query.prepare(QStringLiteral("SELECT * FROM work WHERE work_id=?"));
    } else if (nodeId.startsWith(QLatin1Char('a'))) {
        query.prepare(QStringLiteral("SELECT image_urlA FROM actress WHERE actress_id=?"));
    } else {
        return {};
    }
    query.addBindValue(id);
    if (!query.exec() || !query.next()) return {};
    if (!isWork) return query.value(0).toString().trimmed();

    const auto record = query.record();
    const QString alternate = record.value(QStringLiteral("image2_url")).toString().trimmed();
    if (!alternate.isEmpty() && (coverDirectory.isEmpty()
        || QFileInfo(QDir(coverDirectory).filePath(alternate)).isFile()))
        return alternate;
    return record.value(QStringLiteral("image_url")).toString().trimmed();
}

} // namespace darkeye::graph
