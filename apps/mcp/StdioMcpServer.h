#pragma once

#include <QByteArray>
#include <QDeadlineTimer>
#include <QEvent>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <deque>
#include <memory>
#include <thread>

namespace darkeye
{

class LocalMcpClient;
struct LocalMcpToolResult;

// Minimal MCP stdio transport (one UTF-8 JSON-RPC 2.0 object per line, max
// 1 MiB). Blocking stdin reads live in a dedicated reader thread; tool calls
// run on a cancellable worker with a bounded timeout so notifications,
// cancellation and stdin EOF stay responsive. Only protocol frames are written
// to stdout while diagnostics go to stderr.
class StdioMcpServer final : public QObject
{
    Q_OBJECT

public:
    explicit StdioMcpServer(QString endpointFilePath, QObject *parent = nullptr);
    ~StdioMcpServer() override;

    StdioMcpServer(const StdioMcpServer &) = delete;
    StdioMcpServer &operator=(const StdioMcpServer &) = delete;

    static constexpr int maxQueuedToolCalls = 4;
    static constexpr int defaultToolTimeoutMs = 10000;

    void start();
    void stop();
    void setToolTimeoutMs(int timeoutMs);

signals:
    void finished();

protected:
    bool event(QEvent *event) override;

private:
    void readerLoop();
    void postLine(QByteArray line, bool tooLarge);
    void postEof();
    void handleEof();
    void handleLine(const QByteArray &line, bool tooLarge);
    void handleCancelNotification(const QJsonObject &params);
    void handleToolsCall(const QJsonValue &id, const QJsonObject &params);
    void enqueueToolCall(const QJsonValue &id, const QString &tool, const QJsonObject &arguments);
    void startNextToolCallIfIdle();
    void onToolCallFinished(quint64 sequence, const QJsonValue &id,
                            const LocalMcpToolResult &result);
    void sendToolCallResult(const QJsonValue &id, const LocalMcpToolResult &result);
    void joinWorker();
    void clearPendingJobs();
    void sendJson(const QJsonObject &object);
    void sendResult(const QJsonValue &id, const QJsonObject &result);
    void sendError(const QJsonValue &id, int code, const QString &message);
    void sendToolExecutionError(const QJsonValue &id, const LocalMcpToolResult &result);
    void loadEndpointCapabilities();
    [[nodiscard]] bool structuredOutputs() const;

    struct ToolJob final
    {
        quint64 sequence = 0;
        QJsonValue id;
        QString tool;
        QJsonObject arguments;
        QDeadlineTimer deadline;
    };

    QString m_endpointFile;
    std::thread m_reader;
    std::thread m_worker;
    std::deque<ToolJob> m_pendingJobs;
    std::shared_ptr<std::atomic_bool> m_activeCancel;
    QJsonValue m_activeRequestId;
    quint64 m_nextSequence = 0;
    quint64 m_activeSequence = 0;
    quint64 m_workerSequence = 0;
    int m_toolTimeoutMs = defaultToolTimeoutMs;
    bool m_capabilitiesLoaded = false;
    bool m_initializeReceived = false;
    bool m_clientInitialized = false;
    QString m_negotiatedVersion = QStringLiteral("2025-06-18");
    QString m_accessTier = QStringLiteral("read_only");
    QStringList m_allowedTools;
    std::atomic_bool m_stop{false};
    bool m_started = false;
    bool m_stopping = false;
};

} // namespace darkeye
