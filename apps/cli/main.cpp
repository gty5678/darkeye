#include "database/SchemaManager.h"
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
#include <QMap>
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
    case TagQueryError::InvalidCursor: return fail("INVALID_CURSOR", issue.message);
    case TagQueryError::FilterMismatch: return fail("FILTER_MISMATCH", issue.message);
    case TagQueryError::StaleSnapshot: return fail("STALE_SNAPSHOT", issue.message);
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
    const int limit = parser.isSet("limit") ? parser.value("limit").toInt() : 20;
    if (limit < 1)
        return fail("INVALID_PARAMS", "limit 必须为正整数");
    QJsonArray items;
    if (op == "search") {
        const auto page = repository.searchTags({args[2], limit, scope}, &issue);
        if (issue.code != TagQueryError::None) return queryError(issue);
        for (const auto &item : page.items) {
            auto row = summary(item);
            row["matched_name"] = item.matchedName;
            row["matched_field"] = item.matchedField;
            items.append(row);
        }
        return output({{"items", items}, {"truncated", page.truncated}});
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
    query.snapshotScope = scope;
    query.crossProcessCursor = true;
    query.limit = limit;
    query.cursor = parser.value("cursor");
    query.includeDetails = parser.isSet("details");
    query.aliasPreviewLimit = 0;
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
        return output({{"items", items}, {"total", page.total}, {"next_cursor", page.nextCursor.value_or(QString())}});
    }
    const auto page = repository.listTags(query, &issue);
    if (issue.code != TagQueryError::None) return queryError(issue);
    for (const auto &item : page.items) {
        auto row = summary(item);
        row["alias_count"] = item.aliasCount;
        if (query.includeDetails && item.detail) row["detail"] = *item.detail;
        items.append(row);
    }
    return output({{"items", items}, {"total", page.total}, {"next_cursor", page.nextCursor.value_or(QString())}});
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
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("Darkeye");
    app.setApplicationName("Darkeye");
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addPositionalArgument("tag", "list | redirects | search TEXT | get ID | create | update ID | delete ID");
    parser.addOptions({{"data-dir", "Desktop data directory", "path"}, {"json", "JSON output (default)"},
        {"limit", "Page size", "n"}, {"cursor", "Continuation cursor", "token"},
        {"root", "Redirect target", "id"}, {"details", "Include tag details"},
        {"samples", "Include up to 5 work samples", "n"}, {"name", "Tag name", "text"},
        {"dry-run", "Preview deletion"}, {"confirm", "Confirm deletion"}});
    if (!parser.parse(app.arguments())) return fail("INVALID_PARAMS", parser.errorText());
    if (parser.isSet("help")) return output({{"help", parser.helpText()}});
    const auto args = parser.positionalArguments();
    const auto op = args.value(1);
    const QMap<QString, QStringList> options{
        {"list", {"limit","cursor","details"}}, {"redirects", {"limit","cursor","root"}},
        {"get", {"details","samples"}}, {"search", {"limit"}}, {"create", {"name"}},
        {"update", {"name"}}, {"delete", {"dry-run","confirm"}}};
    const bool needsId = op == "get" || op == "update" || op == "delete";
    const auto id = args.value(2).toLongLong();
    if (args.value(0) != "tag" || !options.contains(op)
        || args.size() != (needsId || op == "search" ? 3 : 2) || (needsId && id <= 0))
        return fail("INVALID_PARAMS", "请使用 darkeye-cli --help 查看命令");
    const auto names = parser.optionNames();
    for (const auto &name : names) {
        if (names.count(name) != 1 || (name != "data-dir" && name != "json" && !options[op].contains(name)))
            return fail("INVALID_PARAMS", "重复或不适用的参数 " + name);
    }
    if (op == "delete" && parser.isSet("dry-run") == parser.isSet("confirm"))
        return fail("INVALID_PARAMS", "请选择 --dry-run 或 --confirm");
    const auto name = parser.value("name").trimmed();
    if ((op == "create" || op == "update") && name.isEmpty())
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
    const bool write = op == "create" || op == "update" || parser.isSet("confirm");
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
