#pragma once

#include "TagMergeController.h"
#include "database/repositories/TagMergeProposal.h"

namespace darkeye::merge
{

[[nodiscard]] inline QString validateArguments(MergeAction action, const QJsonObject &arguments,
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
    if (action == MergeAction::Preview)
        return validatePreview(arguments, errorCode);
    if (action == MergeAction::History)
        return arguments.isEmpty() ? QString()
                                   : fail(QStringLiteral("INVALID_PARAMS"),
                                          QStringLiteral("历史查询不接受参数"));
    if (action == MergeAction::UndoPreview) {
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
    if (action == MergeAction::Apply || action == MergeAction::UndoApply) {
        const QString key = action == MergeAction::UndoApply ? QStringLiteral("undo_plan_id")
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
    if (action == MergeAction::Status) {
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
    return fail(QStringLiteral("INVALID_PARAMS"), QStringLiteral("未知归并操作"));
}
} // namespace darkeye::merge
