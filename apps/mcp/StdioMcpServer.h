#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>

#include <atomic>
#include <memory>
#include <thread>

namespace darkeye
{

class LocalMcpClient;
struct LocalMcpToolResult;

// Minimal MCP stdio transport (one UTF-8 JSON-RPC 2.0 object per line, max
// 1 MiB). Blocking stdin reads live in a dedicated reader thread; only protocol
// frames are written to stdout while diagnostics go to stderr.
class StdioMcpServer final : public QObject
{
    Q_OBJECT

public:
    explicit StdioMcpServer(QString endpointFilePath, QObject *parent = nullptr);
    ~StdioMcpServer() override;

    StdioMcpServer(const StdioMcpServer &) = delete;
    StdioMcpServer &operator=(const StdioMcpServer &) = delete;

    void start();
    void stop();

signals:
    void finished();

private:
    void readerLoop();
    void postLine(QByteArray line, bool tooLarge);
    void postEof();
    void handleLine(const QByteArray &line, bool tooLarge);
    void handleToolsCall(const QJsonValue &id, const QJsonObject &params);
    void sendJson(const QJsonObject &object);
    void sendResult(const QJsonValue &id, const QJsonObject &result);
    void sendError(const QJsonValue &id, int code, const QString &message);
    void sendToolExecutionError(const QJsonValue &id, const LocalMcpToolResult &result);

    QString m_endpointFile;
    std::unique_ptr<LocalMcpClient> m_client;
    std::thread m_reader;
    std::atomic_bool m_stop{false};
    bool m_started = false;
};

} // namespace darkeye
