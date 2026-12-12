#include "database/repositories/WorkRepository.h"
#include "QuerySql.h"
#include "domain/Person.h"

#include "database/Transaction.h"
#include "database/repositories/ReferenceRepository.h"
#include "settings/Settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariantList>

namespace
{

bool saveFanart(QSqlDatabase database, qint64 workId, const QString &json, QString *errorMessage)
{
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
    if (!json.trimmed().isEmpty() && !document.isArray())
    {
        if (errorMessage)
            *errorMessage = QStringLiteral("剧照 JSON 无效");
        return false;
    }

    QSqlQuery existing(database);
    existing.prepare(QStringLiteral("SELECT fanart_id FROM work_fanart WHERE work_id=?"));
    existing.addBindValue(workId);
    if (!existing.exec())
    {
        if (errorMessage)
            *errorMessage = existing.lastError().text();
        return false;
    }
    QSet<qint64> remaining;
    while (existing.next())
        remaining.insert(existing.value(0).toLongLong());
    if (existing.lastError().isValid())
    {
        if (errorMessage)
            *errorMessage = existing.lastError().text();
        return false;
    }
    existing.finish();

    QSqlQuery update(database), insert(database), remove(database);
    update.prepare(QStringLiteral("UPDATE work_fanart SET position=?, url=NULLIF(?,''), "
                                  "local_file=NULLIF(?,'') WHERE fanart_id=?"));
    insert.prepare(QStringLiteral("INSERT INTO work_fanart(position, url, local_file, work_id) "
                                  "VALUES(?, NULLIF(?,''), NULLIF(?,''), ?)"));
    remove.prepare(QStringLiteral("DELETE FROM work_fanart WHERE fanart_id=?"));
    int position = 0;
    for (const QJsonValue &value : document.array())
    {
        const QJsonObject entry = value.toObject();
        const QString url = entry.value(QStringLiteral("url")).toString().trimmed();
        const QString file = entry.value(QStringLiteral("file")).toString().trimmed();
        if (url.isEmpty() && file.isEmpty())
            continue;
        const qint64 id = entry.value(QStringLiteral("id")).toInteger();
        if (id != 0 && !remaining.remove(id))
        {
            if (errorMessage)
                *errorMessage = QCoreApplication::translate("Darkeye", "剧照已变更，请重新打开作品。");
            return false;
        }
        QSqlQuery &write = id == 0 ? insert : update;
        write.bindValue(0, position++);
        write.bindValue(1, url);
        write.bindValue(2, file);
        write.bindValue(3, id == 0 ? workId : id);
        if (!write.exec())
        {
            if (errorMessage)
                *errorMessage = write.lastError().text();
            return false;
        }
    }
    for (qint64 id : remaining)
    {
        remove.bindValue(0, id);
        if (!remove.exec())
        {
            if (errorMessage)
                *errorMessage = remove.lastError().text();
            return false;
        }
    }
    return true;
}

bool insertCoverSources(QSqlDatabase database, qint64 workId, const QStringList &urls,
                        QString *errorMessage, const QString &priorityUrl = {})
{
    if (urls.isEmpty())
        return true;
    QSqlQuery query(database);
    query.prepare(QStringLiteral("INSERT INTO work_cover_source(work_id, url, position) "
                                 "SELECT ?, ?, COALESCE(MAX(position), 0) + 1 FROM work_cover_source WHERE work_id=? "
                                 "ON CONFLICT(work_id, url) DO NOTHING"));
    for (const QString &url : urls) {
        query.bindValue(0, workId);
        query.bindValue(1, url);
        query.bindValue(2, workId);
        if (!query.exec()) {
            if (errorMessage)
                *errorMessage = query.lastError().text();
            return false;
        }
    }
    if (priorityUrl.isEmpty() || !urls.contains(priorityUrl))
        return true;

    query.prepare(QStringLiteral(
        "UPDATE work_cover_source SET position=("
        "SELECT MIN(position) - 1 FROM work_cover_source WHERE work_id=?) "
        "WHERE work_id=? AND url=? AND url<>("
        "SELECT url FROM work_cover_source WHERE work_id=? ORDER BY position, url LIMIT 1)"));
    query.addBindValue(workId);
    query.addBindValue(workId);
    query.addBindValue(priorityUrl);
    query.addBindValue(workId);
    if (query.exec())
        return true;
    if (errorMessage)
        *errorMessage = query.lastError().text();
    return false;
}

std::optional<qint64> optionalId(const QVariant &value)
{
    return value.isNull() ? std::nullopt : std::optional<qint64>(value.toLongLong());
}

QString likePattern(QString value)
{
    return QStringLiteral("%") + value.trimmed() + QStringLiteral("%");
}

using WorkSearchClause = darkeye::querySql::Clause;

void appendCriteria(WorkSearchClause &clause, const darkeye::WorkCriteria &search)
{
    const auto appendLike = [&clause](const QString &sql, const QString &value, int repeats = 1)
    {
        if (value.trimmed().isEmpty())
        {
            return;
        }
        clause.sql += sql;
        const QString pattern = likePattern(value);
        for (int index = 0; index < repeats; ++index)
        {
            clause.values.append(pattern);
        }
    };

    appendLike(QStringLiteral(" AND (work.serial_number LIKE ? "
                              "OR work.cn_title LIKE ? "
                              "OR work.jp_title LIKE ? "
                              "OR work.zh_tw_title LIKE ? OR work.ko_title LIKE ? "
                              "OR work.director LIKE ? "
                              "OR work.notes LIKE ?)"),
               search.keyword, 7);
    appendLike(QStringLiteral(" AND work.serial_number LIKE ?"), search.serialNumber);
    appendLike(QStringLiteral(" AND (work.cn_title LIKE ? OR work.jp_title LIKE ? "
                              "OR work.zh_tw_title LIKE ? OR work.ko_title LIKE ?)"), search.title, 4);
    appendLike(QStringLiteral(" AND (work.cn_story LIKE ? OR work.jp_story LIKE ? "
                              "OR work.zh_tw_story LIKE ? OR work.ko_story LIKE ?)"), search.chineseStory, 4);
    appendLike(QStringLiteral(" AND work.notes LIKE ?"), search.notes);
    appendLike(QStringLiteral(" AND work.director LIKE ?"), search.director);
    appendLike(QStringLiteral(" AND EXISTS (SELECT 1 FROM work_actress_relation war "
                              "JOIN actress_name an ON an.actress_id=war.actress_id "
                              "WHERE war.work_id=work.work_id AND (an.cn LIKE ? "
                              "OR an.jp LIKE ? OR an.zh_tw LIKE ? OR an.ko LIKE ? "
                              "OR an.en LIKE ? OR an.kana LIKE ?))"),
               search.actressName, 6);
    if (search.actorId)
    {
        clause.sql += QStringLiteral(" AND EXISTS (SELECT 1 FROM work_actor_relation wor "
                                     "WHERE wor.work_id=work.work_id AND wor.actor_id=?)");
        clause.values.append(*search.actorId);
    }
    else
    {
        appendLike(QStringLiteral(" AND EXISTS (SELECT 1 FROM work_actor_relation wor "
                                  "JOIN actor_name aon ON aon.actor_id=wor.actor_id "
                                  "WHERE wor.work_id=work.work_id AND (aon.cn LIKE ? "
                                  "OR aon.jp LIKE ? OR aon.zh_tw LIKE ? OR aon.ko LIKE ?))"),
                   search.actorName, 4);
    }
    appendLike(QStringLiteral(" AND EXISTS (SELECT 1 FROM work_tag_relation wtr "
                              "JOIN tag t ON t.tag_id=wtr.tag_id "
                              "WHERE wtr.work_id=work.work_id AND (t.tag_name LIKE ? ESCAPE '\\' "
                              "OR EXISTS (SELECT 1 FROM tag alias WHERE alias.redirect_tag_id=t.tag_id "
                              "AND alias.tag_name LIKE ? ESCAPE '\\')))"),
               search.tagName, 2);
    appendLike(QStringLiteral(" AND EXISTS (SELECT 1 FROM maker m WHERE m.maker_id=work.maker_id "
                              "AND (m.jp_name LIKE ? ESCAPE '\\' "
                              "OR m.aliases LIKE ? ESCAPE '\\'))"),
               search.makerName, 2);
    appendLike(QStringLiteral(" AND EXISTS (SELECT 1 FROM label l WHERE l.label_id=work.label_id "
                              "AND (l.jp_name LIKE ? ESCAPE '\\' "
                              "OR l.aliases LIKE ? ESCAPE '\\'))"),
               search.labelName, 2);
    appendLike(
        QStringLiteral(" AND EXISTS (SELECT 1 FROM series s WHERE s.series_id=work.series_id "
                       "AND (s.cn_name LIKE ? ESCAPE '\\' OR s.jp_name LIKE ? ESCAPE '\\' "
                       "OR s.aliases LIKE ? ESCAPE '\\'))"),
        search.seriesName, 3);
    const auto appendId = [&clause](const QString &column, const std::optional<qint64> &id)
    {
        if (!id.has_value()) return;
        clause.sql += QStringLiteral(" AND work.%1=?").arg(column);
        clause.values.append(*id);
    };
    appendId(QStringLiteral("maker_id"), search.makerId);
    appendId(QStringLiteral("label_id"), search.labelId);
    appendId(QStringLiteral("series_id"), search.seriesId);
    for (const qint64 tagId : search.tagIds)
    {
        clause.sql +=
            QStringLiteral(" AND EXISTS (SELECT 1 FROM work_tag_relation selected_tag "
                           "WHERE selected_tag.work_id=work.work_id AND selected_tag.tag_id=?)");
        clause.values.append(tagId);
    }
    if (search.restrictToIncludedWorkIds)
        darkeye::querySql::restrictToIds(clause, QStringLiteral("work.work_id"), search.includedWorkIds);
    darkeye::querySql::restrictToIds(clause, QStringLiteral("work.work_id"), search.excludedWorkIds, true);
    if (search.requireLocalVideo)
    {
        clause.sql += QStringLiteral(" AND COALESCE(TRIM(work.video_url), '')<>''");
    }
}

WorkSearchClause buildSearchClause(const darkeye::WorkSearch &search)
{
    WorkSearchClause clause{QStringLiteral(" WHERE work.is_deleted=0"), {}};
    appendCriteria(clause, search);
    if (search.condition)
        clause.sql += QStringLiteral(" AND ")
                      + darkeye::querySql::conditionSql(*search.condition, clause.values, appendCriteria);

    if (search.order == darkeye::WorkSortOrder::ReleaseDateAscending
        || search.order == darkeye::WorkSortOrder::ReleaseDateDescending)
    {
        clause.sql += QStringLiteral(
            " AND work.release_date IS NOT NULL AND work.release_date!=''");
    }
    if (search.order == darkeye::WorkSortOrder::ActressAgeAscending
        || search.order == darkeye::WorkSortOrder::ActressAgeDescending)
    {
        clause.sql += QStringLiteral(
            " AND EXISTS (SELECT 1 FROM v_work_avg_age_info age "
            "WHERE age.work_id=work.work_id AND age.avg_age IS NOT NULL)");
    }
    return clause;
}

QList<darkeye::NamedIdOption> queryNamedOptions(const QSqlDatabase &database,
                                                const QString &table,
                                                const QString &idColumn)
{
    QSqlQuery query(database);
    const QString chineseName = table == QStringLiteral("series")
        ? QStringLiteral("cn_name") : QStringLiteral("NULL");
    query.prepare(QStringLiteral(
        "SELECT %1,COALESCE(NULLIF(%3,''),jp_name,''),COALESCE(%3,''),"
        "COALESCE(jp_name,''),COALESCE(aliases,'') FROM %2 ORDER BY 2 COLLATE NOCASE")
                      .arg(idColumn, table, chineseName));
    QList<darkeye::NamedIdOption> options;
    if (!query.exec()) return options;
    while (query.next())
    {
        darkeye::NamedIdOption option;
        option.id = query.value(0).toLongLong();
        option.name = query.value(1).toString();
        option.chineseName = query.value(2).toString();
        option.japaneseName = query.value(3).toString();
        option.aliases = query.value(4).toString().split(',', Qt::SkipEmptyParts);
        for (QString &alias : option.aliases) alias = alias.trimmed();
        options.append(std::move(option));
    }
    return options;
}

QStringList queryStringList(const QSqlDatabase &database, const QString &sql)
{
    QSqlQuery query(database);
    QStringList values;
    if (!query.exec(sql))
    {
        return values;
    }
    while (query.next())
    {
        const QString value = query.value(0).toString().trimmed();
        if (!value.isEmpty())
            values.append(value);
    }
    return values;
}

} // namespace

namespace darkeye
{

WorkRepository::WorkRepository(QSqlDatabase database) : m_database(std::move(database)) {}

std::optional<Work> WorkRepository::findById(qint64 workId, QString *errorMessage) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(R"(
SELECT work.*,
       (SELECT NULLIF(json_group_array(json_object('id', fanart_id, 'url', COALESCE(url, ''),
                                                    'file', COALESCE(local_file, ''))), '[]')
        FROM (SELECT fanart_id, url, local_file FROM work_fanart
              WHERE work_id=work.work_id ORDER BY position, fanart_id)) AS fanart
FROM work WHERE work_id=?
)"));
    query.addBindValue(workId);
    if (!query.exec())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return std::nullopt;
    }
    if (!query.next())
    {
        return std::nullopt;
    }

    Work work;
    work.id = query.value(QStringLiteral("work_id")).toLongLong();
    work.serialNumber = query.value(QStringLiteral("serial_number")).toString();
    work.director = query.value(QStringLiteral("director")).toString();
    if (!query.value(QStringLiteral("runtime")).isNull())
    {
        work.runtime = query.value(QStringLiteral("runtime")).toInt();
    }
    work.notes = query.value(QStringLiteral("notes")).toString();
    work.releaseDate = query.value(QStringLiteral("release_date")).toString();
    work.imageUrl = query.value(QStringLiteral("image_url")).toString();
    work.videoUrl = query.value(QStringLiteral("video_url")).toString();
    work.chineseTitle = query.value(QStringLiteral("cn_title")).toString();
    work.japaneseTitle = query.value(QStringLiteral("jp_title")).toString();
    work.chineseStory = query.value(QStringLiteral("cn_story")).toString();
    work.japaneseStory = query.value(QStringLiteral("jp_story")).toString();
    work.makerId = optionalId(query.value(QStringLiteral("maker_id")));
    work.labelId = optionalId(query.value(QStringLiteral("label_id")));
    work.seriesId = optionalId(query.value(QStringLiteral("series_id")));
    work.fanartJson = query.value(QStringLiteral("fanart")).toString();
    work.deleted = query.value(QStringLiteral("is_deleted")).toBool();
    const auto fields = query.record();
    work.traditionalChineseTitle = fields.value(QStringLiteral("zh_tw_title")).toString();
    work.traditionalChineseStory = fields.value(QStringLiteral("zh_tw_story")).toString();
    work.koreanTitle = fields.value(QStringLiteral("ko_title")).toString();
    work.koreanStory = fields.value(QStringLiteral("ko_story")).toString();
    work.image2Url = fields.value(QStringLiteral("image2_url")).toString();
    work.fanzaVideoId = fields.value(QStringLiteral("fanza_video_id")).toString();
    work.fanzaDvdId = fields.value(QStringLiteral("fanza_dvd_id")).toString();
    work.dugaId = fields.value(QStringLiteral("duga_id")).toString();
    work.mgsId = fields.value(QStringLiteral("mgs_id")).toString();
    return work;
}

std::optional<WorkDetails> WorkRepository::findDetailsById(qint64 workId,
                                                           QString *errorMessage,
                                                           const QString &interfaceLocale) const
{
    const std::optional<Work> work = findById(workId, errorMessage);
    if (!work.has_value())
        return std::nullopt;

    WorkDetails details;
    details.work = *work;
    QSqlQuery references(m_database);
    references.prepare(
        QStringLiteral("SELECT COALESCE(m.jp_name, ''), "
                       "COALESCE(l.jp_name, ''), COALESCE(s.cn_name, s.jp_name, '') "
                       "FROM work w LEFT JOIN maker m ON m.maker_id=w.maker_id "
                       "LEFT JOIN label l ON l.label_id=w.label_id "
                       "LEFT JOIN series s ON s.series_id=w.series_id WHERE w.work_id=?"));
    references.addBindValue(workId);
    if (!references.exec() || !references.next())
    {
        if (errorMessage != nullptr)
            *errorMessage = references.lastError().text();
        return std::nullopt;
    }
    details.makerName = references.value(0).toString();
    details.labelName = references.value(1).toString();
    details.seriesName = references.value(2).toString();

    QSqlQuery coverSources(m_database);
    coverSources.prepare(QStringLiteral("SELECT url FROM work_cover_source WHERE work_id=? ORDER BY position, url"));
    coverSources.addBindValue(workId);
    if (!coverSources.exec()) {
        if (errorMessage)
            *errorMessage = coverSources.lastError().text();
        return std::nullopt;
    }
    while (coverSources.next())
        details.coverSourceUrls.append(coverSources.value(0).toString());

    const auto loadPeople = [this, workId, errorMessage, &interfaceLocale](bool actress)
    {
        QList<WorkPersonReference> people;
        QSqlQuery query(m_database);
        const QString relation = actress ? QStringLiteral("work_actress_relation")
                                         : QStringLiteral("work_actor_relation");
        const QString nameTable =
            actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
        const QString idColumn =
            actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");
        const QString nameIdColumn =
            actress ? QStringLiteral("actress_name_id") : QStringLiteral("actor_name_id");
        query.prepare(QStringLiteral(
            "SELECT relation.%1, names.* FROM %2 relation "
            "LEFT JOIN %3 names ON names.%4 = (SELECT primary_name.%4 FROM %3 primary_name "
            "WHERE primary_name.%1=relation.%1 ORDER BY primary_name.name_type DESC, "
            "primary_name.%4 LIMIT 1) "
            "WHERE relation.work_id=? GROUP BY relation.%1 ORDER BY names.cn, names.jp")
            .arg(idColumn, relation, nameTable, nameIdColumn));
        query.addBindValue(workId);
        if (!query.exec())
        {
            if (errorMessage != nullptr)
                *errorMessage = query.lastError().text();
            return people;
        }
        while (query.next())
        {
            const auto fields = query.record();
            const PersonName name{
                .chinese = fields.value(QStringLiteral("cn")).toString(),
                .japanese = fields.value(QStringLiteral("jp")).toString(),
                .english = fields.value(QStringLiteral("en")).toString(),
                .kana = fields.value(QStringLiteral("kana")).toString(),
                .traditionalChinese = fields.value(QStringLiteral("zh_tw")).toString(),
                .korean = fields.value(QStringLiteral("ko")).toString(),
            };
            people.append({query.value(0).toLongLong(), name.displayName(interfaceLocale)});
        }
        return people;
    };
    details.actresses = loadPeople(true);
    details.actors = loadPeople(false);

    QSqlQuery tags(m_database);
    tags.prepare(QStringLiteral(
        "SELECT t.tag_id, COALESCE(CASE WHEN t.name_language=:tag_language THEN t.tag_name END, "
        "(SELECT alias.tag_name FROM tag alias "
        " WHERE alias.redirect_tag_id=t.tag_id AND alias.name_language=:tag_language "
        " ORDER BY alias.tag_id LIMIT 1), t.tag_name), tt.tag_type_name, "
        "COALESCE(t.color, ''), COALESCE(t.detail, ''), tt.name_ja, tt.name_zh_tw, tt.name_ko, "
        "tt.tag_type_id "
        "FROM work_tag_relation relation JOIN tag t ON t.tag_id=relation.tag_id "
        "LEFT JOIN tag_type tt ON tt.tag_type_id=t.tag_type_id "
        "WHERE relation.work_id=:work_id ORDER BY COALESCE(tt.tag_order, 2147483647), t.tag_name"));
    tags.bindValue(QStringLiteral(":tag_language"), interfaceLocale);
    tags.bindValue(QStringLiteral(":work_id"), workId);
    if (!tags.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = tags.lastError().text();
        return std::nullopt;
    }
    while (tags.next())
    {
        const auto typeId = optionalId(tags.value(8));
        const TagTypeRecord type{typeId.value_or(0), tags.value(2).toString(), 0,
                                 tags.value(5).toString(), tags.value(6).toString(),
                                 tags.value(7).toString()};
        const QString typeName = type.displayName(interfaceLocale);
        details.tags.append({tags.value(0).toLongLong(), tags.value(1).toString(),
                             typeName.isEmpty() ? QCoreApplication::translate("Darkeye", "未分类") : typeName,
                             tags.value(3).toString(),
                             tags.value(4).toString(), {}, typeId});
    }
    return details;
}

QList<qint64> WorkRepository::allIds(bool includeDeleted, QString *errorMessage) const
{
    QSqlQuery query(m_database);
    const QString sql =
        includeDeleted
            ? QStringLiteral("SELECT work_id FROM work ORDER BY work_id")
            : QStringLiteral("SELECT work_id FROM work WHERE is_deleted=0 ORDER BY work_id");
    if (!query.exec(sql))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return {};
    }
    QList<qint64> ids;
    while (query.next())
    {
        ids.append(query.value(0).toLongLong());
    }
    return ids;
}

QList<qint64> WorkRepository::workIdsWithoutAlternateCoverBefore(
    const QString &releaseDate, QString *errorMessage) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT work_id, image_url, image2_url FROM work WHERE IFNULL(is_deleted, 0)=0 "
        "AND date(substr(trim(release_date), 1, 10), '+0 days')<? "
        "ORDER BY substr(trim(release_date), 1, 10), work_id"));
    query.addBindValue(releaseDate);
    if (!query.exec())
    {
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return {};
    }

    QList<qint64> ids;
    while (query.next()) {
        if (!query.value(1).toString().trimmed().isEmpty()
            && query.value(2).toString().trimmed().isEmpty())
            ids.append(query.value(0).toLongLong());
    }
    if (query.lastError().isValid())
    {
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return {};
    }
    return ids;
}

QList<WorkSummary> WorkRepository::search(const WorkSearch &search, QString *errorMessage) const
{
    QString orderBy;
    switch (search.order)
    {
    case WorkSortOrder::Random:
        orderBy = QStringLiteral(
            "(((work.work_id * ?) % 1000003) + "
            "((work.work_id * work.work_id * ?) % 1000033)) % 1000037, work.work_id");
        break;
    case WorkSortOrder::UpdatedDescending:
        orderBy = QStringLiteral("work.update_time DESC");
        break;
    case WorkSortOrder::CreatedDescending:
        orderBy = QStringLiteral("work.create_time DESC");
        break;
    case WorkSortOrder::CreatedAscending:
        orderBy = QStringLiteral("work.create_time");
        break;
    case WorkSortOrder::UpdatedAscending:
        orderBy = QStringLiteral("work.update_time");
        break;
    case WorkSortOrder::ReleaseDateDescending:
        orderBy = QStringLiteral("work.release_date DESC");
        break;
    case WorkSortOrder::ReleaseDateAscending:
        orderBy = QStringLiteral("work.release_date");
        break;
    case WorkSortOrder::SerialAscending:
        orderBy = QStringLiteral("work.serial_number");
        break;
    case WorkSortOrder::SerialDescending:
        orderBy = QStringLiteral("work.serial_number DESC");
        break;
    case WorkSortOrder::MakerAscending:
        orderBy = QStringLiteral(
            "work.maker_id IS NULL, work.maker_id, work.serial_number");
        break;
    case WorkSortOrder::MakerDescending:
        orderBy = QStringLiteral(
            "work.maker_id IS NULL DESC, work.maker_id DESC, work.serial_number DESC");
        break;
    case WorkSortOrder::ActressAgeAscending:
    case WorkSortOrder::ActressAgeDescending:
    {
        const QString direction = search.order == WorkSortOrder::ActressAgeAscending
                                      ? QStringLiteral("ASC")
                                      : QStringLiteral("DESC");
        orderBy = QStringLiteral(
            "(SELECT avg_age FROM v_work_avg_age_info age "
            "WHERE age.work_id=work.work_id) %1")
                      .arg(direction);
        break;
    }
    }

    const WorkSearchClause clause = buildSearchClause(search);
    QString sql = QStringLiteral(
        "SELECT work.work_id,work.serial_number,work.cn_title,work.release_date,work.director,"
        "work.image_url,wtr.tag_id,"
        "CASE WHEN (SELECT jp_name FROM maker WHERE maker_id=work.maker_id) IS NULL "
        "THEN 0 ELSE 1 END,work.video_url,work.jp_title,work.zh_tw_title,work.ko_title,work.image2_url FROM work "
        "LEFT JOIN work_tag_relation wtr ON work.work_id=wtr.work_id "
        "AND wtr.tag_id IN (1,2,3)");
    sql += clause.sql;
    if (!search.tagIds.isEmpty() || search.condition) sql += QStringLiteral(" GROUP BY work.work_id");
    sql += QStringLiteral(" ORDER BY %1").arg(orderBy);
    if (search.limit > 0)
        sql += QStringLiteral(" LIMIT ? OFFSET ?");

    QSqlQuery query(m_database);
    query.prepare(sql);
    for (const QVariant &value : clause.values)
    {
        query.addBindValue(value);
    }
    if (search.order == WorkSortOrder::Random)
    {
        query.addBindValue(search.randomSeed);
        query.addBindValue(search.randomSeed2);
    }
    if (search.limit > 0)
    {
        query.addBindValue(qBound(1, search.limit, 1000));
        query.addBindValue(qMax(0, search.offset));
    }
    if (!query.exec())
    {
        qWarning() << "WorkRepository search failed:" << query.lastError().text()
                   << "SQL:" << query.lastQuery();
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return {};
    }

    QList<WorkSummary> works;
    while (query.next())
    {
        WorkSummary work;
        work.id = query.value(0).toLongLong();
        work.serialNumber = query.value(1).toString();
        work.chineseTitle = query.value(2).toString();
        work.releaseDate = query.value(3).toString();
        work.director = query.value(4).toString();
        work.imageUrl = query.value(5).toString();
        work.highlightTagId = query.value(6).toInt();
        work.standard = query.value(7).toBool();
        work.videoUrl = query.value(8).toString();
        work.japaneseTitle = query.value(9).toString();
        work.traditionalChineseTitle = query.value(10).toString();
        work.koreanTitle = query.value(11).toString();
        work.image2Url = query.value(12).toString();
        works.append(work);
    }
    return works;
}

QSet<qint64> WorkRepository::matchingWorkIds(const WorkSearch &search, QString *errorMessage) const
{
    const WorkSearchClause clause = buildSearchClause(search);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT work.work_id FROM work") + clause.sql);
    for (const QVariant &value : clause.values) query.addBindValue(value);
    if (!query.exec())
    {
        qWarning() << "WorkRepository matchingWorkIds failed:" << query.lastError().text();
        if (errorMessage) *errorMessage = query.lastError().text();
        return {};
    }

    QSet<qint64> ids;
    while (query.next()) ids.insert(query.value(0).toLongLong());
    if (query.lastError().isValid()) {
        if (errorMessage) *errorMessage = query.lastError().text();
        return {};
    }
    return ids;
}

QList<qint64> WorkRepository::matchingOriginalCoverWorkIds(
    const WorkSearch &search, const std::function<bool(const QString &, const QString &)> &matches,
    QString *errorMessage) const
{
    const WorkSearchClause clause = buildSearchClause(search);
    QSqlQuery query(m_database);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral("SELECT work.work_id,work.image_url,work.image2_url FROM work") + clause.sql
                  + QStringLiteral(" AND COALESCE(TRIM(work.image_url), '')<>''"));
    for (const QVariant &value : clause.values) query.addBindValue(value);

    QList<qint64> ids;
    if (query.exec()) {
        while (query.next()) {
            if (matches(query.value(1).toString(), query.value(2).toString()))
                ids.append(query.value(0).toLongLong());
        }
    }
    if (query.lastError().isValid()) {
        if (errorMessage) *errorMessage = query.lastError().text();
        return {};
    }
    return ids;
}

std::optional<int> WorkRepository::count(const WorkSearch &search, QString *errorMessage) const
{
    const WorkSearchClause clause = buildSearchClause(search);
    QSqlQuery query(m_database);
    QString rows = QStringLiteral(
        "SELECT work.work_id FROM work LEFT JOIN work_tag_relation wtr "
        "ON work.work_id=wtr.work_id AND wtr.tag_id IN (1,2,3)") + clause.sql;
    if (!search.tagIds.isEmpty() || search.condition) rows += QStringLiteral(" GROUP BY work.work_id");
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM (%1)").arg(rows));
    for (const QVariant &value : clause.values)
    {
        query.addBindValue(value);
    }
    if (!query.exec())
    {
        qWarning() << "WorkRepository count failed:" << query.lastError().text()
                   << "SQL:" << query.lastQuery();
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return std::nullopt;
    }
    if (!query.next())
    {
        qWarning() << "WorkRepository count returned no row:" << query.lastError().text()
                   << "SQL:" << query.lastQuery();
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return std::nullopt;
    }
    return query.value(0).toInt();
}

bool WorkRepository::existsSerial(const QString &serialNumber, QString *errorMessage) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT 1 FROM work WHERE UPPER(serial_number)=UPPER(?) LIMIT 1"));
    query.addBindValue(serialNumber.trimmed());
    if (!query.exec())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    return query.next();
}

std::optional<QSet<QString>> WorkRepository::existingSerials(
    const QStringList &normalizedSerials, QString *errorMessage) const
{
    if (normalizedSerials.isEmpty())
        return QSet<QString>{};
    if (!m_database.isOpen())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("Database is unavailable");
        return std::nullopt;
    }

    QStringList placeholders;
    placeholders.fill(QStringLiteral("?"), normalizedSerials.size());
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT serial_number FROM work WHERE UPPER(serial_number) IN (%1)")
                      .arg(placeholders.join(QLatin1Char(','))));
    for (const QString &serial : normalizedSerials)
        query.addBindValue(serial);
    if (!query.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return std::nullopt;
    }

    QSet<QString> existing;
    while (query.next())
        existing.insert(query.value(0).toString().toUpper());
    return existing;
}

QList<WorkCrawlSnapshot> WorkRepository::loadCrawlSnapshots(QString *errorMessage) const
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(R"(
SELECT w.serial_number, w.release_date, w.director, w.runtime, w.cn_title, w.jp_title,
       w.cn_story, w.jp_story, w.image_url, w.maker_id, w.label_id, w.series_id,
       EXISTS (SELECT 1 FROM work_fanart f WHERE f.work_id=w.work_id),
       (SELECT COUNT(1) FROM work_actress_relation war WHERE war.work_id=w.work_id),
       (SELECT COUNT(1) FROM work_actor_relation wor WHERE wor.work_id=w.work_id),
       (SELECT COUNT(1) FROM work_tag_relation wtr WHERE wtr.work_id=w.work_id)
FROM work w
WHERE IFNULL(w.is_deleted, 0)=0
)")))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return {};
    }

    QList<WorkCrawlSnapshot> snapshots;
    while (query.next())
    {
        WorkCrawlSnapshot snapshot;
        snapshot.serial = query.value(0).toString().trimmed().toUpper();
        if (snapshot.serial.isEmpty())
            continue;
        const QStringList names = {QStringLiteral("release_date"), QStringLiteral("director"),
                                   QStringLiteral("runtime"), QStringLiteral("cn_title"),
                                   QStringLiteral("jp_title"), QStringLiteral("cn_story"),
                                   QStringLiteral("jp_story"), QStringLiteral("image_url"),
                                   QStringLiteral("maker_id"), QStringLiteral("label_id"),
                                   QStringLiteral("series_id"), QStringLiteral("fanart"),
                                   QStringLiteral("actress_count"), QStringLiteral("actor_count"),
                                   QStringLiteral("tag_count")};
        for (qsizetype index = 0; index < names.size(); ++index)
            snapshot.values.insert(names.at(index), query.value(index + 1));
        snapshots.append(std::move(snapshot));
    }
    return snapshots;
}

std::optional<qint64> WorkRepository::findIdBySerial(const QString &serialNumber,
                                                     QString *errorMessage) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT work_id FROM work WHERE serial_number=?"));
    query.addBindValue(serialNumber);
    if (!query.exec())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return std::nullopt;
    }
    if (!query.next())
    {
        return std::nullopt;
    }
    return query.value(0).toLongLong();
}

QStringList WorkRepository::serialSuggestions() const
{
    return queryStringList(m_database,
                           QStringLiteral("SELECT serial_number FROM work WHERE is_deleted=0 ORDER "
                                          "BY serial_number COLLATE NOCASE"));
}

QStringList WorkRepository::actressSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT COALESCE(NULLIF(cn,''), NULLIF(jp,''), NULLIF(en,''), kana) FROM actress_name "
            "UNION SELECT zh_tw FROM actress_name WHERE zh_tw IS NOT NULL "
            "UNION SELECT ko FROM actress_name WHERE ko IS NOT NULL ORDER BY 1 COLLATE NOCASE"));
}

QStringList WorkRepository::actorSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT COALESCE(NULLIF(cn,''), NULLIF(jp,''), NULLIF(en,''), kana) FROM actor_name "
            "UNION SELECT zh_tw FROM actor_name WHERE zh_tw IS NOT NULL "
            "UNION SELECT ko FROM actor_name WHERE ko IS NOT NULL ORDER BY 1 COLLATE NOCASE"));
}

QStringList WorkRepository::directorSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT DISTINCT director FROM work WHERE director IS NOT NULL AND director<>'' "
            "ORDER BY director COLLATE NOCASE"));
}

QStringList WorkRepository::makerSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT jp_name FROM maker ORDER BY 1 COLLATE NOCASE"));
}

QStringList WorkRepository::labelSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT jp_name FROM label ORDER BY 1 COLLATE NOCASE"));
}

QStringList WorkRepository::seriesSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT COALESCE(NULLIF(cn_name,''), jp_name) FROM series ORDER BY 1 COLLATE NOCASE"));
}

QList<NamedIdOption> WorkRepository::makerOptions() const
{
    return queryNamedOptions(m_database, QStringLiteral("maker"), QStringLiteral("maker_id"));
}

QList<NamedIdOption> WorkRepository::labelOptions() const
{
    return queryNamedOptions(m_database, QStringLiteral("label"), QStringLiteral("label_id"));
}

QList<NamedIdOption> WorkRepository::seriesOptions() const
{
    return queryNamedOptions(m_database, QStringLiteral("series"), QStringLiteral("series_id"));
}

QList<TagOption> WorkRepository::tagOptions() const
{
    const QString language = settings::activeInterfaceLocale();
    const auto records = ReferenceRepository(m_database).listTags(nullptr, language);
    QList<TagOption> options;
    options.reserve(records.size());
    for (const auto &record : records)
    {
        const QString displayName = record.displayName(language);
        auto aliases = record.aliases;
        if (displayName != record.name)
        {
            aliases.removeAll(displayName);
            aliases.append(record.name);
        }
        options.append({record.id, displayName,
                        record.typeName.isEmpty()
                            ? QCoreApplication::translate("Darkeye", "未分类") : record.typeName,
                        record.color, record.detail, aliases,
                        record.typeId});
    }
    return options;
}

std::optional<qint64> WorkRepository::insertSerial(const QString &serialNumber,
                                                   QString *errorMessage)
{
    const QString normalized = serialNumber.trimmed();
    if (normalized.isEmpty())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("番号不能为空");
        }
        return std::nullopt;
    }

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO work(serial_number) VALUES(?)"));
    query.addBindValue(normalized);
    if (!query.exec())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return std::nullopt;
    }
    return query.lastInsertId().toLongLong();
}

std::optional<qint64> WorkRepository::insertComplete(const Work &work,
                                                     const QList<qint64> &actressIds,
                                                     const QList<qint64> &actorIds,
                                                     const QList<qint64> &tagIds,
                                                     QString *errorMessage,
                                                     const QStringList &coverSourceUrls)
{
    const QString serialNumber = work.serialNumber.trimmed();
    if (serialNumber.isEmpty())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("番号不能为空");
        }
        return std::nullopt;
    }

    Transaction transaction(m_database, Transaction::Mode::Savepoint);
    if (!transaction.isActive(errorMessage))
        return std::nullopt;

    QSqlQuery workQuery(m_database);
    workQuery.prepare(QStringLiteral(
        "INSERT INTO work(serial_number, director, runtime, notes, release_date, image_url, "
        "video_url, cn_title, jp_title, cn_story, jp_story, maker_id, label_id, series_id, "
        "is_deleted, zh_tw_title, zh_tw_story, ko_title, ko_story, "
        "fanza_video_id, fanza_dvd_id, duga_id, mgs_id, image2_url) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
        "NULLIF(?,''), NULLIF(?,''), NULLIF(?,''), NULLIF(?,''), "
        "NULLIF(?,''), NULLIF(?,''), NULLIF(?,''), NULLIF(?,''), NULLIF(?,''))"));
    workQuery.addBindValue(serialNumber);
    workQuery.addBindValue(work.director);
    workQuery.addBindValue(work.runtime.has_value() ? QVariant(*work.runtime) : QVariant());
    workQuery.addBindValue(work.notes);
    workQuery.addBindValue(work.releaseDate);
    workQuery.addBindValue(work.imageUrl);
    workQuery.addBindValue(work.videoUrl);
    workQuery.addBindValue(work.chineseTitle);
    workQuery.addBindValue(work.japaneseTitle);
    workQuery.addBindValue(work.chineseStory);
    workQuery.addBindValue(work.japaneseStory);
    workQuery.addBindValue(work.makerId.has_value() ? QVariant(*work.makerId) : QVariant());
    workQuery.addBindValue(work.labelId.has_value() ? QVariant(*work.labelId) : QVariant());
    workQuery.addBindValue(work.seriesId.has_value() ? QVariant(*work.seriesId) : QVariant());
    workQuery.addBindValue(work.deleted ? 1 : 0);
    workQuery.addBindValue(work.traditionalChineseTitle);
    workQuery.addBindValue(work.traditionalChineseStory);
    workQuery.addBindValue(work.koreanTitle);
    workQuery.addBindValue(work.koreanStory);
    workQuery.addBindValue(work.fanzaVideoId);
    workQuery.addBindValue(work.fanzaDvdId);
    workQuery.addBindValue(work.dugaId);
    workQuery.addBindValue(work.mgsId);
    workQuery.addBindValue(work.image2Url);
    if (!workQuery.exec())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = workQuery.lastError().text();
        }
        return std::nullopt;
    }
    const qint64 workId = workQuery.lastInsertId().toLongLong();

    const auto insertRelations = [&](const QString &sql, const QList<qint64> &ids)
    {
        QSqlQuery relationQuery(m_database);
        relationQuery.prepare(sql);
        const QSet<qint64> uniqueIds(ids.cbegin(), ids.cend());
        for (const qint64 id : uniqueIds)
        {
            relationQuery.bindValue(0, workId);
            relationQuery.bindValue(1, id);
            if (!relationQuery.exec())
            {
                if (errorMessage != nullptr)
                {
                    *errorMessage = relationQuery.lastError().text();
                }
                return false;
            }
        }
        return true;
    };

    if (!insertRelations(
            QStringLiteral("INSERT INTO work_actress_relation(work_id, actress_id) VALUES(?, ?)"),
            actressIds) ||
        !insertRelations(
            QStringLiteral("INSERT INTO work_actor_relation(work_id, actor_id) VALUES(?, ?)"),
            actorIds) ||
        !insertRelations(
            QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES(?, ?)"), tagIds))
    {
        return std::nullopt;
    }
    if (!saveFanart(m_database, workId, work.fanartJson, errorMessage)
        || !insertCoverSources(m_database, workId, coverSourceUrls, errorMessage))
        return std::nullopt;
    if (!transaction.commit(errorMessage))
        return std::nullopt;
    return workId;
}

bool WorkRepository::setDeleted(qint64 workId, bool deleted, QString *errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE work SET is_deleted=? WHERE work_id=?"));
    query.addBindValue(deleted ? 1 : 0);
    query.addBindValue(workId);
    if (!query.exec())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    if (query.numRowsAffected() != 1)
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("作品不存在：%1").arg(workId);
        }
        return false;
    }
    return true;
}

QList<WorkStateRecord> WorkRepository::listByDeletedState(bool deleted, const QString &keyword,
                                                          QString *errorMessage) const
{
    QSqlQuery query(m_database);
    // Keep the same active/deleted predicate and natural table order as Python's
    // WorkSoftDeletePage (SELECT * FROM work WHERE IFNULL(is_deleted, 0) = 0).
    QString sql = QStringLiteral("SELECT * FROM work WHERE IFNULL(is_deleted, 0)=?");
    if (!keyword.trimmed().isEmpty())
        sql += QStringLiteral(" AND (serial_number LIKE ? ESCAPE '\\' OR "
                              "cn_title LIKE ? ESCAPE '\\' OR jp_title LIKE ? ESCAPE '\\')");
    query.prepare(sql);
    query.addBindValue(deleted ? 1 : 0);
    if (!keyword.trimmed().isEmpty())
    {
        QString literal = keyword.trimmed();
        literal.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
        literal.replace(QStringLiteral("%"), QStringLiteral("\\%"));
        literal.replace(QStringLiteral("_"), QStringLiteral("\\_"));
        const QString pattern = QStringLiteral("%") + literal + QStringLiteral("%");
        query.addBindValue(pattern);
        query.addBindValue(pattern);
        query.addBindValue(pattern);
    }
    if (!query.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return {};
    }
    QList<WorkStateRecord> records;
    const QSqlRecord record = query.record();
    while (query.next())
    {
        WorkStateRecord stateRecord;
        stateRecord.id = query.value(record.indexOf(QStringLiteral("work_id"))).toLongLong();
        stateRecord.serialNumber = query.value(record.indexOf(QStringLiteral("serial_number"))).toString();
        stateRecord.chineseTitle = query.value(record.indexOf(QStringLiteral("cn_title"))).toString();
        stateRecord.japaneseTitle = query.value(record.indexOf(QStringLiteral("jp_title"))).toString();
        stateRecord.releaseDate = query.value(record.indexOf(QStringLiteral("release_date"))).toString();
        stateRecord.imageUrl = query.value(record.indexOf(QStringLiteral("image_url"))).toString();
        stateRecord.tableValues.reserve(record.count());
        for (int column = 0; column < record.count(); ++column)
            stateRecord.tableValues.append(query.value(column).toString());
        records.append(std::move(stateRecord));
    }
    return records;
}

bool WorkRepository::setDeletedMany(const QList<qint64> &workIds, bool deleted,
                                    QString *errorMessage)
{
    const QSet<qint64> uniqueIds(workIds.cbegin(), workIds.cend());
    if (uniqueIds.isEmpty())
        return true;
    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE work SET is_deleted=? WHERE work_id=?"));
    for (const qint64 id : uniqueIds)
    {
        if (id <= 0)
        {
            if (errorMessage != nullptr)
                *errorMessage = QStringLiteral("作品 ID 无效：%1").arg(id);
            return false;
        }
        query.bindValue(0, deleted ? 1 : 0);
        query.bindValue(1, id);
        if (!query.exec() || query.numRowsAffected() != 1)
        {
            if (errorMessage != nullptr)
                *errorMessage = query.lastError().text().isEmpty()
                                    ? QStringLiteral("作品不存在：%1").arg(id)
                                    : query.lastError().text();
            return false;
        }
    }
    return transaction.commit(errorMessage);
}

bool WorkRepository::permanentlyRemoveDeletedMany(const QList<qint64> &workIds,
                                                  QStringList *removedImageUrls,
                                                  QString *errorMessage,
                                                  QStringList *removedFanartFiles)
{
    const QSet<qint64> uniqueIds(workIds.cbegin(), workIds.cend());
    if (uniqueIds.isEmpty())
        return true;
    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return false;
    QStringList imageUrls;
    QStringList fanartFiles;
    QSqlQuery find(m_database);
    find.prepare(
        QStringLiteral("SELECT image_url, image2_url FROM work WHERE work_id=? AND is_deleted=1"));
    QSqlQuery findFanart(m_database);
    findFanart.prepare(QStringLiteral("SELECT local_file FROM work_fanart "
                                      "WHERE work_id=? AND local_file IS NOT NULL"));
    for (const qint64 id : uniqueIds)
    {
        if (id <= 0)
        {
            if (errorMessage != nullptr)
                *errorMessage = QStringLiteral("作品 ID 无效：%1").arg(id);
            return false;
        }
        find.bindValue(0, id);
        if (!find.exec() || !find.next())
        {
            if (errorMessage != nullptr)
                *errorMessage = QStringLiteral("作品不在回收站中：%1").arg(id);
            return false;
        }
        const QString imageUrl = find.value(0).toString().trimmed();
        if (!imageUrl.isEmpty())
            imageUrls.append(imageUrl);
        const QString alternateImageUrl = find.value(1).toString().trimmed();
        if (!alternateImageUrl.isEmpty())
            imageUrls.append(alternateImageUrl);
        findFanart.bindValue(0, id);
        if (!findFanart.exec())
        {
            if (errorMessage)
                *errorMessage = findFanart.lastError().text();
            return false;
        }
        while (findFanart.next())
            fanartFiles.append(findFanart.value(0).toString().trimmed());
        if (findFanart.lastError().isValid())
        {
            if (errorMessage)
                *errorMessage = findFanart.lastError().text();
            return false;
        }
        findFanart.finish();
    }
    for (const qint64 id : uniqueIds)
    {
        for (const QString &table :
             {QStringLiteral("work_actress_relation"), QStringLiteral("work_actor_relation"),
              QStringLiteral("work_tag_relation")})
        {
            QSqlQuery relation(m_database);
            relation.prepare(QStringLiteral("DELETE FROM %1 WHERE work_id=?").arg(table));
            relation.addBindValue(id);
            if (!relation.exec())
            {
                if (errorMessage != nullptr)
                    *errorMessage = relation.lastError().text();
                return false;
            }
        }
        QSqlQuery remove(m_database);
        remove.prepare(QStringLiteral("DELETE FROM work WHERE work_id=? AND is_deleted=1"));
        remove.addBindValue(id);
        if (!remove.exec() || remove.numRowsAffected() != 1)
        {
            if (errorMessage != nullptr)
                *errorMessage = remove.lastError().text().isEmpty()
                                    ? QStringLiteral("删除作品失败：%1").arg(id)
                                    : remove.lastError().text();
            return false;
        }
    }
    // Legacy imports may point several works at the same managed cover.
    imageUrls.removeDuplicates();
    QSqlQuery retainedCover(m_database);
    retainedCover.prepare(QStringLiteral(
        "SELECT 1 FROM work WHERE image_url=? OR image2_url=? LIMIT 1"));
    for (auto image = imageUrls.begin(); image != imageUrls.end();) {
        retainedCover.bindValue(0, *image);
        retainedCover.bindValue(1, *image);
        if (!retainedCover.exec()) {
            if (errorMessage)
                *errorMessage = retainedCover.lastError().text();
            return false;
        }
        const bool retained = retainedCover.next();
        retainedCover.finish();
        image = retained ? imageUrls.erase(image) : std::next(image);
    }
    if (removedFanartFiles && !fanartFiles.isEmpty())
    {
        QString referenceError;
        fanartFiles = unreferencedFanartFiles(fanartFiles, &referenceError);
        if (!referenceError.isEmpty())
        {
            if (errorMessage)
                *errorMessage = referenceError;
            return false;
        }
    }
    if (!transaction.commit(errorMessage))
        return false;
    if (removedImageUrls != nullptr)
        *removedImageUrls = imageUrls;
    if (removedFanartFiles != nullptr)
        *removedFanartFiles = fanartFiles;
    return true;
}

bool WorkRepository::updateCrawledCover(qint64 workId, const QString &serial,
                                       const QString &filename, QString *errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE work SET image_url=? WHERE work_id=? AND serial_number=? AND IFNULL(is_deleted, 0)=0"));
    query.addBindValue(filename);
    query.addBindValue(workId);
    query.addBindValue(serial.trimmed());
    if (!query.exec())
    {
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() == 1)
        return true;
    if (errorMessage)
        *errorMessage = QStringLiteral("下载封面期间作品已变更");
    return false;
}

bool WorkRepository::updateCustomCover(const Work &expected, const QString &path, QString *errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE work SET image2_url=? WHERE work_id=? AND IFNULL(is_deleted, 0)=0 "
        "AND IFNULL(image_url, '')=? AND IFNULL(image2_url, '')=?"));
    query.addBindValue(path);
    query.addBindValue(expected.id);
    query.addBindValue(expected.imageUrl.isNull() ? QStringLiteral("") : expected.imageUrl);
    query.addBindValue(expected.image2Url.isNull() ? QStringLiteral("") : expected.image2Url);
    if (!query.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() == 1)
        return true;
    if (errorMessage != nullptr)
        *errorMessage = QStringLiteral("作品或封面已变更，请重新打开封面编辑器");
    return false;
}

std::optional<bool> WorkRepository::hasCoverReference(const QStringList &paths, QString *errorMessage) const
{
    if (paths.isEmpty())
        return false;

    const QString placeholders = QStringList(paths.size(), QStringLiteral("?")).join(QLatin1Char(','));
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT 1 FROM work WHERE TRIM(image_url) IN (%1) "
                                 "OR TRIM(image2_url) IN (%1) LIMIT 1").arg(placeholders));
    for (const auto &path : paths)
        query.addBindValue(path);
    for (const auto &path : paths)
        query.addBindValue(path);
    if (query.exec())
        return query.next();
    if (errorMessage)
        *errorMessage = query.lastError().text();
    return std::nullopt;
}

QStringList WorkRepository::unreferencedFanartFiles(const QStringList &files,
                                                      QString *errorMessage) const
{
    if (files.isEmpty())
        return {};

    // Legacy filenames may be shared with a cover. Preserve Qt's case folding
    // for covers and for filenames outside SQLite's ASCII NOCASE collation.
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT image_url, image2_url FROM work "
            "UNION ALL SELECT local_file, NULL FROM work_fanart WHERE local_file GLOB '*[^ -~]*'")))
    {
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return {};
    }
    QSet<QString> referenced;
    while (query.next())
    {
        referenced.insert(query.value(0).toString().trimmed().toCaseFolded());
        referenced.insert(query.value(1).toString().trimmed().toCaseFolded());
    }
    if (query.lastError().isValid())
    {
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return {};
    }

    QSqlQuery localFile(m_database);
    localFile.prepare(QStringLiteral(
        "SELECT 1 FROM work_fanart WHERE local_file=? COLLATE NOCASE LIMIT 1"));
    QStringList result;
    for (const QString &file : files)
    {
        if (file.isEmpty() || file == QStringLiteral(".") || file == QStringLiteral("..")
            || file.contains(u'/') || file.contains(u'\\') || QFileInfo(file).isAbsolute()
            || referenced.contains(file.toCaseFolded()) || result.contains(file))
            continue;
        localFile.bindValue(0, file.toCaseFolded());
        if (!localFile.exec())
        {
            if (errorMessage)
                *errorMessage = localFile.lastError().text();
            return {};
        }
        if (!localFile.next())
            result.append(file);
        if (localFile.lastError().isValid())
        {
            if (errorMessage)
                *errorMessage = localFile.lastError().text();
            return {};
        }
        localFile.finish();
    }
    return result;
}

bool WorkRepository::updateFanartImage(qint64 workId, const QString &expectedSerial, qint64 fanartId,
                                      const QString &expectedUrl, const QString &expectedFile,
                                      const QString &url, const QString &file, QString *errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE work_fanart SET url=NULLIF(?,''), local_file=NULLIF(?,'') "
        "WHERE fanart_id=? AND work_id=? AND COALESCE(url,'')=COALESCE(?,'') "
        "AND COALESCE(local_file,'')=COALESCE(?,'') AND EXISTS ("
        "SELECT 1 FROM work WHERE work_id=work_fanart.work_id "
        "AND serial_number=? AND IFNULL(is_deleted,0)=0)"));
    query.addBindValue(url);
    query.addBindValue(file);
    query.addBindValue(fanartId);
    query.addBindValue(workId);
    query.addBindValue(expectedUrl);
    query.addBindValue(expectedFile);
    query.addBindValue(expectedSerial);
    if (!query.exec() || query.numRowsAffected() != 1)
    {
        if (errorMessage)
            *errorMessage = query.lastError().isValid()
                ? query.lastError().text()
                : QCoreApplication::translate("Darkeye", "剧照已变更，请重新打开作品。");
        return false;
    }
    return true;
}

bool WorkRepository::supplementDetails(const Work &work, const QList<qint64> &actressIds,
                                       const QList<qint64> &actorIds, const QList<qint64> &tagIds,
                                       bool updateFanart, QString *errorMessage)
{
    Transaction transaction(m_database, Transaction::Mode::Savepoint);
    if (!transaction.isActive(errorMessage) || !updateWorkFields(work, errorMessage)
        || (updateFanart && !saveFanart(m_database, work.id, work.fanartJson, errorMessage)))
        return false;

    const auto append = [&](const QString &table, const QString &column, const QList<qint64> &ids) {
        if (ids.isEmpty())
            return true;
        QSqlQuery query(m_database);
        query.prepare(QStringLiteral(
            "INSERT INTO %1(work_id, %2) SELECT ?, ? "
            "WHERE NOT EXISTS (SELECT 1 FROM %1 WHERE work_id=? AND %2=?)").arg(table, column));
        for (const qint64 id : ids) {
            query.bindValue(0, work.id);
            query.bindValue(1, id);
            query.bindValue(2, work.id);
            query.bindValue(3, id);
            if (!query.exec()) {
                if (errorMessage)
                    *errorMessage = query.lastError().text();
                return false;
            }
        }
        return true;
    };
    return append(QStringLiteral("work_actress_relation"), QStringLiteral("actress_id"), actressIds)
        && append(QStringLiteral("work_actor_relation"), QStringLiteral("actor_id"), actorIds)
        && append(QStringLiteral("work_tag_relation"), QStringLiteral("tag_id"), tagIds)
        && transaction.commit(errorMessage);
}

bool WorkRepository::updateDetails(const Work &work, QString *errorMessage, bool preserveFanart)
{
    Transaction transaction(m_database);
    if (transaction.isActive())
    {
        if (!updateWorkFields(work, errorMessage)
            || (!preserveFanart && !saveFanart(m_database, work.id, work.fanartJson, errorMessage)))
            return false;
        if (transaction.commit())
            return true;
    }
    if (errorMessage)
        *errorMessage = transaction.errorString();
    return false;
}

bool WorkRepository::updateWorkFields(const Work &work, QString *errorMessage)
{
    if (work.id <= 0)
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("作品 ID 无效");
        }
        return false;
    }

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE work SET director=?, release_date=?, notes=?, runtime=?, cn_title=?, "
        "cn_story=?, jp_title=?, jp_story=?, image_url=?, video_url=?, maker_id=?, label_id=?, "
        "series_id=?, "
        "zh_tw_title=NULLIF(?,''), zh_tw_story=NULLIF(?,''), "
        "ko_title=NULLIF(?,''), ko_story=NULLIF(?,''), fanza_video_id=NULLIF(?,''), "
        "fanza_dvd_id=NULLIF(?,''), duga_id=NULLIF(?,''), mgs_id=NULLIF(?,'') "
        "WHERE work_id=? AND IFNULL(is_deleted,0)=0"));
    query.addBindValue(work.director.trimmed());
    query.addBindValue(work.releaseDate.trimmed());
    query.addBindValue(work.notes);
    query.addBindValue(work.runtime.has_value() ? QVariant(*work.runtime) : QVariant());
    query.addBindValue(work.chineseTitle.trimmed());
    query.addBindValue(work.chineseStory);
    query.addBindValue(work.japaneseTitle.trimmed());
    query.addBindValue(work.japaneseStory);
    query.addBindValue(work.imageUrl.trimmed());
    query.addBindValue(work.videoUrl.trimmed());
    query.addBindValue(work.makerId.has_value() ? QVariant(*work.makerId) : QVariant());
    query.addBindValue(work.labelId.has_value() ? QVariant(*work.labelId) : QVariant());
    query.addBindValue(work.seriesId.has_value() ? QVariant(*work.seriesId) : QVariant());
    query.addBindValue(work.traditionalChineseTitle);
    query.addBindValue(work.traditionalChineseStory);
    query.addBindValue(work.koreanTitle);
    query.addBindValue(work.koreanStory);
    query.addBindValue(work.fanzaVideoId);
    query.addBindValue(work.fanzaDvdId);
    query.addBindValue(work.dugaId);
    query.addBindValue(work.mgsId);
    query.addBindValue(work.id);
    if (!query.exec())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    if (query.numRowsAffected() != 1)
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("作品不存在或已移入回收站：%1").arg(work.id);
        }
        return false;
    }
    return true;
}

bool WorkRepository::appendCoverSources(qint64 workId, const QString &expectedSerial, const QStringList &urls,
                                        QString *errorMessage, const QString &priorityUrl)
{
    if (urls.isEmpty())
        return true;
    Transaction transaction(m_database);
    if (transaction.isActive()) {
        const auto work = findById(workId, errorMessage);
        if (!work || work->deleted || work->serialNumber != expectedSerial) {
            if (errorMessage && errorMessage->isEmpty())
                *errorMessage = QStringLiteral("作品不存在、已移入回收站或番号已修改");
            return false;
        }
        if (!insertCoverSources(m_database, workId, urls, errorMessage, priorityUrl))
            return false;
        if (transaction.commit())
            return true;
    }
    if (errorMessage)
        *errorMessage = transaction.errorString();
    return false;
}

bool WorkRepository::updateComplete(const Work &work, const QList<qint64> &actressIds,
                                    const QList<qint64> &actorIds, const QList<qint64> &tagIds,
                                    QString *errorMessage, const QString &expectedSerial,
                                    const QString &privateDatabasePath,
                                    const std::optional<QStringList> &coverSourceUrls,
                                    const QString *expectedFanart, bool preserveFanart,
                                    const QString *expectedAlternateCover,
                                    const QStringList &additionalCoverSourceUrls,
                                    const QString &priorityCoverSourceUrl)
{
    if (work.id <= 0)
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("作品 ID 无效");
        return false;
    }
    const bool rename = !expectedSerial.isEmpty() && work.serialNumber != expectedSerial;
    const bool updatePrivate = rename && !privateDatabasePath.isEmpty();
    const auto execute = [this, errorMessage](const QString &sql, const QVariantList &values) {
        QSqlQuery query(m_database);
        query.prepare(sql);
        for (const auto &value : values)
            query.addBindValue(value);
        if (query.exec())
            return true;
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return false;
    };
    if (updatePrivate && !execute(QStringLiteral("ATTACH DATABASE ? AS work_rename_private"),
                                  {privateDatabasePath}))
        return false;
    const auto detach = qScopeGuard([this, updatePrivate] {
        if (updatePrivate)
            QSqlQuery(m_database).exec(QStringLiteral("DETACH DATABASE work_rename_private"));
    });
    Transaction transaction(m_database, Transaction::Mode::Savepoint);
    if (!transaction.isActive(errorMessage))
        return false;
    if (rename || expectedFanart || expectedAlternateCover)
    {
        const auto current = findById(work.id, errorMessage);
        if (!current || (rename && (current->serialNumber != expectedSerial ||
                                    work.serialNumber.trimmed().isEmpty())))
        {
            if (errorMessage && rename)
                *errorMessage = QCoreApplication::translate("Darkeye", "番号无效或已经变更，请重新打开作品。");
            return false;
        }
        if (expectedFanart && current->fanartJson != *expectedFanart)
        {
            if (errorMessage)
                *errorMessage = QCoreApplication::translate("Darkeye", "剧照已变更，请重新打开作品。");
            return false;
        }
        if (expectedAlternateCover)
        {
            if (current->image2Url != *expectedAlternateCover)
            {
                if (errorMessage)
                    *errorMessage = QCoreApplication::translate("Darkeye", "作品或封面已变更，请重新打开封面编辑器");
                return false;
            }
            if (!updateCustomCover(*current, work.image2Url, errorMessage))
                return false;
        }
    }
    if (!updateWorkFields(work, errorMessage)
        || (!preserveFanart && !saveFanart(m_database, work.id, work.fanartJson, errorMessage)))
        return false;
    if (rename) {
        if (!execute(QStringLiteral("UPDATE work SET serial_number=? WHERE work_id=?"),
                     {work.serialNumber, work.id}))
            return false;
        if (updatePrivate) {
            // Match both the ID and the original serial so stale private links are left intact.
            const QVariantList bindings{work.serialNumber, work.id, expectedSerial};
            if (!execute(QStringLiteral("UPDATE work_rename_private.favorite_work SET serial_number=? "
                                        "WHERE work_id=? AND serial_number=?"), bindings) ||
                !execute(QStringLiteral("UPDATE work_rename_private.masturbation SET serial_number=? "
                                        "WHERE work_id=? AND serial_number=?"), bindings))
                return false;
        }
    }

    const auto replaceRelations =
        [&](const QString &table, const QString &idColumn, const QList<qint64> &ids)
    {
        QSqlQuery remove(m_database);
        remove.prepare(QStringLiteral("DELETE FROM %1 WHERE work_id=?").arg(table));
        remove.addBindValue(work.id);
        if (!remove.exec())
        {
            if (errorMessage != nullptr)
                *errorMessage = remove.lastError().text();
            return false;
        }
        QSqlQuery insert(m_database);
        insert.prepare(
            QStringLiteral("INSERT INTO %1(work_id, %2) VALUES(?, ?)").arg(table, idColumn));
        const QSet<qint64> uniqueIds(ids.cbegin(), ids.cend());
        for (const qint64 id : uniqueIds)
        {
            insert.bindValue(0, work.id);
            insert.bindValue(1, id);
            if (!insert.exec())
            {
                if (errorMessage != nullptr)
                    *errorMessage = insert.lastError().text();
                return false;
            }
        }
        return true;
    };
    if (!replaceRelations(QStringLiteral("work_actress_relation"), QStringLiteral("actress_id"),
                          actressIds) ||
        !replaceRelations(QStringLiteral("work_actor_relation"), QStringLiteral("actor_id"),
                          actorIds) ||
        !replaceRelations(QStringLiteral("work_tag_relation"), QStringLiteral("tag_id"), tagIds))
    {
        return false;
    }
    if (coverSourceUrls
        && (!execute(QStringLiteral("DELETE FROM work_cover_source WHERE work_id=?"), {work.id})
            || !insertCoverSources(m_database, work.id, *coverSourceUrls, errorMessage)))
        return false;
    if (!insertCoverSources(m_database, work.id, additionalCoverSourceUrls, errorMessage,
                            priorityCoverSourceUrl))
        return false;
    return transaction.commit(errorMessage);
}

} // namespace darkeye
