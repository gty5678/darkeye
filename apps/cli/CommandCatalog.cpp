#include "CommandCatalog.h"

#include <QJsonArray>
#include <QJsonDocument>

namespace darkeye::cli {

const QMap<QString, Command> &commands()
{
    static const QMap<QString, Command> catalog{
        {"tag list", {"[--details]", "列出全部根标签，可包含详情。", {"details"}, true, "tag list --details"}},
        {"tag redirects", {"[--root ID]", "列出直接重定向，可按目标 ID 筛选。", {"root"}, true, "tag redirects --root 100"}},
        {"tag search", {"TEXT", "搜索根标签和别名，按根标签去重。", {}, true, "tag search 制服"}},
        {"tag get", {"ID [--details] [--samples N]", "查看标签及关联信息，作品样本最多 5 个。",
                     {"details", "samples"}, true, "tag get 100 --details --samples 2"}},
        {"tag create", {"--name TEXT", "创建根标签。", {"name"}, false, "tag create --name 新标签"}},
        {"tag types", {"", "按显示顺序列出标签分类。", {}, true, "tag types"}},
        {"tag update", {"ID (--name TEXT | --type-id ID)", "修改根标签名称或分类。",
                        {"name", "type-id"}, false, "tag update 100 --type-id 3"}},
        {"tag classify", {"FILE [--dry-run]", "批量修改根标签分类。--dry-run 仅预览。",
                          {"dry-run"}, false, "tag classify classify.json --dry-run"}},
        {"tag delete", {"ID (--dry-run | --confirm)", "先预览引用情况，执行删除需显式指定 --confirm。",
                        {"dry-run", "confirm"}, false, "tag delete 100 --dry-run"}},
        {"tag merge", {"FILE [--dry-run]", "从 UTF-8 JSON 文件批量重定向标签。--dry-run 仅预览。",
                       {"dry-run"}, false, "tag merge merges.json --dry-run"}},
        {"crawl add", {"SERIAL [--fields NAMES] [--preview]", "提交采集任务。字段用逗号分隔，--preview 要求桌面端写入前确认。",
                       {"fields", "preview"}, false, "crawl add ABC-123 --fields jp_title,cover --preview"}},
        {"crawl list", {"", "列出未完成任务和最近 50 条终态任务。", {}, true, "crawl list"}},
        {"crawl status", {"ID", "按任务 ID 查询状态。", {}, true, "crawl status TASK_ID"}},
        {"crawl cancel", {"ID", "取消尚未领取的排队任务。", {}, false, "crawl cancel TASK_ID"}},
    };
    return catalog;
}

QJsonObject versionInfo()
{
    return {{"name", "darkeye-cli"}, {"version", DARKEYE_CLI_VERSION}, {"api_version", 1}};
}

static QJsonObject mergeExample()
{
    return {{"merges", QJsonArray{QJsonObject{{"source_ids", QJsonArray{"101", "102"}},
                                             {"target_id", "100"}, {"relation", "equivalent"},
                                             {"reason", "同义标签"}}}}};
}

static QJsonObject classifyExample()
{
    return {{"classifications", QJsonArray{QJsonObject{{"type_id", "3"}, {"tag_ids", QJsonArray{"101", "102"}}}}}};
}

QJsonObject capabilities()
{
    auto result = versionInfo();
    result["global_options"] = QJsonArray{"--data-dir", "--json"};
    result["discovery"] = QJsonArray{"--help", "--docs", "--capabilities", "--version"};
    QJsonArray items;
    for (auto it = commands().cbegin(); it != commands().cend(); ++it) {
        const auto &cmd = it.value();
        QJsonArray options{"--data-dir", "--json"};
        for (const auto &option : cmd.options) options.append("--" + option);
        const bool merge = it.key() == "tag merge";
        const bool batch = merge || it.key() == "tag classify";
        QJsonObject item{{"command", it.key()}, {"description", cmd.description},
                         {"usage", (it.key() + " " + cmd.syntax).trimmed()},
                         {"example", "darkeye-cli " + cmd.example}, {"options", options},
                         {"read_only", cmd.readOnly}, {"supports_dry_run", cmd.options.contains("dry-run")},
                         {"requires_confirmation", batch || cmd.options.contains("confirm")}};
        if (batch) {
            item["input_format"] = "json";
            item["input_example"] = merge ? mergeExample() : classifyExample();
            item["confirmation"] = "interactive";
        }
        items.append(item);
    }
    result["commands"] = items;
    return result;
}

QString help(const QString &topic)
{
    QString text;
    for (auto it = commands().cbegin(); it != commands().cend(); ++it) {
        if (!topic.isEmpty() && it.key() != topic && !it.key().startsWith(topic + " ")) continue;
        const auto &cmd = it.value();
        text += "darkeye-cli " + (it.key() + " " + cmd.syntax).trimmed() + "\n  " + cmd.description + "\n";
        if (it.key() == topic)
            text += "示例  darkeye-cli " + cmd.example + "\n";
    }
    if (topic == "tag classify") {
        text += "\nclassify.json（使用 tag types 和 tag list 查询实际 ID）\n";
        text += QString::fromUtf8(QJsonDocument(classifyExample()).toJson());
        text += "ID 为正十进制字符串，每批最多 100 个不重复的根标签，文件上限 1 MiB。\n"
                "执行 darkeye-cli tag classify classify.json，逐项输入 y 选用、n 或回车跳过、q 取消整批。\n"
                "已在目标分类的标签自动跳过。最终输入 yes 备份并写入。\n";
    }
    if (topic == "tag merge") {
        text += "\nmerges.json（示例 ID 请换为实际标签 ID）\n";
        text += QString::fromUtf8(QJsonDocument(mergeExample()).toJson());
        text += "ID 为正十进制字符串。最多 100 个源标签，文件上限 1 MiB。\n"
                "执行 darkeye-cli tag merge merges.json，逐项输入 y 选用、n 或回车跳过、q 取消整批。\n"
                "核对最终清单及警告后输入 yes 备份并写入。其他输入取消。\n";
    }
    return text;
}
}
