#pragma once

#include "database/repositories/TagMergeService.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace darkeye::merge
{

inline constexpr qint64 maxProposalBytes = 1024 * 1024;

inline QString proposalDirectory(const QString &dataDirectory)
{
    return QDir(dataDirectory).filePath("tag-merge-proposals");
}

inline QString proposalId(const QByteArray &bytes)
{
    return "cli-" + QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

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

inline QString validatePreview(const QJsonObject &arguments, QString *errorCode)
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
    if (const QString unknown = rejectUnknown({"merges", "include_details"}); !unknown.isEmpty())
        return unknown;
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

// Call after validatePreview so all IDs have already passed strict decimal validation.
inline QList<TagMergeInput> inputsFor(const QJsonObject &arguments)
{
    QList<TagMergeInput> inputs;
    for (const auto &value : arguments["merges"].toArray()) {
        const auto entry = value.toObject();
        const auto target = entry["target_id"].toString().toLongLong();
        const auto relation = entry["relation"].toString("equivalent");
        const auto reason = entry["reason"].toString();
        for (const auto &source : entry["source_ids"].toArray())
            inputs.append({source.toString().toLongLong(), target, reason, relation});
    }
    return inputs;
}

} // namespace darkeye::merge
