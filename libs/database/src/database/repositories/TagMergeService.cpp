#include "database/repositories/TagMergeService.h"

#include "database/DataChangeSet.h"
#include "database/Transaction.h"
#include "database/repositories/TagQueryRepository.h"

#include <QCryptographicHash>
#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>
#include <QFileInfo>
#include <QFile>
#include <QUuid>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <sys/stat.h>
#endif

namespace
{

using namespace darkeye;

constexpr int maximumSources = 100;
constexpr int maximumMerges = 100;
constexpr int maximumReasonLength = 500;
constexpr int maximumAffectedRelations = 10000;

struct TagRow final
{
    qint64 id = 0;
    QString name;
    std::optional<qint64> typeId;
    std::optional<QString> color;
    std::optional<qint64> redirectId;
    std::optional<QString> detail;
    std::optional<QString> language;
};

struct TagTypeRow final
{
    qint64 id = 0;
    std::optional<QString> name;
    std::optional<qint64> order;
    std::optional<QString> nameJa;
    std::optional<QString> nameZhTw;
    std::optional<QString> nameKo;
};

struct RelationRow final
{
    qint64 workTagId = 0;
    std::optional<qint64> workId;
    qint64 tagId = 0;
};

std::optional<QString> optionalString(const QVariant &value)
{
    if (value.isNull())
        return std::nullopt;
    return value.toString();
}

std::optional<qint64> optionalInt(const QVariant &value)
{
    if (value.isNull())
        return std::nullopt;
    bool ok = false;
    const qint64 parsed = value.toLongLong(&ok);
    return ok ? std::optional<qint64>(parsed) : std::nullopt;
}

QJsonValue optionalStringValue(const std::optional<QString> &value)
{
    return value.has_value() ? QJsonValue(*value) : QJsonValue(QJsonValue::Null);
}

QJsonValue optionalIdValue(const std::optional<qint64> &value)
{
    return value.has_value() ? QJsonValue(QString::number(*value))
                             : QJsonValue(QJsonValue::Null);
}

QByteArray sha256Bytes(const QByteArray &bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

QByteArray canonicalJson(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

void setIssue(QString *code, QString *message, const QString &errorCode, const QString &errorMessage)
{
    if (code != nullptr)
        *code = errorCode;
    if (message != nullptr)
        *message = errorMessage;
}

bool loadTags(QSqlDatabase database, QMap<qint64, TagRow> *tags, QString *errorMessage)
{
    QSqlQuery query(database);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
            "SELECT tag_id, tag_name, tag_type_id, color, redirect_tag_id, detail, name_language "
            "FROM tag ORDER BY tag_id")))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return false;
    }
    while (query.next()) {
        TagRow row;
        row.id = query.value(0).toLongLong();
        row.name = query.value(1).toString();
        row.typeId = optionalInt(query.value(2));
        row.color = optionalString(query.value(3));
        row.redirectId = optionalInt(query.value(4));
        row.detail = optionalString(query.value(5));
        row.language = optionalString(query.value(6));
        tags->insert(row.id, row);
    }
    if (query.lastError().isValid()) {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return false;
    }
    return true;
}

bool loadTagTypes(QSqlDatabase database, QMap<qint64, TagTypeRow> *types, QString *errorMessage)
{
    QSqlQuery query(database);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
            "SELECT tag_type_id, tag_type_name, tag_order, name_ja, name_zh_tw, name_ko "
            "FROM tag_type ORDER BY tag_type_id")))
    {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return false;
    }
    while (query.next()) {
        TagTypeRow row;
        row.id = query.value(0).toLongLong();
        row.name = optionalString(query.value(1));
        row.order = optionalInt(query.value(2));
        row.nameJa = optionalString(query.value(3));
        row.nameZhTw = optionalString(query.value(4));
        row.nameKo = optionalString(query.value(5));
        types->insert(row.id, row);
    }
    if (query.lastError().isValid()) {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text();
        return false;
    }
    return true;
}

bool loadRelationsForTags(QSqlDatabase database, const QList<qint64> &tagIds,
                          QList<RelationRow> *relations, QString *errorMessage)
{
    relations->clear();
    if (tagIds.isEmpty())
        return true;
    constexpr int chunkSize = 400;
    for (qsizetype start = 0; start < tagIds.size(); start += chunkSize) {
        const qsizetype end = std::min(tagIds.size(), start + chunkSize);
        QStringList placeholders;
        placeholders.reserve(end - start);
        for (qsizetype index = start; index < end; ++index)
            placeholders.append(QStringLiteral("?"));
        QSqlQuery query(database);
        query.setForwardOnly(true);
        if (!query.prepare(QStringLiteral(
                "SELECT work_tag_id, work_id, tag_id FROM work_tag_relation "
                "WHERE tag_id IN (%1) ORDER BY work_tag_id").arg(placeholders.join(QLatin1Char(',')))))
        {
            if (errorMessage != nullptr)
                *errorMessage = query.lastError().text();
            return false;
        }
        for (qsizetype index = start; index < end; ++index)
            query.addBindValue(tagIds.at(index));
        if (!query.exec()) {
            if (errorMessage != nullptr)
                *errorMessage = query.lastError().text();
            return false;
        }
        while (query.next()) {
            RelationRow row;
            row.workTagId = query.value(0).toLongLong();
            row.workId = optionalInt(query.value(1));
            row.tagId = query.value(2).toLongLong();
            relations->append(row);
        }
        if (query.lastError().isValid()) {
            if (errorMessage != nullptr)
                *errorMessage = query.lastError().text();
            return false;
        }
    }
    std::sort(relations->begin(), relations->end(),
              [](const RelationRow &left, const RelationRow &right)
              { return left.workTagId < right.workTagId; });
    return true;
}

QJsonObject makeSnapshot(const QMap<qint64, TagRow> &allTags,
                         const QMap<qint64, TagTypeRow> &allTypes,
                         const QList<RelationRow> &allRelations,
                         const QList<qint64> &scopeTagIds,
                         const QString &databaseIdentity, int userVersion, int schemaVersion)
{
    const QSet<qint64> scope(scopeTagIds.cbegin(), scopeTagIds.cend());
    QJsonArray tags;
    QSet<qint64> referencedTypes;
    for (auto it = allTags.cbegin(); it != allTags.cend(); ++it) {
        if (!scope.contains(it.key()))
            continue;
        const TagRow &row = it.value();
        if (row.typeId.has_value())
            referencedTypes.insert(*row.typeId);
        tags.append(QJsonObject{
            {QStringLiteral("tag_id"), QString::number(row.id)},
            {QStringLiteral("tag_name"), row.name},
            {QStringLiteral("tag_type_id"), optionalIdValue(row.typeId)},
            {QStringLiteral("color"), optionalStringValue(row.color)},
            {QStringLiteral("redirect_tag_id"), optionalIdValue(row.redirectId)},
            {QStringLiteral("detail"), optionalStringValue(row.detail)},
            {QStringLiteral("name_language"), optionalStringValue(row.language)},
        });
    }

    QJsonArray types;
    for (auto it = allTypes.cbegin(); it != allTypes.cend(); ++it) {
        if (!referencedTypes.contains(it.key()))
            continue;
        const TagTypeRow &row = it.value();
        types.append(QJsonObject{
            {QStringLiteral("tag_type_id"), QString::number(row.id)},
            {QStringLiteral("tag_type_name"), optionalStringValue(row.name)},
            {QStringLiteral("tag_order"),
             row.order.has_value() ? QJsonValue(qint64(*row.order)) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("name_ja"), optionalStringValue(row.nameJa)},
            {QStringLiteral("name_zh_tw"), optionalStringValue(row.nameZhTw)},
            {QStringLiteral("name_ko"), optionalStringValue(row.nameKo)},
        });
    }

    QJsonArray relations;
    for (const RelationRow &row : allRelations) {
        if (!scope.contains(row.tagId))
            continue;
        relations.append(QJsonObject{
            {QStringLiteral("work_tag_id"), QString::number(row.workTagId)},
            {QStringLiteral("work_id"), optionalIdValue(row.workId)},
            {QStringLiteral("tag_id"), QString::number(row.tagId)},
        });
    }

    Q_UNUSED(schemaVersion);
    return QJsonObject{
        {QStringLiteral("database_identity"), databaseIdentity},
        {QStringLiteral("user_version"), userVersion},
        {QStringLiteral("tags"), tags},
        {QStringLiteral("tag_types"), types},
        {QStringLiteral("relations"), relations},
    };
}

bool pragmaInt(QSqlDatabase database, const QString &pragma, int *value, QString *errorMessage)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("PRAGMA %1").arg(pragma)) || !query.next()) {
        if (errorMessage != nullptr)
            *errorMessage = query.lastError().text().isEmpty()
                ? QStringLiteral("无法读取数据库版本")
                : query.lastError().text();
        return false;
    }
    *value = query.value(0).toInt();
    return true;
}

bool validateNoExtraTagReferences(QSqlDatabase database, QString *errorMessage)
{
    QSqlQuery tables(database);
    if (!tables.exec(QStringLiteral(
            "SELECT name FROM sqlite_master WHERE type='table' AND name NOT GLOB 'sqlite_*' "
            "ORDER BY name")))
    {
        if (errorMessage != nullptr)
            *errorMessage = tables.lastError().text();
        return false;
    }
    QStringList names;
    while (tables.next())
        names.append(tables.value(0).toString());
    for (const QString &table : names) {
        if (table == QStringLiteral("tag") || table == QStringLiteral("work_tag_relation"))
            continue;
        QString escaped = table;
        escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        QSqlQuery fk(database);
        if (!fk.exec(QStringLiteral("PRAGMA foreign_key_list(\"%1\")").arg(escaped))) {
            if (errorMessage != nullptr)
                *errorMessage = fk.lastError().text();
            return false;
        }
        while (fk.next()) {
            if (QStringList{QStringLiteral("tag"), QStringLiteral("work_tag_relation")}.contains(fk.value(2).toString(), Qt::CaseInsensitive)) {
                if (errorMessage != nullptr) {
                    *errorMessage = QStringLiteral(
                        "检测到现有 redirectTag 未管理的标签引用表 %1，已阻断写入").arg(table);
                }
                return false;
            }
        }
    }
    return true;
}

QString typeNameFor(const QMap<qint64, TagTypeRow> &types, const std::optional<qint64> &typeId)
{
    if (!typeId.has_value())
        return {};
    const auto found = types.constFind(*typeId);
    if (found == types.cend() || !found->name.has_value())
        return {};
    return *found->name;
}

bool validateInputs(const QList<TagMergeInput> &inputs, QList<TagMergeInput> *normalized,
                    QString *errorCode, QString *errorMessage)
{
    if (inputs.isEmpty()) {
        setIssue(errorCode, errorMessage, QStringLiteral("INVALID_PARAMS"),
                 QStringLiteral("至少需要一个合并组"));
        return false;
    }
    if (inputs.size() > maximumMerges) {
        setIssue(errorCode, errorMessage, QStringLiteral("LIMIT_EXCEEDED"),
                 QStringLiteral("单次最多 %1 个合并项").arg(maximumMerges));
        return false;
    }
    QSet<qint64> sources;
    QSet<qint64> targets;
    for (const TagMergeInput &input : inputs) {
        if (input.sourceId <= 0 || input.targetId <= 0) {
            setIssue(errorCode, errorMessage, QStringLiteral("INVALID_PARAMS"),
                     QStringLiteral("标签 ID 必须是正整数"));
            return false;
        }
        if (input.sourceId == input.targetId) {
            setIssue(errorCode, errorMessage, QStringLiteral("INVALID_MERGE"),
                     QStringLiteral("不能将标签合并到自身"));
            return false;
        }
        if (input.relation != QStringLiteral("equivalent")
            && input.relation != QStringLiteral("ambiguous"))
        {
            setIssue(errorCode, errorMessage, QStringLiteral("INVALID_PARAMS"),
                     QStringLiteral("relation 必须是 equivalent 或 ambiguous"));
            return false;
        }
        if (input.reason.size() > maximumReasonLength) {
            setIssue(errorCode, errorMessage, QStringLiteral("INVALID_PARAMS"),
                     QStringLiteral("reason 长度不能超过 %1 个字符").arg(maximumReasonLength));
            return false;
        }
        if (sources.contains(input.sourceId)) {
            setIssue(errorCode, errorMessage, QStringLiteral("INVALID_MERGE"),
                     QStringLiteral("同一个源标签只能出现一次：%1").arg(input.sourceId));
            return false;
        }
        if (targets.contains(input.sourceId)) {
            setIssue(errorCode, errorMessage, QStringLiteral("INVALID_MERGE"),
                     QStringLiteral("目标标签不能同时作为源标签：%1").arg(input.sourceId));
            return false;
        }
        sources.insert(input.sourceId);
        targets.insert(input.targetId);
        if (sources.size() > maximumSources) {
            setIssue(errorCode, errorMessage, QStringLiteral("LIMIT_EXCEEDED"),
                     QStringLiteral("单次最多 %1 个源标签").arg(maximumSources));
            return false;
        }
    }
    for (qint64 target : targets) {
        if (sources.contains(target)) {
            setIssue(errorCode, errorMessage, QStringLiteral("INVALID_MERGE"),
                     QStringLiteral("目标标签不能同时作为源标签：%1").arg(target));
            return false;
        }
    }
    *normalized = inputs;
    std::sort(normalized->begin(), normalized->end(),
              [](const TagMergeInput &left, const TagMergeInput &right) {
                  if (left.targetId != right.targetId)
                      return left.targetId < right.targetId;
                  return left.sourceId < right.sourceId;
              });
    return true;
}

} // namespace

namespace darkeye
{

bool TagMergeService::verifyBackupFile(const QString &backupPath, const QString &expectedUserVersion,
                                 QString *errorMessage)
{
    const QFileInfo info(backupPath);
    if (info.isSymLink() || !info.isFile() || info.size() <= 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("备份文件不存在、为空或为符号链接：%1").arg(backupPath);
        return false;
    }
    {
        QFile file(backupPath);
        if (!file.open(QIODevice::ReadOnly)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("备份文件不可读：%1").arg(file.errorString());
            return false;
        }
    }
    const QString verificationConnection =
        QStringLiteral("darkeye_merge_backup_verify_") + QUuid::createUuid().toString(QUuid::Id128);
    bool valid = false;
    QString localError;
    {
        QSqlDatabase backup = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                        verificationConnection);
        backup.setDatabaseName(backupPath);
        backup.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!backup.open()) {
            localError = QStringLiteral("无法以只读方式打开备份：%1").arg(backup.lastError().text());
        } else {
            {
                QSqlQuery integrity(backup);
                if (!integrity.exec(QStringLiteral("PRAGMA integrity_check"))) {
                    localError = QStringLiteral("备份完整性检查失败：%1")
                                     .arg(integrity.lastError().text());
                } else {
                    bool ok = true;
                    bool any = false;
                    while (integrity.next()) {
                        any = true;
                        const QString value = integrity.value(0).toString();
                        if (value.compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0) {
                            ok = false;
                            localError = QStringLiteral("备份完整性检查异常：%1").arg(value);
                            break;
                        }
                    }
                    if (any && ok) {
                        QSqlQuery checks(backup);
                        if (!checks.exec(QStringLiteral(
                                "SELECT COUNT(*) FROM sqlite_master WHERE type='table' "
                                "AND name IN ('tag','tag_type','work_tag_relation')"))
                            || !checks.next() || checks.value(0).toInt() != 3)
                        {
                            localError = QStringLiteral("备份缺少公共标签库必要表");
                        } else if (!checks.exec(QStringLiteral("PRAGMA user_version"))
                                   || !checks.next()
                                   || checks.value(0).toString() != expectedUserVersion)
                        {
                            localError = QStringLiteral("备份数据库版本与当前公共库不一致");
                        } else {
                            valid = true;
                        }
                        checks.finish();
                    } else if (!any) {
                        localError = QStringLiteral("备份完整性检查没有返回结果");
                    }
                    integrity.finish();
                }
            }
            backup.close();
        }
    }
    QSqlDatabase::removeDatabase(verificationConnection);
    if (!valid && errorMessage)
        *errorMessage = localError;
    return valid;
}

bool TagMergeService::readUserVersion(const QSqlDatabase &database, QString &userVersion,
                                      QString *errorMessage)
{
    QSqlQuery versionQuery(database);
    if (!versionQuery.exec(QStringLiteral("PRAGMA user_version")) || !versionQuery.next()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法读取当前公共库版本：%1")
                                .arg(versionQuery.lastError().text());
        return false;
    }
    userVersion = versionQuery.value(0).toString();
    versionQuery.finish();
    return true;
}

QString TagMergeService::databaseIdentity(const QSqlDatabase &database)
{
    return DatabaseChanges::identity(database);
}

QString TagMergeService::databaseFileGeneration(const QSqlDatabase &database)
{
    if (database.databaseName().isEmpty() || database.databaseName() == QStringLiteral(":memory:"))
        return {};
    const QString path = databaseIdentity(database);
    QString generation;
#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),
                                FILE_READ_ATTRIBUTES,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION info{};
        if (GetFileInformationByHandle(handle, &info)) {
            generation = QStringLiteral("%1:%2:%3")
                             .arg(info.dwVolumeSerialNumber)
                             .arg(info.nFileIndexHigh)
                             .arg(info.nFileIndexLow);
        }
        CloseHandle(handle);
    }
#else
    struct stat status{};
    if (::stat(QFile::encodeName(path).constData(), &status) == 0) {
        generation = QStringLiteral("%1:%2")
                         .arg(qulonglong(status.st_dev))
                         .arg(qulonglong(status.st_ino));
    }
#endif
    return generation;
}

bool redirectTagCore(QSqlDatabase database, qint64 sourceId, qint64 targetId, QString *errorMessage)
{
    if (sourceId <= 0 || targetId <= 0 || sourceId == targetId) {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("请选择两个不同的有效标签");
        return false;
    }

    const auto execute = [errorMessage](QSqlQuery &query, const QString &sql,
                                        const QVariantList &values) {
        if (!query.prepare(sql)) {
            if (errorMessage != nullptr)
                *errorMessage = query.lastError().text();
            return false;
        }
        for (const QVariant &value : values)
            query.addBindValue(value);
        if (!query.exec()) {
            if (errorMessage != nullptr)
                *errorMessage = query.lastError().text();
            return false;
        }
        return true;
    };

    QSqlQuery check(database);
    check.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM tag WHERE tag_id IN (?, ?) AND redirect_tag_id IS NULL"));
    check.addBindValue(sourceId);
    check.addBindValue(targetId);
    if (!check.exec() || !check.next() || check.value(0).toInt() != 2) {
        if (errorMessage != nullptr) {
            const QString detail = check.lastError().text();
            *errorMessage = detail.isEmpty() ? QStringLiteral("标签不存在") : detail;
        }
        return false;
    }
    check.finish();

    QSqlQuery update(database);
    if (!execute(update, QStringLiteral("UPDATE tag SET redirect_tag_id=? WHERE redirect_tag_id=?"),
                 {targetId, sourceId}))
        return false;
    update.finish();
    if (!execute(update,
                 QStringLiteral("DELETE FROM work_tag_relation WHERE tag_id=? AND work_id IN "
                                "(SELECT work_id FROM work_tag_relation WHERE tag_id=?)"),
                 {sourceId, targetId}))
        return false;
    update.finish();
    if (!execute(update, QStringLiteral("UPDATE work_tag_relation SET tag_id=? WHERE tag_id=?"),
                 {targetId, sourceId}))
        return false;
    update.finish();
    if (!execute(update, QStringLiteral("UPDATE tag SET redirect_tag_id=? WHERE tag_id=?"),
                 {targetId, sourceId}))
        return false;
    if (update.numRowsAffected() == 0) {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("标签不存在");
        return false;
    }

    DatabaseChanges::record(database, TagsChanged);
    return true;
}

TagMergeService::TagMergeService(QSqlDatabase database) : m_database(std::move(database)) {}

bool TagMergeService::buildPlan(const QList<TagMergeInput> &inputs, TagMergePlan *plan,
                                QString *errorCode, QString *errorMessage) const
{
    if (errorCode != nullptr)
        errorCode->clear();
    if (errorMessage != nullptr)
        errorMessage->clear();
    if (plan == nullptr) {
        setIssue(errorCode, errorMessage, QStringLiteral("INVALID_PARAMS"),
                 QStringLiteral("内部错误：缺少计划输出"));
        return false;
    }
    QList<TagMergeInput> normalized;
    if (!validateInputs(inputs, &normalized, errorCode, errorMessage))
        return false;
    if (!m_database.isValid() || !m_database.isOpen()) {
        setIssue(errorCode, errorMessage, QStringLiteral("SQL_ERROR"),
                 QStringLiteral("公共数据库尚未打开"));
        return false;
    }

    Transaction readTransaction(m_database, Transaction::Mode::Savepoint);
    if (!readTransaction.isActive(errorMessage)) {
        if (errorCode != nullptr)
            *errorCode = QStringLiteral("SQL_ERROR");
        return false;
    }

    QMap<qint64, TagRow> tags;
    QMap<qint64, TagTypeRow> types;
    QString sqlError;
    if (!loadTags(m_database, &tags, &sqlError)
        || !loadTagTypes(m_database, &types, &sqlError))
    {
        setIssue(errorCode, errorMessage, QStringLiteral("SQL_ERROR"), sqlError);
        return false;
    }

    QSet<qint64> sourceIds;
    QSet<qint64> targetIds;
    for (const TagMergeInput &input : normalized) {
        if (isProtectedTagId(input.sourceId) || isProtectedTagId(input.targetId)) {
            setIssue(errorCode, errorMessage, QStringLiteral("PROTECTED_TAG"),
                     QStringLiteral("固定业务标签 1/2/3 受保护，禁止合并"));
            return false;
        }
        const auto sourceIt = tags.constFind(input.sourceId);
        const auto targetIt = tags.constFind(input.targetId);
        if (sourceIt == tags.cend() || targetIt == tags.cend()) {
            setIssue(errorCode, errorMessage, QStringLiteral("UNKNOWN_TAG_ID"),
                     QStringLiteral("源或目标标签不存在"));
            return false;
        }
        if (sourceIt->redirectId.has_value() || targetIt->redirectId.has_value()) {
            setIssue(errorCode, errorMessage, QStringLiteral("INVALID_MERGE"),
                     QStringLiteral("源和目标都必须是未重定向的根标签"));
            return false;
        }
        sourceIds.insert(input.sourceId);
        targetIds.insert(input.targetId);
    }

    for (auto it = tags.cbegin(); it != tags.cend(); ++it) {
        const TagRow &row = it.value();
        if (!row.redirectId.has_value())
            continue;
        if (*row.redirectId == row.id) {
            setIssue(errorCode, errorMessage, QStringLiteral("BROKEN_REDIRECT"),
                     QStringLiteral("检测到标签重定向循环：%1").arg(row.id));
            return false;
        }
        const auto target = tags.constFind(*row.redirectId);
        if (target == tags.cend()) {
            setIssue(errorCode, errorMessage, QStringLiteral("BROKEN_REDIRECT"),
                     QStringLiteral("检测到指向不存在标签的重定向：%1 → %2")
                         .arg(row.id).arg(*row.redirectId));
            return false;
        }
        if (target->redirectId.has_value()) {
            setIssue(errorCode, errorMessage, QStringLiteral("BROKEN_REDIRECT"),
                     QStringLiteral("检测到多跳重定向链：%1 → %2 → %3")
                         .arg(row.id).arg(*row.redirectId).arg(*target->redirectId));
            return false;
        }
    }

    QString extraReferenceError;
    if (!validateNoExtraTagReferences(m_database, &extraReferenceError)) {
        setIssue(errorCode, errorMessage, QStringLiteral("UNSUPPORTED_TAG_REFERENCE"),
                 extraReferenceError);
        return false;
    }

    QSet<qint64> involvedRoots = sourceIds;
    involvedRoots.unite(targetIds);
    QHash<qint64, QList<TagMergeAliasInfo>> aliasesByRoot;
    QSet<qint64> scope = involvedRoots;
    for (auto it = tags.cbegin(); it != tags.cend(); ++it) {
        const TagRow &row = it.value();
        if (!row.redirectId.has_value() || !involvedRoots.contains(*row.redirectId))
            continue;
        if (isProtectedTagId(row.id)) {
            setIssue(errorCode, errorMessage, QStringLiteral("PROTECTED_TAG"),
                     QStringLiteral("受影响别名包含受保护的固定标签 ID %1").arg(row.id));
            return false;
        }
        aliasesByRoot[*row.redirectId].append({row.id, row.name, row.language, row.typeId});
        scope.insert(row.id);
    }
    QList<qint64> scopeTagIds = scope.values();
    std::sort(scopeTagIds.begin(), scopeTagIds.end());

    QList<RelationRow> originalRelations;
    if (!loadRelationsForTags(m_database, scopeTagIds, &originalRelations, &sqlError)) {
        setIssue(errorCode, errorMessage, QStringLiteral("SQL_ERROR"), sqlError);
        return false;
    }
    QSet<qint64> aliasIds;
    for (auto it = tags.cbegin(); it != tags.cend(); ++it) {
        if (it->redirectId.has_value() && scope.contains(it.key()))
            aliasIds.insert(it.key());
    }
    for (const RelationRow &row : originalRelations) {
        if (aliasIds.contains(row.tagId)) {
            setIssue(errorCode, errorMessage, QStringLiteral("ALIAS_RELATION_ANOMALY"),
                     QStringLiteral("检测到指向旧别名标签的作品关联（work_tag_id=%1 tag_id=%2）；"
                                    "请先把作品关联改派到根标签后再归并")
                         .arg(row.workTagId).arg(row.tagId));
            return false;
        }
    }
    int userVersion = 0;
    int schemaVersion = 254;
    if (!pragmaInt(m_database, QStringLiteral("user_version"), &userVersion, &sqlError)
        || !pragmaInt(m_database, QStringLiteral("schema_version"), &schemaVersion, &sqlError))
    {
        setIssue(errorCode, errorMessage, QStringLiteral("SQL_ERROR"), sqlError);
        return false;
    }
    const QString identity = databaseIdentity(m_database);
    const QJsonObject beforeObject =
        makeSnapshot(tags, types, originalRelations, scopeTagIds, identity, userVersion,
                     schemaVersion);
    const QByteArray beforeBytes = canonicalJson(beforeObject);

    QHash<qint64, QList<RelationRow>> originalSourceRows;
    for (const RelationRow &row : originalRelations) {
        if (sourceIds.contains(row.tagId))
            originalSourceRows[row.tagId].append(row);
    }

    QMap<qint64, RelationRow> relationMap;
    QHash<qint64, QSet<qint64>> worksByTag;
    for (const RelationRow &row : originalRelations) {
        relationMap.insert(row.workTagId, row);
        if (row.workId.has_value())
            worksByTag[row.tagId].insert(*row.workId);
    }
    QHash<qint64, QSet<qint64>> initialTargetWorks;
    for (qint64 targetId : targetIds)
        initialTargetWorks.insert(targetId, worksByTag.value(targetId));

    struct SourceStats final
    {
        qint64 relationRowCount = 0;
        qint64 targetExistingDuplicateRows = 0;
        qint64 crossSourceDuplicateRows = 0;
        qint64 migratedRelationRows = 0;
        QList<qint64> affectedWorkIds;
    };
    QHash<qint64, SourceStats> sourceStats;
    QSet<qint64> affectedWorkSet;
    qint64 totalSourceRelationRows = 0;
    qint64 totalTargetExistingDup = 0;
    qint64 totalCrossDup = 0;
    qint64 totalMigrated = 0;

    for (const TagMergeInput &merge : normalized) {
        SourceStats stats;
        const QList<RelationRow> rows = originalSourceRows.value(merge.sourceId);
        stats.relationRowCount = rows.size();
        totalSourceRelationRows += stats.relationRowCount;
        if (totalSourceRelationRows > maximumAffectedRelations) {
            setIssue(errorCode, errorMessage, QStringLiteral("LIMIT_EXCEEDED"),
                     QStringLiteral("单次最多影响 %1 条作品标签关联").arg(maximumAffectedRelations));
            return false;
        }
        QSet<qint64> &targetSet = worksByTag[merge.targetId];
        const QSet<qint64> initialSet = initialTargetWorks.value(merge.targetId);
        QSet<qint64> sourceAffectedWorks;
        for (const RelationRow &row : rows) {
            const qint64 workKey = row.workId.value_or(0);
            affectedWorkSet.insert(workKey);
            sourceAffectedWorks.insert(workKey);
            if (row.workId.has_value() && targetSet.contains(workKey)) {
                if (initialSet.contains(workKey))
                    ++stats.targetExistingDuplicateRows;
                else
                    ++stats.crossSourceDuplicateRows;
                relationMap.remove(row.workTagId);
            } else {
                RelationRow moved = row;
                moved.tagId = merge.targetId;
                relationMap.insert(row.workTagId, moved);
                if (row.workId.has_value())
                    targetSet.insert(workKey);
                ++stats.migratedRelationRows;
            }
        }
        stats.affectedWorkIds = sourceAffectedWorks.values();
        std::sort(stats.affectedWorkIds.begin(), stats.affectedWorkIds.end());
        sourceStats.insert(merge.sourceId, stats);
        totalTargetExistingDup += stats.targetExistingDuplicateRows;
        totalCrossDup += stats.crossSourceDuplicateRows;
        totalMigrated += stats.migratedRelationRows;
    }

    QMap<qint64, TagRow> afterTags = tags;
    for (const TagMergeInput &merge : normalized) {
        for (auto it = afterTags.begin(); it != afterTags.end(); ++it) {
            TagRow &row = it.value();
            if (row.id == merge.sourceId)
                row.redirectId = merge.targetId;
            else if (row.redirectId.has_value() && *row.redirectId == merge.sourceId)
                row.redirectId = merge.targetId;
        }
    }
    QList<RelationRow> afterRelations = relationMap.values();
    const QJsonObject afterObject =
        makeSnapshot(afterTags, types, afterRelations, scopeTagIds, identity, userVersion,
                     schemaVersion);
    const QByteArray afterBytes = canonicalJson(afterObject);

    QHash<qint64, QList<QString>> aliasLanguageConflicts;
    QHash<qint64, QHash<QString, QStringList>> namesByLanguage;
    for (qint64 targetId : targetIds) {
        for (const TagMergeAliasInfo &alias : aliasesByRoot.value(targetId)) {
            if (alias.language.has_value() && !alias.language->isEmpty())
                namesByLanguage[targetId][*alias.language].append(alias.name);
        }
    }
    for (const TagMergeInput &merge : normalized) {
        const TagRow &source = tags.value(merge.sourceId);
        if (source.language.has_value() && !source.language->isEmpty())
            namesByLanguage[merge.targetId][*source.language].append(source.name);
        for (const TagMergeAliasInfo &alias : aliasesByRoot.value(merge.sourceId)) {
            if (alias.language.has_value() && !alias.language->isEmpty())
                namesByLanguage[merge.targetId][*alias.language].append(alias.name);
        }
    }
    for (auto it = namesByLanguage.cbegin(); it != namesByLanguage.cend(); ++it) {
        for (auto lang = it.value().cbegin(); lang != it.value().cend(); ++lang) {
            if (lang.value().size() > 1) {
                aliasLanguageConflicts[it.key()].append(
                    QStringLiteral("%1：%2").arg(lang.key(), lang.value().join(QStringLiteral(" / "))));
            }
        }
    }

    TagMergePlan result;
    result.merges = normalized;
    result.scopeTagIds = scopeTagIds;
    result.affectedWorkIds = affectedWorkSet.values();
    std::sort(result.affectedWorkIds.begin(), result.affectedWorkIds.end());
    result.databaseIdentity = identity;
    result.beforeSnapshot = beforeBytes;
    result.afterSnapshot = afterBytes;
    result.snapshotHash = sha256Bytes(beforeBytes);
    result.afterSnapshotHash = sha256Bytes(afterBytes);
    result.sourceRelationRows = totalSourceRelationRows;
    result.targetExistingDuplicateRows = totalTargetExistingDup;
    result.crossSourceDuplicateRows = totalCrossDup;
    result.droppedDuplicateRows = totalTargetExistingDup + totalCrossDup;
    result.migratedRelationRows = totalMigrated;
    result.sourcesRedirected = normalized.size();
    qint64 rootCount = 0;
    for (const TagRow &row : tags) {
        if (!row.redirectId.has_value())
            ++rootCount;
    }
    result.rootCountBefore = rootCount;
    result.rootCountAfter = rootCount - normalized.size();
    result.targetRootCount = targetIds.size();
    result.newRootCount = result.rootCountAfter;
    result.affectedWorkIdCount = result.affectedWorkIds.size();

    // Target descriptors (sorted by target tag_id).
    QList<qint64> sortedTargets = targetIds.values();
    std::sort(sortedTargets.begin(), sortedTargets.end());
    for (qint64 targetId : sortedTargets) {
        const TagRow &target = tags.value(targetId);
        TagMergeTargetInfo info;
        info.id = target.id;
        info.name = target.name;
        info.language = target.language;
        info.typeId = target.typeId;
        info.typeName = typeNameFor(types, target.typeId);
        info.color = target.color.value_or(QStringLiteral("#cccccc"));
        info.detail = target.detail;
        info.directAliases = aliasesByRoot.value(targetId);
        for (const TagMergeInput &merge : normalized)
            if (merge.targetId == targetId)
                info.sourceIds.append(merge.sourceId);
        result.targets.append(info);
    }

    // Source descriptors (matching normalized (target_id, source_id) order).
    for (const TagMergeInput &merge : normalized) {
        const TagRow &source = tags.value(merge.sourceId);
        const TagRow &target = tags.value(merge.targetId);
        const SourceStats stats = sourceStats.value(merge.sourceId);
        TagMergeSourceInfo info;
        info.id = source.id;
        info.name = source.name;
        info.language = source.language;
        info.typeId = source.typeId;
        info.typeName = typeNameFor(types, source.typeId);
        info.color = source.color.value_or(QStringLiteral("#cccccc"));
        info.detail = source.detail;
        info.reason = merge.reason;
        info.relation = merge.relation;
        info.directAliases = aliasesByRoot.value(source.id);
        info.aliasCount = info.directAliases.size();
        result.aliasesMigrated += info.aliasCount;
        info.relationRowCount = stats.relationRowCount;
        info.targetExistingDuplicateRows = stats.targetExistingDuplicateRows;
        info.crossSourceDuplicateRows = stats.crossSourceDuplicateRows;
        info.migratedRelationRows = stats.migratedRelationRows;
        info.affectedWorkIds = stats.affectedWorkIds;
        info.affectedWorkIdCount = stats.affectedWorkIds.size();
        info.detailDiff = source.detail.value_or(QString()) != target.detail.value_or(QString());

        const auto addWarning = [&info, &result, sourceId = source.id, targetId = target.id](
            const QString &code, const QString &message) {
            TagMergeWarning warning{code, message, sourceId, targetId};
            info.warnings.append(warning);
            result.warnings.append(warning);
        };
        if (merge.relation != QStringLiteral("equivalent"))
            addWarning(QStringLiteral("ambiguous_relation"),
                       QStringLiteral("模型将关系标为 %1，不是等价证据，需用户明确确认")
                           .arg(merge.relation));
        if (source.typeId != target.typeId)
            addWarning(QStringLiteral("cross_type"),
                       QStringLiteral("源与目标分类不同：%1 → %2")
                           .arg(info.typeName.isEmpty() ? QStringLiteral("未分类") : info.typeName,
                                typeNameFor(types, target.typeId).isEmpty()
                                    ? QStringLiteral("未分类")
                                    : typeNameFor(types, target.typeId)));
        if (!source.typeId.has_value() || !target.typeId.has_value())
            addWarning(QStringLiteral("unclassified"),
                       QStringLiteral("源或目标标签未分类"));
        if (info.detailDiff)
            addWarning(QStringLiteral("detail_diff"),
                       QStringLiteral("源与目标的详细说明不同"));
        for (const QString &conflict : aliasLanguageConflicts.value(target.id)) {
            addWarning(QStringLiteral("alias_language_conflict"),
                       QStringLiteral("目标 %1 合并后别名语言冲突：%2")
                           .arg(target.name, conflict));
        }
        result.sources.append(info);
    }
    result.hasWarnings = !result.warnings.isEmpty();
    result.requiresExplicitConfirmation = true;

    QString commitError;
    if (!readTransaction.commit(&commitError)) {
        setIssue(errorCode, errorMessage, QStringLiteral("SQL_ERROR"), commitError);
        return false;
    }
    *plan = std::move(result);
    return true;
}

bool TagMergeService::executeBatch(const QList<TagMergeInput> &inputs,
                                   const QByteArray &expectedSnapshotHash,
                                   const TagMergeBeforeCommitHook &beforeCommit,
                                   TagMergeExecution *execution, QString *errorCode,
                                   QString *errorMessage) const
{
    if (errorCode != nullptr)
        errorCode->clear();
    if (errorMessage != nullptr)
        errorMessage->clear();
    if (!m_database.isValid() || !m_database.isOpen()) {
        setIssue(errorCode, errorMessage, QStringLiteral("SQL_ERROR"),
                 QStringLiteral("公共数据库尚未打开"));
        return false;
    }
    Transaction transaction(m_database, Transaction::Mode::Immediate);
    if (!transaction.isActive(errorMessage)) {
        const QString detail = transaction.errorString();
        const bool busy = detail.contains(QStringLiteral("locked"), Qt::CaseInsensitive)
            || detail.contains(QStringLiteral("busy"), Qt::CaseInsensitive);
        setIssue(errorCode, errorMessage, busy ? QStringLiteral("SQL_BUSY") : QStringLiteral("SQL_ERROR"),
                 detail);
        return false;
    }

    TagMergePlan fresh;
    if (!buildPlan(inputs, &fresh, errorCode, errorMessage)) {
        transaction.rollback();
        return false;
    }
    if (!expectedSnapshotHash.isEmpty() && fresh.snapshotHash != expectedSnapshotHash) {
        transaction.rollback();
        setIssue(errorCode, errorMessage, QStringLiteral("STALE_PLAN"),
                 QStringLiteral("预览后相关标签或作品关联已变化，请重新预览"));
        return false;
    }
    for (const TagMergeInput &merge : fresh.merges) {
        QString mergeError;
        if (!redirectTagCore(m_database, merge.sourceId, merge.targetId, &mergeError)) {
            transaction.rollback();
            setIssue(errorCode, errorMessage, QStringLiteral("SQL_ERROR"), mergeError);
            return false;
        }
    }

    QJsonObject actualAfter;
    QString snapshotError;
    if (!readSnapshotForTags(m_database, fresh.scopeTagIds, &actualAfter, &snapshotError)) {
        transaction.rollback();
        setIssue(errorCode, errorMessage, QStringLiteral("SQL_ERROR"), snapshotError);
        return false;
    }
    const QByteArray actualAfterBytes = canonicalJson(actualAfter);

    TagMergeExecution result;
    result.plan = fresh;
    result.beforeSnapshot = fresh.beforeSnapshot;
    result.afterSnapshot = actualAfterBytes;
    result.snapshotHash = fresh.snapshotHash;
    result.afterSnapshotHash = sha256Bytes(actualAfterBytes);
    result.plan.afterSnapshot = actualAfterBytes;
    result.plan.afterSnapshotHash = result.afterSnapshotHash;

    if (beforeCommit) {
        QString hookCode;
        QString hookMessage;
        if (!beforeCommit(result, &hookCode, &hookMessage)) {
            transaction.rollback();
            setIssue(errorCode, errorMessage,
                     hookCode.isEmpty() ? QStringLiteral("PREPARE_FAILED") : hookCode,
                     hookMessage.isEmpty() ? QStringLiteral("事务提交前准备失败，已回滚")
                                           : hookMessage);
            return false;
        }
    }
    QString commitError;
    if (!transaction.commit(&commitError)) {
        transaction.rollback();
        setIssue(errorCode, errorMessage, QStringLiteral("COMMIT_FAILED"), commitError);
        return false;
    }
    if (execution != nullptr)
        *execution = std::move(result);
    return true;
}

bool TagMergeService::undo(const TagMergePlan &plan, const TagMergeBeforeCommitHook &prepare,
                           TagMergeExecution *execution, QString *code, QString *message) const
{
    // With no hook this is a read-only preflight. Repeat every check under IMMEDIATE.
    Transaction tx(m_database, prepare ? Transaction::Mode::Immediate : Transaction::Mode::Savepoint);
    setIssue(code, message, QStringLiteral("UNDO_CONFLICT"),
             QStringLiteral("关联、标签、引用或原主键已变化，请核对并先撤销后续操作"));
    if (!tx.isActive(message) || !validateNoExtraTagReferences(m_database, message))
        return false;
    const auto before = QJsonDocument::fromJson(plan.beforeSnapshot).object();
    const auto after = QJsonDocument::fromJson(plan.afterSnapshot).object();
    QJsonObject current;
    if (before == after || plan.scopeTagIds.isEmpty()
        || !readSnapshotForTags(m_database, plan.scopeTagIds, &current, message)
        || current != after || before.value("tag_types") != after.value("tag_types"))
        return false;

    QSqlQuery query(m_database);
    const auto clean = [&] {
        return query.exec(QStringLiteral("PRAGMA foreign_key_check")) && !query.next()
               && !query.lastError().isValid();
    };
    if (!clean())
        return false;
    const auto index = [](const QJsonArray &rows, const QString &key) {
        QMap<qint64, QJsonObject> result;
        for (const auto &value : rows) {
            const auto row = value.toObject();
            result.insert(row.value(key).toString().toLongLong(), row);
        }
        return result;
    };
    auto tags = index(before.value("tags").toArray(), QStringLiteral("tag_id"));
    auto merged = index(after.value("tags").toArray(), QStringLiteral("tag_id"));
    if (tags.keys() != merged.keys() || tags.size() != plan.scopeTagIds.size())
        return false;
    for (auto [id, row] : tags.asKeyValueRange()) {
        auto old = row;
        auto now = merged.value(id);
        auto redirect = old.take("redirect_tag_id");
        now.remove("redirect_tag_id");
        if (id <= 0 || isProtectedTagId(id) || old != now || !plan.scopeTagIds.contains(id))
            return false;
        if (!redirect.isNull()) {
            const auto root = tags.value(redirect.toString().toLongLong());
            if (!root.value("redirect_tag_id").isNull())
                return false;
        }
    }
    auto original = index(before.value("relations").toArray(), QStringLiteral("work_tag_id"));
    auto remaining = index(after.value("relations").toArray(), QStringLiteral("work_tag_id"));
    if (!query.prepare(QStringLiteral("SELECT 1 FROM work_tag_relation WHERE work_tag_id=?")))
        return false;
    for (auto [id, row] : original.asKeyValueRange()) {
        if (!tags.contains(row.value("tag_id").toString().toLongLong()))
            return false;
        if (!remaining.contains(id)) {
            query.bindValue(0, id);
            if (!query.exec() || query.next() || query.lastError().isValid())
                return false;
        }
    }
    if (!prepare)
        return tx.commit(message);

    const auto run = [&](const QString &sql, const QVariantList &args) {
        if (!query.prepare(sql))
            return false;
        for (const auto &arg : args)
            query.addBindValue(arg);
        return query.exec() && query.numRowsAffected() == 1;
    };
    for (auto [id, row] : remaining.asKeyValueRange()) {
        if (!original.contains(id))
            return false;
        if (row != original.value(id)
            && !run(QStringLiteral("DELETE FROM work_tag_relation WHERE work_tag_id=?"), {id}))
            return false;
    }
    // Restore roots before their aliases.
    for (bool root : {true, false}) {
        for (auto [id, row] : tags.asKeyValueRange()) {
            const auto redirect = row.value("redirect_tag_id");
            if (redirect.isNull() == root && row != merged.value(id)
                && !run(QStringLiteral("UPDATE tag SET redirect_tag_id=? WHERE tag_id=?"),
                        {redirect.toVariant(), id}))
                return false;
        }
    }
    for (auto [id, row] : original.asKeyValueRange()) {
        if (row != remaining.value(id)
            && !run(QStringLiteral("INSERT INTO work_tag_relation(work_tag_id,work_id,tag_id) VALUES(?,?,?)"),
                    {id, row.value("work_id").toVariant(), row.value("tag_id").toVariant()}))
            return false;
    }
    if (!clean() || !readSnapshotForTags(m_database, plan.scopeTagIds, &current, message)
        || current != before)
        return false;
    TagMergeExecution result{plan, plan.afterSnapshot, canonicalJson(current),
                             sha256Bytes(plan.afterSnapshot), sha256Bytes(plan.beforeSnapshot)};
    if (!prepare(result, code, message))
        return false;
    DatabaseChanges::record(m_database, TagsChanged);
    if (!tx.commit(message)) {
        if (code)
            *code = QStringLiteral("COMMIT_FAILED");
        return false;
    }
    if (execution)
        *execution = result;
    return true;
}

bool TagMergeService::readSnapshotForTags(QSqlDatabase database, const QList<qint64> &tagIds,
                                          QJsonObject *snapshot, QString *errorMessage)
{
    if (snapshot == nullptr) {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("内部错误：缺少快照输出");
        return false;
    }
    if (!database.isValid() || !database.isOpen()) {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("公共数据库尚未打开");
        return false;
    }
    Transaction readTransaction(database, Transaction::Mode::Savepoint);
    if (!readTransaction.isActive(errorMessage))
        return false;
    QMap<qint64, TagRow> tags;
    QMap<qint64, TagTypeRow> types;
    QString sqlError;
    if (!loadTags(database, &tags, &sqlError) || !loadTagTypes(database, &types, &sqlError)) {
        if (errorMessage != nullptr)
            *errorMessage = sqlError;
        return false;
    }
    QList<qint64> scope = tagIds;
    const QSet<qint64> requested(tagIds.begin(), tagIds.end());
    for (const auto &tag : tags)
        if (tag.redirectId && requested.contains(*tag.redirectId))
            scope.append(tag.id);
    std::sort(scope.begin(), scope.end());
    scope.erase(std::unique(scope.begin(), scope.end()), scope.end());
    QList<RelationRow> relations;
    if (!loadRelationsForTags(database, scope, &relations, &sqlError)) {
        if (errorMessage != nullptr)
            *errorMessage = sqlError;
        return false;
    }
    int userVersion = 0;
    int schemaVersion = 254;
    if (!pragmaInt(database, QStringLiteral("user_version"), &userVersion, &sqlError)
        || !pragmaInt(database, QStringLiteral("schema_version"), &schemaVersion, &sqlError))
    {
        if (errorMessage != nullptr)
            *errorMessage = sqlError;
        return false;
    }
    *snapshot = makeSnapshot(tags, types, relations, scope, databaseIdentity(database), userVersion,
                             schemaVersion);
    QString commitError;
    if (!readTransaction.commit(&commitError)) {
        if (errorMessage != nullptr)
            *errorMessage = commitError;
        return false;
    }
    return true;
}

} // namespace darkeye
