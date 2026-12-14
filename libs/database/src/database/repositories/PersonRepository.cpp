#include "database/repositories/PersonRepository.h"
#include "QuerySql.h"

#include "database/Transaction.h"

#include <QCoreApplication>
#include <QHash>
#include <QScopeGuard>
#include <QSqlError>
#include <QSqlQuery>
#include <QSet>
#include <QVariantList>

namespace
{

QString likePattern(QString value, bool exactName)
{
    value = value.trimmed();
    value.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
    value.replace(QStringLiteral("%"), QStringLiteral("\\%"));
    value.replace(QStringLiteral("_"), QStringLiteral("\\_"));
    return exactName ? value : QStringLiteral("%") + value + QStringLiteral("%");
}

using PersonSearchClause = darkeye::querySql::Clause;

void appendCriteria(PersonSearchClause &clause, const darkeye::PersonCriteria &search,
                    darkeye::PersonKind kind, const QString &entityTable,
                    const QString &nameTable, const QString &idColumn)
{
    if (!search.name.trimmed().isEmpty())
    {
        clause.sql += QStringLiteral(" AND EXISTS (SELECT 1 FROM %1 filtered_name "
                                     "WHERE filtered_name.%2=%3.%2 AND ("
                                     "filtered_name.cn LIKE ? ESCAPE '\\' OR "
                                     "filtered_name.jp LIKE ? ESCAPE '\\' OR "
                                     "filtered_name.en LIKE ? ESCAPE '\\' OR "
                                     "filtered_name.kana LIKE ? ESCAPE '\\' OR "
                                     "filtered_name.zh_tw LIKE ? ESCAPE '\\' OR "
                                     "filtered_name.ko LIKE ? ESCAPE '\\'))")
                          .arg(nameTable, idColumn, entityTable);
        const QString pattern = likePattern(search.name, search.exactName);
        for (int index = 0; index < 6; ++index)
            clause.values.append(pattern);
    }
    if (kind == darkeye::PersonKind::Actress && !search.cup.trimmed().isEmpty())
    {
        clause.sql += QStringLiteral(" AND actress.cup=?");
        clause.values.append(search.cup.trimmed());
    }
    if (search.restrictToIncludedIds)
        darkeye::querySql::restrictToIds(clause, entityTable + u'.' + idColumn, search.includedIds);
}

PersonSearchClause buildSearchClause(const darkeye::PersonSearch &search,
                                     const QString &entityTable, const QString &nameTable,
                                     const QString &idColumn)
{
    PersonSearchClause clause{QStringLiteral(" WHERE 1=1"), {}};
    const auto append = [&](PersonSearchClause &target, const darkeye::PersonCriteria &criteria) {
        appendCriteria(target, criteria, search.kind, entityTable, nameTable, idColumn);
    };
    append(clause, search);
    if (search.condition)
        clause.sql += QStringLiteral(" AND ")
                      + darkeye::querySql::conditionSql(*search.condition, clause.values, append);
    if (search.sortOrder == darkeye::PersonSortOrder::BirthdayAscending ||
        search.sortOrder == darkeye::PersonSortOrder::BirthdayDescending)
    {
        clause.sql +=
            QStringLiteral(" AND %1.birthday IS NOT NULL AND %1.birthday!=''").arg(entityTable);
    }
    if (search.kind == darkeye::PersonKind::Actress &&
        (search.sortOrder == darkeye::PersonSortOrder::DebutAscending ||
         search.sortOrder == darkeye::PersonSortOrder::DebutDescending))
    {
        clause.sql +=
            QStringLiteral(" AND actress.debut_date IS NOT NULL AND actress.debut_date!=''");
    }
    if (search.kind == darkeye::PersonKind::Actress &&
        (search.sortOrder == darkeye::PersonSortOrder::WaistHipRatioAscending ||
         search.sortOrder == darkeye::PersonSortOrder::WaistHipRatioDescending))
    {
        clause.sql += QStringLiteral(" AND actress.waist IS NOT NULL AND actress.hip IS NOT NULL "
                                     "AND actress.hip!=0");
    }
    return clause;
}

bool bindAndExec(QSqlQuery &query, const QString &sql, const QVariantList &values,
                 QString *errorMessage)
{
    query.prepare(sql);
    for (const QVariant &value : values)
        query.addBindValue(value);
    if (query.exec())
        return true;
    if (errorMessage != nullptr)
        *errorMessage = query.lastError().text();
    return false;
}

QSet<qint64> queryIds(const QSqlDatabase &database, const PersonSearchClause &clause,
                     QString *errorMessage)
{
    QSqlQuery query(database);
    if (!bindAndExec(query, clause.sql, clause.values, errorMessage)) return {};

    QSet<qint64> ids;
    while (query.next()) ids.insert(query.value(0).toLongLong());
    if (query.lastError().isValid()) {
        if (errorMessage) *errorMessage = query.lastError().text();
        return {};
    }
    return ids;
}

QString sortClause(const darkeye::PersonSearch &search, const QString &table,
                   const QString &idColumn, QVariantList &values)
{
    using darkeye::PersonSortOrder;
    switch (search.sortOrder)
    {
    case PersonSortOrder::Random:
        values.append(search.randomSeed);
        values.append(search.randomSeed2);
        return QStringLiteral(" ORDER BY (((%1.%2 * ?) % 1000003) + "
                              "((%1.%2 * %1.%2 * ?) % 1000033)) % 1000037, %1.%2")
            .arg(table, idColumn);
    case PersonSortOrder::CreatedAscending:
        return QStringLiteral(" ORDER BY %1.create_time, %1.%2").arg(table, idColumn);
    case PersonSortOrder::ImageFirst:
        return QStringLiteral(" ORDER BY CASE WHEN %1.%2 IS NOT NULL AND %1.%2!='' "
                              "THEN 0 ELSE 1 END, %1.%3")
            .arg(table,
                 search.kind == darkeye::PersonKind::Actress ? QStringLiteral("image_urlA")
                                                             : QStringLiteral("image_url"),
                 idColumn);
    case PersonSortOrder::BirthdayAscending:
        return QStringLiteral(" ORDER BY %1.birthday DESC, %1.%2").arg(table, idColumn);
    case PersonSortOrder::BirthdayDescending:
        return QStringLiteral(" ORDER BY %1.birthday, %1.%2").arg(table, idColumn);
    case PersonSortOrder::DebutAscending:
        return QStringLiteral(" ORDER BY %1.debut_date, %1.%2").arg(table, idColumn);
    case PersonSortOrder::DebutDescending:
        return QStringLiteral(" ORDER BY %1.debut_date DESC, %1.%2").arg(table, idColumn);
    case PersonSortOrder::HeightAscending:
        return QStringLiteral(" ORDER BY %1.height, %1.%2").arg(table, idColumn);
    case PersonSortOrder::HeightDescending:
        return QStringLiteral(" ORDER BY %1.height DESC, %1.%2").arg(table, idColumn);
    case PersonSortOrder::CupAscending:
        return QStringLiteral(" ORDER BY %1.cup, %1.%2").arg(table, idColumn);
    case PersonSortOrder::CupDescending:
        return QStringLiteral(" ORDER BY %1.cup DESC, %1.%2").arg(table, idColumn);
    case PersonSortOrder::WaistHipRatioAscending:
        return QStringLiteral(" ORDER BY ROUND(%1.waist * 1.0 / NULLIF(%1.hip, 0), 2), %1.%2")
            .arg(table, idColumn);
    case PersonSortOrder::WaistHipRatioDescending:
        return QStringLiteral(" ORDER BY ROUND(%1.waist * 1.0 / NULLIF(%1.hip, 0), "
                              "2) DESC, %1.%2")
            .arg(table, idColumn);
    case PersonSortOrder::PublicWorkCountAscending:
    case PersonSortOrder::PublicWorkCountDescending:
    case PersonSortOrder::PrivateWorkCountAscending:
    case PersonSortOrder::PrivateWorkCountDescending: {
        const bool ascending = search.sortOrder == PersonSortOrder::PublicWorkCountAscending ||
                               search.sortOrder == PersonSortOrder::PrivateWorkCountAscending;
        return QStringLiteral(" ORDER BY COALESCE(appearances.work_count, 0) %3, %1.%2")
            .arg(table, idColumn, ascending ? QStringLiteral("ASC") : QStringLiteral("DESC"));
    }
    case PersonSortOrder::CreatedDescending:
    default:
        return QStringLiteral(" ORDER BY %1.create_time DESC, %1.%2").arg(table, idColumn);
    }
}

} // namespace

namespace darkeye
{

std::optional<bool> PersonRepository::exists(PersonKind kind, qint64 id) const
{
    const auto table = kind == PersonKind::Actress ? QStringLiteral("actress") : QStringLiteral("actor");
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT 1 FROM %1 WHERE %1_id=?").arg(table));
    query.addBindValue(id);
    if (!query.exec()) return std::nullopt;
    if (query.next()) return true;
    if (query.lastError().isValid()) return std::nullopt;
    return false;
}

PersonRepository::PersonRepository(QSqlDatabase database) : m_database(std::move(database)) {}

std::optional<qint64> PersonRepository::create(PersonKind kind, const QString &chineseName,
                                               const QString &japaneseName, QString *errorMessage)
{
    if (chineseName.trimmed().isEmpty() && japaneseName.trimmed().isEmpty())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("人物至少需要一个名称");
        }
        return std::nullopt;
    }
    const QString entityTable =
        kind == PersonKind::Actress ? QStringLiteral("actress") : QStringLiteral("actor");
    const QString nameTable =
        kind == PersonKind::Actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
    const QString idColumn =
        kind == PersonKind::Actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");

    Transaction transaction(m_database, Transaction::Mode::Savepoint);
    if (!transaction.isActive(errorMessage))
        return std::nullopt;
    QSqlQuery entityQuery(m_database);
    if (!entityQuery.exec(QStringLiteral("INSERT INTO %1 DEFAULT VALUES").arg(entityTable)))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = entityQuery.lastError().text();
        }
        return std::nullopt;
    }
    const qint64 personId = entityQuery.lastInsertId().toLongLong();

    QSqlQuery nameQuery(m_database);
    nameQuery.prepare(QStringLiteral("INSERT INTO %1(%2, name_type, cn, jp) VALUES(?, 1, ?, ?)")
                          .arg(nameTable, idColumn));
    nameQuery.addBindValue(personId);
    nameQuery.addBindValue(chineseName.trimmed());
    nameQuery.addBindValue(japaneseName.trimmed());
    if (!nameQuery.exec() || !transaction.commit())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = nameQuery.lastError().text().isEmpty() ? transaction.errorString()
                                                                   : nameQuery.lastError().text();
        }
        return std::nullopt;
    }
    DatabaseChanges::record(m_database, kind == PersonKind::Actress ? ActressesChanged : ActorsChanged);
    return personId;
}

std::optional<qint64> PersonRepository::findByName(PersonKind kind, const QString &name,
                                                   QString *errorMessage, NameMatch match) const
{
    const QString table =
        kind == PersonKind::Actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
    const QString idColumn =
        kind == PersonKind::Actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");
    QSqlQuery query(m_database);
    query.prepare((match == NameMatch::Unique
                       ? QStringLiteral("SELECT DISTINCT %1 FROM %2 WHERE cn=? OR jp=? OR en=? OR zh_tw=? OR ko=? LIMIT 2")
                       : QStringLiteral("SELECT %1 FROM %2 WHERE cn=? OR jp=? OR en=? OR zh_tw=? OR ko=? LIMIT 1"))
                      .arg(idColumn, table));
    const QString trimmedName = name.trimmed();
    for (int column = 0; column < 5; ++column)
        query.addBindValue(trimmedName);
    if (!query.exec())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = query.lastError().text();
        }
        return std::nullopt;
    }
    if (!query.next())
        return std::nullopt;
    const qint64 id = query.value(0).toLongLong();
    if (match == NameMatch::Unique && query.next())
    {
        if (errorMessage)
            *errorMessage = QStringLiteral("人物名称匹配到多个实体：%1").arg(trimmedName);
        return std::nullopt;
    }
    return id;
}

QList<PersonSummary> PersonRepository::search(const PersonSearch &search,
                                              QString *errorMessage) const
{
    const bool actress = search.kind == PersonKind::Actress;
    const QString entityTable = actress ? QStringLiteral("actress") : QStringLiteral("actor");
    const QString nameTable =
        actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
    const QString idColumn = actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");
    const QString imageColumn =
        actress ? QStringLiteral("image_urlA") : QStringLiteral("image_url");
    PersonSearchClause clause = buildSearchClause(search, entityTable, nameTable, idColumn);
    const QString nameIdColumn =
        actress ? QStringLiteral("actress_name_id") : QStringLiteral("actor_name_id");
    QString sql = QStringLiteral(
        "SELECT %1.%2, %1.%3, names.cn, names.jp, names.en, names.kana, names.zh_tw, names.ko "
        "FROM %1 LEFT JOIN %4 names ON names.%5 = (SELECT primary_name.%5 FROM %4 primary_name "
        "WHERE primary_name.%2=%1.%2 ORDER BY primary_name.name_type DESC, primary_name.%5 LIMIT 1)")
        .arg(entityTable, idColumn, imageColumn, nameTable, nameIdColumn);
    QVariantList values;
    const bool privateCount = sortsByPrivateWorkCount(search.sortOrder);
    if (privateCount || search.sortOrder == PersonSortOrder::PublicWorkCountAscending ||
        search.sortOrder == PersonSortOrder::PublicWorkCountDescending)
    {
        const QString relationTable = actress ? QStringLiteral("work_actress_relation")
                                              : QStringLiteral("work_actor_relation");
        PersonSearchClause workFilter{QStringLiteral(" WHERE work.is_deleted=0"), {}};
        if (privateCount)
            querySql::restrictToIds(workFilter, QStringLiteral("work.work_id"), search.privateWorkIds);
        sql += QStringLiteral(
            " LEFT JOIN (SELECT cast_member.%2, COUNT(DISTINCT work.work_id) AS work_count "
            "FROM %3 cast_member JOIN work ON work.work_id=cast_member.work_id%4 "
            "GROUP BY cast_member.%2) appearances ON appearances.%2=%1.%2")
                   .arg(entityTable, idColumn, relationTable, workFilter.sql);
        values = std::move(workFilter.values);
    }
    sql += clause.sql;
    values += clause.values;
    sql += sortClause(search, entityTable, idColumn, values);
    sql += QStringLiteral(" LIMIT ? OFFSET ?");
    values.append(qMax(1, search.limit));
    values.append(qMax(0, search.offset));

    QSqlQuery query(m_database);
    if (!bindAndExec(query, sql, values, errorMessage))
        return {};
    QList<PersonSummary> people;
    while (query.next())
    {
        const PersonName names{
            .chinese = query.value(2).toString(),
            .japanese = query.value(3).toString(),
            .english = query.value(4).toString(),
            .kana = query.value(5).toString(),
            .traditionalChinese = query.value(6).toString(),
            .korean = query.value(7).toString(),
        };
        QString displayName = names.displayName(search.interfaceLocale);
        QStringList alternateNames{names.chinese.trimmed(), names.japanese.trimmed(),
                                   names.english.trimmed(), names.kana.trimmed(),
                                   names.traditionalChinese.trimmed(), names.korean.trimmed()};
        alternateNames.removeAll(displayName);
        alternateNames.removeAll(QString{});
        alternateNames.removeDuplicates();
        if (displayName.isEmpty()) displayName = QStringLiteral("未命名");
        people.append({query.value(0).toLongLong(), displayName, query.value(1).toString(),
                       std::move(alternateNames)});
    }
    if (query.lastError().isValid()) {
        if (errorMessage) *errorMessage = query.lastError().text();
        return {};
    }
    return people;
}

std::optional<int> PersonRepository::count(const PersonSearch &search, QString *errorMessage) const
{
    const bool actress = search.kind == PersonKind::Actress;
    const QString entityTable = actress ? QStringLiteral("actress") : QStringLiteral("actor");
    const QString nameTable =
        actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
    const QString idColumn = actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");
    const PersonSearchClause clause = buildSearchClause(search, entityTable, nameTable, idColumn);
    QSqlQuery query(m_database);
    if (!bindAndExec(query, QStringLiteral("SELECT COUNT(*) FROM %1").arg(entityTable) + clause.sql,
                     clause.values, errorMessage) ||
        !query.next())
    {
        return std::nullopt;
    }
    return query.value(0).toInt();
}

QSet<qint64> PersonRepository::matchingPersonIds(const PersonSearch &search, QString *errorMessage) const
{
    const bool actress = search.kind == PersonKind::Actress;
    const QString entityTable = actress ? QStringLiteral("actress") : QStringLiteral("actor");
    const QString nameTable =
        actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
    const QString idColumn = actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");
    auto clause = buildSearchClause(search, entityTable, nameTable, idColumn);
    clause.sql.prepend(QStringLiteral("SELECT %1 FROM %2").arg(idColumn, entityTable));
    return queryIds(m_database, clause, errorMessage);
}

QSet<qint64> PersonRepository::relatedWorkIds(
    PersonKind kind, const QSet<qint64> &personIds, QString *errorMessage) const
{
    if (personIds.isEmpty()) return {};
    const bool actress = kind == PersonKind::Actress;
    const QString relation = actress ? QStringLiteral("work_actress_relation")
                                     : QStringLiteral("work_actor_relation");
    const QString column = actress ? QStringLiteral("cast_member.actress_id")
                                   : QStringLiteral("cast_member.actor_id");
    PersonSearchClause clause{
        QStringLiteral("SELECT DISTINCT work.work_id FROM %1 cast_member "
                       "JOIN work ON work.work_id=cast_member.work_id WHERE work.is_deleted=0").arg(relation), {}};
    querySql::restrictToIds(clause, column, personIds);
    return queryIds(m_database, clause, errorMessage);
}

QList<qint64> PersonRepository::actressIdsNeedingUpdate(QString *errorMessage) const
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT actress_id FROM actress WHERE need_update=1 ORDER BY actress_id")))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return {};
    }

    QList<qint64> ids;
    while (query.next())
        ids.append(query.value(0).toLongLong());
    return ids;
}

QStringList PersonRepository::nameSuggestions(PersonKind kind) const
{
    const QString table =
        kind == PersonKind::Actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT name FROM (SELECT cn AS name FROM %1 UNION "
                                   "SELECT jp FROM %1 "
                                   "UNION SELECT en FROM %1 UNION SELECT kana FROM %1 "
                                   "UNION SELECT zh_tw FROM %1 UNION SELECT ko FROM %1) "
                                   "WHERE name IS NOT NULL AND name!='' ORDER BY name")
                        .arg(table)))
    {
        return {};
    }
    QStringList names;
    while (query.next())
        names.append(query.value(0).toString());
    return names;
}

QStringList PersonRepository::cupOptions() const
{
    QSqlQuery query(m_database);
    if (!query.exec(
            QStringLiteral("SELECT DISTINCT cup FROM actress WHERE cup IS NOT NULL AND cup!='' "
                           "ORDER BY cup")))
    {
        return {};
    }
    QStringList cups;
    while (query.next())
        cups.append(query.value(0).toString());
    return cups;
}

std::optional<PersonDetails> PersonRepository::findDetails(PersonKind kind, qint64 personId,
                                                           QString *errorMessage) const
{
    const bool actress = kind == PersonKind::Actress;
    const QString entityTable = actress ? QStringLiteral("actress") : QStringLiteral("actor");
    const QString idColumn = actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");
    QSqlQuery entity(m_database);
    if (actress)
    {
        entity.prepare(
            QStringLiteral("SELECT image_urlA,birthday,height,bust,waist,hip,cup,debut_date,"
                           "need_update,minnano_url,notes,birthplace,avatar_locked FROM actress WHERE actress_id=?"));
    }
    else
    {
        entity.prepare(
            QStringLiteral("SELECT image_url,birthday,height,handsome,fat,need_update,notes,avatar_locked "
                           "FROM actor WHERE actor_id=?"));
    }
    entity.addBindValue(personId);
    if (!entity.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = entity.lastError().text();
        return std::nullopt;
    }
    if (!entity.next())
        return std::nullopt;

    PersonDetails details;
    details.kind = kind;
    details.id = personId;
    details.imagePath = entity.value(0).toString();
    details.avatarLocked = entity.value(actress ? 12 : 7).toBool();
    details.birthday = entity.value(1).toString();
    if (!entity.value(2).isNull())
        details.height = entity.value(2).toInt();
    if (actress)
    {
        if (!entity.value(3).isNull())
            details.bust = entity.value(3).toInt();
        if (!entity.value(4).isNull())
            details.waist = entity.value(4).toInt();
        if (!entity.value(5).isNull())
            details.hip = entity.value(5).toInt();
        details.cup = entity.value(6).toString();
        details.debutDate = entity.value(7).toString();
        details.needUpdate = entity.value(8).toBool();
        details.minnanoUrl = entity.value(9).toString();
        details.notes = entity.value(10).toString();
        details.birthplace = entity.value(11).toString();
    }
    else
    {
        if (!entity.value(3).isNull())
            details.handsome = entity.value(3).toInt();
        if (!entity.value(4).isNull())
            details.fat = entity.value(4).toInt();
        details.needUpdate = entity.value(5).toBool();
        details.notes = entity.value(6).toString();
    }

    if (actress)
    {
        QSqlQuery reference(m_database);
        if (!reference.exec(QStringLiteral(
                "SELECT height,bust,waist,hip,cup FROM actress "
                "WHERE height IS NOT NULL AND height!=0 "
                "AND waist IS NOT NULL AND waist!=0 "
                "AND hip IS NOT NULL AND hip!=0 "
                "AND bust IS NOT NULL AND bust!=0 AND cup IS NOT NULL")))
        {
            if (errorMessage != nullptr)
                *errorMessage = reference.lastError().text();
            return std::nullopt;
        }
        while (reference.next())
        {
            PersonBodyMetrics metrics;
            if (!reference.value(0).isNull()) metrics.height = reference.value(0).toInt();
            if (!reference.value(1).isNull()) metrics.bust = reference.value(1).toInt();
            if (!reference.value(2).isNull()) metrics.waist = reference.value(2).toInt();
            if (!reference.value(3).isNull()) metrics.hip = reference.value(3).toInt();
            metrics.cup = reference.value(4).toString();
            details.bodyReference.append(std::move(metrics));
        }
    }

    const QString nameTable =
        actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
    const QString nameIdColumn =
        actress ? QStringLiteral("actress_name_id") : QStringLiteral("actor_name_id");
    QSqlQuery names(m_database);
    if (actress)
    {
        names.prepare(
            QStringLiteral("WITH RECURSIVE name_chain AS ("
                           "SELECT actress_name_id,cn,jp,en,kana,zh_tw,ko,redirect_actress_name_id,1 level "
                           "FROM actress_name WHERE actress_id=? "
                           "AND redirect_actress_name_id IS NULL UNION ALL "
                           "SELECT child.actress_name_id,child.cn,child.jp,child.en,child.kana,child.zh_tw,child.ko,"
                           "child.redirect_actress_name_id,parent.level+1 FROM actress_name child "
                           "JOIN name_chain parent ON child.redirect_actress_name_id="
                           "parent.actress_name_id WHERE child.actress_id=?) "
                           "SELECT actress_name_id,cn,jp,en,kana,zh_tw,ko FROM name_chain ORDER BY level"));
        names.addBindValue(personId);
        names.addBindValue(personId);
    }
    else
    {
        names.prepare(QStringLiteral("SELECT %1,cn,jp,en,kana,zh_tw,ko FROM %2 WHERE %3=? "
                                     "ORDER BY name_type DESC,actor_name_id")
                          .arg(nameIdColumn, nameTable, idColumn));
        names.addBindValue(personId);
    }
    if (!names.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = names.lastError().text();
        return std::nullopt;
    }
    while (names.next())
    {
        details.names.append({names.value(0).toLongLong(), names.value(1).toString(),
                              names.value(2).toString(), names.value(3).toString(),
                              names.value(4).toString(), names.value(5).toString(),
                              names.value(6).toString()});
    }

    const QString relationTable =
        actress ? QStringLiteral("work_actress_relation") : QStringLiteral("work_actor_relation");
    QSqlQuery works(m_database);
    works.prepare(QStringLiteral("SELECT work.work_id,work.serial_number,work.cn_title,"
                                 "work.release_date,work.image_url,wtr.tag_id,"
                                 "CASE WHEN (SELECT jp_name FROM maker WHERE maker_id=p.maker_id) "
                                 " IS NULL THEN 0 ELSE 1 END,work.image2_url "
                                 "FROM work JOIN %1 relation "
                                 "ON relation.work_id=work.work_id "
                                 "LEFT JOIN work_tag_relation wtr ON wtr.work_id=work.work_id "
                                 "AND wtr.tag_id IN (1,2,3) "
                                 "LEFT JOIN prefix_maker_relation p ON p.prefix="
                                 "SUBSTR(work.serial_number,1,INSTR(work.serial_number,'-')-1) "
                                 "WHERE relation.%2=? "
                                 "ORDER BY work.release_date DESC")
                      .arg(relationTable, idColumn));
    works.addBindValue(personId);
    if (!works.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = works.lastError().text();
        return std::nullopt;
    }
    while (works.next())
    {
        details.works.append({works.value(0).toLongLong(), works.value(1).toString(),
                              works.value(2).toString(), works.value(3).toString(),
                              works.value(4).toString(), works.value(5).toInt(),
                              works.value(6).toBool(), works.value(7).toString()});
    }
    return details;
}

std::optional<qint64> PersonRepository::lockAllActressAvatars(QString *errorMessage)
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("UPDATE actress SET avatar_locked=1 WHERE avatar_locked=0")))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return std::nullopt;
    }
    if (query.numRowsAffected() > 0) DatabaseChanges::record(m_database, ActressMetadataChanged);
    return query.numRowsAffected();
}

bool PersonRepository::allowsCrawledAvatar(PersonKind kind, qint64 personId) const
{
    QSqlQuery query(m_database);
    query.prepare(kind == PersonKind::Actress
                      ? QStringLiteral("SELECT avatar_locked FROM actress WHERE actress_id=?")
                      : QStringLiteral("SELECT avatar_locked FROM actor WHERE actor_id=?"));
    query.addBindValue(personId);
    return query.exec() && query.next() && !query.value(0).toBool();
}

bool PersonRepository::updateDetails(const PersonDetails &details, QString *errorMessage,
                                     PersonUpdateOptions options)
{
    if (details.id <= 0 || details.names.isEmpty())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("人物必须包含有效 ID 和至少一个姓名");
        return false;
    }
    const auto nameIsEmpty = [](const PersonName &name)
    {
        return name.chinese.trimmed().isEmpty() && name.japanese.trimmed().isEmpty() &&
               name.english.trimmed().isEmpty() && name.kana.trimmed().isEmpty() &&
               name.traditionalChinese.trimmed().isEmpty() && name.korean.trimmed().isEmpty();
    };
    for (const PersonName &name : details.names)
    {
        if (nameIsEmpty(name))
        {
            if (errorMessage != nullptr)
                *errorMessage = QStringLiteral("姓名行不能全部为空");
            return false;
        }
    }

    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return false;
    const bool actress = details.kind == PersonKind::Actress;
    const QString imagePath = details.imagePath.trimmed();
    const QVariant avatar = options.updateAvatar
        ? QVariant(imagePath.isEmpty() ? QStringLiteral("") : imagePath) : QVariant();
    QSqlQuery entity(m_database);
    if (actress)
    {
        entity.prepare(QStringLiteral(
            "UPDATE actress SET image_urlA=COALESCE(?,image_urlA),birthday=?,birthplace=?,height=?,bust=?,waist=?,hip=?,"
            "cup=?,debut_date=?,need_update=?,minnano_url=?,notes=?,avatar_locked=COALESCE(?,avatar_locked),"
            "update_time=datetime('now','localtime') WHERE actress_id=? AND (?=0 OR avatar_locked=0)"));
        entity.addBindValue(avatar);
        entity.addBindValue(details.birthday.trimmed());
        entity.addBindValue(details.birthplace.trimmed());
        entity.addBindValue(details.height.has_value() ? QVariant(*details.height) : QVariant());
        entity.addBindValue(details.bust.has_value() ? QVariant(*details.bust) : QVariant());
        entity.addBindValue(details.waist.has_value() ? QVariant(*details.waist) : QVariant());
        entity.addBindValue(details.hip.has_value() ? QVariant(*details.hip) : QVariant());
        entity.addBindValue(details.cup.trimmed());
        entity.addBindValue(details.debutDate.trimmed());
        entity.addBindValue(details.needUpdate ? 1 : 0);
        entity.addBindValue(details.minnanoUrl.trimmed());
        entity.addBindValue(details.notes.trimmed());
    }
    else
    {
        entity.prepare(
            QStringLiteral("UPDATE actor SET image_url=COALESCE(?,image_url),birthday=?,height=?,handsome=?,fat=?,"
                           "need_update=?,notes=?,avatar_locked=COALESCE(?,avatar_locked) "
                           "WHERE actor_id=? AND (?=0 OR avatar_locked=0)"));
        entity.addBindValue(avatar);
        entity.addBindValue(details.birthday.trimmed());
        entity.addBindValue(details.height.has_value() ? QVariant(*details.height) : QVariant());
        entity.addBindValue(details.handsome.has_value() ? QVariant(*details.handsome)
                                                         : QVariant());
        entity.addBindValue(details.fat.has_value() ? QVariant(*details.fat) : QVariant());
        entity.addBindValue(details.needUpdate ? 1 : 0);
        entity.addBindValue(details.notes.trimmed());
    }
    entity.addBindValue(options.updateAvatarLock ? QVariant(details.avatarLocked ? 1 : 0) : QVariant());
    entity.addBindValue(details.id);
    entity.addBindValue(options.crawledAvatar ? 1 : 0);
    if (!entity.exec() || entity.numRowsAffected() != 1)
    {
        if (errorMessage != nullptr)
            *errorMessage = entity.lastError().isValid() ? entity.lastError().text()
                : options.crawledAvatar ? QStringLiteral("头像已锁定或人物不存在，请重新提交修改")
                                : QStringLiteral("人物不存在");
        return false;
    }

    const QString nameTable =
        actress ? QStringLiteral("actress_name") : QStringLiteral("actor_name");
    const QString idColumn = actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");
    const QString nameIdColumn =
        actress ? QStringLiteral("actress_name_id") : QStringLiteral("actor_name_id");

    // Match update_actress_name() in the Python application: retain existing
    // name rows and their identities, remove only rows the editor removed, and
    // then rebuild the redirect chain.  Deleting every row first breaks any
    // external reference to actress_name and can fail under foreign-key checks.
    QSet<qint64> existingNameIds;
    QSqlQuery existingNames(m_database);
    QHash<qint64, QPair<QString, QString>> labels;
    existingNames.prepare(QStringLiteral("SELECT %1,cn,jp FROM %2 WHERE %3=?")
                              .arg(nameIdColumn, nameTable, idColumn));
    existingNames.addBindValue(details.id);
    if (!existingNames.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = existingNames.lastError().text();
        return false;
    }
    while (existingNames.next()) {
        const auto id = existingNames.value(0).toLongLong();
        existingNameIds.insert(id);
        if (actress) labels.insert(id, {existingNames.value(1).toString(), existingNames.value(2).toString()});
    }
    if (existingNames.lastError().isValid()) {
        if (errorMessage) *errorMessage = existingNames.lastError().text();
        return false;
    }

    QSet<qint64> submittedNameIds;
    for (const PersonName &name : details.names)
    {
        if (name.id > 0)
            submittedNameIds.insert(name.id);
    }
    for (const qint64 nameId : submittedNameIds)
    {
        if (!existingNameIds.contains(nameId))
        {
            if (errorMessage != nullptr)
                *errorMessage = QStringLiteral("姓名不属于当前人物");
            return false;
        }
    }
    if (actress)
    {
        QSqlQuery unlink(m_database);
        unlink.prepare(QStringLiteral(
            "UPDATE actress_name SET redirect_actress_name_id=NULL WHERE actress_id=?"));
        unlink.addBindValue(details.id);
        if (!unlink.exec())
        {
            if (errorMessage != nullptr)
                *errorMessage = unlink.lastError().text();
            return false;
        }
    }
    const QSet<qint64> deletedNameIds = existingNameIds - submittedNameIds;
    for (const qint64 nameId : deletedNameIds)
    {
        QSqlQuery removeName(m_database);
        removeName.prepare(QStringLiteral("DELETE FROM %1 WHERE %2=? AND %3=?")
                               .arg(nameTable, nameIdColumn, idColumn));
        removeName.addBindValue(nameId);
        removeName.addBindValue(details.id);
        if (!removeName.exec() || removeName.numRowsAffected() != 1)
        {
            if (errorMessage != nullptr)
                *errorMessage = removeName.lastError().text().isEmpty()
                                    ? QStringLiteral("删除姓名失败")
                                    : removeName.lastError().text();
            return false;
        }
    }

    qint64 previousNameId = 0;
    for (qsizetype index = 0; index < details.names.size(); ++index)
    {
        const PersonName &name = details.names.at(index);
        if (name.id > 0)
        {
            QSqlQuery updateName(m_database);
            if (actress)
            {
                updateName.prepare(QStringLiteral(
                    "UPDATE actress_name SET name_type=?,cn=?,jp=?,en=?,kana=?,zh_tw=NULLIF(?,''),ko=NULLIF(?,''),"
                    "redirect_actress_name_id=? WHERE actress_name_id=? AND actress_id=?"));
            }
            else
            {
                updateName.prepare(QStringLiteral(
                    "UPDATE actor_name SET name_type=?,cn=?,jp=?,en=?,kana=?,zh_tw=NULLIF(?,''),ko=NULLIF(?,'') "
                    "WHERE actor_name_id=? AND actor_id=?"));
            }
            updateName.addBindValue(index == 0 ? 1 : 0);
            updateName.addBindValue(name.chinese.trimmed());
            updateName.addBindValue(name.japanese.trimmed());
            updateName.addBindValue(name.english.trimmed());
            updateName.addBindValue(name.kana.trimmed());
            updateName.addBindValue(name.traditionalChinese.trimmed());
            updateName.addBindValue(name.korean.trimmed());
            if (actress)
                updateName.addBindValue(previousNameId > 0 ? QVariant(previousNameId) : QVariant());
            updateName.addBindValue(name.id);
            updateName.addBindValue(details.id);
            if (!updateName.exec() || updateName.numRowsAffected() != 1)
            {
                if (errorMessage != nullptr)
                    *errorMessage = updateName.lastError().text().isEmpty()
                                        ? QStringLiteral("更新姓名失败")
                                        : updateName.lastError().text();
                return false;
            }
            previousNameId = name.id;
        }
        else
        {
            QSqlQuery insertName(m_database);
            if (actress)
            {
                insertName.prepare(QStringLiteral(
                    "INSERT INTO actress_name(actress_id,name_type,cn,jp,en,kana,zh_tw,ko,"
                    "redirect_actress_name_id) VALUES(?,?,?,?,?,?,NULLIF(?,''),NULLIF(?,''),?)"));
            }
            else
            {
                insertName.prepare(QStringLiteral(
                    "INSERT INTO actor_name(actor_id,name_type,cn,jp,en,kana,zh_tw,ko) "
                    "VALUES(?,?,?,?,?,?,NULLIF(?,''),NULLIF(?,''))"));
            }
            insertName.addBindValue(details.id);
            insertName.addBindValue(index == 0 ? 1 : 0);
            insertName.addBindValue(name.chinese.trimmed());
            insertName.addBindValue(name.japanese.trimmed());
            insertName.addBindValue(name.english.trimmed());
            insertName.addBindValue(name.kana.trimmed());
            insertName.addBindValue(name.traditionalChinese.trimmed());
            insertName.addBindValue(name.korean.trimmed());
            if (actress)
                insertName.addBindValue(previousNameId > 0 ? QVariant(previousNameId) : QVariant());
            if (!insertName.exec())
            {
                if (errorMessage != nullptr)
                    *errorMessage = insertName.lastError().text();
                return false;
            }
            previousNameId = insertName.lastInsertId().toLongLong();
        }
    }
    // Only Chinese and Japanese names contribute to graph labels.
    WorkspaceChange change = ActorsChanged;
    if (actress) {
        change = labels.size() == details.names.size() ? ActressMetadataChanged : ActressesChanged;
        for (const auto &name : details.names) {
            const auto it = labels.constFind(name.id);
            if (it == labels.cend() || it->first != name.chinese.trimmed()
                || it->second != name.japanese.trimmed()) {
                change = ActressesChanged;
                break;
            }
        }
    }
    DatabaseChanges::record(m_database, change);
    return transaction.commit(errorMessage);
}

bool PersonRepository::deletePerson(PersonKind kind, qint64 personId, QString *errorMessage)
{
    if (personId <= 0)
    {
        if (errorMessage != nullptr) *errorMessage = QStringLiteral("人物不存在");
        return false;
    }
    const bool actress = kind == PersonKind::Actress;
    const QString relationTable = actress ? QStringLiteral("work_actress_relation")
                                          : QStringLiteral("work_actor_relation");
    const QString idColumn = actress ? QStringLiteral("actress_id") : QStringLiteral("actor_id");
    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return false;
    QSqlQuery references(m_database);
    references.prepare(QStringLiteral("SELECT 1 FROM %1 WHERE %2=? LIMIT 1").arg(relationTable, idColumn));
    references.addBindValue(personId);
    if (!references.exec())
    {
        if (errorMessage != nullptr) *errorMessage = references.lastError().text();
        return false;
    }
    if (references.next())
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "该人物已关联作品，暂时无法删除。");
        return false;
    }
    references.finish();
    QSqlQuery names(m_database);
    names.prepare(QStringLiteral("DELETE FROM %1_name WHERE %2=?")
                      .arg(actress ? QStringLiteral("actress") : QStringLiteral("actor"), idColumn));
    names.addBindValue(personId);
    QSqlQuery entity(m_database);
    entity.prepare(QStringLiteral("DELETE FROM %1 WHERE %2=?")
                       .arg(actress ? QStringLiteral("actress") : QStringLiteral("actor"), idColumn));
    entity.addBindValue(personId);
    if (!names.exec() || !entity.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = names.lastError().isValid() ? names.lastError().text() : entity.lastError().text();
        return false;
    }
    if (entity.numRowsAffected() != 1)
    {
        if (errorMessage != nullptr) *errorMessage = QStringLiteral("人物不存在");
        return false;
    }
    DatabaseChanges::record(m_database, kind == PersonKind::Actress ? ActressesChanged : ActorsChanged);
    return transaction.commit(errorMessage);
}

std::optional<PersonRedirectResult> PersonRepository::redirectPerson(
    PersonKind kind, qint64 sourceId, qint64 targetId, QString *errorMessage,
    const QString &privateDatabasePath)
{
    const auto invalidPeople = [errorMessage]() -> std::optional<PersonRedirectResult> {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "请选择两位不同且存在的人物进行重定向。");
        return std::nullopt;
    };
    if (sourceId <= 0 || targetId <= 0 || sourceId == targetId)
        return invalidPeople();

    const bool actress = kind == PersonKind::Actress;
    const QString table = actress ? QStringLiteral("actress") : QStringLiteral("actor");
    const QString id = table + QStringLiteral("_id");
    const QString image = actress ? QStringLiteral("image_urlA") : QStringLiteral("image_url");
    const bool migrateFavorites = actress && !privateDatabasePath.isEmpty();
    if (migrateFavorites)
    {
        QSqlQuery attach(m_database);
        if (!bindAndExec(attach, QStringLiteral("ATTACH DATABASE ? AS person_redirect_private"),
                         {privateDatabasePath}, errorMessage))
            return std::nullopt;
    }
    const auto detachPrivate = qScopeGuard([this, migrateFavorites] {
        if (migrateFavorites)
            QSqlQuery(m_database).exec(QStringLiteral("DETACH DATABASE person_redirect_private"));
    });

    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return std::nullopt;

    QSqlQuery query(m_database);
    if (!bindAndExec(query, QStringLiteral(
            "SELECT source.%1, target.%1 FROM %2 AS source, %2 AS target "
            "WHERE source.%3=? AND target.%3=?").arg(image, table, id), {sourceId, targetId}, errorMessage))
        return std::nullopt;
    if (!query.next())
        return invalidPeople();
    const PersonRedirectResult result{query.value(0).toString(), query.value(1).toString()};
    query.finish();

    if (actress)
    {
        // Append the source names to the target's existing chain in editor order.
        const QString orderedNames = QStringLiteral(
            "WITH RECURSIVE chain(id,level) AS ("
            "SELECT actress_name_id,1 FROM actress_name WHERE actress_id=? "
            "AND redirect_actress_name_id IS NULL UNION ALL "
            "SELECT name.actress_name_id,chain.level+1 FROM actress_name AS name "
            "JOIN chain ON name.redirect_actress_name_id=chain.id WHERE name.actress_id=?) "
            "SELECT name.actress_name_id,chain.level FROM actress_name AS name LEFT JOIN chain ON chain.id=name.actress_name_id "
            "WHERE name.actress_id=? ORDER BY COALESCE(chain.level,2147483647),name.name_type DESC,name.actress_name_id");
        if (!bindAndExec(query, orderedNames, {targetId, targetId, targetId}, errorMessage))
            return std::nullopt;
        QVariant previousNameId;
        while (query.next())
            if (!query.isNull(1))
                previousNameId = query.value(0);
        if (!bindAndExec(query, orderedNames, {sourceId, sourceId, sourceId}, errorMessage))
            return std::nullopt;
        QList<qint64> sourceNames;
        while (query.next())
            sourceNames.append(query.value(0).toLongLong());
        query.finish();
        for (qint64 nameId : sourceNames)
        {
            if (!bindAndExec(query, QStringLiteral(
                    "UPDATE actress_name SET actress_id=?,name_type=?,redirect_actress_name_id=? "
                    "WHERE actress_name_id=?"),
                    {targetId, previousNameId.isValid() ? 0 : 1, previousNameId, nameId}, errorMessage))
                return std::nullopt;
            previousNameId = nameId;
        }
    }
    else if (!bindAndExec(query, QStringLiteral(
            "INSERT INTO actor_name(actor_id,name_type,cn,jp,en,kana,zh_tw,ko) "
            "SELECT ?,0,cn,jp,en,kana,zh_tw,ko FROM actor_name WHERE actor_id=? "
            "ORDER BY name_type DESC,actor_name_id"), {targetId, sourceId}, errorMessage)
        || !bindAndExec(query, QStringLiteral("DELETE FROM actor_name WHERE actor_id=?"), {sourceId}, errorMessage))
        return std::nullopt;

    const QString relation = QStringLiteral("work_%1_relation").arg(table);
    const QString relationId = relation + QStringLiteral("_id");
    if (!bindAndExec(query, QStringLiteral(
            "DELETE FROM %1 AS source WHERE source.%2=? AND EXISTS (SELECT 1 FROM %1 AS other "
            "WHERE other.work_id=source.work_id AND (other.%2=? OR "
            "(other.%2=source.%2 AND other.%3<source.%3)))").arg(relation, id, relationId),
            {sourceId, targetId}, errorMessage)
        || !bindAndExec(query, QStringLiteral("UPDATE %1 SET %2=? WHERE %2=?").arg(relation, id),
                        {targetId, sourceId}, errorMessage))
        return std::nullopt;
    if (migrateFavorites) {
        if (!bindAndExec(query, QStringLiteral(
             "UPDATE person_redirect_private.favorite_actress SET actress_id=?, jp_name=COALESCE("
             "(SELECT COALESCE(NULLIF(jp,''),NULLIF(cn,''),NULLIF(en,''),NULLIF(kana,''),NULLIF(zh_tw,''),NULLIF(ko,'')) "
             "FROM actress_name WHERE actress_id=? ORDER BY name_type DESC,actress_name_id LIMIT 1),jp_name) "
             "WHERE favorite_actress_id=(SELECT MIN(favorite_actress_id) "
             "FROM person_redirect_private.favorite_actress WHERE actress_id=?) "
             "AND NOT EXISTS (SELECT 1 FROM person_redirect_private.favorite_actress WHERE actress_id=?)"),
             {targetId, targetId, sourceId, targetId}, errorMessage))
            return std::nullopt;
        const bool moved = query.numRowsAffected() > 0;
        if (!bindAndExec(query, QStringLiteral("DELETE FROM person_redirect_private.favorite_actress WHERE actress_id=?"),
                         {sourceId}, errorMessage))
            return std::nullopt;
        if (moved || query.numRowsAffected() > 0)
            transaction.recordAttached(privateDatabasePath, ActressFavoritesChanged);
    }
    if (!bindAndExec(query, QStringLiteral("DELETE FROM %1 WHERE %2=?").arg(table, id), {sourceId}, errorMessage))
        return std::nullopt;
    if (query.numRowsAffected() != 1)
        return invalidPeople();
    DatabaseChanges::record(m_database, actress ? ActressesChanged : ActorsChanged);
    if (!transaction.commit(errorMessage))
        return std::nullopt;
    return result;
}

} // namespace darkeye
