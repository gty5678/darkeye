#include "Classification.h"
#include "MergeCommand.h"
#include "database/Transaction.h"
#include "database/repositories/TagMergeProposal.h"
#include "database/repositories/TagQueryRepository.h"

#include <QFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QTextStream>

namespace darkeye::cli {
namespace {
MergeResult inspect(QSqlDatabase db, const QJsonValue &id, const QJsonValue &type)
{
    qint64 tagId, typeId;
    QString error;
    if (!merge::parseIdString(id, &tagId, &error) || !merge::parseIdString(type, &typeId, &error))
        return MergeResult::failure("INVALID_PARAMS", error);
    if (isProtectedTagId(tagId))
        return MergeResult::failure("PROTECTED_TAG", "固定标签受保护 #" + id.toString());
    QSqlQuery q(db);
    q.prepare("SELECT t.tag_name,t.redirect_tag_id,t.tag_type_id,old.tag_type_name,"
              "dest.tag_type_id,dest.tag_type_name FROM tag t "
              "LEFT JOIN tag_type old ON old.tag_type_id=t.tag_type_id "
              "LEFT JOIN tag_type dest ON dest.tag_type_id=? WHERE t.tag_id=?");
    q.addBindValue(typeId);
    q.addBindValue(tagId);
    if (!q.exec()) return MergeResult::failure("SQL_ERROR", q.lastError().text());
    if (!q.next()) return MergeResult::failure("UNKNOWN_TAG_ID", "标签不存在 #" + id.toString());
    if (!q.isNull(1)) return MergeResult::failure("CONFLICT", "不能单独修改别名 #" + id.toString());
    if (q.isNull(4)) return MergeResult::failure("UNKNOWN_TYPE_ID", "分类不存在 #" + type.toString());
    return MergeResult::success({{"id", id}, {"name", q.value(0).toString()},
        {"old_type_id", q.isNull(2) ? QJsonValue::Null : QJsonValue(q.value(2).toString())},
        {"old_type_name", q.value(3).toString()}, {"type_id", type}, {"type_name", q.value(5).toString()},
        {"changed", q.value(2).toLongLong() != typeId}});
}

MergeResult applyChanges(QSqlDatabase db, const QJsonArray &rows)
{
    Transaction tx(db, Transaction::Mode::Immediate);
    if (!tx.isActive()) return MergeResult::failure("SQL_ERROR", tx.errorString());
    QSqlQuery update(db);
    if (!update.prepare("UPDATE tag SET tag_type_id=? WHERE tag_id=? AND redirect_tag_id IS NULL"))
        return MergeResult::failure("SQL_ERROR", update.lastError().text());
    for (const auto &value : rows) {
        const auto row = value.toObject();
        const auto current = inspect(db, row["id"], row["type_id"]);
        if (!current.ok) return current;
        if (current.result != row)
            return MergeResult::failure("STALE_PLAN", "标签或分类已变化，请重新核对 #" + row["id"].toString());
        update.bindValue(0, row["type_id"].toString().toLongLong());
        update.bindValue(1, row["id"].toString().toLongLong());
        if (!update.exec()) return MergeResult::failure("WRITE_FAILED", update.lastError().text());
        if (update.numRowsAffected() != 1)
            return MergeResult::failure("CONFLICT", "分类更新失败 #" + row["id"].toString());
    }
    DatabaseChanges::record(db, TagsChanged);
    QString error;
    if (!tx.commit(&error)) return MergeResult::failure("WRITE_FAILED", error);
    return MergeResult::success({{"committed", true}, {"changed_count", rows.size()}, {"items", rows}});
}

MergeResult preview(QSqlDatabase db, const QJsonObject &plan)
{
    const auto groups = plan["classifications"].toArray();
    if (plan.size() != 1 || groups.isEmpty())
        return MergeResult::failure("INVALID_PARAMS", "请提供非空 classifications 数组");
    Transaction tx(db);
    if (!tx.isActive()) return MergeResult::failure("SQL_ERROR", tx.errorString());
    QSet<QString> seen;
    QJsonArray rows;
    int changes = 0;
    for (const auto &entry : groups) {
        const auto group = entry.toObject();
        const auto ids = group["tag_ids"].toArray();
        if (group.size() != 2 || ids.isEmpty() || !group.contains("type_id"))
            return MergeResult::failure("INVALID_PARAMS", "每组需要 type_id 和非空 tag_ids 数组");
        if (ids.size() + seen.size() > 100)
            return MergeResult::failure("LIMIT_EXCEEDED", "每批最多 100 个标签");
        for (const auto &id : ids) {
            const auto item = inspect(db, id, group["type_id"]);
            if (!item.ok) return item;
            if (seen.contains(id.toString()))
                return MergeResult::failure("INVALID_PARAMS", "标签重复 #" + id.toString());
            seen.insert(id.toString());
            rows.append(item.result);
            if (item.result["changed"].toBool()) ++changes;
        }
    }
    QString error;
    if (!tx.commit(&error)) return MergeResult::failure("SQL_ERROR", error);
    return MergeResult::success({{"committed", false}, {"items", rows}, {"changed_count", changes}});
}

QString description(const QJsonObject &row)
{
    const auto old = row["old_type_id"].isNull() ? QStringLiteral("未分类")
        : display(row["old_type_name"].toString()) + " #" + row["old_type_id"].toString();
    return display(row["name"].toString()) + " #" + row["id"].toString() + "  " + old
        + " → " + display(row["type_name"].toString()) + " #" + row["type_id"].toString();
}
}

MergeResult setTagType(QSqlDatabase db, const QString &id, const QString &type)
{
    const auto item = inspect(db, id, type);
    if (!item.ok || !item.result["changed"].toBool()) return item;
    const auto applied = applyChanges(db, {item.result});
    return applied.ok ? item : applied;
}

MergeResult classify(QSqlDatabase db, const settings::Paths &paths, const QString &path, bool dryRun)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return MergeResult::failure("INVALID_PATH", file.errorString());
    const auto bytes = file.read(merge::maxProposalBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > merge::maxProposalBytes)
        return MergeResult::failure("INVALID_PARAMS", "无法读取方案或方案超过 1 MiB");
    const auto plan = preview(db, QJsonDocument::fromJson(bytes).object());
    if (!plan.ok || dryRun || !plan.result["changed_count"].toInt()) return plan;

    QTextStream in(stdin), out(stderr);
    out << "数据库 " << display(db.databaseName()) << '\n';
    QJsonArray selected;
    for (const auto &item : plan.result["items"].toArray()) {
        if (!item.toObject()["changed"].toBool()) continue;
        out << description(item.toObject()) << '\n';
        while (true) {
            out << "选用 y / 跳过 n（默认）/ 取消整批 q > " << Qt::flush;
            const auto line = in.readLine();
            const auto answer = line.trimmed().toLower();
            if (line.isNull() || answer == "q") return MergeResult::failure("CANCELLED", "已取消，未写入");
            if (answer.isEmpty() || answer == "n") break;
            if (answer != "y") continue;
            selected.append(item);
            break;
        }
    }
    if (selected.isEmpty()) return MergeResult::failure("CANCELLED", "未选中任何标签");
    for (const auto &item : selected) out << description(item.toObject()) << '\n';
    out << "共 " << selected.size() << " 条。输入 yes 备份并执行，其他输入取消 > " << Qt::flush;
    if (in.readLine().trimmed() != "yes") return MergeResult::failure("CANCELLED", "已取消，未写入");
    QString backup, error;
    if (!createVerifiedTagBackup(db, paths.publicBackupDirectory(), "darkeye-public-tag-classify",
                                 nullptr, &backup, nullptr, &error))
        return MergeResult::failure("BACKUP_FAILED", error);
    auto result = applyChanges(db, selected);
    if (result.ok) result.result["backup_id"] = backup;
    return result;
}
}
