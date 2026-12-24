#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <cmath>
#include <limits>

namespace darkeye::merge
{

inline const QString tagMergePreviewTool = QStringLiteral("tag_merge_preview");
inline const QString tagMergeApplyTool = QStringLiteral("tag_merge_apply");
inline const QString historyTool = QStringLiteral("tag_merge_history");
inline const QString undoPreviewTool = QStringLiteral("tag_merge_undo_preview");
inline const QString undoApplyTool = QStringLiteral("tag_merge_undo_apply");
inline const QString tagMergeStatusTool = QStringLiteral("tag_merge_status");
[[nodiscard]] inline bool parseIdString(const QJsonValue &value, qint64 *id, QString *error)
{
    if (!value.isString()) {
        if (error) *error = QStringLiteral("ID 必须是十进制字符串");
        return false;
    }
    const QString text = value.toString();
    if (text.isEmpty() || text.size() > 19 || text.at(0) < u'1' || text.at(0) > u'9') {
        if (error) *error = QStringLiteral("ID 必须是正的十进制字符串");
        return false;
    }
    for (const QChar ch : text) {
        if (ch < u'0' || ch > u'9') {
            if (error) *error = QStringLiteral("ID 只能包含十进制数字");
            return false;
        }
    }
    bool ok = false;
    const qint64 parsed = text.toLongLong(&ok);
    if (!ok || parsed <= 0) {
        if (error) *error = QStringLiteral("ID 超出有效范围");
        return false;
    }
    if (id) *id = parsed;
    return true;
}

[[nodiscard]] inline QString validateToolArguments(const QString &tool, const QJsonObject &arguments,
                                                    QString *errorCode = nullptr)
{
    if (errorCode)
        errorCode->clear();
    QString error;
    const auto fail = [&](const QString &code, const QString &message) {
        error = message;
        if (errorCode)
            *errorCode = code;
        return error;
    };
    const auto rejectUnknown = [&](const QStringList &allowed) {
        for (auto it = arguments.begin(); it != arguments.end(); ++it) {
            if (!allowed.contains(it.key()))
                return fail(QStringLiteral("INVALID_PARAMS"),
                            QStringLiteral("不支持的参数：%1").arg(it.key()));
        }
        return QString();
    };
    const auto readOptionalBool = [&](const QString &name) {
        if (!arguments.contains(name))
            return QString();
        if (!arguments.value(name).isBool())
            return fail(QStringLiteral("INVALID_PARAMS"),
                        QStringLiteral("%1 必须是布尔值").arg(name));
        return QString();
    };
    if (tool == tagMergePreviewTool) {
        if (const QString unknown = rejectUnknown({QStringLiteral("snapshot_token"),
                                                   QStringLiteral("merges"),
                                                   QStringLiteral("include_details")});
            !unknown.isEmpty())
            return unknown;
        if (arguments.contains(QStringLiteral("snapshot_token"))) {
            const QJsonValue token = arguments.value(QStringLiteral("snapshot_token"));
            if (!token.isNull()) {
                if (!token.isString() || token.toString().isEmpty()
                    || token.toString().size() > 4096)
                    return fail(QStringLiteral("INVALID_PARAMS"),
                                QStringLiteral("snapshot_token 必须是非空字符串或 null"));
            }
        }
        if (const QString issue = readOptionalBool(QStringLiteral("include_details"));
            !issue.isEmpty())
            return issue;
        const QJsonValue mergesValue = arguments.value(QStringLiteral("merges"));
        if (!mergesValue.isArray())
            return fail(QStringLiteral("INVALID_PARAMS"), QStringLiteral("merges 必须是数组"));
        const QJsonArray merges = mergesValue.toArray();
        if (merges.isEmpty())
            return fail(QStringLiteral("INVALID_PARAMS"),
                        QStringLiteral("merges 必须包含 1 到 100 个合并项"));
        if (merges.size() > 100)
            return fail(QStringLiteral("LIMIT_EXCEEDED"),
                        QStringLiteral("merges 必须包含 1 到 100 个合并项"));
        int sourceCount = 0;
        for (const QJsonValue &entryValue : merges) {
            if (!entryValue.isObject())
                return fail(QStringLiteral("INVALID_PARAMS"),
                            QStringLiteral("merges 的每一项必须是对象"));
            const QJsonObject entry = entryValue.toObject();
            for (auto it = entry.begin(); it != entry.end(); ++it) {
                if (!QStringList{QStringLiteral("source_ids"), QStringLiteral("target_id"),
                                 QStringLiteral("reason"), QStringLiteral("relation")}
                         .contains(it.key()))
                    return fail(QStringLiteral("INVALID_PARAMS"),
                                QStringLiteral("不支持的参数：%1").arg(it.key()));
            }
            const QJsonValue sources = entry.value(QStringLiteral("source_ids"));
            if (!sources.isArray())
                return fail(QStringLiteral("INVALID_PARAMS"),
                            QStringLiteral("source_ids 必须是字符串数组"));
            const QJsonArray sourceArray = sources.toArray();
            if (sourceArray.isEmpty())
                return fail(QStringLiteral("INVALID_PARAMS"),
                            QStringLiteral("source_ids 不能为空"));
            sourceCount += sourceArray.size();
            if (sourceCount > 100)
                return fail(QStringLiteral("LIMIT_EXCEEDED"),
                            QStringLiteral("单次最多 100 个源标签"));
            for (const QJsonValue &id : sourceArray) {
                QString parseError;
                if (!parseIdString(id, nullptr, &parseError))
                    return fail(QStringLiteral("INVALID_PARAMS"),
                                QStringLiteral("source_ids：%1").arg(parseError));
            }
            if (!entry.contains(QStringLiteral("target_id")))
                return fail(QStringLiteral("INVALID_PARAMS"), QStringLiteral("缺少 target_id"));
            QString parseError;
            if (!parseIdString(entry.value(QStringLiteral("target_id")), nullptr, &parseError))
                return fail(QStringLiteral("INVALID_PARAMS"),
                            QStringLiteral("target_id：%1").arg(parseError));
            if (entry.contains(QStringLiteral("reason"))) {
                const QJsonValue reason = entry.value(QStringLiteral("reason"));
                if (!reason.isString())
                    return fail(QStringLiteral("INVALID_PARAMS"),
                                QStringLiteral("reason 必须是字符串"));
                if (reason.toString().size() > 500)
                    return fail(QStringLiteral("INVALID_PARAMS"),
                                QStringLiteral("reason 长度不能超过 500 个字符"));
            }
            if (entry.contains(QStringLiteral("relation"))) {
                const QJsonValue relation = entry.value(QStringLiteral("relation"));
                if (!relation.isString()
                    || (relation.toString() != QStringLiteral("equivalent")
                        && relation.toString() != QStringLiteral("ambiguous")))
                    return fail(QStringLiteral("INVALID_PARAMS"),
                                QStringLiteral("relation 必须是 equivalent 或 ambiguous"));
            }
        }
        return {};
    }
    if (tool == historyTool)
        return arguments.isEmpty() ? QString()
                                   : fail(QStringLiteral("INVALID_PARAMS"),
                                          QStringLiteral("历史查询不接受参数"));
    if (tool == undoPreviewTool) {
        if (const QString unknown = rejectUnknown({QStringLiteral("operation_id")});
            !unknown.isEmpty())
            return unknown;
        const QJsonValue idValue = arguments.value(QStringLiteral("operation_id"));
        if (!idValue.isString() || idValue.toString().isEmpty()
            || idValue.toString().size() > 128)
            return fail(QStringLiteral("INVALID_PARAMS"),
                        QStringLiteral("需要有效 operation_id"));
        return {};
    }
    if (tool == tagMergeApplyTool || tool == undoApplyTool) {
        const QString key = tool == undoApplyTool ? QStringLiteral("undo_plan_id")
                                                   : QStringLiteral("plan_id");
        if (const QString unknown = rejectUnknown({key, QStringLiteral("request_id")});
            !unknown.isEmpty())
            return unknown;
        const auto readRequired = [&](const QString &name) {
            if (!arguments.contains(name) || !arguments.value(name).isString())
                return fail(QStringLiteral("INVALID_PARAMS"),
                            QStringLiteral("%1 必须是字符串").arg(name));
            const QString text = arguments.value(name).toString();
            if (text.isEmpty() || text.size() > 128)
                return fail(QStringLiteral("INVALID_PARAMS"),
                            QStringLiteral("%1 长度无效").arg(name));
            return QString();
        };
        for (const QString &issue : {readRequired(key), readRequired(QStringLiteral("request_id"))}) {
            if (!issue.isEmpty())
                return issue;
        }
        return {};
    }
    if (tool == tagMergeStatusTool) {
        if (const QString unknown = rejectUnknown(
                {QStringLiteral("operation_id"), QStringLiteral("request_id")});
            !unknown.isEmpty())
            return unknown;
        const bool hasOperation = arguments.contains(QStringLiteral("operation_id"));
        const bool hasRequest = arguments.contains(QStringLiteral("request_id"));
        if (!hasOperation && !hasRequest)
            return fail(QStringLiteral("INVALID_PARAMS"),
                        QStringLiteral("必须提供 operation_id 或 request_id"));
        for (const QString &name : {QStringLiteral("operation_id"), QStringLiteral("request_id")}) {
            if (!arguments.contains(name))
                continue;
            const QJsonValue value = arguments.value(name);
            if (!value.isString() || value.toString().isEmpty() || value.toString().size() > 128)
                return fail(QStringLiteral("INVALID_PARAMS"),
                            QStringLiteral("%1 必须是非空字符串（最多 128 个字符）").arg(name));
        }
        return {};
    }
    return fail(QStringLiteral("UNKNOWN_TOOL"), QStringLiteral("未知工具：%1").arg(tool));
}
} // namespace darkeye::merge
