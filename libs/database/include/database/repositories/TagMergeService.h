#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

namespace darkeye
{

struct TagMergeInput final
{
    qint64 sourceId = 0;
    qint64 targetId = 0;
    QString reason;
    QString relation = QStringLiteral("equivalent");
};

struct TagMergeAliasInfo final
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
    std::optional<qint64> typeId;
};

struct TagMergeWarning final
{
    QString code;
    QString message;
    qint64 sourceId = 0;
    qint64 targetId = 0;
};

struct TagMergeSourceInfo final
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
    std::optional<qint64> typeId;
    QString typeName;
    QString color;
    std::optional<QString> detail;
    QString reason;
    QString relation;
    QList<TagMergeAliasInfo> directAliases;
    qint64 aliasCount = 0;
    qint64 relationRowCount = 0;
    qint64 targetExistingDuplicateRows = 0;
    qint64 crossSourceDuplicateRows = 0;
    qint64 migratedRelationRows = 0;
    qint64 affectedWorkIdCount = 0;
    QList<qint64> affectedWorkIds;
    bool detailDiff = false;
    QList<TagMergeWarning> warnings;
};

struct TagMergeTargetInfo final
{
    qint64 id = 0;
    QString name;
    std::optional<QString> language;
    std::optional<qint64> typeId;
    QString typeName;
    QString color;
    std::optional<QString> detail;
    QList<TagMergeAliasInfo> directAliases;
    QList<qint64> sourceIds;
};

struct TagMergePlan final
{
    // Normalized and sorted by (targetId, sourceId).
    QList<TagMergeInput> merges;
    QList<TagMergeTargetInfo> targets;
    QList<TagMergeSourceInfo> sources;
    QList<TagMergeWarning> warnings;
    QList<qint64> scopeTagIds;
    QList<qint64> affectedWorkIds;

    qint64 sourceRelationRows = 0;
    qint64 targetExistingDuplicateRows = 0;
    qint64 crossSourceDuplicateRows = 0;
    qint64 droppedDuplicateRows = 0;
    qint64 migratedRelationRows = 0;
    qint64 aliasesMigrated = 0;
    qint64 sourcesRedirected = 0;
    qint64 rootCountBefore = 0;
    qint64 rootCountAfter = 0;
    qint64 targetRootCount = 0;
    qint64 newRootCount = 0;
    qint64 affectedWorkIdCount = 0;

    bool requiresExplicitConfirmation = true;
    bool hasWarnings = false;

    QString databaseIdentity;
    QByteArray beforeSnapshot;
    QByteArray afterSnapshot;
    QByteArray snapshotHash;
    QByteArray afterSnapshotHash;
};

struct TagMergeExecution final
{
    TagMergePlan plan;
    QByteArray beforeSnapshot;
    QByteArray afterSnapshot;
    QByteArray snapshotHash;
    QByteArray afterSnapshotHash;
};

using TagMergeBeforeCommitHook =
    std::function<bool(const TagMergeExecution &execution, QString *errorCode, QString *errorMessage)>;

// Single business owner for tag redirect/merge semantics. ReferenceRepository
// delegates the original single-pair redirect to redirectTagCore so both the GUI
// and desktop previews execute exactly the same SQL.
class TagMergeService final
{
public:
    explicit TagMergeService(QSqlDatabase database);

    // Read-only preview. Starts a read snapshot (savepoint) and never writes.
    bool buildPlan(const QList<TagMergeInput> &inputs, TagMergePlan *plan,
                   QString *errorCode = nullptr, QString *errorMessage = nullptr) const;

    // Runs all merges in one outer IMMEDIATE transaction. When expectedSnapshotHash
    // is non-empty the plan is re-read under the write lock and compared byte for
    // byte; any change yields STALE_PLAN. beforeCommit runs inside the transaction
    // after all SQL succeeded and before commit; failure rolls the whole batch back.
    bool executeBatch(const QList<TagMergeInput> &inputs, const QByteArray &expectedSnapshotHash,
                      const TagMergeBeforeCommitHook &beforeCommit, TagMergeExecution *execution,
                      QString *errorCode = nullptr, QString *errorMessage = nullptr) const;

    bool undo(const TagMergePlan &plan, const TagMergeBeforeCommitHook &prepare,
              TagMergeExecution *execution, QString *code, QString *message) const;

    // Stable canonical snapshot of tags/aliases, their tag types and relation rows
    // for the supplied tag IDs. Used to verify prepared journal entries after a crash.
    static bool readSnapshotForTags(QSqlDatabase database, const QList<qint64> &tagIds,
                                    QJsonObject *snapshot, QString *errorMessage = nullptr);
    static bool verifyBackupFile(const QString &backupPath, const QString &expectedUserVersion,
                                 QString *errorMessage);
    static bool readUserVersion(const QSqlDatabase &database, QString &userVersion,
                                QString *errorMessage);
    static QString databaseIdentity(const QSqlDatabase &database);
    static QString databaseFileGeneration(const QSqlDatabase &database);

private:
    QSqlDatabase m_database;
};

// Must be called inside a caller-owned transaction. Preserves the original
// redirectTag SQL behavior and records TagsChanged through DatabaseChanges.
bool redirectTagCore(QSqlDatabase database, qint64 sourceId, qint64 targetId,
                     QString *errorMessage = nullptr);

} // namespace darkeye
