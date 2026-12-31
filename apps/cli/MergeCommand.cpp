#include "MergeCommand.h"
#include "database/repositories/TagMergeProposal.h"

#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QTextStream>
#include <QUuid>

namespace darkeye {
// Keep names and AI-supplied reasons from injecting terminal commands or extra prompts.
QString display(QString text)
{
    static const QRegularExpression controls(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}])");
    return text.replace(controls, " ");
}

namespace {
QString label(const QJsonObject &tag)
{
    return display(tag["name"].toString()) + " (#" + tag["id"].toString() + ")";
}

void warnings(QTextStream &out, const QJsonArray &items)
{
    for (const auto &item : items)
        out << "  警告 " << display(item.toObject()["message"].toString()) << '\n';
}

MergeResult selectSources(TagMergeController &controller, QTextStream &in, QTextStream &out,
                          const QJsonObject &args, const QJsonObject &preview)
{
    QJsonArray selected;
    const int count = preview["source_count"].toInt();
    int index = 0;
    for (const auto &value : preview["groups"].toArray()) {
        const auto group = value.toObject();
        const auto target = group["target"].toObject();
        for (const auto &entry : group["sources"].toArray()) {
            const auto source = entry.toObject();
            out << '[' << ++index << '/' << count << "] " << label(source) << " → " << label(target)
                << "  " << source["relation"].toString() << '\n'
                << "  影响作品 " << source["affected_work_id_count"].toInteger()
                << "，迁移别名 " << source["aliases_migrated"].toInteger() << '\n';
            if (!source["reason"].toString().isEmpty())
                out << "  理由 " << display(source["reason"].toString()) << '\n';
            warnings(out, source["warnings"].toArray());
            while (true) {
                out << "选用 y / 跳过 n（默认）/ 取消整批 q > " << Qt::flush;
                const auto line = in.readLine();
                const auto answer = line.trimmed().toLower();
                if (line.isNull() || answer == "q")
                    return MergeResult::failure("CANCELLED", "已取消，未写入");
                if (answer.isEmpty() || answer == "n") break;
                if (answer != "y") continue;
                selected.append(QJsonObject{{"source_ids", QJsonArray{source["id"]}},
                                            {"target_id", target["id"]},
                                            {"reason", source["reason"]}, {"relation", source["relation"]}});
                break;
            }
        }
    }
    if (selected.isEmpty()) return MergeResult::failure("CANCELLED", "未选中任何重定向");
    if (selected.size() == count) return MergeResult::success(preview);

    // Recalculate duplicates and warnings for the subset. Check the original snapshot
    // afterwards so changes during selection cannot silently replace reviewed tags.
    auto subset = controller.execute(MergeAction::Preview, {{"merges", selected}});
    if (!subset.ok) return subset;
    const auto check = controller.execute(MergeAction::Preview, args);
    if (!check.ok || check.result["plan_hash"] != preview["plan_hash"])
        return MergeResult::failure("STALE_PLAN", "选择期间标签发生变化，请重新核对");
    return subset;
}
}

MergeResult runMergeCommand(QSqlDatabase db, const settings::Paths &paths,
                            const QString &filePath, bool dryRun)
{
    // Journal recovery and sequence assignment must not race another CLI process.
    const QString databasePath = TagMergeService::databaseIdentity(db);
    QLockFile lock(databasePath + ".tag-merge.lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock())
        return MergeResult::failure("BUSY", "无法取得归并锁，请检查目录权限或等待其他归并结束");
    TagMergeController controller(db, paths);
    if (controller.tagMergeWriteBlocked())
        return MergeResult::failure("WRITE_BLOCKED", controller.tagMergeBlockReason());

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return MergeResult::failure("INVALID_PATH", file.errorString());
    const auto bytes = file.read(merge::maxProposalBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > merge::maxProposalBytes)
        return MergeResult::failure("INVALID_PARAMS", "无法读取方案或方案超过 1 MiB");
    const auto args = QJsonDocument::fromJson(bytes).object();
    auto preview = controller.execute(MergeAction::Preview, args);
    if (!preview.ok || dryRun) return preview;

    QTextStream in(stdin), out(stderr);
    out << "数据库 " << display(databasePath) << '\n';
    preview = selectSources(controller, in, out, args, preview.result);
    if (!preview.ok) return preview;

    controller.setMergeConfirmationHandler([&](const QJsonObject &plan) {
        for (const auto &value : plan["groups"].toArray()) {
            const auto group = value.toObject();
            for (const auto &source : group["sources"].toArray())
                out << label(source.toObject()) << " → " << label(group["target"].toObject()) << '\n';
        }
        warnings(out, plan["warnings"].toArray());
        const auto summary = plan["summary"].toObject();
        out << "共 " << summary["source_count"].toInt() << " 条，影响作品 "
            << summary["affected_work_id_count"].toInteger() << "，重复关联 "
            << summary["dropped_duplicate_rows"].toInteger()
            << "。输入 yes 备份并执行，其他输入取消 > " << Qt::flush;
        return in.readLine().trimmed() == "yes" ? MergeDecision::Approved : MergeDecision::Cancelled;
    });
    return controller.execute(MergeAction::Apply,
                              {{"plan_id", preview.result["plan_id"]},
                               {"request_id", QUuid::createUuid().toString(QUuid::WithoutBraces)}});
}
}
