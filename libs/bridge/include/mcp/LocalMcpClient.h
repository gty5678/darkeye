#pragma once

#include "mcp/LocalMcpHost.h"

#include <QDeadlineTimer>
#include <QString>

#include <atomic>

class QLocalSocket;

namespace darkeye
{

// Client side of the Qt local MCP IPC used by the stdio helper. It never
// guesses a default database: the caller passes an explicit protected endpoint
// discovery file (normally via --endpoint-file), and each connection must
// re-read that file and re-authenticate with the current session token.
class LocalMcpClient final
{
public:
    explicit LocalMcpClient(QString endpointFilePath);
    ~LocalMcpClient();

    LocalMcpClient(const LocalMcpClient &) = delete;
    LocalMcpClient &operator=(const LocalMcpClient &) = delete;

    void setEndpointFilePath(QString endpointFilePath);
    [[nodiscard]] QString endpointFilePath() const;
    [[nodiscard]] bool isAuthenticated() const noexcept;
    [[nodiscard]] QString sessionId() const;
    [[nodiscard]] QString instanceId() const;
    void reset();

    [[nodiscard]] LocalMcpToolResult authenticate(
        int timeoutMs = 3000, const std::atomic_bool *cancelFlag = nullptr);
    [[nodiscard]] LocalMcpToolResult callTool(
        const QString &tool, const QJsonObject &arguments, int timeoutMs = 10000,
        const std::atomic_bool *cancelFlag = nullptr);
    [[nodiscard]] LocalMcpToolResult callToolUntil(
        const QString &tool, const QJsonObject &arguments, const QDeadlineTimer &deadline,
        const std::atomic_bool *cancelFlag = nullptr);

private:
    [[nodiscard]] LocalMcpToolResult authenticateUntil(
        const QDeadlineTimer &deadline, const std::atomic_bool *cancelFlag);
    [[nodiscard]] bool writeFrame(const QJsonObject &object, const QDeadlineTimer &deadline,
                                  QString *code, QString *message,
                                  const std::atomic_bool *cancelFlag = nullptr);
    [[nodiscard]] bool readFrame(QJsonObject *object, const QDeadlineTimer &deadline,
                                 QString *code, QString *message,
                                 const std::atomic_bool *cancelFlag = nullptr);
    [[nodiscard]] bool waitForBytes(qsizetype needed, const QDeadlineTimer &deadline,
                                    QString *code, QString *message,
                                    const std::atomic_bool *cancelFlag = nullptr);

    QString m_endpointFilePath;
    QLocalSocket *m_socket = nullptr;
    QByteArray m_readBuffer;
    bool m_authenticated = false;
    QString m_sessionId;
    QString m_instanceId;
    quint64 m_nextRequestId = 0;
};

} // namespace darkeye
