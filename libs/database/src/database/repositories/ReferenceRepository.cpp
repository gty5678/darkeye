#include "database/repositories/ReferenceRepository.h"
#include "QueryExecution.h"

#include "database/Transaction.h"
#include "database/repositories/TagQueryRepository.h"
#include "database/repositories/TagMergeService.h"

#include <QColor>
#include <QHash>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>

namespace darkeye::reference_schema
{

QString tableName(ReferenceKind kind)
{
    switch (kind)
    {
    case ReferenceKind::Maker:
        return QStringLiteral("maker");
    case ReferenceKind::Label:
        return QStringLiteral("label");
    case ReferenceKind::Series:
        return QStringLiteral("series");
    }
    return {};
}

QString idColumn(ReferenceKind kind)
{
    return tableName(kind) + QStringLiteral("_id");
}

QString extraColumn(ReferenceKind kind)
{
    switch (kind)
    {
    case ReferenceKind::Maker:
        return QStringLiteral("logo_url");
    case ReferenceKind::Series:
        return QStringLiteral("related_series");
    case ReferenceKind::Label:
        return {};
    }
    return {};
}

bool hasChineseName(ReferenceKind kind)
{
    return kind == ReferenceKind::Series;
}

} // namespace darkeye::reference_schema

namespace
{

using darkeye::reference_schema::extraColumn;
using darkeye::reference_schema::hasChineseName;
using darkeye::reference_schema::idColumn;
using darkeye::reference_schema::tableName;
using darkeye::ReferenceKind;

QString chineseNameExpression(ReferenceKind kind)
{
    return hasChineseName(kind) ? QStringLiteral("cn_name") : QStringLiteral("NULL");
}

bool validateRecord(const darkeye::ReferenceRecord &record, QString *errorMessage)
{
    const bool hasChinese = hasChineseName(record.kind);
    if (!record.japaneseName.trimmed().isEmpty()
        || (hasChinese && !record.chineseName.trimmed().isEmpty()))
        return true;
    if (errorMessage != nullptr)
        *errorMessage = hasChinese ? QStringLiteral("中文名和日文名不能同时为空")
                                   : QStringLiteral("日文名不能为空");
    return false;
}

std::optional<darkeye::ReferenceRecord>
findRecord(QSqlDatabase database, darkeye::ReferenceKind kind, qint64 id, QString *errorMessage)
{
    const QString extra = extraColumn(kind);
    QSqlQuery query(database);
    query.prepare(QStringLiteral("SELECT %1, %4, jp_name, aliases, detail, %2 "
                                 "FROM %3 WHERE %1=?")
                      .arg(idColumn(kind), extra.isEmpty() ? QStringLiteral("NULL") : extra,
                           tableName(kind), chineseNameExpression(kind)));
    query.addBindValue(id);
    if (!darkeye::querySql::execute(query, errorMessage))
        return std::nullopt;
    if (!query.next())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("参考资料不存在");
        return std::nullopt;
    }
    return darkeye::ReferenceRecord{kind,
                                    query.value(0).toLongLong(),
                                    query.value(1).toString(),
                                    query.value(2).toString(),
                                    query.value(3).toString(),
                                    query.value(4).toString(),
                                    query.value(5).toString()};
}

QString mergedAliases(const darkeye::ReferenceRecord &source,
                      const darkeye::ReferenceRecord &target)
{
    QStringList result;
    QSet<QString> seen;
    const auto append = [&result, &seen](const QString &value)
    {
        const QString normalized = value.trimmed();
        if (normalized.isEmpty() || seen.contains(normalized))
            return;
        seen.insert(normalized);
        result.append(normalized);
    };
    for (const QString &alias : target.aliases.split(',', Qt::SkipEmptyParts))
        append(alias);
    append(source.chineseName);
    append(source.japaneseName);
    for (const QString &alias : source.aliases.split(',', Qt::SkipEmptyParts))
        append(alias);
    return result.join(',');
}

bool validateTag(const darkeye::TagRecord &record, QString *errorMessage)
{
    if (record.name.trimmed().isEmpty())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("标签名称不能为空");
        return false;
    }
    if (!QColor(record.color).isValid())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("标签颜色无效");
        return false;
    }
    return true;
}

bool saveTagAliases(QSqlDatabase database, qint64 tagId, const darkeye::TagRecord &record,
                    QString *errorMessage)
{
    QStringList wanted;
    for (const QString &rawAlias : record.aliases)
    {
        const QString alias = rawAlias.trimmed();
        if (!alias.isEmpty() && alias != record.name.trimmed() && !wanted.contains(alias))
            wanted.append(alias);
    }

    const auto exec = [errorMessage](QSqlQuery &query) {
        if (query.exec())
            return true;
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return false;
    };
    QSqlQuery query(database);
    query.prepare(QStringLiteral("SELECT tag_id, tag_name FROM tag WHERE redirect_tag_id=?"));
    query.addBindValue(tagId);
    if (!exec(query))
        return false;
    QList<qint64> removed;
    while (query.next())
    {
        const QString alias = query.value(1).toString();
        if (!wanted.contains(alias))
            removed.append(query.value(0).toLongLong());
    }

    query.prepare(QStringLiteral("DELETE FROM tag WHERE tag_id=?"));
    for (qint64 id : removed)
    {
        query.bindValue(0, id);
        if (!exec(query))
            return false;
    }

    query.prepare(QStringLiteral(
        "INSERT INTO tag(tag_name, redirect_tag_id, name_language) VALUES(?, ?, NULLIF(?, '')) "
        "ON CONFLICT(tag_name) DO UPDATE SET name_language=excluded.name_language "
        "WHERE tag.redirect_tag_id=excluded.redirect_tag_id"));
    for (const QString &alias : wanted)
    {
        query.bindValue(0, alias);
        query.bindValue(1, tagId);
        query.bindValue(2, record.aliasLanguages.value(alias));
        if (!exec(query))
            return false;
        if (query.numRowsAffected() == 0)
        {
            if (errorMessage)
                *errorMessage = QStringLiteral("标签名称已存在：%1").arg(alias);
            return false;
        }
    }
    return true;
}

} // namespace

namespace darkeye
{

QString TagTypeRecord::displayName(const QString &language) const
{
    QString translated;
    if (language == QStringLiteral("ja"))
        translated = japaneseName;
    else if (language == QStringLiteral("zh_TW"))
        translated = traditionalChineseName;
    else if (language == QStringLiteral("ko"))
        translated = koreanName;
    return translated.trimmed().isEmpty() ? name : translated;
}

QString TagRecord::displayName(const QString &language) const
{
    if (!language.isEmpty() && nameLanguage != language)
    {
        for (const QString &alias : aliases)
            if (aliasLanguages.value(alias) == language)
                return alias;
    }
    return name;
}

std::optional<bool> ReferenceRepository::exists(ReferenceKind kind, qint64 id) const
{
    const auto table = reference_schema::tableName(kind);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT 1 FROM %1 WHERE %1_id=?").arg(table));
    query.addBindValue(id);
    if (!query.exec()) return std::nullopt;
    if (query.next()) return true;
    if (query.lastError().isValid()) return std::nullopt;
    return false;
}

ReferenceRepository::ReferenceRepository(QSqlDatabase database) : m_database(std::move(database)) {}

QList<ReferenceRecord> ReferenceRepository::list(ReferenceKind kind, QString *errorMessage) const
{
    const QString extra = extraColumn(kind);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT %1, %4, jp_name, aliases, detail, %2 "
                                 "FROM %3 ORDER BY %1 DESC")
                      .arg(idColumn(kind), extra.isEmpty() ? QStringLiteral("NULL") : extra,
                           tableName(kind), chineseNameExpression(kind)));
    if (!querySql::execute(query, errorMessage))
        return {};
    QList<ReferenceRecord> records;
    while (query.next())
    {
        records.append({kind, query.value(0).toLongLong(), query.value(1).toString(),
                        query.value(2).toString(), query.value(3).toString(),
                        query.value(4).toString(), query.value(5).toString()});
    }
    return records;
}

std::optional<qint64> ReferenceRepository::create(const ReferenceRecord &record,
                                                  QString *errorMessage)
{
    if (!validateRecord(record, errorMessage))
        return std::nullopt;
    const QString extra = extraColumn(record.kind);
    QSqlQuery query(m_database);
    QString columns = QStringLiteral("jp_name, aliases, detail");
    QString placeholders = QStringLiteral("?, ?, ?");
    if (hasChineseName(record.kind))
    {
        columns.prepend(QStringLiteral("cn_name, "));
        placeholders.prepend(QStringLiteral("?, "));
    }
    if (!extra.isEmpty())
    {
        columns += QStringLiteral(", ") + extra;
        placeholders += QStringLiteral(", ?");
    }
    query.prepare(QStringLiteral("INSERT INTO %1(%2) VALUES(%3)")
                      .arg(tableName(record.kind), columns, placeholders));
    if (hasChineseName(record.kind))
        query.addBindValue(record.chineseName.trimmed());
    query.addBindValue(record.japaneseName.trimmed());
    query.addBindValue(record.aliases.trimmed());
    query.addBindValue(record.detail.trimmed());
    if (!extra.isEmpty())
        query.addBindValue(record.extra.trimmed());
    if (!querySql::execute(query, errorMessage))
        return std::nullopt;
    const auto inserted = query.lastInsertId().toLongLong();
    DatabaseChanges::record(m_database, record.kind == ReferenceKind::Series
        ? WorkspaceChanges(ReferencesChanged) | SeriesChanged : ReferencesChanged);
    return inserted;
}

bool ReferenceRepository::update(const ReferenceRecord &record, QString *errorMessage)
{
    if (record.id <= 0 || !validateRecord(record, errorMessage))
    {
        if (record.id <= 0 && errorMessage != nullptr)
            *errorMessage = QStringLiteral("参考资料 ID 无效");
        return false;
    }
    const QString extra = extraColumn(record.kind);
    QSqlQuery query(m_database);
    QString assignments = QStringLiteral("jp_name=?, aliases=?, detail=?");
    if (hasChineseName(record.kind))
        assignments.prepend(QStringLiteral("cn_name=?, "));
    if (!extra.isEmpty())
        assignments += QStringLiteral(", %1=?").arg(extra);
    query.prepare(QStringLiteral("UPDATE %1 SET %2 WHERE %3=?")
                      .arg(tableName(record.kind), assignments, idColumn(record.kind)));
    if (hasChineseName(record.kind))
        query.addBindValue(record.chineseName.trimmed());
    query.addBindValue(record.japaneseName.trimmed());
    query.addBindValue(record.aliases.trimmed());
    query.addBindValue(record.detail.trimmed());
    if (!extra.isEmpty())
        query.addBindValue(record.extra.trimmed());
    query.addBindValue(record.id);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("参考资料不存在"))) return false;
    DatabaseChanges::record(m_database, record.kind == ReferenceKind::Series
        ? WorkspaceChanges(ReferencesChanged) | SeriesChanged : ReferencesChanged);
    return true;
}

bool ReferenceRepository::remove(ReferenceKind kind, qint64 id, QString *errorMessage)
{
    if (id <= 0)
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("参考资料 ID 无效");
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM %1 WHERE %2=?").arg(tableName(kind), idColumn(kind)));
    query.addBindValue(id);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("参考资料不存在"))) return false;
    DatabaseChanges::record(m_database, kind == ReferenceKind::Series
        ? WorkspaceChanges(ReferencesChanged) | SeriesChanged : ReferencesChanged);
    return true;
}

bool ReferenceRepository::redirect(ReferenceKind kind, qint64 sourceId, qint64 targetId,
                                   QString *errorMessage)
{
    if (sourceId <= 0 || targetId <= 0 || sourceId == targetId)
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("请选择两个不同的有效条目");
        return false;
    }
    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return false;
    const auto source = findRecord(m_database, kind, sourceId, errorMessage);
    const auto target = findRecord(m_database, kind, targetId, errorMessage);
    if (!source.has_value() || !target.has_value())
        return false;

    ReferenceRecord merged = *target;
    merged.aliases = mergedAliases(*source, *target);
    if (!update(merged, errorMessage))
        return false;

    QSqlQuery workUpdate(m_database);
    const QString foreignKey = idColumn(kind);
    workUpdate.prepare(QStringLiteral("UPDATE work SET %1=? WHERE %1=?").arg(foreignKey));
    workUpdate.addBindValue(targetId);
    workUpdate.addBindValue(sourceId);
    if (!workUpdate.exec())
    {
        if (errorMessage != nullptr)
            *errorMessage = workUpdate.lastError().text();
        return false;
    }
    if (kind == ReferenceKind::Maker)
    {
        QSqlQuery prefixUpdate(m_database);
        prefixUpdate.prepare(
            QStringLiteral("UPDATE prefix_maker_relation SET maker_id=? WHERE maker_id=?"));
        prefixUpdate.addBindValue(targetId);
        prefixUpdate.addBindValue(sourceId);
        if (!prefixUpdate.exec())
        {
            if (errorMessage != nullptr)
                *errorMessage = prefixUpdate.lastError().text();
            return false;
        }
    }
    if (!remove(kind, sourceId, errorMessage))
        return false;
    return transaction.commit(errorMessage);
}

std::optional<qint64> ReferenceRepository::resolveTagId(qint64 tagId) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT COALESCE(redirect_tag_id, tag_id) FROM tag WHERE tag_id=?"));
    query.addBindValue(tagId);
    if (!query.exec() || !query.next())
        return std::nullopt;
    return query.value(0).toLongLong();
}

// Include row identities as well as values so a delete/recreate is a conflict.
static const QString tagSnapshotSql = QStringLiteral(
    "json_array(tag.tag_name,tag.tag_type_id,tag.detail,tag.name_language,"
    "aliases.rows_json,links.rows_json)");
static const QString tagSnapshotJoins = QStringLiteral(
    " LEFT JOIN (SELECT redirect_tag_id, json_group_array(json_array(tag_id,tag_name,name_language,"
    "detail,color,tag_type_id) ORDER BY tag_id) rows_json FROM tag WHERE redirect_tag_id IS NOT NULL "
    "GROUP BY redirect_tag_id) aliases ON aliases.redirect_tag_id=tag.tag_id "
    "LEFT JOIN (SELECT tag_id,json_group_array(json_array(work_tag_id,work_id) ORDER BY work_tag_id) "
    "rows_json FROM work_tag_relation GROUP BY tag_id) links ON links.tag_id=tag.tag_id ");

QList<TagRecord> ReferenceRepository::listTags(QString *errorMessage, const QString &typeLanguage, bool forEditing) const
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT tag.tag_id, tag.tag_name, tag.tag_type_id, "
            "COALESCE(tag_type.tag_type_name, ''), COALESCE(tag.color, '#cccccc'), "
            "COALESCE(tag.detail, ''), tag.redirect_tag_id, "
            "tag.name_language, tag_type.name_ja, tag_type.name_zh_tw, tag_type.name_ko, %1 FROM tag %2 "
            "LEFT JOIN tag_type ON tag_type.tag_type_id=tag.tag_type_id "
            "WHERE tag.redirect_tag_id IS NULL "
            "ORDER BY COALESCE(tag_type.tag_order, 2147483647), tag.color").arg(
                forEditing ? tagSnapshotSql : QStringLiteral("NULL"),
                forEditing ? tagSnapshotJoins : QString())))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return {};
    }
    QList<TagRecord> records;
    QHash<qint64, qsizetype> rootRows;
    while (query.next())
    {
        TagRecord record;
        record.id = query.value(0).toLongLong();
        record.name = query.value(1).toString();
        if (!query.value(2).isNull())
            record.typeId = query.value(2).toLongLong();
        const TagTypeRecord type{record.typeId.value_or(0), query.value(3).toString(), 0,
                                 query.value(8).toString(), query.value(9).toString(),
                                 query.value(10).toString()};
        record.typeName = type.displayName(typeLanguage);
        record.color = query.value(4).toString();
        record.detail = query.value(5).toString();
        if (!query.value(6).isNull())
            record.redirectTagId = query.value(6).toLongLong();
        record.nameLanguage = query.value(7).toString();
        record.editSnapshot = query.value(11).toString();
        rootRows.insert(record.id, records.size());
        records.append(record);
    }

    if (!query.exec(QStringLiteral(
            "SELECT redirect_tag_id, tag_name, name_language FROM tag "
            "WHERE redirect_tag_id IS NOT NULL ORDER BY tag_id")))
    {
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return {};
    }
    while (query.next())
    {
        const auto row = rootRows.constFind(query.value(0).toLongLong());
        if (row == rootRows.cend())
            continue;
        auto &record = records[*row];
        const QString alias = query.value(1).toString();
        record.aliases.append(alias);
        if (!query.value(2).isNull())
            record.aliasLanguages.insert(alias, query.value(2).toString());
    }
    return records;
}

QList<TagTypeRecord> ReferenceRepository::listTagTypes(QString *errorMessage) const
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT tag_type_id, tag_type_name, COALESCE(tag_order, 0), name_ja, name_zh_tw, name_ko "
            "FROM tag_type "
            "ORDER BY COALESCE(tag_order, 2147483647), tag_type_id")))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return {};
    }
    QList<TagTypeRecord> records;
    while (query.next())
        records.append(
            {query.value(0).toLongLong(), query.value(1).toString(), query.value(2).toInt(),
             query.value(3).toString(), query.value(4).toString(), query.value(5).toString()});
    return records;
}

std::optional<qint64> ReferenceRepository::createTag(const TagRecord &record, QString *errorMessage)
{
    if (!validateTag(record, errorMessage))
        return std::nullopt;
    Transaction transaction(m_database, Transaction::Mode::Savepoint);
    if (!transaction.isActive(errorMessage))
        return std::nullopt;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT INTO tag(tag_name, tag_type_id, color, detail, name_language) "
                                 "VALUES(?, ?, ?, ?, NULLIF(?, ''))"));
    query.addBindValue(record.name.trimmed());
    query.addBindValue(record.typeId.has_value() ? QVariant(*record.typeId) : QVariant());
    query.addBindValue(record.color.trimmed());
    query.addBindValue(record.detail.trimmed());
    query.addBindValue(record.nameLanguage);
    if (!querySql::execute(query, errorMessage))
        return std::nullopt;
    const qint64 id = query.lastInsertId().toLongLong();
    if (!saveTagAliases(m_database, id, record, errorMessage))
        return std::nullopt;
    DatabaseChanges::record(m_database, TagsChanged);
    if (!transaction.commit(errorMessage))
        return std::nullopt;
    return id;
}

std::optional<TagDeletion> ReferenceRepository::deleteUnreferencedTag(
    qint64 id, bool confirm, QString *errorMessage)
{
    Transaction tx(m_database, confirm ? Transaction::Mode::Immediate : Transaction::Mode::Deferred);
    if (!tx.isActive(errorMessage))
        return std::nullopt;
    QSqlQuery query(m_database);
    query.prepare("SELECT tag_name,redirect_tag_id,(SELECT count(*) FROM tag WHERE redirect_tag_id=?),"
                  "(SELECT count(*) FROM work_tag_relation WHERE tag_id=?) FROM tag WHERE tag_id=?");
    for (int i = 0; i < 3; ++i)
        query.addBindValue(id);
    if (!querySql::execute(query, errorMessage))
        return std::nullopt;
    if (!query.next()) {
        if (errorMessage && query.lastError().isValid())
            *errorMessage = query.lastError().text();
        return std::nullopt;
    }
    TagDeletion result{query.value(0).toString(), query.value(2).toLongLong(), query.value(3).toLongLong()};
    result.blocked = result.aliasCount || result.workCount || isProtectedTagId(id) || !query.value(1).isNull();
    query.finish();
    if (!confirm || result.blocked)
        return result;
    query.prepare("DELETE FROM tag WHERE tag_id=? AND redirect_tag_id IS NULL");
    query.addBindValue(id);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("标签不存在")))
        return std::nullopt;
    DatabaseChanges::record(m_database, TagsChanged);
    if (!tx.commit(errorMessage))
        return std::nullopt;
    result.deleted = true;
    return result;
}

bool ReferenceRepository::renameTag(qint64 id, const QString &name, QString *errorMessage)
{
    TagRecord record;
    record.name = name;
    if (!validateTag(record, errorMessage))
        return false;
    Transaction transaction(m_database, Transaction::Mode::Immediate);
    if (!transaction.isActive(errorMessage))
        return false;
    QSqlQuery query(m_database);
    query.prepare("UPDATE tag SET tag_name=? WHERE tag_id=? AND redirect_tag_id IS NULL");
    query.addBindValue(name.trimmed());
    query.addBindValue(id);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("标签不存在")))
        return false;
    DatabaseChanges::record(m_database, TagsChanged);
    return transaction.commit(errorMessage);
}

static bool matchesBaseline(QSqlDatabase database, qint64 id, const TagRecord *baseline, QString *error)
{
    if (!baseline)
        return true;
    QSqlQuery query(database);
    query.prepare("SELECT COALESCE(tag.color, '#cccccc'), " + tagSnapshotSql
                  + " FROM tag " + tagSnapshotJoins
                  + " WHERE tag.tag_id=? AND tag.redirect_tag_id IS NULL");
    query.addBindValue(id);
    if (!querySql::execute(query, error))
        return false;
    if (baseline->id == id && query.next() && query.value(0).toString() == baseline->color
        && query.value(1).toString() == baseline->editSnapshot)
        return true;
    if (error)
        *error = QStringLiteral("标签或关联已更改，请重新加载后再保存");
    return false;
}

bool ReferenceRepository::updateTag(const TagRecord &record, QString *errorMessage, const TagRecord *baseline)
{
    if (record.id <= 0 || !validateTag(record, errorMessage))
    {
        if (record.id <= 0 && errorMessage != nullptr)
            *errorMessage = QStringLiteral("标签 ID 无效");
        return false;
    }
    Transaction transaction(m_database, Transaction::Mode::Immediate);
    if (!transaction.isActive(errorMessage) || !matchesBaseline(m_database, record.id, baseline, errorMessage))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE tag SET tag_name=?, tag_type_id=?, color=?, detail=?, "
                                 "name_language=NULLIF(?, '') WHERE tag_id=? AND redirect_tag_id IS NULL"));
    query.addBindValue(record.name.trimmed());
    query.addBindValue(record.typeId.has_value() ? QVariant(*record.typeId) : QVariant());
    query.addBindValue(record.color.trimmed());
    query.addBindValue(record.detail.trimmed());
    query.addBindValue(record.nameLanguage);
    query.addBindValue(record.id);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("标签不存在")))
        return false;
    if (!saveTagAliases(m_database, record.id, record, errorMessage))
        return false;
    DatabaseChanges::record(m_database, TagsChanged);
    return transaction.commit(errorMessage);
}

bool ReferenceRepository::updateTagColors(const QList<qint64> &tagIds, const QString &color,
                                          QString *errorMessage)
{
    if (tagIds.isEmpty() || color.trimmed().isEmpty())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("请选择标签并指定颜色");
        return false;
    }
    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE tag SET color=? "
                                 "WHERE tag_id=? AND redirect_tag_id IS NULL"));
    for (qint64 id : tagIds)
    {
        if (id <= 0)
            continue;
        query.bindValue(0, color.trimmed());
        query.bindValue(1, id);
        if (!querySql::execute(query, errorMessage))
            return false;
        if (query.numRowsAffected() > 0) DatabaseChanges::record(m_database, TagsChanged);
    }
    return transaction.commit(errorMessage);
}

bool ReferenceRepository::removeTag(qint64 tagId, QString *errorMessage, const TagRecord *baseline)
{
    if (tagId <= 0)
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("标签 ID 无效");
        return false;
    }
    Transaction transaction(m_database, Transaction::Mode::Immediate);
    if (!transaction.isActive(errorMessage) || !matchesBaseline(m_database, tagId, baseline, errorMessage))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM tag WHERE redirect_tag_id=?"));
    query.addBindValue(tagId);
    if (!querySql::execute(query, errorMessage))
        return false;
    query.prepare(QStringLiteral("DELETE FROM tag WHERE tag_id=? AND redirect_tag_id IS NULL"));
    query.addBindValue(tagId);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("标签不存在")))
        return false;
    DatabaseChanges::record(m_database, TagsChanged);
    return transaction.commit(errorMessage);
}

bool ReferenceRepository::redirectTag(qint64 sourceId, qint64 targetId, QString *errorMessage)
{
    if (sourceId <= 0 || targetId <= 0 || sourceId == targetId)
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("请选择两个不同的有效标签");
        return false;
    }
    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return false;
    if (!redirectTagCore(m_database, sourceId, targetId, errorMessage))
        return false;
    return transaction.commit(errorMessage);
}

std::optional<qint64> ReferenceRepository::createTagType(const QString &name, int order,
                                                         QString *errorMessage)
{
    return createTagType(TagTypeRecord{.id = 0, .name = name, .order = order}, errorMessage);
}

std::optional<qint64> ReferenceRepository::createTagType(const TagTypeRecord &record,
                                                        QString *errorMessage)
{
    if (record.name.trimmed().isEmpty())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("标签类型名称不能为空");
        return std::nullopt;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO tag_type(tag_type_name, tag_order, name_ja, name_zh_tw, name_ko) "
        "VALUES(?, ?, NULLIF(?, ''), NULLIF(?, ''), NULLIF(?, ''))"));
    query.addBindValue(record.name.trimmed());
    query.addBindValue(record.order);
    query.addBindValue(record.japaneseName.trimmed());
    query.addBindValue(record.traditionalChineseName.trimmed());
    query.addBindValue(record.koreanName.trimmed());
    if (!querySql::execute(query, errorMessage))
        return std::nullopt;
    const auto inserted = query.lastInsertId().toLongLong();
    DatabaseChanges::record(m_database, TagsChanged);
    return inserted;
}

bool ReferenceRepository::updateTagType(const TagTypeRecord &record, QString *errorMessage)
{
    if (record.id <= 0 || record.name.trimmed().isEmpty())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("标签类型名称或 ID 无效");
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE tag_type SET tag_type_name=?, tag_order=?, name_ja=NULLIF(?, ''), "
        "name_zh_tw=NULLIF(?, ''), name_ko=NULLIF(?, '') WHERE tag_type_id=?"));
    query.addBindValue(record.name.trimmed());
    query.addBindValue(record.order);
    query.addBindValue(record.japaneseName.trimmed());
    query.addBindValue(record.traditionalChineseName.trimmed());
    query.addBindValue(record.koreanName.trimmed());
    query.addBindValue(record.id);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("标签类型不存在"))) return false;
    DatabaseChanges::record(m_database, TagsChanged);
    return true;
}

bool ReferenceRepository::removeTagType(qint64 typeId, QString *errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM tag_type WHERE tag_type_id=?"));
    query.addBindValue(typeId);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("标签类型不存在"))) return false;
    DatabaseChanges::record(m_database, TagsChanged);
    return true;
}

bool ReferenceRepository::moveTagType(qint64 typeId, int offset, QString *errorMessage)
{
    QList<TagTypeRecord> types = listTagTypes(errorMessage);
    int source = -1;
    for (int index = 0; index < types.size(); ++index)
    {
        if (types.at(index).id == typeId)
        {
            source = index;
            break;
        }
    }
    const int target = source + offset;
    if (source < 0 || target < 0 || target >= types.size())
    {
        if (errorMessage != nullptr)
            *errorMessage = source < 0 ? QStringLiteral("标签类型不存在")
                                       : QStringLiteral("标签类型已位于边界");
        return false;
    }
    const TagTypeRecord moved = types.takeAt(source);
    types.insert(target, moved);
    Transaction transaction(m_database);
    if (!transaction.isActive(errorMessage))
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE tag_type SET tag_order=? WHERE tag_type_id=?"));
    for (int index = 0; index < types.size(); ++index)
    {
        query.bindValue(0, index + 1);
        query.bindValue(1, types.at(index).id);
        if (!querySql::execute(query, errorMessage))
            return false;
    }
    DatabaseChanges::record(m_database, TagsChanged);
    return transaction.commit(errorMessage);
}

QList<MakerPrefixRecord> ReferenceRepository::listMakerPrefixes(QString *errorMessage) const
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT relation.prefix_maker_relation_id, COALESCE(relation.prefix, ''), "
            "relation.maker_id, COALESCE(maker.jp_name, '') "
            "FROM prefix_maker_relation AS relation "
            "LEFT JOIN maker ON maker.maker_id=relation.maker_id "
            "ORDER BY relation.prefix COLLATE NOCASE, relation.prefix_maker_relation_id")))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return {};
    }
    QList<MakerPrefixRecord> records;
    while (query.next())
    {
        records.append({query.value(0).toLongLong(), query.value(1).toString(),
                        query.value(2).toLongLong(), query.value(3).toString()});
    }
    return records;
}

std::optional<qint64> ReferenceRepository::createMakerPrefix(const QString &prefix, qint64 makerId,
                                                             QString *errorMessage)
{
    const QString normalized = prefix.trimmed();
    if (normalized.isEmpty() || makerId <= 0)
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("番号前缀或片商无效");
        return std::nullopt;
    }
    QSqlQuery query(m_database);
    query.prepare(
        QStringLiteral("INSERT INTO prefix_maker_relation(prefix, maker_id) VALUES(?, ?)"));
    query.addBindValue(normalized);
    query.addBindValue(makerId);
    if (!querySql::execute(query, errorMessage))
        return std::nullopt;
    const auto inserted = query.lastInsertId().toLongLong();
    DatabaseChanges::record(m_database, ReferencesChanged);
    return inserted;
}

bool ReferenceRepository::updateMakerPrefix(const MakerPrefixRecord &record, QString *errorMessage)
{
    const QString normalized = record.prefix.trimmed();
    if (record.id <= 0 || normalized.isEmpty() || record.makerId <= 0)
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("番号前缀记录无效");
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE prefix_maker_relation SET prefix=?, maker_id=? "
                                 "WHERE prefix_maker_relation_id=?"));
    query.addBindValue(normalized);
    query.addBindValue(record.makerId);
    query.addBindValue(record.id);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("番号前缀不存在"))) return false;
    DatabaseChanges::record(m_database, ReferencesChanged);
    return true;
}

bool ReferenceRepository::removeMakerPrefix(qint64 id, QString *errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(
        QStringLiteral("DELETE FROM prefix_maker_relation WHERE prefix_maker_relation_id=?"));
    query.addBindValue(id);
    if (!querySql::executeRequiredUpdate(query, errorMessage, QStringLiteral("番号前缀不存在"))) return false;
    DatabaseChanges::record(m_database, ReferencesChanged);
    return true;
}

std::optional<qint64> ReferenceRepository::findByName(ReferenceKind kind, const QString &name,
                                                      QString *errorMessage) const
{
    const QString trimmed = name.trimmed();
    QSqlQuery query(m_database);
    const QString condition = hasChineseName(kind)
        ? QStringLiteral("cn_name=? OR jp_name=?") : QStringLiteral("jp_name=?");
    query.prepare(QStringLiteral("SELECT %1 FROM %2 WHERE %3 LIMIT 1")
                      .arg(idColumn(kind), tableName(kind), condition));
    query.addBindValue(trimmed);
    if (hasChineseName(kind))
        query.addBindValue(trimmed);
    if (!querySql::execute(query, errorMessage))
        return std::nullopt;
    if (query.next())
        return query.value(0).toLongLong();
    if (kind != ReferenceKind::Maker || trimmed.isEmpty())
        return std::nullopt;

    if (!query.exec(QStringLiteral("SELECT maker_id, aliases FROM maker WHERE aliases <> ''")))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return std::nullopt;
    }
    std::optional<qint64> match;
    while (query.next())
    {
        const QStringList aliases = query.value(1).toString().split(',', Qt::SkipEmptyParts);
        const auto matchesName = [&trimmed](const QString &alias) { return alias.trimmed() == trimmed; };
        if (!std::any_of(aliases.cbegin(), aliases.cend(), matchesName))
            continue;
        if (match.has_value())
        {
            if (errorMessage != nullptr)
                *errorMessage = QStringLiteral("片商别名「%1」匹配到多个片商").arg(trimmed);
            return std::nullopt;
        }
        match = query.value(0).toLongLong();
    }
    return match;
}

} // namespace darkeye
