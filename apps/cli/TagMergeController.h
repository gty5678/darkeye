#pragma once

#include "settings/Paths.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSqlDatabase>
#include <QString>

#include <functional>
#include <memory>


namespace darkeye
{


bool createVerifiedTagBackup(QSqlDatabase database, const QString &directory, const QString &prefix,
                             QString *backupPathOut, QString *backupIdOut, QString *backupShaOut,
                          QString *errorMessage);

struct MergeResult final
{
    bool ok = true;
    QJsonObject result;
    QString errorCode;
    QString errorMessage;

    [[nodiscard]] static MergeResult success(QJsonObject value = {})
    {
        return {true, std::move(value), {}, {}};
    }
    [[nodiscard]] static MergeResult failure(QString code, QString message)
    {
        return {false, {}, std::move(code), std::move(message)};
    }
};
enum class MergeAction { Preview, Apply, History, UndoPreview, UndoApply, Status };

enum class MergeDecision
{
    Approved,
    Denied,
    Cancelled,
};

using MergeConfirmationHandler =
    std::function<MergeDecision(const QJsonObject &planSummary)>;

class TagMergeController final : public QObject
{
    Q_OBJECT
public:
    TagMergeController(QSqlDatabase database, settings::Paths paths, QObject *parent = nullptr);
    ~TagMergeController() override;
    void setMergeConfirmationHandler(MergeConfirmationHandler handler);
    // Primarily for deterministic expiry tests; environment override
    // DARKEYE_TAG_MERGE_TTL_MS is also honored at construction.
    void setTagMergePlanTtlMs(qint64 ttlMs);
    void setBackupDirectoryOverride(const QString &directory);
    void setJournalDirectoryOverride(const QString &directory);
    void setJournalPostCommitFailureForTesting(bool enabled);
    [[nodiscard]] bool tagMergeWriteBlocked() const;
    [[nodiscard]] QString tagMergeBlockReason() const;
    [[nodiscard]] QJsonArray localTagMergeHistory() const;

    [[nodiscard]] MergeResult execute(MergeAction action, const QJsonObject &arguments);

private:
    [[nodiscard]] MergeResult handleTagMergePreview(const QJsonObject &arguments);
    [[nodiscard]] MergeResult handleTagMergeApply(const QJsonObject &arguments);
    [[nodiscard]] MergeResult handleTagMergeStatus(const QJsonObject &arguments);

    [[nodiscard]] MergeResult previewUndo(const QString &id);
    [[nodiscard]] QJsonArray mergeHistory(bool local) const;

    class MergePrivate;
    std::unique_ptr<MergePrivate> m_merge;

    QSqlDatabase m_database;
};

} // namespace darkeye
