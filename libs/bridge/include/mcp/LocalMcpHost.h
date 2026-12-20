#pragma once

#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>

#include <functional>
#include <memory>

namespace darkeye
{

struct LocalMcpToolResult final
{
    bool ok = true;
    QJsonObject result;
    QString errorCode;
    QString errorMessage;

    [[nodiscard]] static LocalMcpToolResult success(QJsonObject value = {})
    {
        return {true, std::move(value), {}, {}};
    }
    [[nodiscard]] static LocalMcpToolResult failure(QString code, QString message)
    {
        return {false, {}, std::move(code), std::move(message)};
    }
};

using LocalMcpToolDispatcher =
    std::function<LocalMcpToolResult(const QString &tool, const QJsonObject &arguments)>;

struct LocalMcpHostConfig final
{
    QString dataDirectory;
    QString databasePath;
    // Capability manifest shared with the settings UI and stdio helper.
    QString accessTier; // disabled | read_only | merge_request
    QSet<QString> allowedTools;
    LocalMcpToolDispatcher dispatcher;
};

// Loopback-free Qt local IPC endpoint owned by the GUI process. Only the
// current OS user can connect (QLocalServer::UserAccessOption) and every
// connection must present the per-session random token from the protected
// discovery file before issuing bounded read-only tool requests.
class LocalMcpHost final : public QObject
{
    Q_OBJECT

public:
    static constexpr int ipcProtocolVersion = 1;
    static constexpr qsizetype maxFrameBytes = 1024 * 1024;
    static constexpr int maxConnections = 8;

    explicit LocalMcpHost(QObject *parent = nullptr);
    ~LocalMcpHost() override;

    LocalMcpHost(const LocalMcpHost &) = delete;
    LocalMcpHost &operator=(const LocalMcpHost &) = delete;

    bool start(const LocalMcpHostConfig &config, QString *errorMessage = nullptr);
    void stop();

    [[nodiscard]] bool isListening() const noexcept;
    [[nodiscard]] QString endpointName() const;
    [[nodiscard]] QString endpointFilePath() const;
    [[nodiscard]] QString dataDirectory() const;
    [[nodiscard]] QString databasePath() const;
    [[nodiscard]] QString instanceId() const;
    [[nodiscard]] QString sessionId() const;
    [[nodiscard]] QString snapshotScope() const;
    [[nodiscard]] QString lastError() const;
    [[nodiscard]] int activeConnections() const noexcept;

signals:
    void stateChanged();

private:
    class Private;
    std::unique_ptr<Private> d;
};

} // namespace darkeye
