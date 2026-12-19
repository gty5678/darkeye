#pragma once

#include "mcp/LocalMcpHost.h"
#include "settings/Paths.h"

#include <QJsonObject>
#include <QObject>
#include <QSqlDatabase>
#include <QString>

#include <functional>
#include <memory>

namespace darkeye
{

struct McpPersistedSettings final
{
    bool enabled = false;
    bool allowDetails = false;
    bool allowSamples = false;
};

using McpSettingsWriter =
    std::function<bool(const McpPersistedSettings &settings, QString *errorMessage)>;

// GUI-side owner of the MCP local endpoint and read-only tag tools. Database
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

signals:
    void stateChanged();

private:
    [[nodiscard]] bool startHost(QString *errorMessage);
    bool persistCurrent(QString *errorMessage);
    [[nodiscard]] LocalMcpToolResult dispatchTool(const QString &tool,
                                                  const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagList(const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagListRedirects(const QJsonObject &arguments);
    [[nodiscard]] LocalMcpToolResult handleTagGetContext(const QJsonObject &arguments);

    QSqlDatabase m_database;
    settings::Paths m_paths;
    std::unique_ptr<LocalMcpHost> m_host;
    McpSettingsWriter m_settingsWriter;
    bool m_enabled = false;
    bool m_allowDetails = false;
    bool m_allowSamples = false;
    QString m_lastError;
    QString m_persistError;
};

} // namespace darkeye
