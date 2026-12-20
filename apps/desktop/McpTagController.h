#pragma once

#include "mcp/LocalMcpHost.h"
#include "mcp/McpTools.h"
#include "settings/Paths.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSqlDatabase>
#include <QString>

#include <functional>
#include <memory>

class QWidget;

namespace darkeye
{

enum class McpMergeDecision
{
    Approved,
    Denied,
    Cancelled,
};

using McpMergeConfirmationHandler =
    std::function<McpMergeDecision(const QJsonObject &planSummary)>;

struct McpPersistedSettings final
{
    bool enabled = false;
    bool allowDetails = false;
    bool allowSamples = false;
    bool readOnly = true;
    QString accessTier = QStringLiteral("disabled");
};

using McpSettingsWriter =
    std::function<bool(const McpPersistedSettings &settings, QString *errorMessage)>;

// GUI-side owner of the MCP local endpoint, tag queries and confirmed writes. Database
// access stays on the GUI thread through TagQueryRepository; bridge code only
// sees this callback and never links database or widget libraries.
class McpTagController final : public QObject
{
    Q_OBJECT

public:
    explicit McpTagController(QSqlDatabase publicDatabase, settings::Paths paths,
                              QObject *parent = nullptr,
                              McpSettingsWriter settingsWriter = {});
    ~McpTagController() override;

    McpTagController(const McpTagController &) = delete;
    McpTagController &operator=(const McpTagController &) = delete;

    [[nodiscard]] bool configuredEnabled() const;
    bool setEnabled(bool enabled, QString *errorMessage = nullptr);
    void stop();
    bool rotateToken(QString *errorMessage = nullptr);
    bool setPermissions(bool allowDetails, bool allowSamples, QString *errorMessage = nullptr);
    [[nodiscard]] mcp::McpAccessTier accessTier() const noexcept;
    bool setAccessTier(mcp::McpAccessTier tier, QString *errorMessage = nullptr);

    [[nodiscard]] bool enabled() const noexcept;
    [[nodiscard]] bool isListening() const noexcept;
    [[nodiscard]] bool allowDetails() const noexcept;
    [[nodiscard]] bool allowSamples() const noexcept;
    [[nodiscard]] QString endpointFilePath() const;
    [[nodiscard]] QString databasePath() const;
    [[nodiscard]] QString dataDirectory() const;
    [[nodiscard]] QString instanceId() const;
    [[nodiscard]] QString lastError() const;
    [[nodiscard]] QString persistenceError() const;
    bool retryPersist(QString *errorMessage = nullptr);
    [[nodiscard]] QJsonObject clientConfiguration() const;
    [[nodiscard]] QString clientConfigurationText() const;
    [[nodiscard]] QString clientTomlConfigurationText() const;
    [[nodiscard]] QString permissionScopeText() const;
    [[nodiscard]] QString testConnection(QString *errorMessage = nullptr);

    // Tests and embedding shells can replace the GUI confirmation step; the
    // production default opens McpTagMergeDialog once a parent widget is set.
    // Returning anything other than Approved never writes.
    void showMergePermissions();
    void showMergeHistory();
    bool readOnly() const { return m_readOnly; }
    bool setReadOnly(bool value);
    void setMergeConfirmationHandler(McpMergeConfirmationHandler handler);
    void setConfirmationParent(QWidget *parent);
    // Primarily for deterministic expiry tests; environment override
    // DARKEYE_MCP_TAG_MERGE_TTL_MS is also honored at construction.
    void setTagMergePlanTtlMs(qint64 ttlMs);
    void setBackupDirectoryOverride(const QString &directory);
    void setJournalDirectoryOverride(const QString &directory);
    void setJournalPostCommitFailureForTesting(bool enabled);
    [[nodiscard]] bool tagMergeWriteBlocked() const;
    [[nodiscard]] QString tagMergeBlockReason() const;
    [[nodiscard]] QJsonArray localTagMergeHistory() const;

signals:
    void stateChanged();
    void mergePendingChanged(const QJsonObject &pending);

private:
    [[nodiscard]] bool startHost(QString *errorMessage);
    bool persistCurrent(QString *errorMessage);
    [[nodiscard]] LocalMcpToolResult dispatchTool(const QString &tool,
                                                  const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagList(const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagListRedirects(const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagGetContext(const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagSearch(const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagMergePreview(const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagMergeApply(const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagMergeStatus(const QJsonObject &arguments);

    [[nodiscard]] LocalMcpToolResult previewUndo(const QString &id);
    [[nodiscard]] QJsonArray mergeHistory(bool local) const;
    bool applyAccessTier(mcp::McpAccessTier tier, QString *errorMessage);
    void completePendingReview(const QString &operationId, McpMergeDecision decision,
                               const QString &overrideCode = {}, const QString &overrideMessage = {});
    void cancelPendingReview(const QString &code, const QString &message);

    class MergePrivate;
    std::unique_ptr<MergePrivate> m_merge;

    QSqlDatabase m_database;
    settings::Paths m_paths;
    std::unique_ptr<LocalMcpHost> m_host;
    McpSettingsWriter m_settingsWriter;
    bool m_readOnly = true;
    bool m_enabled = false;
    mcp::McpAccessTier m_accessTier = mcp::McpAccessTier::Disabled;
    bool m_allowDetails = false;
    bool m_allowSamples = false;
    QString m_lastError;
    QString m_persistError;
};

} // namespace darkeye
