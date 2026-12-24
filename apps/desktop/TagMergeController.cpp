#include "MergeArguments.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/TagQueryRepository.h"
#include <QComboBox>
#include <QFormLayout>
#include "TagMergeController.h"
#include "TagMergeDialog.h"

#include "database/DatabaseMaintenanceService.h"
#include "database/repositories/TagMergeService.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QPointer>
#include <QMessageBox>
#include <QStorageInfo>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSettings>
#include <QUuid>
#include <QVariant>

#include <algorithm>
#include <exception>

#ifdef Q_OS_WIN
#include <aclapi.h>
#include <qt_windows.h>
#include <vector>
#else
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{

#ifdef Q_OS_WIN
bool protectPrivatePath(const QString &path, bool directory, QString *errorMessage)
{
    const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
    const DWORD attributes = GetFileAttributesW(native.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        if (errorMessage)
            *errorMessage = QStringLiteral("路径不存在：%1").arg(path);
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("拒绝使用符号链接或重解析点：%1").arg(path);
        return false;
    }
    if (directory != ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("路径类型不符合预期：%1").arg(path);
        return false;
    }
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法读取当前用户令牌");
        return false;
    }
    DWORD needed = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    std::vector<BYTE> buffer(needed);
    if (needed == 0 || !GetTokenInformation(token, TokenUser, buffer.data(), needed, &needed)) {
        CloseHandle(token);
        if (errorMessage)
            *errorMessage = QStringLiteral("无法读取当前用户 SID");
        return false;
    }
    CloseHandle(token);
    const PSID sid = reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid;
    EXPLICIT_ACCESSW entry{};
    entry.grfAccessPermissions = GENERIC_ALL;
    entry.grfAccessMode = SET_ACCESS;
    entry.grfInheritance = directory ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE) : NO_INHERITANCE;
    entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    entry.Trustee.TrusteeType = TRUSTEE_IS_USER;
    entry.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);
    PACL acl = nullptr;
    if (SetEntriesInAclW(1, &entry, nullptr, &acl) != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法生成仅当前用户 ACL");
        return false;
    }
    const DWORD result = SetNamedSecurityInfoW(
        const_cast<LPWSTR>(native.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
        sid, nullptr, acl, nullptr);
    if (acl != nullptr)
        LocalFree(acl);
    if (result != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法设置当前用户独占权限：%1").arg(path);
        return false;
    }
    return true;
}
#else
bool protectPrivatePath(const QString &path, bool directory, QString *errorMessage)
{
    const QByteArray encoded = QFile::encodeName(path);
    struct stat status{};
    if (::lstat(encoded.constData(), &status) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法检查路径：%1").arg(QString::fromLocal8Bit(::strerror(errno)));
        return false;
    }
    if (S_ISLNK(status.st_mode)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("拒绝使用符号链接：%1").arg(path);
        return false;
    }
    const mode_t wanted = directory ? 0700 : 0600;
    if (::chmod(encoded.constData(), wanted) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法设置权限：%1").arg(QString::fromLocal8Bit(::strerror(errno)));
        return false;
    }
    if (::stat(encoded.constData(), &status) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法验证权限：%1").arg(QString::fromLocal8Bit(::strerror(errno)));
        return false;
    }
    const bool correctType = directory ? S_ISDIR(status.st_mode) : S_ISREG(status.st_mode);
    if (!correctType || (status.st_mode & 0777) != wanted || status.st_uid != geteuid()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("路径权限或所有者不符合仅当前用户要求：%1").arg(path);
        return false;
    }
    return true;
}
#endif

QByteArray hashFile(const QString &path, QString *errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法读取备份文件：%1").arg(file.errorString());
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(1024 * 1024);
        if (chunk.isEmpty() && file.error() != QFile::NoError) {
            if (errorMessage)
                *errorMessage = QStringLiteral("读取备份文件失败：%1").arg(file.errorString());
            return {};
        }
        hash.addData(chunk);
    }
    return hash.result().toHex();
}

QString randomMergeKey(const QString &prefix)
{
    QByteArray raw(16, Qt::Uninitialized);
    auto *generator = QRandomGenerator::system();
    for (int index = 0; index < raw.size(); ++index)
        raw[index] = char(generator->bounded(256));
    return prefix + QString::fromLatin1(raw.toHex());
}

QJsonValue nullableStringValue(const QString &value)
{
    return value.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(value);
}

QJsonValue nullablePlainString(const std::optional<QString> &value)
{
    return value.has_value() ? QJsonValue(*value) : QJsonValue(QJsonValue::Null);
}

QJsonValue nullableOptionalId(const std::optional<qint64> &value)
{
    return value.has_value() ? QJsonValue(QString::number(*value))
                             : QJsonValue(QJsonValue::Null);
}

QJsonArray aliasesToJson(const QList<darkeye::TagMergeAliasInfo> &aliases)
{
    QJsonArray result;
    for (const auto &alias : aliases) {
        result.append(QJsonObject{
            {QStringLiteral("id"), QString::number(alias.id)},
            {QStringLiteral("name"), alias.name},
            {QStringLiteral("name_language"), nullablePlainString(alias.language)},
        });
    }
    return result;
}

QJsonArray warningsToJson(const QList<darkeye::TagMergeWarning> &warnings)
{
    QJsonArray result;
    for (const auto &warning : warnings) {
        QJsonObject object{
            {QStringLiteral("code"), warning.code},
            {QStringLiteral("message"), warning.message},
        };
        if (warning.sourceId > 0)
            object.insert(QStringLiteral("source_id"), QString::number(warning.sourceId));
        if (warning.targetId > 0)
            object.insert(QStringLiteral("target_id"), QString::number(warning.targetId));
        result.append(object);
    }
    return result;
}

QJsonObject mergePlanSummary(const darkeye::TagMergePlan &plan)
{
    return QJsonObject{
        {QStringLiteral("source_count"), plan.sources.size()},
        {QStringLiteral("target_count"), plan.targets.size()},
        {QStringLiteral("source_relation_rows"), plan.sourceRelationRows},
        {QStringLiteral("target_existing_duplicate_rows"), plan.targetExistingDuplicateRows},
        {QStringLiteral("cross_source_duplicate_rows"), plan.crossSourceDuplicateRows},
        {QStringLiteral("dropped_duplicate_rows"), plan.droppedDuplicateRows},
        {QStringLiteral("migrated_relation_rows"), plan.migratedRelationRows},
        {QStringLiteral("aliases_migrated"), plan.aliasesMigrated},
        {QStringLiteral("redirected_sources"), plan.sourcesRedirected},
        {QStringLiteral("affected_work_ids"), plan.affectedWorkIdCount},
        {QStringLiteral("affected_work_id_count"), plan.affectedWorkIdCount},
        {QStringLiteral("new_root_count"), plan.newRootCount},
        {QStringLiteral("root_count_before"), plan.rootCountBefore},
        {QStringLiteral("root_count_after"), plan.rootCountAfter},
        {QStringLiteral("target_root_count"), plan.targetRootCount},
        {QStringLiteral("warning_count"), plan.warnings.size()},
    };
}

QJsonObject mergePlanToJson(const darkeye::TagMergePlan &plan, const QString &planId,
                            const QByteArray &planHash, const QString &expiresAt,
                            const bool includeDetails)
{
    QJsonObject summary = mergePlanSummary(plan);
    QJsonArray groups;
    QHash<qint64, const darkeye::TagMergeSourceInfo *> sourceInfoById;
    for (const auto &source : plan.sources)
        sourceInfoById.insert(source.id, &source);
    for (const auto &target : plan.targets) {
        QJsonObject targetObject{
            {QStringLiteral("id"), QString::number(target.id)},
            {QStringLiteral("name"), target.name},
            {QStringLiteral("name_language"), nullablePlainString(target.language)},
            {QStringLiteral("type_id"), nullableOptionalId(target.typeId)},
            {QStringLiteral("type_name"), target.typeName.isEmpty()
                 ? QJsonValue(QJsonValue::Null) : QJsonValue(target.typeName)},
            {QStringLiteral("color"), target.color},
            {QStringLiteral("aliases"), aliasesToJson(target.directAliases)},
        };
        if (includeDetails)
            targetObject.insert(QStringLiteral("detail"), nullablePlainString(target.detail));
        QJsonArray sourceIds;
        for (qint64 id : target.sourceIds)
            sourceIds.append(QString::number(id));
        QJsonArray sources;
        QJsonArray groupWarnings;
        QSet<qint64> groupWorkIds;
        qint64 groupSourceRows = 0;
        qint64 groupTargetDup = 0;
        qint64 groupCrossDup = 0;
        qint64 groupMigrated = 0;
        qint64 groupAliases = 0;
        for (qint64 sourceId : target.sourceIds) {
            const auto *source = sourceInfoById.value(sourceId, nullptr);
            if (source == nullptr)
                continue;
            QJsonObject sourceObject{
                {QStringLiteral("id"), QString::number(source->id)},
                {QStringLiteral("name"), source->name},
                {QStringLiteral("name_language"), nullablePlainString(source->language)},
                {QStringLiteral("type_id"), nullableOptionalId(source->typeId)},
                {QStringLiteral("type_name"), source->typeName.isEmpty()
                     ? QJsonValue(QJsonValue::Null) : QJsonValue(source->typeName)},
                {QStringLiteral("color"), source->color},
                {QStringLiteral("reason"), source->reason},
                {QStringLiteral("relation"), source->relation},
                {QStringLiteral("detail_diff"), source->detailDiff},
                {QStringLiteral("detail_present"),
                 source->detail.has_value() && !source->detail->isEmpty()},
                {QStringLiteral("aliases"), aliasesToJson(source->directAliases)},
                {QStringLiteral("aliases_migrated"), source->aliasCount},
                {QStringLiteral("source_relation_rows"), source->relationRowCount},
                {QStringLiteral("target_existing_duplicate_rows"),
                 source->targetExistingDuplicateRows},
                {QStringLiteral("cross_source_duplicate_rows"), source->crossSourceDuplicateRows},
                {QStringLiteral("migrated_relation_rows"), source->migratedRelationRows},
                {QStringLiteral("affected_work_ids"), source->affectedWorkIdCount},
                {QStringLiteral("affected_work_id_count"), source->affectedWorkIdCount},
                {QStringLiteral("warnings"), warningsToJson(source->warnings)},
            };
            if (includeDetails)
                sourceObject.insert(QStringLiteral("detail"), nullablePlainString(source->detail));
            sources.append(sourceObject);
            for (qint64 workId : source->affectedWorkIds)
                groupWorkIds.insert(workId);
            groupSourceRows += source->relationRowCount;
            groupTargetDup += source->targetExistingDuplicateRows;
            groupCrossDup += source->crossSourceDuplicateRows;
            groupMigrated += source->migratedRelationRows;
            groupAliases += source->aliasCount;
            for (const auto &warning : source->warnings)
                groupWarnings.append(warningsToJson({warning}).at(0));
        }
        QJsonObject group{
            {QStringLiteral("target"), targetObject},
            {QStringLiteral("source_ids"), sourceIds},
            {QStringLiteral("sources"), sources},
            {QStringLiteral("source_relation_rows"), groupSourceRows},
            {QStringLiteral("target_existing_duplicate_rows"), groupTargetDup},
            {QStringLiteral("cross_source_duplicate_rows"), groupCrossDup},
            {QStringLiteral("migrated_relation_rows"), groupMigrated},
            {QStringLiteral("aliases_migrated"), groupAliases},
            {QStringLiteral("affected_work_ids"), groupWorkIds.size()},
            {QStringLiteral("affected_work_id_count"), groupWorkIds.size()},
            {QStringLiteral("warnings"), groupWarnings},
        };
        groups.append(group);
    }
    QJsonObject result{
        {QStringLiteral("plan_id"), planId},
        {QStringLiteral("plan_hash"), QString::fromLatin1(planHash)},
        {QStringLiteral("expires_at"), expiresAt},
        {QStringLiteral("database_bound"), true},
        {QStringLiteral("requires_explicit_confirmation"), plan.requiresExplicitConfirmation},
        {QStringLiteral("summary"), summary},
        {QStringLiteral("groups"), groups},
        {QStringLiteral("warnings"), warningsToJson(plan.warnings)},
        {QStringLiteral("rejected"), QJsonArray{}},
    };
    for (auto it = summary.begin(); it != summary.end(); ++it)
        result.insert(it.key(), it.value());
    return result;
}

QJsonArray mergesToJson(const QList<darkeye::TagMergeInput> &merges)
{
    QJsonArray array;
    for (const auto &merge : merges) {
        array.append(QJsonObject{
            {QStringLiteral("source_id"), QString::number(merge.sourceId)},
            {QStringLiteral("target_id"), QString::number(merge.targetId)},
            {QStringLiteral("reason"), merge.reason},
            {QStringLiteral("relation"), merge.relation},
        });
    }
    return array;
}

QByteArray computeMergePlanHash(const QList<darkeye::TagMergeInput> &merges,
                                const QByteArray &snapshotHash, const QString &databaseIdentity)
{
    QJsonObject object{
        {QStringLiteral("merges"), mergesToJson(merges)},
        {QStringLiteral("snapshot_hash"), QString::fromLatin1(snapshotHash)},
        {QStringLiteral("database_identity"), databaseIdentity},
    };
    return QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256).toHex();
}

} // namespace

namespace darkeye
{

class TagMergeController::MergePrivate final
{
public:
    static constexpr qint64 defaultPlanTtlMs = 10 * 60 * 1000;
    static constexpr qsizetype maxJournalRecordBytes = 32 * 1024 * 1024;
    static constexpr int maxCachedPlans = 64;
    static constexpr int maxJournalFiles = 200;
    static constexpr int journalRetentionDays = 90;

    struct CachedPlan final
    {
        QString planId;
        QString databaseIdentity;
        QByteArray planHash;
        qint64 expiresAtMs = 0;
        TagMergePlan plan;
        QJsonObject summary;
        QString consumedByOperationId;
        QString undoOf;
    };

    struct OperationRecord final
    {
        QString undoOf;
        qint64 sequence = 0;
        QString fileStamp;
        QString operationId;
        QString requestId;
        QString planId;
        QString planHash;
        QString databaseIdentity;
        QString sessionId;
        QString status;
        QString failureCode;
        QString failureMessage;
        QString backupId;
        QString backupPath;
        QString backupSha256;
        QString createdAt;
        QString updatedAt;
        QJsonObject summary;
        QJsonArray merges;
        QJsonArray scopeTagIds;
        QJsonObject beforeSnapshot;
        QJsonObject afterSnapshot;
    };

    MergePrivate(QSqlDatabase database, settings::Paths paths)
        : database(std::move(database)), paths(std::move(paths))
    {
        bool ok = false;
        const int environmentTtl = qEnvironmentVariableIntValue("DARKEYE_TAG_MERGE_TTL_MS", &ok);
        if (ok)
            planTtlMs = qBound<qint64>(qint64(0), qint64(environmentTtl), qint64(3600000));
        else
            planTtlMs = defaultPlanTtlMs;
        QSettings settings(this->paths.settingsFile(), QSettings::IniFormat);
        for (const auto &id : settings.value("Mcp/LockedTagIds").toStringList()) {
            if (id.toLongLong() <= 0)
                setBlocked(tr("锁定标签配置异常"));
            locked.insert(id.toLongLong());
        }
        if (settings.status() != QSettings::NoError)
            setBlocked(tr("无法读取锁定标签"));
        initialStamp = stamp();
        loadJournal();
    }

    QSet<qint64> locked;
    bool touchesLocked(const QList<qint64> &ids) const
    {
        return std::any_of(ids.begin(), ids.end(), [this](qint64 id) { return locked.contains(id); });
    }

    QString initialStamp;
    qint64 lastSequence = 0;

    QString stamp() const
    {
        const QString identity = TagMergeService::databaseIdentity(database);
        const QString generation = TagMergeService::databaseFileGeneration(database);
        return generation.isEmpty() ? identity
                                    : identity + QStringLiteral("|gen:") + generation;
    }

    bool undone(const QString &id) const
    {
        for (const auto &other : operations)
            if (other.undoOf == id && other.status == "committed")
                return true;
        return false;
    }

    bool canUndo(const OperationRecord &record) const
    {
        if (!record.sequence || record.fileStamp != stamp() || undone(record.operationId))
            return false;
        for (const auto &other : operations) {
            if (other.sequence <= record.sequence || other.status != "committed"
                || !other.undoOf.isEmpty() || undone(other.operationId))
                continue;
            for (const auto &id : other.scopeTagIds)
                if (record.scopeTagIds.contains(id))
                    return false;
        }
        return true;
    }

    QString databasePath() const
    {
        const QString name = database.databaseName();
        if (name.isEmpty() || name == QStringLiteral(":memory:"))
            return name;
        const QFileInfo info(name);
        const QString canonical = info.canonicalFilePath();
        return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
    }

    QString backupDirectory() const
    {
        return backupDirectoryOverride.isEmpty() ? paths.publicBackupDirectory()
                                                 : backupDirectoryOverride;
    }

    QString journalDirectory() const
    {
        return journalDirectoryOverride.isEmpty()
            ? QDir(paths.dataDirectory()).filePath(QStringLiteral("mcp/tag-merge-operations"))
            : journalDirectoryOverride;
    }

    void setBlocked(const QString &reason)
    {
        writeBlocked = true;
        blockReason = reason;
    }

    void clearBlocked()
    {
        writeBlocked = false;
        blockReason.clear();
    }

    static QJsonObject planSummaryObject(const TagMergePlan &plan, bool includeDetails)
    {
        return mergePlanToJson(plan, QString(), QByteArray(), QString(), includeDetails);
    }

    QJsonObject operationResult(const OperationRecord &record, bool includeMerges = false) const
    {
        QJsonObject result{
            {QStringLiteral("operation_id"), record.operationId},
            {QStringLiteral("request_id"), record.requestId},
            {QStringLiteral("plan_id"), record.planId},
            {QStringLiteral("plan_hash"), record.planHash},
            {QStringLiteral("status"), record.status},
            {QStringLiteral("committed"), record.status == QStringLiteral("committed")},
            {QStringLiteral("pending"), record.status == QStringLiteral("pending")},
            {QStringLiteral("database_committed"), record.status == QStringLiteral("committed")},
            {QStringLiteral("requires_review"), record.status == QStringLiteral("unknown")},
            {QStringLiteral("failure_code"), nullableStringValue(record.failureCode)},
            {"undo_of", record.undoOf}, {"undone", undone(record.operationId)},
            {QStringLiteral("backup_id"), nullableStringValue(record.backupId)},
            {QStringLiteral("created_at"), record.createdAt},
            {QStringLiteral("updated_at"), record.updatedAt},
            {QStringLiteral("summary"), record.summary},
        };
        for (auto it = record.summary.begin(); it != record.summary.end(); ++it)
            result.insert(it.key(), it.value());
        if (record.status == QStringLiteral("pending")) {
            result.insert(QStringLiteral("next_step"),
                          QStringLiteral("等待用户在 DarkEye GUI 中核对并明确批准或取消；"
                                         "可稍后在「归并历史与撤销」查看最终状态"));
        } else if (record.status == QStringLiteral("unknown")) {
            result.insert(QStringLiteral("next_step"),
                          QStringLiteral("状态未知，请人工核对本地操作日志与备份；禁止重复执行写入"));
        }
        if (includeMerges)
            result.insert(QStringLiteral("merges"), record.merges);
        return result;
    }

    OperationRecord *findByRequestId(const QString &requestId)
    {
        for (auto it = operations.begin(); it != operations.end(); ++it)
            if (it.value().requestId == requestId)
                return &it.value();
        return nullptr;
    }

    OperationRecord *findByPlanId(const QString &planId)
    {
        for (auto it = operations.begin(); it != operations.end(); ++it)
            if (it.value().planId == planId)
                return &it.value();
        return nullptr;
    }

    void pruneExpiredPlans(qint64 nowMs)
    {
        while (plans.size() >= maxCachedPlans) {
            auto oldest = plans.begin();
            for (auto it = plans.begin(); it != plans.end(); ++it)
                if (it.value().expiresAtMs < oldest.value().expiresAtMs)
                    oldest = it;
            if (oldest == plans.end())
                break;
            plans.erase(oldest);
        }
        for (auto it = plans.begin(); it != plans.end();) {
            if (it.value().expiresAtMs < nowMs && it.value().consumedByOperationId.isEmpty())
                it = plans.erase(it);
            else
                ++it;
        }
    }

    QJsonDocument operationDocument(const OperationRecord &record) const
    {
        QJsonObject object{
            {"version", 2}, {"undo_of", record.undoOf}, {"sequence", record.sequence},
            {"file_stamp", record.fileStamp},
            {QStringLiteral("operation_id"), record.operationId},
            {QStringLiteral("request_id"), record.requestId},
            {QStringLiteral("plan_id"), record.planId},
            {QStringLiteral("plan_hash"), record.planHash},
            {QStringLiteral("database_identity"), record.databaseIdentity},
            {QStringLiteral("session_id"), record.sessionId},
            {QStringLiteral("status"), record.status},
            {QStringLiteral("failure_code"), record.failureCode},
            {QStringLiteral("failure_message"), record.failureMessage},
            {QStringLiteral("backup_id"), record.backupId},
            {QStringLiteral("backup_path"), record.backupPath},
            {QStringLiteral("backup_sha256"), record.backupSha256},
            {QStringLiteral("created_at"), record.createdAt},
            {QStringLiteral("updated_at"), record.updatedAt},
            {QStringLiteral("summary"), record.summary},
            {QStringLiteral("merges"), record.merges},
            {QStringLiteral("scope_tag_ids"), record.scopeTagIds},
            {QStringLiteral("before_snapshot"), record.beforeSnapshot},
            {QStringLiteral("after_snapshot"), record.afterSnapshot},
        };
        object.insert("sha256", checksum(object));
        return QJsonDocument(object);
    }

    static QString checksum(const QJsonObject &object)
    {
        return QString::fromLatin1(QCryptographicHash::hash(
            QJsonDocument(object).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
    }

    bool ensureJournalDirectory(QString *errorMessage) const
    {
        const QString dir = journalDirectory();
        const QFileInfo info(dir);
        if (info.exists() && (info.isSymLink() || !info.isDir())) {
            if (errorMessage)
                *errorMessage = QStringLiteral("操作日志路径不是安全目录：%1").arg(dir);
            return false;
        }
        if (!QDir().mkpath(dir)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("无法创建操作日志目录：%1").arg(dir);
            return false;
        }
        return protectPrivatePath(dir, true, errorMessage);
    }

    bool writeOperationFile(const OperationRecord &record, QString *errorMessage) const
    {
        if (record.operationId.isEmpty()
            || record.operationId.contains(u'/') || record.operationId.contains(u'\\')
            || record.operationId.contains(QStringLiteral("..")))
        {
            if (errorMessage)
                *errorMessage = QStringLiteral("操作 ID 无效");
            return false;
        }
        if (!ensureJournalDirectory(errorMessage))
            return false;
        const QByteArray bytes = operationDocument(record).toJson(QJsonDocument::Compact);
        const QStorageInfo disk(journalDirectory());
        if (!disk.isReady() || disk.bytesAvailable() < bytes.size() + maxJournalRecordBytes
            || bytes.isEmpty() || bytes.size() > maxJournalRecordBytes) {
            if (errorMessage)
                *errorMessage = QStringLiteral("操作日志空间不足、记录超过大小上限或为空");
            return false;
        }
        const QString path = QDir(journalDirectory()).filePath(record.operationId + QStringLiteral(".json"));
        if (QFileInfo(path).isSymLink()) {
            if (errorMessage)
                *errorMessage = QStringLiteral("操作日志文件是符号链接，拒绝写入：%1").arg(path);
            return false;
        }
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("无法写入操作日志：%1").arg(file.errorString());
            return false;
        }
        if (file.write(bytes) != bytes.size()) {
            if (errorMessage)
                *errorMessage = QStringLiteral("写入操作日志失败：%1").arg(file.errorString());
            file.cancelWriting();
            return false;
        }
        if (!file.commit()) {
            if (errorMessage)
                *errorMessage = QStringLiteral("提交操作日志失败：%1").arg(file.errorString());
            return false;
        }
        QString protectionError;
        if (!protectPrivatePath(path, false, &protectionError)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("无法保护操作日志文件：%1").arg(protectionError);
            return false;
        }
        return true;
    }

    bool persistRecord(OperationRecord *record, QString *errorMessage)
    {
        QString writeError;
        if (!writeOperationFile(*record, &writeError)) {
            if (errorMessage)
                *errorMessage = writeError;
            return false;
        }
        operations.insert(record->operationId, *record);
        pruneOldJournalFiles();
        return true;
    }

    void pruneOldJournalFiles()
    {
        QDir dir(journalDirectory());
        if (!dir.exists())
            return;
        QFileInfoList entries = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time);
        QStringList kept;
        const QDateTime cutoff = QDateTime::currentDateTimeUtc().addDays(-journalRetentionDays);
        for (const QFileInfo &info : entries) {
            const QString path = info.absoluteFilePath();
            const QString operationId = info.completeBaseName();
            auto it = operations.constFind(operationId);
            const bool active = it == operations.cend() || (it->status != "rejected" && it->status != "rolled_back");
            bool remove = false;
            if (!active) {
                if (kept.size() >= maxJournalFiles && info.lastModified().toUTC() < cutoff)
                    remove = true;
            }
            if (remove) {
                if (!info.isSymLink())
                    QFile::remove(path);
                if (it != operations.cend())
                    operations.erase(it);
            } else {
                kept.append(path);
            }
        }
    }

    static bool parseOperationObject(const QJsonObject &object, OperationRecord *record)
    {
        if (object.value("version").toInt() == 2) {
            auto payload = object;
            const auto digest = payload.take("sha256").toString();
            if (checksum(payload) != digest)
                return false;
            record->undoOf = object.value("undo_of").toString();
            record->sequence = object.value("sequence").toInteger();
            record->fileStamp = object.value("file_stamp").toString();
        } else if (object.value("version").toInt() != 1)
            return false;
        const auto requiredString = [&object](const QString &key) {
            const QJsonValue value = object.value(key);
            return value.isString() && !value.toString().isEmpty() ? value.toString() : QString();
        };
        record->operationId = requiredString(QStringLiteral("operation_id"));
        record->requestId = requiredString(QStringLiteral("request_id"));
        record->planId = requiredString(QStringLiteral("plan_id"));
        record->planHash = requiredString(QStringLiteral("plan_hash"));
        record->databaseIdentity = requiredString(QStringLiteral("database_identity"));
        record->sessionId = object.value(QStringLiteral("session_id")).toString();
        record->status = requiredString(QStringLiteral("status"));
        record->failureCode = object.value(QStringLiteral("failure_code")).toString();
        record->failureMessage = object.value(QStringLiteral("failure_message")).toString();
        record->backupId = object.value(QStringLiteral("backup_id")).toString();
        record->backupPath = object.value(QStringLiteral("backup_path")).toString();
        record->backupSha256 = object.value(QStringLiteral("backup_sha256")).toString();
        record->createdAt = object.value(QStringLiteral("created_at")).toString();
        record->updatedAt = object.value(QStringLiteral("updated_at")).toString();
        if (record->operationId.isEmpty() || record->requestId.isEmpty()
            || record->planId.isEmpty() || record->status.isEmpty()
            || record->databaseIdentity.isEmpty())
            return false;
        if (!object.value(QStringLiteral("summary")).isObject()
            || !object.value(QStringLiteral("merges")).isArray()
            || !object.value(QStringLiteral("scope_tag_ids")).isArray())
            return false;
        record->summary = object.value(QStringLiteral("summary")).toObject();
        record->merges = object.value(QStringLiteral("merges")).toArray();
        record->scopeTagIds = object.value(QStringLiteral("scope_tag_ids")).toArray();
        for (const QJsonValue &value : record->scopeTagIds) {
            bool ok = false;
            const qint64 id = value.toString().toLongLong(&ok);
            if (!value.isString() || !ok || id <= 0)
                return false;
        }
        const QJsonValue before = object.value(QStringLiteral("before_snapshot"));
        const QJsonValue after = object.value(QStringLiteral("after_snapshot"));
        if (before.isObject())
            record->beforeSnapshot = before.toObject();
        if (after.isObject())
            record->afterSnapshot = after.toObject();
        return true;
    }

    QList<qint64> scopeIds(const OperationRecord &record) const
    {
        QList<qint64> ids;
        for (const QJsonValue &value : record.scopeTagIds) {
            bool ok = false;
            const qint64 id = value.toString().toLongLong(&ok);
            if (ok && id > 0)
                ids.append(id);
        }
        return ids;
    }

    void verifyPreparedRecord(OperationRecord &record)
    {
        const auto markUnknown = [this, &record](const QString &reason) {
            record.status = QStringLiteral("unknown");
            record.failureCode = QStringLiteral("RECOVERY_MISMATCH");
            record.failureMessage = reason;
            record.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            setBlocked(QStringLiteral("标签归并操作 %1 状态未知：%2；已阻止继续写入，请人工核对")
                           .arg(record.operationId, reason));
        };
        const QString currentIdentity = TagMergeService::databaseIdentity(database);
        if (record.beforeSnapshot.isEmpty() || record.afterSnapshot.isEmpty()
            || record.scopeTagIds.isEmpty())
        {
            markUnknown(QStringLiteral("预写日志缺少完整的操作前后快照"));
            return;
        }
        if (record.databaseIdentity != currentIdentity) {
            markUnknown(QStringLiteral("预写日志绑定的数据库身份与当前数据库不一致"));
            return;
        }
        QJsonObject currentSnapshot;
        QString snapshotError;
        if (!TagMergeService::readSnapshotForTags(database, scopeIds(record), &currentSnapshot,
                                                 &snapshotError))
        {
            markUnknown(QStringLiteral("无法读取当前数据库快照：%1").arg(snapshotError));
            return;
        }
        const bool matchesBefore = currentSnapshot == record.beforeSnapshot;
        const bool matchesAfter = currentSnapshot == record.afterSnapshot;
        const QString previousFailure = record.failureMessage;
        if (matchesBefore && !matchesAfter) {
            record.status = QStringLiteral("rolled_back");
            record.failureCode = QStringLiteral("RECOVERED_ROLLBACK");
            record.failureMessage =
                QStringLiteral("重启核对确认未提交事务已回滚，数据库保持操作前状态");
        } else if (matchesAfter && !matchesBefore) {
            record.status = QStringLiteral("committed");
            record.failureCode.clear();
            record.failureMessage = QStringLiteral("重启核对确认数据库已完成该批次提交");
        } else if (matchesBefore && matchesAfter) {
            record.status = QStringLiteral("unknown");
            record.failureCode = QStringLiteral("RECOVERY_AMBIGUOUS");
            record.failureMessage = QStringLiteral("操作前后快照一致，无法确定是否已提交");
            setBlocked(QStringLiteral("标签归并操作 %1 状态无法确定，已阻止继续写入")
                           .arg(record.operationId));
        } else {
            markUnknown(QStringLiteral("当前数据既不匹配操作前也不匹配操作后快照"));
            return;
        }
        Q_UNUSED(previousFailure);
        record.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    }

    void verifyPendingRecord(OperationRecord &record)
    {
        const auto markUnknown = [this, &record](const QString &reason) {
            record.status = QStringLiteral("unknown");
            record.failureCode = QStringLiteral("RECOVERY_MISMATCH");
            record.failureMessage = reason;
            record.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            setBlocked(QStringLiteral("标签归并待确认操作 %1 状态未知：%2；已阻止继续写入，请人工核对")
                           .arg(record.operationId, reason));
        };
        const QString currentIdentity = TagMergeService::databaseIdentity(database);
        if (record.beforeSnapshot.isEmpty() || record.afterSnapshot.isEmpty()
            || record.scopeTagIds.isEmpty())
        {
            markUnknown(QStringLiteral("待确认日志缺少完整的操作前后快照"));
            return;
        }
        if (record.databaseIdentity != currentIdentity) {
            markUnknown(QStringLiteral("待确认日志绑定的数据库身份或文件代次与当前数据库不一致"));
            return;
        }
        QJsonObject currentSnapshot;
        QString snapshotError;
        if (!TagMergeService::readSnapshotForTags(database, scopeIds(record), &currentSnapshot,
                                                 &snapshotError))
        {
            markUnknown(QStringLiteral("无法读取当前数据库快照：%1").arg(snapshotError));
            return;
        }
        const bool matchesBefore = currentSnapshot == record.beforeSnapshot;
        const bool matchesAfter = currentSnapshot == record.afterSnapshot;
        if (matchesBefore && !matchesAfter) {
            record.status = QStringLiteral("rejected");
            record.failureCode = QStringLiteral("RECOVERED_PENDING");
            record.failureMessage =
                QStringLiteral("重启核对确认待确认申请未执行写入，数据库保持操作前状态");
        } else if (matchesAfter && !matchesBefore) {
            record.status = QStringLiteral("committed");
            record.failureCode.clear();
            record.failureMessage = QStringLiteral("重启核对确认数据库已完成该批次提交");
        } else if (matchesBefore && matchesAfter) {
            record.status = QStringLiteral("unknown");
            record.failureCode = QStringLiteral("RECOVERY_AMBIGUOUS");
            record.failureMessage = QStringLiteral("操作前后快照一致，无法确定是否已提交");
            setBlocked(QStringLiteral("标签归并待确认操作 %1 状态无法确定，已阻止继续写入")
                           .arg(record.operationId));
        } else {
            markUnknown(QStringLiteral("当前数据既不匹配操作前也不匹配操作后快照"));
            return;
        }
        record.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    }

    void loadJournal()
    {
        const QString dir = journalDirectory();
        const QFileInfo dirInfo(dir);
        if (!dirInfo.exists())
            return;
        if (dirInfo.isSymLink() || !dirInfo.isDir()) {
            setBlocked(QStringLiteral("标签归并操作日志目录异常：%1").arg(dir));
            return;
        }
        QString protectionError;
        if (!protectPrivatePath(dir, true, &protectionError)) {
            setBlocked(QStringLiteral("无法保护标签归并操作日志目录：%1").arg(protectionError));
            return;
        }
        const QFileInfoList files =
            QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
        for (const QFileInfo &info : files) {
            const QString path = info.absoluteFilePath();
            if (info.isSymLink() || info.size() <= 0 || info.size() > maxJournalRecordBytes
                || !protectPrivatePath(path, false, &protectionError)) {
                setBlocked(QStringLiteral("标签归并操作日志文件异常：%1").arg(info.fileName()));
                continue;
            }
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                setBlocked(QStringLiteral("无法读取标签归并操作日志：%1").arg(info.fileName()));
                continue;
            }
            const QByteArray bytes = file.readAll();
            file.close();
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
            OperationRecord record;
            if (parseError.error != QJsonParseError::NoError || !document.isObject()
                || !parseOperationObject(document.object(), &record))
            {
                setBlocked(QStringLiteral("标签归并操作日志记录破损：%1").arg(info.fileName()));
                continue;
            }
            lastSequence = qMax(lastSequence, record.sequence);
            if (!QStringList{"pending","prepared","committed","rejected","rolled_back","unknown"}.contains(record.status)
                || info.completeBaseName() != record.operationId || findByRequestId(record.requestId)
                || operations.contains(record.operationId)) {
                setBlocked(QStringLiteral("标签归并操作日志存在重复 ID：%1")
                               .arg(record.operationId));
                continue;
            }
            if (!record.fileStamp.isEmpty() && record.fileStamp != initialStamp) {
                record.status = QStringLiteral("unknown");
                record.failureCode = QStringLiteral("DATABASE_GENERATION_MISMATCH");
                record.failureMessage =
                    QStringLiteral("日志绑定的数据库文件代次与当前同路径库不一致，不能确认其对本库有效");
                record.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
                operations.insert(record.operationId, record);
                setBlocked(QStringLiteral("标签归并操作日志 %1 绑定的数据库文件代次与当前同路径库不一致，"
                                          "已阻止继续写入，请人工核对日志与备份")
                               .arg(record.operationId));
                continue;
            }
            operations.insert(record.operationId, record);
            if (record.status == QStringLiteral("unknown")) {
                setBlocked(QStringLiteral("存在状态为 unknown 的历史标签归并操作 %1，需人工核对")
                               .arg(record.operationId));
            }
        }
        // Verify prepared records after all logs are loaded so corruption anywhere
        // still leaves a deterministic unknown/blocked state.
        const QStringList ids = operations.keys();
        for (const QString &id : ids) {
            auto it = operations.find(id);
            if (it == operations.end()
                || (it->status != QStringLiteral("prepared")
                    && it->status != QStringLiteral("pending")))
                continue;
            OperationRecord record = it.value();
            if (record.status == QStringLiteral("pending"))
                verifyPendingRecord(record);
            else
                verifyPreparedRecord(record);
            it.value() = record;
            QString writeError;
            if (!writeOperationFile(record, &writeError)) {
                setBlocked(writeError);
                qWarning().noquote() << QStringLiteral("tag merge journal reconciliation write failed:")
                                            << writeError;
            }
        }
    }

    MergeDecision requestConfirmation(const QJsonObject &displaySummary)
    {
        if (confirmationHandler)
            return confirmationHandler(displaySummary);
        if (confirmationParent && displaySummary.contains("undo_of")) {
            QMessageBox box(QMessageBox::Warning, tr("撤销整批标签归并"),
                tr("将按原主键恢复以下归并前的标签、别名和作品关联。确认撤销？"),
                QMessageBox::Yes | QMessageBox::Cancel, confirmationParent);
            box.setOption(QMessageBox::Option::DontUseNativeDialog);
            box.setDefaultButton(QMessageBox::Cancel);
            const auto summary = displaySummary.value("summary").toObject();
            box.setInformativeText(tr("当前库 %1\n原批次 %2\n恢复 %3 个根标签、%4 个别名及 %5 条源关联。请展开详情核对。")
                .arg(databasePath(), displaySummary.value("undo_of").toString())
                .arg(summary.value("source_count").toInteger())
                .arg(summary.value("aliases_migrated").toInteger())
                .arg(summary.value("source_relation_rows").toInteger()));
            box.setDetailedText(QString::fromUtf8(QJsonDocument(displaySummary).toJson()));
            box.setTextFormat(Qt::PlainText);
            return box.exec() == QMessageBox::Yes ? MergeDecision::Approved : MergeDecision::Cancelled;
        }
        if (confirmationParent) {
            TagMergeDialog dialog(displaySummary, confirmationParent);
            const int result = dialog.exec();
            if (result == QDialog::Accepted && dialog.userConfirmed())
                return MergeDecision::Approved;
            return MergeDecision::Cancelled;
        }
        return MergeDecision::Denied;
    }

    bool createVerifiedBackup(QString *backupPathOut, QString *backupIdOut, QString *backupShaOut,
                              QString *errorMessage) const
    {
        QString userVersion;
        if (!TagMergeService::readUserVersion(database, userVersion, errorMessage))
            return false;
        const QString directory = backupDirectory();
        const QFileInfo directoryInfo(directory);
        if (directoryInfo.exists() && (directoryInfo.isSymLink() || !directoryInfo.isDir())) {
            if (errorMessage)
                *errorMessage = QStringLiteral("公共数据库备份目录异常：%1").arg(directory);
            return false;
        }
        const DatabaseMaintenanceResult result = DatabaseMaintenanceService::createBackup(
            database, directory, QStringLiteral("darkeye-public-tag-merge"));
        if (!result.succeeded) {
            if (errorMessage)
                *errorMessage = result.message;
            return false;
        }
        QString verificationError;
        const QByteArray hash = hashFile(result.outputPath, &verificationError);
        if (hash.isEmpty()) {
            if (errorMessage)
                *errorMessage = verificationError;
            return false;
        }
        if (!TagMergeService::verifyBackupFile(result.outputPath, userVersion, &verificationError)) {
            if (errorMessage)
                *errorMessage = verificationError;
            return false;
        }
        if (backupPathOut)
            *backupPathOut = result.outputPath;
        if (backupIdOut)
            *backupIdOut = QFileInfo(result.outputPath).fileName();
        if (backupShaOut)
            *backupShaOut = QString::fromLatin1(hash);
        return true;
    }

    QJsonObject previewResult(const TagMergePlan &plan, const CachedPlan &cached,
                              bool includeDetails)
    {
        QJsonObject result = mergePlanToJson(
            plan, cached.planId, cached.planHash,
            QDateTime::fromMSecsSinceEpoch(cached.expiresAtMs).toUTC().toString(Qt::ISODateWithMs),
            includeDetails);
        result.insert(QStringLiteral("database_bound"), true);
        return result;
    }

    QSqlDatabase database;
    settings::Paths paths;
    qint64 planTtlMs = defaultPlanTtlMs;
    QString backupDirectoryOverride;
    QString journalDirectoryOverride;
    MergeConfirmationHandler confirmationHandler;
    QPointer<QWidget> confirmationParent;
    bool writeBlocked = false;
    QString blockReason;
    bool applyInProgress = false;
    bool failPostCommitJournalOnce = false;
    QHash<QString, CachedPlan> plans;
    QHash<QString, OperationRecord> operations;
};

TagMergeController::TagMergeController(QSqlDatabase database, settings::Paths paths, QObject *parent)
    : QObject(parent), m_database(database)
{
    m_merge = std::make_unique<MergePrivate>(database, std::move(paths));
}

TagMergeController::~TagMergeController() = default;

MergeResult TagMergeController::reviewProposal(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return MergeResult::failure("INVALID_PATH", file.errorString());
    const auto bytes = file.read(merge::maxProposalBytes + 1024);
    const auto request = merge::proposalId(bytes);
    if (!file.atEnd() || file.error() != QFileDevice::NoError
        || QFileInfo(path).fileName() != request + ".json")
        return MergeResult::failure("INVALID_PARAMS", tr("方案文件不完整或已修改，请重新提交"));

    const auto proposal = QJsonDocument::fromJson(bytes).object();
    if (proposal["generation"].toString() != TagMergeService::databaseFileGeneration(m_database))
        return MergeResult::failure("WRONG_DATABASE", tr("方案与当前数据库文件不匹配"));
    if (auto *existing = m_merge->findByRequestId(request))
        return execute(MergeAction::Apply, {{"plan_id", existing->planId}, {"request_id", request}});

    const auto preview = execute(MergeAction::Preview, proposal["arguments"].toObject());
    if (!preview.ok)
        return preview;
    const auto id = preview.result["plan_id"].toString();
    const auto cached = m_merge->plans.constFind(id);
    if (cached == m_merge->plans.cend()
        || QString::fromLatin1(cached->plan.snapshotHash.toHex()) != proposal["snapshot"].toString()) {
        m_merge->plans.remove(id);
        return MergeResult::failure("CONFLICT", tr("方案涉及的数据已变化，请重新提交"));
    }
    return execute(MergeAction::Apply, {{"plan_id", id}, {"request_id", request}});
}

void TagMergeController::showMerge()
{
    QDialog dialog(m_merge->confirmationParent);
    dialog.setWindowTitle(tr("标签归并"));
    auto *layout = new QFormLayout(&dialog);
    QString error;
    const auto tags = ReferenceRepository(m_database).listTags(&error);
    if (!error.isEmpty() || m_merge->writeBlocked) {
        QMessageBox::warning(&dialog, tr("无法归并"), error.isEmpty() ? m_merge->blockReason : error);
        return;
    }
    auto *importPlan = new QPushButton(tr("打开 CLI 归并方案…"), &dialog);
    importPlan->setObjectName("MergeImport");
    layout->addRow(importPlan);
    connect(importPlan, &QPushButton::clicked, &dialog, [&] {
        const auto file = QFileDialog::getOpenFileName(
            &dialog, tr("选择归并方案"), merge::proposalDirectory(m_merge->paths.dataDirectory()),
            tr("归并方案 (cli-*.json)"));
        if (file.isEmpty())
            return;
        const auto result = reviewProposal(file);
        if (result.ok && result.result["status"] == "committed")
            dialog.accept();
        else if (result.errorCode != "CANCELLED")
            QMessageBox::warning(&dialog, tr("归并未完成"),
                result.ok ? tr("请核对归并记录") : result.errorMessage);
    });
    auto *source = new QComboBox(&dialog);
    auto *target = new QComboBox(&dialog);
    source->setObjectName("MergeSource");
    target->setObjectName("MergeTarget");
    for (const auto &tag : tags) {
        if (isProtectedTagId(tag.id) || m_merge->locked.contains(tag.id))
            continue;
        for (auto *box : {source, target})
            box->addItem(tr("%1 (#%2)").arg(tag.name).arg(tag.id), QString::number(tag.id));
    }
    layout->addRow(tr("转为别名的标签"), source);
    layout->addRow(tr("保留的标签"), target);
    target->setCurrentIndex(-1);
    auto *preview = new QPushButton(tr("预览归并"), &dialog);
    preview->setObjectName("MergePreview");
    const auto updatePreview = [=] {
        preview->setEnabled(source->currentIndex() >= 0 && target->currentIndex() >= 0
                            && source->currentData() != target->currentData());
    };
    connect(source, &QComboBox::currentIndexChanged, &dialog, updatePreview);
    connect(target, &QComboBox::currentIndexChanged, &dialog, updatePreview);
    updatePreview();
    layout->addRow(preview);
    connect(preview, &QPushButton::clicked, &dialog, [&] {
        QJsonObject entry{{"source_ids", QJsonArray{source->currentData().toString()}},
                          {"target_id", target->currentData().toString()}};
        auto result = execute(MergeAction::Preview, {{"merges", QJsonArray{entry}}});
        if (result.ok)
            result = execute(MergeAction::Apply,
                {{"plan_id", result.result["plan_id"]}, {"request_id", randomMergeKey("gui-")}});
        if (result.ok && result.result["status"] == "committed")
            dialog.accept();
        else if (result.errorCode != "CANCELLED")
            QMessageBox::warning(&dialog, tr("归并未完成"),
                result.ok ? tr("请核对归并记录") : result.errorMessage);
    });
    dialog.exec();
}

void TagMergeController::showMergeHistory()
{
    QDialog dialog(m_merge->confirmationParent);
    dialog.setWindowTitle(tr("标签归并记录 · 本地审计"));
    dialog.resize(800, 600);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    auto *detail = new QPlainTextEdit(&dialog);
    detail->setReadOnly(true);
    auto *undo = new QPushButton(tr("预览并撤销选中批次"), &dialog);
    undo->setObjectName("MergeUndo");
    undo->setEnabled(false);
    layout->addWidget(list);
    layout->addWidget(detail, 2);
    layout->addWidget(undo);
    for (const auto &value : localTagMergeHistory()) {
        const auto row = value.toObject();
        auto *item = new QListWidgetItem(
            QStringLiteral("%1  %2  %3  %4").arg(row["created_at"].toString(),
                row["undo_of"].toString().isEmpty() ? tr("归并") : tr("撤销"),
                row["undone"].toBool() ? tr("已撤销") : row["status"].toString(),
                row["operation_id"].toString()), list);
        item->setData(Qt::UserRole, row["operation_id"].toString());
    }
    connect(list, &QListWidget::currentTextChanged, &dialog, [&] {
        if (!list->currentItem())
            return;
        const auto record = m_merge->operations.value(list->currentItem()->data(Qt::UserRole).toString());
        detail->setPlainText(QString::fromUtf8(m_merge->operationDocument(record).toJson()));
        undo->setEnabled(!m_merge->writeBlocked
                         && record.status == "committed" && record.undoOf.isEmpty()
                         && m_merge->canUndo(record));
    });
    connect(undo, &QPushButton::clicked, &dialog, [&] {
        auto result = execute(MergeAction::UndoPreview,
            {{"operation_id", list->currentItem()->data(Qt::UserRole).toString()}});
        if (result.ok)
            result = execute(MergeAction::UndoApply, {{"undo_plan_id", result.result["undo_plan_id"]},
                                  {"request_id", randomMergeKey("gui-")}});
        if (!result.ok || result.result["status"] != "committed")
            QMessageBox::warning(&dialog, tr("请核对操作状态"),
                                 result.ok ? tr("结果未知，请核对日志") : result.errorMessage);
        else
            dialog.accept();
    });
    list->setCurrentRow(0);
    dialog.exec();
}

void TagMergeController::setMergeConfirmationHandler(MergeConfirmationHandler handler)
{
    if (m_merge)
        m_merge->confirmationHandler = std::move(handler);
}

void TagMergeController::setConfirmationParent(QWidget *parent)
{
    if (m_merge)
        m_merge->confirmationParent = parent;
}

void TagMergeController::setTagMergePlanTtlMs(qint64 ttlMs)
{
    if (m_merge)
        m_merge->planTtlMs = qBound<qint64>(qint64(0), ttlMs, qint64(3600000));
}

void TagMergeController::setBackupDirectoryOverride(const QString &directory)
{
    if (m_merge)
        m_merge->backupDirectoryOverride = directory;
}

void TagMergeController::setJournalDirectoryOverride(const QString &directory)
{
    if (m_merge) {
        m_merge->journalDirectoryOverride = directory;
        m_merge->operations.clear();
        m_merge->clearBlocked();
        m_merge->loadJournal();
    }
}

void TagMergeController::setJournalPostCommitFailureForTesting(bool enabled)
{
    if (m_merge)
        m_merge->failPostCommitJournalOnce = enabled;
}

bool TagMergeController::tagMergeWriteBlocked() const
{
    return m_merge && m_merge->writeBlocked;
}

QString TagMergeController::tagMergeBlockReason() const
{
    return m_merge ? m_merge->blockReason : QString();
}

QJsonArray TagMergeController::localTagMergeHistory() const
{
    return mergeHistory(true);
}

QJsonArray TagMergeController::mergeHistory(bool local) const
{
    QJsonArray result;
    if (!m_merge)
        return result;
    auto records = m_merge->operations.values();
    std::sort(records.begin(), records.end(), [](const auto &left, const auto &right) {
        return left.sequence == right.sequence ? left.createdAt > right.createdAt
                                               : left.sequence > right.sequence;
    });
    const auto identity = TagMergeService::databaseIdentity(m_database);
    for (const auto &record : records) {
        if (record.databaseIdentity != identity)
            continue;
        QJsonObject item = m_merge->operationResult(record);
        if (local)
            item.insert(QStringLiteral("backup_path"), record.backupPath);
        result.append(item);
        if (!local && result.size() == 50)
            break;
    }
    return result;
}

MergeResult TagMergeController::execute(MergeAction action, const QJsonObject &arguments)
{
    QString validationCode;
    const QString validation = merge::validateArguments(action, arguments, &validationCode);
    if (!validation.isEmpty()) {
        return MergeResult::failure(
            validationCode.isEmpty() ? QStringLiteral("INVALID_PARAMS") : validationCode,
            validation);
    }
    if (action == MergeAction::Preview)
        return handleTagMergePreview(arguments);
    if (action == MergeAction::History)
        return MergeResult::success({{"operations", mergeHistory(false)}});
    if (action == MergeAction::UndoPreview)
        return previewUndo(arguments.value("operation_id").toString());
    if (action == MergeAction::Apply || action == MergeAction::UndoApply) {
        auto args = arguments;
        const bool undo = action == MergeAction::UndoApply;
        if (undo)
            args.insert("plan_id", args.take("undo_plan_id"));
        if (args.value("plan_id").toString().startsWith("undo-") != undo)
            return MergeResult::failure("INVALID_PARAMS", tr("计划类型不匹配"));
        auto result = handleTagMergeApply(args);
        if (!result.ok) {
            if (result.errorCode == "BACKUP_FAILED" || result.errorCode == "JOURNAL_WRITE_FAILED"
                || result.errorCode == "WRITE_BLOCKED" || result.errorCode == "SQL_ERROR"
                || result.errorCode == "COMMIT_FAILED")
                result.errorMessage = tr("写入未完成，请在 DarkEye 中核对本地记录");
        }
        return result;
    }
    if (action == MergeAction::Status)
        return handleTagMergeStatus(arguments);
    return MergeResult::failure("INVALID_PARAMS", tr("未知归并操作"));
}

MergeResult TagMergeController::handleTagMergePreview(const QJsonObject &arguments)
{
    if (!m_merge)
        return MergeResult::failure(QStringLiteral("INTERNAL_ERROR"),
                                           QStringLiteral("标签归并服务尚未初始化"));
    const auto inputs = merge::inputsFor(arguments);
    const bool requestedDetails =
        arguments.value(QStringLiteral("include_details")).toBool(false);
    TagMergeService service(m_database);
    TagMergePlan plan;
    QString errorCode;
    QString errorMessage;
    if (!service.buildPlan(inputs, &plan, &errorCode, &errorMessage)) {
        return MergeResult::failure(
            errorCode.isEmpty() ? QStringLiteral("TAG_MERGE_PREVIEW_FAILED") : errorCode,
            errorMessage);
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    m_merge->pruneExpiredPlans(nowMs);
    TagMergeController::MergePrivate::CachedPlan cached;
    cached.planId = randomMergeKey(QStringLiteral("plan-"));
    cached.databaseIdentity = plan.databaseIdentity;
    cached.planHash = computeMergePlanHash(plan.merges, plan.snapshotHash, plan.databaseIdentity);
    cached.expiresAtMs = nowMs + m_merge->planTtlMs;
    if (m_merge->touchesLocked(plan.scopeTagIds))
        return MergeResult::failure("PROTECTED_TAG", tr("涉及锁定的根标签或别名"));
    plan.requiresExplicitConfirmation = true;
    cached.plan = plan;
    cached.summary = mergePlanSummary(plan);
    m_merge->plans.insert(cached.planId, cached);
    return MergeResult::success(
        m_merge->previewResult(plan, cached, requestedDetails));
}

MergeResult TagMergeController::previewUndo(const QString &id)
{
    const auto record = m_merge->operations.value(id);
    if (record.status != "committed" || !record.undoOf.isEmpty()
        || record.databaseIdentity != TagMergeService::databaseIdentity(m_database)
        || !m_merge->canUndo(record))
        return MergeResult::failure("UNDO_CONFLICT", tr("仅可撤销当前库未撤销的归并，请先撤销后续重叠批次"));
    MergePrivate::CachedPlan cached;
    cached.undoOf = id;
    cached.summary = record.summary;
    auto &plan = cached.plan;
    plan.scopeTagIds = m_merge->scopeIds(record);
    if (m_merge->touchesLocked(plan.scopeTagIds))
        return MergeResult::failure("PROTECTED_TAG", tr("涉及锁定的根标签或别名"));
    plan.beforeSnapshot = QJsonDocument(record.beforeSnapshot).toJson(QJsonDocument::Compact);
    plan.afterSnapshot = QJsonDocument(record.afterSnapshot).toJson(QJsonDocument::Compact);
    plan.snapshotHash = QCryptographicHash::hash(id.toUtf8() + plan.beforeSnapshot + plan.afterSnapshot,
                                                 QCryptographicHash::Sha256).toHex();
    for (auto value : record.merges) {
        const auto row = value.toObject();
        plan.merges.append({row["source_id"].toString().toLongLong(),
                            row["target_id"].toString().toLongLong(),
                            row["reason"].toString(), row["relation"].toString()});
    }
    QString code, message;
    if (!TagMergeService(m_database).undo(plan, {}, nullptr, &code, &message))
        return MergeResult::failure("UNDO_CONFLICT", tr("数据或原主键已变化，无法安全撤销"));
    cached.planId = randomMergeKey(QStringLiteral("undo-"));
    cached.databaseIdentity = record.databaseIdentity;
    cached.planHash = computeMergePlanHash(plan.merges, plan.snapshotHash, cached.databaseIdentity);
    const auto now = QDateTime::currentMSecsSinceEpoch();
    cached.expiresAtMs = now + m_merge->planTtlMs;
    m_merge->pruneExpiredPlans(now);
    m_merge->plans.insert(cached.planId, cached);
    QJsonArray restored;
    for (const auto &value : record.beforeSnapshot.value("tags").toArray()) {
        const auto row = value.toObject();
        if (restored.size() == 100)
            break;
        restored.append(QJsonObject{{"id", row["tag_id"]}, {"name", row["tag_name"]},
                                    {"redirect_tag_id", row["redirect_tag_id"]}});
    }
    return MergeResult::success({{"undo_plan_id", cached.planId}, {"operation_id", id},
        {"summary", record.summary}, {"merges", record.merges}, {"requires_explicit_confirmation", true},
        {"tags", restored}, {"tags_truncated", restored.size() < plan.scopeTagIds.size()},
        {"expires_at_ms", cached.expiresAtMs}, {"plan_hash", QString::fromLatin1(cached.planHash)}});
}

MergeResult TagMergeController::handleTagMergeApply(const QJsonObject &arguments)
{
    if (!m_merge)
        return MergeResult::failure(QStringLiteral("INTERNAL_ERROR"),
                                           QStringLiteral("标签归并服务尚未初始化"));
    const QString planId = arguments.value(QStringLiteral("plan_id")).toString();
    const QString requestId = arguments.value(QStringLiteral("request_id")).toString();
    if (m_merge->stamp() != m_merge->initialStamp)
        m_merge->setBlocked(tr("数据库文件已替换"));
    if (m_merge->writeBlocked) {
        return MergeResult::failure(
            QStringLiteral("WRITE_BLOCKED"),
            m_merge->blockReason.isEmpty()
                ? QStringLiteral("标签归并写入已被阻止，请人工核对本地操作日志")
                : m_merge->blockReason);
    }
    const QString currentIdentity = TagMergeService::databaseIdentity(m_database);
    if (auto *existing = m_merge->findByRequestId(requestId)) {
        if (existing->planId != planId) {
            return MergeResult::failure(
                QStringLiteral("REQUEST_ID_CONFLICT"),
                QStringLiteral("同一 request_id 已绑定其他计划，拒绝覆盖"));
        }
        if (existing->databaseIdentity != currentIdentity) {
            return MergeResult::failure(
                QStringLiteral("WRONG_DATABASE"),
                QStringLiteral("该 request_id 属于其他数据库，不能重放"));
        }
        if (existing->status == QStringLiteral("rejected")
            || existing->status == QStringLiteral("rolled_back"))
        {
            return MergeResult::failure(
                existing->failureCode.isEmpty()
                    ? (existing->status == QStringLiteral("rejected")
                           ? QStringLiteral("REJECTED") : QStringLiteral("ROLLED_BACK"))
                    : existing->failureCode,
                existing->failureMessage);
        }
        return MergeResult::success(m_merge->operationResult(*existing, true));
    }
    if (auto *used = m_merge->findByPlanId(planId)) {
        Q_UNUSED(used);
        return MergeResult::failure(
            QStringLiteral("PLAN_ALREADY_USED"),
            QStringLiteral("该 plan_id 已被其他请求使用，请重新预览生成新计划"));
    }
    auto planIt = m_merge->plans.find(planId);
    if (planIt == m_merge->plans.end()) {
        return MergeResult::failure(
            QStringLiteral("PLAN_NOT_FOUND"),
            QStringLiteral("计划不存在、已过期或已使用，请重新预览"));
    }
    const auto cached = planIt.value();
    if (!cached.consumedByOperationId.isEmpty()) {
        return MergeResult::failure(
            QStringLiteral("PLAN_ALREADY_USED"),
            QStringLiteral("该 plan_id 已被其他请求使用，请重新预览生成新计划"));
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs > cached.expiresAtMs) {
        m_merge->plans.erase(planIt);
        return MergeResult::failure(QStringLiteral("PLAN_EXPIRED"),
                                           QStringLiteral("预览计划已过期，请重新预览"));
    }
    if (cached.databaseIdentity != currentIdentity) {
        return MergeResult::failure(
            QStringLiteral("WRONG_DATABASE"),
            QStringLiteral("预览计划绑定到其他数据库，请重新预览"));
    }
    if (cached.planHash
        != computeMergePlanHash(cached.plan.merges, cached.plan.snapshotHash,
                                cached.databaseIdentity))
    {
        return MergeResult::failure(QStringLiteral("PLAN_INTEGRITY"),
                                           QStringLiteral("预览计划哈希校验失败，请重新预览"));
    }
    if (m_merge->applyInProgress) {
        return MergeResult::failure(
            QStringLiteral("BUSY"),
            QStringLiteral("另一个标签归并请求正在等待确认或执行，请稍后重试"));
    }
    m_merge->applyInProgress = true;

    const qint64 operationCreatedMs = QDateTime::currentMSecsSinceEpoch();
    TagMergeController::MergePrivate::OperationRecord op;
    op.sequence = ++m_merge->lastSequence;
    op.fileStamp = m_merge->initialStamp;
    op.undoOf = cached.undoOf;
    op.operationId = randomMergeKey(QStringLiteral("op-"));
    op.requestId = requestId;
    op.planId = planId;
    op.planHash = QString::fromLatin1(cached.planHash);
    op.databaseIdentity = cached.databaseIdentity;
    op.status = QStringLiteral("pending");
    op.createdAt = QDateTime::fromMSecsSinceEpoch(operationCreatedMs)
                       .toUTC().toString(Qt::ISODateWithMs);
    op.updatedAt = op.createdAt;
    op.summary = cached.summary;
    op.merges = mergesToJson(cached.plan.merges);
    for (qint64 scopeId : cached.plan.scopeTagIds)
        op.scopeTagIds.append(QString::number(scopeId));
    op.beforeSnapshot = QJsonDocument::fromJson(cached.plan.beforeSnapshot).object();
    op.afterSnapshot = QJsonDocument::fromJson(cached.plan.afterSnapshot).object();
    planIt->consumedByOperationId = op.operationId;
    m_merge->operations.insert(op.operationId, op);

    QJsonObject displaySummary = mergePlanToJson(
        cached.plan, cached.planId, cached.planHash,
        QDateTime::fromMSecsSinceEpoch(cached.expiresAtMs).toUTC().toString(Qt::ISODateWithMs),
        true);
    if (!op.undoOf.isEmpty())
        displaySummary = {{"undo_of", op.undoOf}, {"summary", op.summary}, {"merges", op.merges},
                          {"plan_hash", op.planHash},
                          {"original_tags", m_merge->operations.value(op.undoOf).beforeSnapshot.value("tags")}};
    displaySummary.insert(QStringLiteral("operation_id"), op.operationId);
    displaySummary.insert(QStringLiteral("database_path"), m_merge->databasePath());
    displaySummary.insert(QStringLiteral("status"), QStringLiteral("pending"));

    auto finishApply = [this, op, cached, planId](MergeDecision decision) mutable -> MergeResult {
        const auto resetBusy = qScopeGuard([this] {
            if (m_merge)
                m_merge->applyInProgress = false;
        });
        auto rejectOperation = [this, &op](const QString &code, const QString &message,
                                           const QString &status = QStringLiteral("rejected")) {
            op.status = status;
            op.failureCode = code;
            op.failureMessage = message;
            op.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            QString journalError;
            if (!m_merge->writeOperationFile(op, &journalError)) {
                m_merge->setBlocked(QStringLiteral("写入标签归并失败终态日志失败：%1").arg(journalError));
            }
            m_merge->operations.insert(op.operationId, op);
            return MergeResult::failure(code, message);
        };

        if (decision != MergeDecision::Approved) {
            if (decision == MergeDecision::Denied) {
                return rejectOperation(QStringLiteral("DENIED"),
                                       QStringLiteral("用户在 DarkEye GUI 中未批准该标签归并批次"));
            }
            return rejectOperation(QStringLiteral("CANCELLED"),
                                   QStringLiteral("用户在 DarkEye GUI 中取消了该标签归并批次"));
        }

        if (QDateTime::currentMSecsSinceEpoch() > cached.expiresAtMs) {
            return rejectOperation(QStringLiteral("PLAN_EXPIRED"),
                                   QStringLiteral("确认期间预览计划已过期，未执行任何写入"));
        }
        if (TagMergeService::databaseIdentity(m_database) != cached.databaseIdentity) {
            return rejectOperation(QStringLiteral("WRONG_DATABASE"),
                                   QStringLiteral("确认期间当前数据库已变化，未执行任何写入"));
        }
        if (cached.planHash
            != computeMergePlanHash(cached.plan.merges, cached.plan.snapshotHash,
                                    cached.databaseIdentity))
        {
            return rejectOperation(QStringLiteral("PLAN_INTEGRITY"),
                                   QStringLiteral("确认后计划哈希校验失败，未执行任何写入"));
        }

        if (m_merge->stamp() != op.fileStamp || m_merge->writeBlocked
            || !m_merge->plans.contains(planId) || m_merge->touchesLocked(cached.plan.scopeTagIds)
            || (!op.undoOf.isEmpty() && !m_merge->canUndo(m_merge->operations.value(op.undoOf))))
            return rejectOperation("DENIED", tr("权限、库或撤销依赖已变化"));

        QString backupPath;
        QString backupId;
        QString backupSha256;
        QString backupError;
        if (!m_merge->createVerifiedBackup(&backupPath, &backupId, &backupSha256, &backupError)) {
            return rejectOperation(QStringLiteral("BACKUP_FAILED"),
                                   QStringLiteral("应用前创建或校验公共数据库备份失败，已禁止写入：%1")
                                       .arg(backupError));
        }

        TagMergeService service(m_database);
        TagMergeExecution execution;
        QString executionCode;
        QString executionMessage;
        bool success = false;
        try {
            const auto prepare = [this, &op, &backupPath, &backupId, &backupSha256](
                    const TagMergeExecution &hookExecution, QString *hookCode,
                    QString *hookMessage) -> bool {
                    if (m_merge->stamp() != op.fileStamp || m_merge->writeBlocked
                        || m_merge->touchesLocked(hookExecution.plan.scopeTagIds)) {
                        *hookCode = "DENIED";
                        *hookMessage = tr("写入授权已失效");
                        return false;
                    }
                    TagMergeController::MergePrivate::OperationRecord prepared = op;
                    prepared.status = QStringLiteral("prepared");
                    prepared.summary = op.summary;
                    prepared.merges = mergesToJson(hookExecution.plan.merges);
                    prepared.scopeTagIds = QJsonArray{};
                    for (qint64 scopeId : hookExecution.plan.scopeTagIds)
                        prepared.scopeTagIds.append(QString::number(scopeId));
                    prepared.beforeSnapshot =
                        QJsonDocument::fromJson(hookExecution.beforeSnapshot).object();
                    prepared.afterSnapshot =
                        QJsonDocument::fromJson(hookExecution.afterSnapshot).object();
                    prepared.backupPath = backupPath;
                    prepared.backupId = backupId;
                    prepared.backupSha256 = backupSha256;
                    prepared.updatedAt =
                        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
                    QString writeError;
                    if (!m_merge->writeOperationFile(prepared, &writeError)) {
                        *hookCode = QStringLiteral("JOURNAL_WRITE_FAILED");
                        *hookMessage = QStringLiteral("写入事务前操作日志失败，已回滚：%1")
                                           .arg(writeError);
                        return false;
                    }
                    m_merge->operations.insert(prepared.operationId, prepared);
                    return true;
                };
            success = op.undoOf.isEmpty()
                ? service.executeBatch(cached.plan.merges, cached.plan.snapshotHash, prepare,
                                       &execution, &executionCode, &executionMessage)
                : service.undo(cached.plan, prepare, &execution, &executionCode, &executionMessage);
        } catch (const std::exception &exception) {
            executionCode = QStringLiteral("SQL_ERROR");
            executionMessage = QStringLiteral("标签归并执行异常：%1")
                                   .arg(QString::fromUtf8(exception.what()));
            success = false;
        } catch (...) {
            executionCode = QStringLiteral("SQL_ERROR");
            executionMessage = QStringLiteral("标签归并执行异常");
            success = false;
        }

        if (!success) {
            if (executionCode.isEmpty())
                executionCode = QStringLiteral("SQL_ERROR");
            TagMergeController::MergePrivate::OperationRecord failed =
                m_merge->operations.value(op.operationId, op);
            failed.status = executionCode == QStringLiteral("STALE_PLAN")
                ? QStringLiteral("rejected") : QStringLiteral("rolled_back");
            failed.failureCode = executionCode;
            failed.failureMessage = executionMessage;
            failed.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            if (failed.backupPath.isEmpty()) {
                failed.backupPath = backupPath;
                failed.backupId = backupId;
                failed.backupSha256 = backupSha256;
            }
            QString journalError;
            if (!m_merge->persistRecord(&failed, &journalError)) {
                m_merge->setBlocked(journalError);
                m_merge->operations.insert(failed.operationId, failed);
            }
            return MergeResult::failure(executionCode, executionMessage);
        }

        TagMergeController::MergePrivate::OperationRecord committed =
            m_merge->operations.value(op.operationId, op);
        committed.status = QStringLiteral("committed");
        committed.failureCode.clear();
        committed.failureMessage.clear();
        committed.summary = op.summary;
        committed.merges = mergesToJson(execution.plan.merges);
        committed.scopeTagIds = QJsonArray{};
        for (qint64 scopeId : execution.plan.scopeTagIds)
            committed.scopeTagIds.append(QString::number(scopeId));
        committed.beforeSnapshot =
            QJsonDocument::fromJson(execution.beforeSnapshot).object();
        committed.afterSnapshot =
            QJsonDocument::fromJson(execution.afterSnapshot).object();
        committed.backupPath = backupPath;
        committed.backupId = backupId;
        committed.backupSha256 = backupSha256;
        committed.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);

        QString postCommitJournalError;
        bool postCommitJournalOk = false;
        if (m_merge->failPostCommitJournalOnce) {
            m_merge->failPostCommitJournalOnce = false;
            postCommitJournalError = QStringLiteral("simulated post-commit journal write failure");
        } else {
            postCommitJournalOk = m_merge->persistRecord(&committed, &postCommitJournalError);
        }
        if (!postCommitJournalOk) {
            committed.status = QStringLiteral("unknown");
            committed.failureCode = QStringLiteral("POST_COMMIT_JOURNAL_FAILED");
            committed.failureMessage = postCommitJournalError;
            committed.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            m_merge->operations.insert(op.operationId, committed);
            m_merge->setBlocked(
                QStringLiteral("标签归并批次已提交但操作日志后置更新失败：%1；请人工核对本地日志或使用备份恢复")
                    .arg(postCommitJournalError));
            QJsonObject result = m_merge->operationResult(committed, true);
            result.insert(QStringLiteral("database_committed"), true);
            result.insert(QStringLiteral("message"),
                          QStringLiteral("事务已提交但操作日志后置写入失败，请核对本地日志或使用备份恢复"));
            return MergeResult::success(result);
        }
        m_merge->plans.remove(planId);
        return MergeResult::success(m_merge->operationResult(committed, true));
    };

    const auto decision = m_merge->requestConfirmation(displaySummary);
    return finishApply(decision);
}
MergeResult TagMergeController::handleTagMergeStatus(const QJsonObject &arguments)
{
    if (!m_merge)
        return MergeResult::failure(QStringLiteral("INTERNAL_ERROR"),
                                           QStringLiteral("标签归并服务尚未初始化"));
    const QString operationId = arguments.value(QStringLiteral("operation_id")).isString()
        ? arguments.value(QStringLiteral("operation_id")).toString() : QString();
    const QString requestId = arguments.value(QStringLiteral("request_id")).isString()
        ? arguments.value(QStringLiteral("request_id")).toString() : QString();
    TagMergeController::MergePrivate::OperationRecord *record = nullptr;
    if (!operationId.isEmpty()) {
        auto it = m_merge->operations.find(operationId);
        if (it != m_merge->operations.end())
            record = &it.value();
    }
    if (!requestId.isEmpty()) {
        auto *byRequest = m_merge->findByRequestId(requestId);
        if (byRequest != nullptr) {
            if (record != nullptr && record->operationId != byRequest->operationId) {
                return MergeResult::failure(
                    QStringLiteral("INVALID_PARAMS"),
                    QStringLiteral("operation_id 与 request_id 指向不同操作"));
            }
            record = byRequest;
        }
    }
    if (record == nullptr) {
        return MergeResult::failure(QStringLiteral("OPERATION_NOT_FOUND"),
                                           QStringLiteral("当前数据库没有匹配的标签归并操作记录"));
    }
    if (record->databaseIdentity != TagMergeService::databaseIdentity(m_database)) {
        return MergeResult::failure(
            QStringLiteral("WRONG_DATABASE"),
            QStringLiteral("该操作记录属于其他数据库，不能按当前数据库查询"));
    }
    return MergeResult::success(m_merge->operationResult(*record, true));
}

} // namespace darkeye
