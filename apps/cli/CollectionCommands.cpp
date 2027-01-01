#include "CollectionCommands.h"

#include "database/Transaction.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/WorkRepository.h"

#include <QDate>
#include <QSqlError>
#include <QSqlQuery>

namespace darkeye::cli {
namespace {
MergeResult invalid(const QString &message)
{
    return MergeResult::failure("INVALID_PARAMS", message);
}

MergeResult readError(const QString &error)
{
    return error.isEmpty() ? MergeResult::failure("NOT_FOUND", "未找到记录")
                           : MergeResult::failure("SQL_ERROR", error);
}

QJsonObject workSummary(const auto &work)
{
    return {{"id", QString::number(work.id)}, {"serial_number", work.serialNumber},
            {"title", work.chineseTitle}, {"jp_title", work.japaneseTitle},
            {"zh_tw_title", work.traditionalChineseTitle}, {"ko_title", work.koreanTitle},
            {"director", work.director}, {"release_date", work.releaseDate}};
}

QJsonArray references(const auto &list)
{
    QJsonArray items;
    for (const auto &item : list)
        items.append(QJsonObject{{"id", QString::number(item.id)}, {"name", item.name}});
    return items;
}

MergeResult page(QSqlDatabase db, bool work, const QString &kind, const QString &keyword,
                 int limit, int offset)
{
    QJsonArray items;
    qint64 total = 0;
    QString error;
    if (work) {
        WorkRepository repository(db);
        WorkSearch search;
        // The condition query groups by work ID before counting and paging,
        // including when a work carries multiple highlight tags.
        WorkCriteria criteria;
        criteria.keyword = keyword;
        search.condition = WorkCondition{criteria};
        search.order = WorkSortOrder::SerialAscending;
        search.limit = limit;
        search.offset = offset;
        const auto count = repository.count(search, &error);
        if (!count) return readError(error);
        total = *count;
        for (const auto &row : repository.search(search, &error))
            items.append(workSummary(row));
        if (!error.isEmpty()) return readError(error);
    } else {
        PersonRepository repository(db);
        // Treat the two ID namespaces as a single paginated sequence.
        for (const QString &group : {QStringLiteral("actress"), QStringLiteral("actor")}) {
            if (!kind.isEmpty() && kind != group) continue;
            PersonSearch search;
            search.kind = group == "actor" ? PersonKind::Actor : PersonKind::Actress;
            search.interfaceLocale = "zh_CN";
            search.name = keyword;
            const auto count = repository.count(search, &error);
            if (!count) return readError(error);
            search.offset = int(qMax<qint64>(0, offset - total));
            total += *count;
            if (search.offset >= *count || items.size() >= limit) continue;
            search.limit = limit - int(items.size());
            for (const auto &row : repository.search(search, &error))
                items.append(QJsonObject{{"id", QString::number(row.id)}, {"kind", group},
                                         {"name", row.name}, {"alternate_names", QJsonArray::fromStringList(row.alternateNames)}});
            if (!error.isEmpty()) return readError(error);
        }
    }
    return MergeResult::success({{"items", items}, {"total", total}, {"limit", limit}, {"offset", offset}});
}

// Update only the requested columns. Full editor saves also rebuild name chains
// or touch media. Table and column names come exclusively from the mappings below.
bool patchRow(QSqlDatabase db, const QString &table, qint64 id, const QVariantMap &values, QString &error)
{
    if (values.isEmpty()) return true;
    QStringList assignments;
    for (const auto &column : values.keys()) assignments.append(column + "=?");
    QSqlQuery query(db);
    query.prepare(QStringLiteral("UPDATE %1 SET %2 WHERE %1_id=?").arg(table, assignments.join(',')));
    for (const auto &value : values) query.addBindValue(value);
    query.addBindValue(id);
    if (query.exec() && query.numRowsAffected() == 1) return true;
    error = query.lastError().isValid() ? query.lastError().text() : QStringLiteral("记录已变更");
    return false;
}

MergeResult update(QSqlDatabase db, const QCommandLineParser &parser, const QString &table,
                   qint64 id, const QJsonObject &record, qint64 nameId)
{
    const bool work = table == "work";
    const QMap<QString, QString> columns = work
        ? QMap<QString, QString>{{"title", "cn_title"}, {"jp-title", "jp_title"}, {"notes", "notes"},
                                 {"story", "cn_story"}, {"jp-story", "jp_story"}, {"director", "director"},
                                 {"release-date", "release_date"}, {"runtime", "runtime"}}
        : QMap<QString, QString>{{"name", "cn"}, {"jp-name", "jp"}, {"notes", "notes"},
                                 {"birthday", "birthday"}, {"height", "height"}, {"birthplace", "birthplace"}};
    QJsonObject before, after;
    QVariantMap fields, names;
    for (auto it = columns.cbegin(); it != columns.cend(); ++it) {
        const auto &option = it.key();
        if (!parser.isSet(option)) continue;
        const auto key = QString(option).replace('-', '_');
        const auto text = parser.value(option).trimmed();
        const bool name = option == "name" || option == "jp-name";
        if (name && (nameId <= 0 || text.isEmpty())) return invalid("需要已有主名及非空的新姓名");
        if (option == "birthplace" && table != "actress") return invalid("birthplace 仅适用于 actress");
        QVariant value = text;
        if (option == "height" || option == "runtime") {
            const int number = text.toInt();
            if (number <= 0) return invalid(option + " 必须是正整数");
            value = number;
        }
        if (option == "birthday" || option == "release-date") {
            const auto date = QDate::fromString(text, Qt::ISODate);
            if (!date.isValid() || date.toString(Qt::ISODate) != text)
                return invalid(option + " 必须是有效的 YYYY-MM-DD 日期");
        }
        before[key] = record.value(key);
        after[key] = QJsonValue::fromVariant(value);
        if (before.value(key) != after.value(key))
            (name ? names : fields).insert(it.value(), value);
    }
    if (after.isEmpty()) return invalid("请至少指定一个修改字段");
    const bool preview = parser.isSet("dry-run");
    const bool changed = !names.isEmpty() || !fields.isEmpty();
    QString error;
    if (!preview && (!patchRow(db, table, id, fields, error)
                     || !patchRow(db, table + "_name", nameId, names, error)))
        return MergeResult::failure("WRITE_FAILED", error);
    QJsonObject result{{"id", QString::number(id)}, {"before", before}, {"after", after},
                       {"dry_run", preview}, {"changed", changed}, {"applied", changed && !preview}};
    if (!work) result["kind"] = table;
    return MergeResult::success(result);
}

MergeResult detail(QSqlDatabase db, const QCommandLineParser &parser, const QString &table,
                   qint64 id, bool editing)
{
    QString error;
    QJsonObject record;
    qint64 nameId = 0;
    if (table == "work") {
        const auto details = WorkRepository(db).findDetailsById(id, &error);
        if (!details || details->work.deleted) return readError(error);
        const auto &w = details->work;
        record = workSummary(w);
        record["notes"] = w.notes;
        record["story"] = w.chineseStory;
        record["jp_story"] = w.japaneseStory;
        record["runtime"] = w.runtime ? QJsonValue(*w.runtime) : QJsonValue::Null;
        record["maker"] = details->makerName;
        record["label"] = details->labelName;
        record["series"] = details->seriesName;
        record["tags"] = references(details->tags);
        record["actresses"] = references(details->actresses);
        record["actors"] = references(details->actors);
    } else {
        const auto kind = table == "actor" ? PersonKind::Actor : PersonKind::Actress;
        PersonRepository repository(db);
        const auto p = repository.findDetails(kind, id, &error);
        if (!p) return readError(error);
        QJsonArray names;
        for (const auto &n : p->names)
            names.append(QJsonObject{{"id", QString::number(n.id)}, {"cn", n.chinese}, {"jp", n.japanese},
                                     {"en", n.english}, {"kana", n.kana}, {"zh_tw", n.traditionalChinese}, {"ko", n.korean}});
        const auto primary = p->names.value(0);
        nameId = primary.id;
        record = {{"id", QString::number(id)}, {"kind", table}, {"names", names},
                  {"name", primary.chinese}, {"jp_name", primary.japanese}, {"notes", p->notes},
                  {"birthday", p->birthday},
                  {"height", p->height ? QJsonValue(*p->height) : QJsonValue::Null}};
        if (!editing) {
            record["work_count"] = repository.relatedWorkIds(kind, {id}, &error).size();
            if (!error.isEmpty()) return readError(error);
        }
        if (kind == PersonKind::Actress) record["birthplace"] = p->birthplace;
    }
    if (editing) return update(db, parser, table, id, record, nameId);
    return MergeResult::success({{"item", record}});
}
} // namespace

MergeResult collectionCommand(QSqlDatabase db, const QCommandLineParser &parser, const QStringList &args)
{
    const bool work = args[0] == "work";
    const bool listing = args[1] == "list" || args[1] == "search";
    const auto kind = parser.value("kind");
    if (!work && (!listing || parser.isSet("kind")) && kind != "actor" && kind != "actress")
        return invalid("请指定 --kind actress 或 --kind actor");
    const bool write = parser.isSet("confirm");
    Transaction transaction(db, write ? Transaction::Mode::Immediate : Transaction::Mode::Deferred);
    if (!transaction.isActive()) return MergeResult::failure("SQL_ERROR", transaction.errorString());
    if (listing) {
        bool ok = false;
        const int offset = parser.value("offset").toInt(&ok);
        const int limit = parser.value("limit").toInt();
        if (!ok || offset < 0 || limit < 1 || limit > 100) return invalid("limit 范围 1–100，offset 为非负整数");
        const auto keyword = args.value(2).trimmed();
        if (args[1] == "search" && keyword.isEmpty()) return invalid("搜索词不能为空");
        return page(db, work, kind, keyword, limit, offset);
    }
    auto result = detail(db, parser, work ? QStringLiteral("work") : kind, args[2].toLongLong(), args[1] == "update");
    if (result.ok && write && !transaction.commit())
        return MergeResult::failure("WRITE_FAILED", transaction.errorString());
    return result;
}
} // namespace darkeye::cli
