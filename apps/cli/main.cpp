#include "database/SchemaManager.h"
#include "MergeCommand.h"
#include "Classification.h"
#include "CommandCatalog.h"
#include "CollectionCommands.h"
#include "database/repositories/CrawlTaskRepository.h"
#include <QRegularExpression>
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/TagQueryRepository.h"
#include "settings/Paths.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QFile>
#include <cstdio>

using namespace darkeye;

namespace {
int output(QJsonObject value, int status = 0)
{
    value["ok"] = status == 0;
    const auto bytes = QJsonDocument(value).toJson(QJsonDocument::Compact);
    std::puts(bytes.constData());
    return status;
}

int fail(QString code, const QString &message)
{
    if (message.contains("database is locked", Qt::CaseInsensitive)
        || message.contains("database table is locked", Qt::CaseInsensitive)
        || message.contains("database is busy", Qt::CaseInsensitive))
        code = "DATABASE_BUSY";
    return output({{"code", code}, {"message", message}}, 1);
}

int queryError(const TagQueryIssue &issue)
{
    switch (issue.code) {
    case TagQueryError::InvalidArgument: return fail("INVALID_PARAMS", issue.message);
    case TagQueryError::UnknownTagId: return fail("UNKNOWN_TAG_ID", issue.message);
    case TagQueryError::RedirectAnomaly: return fail("BROKEN_REDIRECT", issue.message);
    default: return fail("SQL_ERROR", issue.message);
    }
}

QJsonObject summary(const auto &item)
{
    QJsonObject result{{"id", QString::number(item.id)}, {"name", item.name},
                       {"protected", item.protectedTag}, {"usage_count", item.usageCount},
                       {"active_count", item.activeCount}};
    if (item.language) result["name_language"] = *item.language;
    if (item.typeId) result["type_id"] = QString::number(*item.typeId);
    if (item.typeName) result["type_name"] = *item.typeName;
    return result;
}

int readTags(QSqlDatabase db, const QCommandLineParser &parser, const QStringList &args)
{
    TagQueryRepository repository(db);
    TagQueryIssue issue;
    const auto &op = args[1];
    const auto scope = QFileInfo(db.databaseName()).canonicalFilePath();
    QJsonArray items;
    if (op == "types") {
        QString error;
        const auto types = ReferenceRepository(db).listTagTypes(&error);
        if (!error.isEmpty()) return fail("SQL_ERROR", error);
        for (const auto &type : types)
            items.append(QJsonObject{{"id", QString::number(type.id)}, {"name", type.name}, {"order", type.order}});
        return output({{"items", items}, {"total", items.size()}});
    }
    if (op == "search") {
        const auto page = repository.searchTags({.query = args[2], .snapshotScope = scope, .allRows = true}, &issue);
        if (issue.code != TagQueryError::None) return queryError(issue);
        for (const auto &item : page.items) {
            auto row = summary(item);
            row["matched_name"] = item.matchedName;
            row["matched_field"] = item.matchedField;
            items.append(row);
        }
        return output({{"items", items}, {"total", items.size()}});
    }
    if (op == "get") {
        bool ok = true;
        const int count = parser.isSet("samples") ? parser.value("samples").toInt(&ok) : 0;
        if (!ok) return fail("INVALID_PARAMS", "samples 必须是整数");
        TagContextQuery query{{args[2].toLongLong()}, parser.isSet("details"), count, scope};
        const auto result = repository.getContext(query, &issue);
        if (!result || result->isEmpty()) return queryError(issue);
        const auto &item = result->first();
        auto row = summary(item);
        if (query.includeDetails && item.detail) row["detail"] = *item.detail;
        QJsonArray aliases, samples, related;
        for (const auto &alias : item.aliases)
            aliases.append(QJsonObject{{"id", QString::number(alias.id)}, {"name", alias.name},
                                       {"name_language", alias.language.value_or(QString())}});
        for (const auto &work : item.samples)
            samples.append(QJsonObject{{"work_id", QString::number(work.workId)},
                {"serial_number", work.serialNumber}, {"title", work.title}, {"release_date", work.releaseDate}});
        for (const auto &tag : item.cooccurring)
            related.append(QJsonObject{{"id", QString::number(tag.id)}, {"name", tag.name}, {"count", tag.count}});
        row["aliases"] = aliases;
        row["cooccurring"] = related;
        if (count) row["samples"] = samples;
        return output(row);
    }
    TagListQuery query;
    query.allRows = true;
    query.includeDetails = parser.isSet("details");
    if (op == "redirects") {
        if (parser.isSet("root")) query.rootId = parser.value("root").toLongLong();
        const auto page = repository.listRedirects(query, &issue);
        if (issue.code != TagQueryError::None) return queryError(issue);
        for (const auto &item : page.items) {
            QJsonObject row{{"id", QString::number(item.id)}, {"name", item.name},
                            {"target_id", QString::number(item.targetId)}};
            if (item.anomaly) row["anomaly"] = *item.anomaly;
            items.append(row);
        }
        return output({{"items", items}, {"total", page.total}});
    }
    const auto page = repository.listTags(query, &issue);
    if (issue.code != TagQueryError::None) return queryError(issue);
    for (const auto &item : page.items) {
        auto row = summary(item);
        row["alias_count"] = item.aliasCount;
        if (query.includeDetails && item.detail) row["detail"] = *item.detail;
        items.append(row);
    }
    return output({{"items", items}, {"total", page.total}});
}

int deleteTag(QSqlDatabase db, qint64 id, bool confirm)
{
    QString error;
    const auto info = ReferenceRepository(db).deleteUnreferencedTag(id, confirm, &error);
    if (!info)
        return error.isEmpty() ? fail("UNKNOWN_TAG_ID", "标签不存在") : fail("SQL_ERROR", error);
    QJsonObject result{{"id", QString::number(id)}, {"name", info->name},
                       {"aliases", info->aliasCount}, {"works", info->workCount},
                       {"blocked", info->blocked}, {"deleted", info->deleted}};
    if (confirm && info->blocked) {
        result["code"] = "CONFLICT";
        result["message"] = "受保护、重定向或存在关联，请在桌面端处理";
        return output(result, 1);
    }
    return output(result);
}
QJsonObject taskJson(const CrawlTask &task)
{
    auto result = task.descriptor();
    result.remove("payload");
    result.remove("interrupted");
    result["task_id"] = task.taskId;
    result["status"] = task.status;
    result["can_cancel"] = task.status == "queued" && !task.claimed;
    result["has_result"] = !task.payload.isEmpty();
    return result;
}

int crawl(const QCommandLineParser &parser, const QStringList &args)
{
    const auto op = args.value(1);
    const bool add = op == "add";
    const bool list = op == "list";
    if ((!list && !add && op != "status" && op != "cancel")
        || args.size() != (list ? 2 : 3) || (!list && args[2].trimmed().isEmpty()))
        return fail("INVALID_PARAMS", "crawl add SERIAL | list | status ID | cancel ID");
    constexpr int historyLimit = 50;
    CrawlTask task;
    if (add) {
        task.serialNumber = CrawlTask::normalize(args[2]);
        static const QRegularExpression serialPattern("^[A-Z0-9][A-Z0-9._-]{0,99}$");
        if (!serialPattern.match(task.serialNumber).hasMatch())
            return fail("INVALID_PARAMS", "番号无效");
        task.confirmBeforeWrite = parser.isSet("preview");
        if (parser.isSet("fields")) {
            for (const auto &field : parser.value("fields").split(','))
                task.selectedFields.insert(field.trimmed());
            if (!CrawlTask::validFields(task.selectedFields))
                return fail("INVALID_PARAMS", "采集字段无效");
        }
    }
    const auto dir = parser.value("data-dir");
    if (parser.isSet("data-dir") && (dir.trimmed().isEmpty() || !QFileInfo(dir).isDir()))
        return fail("INVALID_PATH", "数据目录无效");
    settings::Paths paths(QCoreApplication::applicationDirPath(),
                          dir.isEmpty() ? QString() : QFileInfo(dir).absoluteFilePath());
    if (paths.dataDirectory().isEmpty()) return fail("INVALID_PATH", "无法确定数据目录");
    QSettings config(paths.settingsFile(), QSettings::IniFormat);
    const auto path = QFileInfo(paths.privateDatabase()).canonicalFilePath();
    if (config.status() != QSettings::NoError || !QFileInfo(path).isFile())
        return fail("INVALID_PATH", "请先在桌面端初始化私有库");
    SqliteConnection connection;
    QString error;
    for (bool readOnly : {true, false}) {
        if (!connection.open(path, readOnly, &error, true)) return fail("OPEN_FAILED", error);
        if (connection.schemaVersion(&error) == QStringLiteral("2"))
            return fail("QUEUE_NOT_READY", "请先启动新版桌面端升级私有库");
        if (!SchemaManager::validateStructure(connection, DatabaseKind::Private, &error))
            return fail("INCOMPATIBLE_SCHEMA", error);
        if (!add && op != "cancel") break;
    }
    CrawlTaskRepository repository(connection.database());
    if (add) {
        if (!repository.submit(task, false, false, error)) {
            if (error == "CONFLICT") return fail(error, "已有不同采集范围或预览方式的任务");
            return fail("SQL_ERROR", error);
        }
        return output(taskJson(task));
    }
    if (list) {
        QJsonArray pending, finished;
        const auto tasks = repository.list(false, historyLimit, error);
        if (!error.isEmpty()) return fail("SQL_ERROR", error);
        for (const auto &item : tasks) {
            if (item.status == "succeeded" || item.status == "failed" || item.status == "cancelled")
                finished.append(taskJson(item));
            else
                pending.append(taskJson(item));
        }
        return output({{"pending", pending}, {"finished", finished}, {"finished_limit", historyLimit}});
    }
    const bool conflict = op == "cancel" && !repository.cancel(args[2], error);
    if (!error.isEmpty()) return fail("SQL_ERROR", error);
    const auto record = repository.find(args[2], error);
    if (!error.isEmpty()) return fail("SQL_ERROR", error);
    if (!record) return fail("UNKNOWN_TASK", "任务不存在");
    if (conflict) return fail("CONFLICT", "只能取消尚未领取的排队任务");
    return output(taskJson(*record));
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("Darkeye");
    app.setApplicationName("Darkeye");
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"docs", "Print the embedded Markdown guide (--json for JSON)"});
    parser.addOption({"capabilities", "List commands, options and examples as JSON"});
    parser.addPositionalArgument("command", "Use tag merge --help for command details", "work|person|tag|crawl COMMAND [ARGS...]");
    parser.addOptions({
        {"limit", "Page size (1-100)", "n", "20"}, {"offset", "Skip records", "n", "0"},
        {"kind", "actress or actor", "kind"}, {"title", "Chinese title", "text"},
        {"jp-title", "Japanese title", "text"}, {"director", "Director", "text"},
        {"story", "Chinese story", "text"}, {"jp-story", "Japanese story", "text"},
        {"release-date", "Release date", "date"}, {"runtime", "Runtime in minutes", "minutes"},
        {"notes", "Notes", "text"}, {"jp-name", "Primary Japanese name", "text"},
        {"birthday", "Birthday", "date"}, {"height", "Height in cm", "cm"},
        {"birthplace", "Birthplace (actress only)", "text"},
        {"fields", "Comma-separated crawl fields", "names"},
        {"preview", "Require desktop preview"},{"data-dir", "Desktop data directory", "path"}, {"json", "JSON output (default)"},
        {"root", "Redirect target", "id"}, {"details", "Include tag details"},
        {"samples", "Include up to 5 work samples", "n"}, {"name", "Tag name or primary Chinese person name", "text"},
        {"type-id", "Target tag type", "id"}, {"dry-run", "Preview changes"}, {"confirm", "Confirm changes"}});
    if (!parser.parse(app.arguments())) return fail("INVALID_PARAMS", parser.errorText());
    const auto args = parser.positionalArguments();
    const auto names = parser.optionNames();
    const bool help = parser.isSet("help") || parser.isSet("help-all");
    const bool docs = parser.isSet("docs");
    const bool version = parser.isSet("version");
    const bool capabilities = parser.isSet("capabilities");
    if (help || docs || version || capabilities) {
        if (names.size() != 1 + int(parser.isSet("json")) || (!help && !args.isEmpty()))
            return fail("INVALID_PARAMS", "请单独使用帮助、文档、能力清单或版本命令");
        if (version) return output(cli::versionInfo());
        if (capabilities) return output(cli::capabilities());
        if (docs) {
            QFile guide(":/cli/cli.md");
            if (!guide.open(QIODevice::ReadOnly)) return fail("DOCS_UNAVAILABLE", guide.errorString());
            const auto bytes = guide.readAll();
            if (parser.isSet("json")) return output({{"docs", QString::fromUtf8(bytes)}});
            return std::fwrite(bytes.constData(), 1, bytes.size(), stdout) == size_t(bytes.size()) ? 0 : 1;
        }
        const auto topic = args.mid(0, 2).join(' ');
        const auto details = cli::help(topic);
        if (details.isEmpty()) return fail("INVALID_PARAMS", "未知命令 " + topic);
        return output({{"help", (topic.isEmpty() ? parser.helpText() + "\n" : QString()) + details}});
    }
    const auto command = cli::commands().constFind(args.mid(0, 2).join(' '));
    if (args.size() < 2 || command == cli::commands().cend())
        return fail("INVALID_PARAMS", "请使用 darkeye-cli --help 查看命令");
    for (const auto &name : names) {
        if (names.count(name) != 1 || (name != "data-dir" && name != "json" && !command->options.contains(name)))
            return fail("INVALID_PARAMS", "重复或不适用的参数 " + name);
    }
    if (args[0] == "crawl") return crawl(parser, args);
    const auto op = args[1];
    const bool batch = op == "merge" || op == "classify";
    const bool needsId = op == "get" || op == "update" || op == "delete";
    const auto id = args.value(2).toLongLong();
    if (args.size() != (needsId || op == "search" || batch ? 3 : 2) || (needsId && id <= 0))
        return fail("INVALID_PARAMS", "请使用 darkeye-cli --help 查看命令");
    const bool collection = args[0] == "work" || args[0] == "person";
    if ((op == "delete" || (collection && op == "update")) && parser.isSet("dry-run") == parser.isSet("confirm"))
        return fail("INVALID_PARAMS", "请选择 --dry-run 或 --confirm");
    const auto name = parser.value("name").trimmed();
    if (!collection && op == "update" && parser.isSet("name") == parser.isSet("type-id"))
        return fail("INVALID_PARAMS", "请选择 --name 或 --type-id");
    if ((op == "create" || parser.isSet("name")) && name.isEmpty())
        return fail("INVALID_PARAMS", "必须指定非空 --name");
    const auto dir = parser.value("data-dir");
    if (parser.isSet("data-dir") && (dir.trimmed().isEmpty() || !QFileInfo(dir).isDir()))
        return fail("INVALID_PATH", "数据目录无效");
    settings::Paths paths(app.applicationDirPath(), dir.isEmpty() ? QString() : QFileInfo(dir).absoluteFilePath());
    if (paths.dataDirectory().isEmpty()) return fail("INVALID_PATH", "无法确定数据目录");
    QSettings config(paths.settingsFile(), QSettings::IniFormat);
    const auto path = QFileInfo(paths.publicDatabase()).canonicalFilePath();
    if (config.status() != QSettings::NoError || !QFileInfo(path).isFile())
        return fail("INVALID_PATH", "请先在桌面端初始化公共数据库");
    const bool write = (batch && !parser.isSet("dry-run")) || op == "create" || (!collection && op == "update") || parser.isSet("confirm");
    SqliteConnection connection;
    QString error;
    if (!connection.open(path, true, &error)) return fail("OPEN_FAILED", error);
    if (!SchemaManager::validateStructure(connection, DatabaseKind::Public, &error))
        return fail("INCOMPATIBLE_SCHEMA", error);
    if (write) {
        if (!connection.open(path, false, &error, true)) return fail("OPEN_FAILED", error);
        if (!SchemaManager::validateStructure(connection, DatabaseKind::Public, &error))
            return fail("INCOMPATIBLE_SCHEMA", error);
    }
    auto db = connection.database();
    if (collection) {
        const auto result = cli::collectionCommand(db, parser, args);
        return result.ok ? output(result.result) : fail(result.errorCode, result.errorMessage);
    }
    if (op == "classify" || parser.isSet("type-id")) {
        const auto result = op == "classify"
            ? cli::classify(db, paths, args[2], parser.isSet("dry-run"))
            : cli::setTagType(db, args[2], parser.value("type-id"));
        return result.ok ? output(result.result) : fail(result.errorCode, result.errorMessage);
    }
    if (op == "merge") {
        const auto result = runMergeCommand(db, paths, args[2], parser.isSet("dry-run"));
        return result.ok ? output(result.result) : fail(result.errorCode, result.errorMessage);
    }
    if (op == "delete") return deleteTag(db, id, write);
    if (!write) return readTags(db, parser, args);
    ReferenceRepository repository(db);
    if (op == "create") {
        TagRecord record;
        record.name = name;
        const auto created = repository.createTag(record, &error);
        if (!created) return fail("WRITE_FAILED", error);
        return output({{"id", QString::number(*created)}, {"name", name}});
    }
    if (isProtectedTagId(id)) return fail("PROTECTED_TAG", "固定标签受保护");
    if (!repository.renameTag(id, name, &error)) return fail("WRITE_FAILED", error);
    return output({{"id", QString::number(id)}, {"name", name}});
}
