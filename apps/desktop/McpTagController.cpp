#include "McpTagController.h"
#include "McpMergeGrant.h"
#include <QFormLayout>
#include <QLineEdit>
#include <QSpinBox>
#include "McpTagMergeDialog.h"

#include "database/DatabaseMaintenanceService.h"
#include "database/repositories/TagMergeService.h"
#include "database/repositories/TagQueryRepository.h"
#include "mcp/McpTools.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QPointer>
#include <QProcess>
#include <QEventLoop>
#include <QTimer>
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
#include <QSqlError>
#include <QSqlQuery>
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

QJsonValue nullableString(const std::optional<QString> &value)
{
    return value.has_value() ? QJsonValue(*value) : QJsonValue(QJsonValue::Null);
}

QJsonValue nullableId(const std::optional<qint64> &value)
{
    return value.has_value() ? QJsonValue(QString::number(*value))
                             : QJsonValue(QJsonValue::Null);
}

QJsonObject aliasJson(const darkeye::TagAliasInfo &alias)
{
    return QJsonObject{
        {QStringLiteral("id"), QString::number(alias.id)},
        {QStringLiteral("name"), alias.name},
        {QStringLiteral("name_language"), nullableString(alias.language)},
    };
}

QJsonArray aliasesJson(const QList<darkeye::TagAliasInfo> &aliases)
{
    QJsonArray array;
    for (const auto &alias : aliases)
        array.append(aliasJson(alias));
    return array;
}

void setIssueResult(darkeye::LocalMcpToolResult *result, const darkeye::TagQueryIssue &issue)
{
    QString code = QStringLiteral("TOOL_FAILED");
    switch (issue.code) {
    case darkeye::TagQueryError::None:
        return;
    case darkeye::TagQueryError::InvalidArgument:
        code = QStringLiteral("INVALID_PARAMS");
        break;
    case darkeye::TagQueryError::UnknownTagId:
        code = QStringLiteral("UNKNOWN_TAG_ID");
        break;
    case darkeye::TagQueryError::InvalidCursor:
        code = QStringLiteral("INVALID_CURSOR");
        break;
    case darkeye::TagQueryError::FilterMismatch:
        code = QStringLiteral("FILTER_MISMATCH");
        break;
    case darkeye::TagQueryError::StaleSnapshot:
        code = QStringLiteral("STALE_SNAPSHOT");
        break;
    case darkeye::TagQueryError::RedirectAnomaly:
        code = QStringLiteral("BROKEN_REDIRECT");
        break;
    case darkeye::TagQueryError::SqlFailure:
        code = QStringLiteral("SQL_ERROR");
        break;
    }
    *result = darkeye::LocalMcpToolResult::failure(code, issue.message);
}

struct PersistedReadResult final
{
    darkeye::McpPersistedSettings settings;
    bool ok = true;
};

PersistedReadResult readPersistedSettings(const QString &settingsFile)
{
    PersistedReadResult result;
    const QFileInfo info(settingsFile);
    if (info.exists() && (!info.isFile() || !info.isReadable())) {
        result.ok = false;
        return result;
    }
    QSettings store(settingsFile, QSettings::IniFormat);
    const bool legacyEnabled = store.value(QStringLiteral("Mcp/Enabled"), false).toBool();
    const QString tierText = store.value(QStringLiteral("Mcp/AccessTier")).toString();
    darkeye::mcp::McpAccessTier tier = darkeye::mcp::McpAccessTier::Disabled;
    if (store.contains(QStringLiteral("Mcp/AccessTier"))) {
        tier = darkeye::mcp::parseAccessTier(tierText);
    } else if (legacyEnabled) {
        // Legacy enabled configurations keep only P0 read access and are never
        // silently expanded to GUI-confirmed merge requests.
        tier = darkeye::mcp::McpAccessTier::ReadOnly;
    }
    result.settings.accessTier = darkeye::mcp::accessTierId(tier);
    result.settings.readOnly = tier != darkeye::mcp::McpAccessTier::MergeRequest;
    result.settings.enabled = tier != darkeye::mcp::McpAccessTier::Disabled;
    result.settings.allowDetails = store.value(QStringLiteral("Mcp/AllowDetails"), false).toBool();
    result.settings.allowSamples = store.value(QStringLiteral("Mcp/AllowSamples"), false).toBool();
    if (store.status() != QSettings::NoError) {
        result = {};
        result.ok = false;
    }
    return result;
}

bool writePersistedSettings(const QString &settingsFile, const darkeye::McpPersistedSettings &settings,
                            QString *errorMessage)
{
    const QFileInfo info(settingsFile);
    if (!info.absolutePath().isEmpty() && !QDir().mkpath(info.absolutePath())) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法创建设置目录：%1").arg(info.absolutePath());
        return false;
    }
    if (info.exists() && !info.isFile()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("设置路径不是普通文件：%1").arg(settingsFile);
        return false;
    }
    QSettings store(settingsFile, QSettings::IniFormat);
    store.setValue(QStringLiteral("Mcp/AccessTier"), settings.accessTier);
    store.setValue(QStringLiteral("Mcp/Enabled"), settings.enabled);
    store.setValue(QStringLiteral("Mcp/ReadOnly"), settings.readOnly);
    store.setValue(QStringLiteral("Mcp/AllowDetails"), settings.allowDetails);
    store.setValue(QStringLiteral("Mcp/AllowSamples"), settings.allowSamples);
    store.sync();
    if (store.status() != QSettings::NoError) {
        if (errorMessage)
            *errorMessage = QStringLiteral("MCP 配置写入失败（错误码 %1）").arg(int(store.status()));
        return false;
    }
    return true;
}

QString helperExecutablePath()
{
    QString name = QStringLiteral("darkeye-mcp");
#ifdef Q_OS_WIN
    name += QStringLiteral(".exe");
#endif
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString primary = QFileInfo(QDir(appDir).filePath(name)).absoluteFilePath();
    if (QFileInfo::exists(primary))
        return primary;
    const QString environment = qEnvironmentVariable("DARKEYE_MCP_EXECUTABLE");
    if (!environment.isEmpty() && QFileInfo::exists(environment))
        return QFileInfo(environment).absoluteFilePath();
    for (const QString &relative : {QStringLiteral("../apps/mcp/%1").arg(name),
                                    QStringLiteral("../mcp/%1").arg(name),
                                    QStringLiteral("../Resources/%1").arg(name)}) {
        const QString candidate = QFileInfo(QDir(appDir).filePath(relative)).absoluteFilePath();
        if (QFileInfo::exists(candidate))
            return candidate;
    }
    return primary;
}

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
        {QStringLiteral("session_bound"), true},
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

class McpTagController::MergePrivate final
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
        QString sessionId;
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

    MergePrivate(McpTagController *owner, QSqlDatabase database, settings::Paths paths)
        : owner(owner), database(std::move(database)), paths(std::move(paths))
    {
        bool ok = false;
        const int environmentTtl = qEnvironmentVariableIntValue("DARKEYE_MCP_TAG_MERGE_TTL_MS", &ok);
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

    McpMergeGrant grant;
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
        grant = {};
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
                                         "可稍后用 tag_merge_status 查询最终状态，不要更换请求 ID 重复执行"));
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
                *errorMessage = QStringLiteral("MCP 操作日志路径不是安全目录：%1").arg(dir);
            return false;
        }
        if (!QDir().mkpath(dir)) {
            if (errorMessage)
                *errorMessage = QStringLiteral("无法创建 MCP 操作日志目录：%1").arg(dir);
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
            setBlocked(QStringLiteral("MCP 标签归并操作日志目录异常：%1").arg(dir));
            return;
        }
        QString protectionError;
        if (!protectPrivatePath(dir, true, &protectionError)) {
            setBlocked(QStringLiteral("无法保护 MCP 标签归并操作日志目录：%1").arg(protectionError));
            return;
        }
        const QFileInfoList files =
            QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
        for (const QFileInfo &info : files) {
            const QString path = info.absoluteFilePath();
            if (info.isSymLink() || info.size() <= 0 || info.size() > maxJournalRecordBytes
                || !protectPrivatePath(path, false, &protectionError)) {
                setBlocked(QStringLiteral("MCP 标签归并操作日志文件异常：%1").arg(info.fileName()));
                continue;
            }
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                setBlocked(QStringLiteral("无法读取 MCP 标签归并操作日志：%1").arg(info.fileName()));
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
                setBlocked(QStringLiteral("MCP 标签归并操作日志记录破损：%1").arg(info.fileName()));
                continue;
            }
            lastSequence = qMax(lastSequence, record.sequence);
            if (!QStringList{"pending","prepared","committed","rejected","rolled_back","unknown"}.contains(record.status)
                || info.completeBaseName() != record.operationId || findByRequestId(record.requestId)
                || operations.contains(record.operationId)) {
                setBlocked(QStringLiteral("MCP 标签归并操作日志存在重复 ID：%1")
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
                setBlocked(QStringLiteral("MCP 标签归并操作日志 %1 绑定的数据库文件代次与当前同路径库不一致，"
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
                qWarning().noquote() << QStringLiteral("MCP tag merge journal reconciliation write failed:")
                                            << writeError;
            }
        }
    }

    McpMergeDecision requestConfirmation(const QJsonObject &displaySummary)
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
            return box.exec() == QMessageBox::Yes ? McpMergeDecision::Approved : McpMergeDecision::Cancelled;
        }
        if (confirmationParent) {
            McpTagMergeDialog dialog(displaySummary, confirmationParent);
            const int result = dialog.exec();
            if (result == QDialog::Accepted && dialog.userConfirmed())
                return McpMergeDecision::Approved;
            return McpMergeDecision::Cancelled;
        }
        return McpMergeDecision::Denied;
    }

    bool verifyBackupFile(const QString &backupPath, const QString &expectedUserVersion,
                          QString *errorMessage) const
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
            QStringLiteral("darkeye_mcp_backup_verify_") + QUuid::createUuid().toString(QUuid::Id128);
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

    bool createVerifiedBackup(QString *backupPathOut, QString *backupIdOut, QString *backupShaOut,
                              QString *errorMessage) const
    {
        QString userVersion;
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
        }
        const QString directory = backupDirectory();
        const QFileInfo directoryInfo(directory);
        if (directoryInfo.exists() && (directoryInfo.isSymLink() || !directoryInfo.isDir())) {
            if (errorMessage)
                *errorMessage = QStringLiteral("公共数据库备份目录异常：%1").arg(directory);
            return false;
        }
        const DatabaseMaintenanceResult result = DatabaseMaintenanceService::createBackup(
            database, directory, QStringLiteral("darkeye-public-mcp-tag-merge"));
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
        if (!verifyBackupFile(result.outputPath, userVersion, &verificationError)) {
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

    QJsonObject pendingDisplaySummary(const OperationRecord &record, const TagMergePlan &plan) const
    {
        QJsonObject summary = mergePlanToJson(plan, record.planId, record.planHash.toLatin1(),
                                              QDateTime::fromMSecsSinceEpoch(planExpiryForDisplay(record))
                                                  .toUTC().toString(Qt::ISODateWithMs),
                                              true);
        summary.insert(QStringLiteral("operation_id"), record.operationId);
        summary.insert(QStringLiteral("database_path"), databasePath());
        summary.insert(QStringLiteral("status"), record.status);
        return summary;
    }

    qint64 planExpiryForDisplay(const OperationRecord &) const
    {
        return QDateTime::currentMSecsSinceEpoch();
    }

    QJsonObject previewResult(const TagMergePlan &plan, const CachedPlan &cached,
                              bool includeDetails)
    {
        QJsonObject result = mergePlanToJson(
            plan, cached.planId, cached.planHash,
            QDateTime::fromMSecsSinceEpoch(cached.expiresAtMs).toUTC().toString(Qt::ISODateWithMs),
            includeDetails);
        result.insert(QStringLiteral("database_bound"), true);
        result.insert(QStringLiteral("session_bound"), true);
        return result;
    }

    McpTagController *owner = nullptr;
    QSqlDatabase database;
    settings::Paths paths;
    qint64 planTtlMs = defaultPlanTtlMs;
    QString backupDirectoryOverride;
    QString journalDirectoryOverride;
    McpMergeConfirmationHandler confirmationHandler;
    QPointer<QWidget> confirmationParent;
    bool writeBlocked = false;
    QString blockReason;
    bool applyInProgress = false;
    bool failPostCommitJournalOnce = false;
    QString pendingOperationId;
    std::function<LocalMcpToolResult(McpMergeDecision, const QString &, const QString &)>
        pendingFinish;
    QPointer<QWidget> pendingDialog;
    QHash<QString, CachedPlan> plans;
    QHash<QString, OperationRecord> operations;
};

McpTagController::McpTagController(QSqlDatabase publicDatabase, settings::Paths paths,
                                   QObject *parent, McpSettingsWriter settingsWriter)
    : QObject(parent), m_database(std::move(publicDatabase)), m_paths(std::move(paths)),
      m_settingsWriter(std::move(settingsWriter))
{
    const PersistedReadResult persisted = readPersistedSettings(m_paths.settingsFile());
    if (!persisted.ok) {
        // Unreadable or malformed settings fail closed: disabled and no detail/sample permission.
        m_allowDetails = false;
        m_allowSamples = false;
        m_persistError = QStringLiteral("无法读取 MCP 配置，已采用保守默认（停用且不返回明细/样本）");
    } else {
        m_accessTier = mcp::parseAccessTier(persisted.settings.accessTier);
        m_readOnly = m_accessTier != mcp::McpAccessTier::MergeRequest;
        m_allowDetails = persisted.settings.allowDetails;
        m_allowSamples = persisted.settings.allowSamples;
    }
    m_merge = std::make_unique<MergePrivate>(this, m_database, m_paths);
}

McpTagController::~McpTagController()
{
    if (m_host != nullptr)
        m_host->stop();
}

bool McpTagController::configuredEnabled() const
{
    const PersistedReadResult persisted = readPersistedSettings(m_paths.settingsFile());
    return persisted.ok && persisted.settings.enabled;
}

bool McpTagController::persistCurrent(QString *errorMessage)
{
    McpPersistedSettings settings;
    settings.enabled = m_enabled;
    settings.allowDetails = m_allowDetails;
    settings.allowSamples = m_allowSamples;
    settings.accessTier = mcp::accessTierId(m_accessTier);
    settings.readOnly = m_accessTier != mcp::McpAccessTier::MergeRequest;
    QString writeError;
    const bool ok = m_settingsWriter
        ? m_settingsWriter(settings, &writeError)
        : writePersistedSettings(m_paths.settingsFile(), settings, &writeError);
    if (!ok) {
        if (writeError.isEmpty())
            writeError = QStringLiteral("MCP 配置写入失败");
        m_persistError = writeError;
        if (errorMessage)
            *errorMessage = writeError;
        return false;
    }
    m_persistError.clear();
    return true;
}

QString McpTagController::persistenceError() const
{
    return m_persistError;
}

bool McpTagController::retryPersist(QString *errorMessage)
{
    const bool ok = persistCurrent(errorMessage);
    if (ok)
        emit stateChanged();
    return ok;
}

bool McpTagController::startHost(QString *errorMessage)
{
    if (!m_database.isValid() || !m_database.isOpen()) {
        m_lastError = QStringLiteral("公共数据库尚未打开，无法启动 MCP");
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }
    const QString dataDirectory = m_paths.dataDirectory();
    if (dataDirectory.trimmed().isEmpty()) {
        m_lastError = QStringLiteral("无法确定 DarkEye 数据目录，无法启动 MCP");
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }
    if (m_host == nullptr) {
        m_host = std::make_unique<LocalMcpHost>();
        connect(m_host.get(), &LocalMcpHost::stateChanged, this,
                &McpTagController::stateChanged);
    }
    LocalMcpHostConfig config;
    config.dataDirectory = dataDirectory;
    config.databasePath = m_database.databaseName();
    config.accessTier = mcp::accessTierId(m_accessTier);
    for (const QString &tool : mcp::toolNamesForTier(m_accessTier))
        config.allowedTools.insert(tool);
    config.dispatcher = [this](const QString &tool, const QJsonObject &arguments) {
        return dispatchTool(tool, arguments);
    };
    QString error;
    if (!m_host->start(config, &error)) {
        m_lastError = error.isEmpty() ? m_host->lastError() : error;
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }
    m_lastError.clear();
    return true;
}

void McpTagController::completePendingReview(const QString &operationId, McpMergeDecision decision,
                                             const QString &overrideCode,
                                             const QString &overrideMessage)
{
    if (!m_merge || m_merge->pendingOperationId.isEmpty()
        || m_merge->pendingOperationId != operationId)
        return;
    auto finish = std::move(m_merge->pendingFinish);
    m_merge->pendingFinish = {};
    m_merge->pendingOperationId.clear();
    QPointer<QWidget> dialog = m_merge->pendingDialog;
    m_merge->pendingDialog = nullptr;
    if (dialog) {
        QObject::disconnect(dialog, nullptr, this, nullptr);
        dialog->close();
        dialog->deleteLater();
    }
    emit mergePendingChanged(QJsonObject{});
    if (finish)
        finish(decision, overrideCode, overrideMessage);
}

void McpTagController::cancelPendingReview(const QString &code, const QString &message)
{
    if (!m_merge || m_merge->pendingOperationId.isEmpty())
        return;
    completePendingReview(m_merge->pendingOperationId, McpMergeDecision::Denied, code, message);
}

bool McpTagController::setEnabled(bool enabled, QString *errorMessage)
{
    if (enabled) {
        if (m_enabled && m_host != nullptr && m_host->isListening())
            return persistCurrent(errorMessage);
        if (m_accessTier == mcp::McpAccessTier::Disabled) {
            m_accessTier = mcp::McpAccessTier::ReadOnly;
            m_readOnly = true;
        } else {
            m_readOnly = m_accessTier != mcp::McpAccessTier::MergeRequest;
        }
        if (!startHost(errorMessage)) {
            m_enabled = false;
            emit stateChanged();
            return false;
        }
        m_enabled = true;
        const bool persisted = persistCurrent(errorMessage);
        emit stateChanged();
        return persisted;
    }
    cancelPendingReview(QStringLiteral("DENIED"),
                        QStringLiteral("MCP 服务已停用，未批准的申请已取消，未执行任何写入"));
    m_merge->grant = {};
    m_merge->plans.clear();
    const bool wasEnabled = m_enabled;
    if (m_host != nullptr)
        m_host->stop();
    m_enabled = false;
    m_accessTier = mcp::McpAccessTier::Disabled;
    m_readOnly = true;
    m_lastError.clear();
    const bool persisted = persistCurrent(errorMessage);
    if (wasEnabled)
        emit stateChanged();
    return persisted;
}

mcp::McpAccessTier McpTagController::accessTier() const noexcept
{
    return m_accessTier;
}

bool McpTagController::applyAccessTier(mcp::McpAccessTier tier, QString *errorMessage)
{
    if (tier == mcp::McpAccessTier::Disabled) {
        return setEnabled(false, errorMessage);
    }
    const mcp::McpAccessTier oldTier = m_accessTier;
    const bool wasEnabled = m_enabled;
    if (wasEnabled && tier == m_accessTier && isListening())
        return persistCurrent(errorMessage);

    cancelPendingReview(QStringLiteral("DENIED"),
                        QStringLiteral("MCP 权限档位已变化，未批准的申请已取消，未执行任何写入"));
    m_merge->grant = {};
    m_merge->plans.clear();
    if (m_host != nullptr)
        m_host->stop();
    m_enabled = false;
    m_accessTier = tier;
    m_readOnly = tier != mcp::McpAccessTier::MergeRequest;
    QString startError;
    if (!startHost(&startError)) {
        // Restore the previous runtime tier and service if possible.
        m_accessTier = oldTier;
        m_readOnly = oldTier != mcp::McpAccessTier::MergeRequest;
        if (wasEnabled && oldTier != mcp::McpAccessTier::Disabled) {
            QString restoreError;
            if (startHost(&restoreError))
                m_enabled = true;
        }
        m_lastError = startError.isEmpty() ? QStringLiteral("无法切换 MCP 权限档位") : startError;
        if (errorMessage)
            *errorMessage = m_lastError;
        emit stateChanged();
        return false;
    }
    m_enabled = true;
    m_lastError.clear();
    const bool persisted = persistCurrent(errorMessage);
    emit stateChanged();
    return persisted;
}

bool McpTagController::setAccessTier(mcp::McpAccessTier tier, QString *errorMessage)
{
    return applyAccessTier(tier, errorMessage);
}
void McpTagController::stop()
{
    cancelPendingReview(QStringLiteral("DENIED"),
                        QStringLiteral("MCP 服务已停止，未批准的申请已取消，未执行任何写入"));
    if (m_host != nullptr)
        m_host->stop();
    m_merge->grant = {};
    const bool wasEnabled = m_enabled;
    m_enabled = false;
    if (wasEnabled)
        emit stateChanged();
}

bool McpTagController::rotateToken(QString *errorMessage)
{
    if (!m_enabled || m_host == nullptr || !m_host->isListening()) {
        m_lastError = QStringLiteral("MCP 本地服务未启用，无法轮换授权令牌");
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }
    cancelPendingReview(QStringLiteral("DENIED"),
                        QStringLiteral("MCP 授权令牌已轮换，未批准的申请已取消，未执行任何写入"));
    m_merge->grant = {};
    m_host->stop();
    if (!startHost(errorMessage)) {
        m_enabled = false;
        QString persistError;
        persistCurrent(&persistError);
        emit stateChanged();
        return false;
    }
    m_enabled = true;
    emit stateChanged();
    return true;
}

bool McpTagController::setPermissions(bool allowDetails, bool allowSamples,
                                      QString *errorMessage)
{
    m_allowDetails = allowDetails;
    m_allowSamples = allowSamples;
    const bool persisted = persistCurrent(errorMessage);
    emit stateChanged();
    return persisted;
}

bool McpTagController::enabled() const noexcept
{
    return m_enabled;
}

bool McpTagController::isListening() const noexcept
{
    return m_host != nullptr && m_host->isListening();
}

bool McpTagController::allowDetails() const noexcept
{
    return m_allowDetails;
}

bool McpTagController::allowSamples() const noexcept
{
    return m_allowSamples;
}

QString McpTagController::endpointFilePath() const
{
    if (m_host != nullptr && !m_host->endpointFilePath().isEmpty())
        return m_host->endpointFilePath();
    const QString dataDirectory = m_paths.dataDirectory();
    return dataDirectory.isEmpty() ? QString()
                                   : QDir(dataDirectory).filePath(QStringLiteral("mcp/endpoint.json"));
}

QString McpTagController::databasePath() const
{
    const QString name = m_database.databaseName();
    if (name.isEmpty())
        return m_paths.publicDatabase();
    if (name == QStringLiteral(":memory:"))
        return name;
    return QFileInfo(name).absoluteFilePath();
}

QString McpTagController::dataDirectory() const
{
    return m_paths.dataDirectory();
}

QString McpTagController::instanceId() const
{
    return m_host != nullptr ? m_host->instanceId() : QString();
}

QString McpTagController::lastError() const
{
    return m_lastError;
}

QJsonObject McpTagController::clientConfiguration() const
{
    const QJsonObject server{
        {QStringLiteral("command"), helperExecutablePath()},
        {QStringLiteral("args"), QJsonArray{QStringLiteral("--endpoint-file"), endpointFilePath()}},
    };
    return QJsonObject{
        {QStringLiteral("mcpServers"), QJsonObject{{QStringLiteral("darkeye"), server}}},
    };
}

QString McpTagController::clientConfigurationText() const
{
    return QString::fromUtf8(
        QJsonDocument(clientConfiguration()).toJson(QJsonDocument::Indented));
}

QString McpTagController::clientTomlConfigurationText() const
{
    const auto quote = [](const QString &value) {
        QString escaped;
        escaped.reserve(value.size() + 2);
        for (const QChar ch : value) {
            if (ch == u'\\' || ch == u'"')
                escaped.append(u'\\');
            escaped.append(ch);
        }
        return QStringLiteral("\"%1\"").arg(escaped);
    };
    return QStringLiteral("[mcp_servers.darkeye]\n"
                          "command = %1\n"
                          "args = [\"--endpoint-file\", %2]\n")
        .arg(quote(helperExecutablePath()), quote(endpointFilePath()));
}

QString McpTagController::permissionScopeText() const
{
    switch (m_accessTier) {
    case mcp::McpAccessTier::Disabled:
        return QStringLiteral("已停用");
    case mcp::McpAccessTier::ReadOnly:
        return QStringLiteral("只读查询（tag_list、tag_list_redirects、tag_get_context、tag_search）");
    case mcp::McpAccessTier::MergeRequest:
        return QStringLiteral("允许申请归并（每批仍需 GUI 确认）；不含无人值守写入");
    }
    return {};
}

QString McpTagController::testConnection(QString *errorMessage)
{
    if (!m_enabled || !isListening()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("DarkEye MCP 本地服务未运行；请先启用服务后再测试连接");
        return {};
    }
    const QString endpoint = endpointFilePath();
    if (!QFileInfo::exists(endpoint)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("端点文件不存在；请确认 MCP 服务仍在运行");
        return {};
    }
    const QString helper = helperExecutablePath();
    if (!QFileInfo::exists(helper)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("找不到 darkeye-mcp helper：%1；请使用安装包或完整构建").arg(helper);
        return {};
    }
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(helper, {QStringLiteral("--endpoint-file"), endpoint});
    if (!process.waitForStarted(2000)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法启动 darkeye-mcp helper：%1").arg(process.errorString());
        return {};
    }
    const QJsonObject init{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), 1},
        {QStringLiteral("method"), QStringLiteral("initialize")},
        {QStringLiteral("params"), QJsonObject{
             {QStringLiteral("protocolVersion"), QStringLiteral("2025-06-18")},
             {QStringLiteral("capabilities"), QJsonObject{}},
             {QStringLiteral("clientInfo"), QJsonObject{{QStringLiteral("name"), QStringLiteral("darkeye-settings")},
                                                        {QStringLiteral("version"), QStringLiteral("1")}}}}},
    };
    const QJsonObject initialized{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("method"), QStringLiteral("notifications/initialized")},
    };
    const QJsonObject listTools{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), 2},
        {QStringLiteral("method"), QStringLiteral("tools/list")},
    };
    const QJsonObject callList{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), 3},
        {QStringLiteral("method"), QStringLiteral("tools/call")},
        {QStringLiteral("params"), QJsonObject{
             {QStringLiteral("name"), mcp::tagListTool},
             {QStringLiteral("arguments"), QJsonObject{{QStringLiteral("limit"), 1}}}}},
    };
    QByteArray input;
    for (const QJsonObject &object : {init, initialized, listTools, callList})
        input += QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
    QByteArray output;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    const auto receivedResponses = [&output] {
        int count = 0;
        for (const QByteArray &line : output.split('\n')) {
            if (line.trimmed().isEmpty())
                continue;
            const QJsonDocument document = QJsonDocument::fromJson(line.trimmed());
            if (document.isObject() && document.object().contains(QStringLiteral("id")))
                ++count;
        }
        return count >= 3;
    };
    QObject::connect(&process, &QProcess::readyReadStandardOutput, &process, [&] {
        output += process.readAllStandardOutput();
        if (receivedResponses())
            loop.quit();
    });
    QObject::connect(&process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                     &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(5000);
    process.write(input);
    process.waitForBytesWritten(1000);
    if (process.state() != QProcess::NotRunning && !receivedResponses())
        loop.exec();
    output += process.readAllStandardOutput();
    const QByteArray diagnosticStderr = process.readAllStandardError();
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
        if (!receivedResponses()) {
            if (errorMessage)
                *errorMessage = QStringLiteral("连接自检超时；请确认 DarkEye 窗口响应正常后重试");
            return {};
        }
    }
    QHash<int, QJsonObject> responses;
    for (const QByteArray &line : output.split('\n')) {
        const QByteArray trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        const QJsonDocument document = QJsonDocument::fromJson(trimmed);
        if (!document.isObject())
            continue;
        const QJsonObject object = document.object();
        if (object.contains(QStringLiteral("id")) && object.value(QStringLiteral("id")).isDouble())
            responses.insert(object.value(QStringLiteral("id")).toInt(), object);
    }
    const QJsonObject initResponse = responses.value(1);
    const QJsonObject listResponse = responses.value(2);
    const QJsonObject callResponse = responses.value(3);
    if (!initResponse.value(QStringLiteral("result")).isObject()
        || !listResponse.value(QStringLiteral("result")).isObject()
        || !callResponse.value(QStringLiteral("result")).isObject())
    {
        if (errorMessage)
            *errorMessage = QStringLiteral("helper 未完成 initialize → tools/list → tag_list 往返；"
                                           "请检查端点配置与当前权限档位（exit=%1 output=%2 stderr=%3）")
                                .arg(process.exitCode())
                                .arg(QString::fromUtf8(output.left(300)),
                                     QString::fromUtf8(diagnosticStderr.left(300)));
        return {};
    }
    const QJsonArray tools = listResponse.value(QStringLiteral("result")).toObject()
                                 .value(QStringLiteral("tools")).toArray();
    const QJsonObject callResult = callResponse.value(QStringLiteral("result")).toObject();
    if (callResult.value(QStringLiteral("isError")).toBool()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("helper 调用 tag_list 返回工具错误；请检查数据库状态与权限设置");
        return {};
    }
    const int expected = mcp::toolNamesForTier(m_accessTier).size();
    if (tools.size() != expected) {
        if (errorMessage)
            *errorMessage = QStringLiteral("工具目录与当前权限档位不一致（%1≠%2），请重新连接客户端")
                                .arg(tools.size()).arg(expected);
        return {};
    }
    return QStringLiteral("连接正常：当前库 %1；权限档位：%2；helper 暴露 %3 项工具。")
        .arg(databasePath(), permissionScopeText()).arg(tools.size());
}

bool McpTagController::setReadOnly(bool value)
{
    if (value) {
        if (m_accessTier == mcp::McpAccessTier::MergeRequest)
            return applyAccessTier(mcp::McpAccessTier::ReadOnly, nullptr);
        return true;
    }
    return applyAccessTier(mcp::McpAccessTier::MergeRequest, nullptr);
}
void McpTagController::showMergePermissions()
{
    QDialog dialog(m_merge->confirmationParent);
    dialog.setWindowTitle(tr("当前库归并权限"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    layout->addLayout(form);
    auto *ids = new QLineEdit(&dialog);
    QStringList existing;
    for (auto id : m_merge->locked)
        existing.append(QString::number(id));
    existing.sort();
    ids->setText(existing.join(","));
    form->addRow(tr("锁定标签 ID（逗号分隔，含别名）"), ids);
    auto *save = new QPushButton(tr("保存锁定并撤销会话授权"), &dialog);
    layout->addWidget(save);
    connect(save, &QPushButton::clicked, &dialog, [&] {
        QSet<qint64> locked;
        QStringList values;
        for (const auto &part : ids->text().split(',', Qt::SkipEmptyParts)) {
            const auto id = part.trimmed().toLongLong();
            if (id <= 0) {
                QMessageBox::warning(&dialog, tr("无效 ID"), tr("请填写正整数标签 ID"));
                return;
            }
            locked.insert(id);
            values.append(QString::number(id));
        }
        m_merge->grant = {};
        m_merge->plans.clear();
        QSettings settings(m_paths.settingsFile(), QSettings::IniFormat);
        settings.setValue("Mcp/LockedTagIds", values);
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            m_merge->setBlocked(tr("无法保存锁定设置"));
            QMessageBox::warning(&dialog, tr("保存失败"), m_merge->blockReason);
            return;
        }
        m_merge->locked = locked;
        dialog.accept();
    });

    // Do not enable unattended writes until the cross-platform recovery and packaging
    // gates have passed. This gate cannot be overridden by settings or IPC.
    constexpr bool releaseApproved = false;
    auto *category = new QSpinBox(&dialog);
    category->setRange(1, 999999999);
    form->addRow(tr("L2 限定分类 ID"), category);
    auto *authorize = new QPushButton(tr("授权本次会话自动归并（尚未开放）"), &dialog);
    layout->addWidget(authorize);
    authorize->setEnabled(releaseApproved && isListening() && !m_readOnly && !m_merge->writeBlocked);
    category->setEnabled(authorize->isEnabled());
    connect(authorize, &QPushButton::clicked, &dialog, [&] {
        if (!releaseApproved || !isListening() || m_readOnly || m_merge->writeBlocked)
            return;
        QMessageBox prompt(QMessageBox::Warning, tr("允许 AI 自动归并？"),
            tr("当前库 %1，分类 %2，30 分钟内每批最多 30 个源、2000 条关联，共 100 个源、10000 条关联。"
               "程序无法保证语义等价，可能误合并。撤销仍需确认。")
                .arg(databasePath()).arg(category->value()),
            QMessageBox::Yes | QMessageBox::Cancel, &dialog);
        prompt.setTextFormat(Qt::PlainText);
        prompt.setDefaultButton(QMessageBox::Cancel);
        const auto session = m_host->sessionId();
        if (prompt.exec() == QMessageBox::Yes && isListening() && session == m_host->sessionId()
            && !m_readOnly && !m_merge->writeBlocked && m_merge->stamp() == m_merge->initialStamp) {
            m_merge->plans.clear();
            m_merge->grant = {session, m_merge->initialStamp, category->value(), QDeadlineTimer(1800000)};
            dialog.accept();
        }
    });
    dialog.exec();
}

void McpTagController::showMergeHistory()
{
    QDialog dialog(m_merge->confirmationParent);
    dialog.setWindowTitle(tr("标签归并记录 · 本地审计"));
    dialog.resize(800, 600);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    auto *detail = new QPlainTextEdit(&dialog);
    detail->setReadOnly(true);
    auto *undo = new QPushButton(tr("预览并撤销选中批次"), &dialog);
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
        undo->setEnabled(isListening() && !m_readOnly && !m_merge->writeBlocked
                         && record.status == "committed" && record.undoOf.isEmpty()
                         && m_merge->canUndo(record));
    });
    connect(undo, &QPushButton::clicked, &dialog, [&] {
        auto result = dispatchTool(mcp::undoPreviewTool,
            {{"operation_id", list->currentItem()->data(Qt::UserRole).toString()}});
        if (result.ok)
            result = dispatchTool(mcp::undoApplyTool, {{"undo_plan_id", result.result["undo_plan_id"]},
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

void McpTagController::setMergeConfirmationHandler(McpMergeConfirmationHandler handler)
{
    if (m_merge)
        m_merge->confirmationHandler = std::move(handler);
}

void McpTagController::setConfirmationParent(QWidget *parent)
{
    if (m_merge)
        m_merge->confirmationParent = parent;
}

void McpTagController::setTagMergePlanTtlMs(qint64 ttlMs)
{
    if (m_merge)
        m_merge->planTtlMs = qBound<qint64>(qint64(0), ttlMs, qint64(3600000));
}

void McpTagController::setBackupDirectoryOverride(const QString &directory)
{
    if (m_merge)
        m_merge->backupDirectoryOverride = directory;
}

void McpTagController::setJournalDirectoryOverride(const QString &directory)
{
    if (m_merge) {
        m_merge->journalDirectoryOverride = directory;
        m_merge->operations.clear();
        m_merge->clearBlocked();
        m_merge->loadJournal();
    }
}

void McpTagController::setJournalPostCommitFailureForTesting(bool enabled)
{
    if (m_merge)
        m_merge->failPostCommitJournalOnce = enabled;
}

bool McpTagController::tagMergeWriteBlocked() const
{
    return m_merge && m_merge->writeBlocked;
}

QString McpTagController::tagMergeBlockReason() const
{
    return m_merge ? m_merge->blockReason : QString();
}

QJsonArray McpTagController::localTagMergeHistory() const
{
    return mergeHistory(true);
}

QJsonArray McpTagController::mergeHistory(bool local) const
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

LocalMcpToolResult McpTagController::dispatchTool(const QString &tool, const QJsonObject &arguments)
{
    if (!m_enabled || m_host == nullptr || !m_host->isListening()) {
        return LocalMcpToolResult::failure(QStringLiteral("MCP_DISABLED"),
                                           QStringLiteral("DarkEye MCP 本地服务未启用"));
    }
    if (!mcp::toolNames().contains(tool))
        return LocalMcpToolResult::failure(QStringLiteral("UNKNOWN_TOOL"),
                                           QStringLiteral("未知工具：%1").arg(tool));
    if (!mcp::toolNamesForTier(m_accessTier).contains(tool)) {
        return LocalMcpToolResult::failure(
            QStringLiteral("PERMISSION_DENIED"),
            QStringLiteral("当前为只读查询档位，工具 %1 未授权；请在 DarkEye 设置 → MCP 本地服务"
                           "切换为“允许申请归并（每批仍需 GUI 确认）”并重新连接客户端").arg(tool));
    }
    QString validationCode;
    const QString validation = mcp::validateToolArguments(tool, arguments, &validationCode);
    if (!validation.isEmpty()) {
        return LocalMcpToolResult::failure(
            validationCode.isEmpty() ? QStringLiteral("INVALID_PARAMS") : validationCode,
            validation);
    }
    if (tool == mcp::tagListTool)
        return handleTagList(arguments);
    if (tool == mcp::tagListRedirectsTool)
        return handleTagListRedirects(arguments);
    if (tool == mcp::tagGetContextTool)
        return handleTagGetContext(arguments);
    if (tool == mcp::tagSearchTool)
        return handleTagSearch(arguments);
    if (tool == mcp::tagMergePreviewTool)
        return handleTagMergePreview(arguments);
    if (tool == mcp::historyTool)
        return LocalMcpToolResult::success({{"operations", mergeHistory(false)}});
    if (tool == mcp::undoPreviewTool)
        return previewUndo(arguments.value("operation_id").toString());
    if (tool == mcp::tagMergeApplyTool || tool == mcp::undoApplyTool) {
        if (m_readOnly)
            return LocalMcpToolResult::failure("DENIED", tr("当前为只读模式"));
        auto args = arguments;
        const bool undo = tool == mcp::undoApplyTool;
        if (undo)
            args.insert("plan_id", args.take("undo_plan_id"));
        if (args.value("plan_id").toString().startsWith("undo-") != undo)
            return LocalMcpToolResult::failure("INVALID_PARAMS", tr("计划类型不匹配"));
        auto result = handleTagMergeApply(args);
        if (!result.ok) {
            m_merge->grant = {};
            if (result.errorCode == "BACKUP_FAILED" || result.errorCode == "JOURNAL_WRITE_FAILED"
                || result.errorCode == "WRITE_BLOCKED" || result.errorCode == "SQL_ERROR"
                || result.errorCode == "COMMIT_FAILED")
                result.errorMessage = tr("写入未完成，请在 DarkEye 中核对本地记录");
        }
        return result;
    }
    if (tool == mcp::tagMergeStatusTool)
        return handleTagMergeStatus(arguments);
    return LocalMcpToolResult::failure(QStringLiteral("UNKNOWN_TOOL"),
                                       QStringLiteral("未知工具：%1").arg(tool));
}

LocalMcpToolResult McpTagController::handleTagList(const QJsonObject &arguments)
{
    TagListQuery query;
    query.limit = arguments.contains(QStringLiteral("limit"))
        && !arguments.value(QStringLiteral("limit")).isUndefined()
        ? arguments.value(QStringLiteral("limit")).toInt(100) : 100;
    if (arguments.contains(QStringLiteral("cursor"))
        && arguments.value(QStringLiteral("cursor")).isString())
        query.cursor = arguments.value(QStringLiteral("cursor")).toString();
    if (arguments.contains(QStringLiteral("type_id"))) {
        query.hasTypeFilter = true;
        const QJsonValue typeIdValue = arguments.value(QStringLiteral("type_id"));
        if (!typeIdValue.isNull()) {
            qint64 typeId = 0;
            QString parseError;
            if (!mcp::parseIdString(typeIdValue, &typeId, &parseError))
                return LocalMcpToolResult::failure(QStringLiteral("INVALID_PARAMS"), parseError);
            query.typeId = typeId;
        }
    }
    const bool requestedDetails = arguments.value(QStringLiteral("include_details")).toBool(false);
    if (requestedDetails && !m_allowDetails) {
        return LocalMcpToolResult::failure(
            QStringLiteral("DETAILS_NOT_AUTHORIZED"),
            QStringLiteral("未在 DarkEye 设置中授权返回标签 detail，请在设置中开启权限后重试"));
    }
    query.includeDetails = requestedDetails;
    if (arguments.contains(QStringLiteral("alias_preview_limit")))
        query.aliasPreviewLimit = arguments.value(QStringLiteral("alias_preview_limit")).toInt();
    query.snapshotScope = m_host->snapshotScope();

    TagQueryRepository repository(m_database);
    TagQueryIssue issue;
    const TagListPage page = repository.listTags(query, &issue);
    if (issue.code != TagQueryError::None) {
        LocalMcpToolResult result;
        setIssueResult(&result, issue);
        return result;
    }

    QJsonArray tags;
    for (const auto &item : page.items) {
        QJsonObject object{
            {QStringLiteral("id"), QString::number(item.id)},
            {QStringLiteral("name"), item.name},
            {QStringLiteral("name_language"), nullableString(item.language)},
            {QStringLiteral("type_id"), nullableId(item.typeId)},
            {QStringLiteral("type_name"), nullableString(item.typeName)},
            {QStringLiteral("protected"), item.protectedTag || m_merge->locked.contains(item.id)},
            {QStringLiteral("usage_count"), item.usageCount},
            {QStringLiteral("active_count"), item.activeCount},
            {QStringLiteral("aliases"), aliasesJson(item.aliases)},
            {QStringLiteral("alias_count"), item.aliasCount},
            {QStringLiteral("aliases_truncated"), item.aliasesTruncated},
        };
        if (query.includeDetails)
            object.insert(QStringLiteral("detail"), nullableString(item.detail));
        tags.append(object);
    }
    QJsonObject result{
        {QStringLiteral("tags"), tags},
        {QStringLiteral("total"), page.total},
        {QStringLiteral("next_cursor"),
         page.nextCursor.has_value() ? QJsonValue(*page.nextCursor)
                                     : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("snapshot_token"), page.snapshotToken},
    };
    return LocalMcpToolResult::success(result);
}

LocalMcpToolResult McpTagController::handleTagListRedirects(const QJsonObject &arguments)
{
    TagListQuery query;
    query.limit = arguments.contains(QStringLiteral("limit"))
        && !arguments.value(QStringLiteral("limit")).isUndefined()
        ? arguments.value(QStringLiteral("limit")).toInt(100) : 100;
    if (arguments.contains(QStringLiteral("cursor"))
        && arguments.value(QStringLiteral("cursor")).isString())
        query.cursor = arguments.value(QStringLiteral("cursor")).toString();
    if (arguments.contains(QStringLiteral("root_id"))) {
        const QJsonValue rootValue = arguments.value(QStringLiteral("root_id"));
        if (!rootValue.isNull()) {
            qint64 rootId = 0;
            QString parseError;
            if (!mcp::parseIdString(rootValue, &rootId, &parseError))
                return LocalMcpToolResult::failure(QStringLiteral("INVALID_PARAMS"), parseError);
            query.rootId = rootId;
        }
    }
    query.snapshotScope = m_host->snapshotScope();

    TagQueryRepository repository(m_database);
    TagQueryIssue issue;
    const TagRedirectPage page = repository.listRedirects(query, &issue);
    if (issue.code != TagQueryError::None) {
        LocalMcpToolResult result;
        setIssueResult(&result, issue);
        return result;
    }
    QJsonArray redirects;
    for (const auto &item : page.items) {
        redirects.append(QJsonObject{
            {QStringLiteral("id"), QString::number(item.id)},
            {QStringLiteral("name"), item.name},
            {QStringLiteral("name_language"), nullableString(item.language)},
            {QStringLiteral("target_id"), QString::number(item.targetId)},
            {"protected", isProtectedTagId(item.id) || m_merge->locked.contains(item.id)},
            {QStringLiteral("anomaly"), nullableString(item.anomaly)},
        });
    }
    return LocalMcpToolResult::success(QJsonObject{
        {QStringLiteral("redirects"), redirects},
        {QStringLiteral("total"), page.total},
        {QStringLiteral("next_cursor"),
         page.nextCursor.has_value() ? QJsonValue(*page.nextCursor)
                                     : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("snapshot_token"), page.snapshotToken},
    });
}

LocalMcpToolResult McpTagController::handleTagGetContext(const QJsonObject &arguments)
{
    TagContextQuery query;
    const QJsonArray ids = arguments.value(QStringLiteral("tag_ids")).toArray();
    query.tagIds.reserve(ids.size());
    for (const QJsonValue &value : ids) {
        qint64 id = 0;
        QString parseError;
        if (!mcp::parseIdString(value, &id, &parseError))
            return LocalMcpToolResult::failure(QStringLiteral("INVALID_PARAMS"), parseError);
        query.tagIds.append(id);
    }
    const bool requestedDetails = arguments.value(QStringLiteral("include_details")).toBool(false);
    if (requestedDetails && !m_allowDetails) {
        return LocalMcpToolResult::failure(
            QStringLiteral("DETAILS_NOT_AUTHORIZED"),
            QStringLiteral("未在 DarkEye 设置中授权返回标签 detail，请在设置中开启权限后重试"));
    }
    query.includeDetails = requestedDetails;
    query.sampleLimit = arguments.contains(QStringLiteral("sample_limit"))
        ? arguments.value(QStringLiteral("sample_limit")).toInt(0) : 0;
    if (query.sampleLimit > 0 && !m_allowSamples) {
        return LocalMcpToolResult::failure(
            QStringLiteral("SAMPLES_NOT_AUTHORIZED"),
            QStringLiteral("未在 DarkEye 设置中授权返回作品样本，请在设置中开启权限后重试"));
    }
    query.snapshotScope = m_host->snapshotScope();

    TagQueryRepository repository(m_database);
    TagQueryIssue issue;
    const auto items = repository.getContext(query, &issue);
    if (!items.has_value() || issue.code != TagQueryError::None) {
        LocalMcpToolResult result;
        setIssueResult(&result, issue);
        if (issue.code == TagQueryError::None)
            result = LocalMcpToolResult::failure(QStringLiteral("SQL_ERROR"),
                                                 QStringLiteral("读取标签上下文失败"));
        return result;
    }

    QJsonArray tags;
    for (const auto &item : *items) {
        QJsonObject object{
            {QStringLiteral("id"), QString::number(item.id)},
            {QStringLiteral("name"), item.name},
            {QStringLiteral("name_language"), nullableString(item.language)},
            {QStringLiteral("type_id"), nullableId(item.typeId)},
            {QStringLiteral("type_name"), nullableString(item.typeName)},
            {QStringLiteral("protected"), item.protectedTag || m_merge->locked.contains(item.id)},
            {QStringLiteral("usage_count"), item.usageCount},
            {QStringLiteral("active_count"), item.activeCount},
            {QStringLiteral("aliases"), aliasesJson(item.aliases)},
        };
        if (query.includeDetails)
            object.insert(QStringLiteral("detail"), nullableString(item.detail));
        QJsonArray cooccurring;
        for (const auto &co : item.cooccurring) {
            cooccurring.append(QJsonObject{
                {QStringLiteral("id"), QString::number(co.id)},
                {QStringLiteral("name"), co.name},
                {QStringLiteral("type_id"), nullableId(co.typeId)},
                {QStringLiteral("type_name"), nullableString(co.typeName)},
                {QStringLiteral("count"), co.count},
                {QStringLiteral("protected"), co.protectedTag || m_merge->locked.contains(co.id)},
            });
        }
        object.insert(QStringLiteral("cooccurring_tags"), cooccurring);
        if (query.sampleLimit > 0) {
            QJsonArray samples;
            for (const auto &sample : item.samples) {
                samples.append(QJsonObject{
                    {QStringLiteral("work_id"), QString::number(sample.workId)},
                    {QStringLiteral("serial_number"), sample.serialNumber},
                    {QStringLiteral("title"), sample.title},
                    {QStringLiteral("release_date"), sample.releaseDate},
                });
            }
            object.insert(QStringLiteral("samples"), samples);
        }
        tags.append(object);
    }
    return LocalMcpToolResult::success(QJsonObject{{QStringLiteral("tags"), tags}});
}

LocalMcpToolResult McpTagController::handleTagSearch(const QJsonObject &arguments)
{
    TagSearchQuery query;
    query.query = arguments.value(QStringLiteral("query")).toString().trimmed();
    query.limit = arguments.contains(QStringLiteral("limit"))
        ? arguments.value(QStringLiteral("limit")).toInt() : 20;
    query.snapshotScope = m_host->snapshotScope();

    TagQueryRepository repository(m_database);
    TagQueryIssue issue;
    const TagSearchPage page = repository.searchTags(query, &issue);
    if (issue.code != TagQueryError::None) {
        LocalMcpToolResult result;
        setIssueResult(&result, issue);
        return result;
    }
    QJsonArray items;
    for (const auto &item : page.items) {
        items.append(QJsonObject{
            {QStringLiteral("id"), QString::number(item.id)},
            {QStringLiteral("name"), item.name},
            {QStringLiteral("name_language"), nullableString(item.language)},
            {QStringLiteral("type_id"), nullableId(item.typeId)},
            {QStringLiteral("type_name"), nullableString(item.typeName)},
            {QStringLiteral("protected"), item.protectedTag || m_merge->locked.contains(item.id)},
            {QStringLiteral("usage_count"), item.usageCount},
            {QStringLiteral("active_count"), item.activeCount},
            {QStringLiteral("alias_count"), item.aliasCount},
            {QStringLiteral("matched_field"), item.matchedField},
            {QStringLiteral("matched_name"), item.matchedName},
            {QStringLiteral("matched_alias_id"),
             item.matchedAliasId > 0 ? QJsonValue(QString::number(item.matchedAliasId))
                                     : QJsonValue(QJsonValue::Null)},
        });
    }
    return LocalMcpToolResult::success(QJsonObject{
        {QStringLiteral("items"), items},
        {QStringLiteral("truncated"), page.truncated},
        {QStringLiteral("candidate_only"), true},
        {QStringLiteral("note"),
         QStringLiteral("命中仅为候选，不表示标签等价；请用 tag_get_context 核对后再预览归并")},
    });
}

LocalMcpToolResult McpTagController::handleTagMergePreview(const QJsonObject &arguments)
{
    if (!m_merge)
        return LocalMcpToolResult::failure(QStringLiteral("INTERNAL_ERROR"),
                                           QStringLiteral("标签归并服务尚未初始化"));
    QList<TagMergeInput> inputs;
    const QJsonArray merges = arguments.value(QStringLiteral("merges")).toArray();
    for (const QJsonValue &entryValue : merges) {
        const QJsonObject entry = entryValue.toObject();
        qint64 targetId = 0;
        QString parseError;
        if (!mcp::parseIdString(entry.value(QStringLiteral("target_id")), &targetId, &parseError))
            return LocalMcpToolResult::failure(QStringLiteral("INVALID_PARAMS"), parseError);
        const QString relation = entry.contains(QStringLiteral("relation"))
            ? entry.value(QStringLiteral("relation")).toString(QStringLiteral("equivalent"))
            : QStringLiteral("equivalent");
        const QString reason = entry.value(QStringLiteral("reason")).toString();
        const QJsonArray sources = entry.value(QStringLiteral("source_ids")).toArray();
        for (const QJsonValue &sourceValue : sources) {
            qint64 sourceId = 0;
            if (!mcp::parseIdString(sourceValue, &sourceId, &parseError))
                return LocalMcpToolResult::failure(QStringLiteral("INVALID_PARAMS"), parseError);
            inputs.append({sourceId, targetId, reason, relation});
        }
    }
    const bool requestedDetails =
        arguments.value(QStringLiteral("include_details")).toBool(false);
    if (requestedDetails && !m_allowDetails) {
        return LocalMcpToolResult::failure(
            QStringLiteral("DETAILS_NOT_AUTHORIZED"),
            QStringLiteral("未在 DarkEye 设置中授权返回标签 detail，请在设置中开启权限后重试"));
    }
    TagMergeService service(m_database);
    TagMergePlan plan;
    QString errorCode;
    QString errorMessage;
    if (!service.buildPlan(inputs, &plan, &errorCode, &errorMessage)) {
        return LocalMcpToolResult::failure(
            errorCode.isEmpty() ? QStringLiteral("TAG_MERGE_PREVIEW_FAILED") : errorCode,
            errorMessage);
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    m_merge->pruneExpiredPlans(nowMs);
    McpTagController::MergePrivate::CachedPlan cached;
    cached.planId = randomMergeKey(QStringLiteral("plan-"));
    cached.databaseIdentity = plan.databaseIdentity;
    cached.sessionId = m_host != nullptr ? m_host->sessionId() : QString();
    cached.planHash = computeMergePlanHash(plan.merges, plan.snapshotHash, plan.databaseIdentity);
    cached.expiresAtMs = nowMs + m_merge->planTtlMs;
    if (m_merge->touchesLocked(plan.scopeTagIds))
        return LocalMcpToolResult::failure("PROTECTED_TAG", tr("涉及锁定的根标签或别名"));
    plan.requiresExplicitConfirmation = !m_merge->grant.permits(plan, cached.sessionId, m_merge->stamp());
    cached.plan = plan;
    cached.summary = mergePlanSummary(plan);
    m_merge->plans.insert(cached.planId, cached);
    return LocalMcpToolResult::success(
        m_merge->previewResult(plan, cached, requestedDetails && m_allowDetails));
}

LocalMcpToolResult McpTagController::previewUndo(const QString &id)
{
    const auto record = m_merge->operations.value(id);
    if (record.status != "committed" || !record.undoOf.isEmpty()
        || record.databaseIdentity != TagMergeService::databaseIdentity(m_database)
        || !m_merge->canUndo(record))
        return LocalMcpToolResult::failure("UNDO_CONFLICT", tr("仅可撤销当前库未撤销的归并，请先撤销后续重叠批次"));
    MergePrivate::CachedPlan cached;
    cached.undoOf = id;
    cached.summary = record.summary;
    auto &plan = cached.plan;
    plan.scopeTagIds = m_merge->scopeIds(record);
    if (m_merge->touchesLocked(plan.scopeTagIds))
        return LocalMcpToolResult::failure("PROTECTED_TAG", tr("涉及锁定的根标签或别名"));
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
        return LocalMcpToolResult::failure("UNDO_CONFLICT", tr("数据或原主键已变化，无法安全撤销"));
    cached.planId = randomMergeKey(QStringLiteral("undo-"));
    cached.databaseIdentity = record.databaseIdentity;
    cached.sessionId = m_host->sessionId();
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
    return LocalMcpToolResult::success({{"undo_plan_id", cached.planId}, {"operation_id", id},
        {"summary", record.summary}, {"merges", record.merges}, {"requires_explicit_confirmation", true},
        {"tags", restored}, {"tags_truncated", restored.size() < plan.scopeTagIds.size()},
        {"expires_at_ms", cached.expiresAtMs}, {"plan_hash", QString::fromLatin1(cached.planHash)}});
}

LocalMcpToolResult McpTagController::handleTagMergeApply(const QJsonObject &arguments)
{
    if (!m_merge)
        return LocalMcpToolResult::failure(QStringLiteral("INTERNAL_ERROR"),
                                           QStringLiteral("标签归并服务尚未初始化"));
    const QString planId = arguments.value(QStringLiteral("plan_id")).toString();
    const QString requestId = arguments.value(QStringLiteral("request_id")).toString();
    if (m_merge->stamp() != m_merge->initialStamp)
        m_merge->setBlocked(tr("数据库文件已替换"));
    if (m_merge->writeBlocked) {
        return LocalMcpToolResult::failure(
            QStringLiteral("WRITE_BLOCKED"),
            m_merge->blockReason.isEmpty()
                ? QStringLiteral("标签归并写入已被阻止，请人工核对本地操作日志")
                : m_merge->blockReason);
    }
    const QString currentIdentity = TagMergeService::databaseIdentity(m_database);
    if (auto *existing = m_merge->findByRequestId(requestId)) {
        if (existing->planId != planId) {
            return LocalMcpToolResult::failure(
                QStringLiteral("REQUEST_ID_CONFLICT"),
                QStringLiteral("同一 request_id 已绑定其他计划，拒绝覆盖"));
        }
        if (existing->databaseIdentity != currentIdentity) {
            return LocalMcpToolResult::failure(
                QStringLiteral("WRONG_DATABASE"),
                QStringLiteral("该 request_id 属于其他数据库，不能重放"));
        }
        if (existing->status == QStringLiteral("rejected")
            || existing->status == QStringLiteral("rolled_back"))
        {
            return LocalMcpToolResult::failure(
                existing->failureCode.isEmpty()
                    ? (existing->status == QStringLiteral("rejected")
                           ? QStringLiteral("REJECTED") : QStringLiteral("ROLLED_BACK"))
                    : existing->failureCode,
                existing->failureMessage);
        }
        return LocalMcpToolResult::success(m_merge->operationResult(*existing, true));
    }
    if (auto *used = m_merge->findByPlanId(planId)) {
        Q_UNUSED(used);
        return LocalMcpToolResult::failure(
            QStringLiteral("PLAN_ALREADY_USED"),
            QStringLiteral("该 plan_id 已被其他请求使用，请重新预览生成新计划"));
    }
    auto planIt = m_merge->plans.find(planId);
    if (planIt == m_merge->plans.end()) {
        return LocalMcpToolResult::failure(
            QStringLiteral("PLAN_NOT_FOUND"),
            QStringLiteral("计划不存在、已过期或已使用，请重新预览"));
    }
    const auto cached = planIt.value();
    if (!cached.consumedByOperationId.isEmpty()) {
        return LocalMcpToolResult::failure(
            QStringLiteral("PLAN_ALREADY_USED"),
            QStringLiteral("该 plan_id 已被其他请求使用，请重新预览生成新计划"));
    }
    if (!m_enabled || m_host == nullptr || !m_host->isListening()) {
        return LocalMcpToolResult::failure(QStringLiteral("DENIED"),
                                           QStringLiteral("DarkEye MCP 服务未启用，无写入许可"));
    }
    if (cached.sessionId != m_host->sessionId()) {
        return LocalMcpToolResult::failure(
            QStringLiteral("PLAN_SESSION_MISMATCH"),
            QStringLiteral("计划绑定到其他 MCP 会话，请在当前会话重新预览"));
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs > cached.expiresAtMs) {
        m_merge->plans.erase(planIt);
        return LocalMcpToolResult::failure(QStringLiteral("PLAN_EXPIRED"),
                                           QStringLiteral("预览计划已过期，请重新预览"));
    }
    if (cached.databaseIdentity != currentIdentity) {
        return LocalMcpToolResult::failure(
            QStringLiteral("WRONG_DATABASE"),
            QStringLiteral("预览计划绑定到其他数据库，请重新预览"));
    }
    if (cached.planHash
        != computeMergePlanHash(cached.plan.merges, cached.plan.snapshotHash,
                                cached.databaseIdentity))
    {
        return LocalMcpToolResult::failure(QStringLiteral("PLAN_INTEGRITY"),
                                           QStringLiteral("预览计划哈希校验失败，请重新预览"));
    }
    if (m_merge->applyInProgress) {
        return LocalMcpToolResult::failure(
            QStringLiteral("BUSY"),
            QStringLiteral("另一个标签归并请求正在等待确认或执行，请稍后重试"));
    }
    m_merge->applyInProgress = true;

    const qint64 operationCreatedMs = QDateTime::currentMSecsSinceEpoch();
    McpTagController::MergePrivate::OperationRecord op;
    op.sequence = ++m_merge->lastSequence;
    op.fileStamp = m_merge->initialStamp;
    op.undoOf = cached.undoOf;
    op.operationId = randomMergeKey(QStringLiteral("op-"));
    op.requestId = requestId;
    op.planId = planId;
    op.planHash = QString::fromLatin1(cached.planHash);
    op.databaseIdentity = cached.databaseIdentity;
    op.sessionId = cached.sessionId;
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

    const bool automatic = op.undoOf.isEmpty() && !cached.plan.requiresExplicitConfirmation
        && m_merge->grant.permits(cached.plan, cached.sessionId, m_merge->stamp());

    auto finishApply = [this, op, cached, automatic, planId, displaySummary](
                           McpMergeDecision decision, const QString &overrideCode,
                           const QString &overrideMessage) mutable -> LocalMcpToolResult {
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
            return LocalMcpToolResult::failure(code, message);
        };

        if (decision != McpMergeDecision::Approved) {
            if (!overrideCode.isEmpty())
                return rejectOperation(overrideCode, overrideMessage);
            if (decision == McpMergeDecision::Denied) {
                return rejectOperation(QStringLiteral("DENIED"),
                                       QStringLiteral("用户在 DarkEye GUI 中未批准该标签归并批次"));
            }
            return rejectOperation(QStringLiteral("CANCELLED"),
                                   QStringLiteral("用户在 DarkEye GUI 中取消了该标签归并批次"));
        }

        // Re-check current settings/session/database/plan after the confirmation
        // dialog; permission is never inferred from caller arguments.
        if (!m_enabled || m_host == nullptr || !m_host->isListening()) {
            return rejectOperation(QStringLiteral("DENIED"),
                                   QStringLiteral("确认期间 MCP 服务已停用，未执行任何写入"));
        }
        if (m_host->sessionId() != cached.sessionId) {
            return rejectOperation(QStringLiteral("PLAN_SESSION_MISMATCH"),
                                   QStringLiteral("确认期间 MCP 会话已变化，计划失效，未执行任何写入"));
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

        if (m_readOnly || m_merge->stamp() != op.fileStamp || m_merge->writeBlocked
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
            const auto prepare = [this, automatic, &op, &backupPath, &backupId, &backupSha256](
                    const TagMergeExecution &hookExecution, QString *hookCode,
                    QString *hookMessage) -> bool {
                    if (m_readOnly || !isListening() || m_host->sessionId() != op.sessionId
                        || m_merge->stamp() != op.fileStamp || m_merge->writeBlocked
                        || m_merge->touchesLocked(hookExecution.plan.scopeTagIds)
                        || (automatic && !m_merge->grant.permits(hookExecution.plan, op.sessionId,
                                                                 op.fileStamp))) {
                        *hookCode = "DENIED";
                        *hookMessage = tr("写入授权已失效");
                        return false;
                    }
                    McpTagController::MergePrivate::OperationRecord prepared = op;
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
            McpTagController::MergePrivate::OperationRecord failed =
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
            return LocalMcpToolResult::failure(executionCode, executionMessage);
        }

        McpTagController::MergePrivate::OperationRecord committed =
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
            return LocalMcpToolResult::success(result);
        }
        if (automatic) {
            m_merge->grant.sourcesLeft -= execution.plan.sources.size();
            m_merge->grant.rowsLeft -= execution.plan.sourceRelationRows;
        }
        m_merge->plans.remove(planId);
        return LocalMcpToolResult::success(m_merge->operationResult(committed, true));
    };

    const bool hasHandler = static_cast<bool>(m_merge->confirmationHandler);
    const bool hasParent = !m_merge->confirmationParent.isNull();
    if (op.undoOf.isEmpty() && !hasHandler && hasParent) {
        // Asynchronous human review: persist the pending operation so status
        // queries and crash recovery tell the truth while the GUI waits.
        QString journalError;
        if (!m_merge->writeOperationFile(op, &journalError)) {
            m_merge->operations.remove(op.operationId);
            auto plan = m_merge->plans.find(planId);
            if (plan != m_merge->plans.end())
                plan->consumedByOperationId.clear();
            m_merge->applyInProgress = false;
            return LocalMcpToolResult::failure(
                QStringLiteral("JOURNAL_WRITE_FAILED"),
                QStringLiteral("写入待确认操作日志失败，未打开确认窗口：%1").arg(journalError));
        }
        m_merge->pendingFinish = std::move(finishApply);
        m_merge->pendingOperationId = op.operationId;
        auto *dialog = new McpTagMergeDialog(displaySummary, m_merge->confirmationParent);
        dialog->setModal(false);
        dialog->setWindowModality(Qt::NonModal);
        m_merge->pendingDialog = dialog;
        connect(dialog, &QDialog::finished, this,
                [this, operationId = op.operationId, dialog](int result) {
                    const bool confirmed = result == QDialog::Accepted && dialog != nullptr
                        && dialog->userConfirmed();
                    completePendingReview(operationId, confirmed ? McpMergeDecision::Approved
                                                                 : McpMergeDecision::Cancelled);
                });
        dialog->show();
        emit mergePendingChanged(displaySummary);
        QJsonObject pendingResult =
            m_merge->operationResult(m_merge->operations.value(op.operationId), true);
        pendingResult.insert(QStringLiteral("pending"), true);
        pendingResult.insert(QStringLiteral("confirmation_required"), true);
        pendingResult.insert(
            QStringLiteral("message"),
            QStringLiteral("已在 DarkEye GUI 打开待确认窗口；请核对后明确批准或取消，"
                           "可用 tag_merge_status 查询最终状态"));
        return LocalMcpToolResult::success(pendingResult);
    }

    emit mergePendingChanged(displaySummary);
    const McpMergeDecision decision = automatic ? McpMergeDecision::Approved
                                                : m_merge->requestConfirmation(displaySummary);
    emit mergePendingChanged(QJsonObject{});
    return finishApply(decision, {}, {});
}
LocalMcpToolResult McpTagController::handleTagMergeStatus(const QJsonObject &arguments)
{
    if (!m_merge)
        return LocalMcpToolResult::failure(QStringLiteral("INTERNAL_ERROR"),
                                           QStringLiteral("标签归并服务尚未初始化"));
    const QString operationId = arguments.value(QStringLiteral("operation_id")).isString()
        ? arguments.value(QStringLiteral("operation_id")).toString() : QString();
    const QString requestId = arguments.value(QStringLiteral("request_id")).isString()
        ? arguments.value(QStringLiteral("request_id")).toString() : QString();
    McpTagController::MergePrivate::OperationRecord *record = nullptr;
    if (!operationId.isEmpty()) {
        auto it = m_merge->operations.find(operationId);
        if (it != m_merge->operations.end())
            record = &it.value();
    }
    if (!requestId.isEmpty()) {
        auto *byRequest = m_merge->findByRequestId(requestId);
        if (byRequest != nullptr) {
            if (record != nullptr && record->operationId != byRequest->operationId) {
                return LocalMcpToolResult::failure(
                    QStringLiteral("INVALID_PARAMS"),
                    QStringLiteral("operation_id 与 request_id 指向不同操作"));
            }
            record = byRequest;
        }
    }
    if (record == nullptr) {
        return LocalMcpToolResult::failure(QStringLiteral("OPERATION_NOT_FOUND"),
                                           QStringLiteral("当前数据库没有匹配的标签归并操作记录"));
    }
    if (record->databaseIdentity != TagMergeService::databaseIdentity(m_database)) {
        return LocalMcpToolResult::failure(
            QStringLiteral("WRONG_DATABASE"),
            QStringLiteral("该操作记录属于其他数据库，不能按当前数据库查询"));
    }
    return LocalMcpToolResult::success(m_merge->operationResult(*record, true));
}

} // namespace darkeye
