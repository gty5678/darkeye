#include "McpTagController.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/ReferenceRepository.h"
#include "settings/Paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QProcessEnvironment>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <atomic>
#include <chrono>
#include <thread>

using namespace darkeye;

namespace
{

bool pumpUntil(const std::function<bool()> &predicate, int timeoutMs = 6000)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QTest::qWait(5);
    }
    return predicate();
}

class StdioHarness final
{
public:
    ~StdioHarness()
    {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
    }

    bool start(const QStringList &arguments,
               const QProcessEnvironment &environment = QProcessEnvironment())
    {
        if (!environment.isEmpty())
            process.setProcessEnvironment(environment);
        QObject::connect(&process, &QProcess::readyReadStandardOutput, [this] {
            consumeOutput(process.readAllStandardOutput());
        });
        QObject::connect(&process, &QProcess::readyReadStandardError, [this] {
            stderrBytes.append(process.readAllStandardError());
        });
        QObject::connect(&process, &QProcess::finished, [this](int code, QProcess::ExitStatus status) {
            consumeOutput(process.readAllStandardOutput());
            stderrBytes.append(process.readAllStandardError());
            exited = true;
            exitCode = code;
            exitStatus = status;
        });
        QObject::connect(&process, &QProcess::errorOccurred, [this](QProcess::ProcessError) {
            processError = process.errorString();
        });
        process.start(QStringLiteral(DARKEYE_MCP_EXECUTABLE), arguments);
        return process.waitForStarted(3000);
    }

    void writeRaw(const QByteArray &bytes)
    {
        process.write(bytes);
    }

    void writeJsonLine(const QJsonObject &object)
    {
        writeRaw(QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n');
    }

    QJsonObject send(const QJsonObject &object, int timeoutMs = 5000)
    {
        const int expected = lines.size() + 1;
        writeJsonLine(object);
        if (!pumpUntil([this, expected] { return lines.size() >= expected; }, timeoutMs))
            return {};
        return messages.value(expected - 1);
    }

    bool waitForLines(int count, int timeoutMs = 5000)
    {
        return pumpUntil([this, count] { return lines.size() >= count; }, timeoutMs);
    }

    bool waitForExit(int timeoutMs = 5000)
    {
        return pumpUntil([this] { return exited; }, timeoutMs);
    }

    void closeInput()
    {
        process.closeWriteChannel();
    }

    QProcess process;
    QByteArray stdoutBytes;
    QByteArray stderrBytes;
    QByteArray pendingLine;
    QList<QByteArray> lines;
    QList<QJsonObject> messages;
    QStringList parseErrors;
    bool exited = false;
    int exitCode = -1;
    QProcess::ExitStatus exitStatus = QProcess::NormalExit;
    QString processError;

private:
    void consumeOutput(const QByteArray &chunk)
    {
        stdoutBytes.append(chunk);
        pendingLine.append(chunk);
        while (true) {
            const qsizetype newline = pendingLine.indexOf('\n');
            if (newline < 0)
                break;
            QByteArray line = pendingLine.left(newline);
            pendingLine.remove(0, newline + 1);
            if (line.endsWith('\r'))
                line.chop(1);
            if (line.trimmed().isEmpty())
                continue;
            lines.append(line);
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
            if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
                parseErrors.append(QString::fromUtf8(line.left(160)));
                messages.append(QJsonObject{});
            } else {
                messages.append(document.object());
            }
        }
    }
};

class ThreadedHost final : public QThread
{
public:
    explicit ThreadedHost(LocalMcpHostConfig hostConfig) : config(std::move(hostConfig)) {}

    ~ThreadedHost() override
    {
        stopHost();
    }

    void run() override
    {
        auto *host = new LocalMcpHost();
        QString error;
        const bool ok = host->start(config, &error);
        {
            QMutexLocker locker(&mutex);
            m_host = host;
            m_started = true;
            m_startOk = ok;
            m_startError = error;
            if (ok)
                m_endpointFile = host->endpointFilePath();
            condition.wakeAll();
        }
        if (ok)
            exec();
        delete host;
    }

    bool waitStarted(int timeoutMs = 3000)
    {
        QMutexLocker locker(&mutex);
        while (!m_started) {
            if (!condition.wait(&mutex, timeoutMs))
                return false;
        }
        return m_startOk;
    }

    QString startError() const
    {
        QMutexLocker locker(const_cast<QMutex *>(&mutex));
        return m_startError;
    }

    QString endpointFile() const
    {
        QMutexLocker locker(const_cast<QMutex *>(&mutex));
        return m_endpointFile;
    }

    void stopHost()
    {
        if (!isRunning()) {
            if (isFinished())
                wait();
            return;
        }
        LocalMcpHost *host = nullptr;
        {
            QMutexLocker locker(&mutex);
            host = m_host;
        }
        if (host != nullptr) {
            QMetaObject::invokeMethod(
                host,
                [host] {
                    host->stop();
                    QThread::currentThread()->quit();
                },
                Qt::QueuedConnection);
        } else {
            quit();
        }
        wait(5000);
    }

private:
    LocalMcpHostConfig config;
    mutable QMutex mutex;
    QWaitCondition condition;
    LocalMcpHost *m_host = nullptr;
    bool m_started = false;
    bool m_startOk = false;
    QString m_startError;
    QString m_endpointFile;
};

class PhaseServer final
{
public:
    ~PhaseServer()
    {
        stopAndJoin();
    }

    bool start(const QString &directory)
    {
        endpointName = QStringLiteral("darkeye-phase-")
            + QUuid::createUuid().toString(QUuid::Id128).left(24);
        endpointFile = QDir(directory).filePath(QStringLiteral("endpoint.json"));
        QJsonObject endpoint{
            {QStringLiteral("version"), 1},
            {QStringLiteral("ipc_protocol"), 1},
            {QStringLiteral("endpoint"), endpointName},
            {QStringLiteral("token"), token},
            {QStringLiteral("instance_id"), instanceId},
            {QStringLiteral("session_id"), sessionId},
            {QStringLiteral("read_only"), true},
            {QStringLiteral("permissions"), QJsonArray{QStringLiteral("tags:read")}},
        };
        QFile file(endpointFile);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        file.write(QJsonDocument(endpoint).toJson(QJsonDocument::Compact));
        file.close();
        thread = std::thread([this] { run(); });
        QElapsedTimer timer;
        timer.start();
        while (!ready.load() && timer.elapsed() < 3000)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return ready.load() && error.isEmpty();
    }

    void stopAndJoin()
    {
        stop.store(true);
        if (thread.joinable())
            thread.join();
        if (!endpointName.isEmpty())
            QLocalServer::removeServer(endpointName);
    }

    QString endpointFile;
    QString error;
    std::atomic<int> authDelayMs{0};
    std::atomic<int> headerDelayMs{0};
    std::atomic<int> bodyDelayMs{0};

private:
    static QByteArray encodeFrame(const QJsonObject &object)
    {
        const QByteArray payload = QJsonDocument(object).toJson(QJsonDocument::Compact);
        const quint32 length = quint32(payload.size());
        QByteArray frame(4, Qt::Uninitialized);
        frame[0] = char((length >> 24) & 0xff);
        frame[1] = char((length >> 16) & 0xff);
        frame[2] = char((length >> 8) & 0xff);
        frame[3] = char(length & 0xff);
        frame.append(payload);
        return frame;
    }

    static bool readFrame(QLocalSocket *socket, QByteArray *buffer, QJsonObject *object)
    {
        QElapsedTimer timer;
        timer.start();
        const auto need = [&](qsizetype size) {
            while (buffer->size() < size && timer.elapsed() < 5000) {
                if (socket->bytesAvailable() > 0) {
                    buffer->append(socket->readAll());
                    continue;
                }
                if (socket->state() != QLocalSocket::ConnectedState)
                    return false;
                socket->waitForReadyRead(50);
            }
            return buffer->size() >= size;
        };
        if (!need(4))
            return false;
        const auto *raw = reinterpret_cast<const uchar *>(buffer->constData());
        const quint32 length = (quint32(raw[0]) << 24) | (quint32(raw[1]) << 16)
            | (quint32(raw[2]) << 8) | quint32(raw[3]);
        if (length == 0 || length > LocalMcpHost::maxFrameBytes)
            return false;
        if (!need(4 + qsizetype(length)))
            return false;
        const QByteArray payload = buffer->mid(4, int(length));
        buffer->remove(0, int(4 + length));
        const QJsonDocument document = QJsonDocument::fromJson(payload);
        if (!document.isObject())
            return false;
        *object = document.object();
        return true;
    }

    static void delay(int milliseconds)
    {
        if (milliseconds > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
    }

    void run()
    {
        QLocalServer server;
        QLocalServer::removeServer(endpointName);
        if (!server.listen(endpointName)) {
            error = server.errorString();
            ready.store(true);
            return;
        }
        ready.store(true);
        while (!stop.load()) {
            if (!server.waitForNewConnection(100))
                continue;
            QLocalSocket *socket = server.nextPendingConnection();
            if (socket == nullptr)
                continue;
            QByteArray buffer;
            QJsonObject auth;
            if (readFrame(socket, &buffer, &auth)) {
                delay(authDelayMs.load());
                const QByteArray authFrame = encodeFrame(QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("auth_result")},
                    {QStringLiteral("ok"), true},
                    {QStringLiteral("protocol"), 1},
                    {QStringLiteral("session_id"), sessionId},
                    {QStringLiteral("instance_id"), instanceId},
                    {QStringLiteral("read_only"), true},
                    {QStringLiteral("permissions"), QJsonArray{QStringLiteral("tags:read")}},
                });
                socket->write(authFrame);
                socket->waitForBytesWritten(500);
                QJsonObject request;
                if (readFrame(socket, &buffer, &request)) {
                    delay(headerDelayMs.load());
                    const QByteArray responseFrame = encodeFrame(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("response")},
                        {QStringLiteral("id"), request.value(QStringLiteral("id"))},
                        {QStringLiteral("ok"), true},
                        {QStringLiteral("result"), QJsonObject{
                            {QStringLiteral("phase"), QStringLiteral("ok")},
                            {QStringLiteral("tool"), request.value(QStringLiteral("tool"))}}},
                    });
                    socket->write(responseFrame.left(4));
                    socket->waitForBytesWritten(500);
                    delay(bodyDelayMs.load());
                    socket->write(responseFrame.mid(4));
                    socket->waitForBytesWritten(500);
                }
            }
            socket->disconnectFromServer();
            delete socket;
        }
        server.close();
        QLocalServer::removeServer(endpointName);
    }

    QString endpointName;
    QString token = QStringLiteral("phase-test-token");
    QString instanceId = QStringLiteral("phase-test-instance");
    QString sessionId = QStringLiteral("phase-test-session");
    std::thread thread;
    std::atomic_bool ready{false};
    std::atomic_bool stop{false};
};

QJsonObject request(const QJsonValue &id, const QString &method, const QJsonObject &params = {})
{
    QJsonObject object{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), id},
        {QStringLiteral("method"), method},
    };
    if (!params.isEmpty())
        object.insert(QStringLiteral("params"), params);
    return object;
}

QJsonObject toolCall(const QJsonValue &id, const QString &name, const QJsonObject &arguments = {})
{
    return request(id, QStringLiteral("tools/call"),
                   QJsonObject{{QStringLiteral("name"), name},
                               {QStringLiteral("arguments"), arguments}});
}

QJsonObject toolPayload(const QJsonObject &response)
{
    const QJsonObject result = response.value(QStringLiteral("result")).toObject();
    if (result.contains(QStringLiteral("structuredContent")))
        return result.value(QStringLiteral("structuredContent")).toObject();
    const QJsonArray content = result.value(QStringLiteral("content")).toArray();
    if (content.isEmpty())
        return {};
    return QJsonDocument::fromJson(content.first().toObject()
                                       .value(QStringLiteral("text")).toString().toUtf8())
        .object();
}

} // namespace

class McpStdioTest final : public QObject
{
    Q_OBJECT

private slots:
    void initializesListsToolsAndCallsThroughRealHelper();
    void enforcesValidationFramingAndToolErrors();
    void helperWithoutEndpointOrGuiReportsExplicitErrors();
    void oversizedToolResponseKeepsRequestIdAndCanRetry();
    void cancelsSlowRequestAndHandlesGuiStop();
    void eofDuringSlowRequestExitsPromptly();
    void enforcesSingleEndToEndDeadlineAcrossPhases();
    void queuesConcurrentCallsInOrderAndRejectsWhenFull();
};

void McpStdioTest::initializesListsToolsAndCallsThroughRealHelper()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const settings::Paths paths(QCoreApplication::applicationDirPath(), directory.path());
    QVERIFY(QDir().mkpath(QFileInfo(paths.publicDatabase()).absolutePath()));
    SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(paths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error),
             qPrintable(error));
    ReferenceRepository references(connection.database());
    TagRecord tag;
    tag.name = QStringLiteral("Stdio临时标签");
    tag.detail = QStringLiteral("stdio detail");
    const auto tagId = references.createTag(tag, &error);
    QVERIFY2(tagId.has_value(), qPrintable(error));

    McpTagController controller(connection.database(), paths);
    QVERIFY2(controller.setEnabled(true, &error), qPrintable(error));

    StdioHarness harness;
    QVERIFY2(harness.start({QStringLiteral("--endpoint-file"), controller.endpointFilePath()}),
             qPrintable(harness.processError));

    const QJsonObject init = harness.send(request(
        1, QStringLiteral("initialize"),
        QJsonObject{{QStringLiteral("protocolVersion"), QStringLiteral("2024-11-05")},
                    {QStringLiteral("capabilities"), QJsonObject{}},
                    {QStringLiteral("clientInfo"),
                     QJsonObject{{QStringLiteral("name"), QStringLiteral("test")},
                                 {QStringLiteral("version"), QStringLiteral("1")}}}}));
    QCOMPARE(init.value(QStringLiteral("jsonrpc")).toString(), QStringLiteral("2.0"));
    QCOMPARE(init.value(QStringLiteral("id")).toInt(), 1);
    const QJsonObject initResult = init.value(QStringLiteral("result")).toObject();
    QCOMPARE(initResult.value(QStringLiteral("protocolVersion")).toString(),
             QStringLiteral("2024-11-05"));
    QCOMPARE(initResult.value(QStringLiteral("serverInfo")).toObject()
                 .value(QStringLiteral("name")).toString(), QStringLiteral("darkeye-mcp"));
    QVERIFY(initResult.value(QStringLiteral("capabilities")).toObject()
                .contains(QStringLiteral("tools")));

    // Unknown protocol versions are never echoed blindly.
    const QJsonObject unknownInit = harness.send(request(
        99, QStringLiteral("initialize"),
        QJsonObject{{QStringLiteral("protocolVersion"), QStringLiteral("2099-01-01")}}));
    const QString negotiated = unknownInit.value(QStringLiteral("result")).toObject()
        .value(QStringLiteral("protocolVersion")).toString();
    QVERIFY(negotiated != QStringLiteral("2099-01-01"));
    QVERIFY(negotiated == QStringLiteral("2025-06-18")
            || negotiated == QStringLiteral("2025-03-26")
            || negotiated == QStringLiteral("2024-11-05"));

    // Notification without id must produce no output at all.
    const int linesBeforeNotification = harness.lines.size();
    harness.writeJsonLine(QJsonObject{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("method"), QStringLiteral("notifications/initialized")},
    });
    QTest::qWait(150);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    QCOMPARE(harness.lines.size(), linesBeforeNotification);

    const QJsonObject ping = harness.send(request(QStringLiteral("ping-id"), QStringLiteral("ping")));
    QCOMPARE(ping.value(QStringLiteral("id")).toString(), QStringLiteral("ping-id"));
    QVERIFY(ping.value(QStringLiteral("result")).toObject().isEmpty());

    const QJsonObject tools = harness.send(request(2, QStringLiteral("tools/list")));
    const QJsonArray toolList = tools.value(QStringLiteral("result")).toObject()
        .value(QStringLiteral("tools")).toArray();
    QCOMPARE(toolList.size(), 6);
    QStringList toolNames;
    for (const QJsonValue &value : toolList) {
        const QJsonObject tool = value.toObject();
        const QString toolName = tool.value(QStringLiteral("name")).toString();
        toolNames.append(toolName);
        QVERIFY(tool.value(QStringLiteral("inputSchema")).isObject());
        const QJsonObject toolAnnotations = tool.value(QStringLiteral("annotations")).toObject();
        QCOMPARE(toolAnnotations.value(QStringLiteral("readOnlyHint")).toBool(),
                 toolName != QStringLiteral("tag_merge_apply"));
        if (toolName == QStringLiteral("tag_merge_apply"))
            QCOMPARE(toolAnnotations.value(QStringLiteral("destructiveHint")).toBool(), true);
    }
    QVERIFY(toolNames.contains(QStringLiteral("tag_list")));
    QVERIFY(toolNames.contains(QStringLiteral("tag_list_redirects")));
    QVERIFY(toolNames.contains(QStringLiteral("tag_get_context")));
    QVERIFY(toolNames.contains(QStringLiteral("tag_merge_preview")));
    QVERIFY(toolNames.contains(QStringLiteral("tag_merge_apply")));
    QVERIFY(toolNames.contains(QStringLiteral("tag_merge_status")));

    const QJsonObject listResponse = harness.send(
        toolCall(3, QStringLiteral("tag_list"), QJsonObject{{QStringLiteral("limit"), 5}}));
    const QJsonObject listResult = listResponse.value(QStringLiteral("result")).toObject();
    QCOMPARE(listResult.value(QStringLiteral("isError")).toBool(), false);
    QVERIFY(listResult.contains(QStringLiteral("structuredContent")));
    const QJsonObject listPayload = toolPayload(listResponse);
    QVERIFY(listPayload.contains(QStringLiteral("tags")));
    QVERIFY(listPayload.contains(QStringLiteral("total")));
    QVERIFY(listPayload.contains(QStringLiteral("next_cursor")));
    QVERIFY(!listPayload.value(QStringLiteral("snapshot_token")).toString().isEmpty());

    const QString tagIdString = QString::number(*tagId);
    const QJsonObject contextResponse = harness.send(toolCall(
        4, QStringLiteral("tag_get_context"),
        QJsonObject{{QStringLiteral("tag_ids"), QJsonArray{tagIdString}}}));
    const QJsonObject contextResult = contextResponse.value(QStringLiteral("result")).toObject();
    QCOMPARE(contextResult.value(QStringLiteral("isError")).toBool(), false);
    const QJsonArray contextTags = toolPayload(contextResponse)
        .value(QStringLiteral("tags")).toArray();
    QCOMPARE(contextTags.size(), 1);
    QCOMPARE(contextTags.at(0).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("Stdio临时标签"));

    const QJsonObject redirectsResponse = harness.send(toolCall(
        5, QStringLiteral("tag_list_redirects"), QJsonObject{{QStringLiteral("limit"), 5}}));
    QCOMPARE(redirectsResponse.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), false);
    QVERIFY(toolPayload(redirectsResponse).contains(QStringLiteral("redirects")));

    harness.closeInput();
    QVERIFY2(harness.waitForExit(), "darkeye-mcp did not exit on stdin EOF");
    QCOMPARE(harness.exitCode, 0);
    QVERIFY(harness.parseErrors.isEmpty());
    QVERIFY2(!harness.stderrBytes.isEmpty(), "helper should log diagnostics to stderr");
    for (const QJsonObject &message : harness.messages) {
        QCOMPARE(message.value(QStringLiteral("jsonrpc")).toString(), QStringLiteral("2.0"));
    }
    controller.stop();
}

void McpStdioTest::enforcesValidationFramingAndToolErrors()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const settings::Paths paths(QCoreApplication::applicationDirPath(), directory.path());
    QVERIFY(QDir().mkpath(QFileInfo(paths.publicDatabase()).absolutePath()));
    SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(paths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error),
             qPrintable(error));
    ReferenceRepository references(connection.database());
    TagRecord tag;
    tag.name = QStringLiteral("Framing标签");
    tag.detail = QStringLiteral("detail");
    const auto tagId = references.createTag(tag, &error);
    QVERIFY2(tagId.has_value(), qPrintable(error));

    McpTagController controller(connection.database(), paths);
    QVERIFY2(controller.setEnabled(true, &error), qPrintable(error));
    StdioHarness harness;
    QVERIFY2(harness.start({QStringLiteral("--endpoint-file"), controller.endpointFilePath()}),
             qPrintable(harness.processError));
    QVERIFY(harness.send(request(1, QStringLiteral("initialize"),
                                 QJsonObject{{QStringLiteral("protocolVersion"),
                                              QStringLiteral("2025-06-18")}}))
                .value(QStringLiteral("result")).isObject());

    // Malformed JSON and protocol errors.
    harness.writeRaw("{not-json}\n");
    QVERIFY(harness.waitForLines(2));
    const QJsonObject parseError = harness.messages.at(1);
    QVERIFY(parseError.value(QStringLiteral("id")).isNull());
    QCOMPARE(parseError.value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toInt(), -32700);

    const QJsonObject unknownMethod = harness.send(
        request(2, QStringLiteral("resources/list")));
    QCOMPARE(unknownMethod.value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toInt(), -32601);

    const QJsonObject unknownTool = harness.send(toolCall(3, QStringLiteral("write_tag")));
    QCOMPARE(unknownTool.value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toInt(), -32602);

    const QJsonObject invalidLimit = harness.send(
        toolCall(4, QStringLiteral("tag_list"), QJsonObject{{QStringLiteral("limit"), 999}}));
    QCOMPARE(invalidLimit.value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toInt(), -32602);

    const QJsonObject numericId = harness.send(toolCall(
        5, QStringLiteral("tag_get_context"),
        QJsonObject{{QStringLiteral("tag_ids"), QJsonArray{1}}}));
    QCOMPARE(numericId.value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toInt(), -32602);

    // Tool business errors use isError results rather than JSON-RPC errors.
    const QJsonObject unknownTag = harness.send(toolCall(
        6, QStringLiteral("tag_get_context"),
        QJsonObject{{QStringLiteral("tag_ids"), QJsonArray{QStringLiteral("99999999")}}}));
    const QJsonObject unknownTagResult = unknownTag.value(QStringLiteral("result")).toObject();
    QCOMPARE(unknownTagResult.value(QStringLiteral("isError")).toBool(), true);
    QCOMPARE(toolPayload(unknownTag).value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("UNKNOWN_TAG_ID"));

    const QJsonObject deniedDetails = harness.send(toolCall(
        7, QStringLiteral("tag_get_context"),
        QJsonObject{{QStringLiteral("tag_ids"), QJsonArray{QString::number(*tagId)}},
                    {QStringLiteral("include_details"), true}}));
    QCOMPARE(deniedDetails.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), true);
    QCOMPARE(toolPayload(deniedDetails).value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("DETAILS_NOT_AUTHORIZED"));

    // Framing: split one request across writes, then combine two lines in one write.
    const QByteArray splitRequest = QJsonDocument(request(
        8, QStringLiteral("ping"))).toJson(QJsonDocument::Compact) + '\n';
    harness.writeRaw(splitRequest.left(5));
    QTest::qWait(20);
    harness.writeRaw(splitRequest.mid(5, 7));
    QTest::qWait(20);
    harness.writeRaw(splitRequest.mid(12));
    QVERIFY(harness.waitForLines(9));
    QCOMPARE(harness.messages.at(8).value(QStringLiteral("id")).toInt(), 8);

    const QByteArray combined =
        QJsonDocument(request(QStringLiteral("multi-a"), QStringLiteral("ping")))
            .toJson(QJsonDocument::Compact)
        + '\n'
        + QJsonDocument(request(10, QStringLiteral("ping"))).toJson(QJsonDocument::Compact)
        + '\n';
    harness.writeRaw(combined);
    QVERIFY(harness.waitForLines(11));
    QCOMPARE(harness.messages.at(9).value(QStringLiteral("id")).toString(),
             QStringLiteral("multi-a"));
    QCOMPARE(harness.messages.at(10).value(QStringLiteral("id")).toInt(), 10);

    // Overlong line is rejected without buffering unbounded data and service continues.
    QByteArray overlong(1024 * 1024 + 32, 'x');
    overlong.append('\n');
    const int beforeOverlong = harness.lines.size();
    harness.writeRaw(overlong);
    QVERIFY2(harness.waitForLines(beforeOverlong + 1, 8000), "overlong line did not get error");
    const QJsonObject overlongError = harness.messages.at(beforeOverlong);
    QVERIFY(overlongError.contains(QStringLiteral("error")));
    QCOMPARE(overlongError.value(QStringLiteral("id")).isNull(), true);
    const QJsonObject afterOverlong = harness.send(request(11, QStringLiteral("ping")));
    QCOMPARE(afterOverlong.value(QStringLiteral("id")).toInt(), 11);

    // Update between page requests must invalidate the scan snapshot.
    const QJsonObject firstPageResponse = harness.send(
        toolCall(12, QStringLiteral("tag_list"), QJsonObject{{QStringLiteral("limit"), 1}}));
    const QJsonObject firstPage = toolPayload(firstPageResponse);
    const QString nextCursor = firstPage.value(QStringLiteral("next_cursor")).toString();
    QVERIFY(!nextCursor.isEmpty());
    const QJsonObject firstTag = firstPage.value(QStringLiteral("tags")).toArray().at(0).toObject();
    const qint64 firstTagId = firstTag.value(QStringLiteral("id")).toString().toLongLong();
    QSqlQuery update(connection.database());
    update.prepare(QStringLiteral("UPDATE tag SET tag_name=tag_name || '#changed' WHERE tag_id=?"));
    update.addBindValue(firstTagId);
    QVERIFY(update.exec());
    const QJsonObject staleResponse = harness.send(toolCall(
        13, QStringLiteral("tag_list"), QJsonObject{{QStringLiteral("limit"), 1},
                                                     {QStringLiteral("cursor"), nextCursor}}));
    QCOMPARE(staleResponse.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), true);
    QCOMPARE(toolPayload(staleResponse).value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("STALE_SNAPSHOT"));

    harness.closeInput();
    QVERIFY2(harness.waitForExit(), "darkeye-mcp did not exit on stdin EOF");
    QCOMPARE(harness.exitCode, 0);
    QCOMPARE(harness.exitStatus, QProcess::NormalExit);
    QVERIFY(harness.parseErrors.isEmpty());
    QVERIFY(harness.pendingLine.trimmed().isEmpty());
    controller.stop();
}

void McpStdioTest::helperWithoutEndpointOrGuiReportsExplicitErrors()
{
    // Missing argument is a CLI error and prints nothing to stdout.
    {
        QProcess process;
        process.start(QStringLiteral(DARKEYE_MCP_EXECUTABLE), {});
        QVERIFY(process.waitForStarted(3000));
        QVERIFY(process.waitForFinished(3000));
        QCOMPARE(process.exitCode(), 2);
        QVERIFY(process.readAllStandardOutput().isEmpty());
        QVERIFY(process.readAllStandardError().contains("missing --endpoint-file"));
    }

    // With an explicit endpoint file but no running GUI, protocol methods work
    // and tool calls fail with an explicit tool error instead of hanging.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    StdioHarness harness;
    const QString missingEndpoint = directory.filePath(QStringLiteral("mcp/endpoint.json"));
    QVERIFY2(harness.start({QStringLiteral("--endpoint-file"), missingEndpoint}),
             qPrintable(harness.processError));
    QVERIFY(harness.send(request(1, QStringLiteral("initialize"),
                                 QJsonObject{{QStringLiteral("protocolVersion"),
                                              QStringLiteral("2025-06-18")}}))
                .value(QStringLiteral("result")).isObject());
    const QJsonObject tools = harness.send(request(2, QStringLiteral("tools/list")));
    QCOMPARE(tools.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("tools")).toArray().size(), 6);
    const QJsonObject call = harness.send(toolCall(3, QStringLiteral("tag_list")));
    QCOMPARE(call.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), true);
    QCOMPARE(toolPayload(call).value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("GUI_NOT_RUNNING"));
    harness.closeInput();
    QVERIFY(harness.waitForExit());
    QCOMPARE(harness.exitCode, 0);
    QVERIFY(harness.parseErrors.isEmpty());
}

void McpStdioTest::oversizedToolResponseKeepsRequestIdAndCanRetry()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const settings::Paths paths(QCoreApplication::applicationDirPath(), directory.path());
    QVERIFY(QDir().mkpath(QFileInfo(paths.publicDatabase()).absolutePath()));
    SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(paths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public, &error),
             qPrintable(error));
    ReferenceRepository references(connection.database());
    TagRecord tag;
    tag.name = QStringLiteral("OversizedDetailTag");
    tag.detail = QString(1024 * 1024 + 512, QLatin1Char('x'));
    const auto tagId = references.createTag(tag, &error);
    QVERIFY2(tagId.has_value(), qPrintable(error));

    McpTagController controller(connection.database(), paths);
    QVERIFY2(controller.setEnabled(true, &error), qPrintable(error));
    QVERIFY2(controller.setPermissions(true, false, &error), qPrintable(error));

    StdioHarness harness;
    QVERIFY2(harness.start({QStringLiteral("--endpoint-file"), controller.endpointFilePath()}),
             qPrintable(harness.processError));
    QVERIFY(harness.send(request(1, QStringLiteral("initialize"),
                                 QJsonObject{{QStringLiteral("protocolVersion"),
                                              QStringLiteral("2025-06-18")}}))
                .value(QStringLiteral("result")).isObject());

    const QJsonObject oversized = harness.send(toolCall(
        QStringLiteral("big-call-1"), QStringLiteral("tag_get_context"),
        QJsonObject{{QStringLiteral("tag_ids"), QJsonArray{QString::number(*tagId)}},
                    {QStringLiteral("include_details"), true}}), 8000);
    QCOMPARE(oversized.value(QStringLiteral("id")).toString(), QStringLiteral("big-call-1"));
    const QJsonObject oversizedResult = oversized.value(QStringLiteral("result")).toObject();
    QCOMPARE(oversizedResult.value(QStringLiteral("isError")).toBool(), true);
    QVERIFY(!oversizedResult.contains(QStringLiteral("structuredContent"))
            || oversizedResult.value(QStringLiteral("structuredContent")).toObject()
                       .value(QStringLiteral("error")).toObject()
                       .value(QStringLiteral("code")).toString()
                   == QStringLiteral("RESPONSE_TOO_LARGE"));
    const QJsonObject oversizedError = toolPayload(oversized).value(QStringLiteral("error")).toObject();
    QCOMPARE(oversizedError.value(QStringLiteral("code")).toString(),
             QStringLiteral("RESPONSE_TOO_LARGE"));
    QVERIFY(oversizedError.value(QStringLiteral("message")).toString().contains(QStringLiteral("1 MiB")));

    const QJsonObject retry = harness.send(toolCall(
        2, QStringLiteral("tag_list"), QJsonObject{{QStringLiteral("limit"), 1}}));
    QCOMPARE(retry.value(QStringLiteral("id")).toInt(), 2);
    QCOMPARE(retry.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), false);
    QVERIFY(toolPayload(retry).contains(QStringLiteral("tags")));

    harness.closeInput();
    QVERIFY(harness.waitForExit());
    QCOMPARE(harness.exitCode, 0);
    QVERIFY(harness.parseErrors.isEmpty());
    controller.stop();
}

void McpStdioTest::cancelsSlowRequestAndHandlesGuiStop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    auto calls = std::make_shared<std::atomic_int>(0);
    auto slowNext = std::make_shared<std::atomic_bool>(false);
    LocalMcpHostConfig config;
    config.dataDirectory = directory.path();
    config.databasePath = directory.filePath(QStringLiteral("synthetic.db"));
    config.allowedTools = {QStringLiteral("tag_list")};
    config.dispatcher = [calls, slowNext](const QString &tool, const QJsonObject &) {
        calls->fetch_add(1);
        if (slowNext->exchange(false)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
        }
        return LocalMcpToolResult::success(QJsonObject{{QStringLiteral("tool"), tool}});
    };
    ThreadedHost host(config);
    host.start();
    QVERIFY2(host.waitStarted(), qPrintable(host.startError()));

    StdioHarness harness;
    QVERIFY2(harness.start({QStringLiteral("--endpoint-file"), host.endpointFile()}),
             qPrintable(harness.processError));
    QVERIFY(harness.send(request(1, QStringLiteral("initialize"),
                                 QJsonObject{{QStringLiteral("protocolVersion"),
                                              QStringLiteral("2025-06-18")}}))
                .value(QStringLiteral("result")).isObject());

    slowNext->store(true);
    harness.writeJsonLine(toolCall(QStringLiteral("slow-1"), QStringLiteral("tag_list")));
    QVERIFY(pumpUntil([calls] { return calls->load() >= 1; }, 3000));
    const int linesBeforeCancel = harness.lines.size();
    harness.writeJsonLine(QJsonObject{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("method"), QStringLiteral("notifications/cancelled")},
        {QStringLiteral("params"),
         QJsonObject{{QStringLiteral("requestId"), QStringLiteral("slow-1")},
                     {QStringLiteral("reason"), QStringLiteral("test cancel")}}},
    });
    QTest::qWait(150);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    QCOMPARE(harness.lines.size(), linesBeforeCancel);

    const QJsonObject retry = harness.send(
        toolCall(QStringLiteral("fast-1"), QStringLiteral("tag_list")), 5000);
    QCOMPARE(retry.value(QStringLiteral("id")).toString(), QStringLiteral("fast-1"));
    QCOMPARE(retry.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), false);
    for (const QJsonObject &message : harness.messages) {
        QVERIFY(message.value(QStringLiteral("id")).toString() != QStringLiteral("slow-1"));
    }
    QCOMPARE(calls->load(), 2);
    qInfo().noquote() << QStringLiteral(
        "cancelled slow request produced no stale response; retry succeeded; callbackCount=2");

    // Stopping the GUI host normally removes the endpoint; the next helper call
    // fails promptly with a correlated GUI_NOT_RUNNING tool error.
    host.stopHost();
    const QJsonObject stopped = harness.send(
        toolCall(QStringLiteral("after-stop"), QStringLiteral("tag_list")), 3000);
    QCOMPARE(stopped.value(QStringLiteral("id")).toString(), QStringLiteral("after-stop"));
    QCOMPARE(stopped.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), true);
    QCOMPARE(toolPayload(stopped).value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("GUI_NOT_RUNNING"));

    harness.closeInput();
    QVERIFY(harness.waitForExit());
    QCOMPARE(harness.exitCode, 0);
    QVERIFY(harness.parseErrors.isEmpty());
}

void McpStdioTest::eofDuringSlowRequestExitsPromptly()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    auto calls = std::make_shared<std::atomic_int>(0);
    auto slowNext = std::make_shared<std::atomic_bool>(true);
    LocalMcpHostConfig config;
    config.dataDirectory = directory.path();
    config.databasePath = directory.filePath(QStringLiteral("synthetic.db"));
    config.allowedTools = {QStringLiteral("tag_list")};
    config.dispatcher = [calls, slowNext](const QString &tool, const QJsonObject &) {
        calls->fetch_add(1);
        if (slowNext->exchange(false))
            std::this_thread::sleep_for(std::chrono::milliseconds(900));
        return LocalMcpToolResult::success(QJsonObject{{QStringLiteral("tool"), tool}});
    };
    ThreadedHost host(config);
    host.start();
    QVERIFY2(host.waitStarted(), qPrintable(host.startError()));

    StdioHarness harness;
    QVERIFY2(harness.start({QStringLiteral("--endpoint-file"), host.endpointFile()}),
             qPrintable(harness.processError));
    QVERIFY(harness.send(request(1, QStringLiteral("initialize"),
                                 QJsonObject{{QStringLiteral("protocolVersion"),
                                              QStringLiteral("2025-06-18")}}))
                .value(QStringLiteral("result")).isObject());
    harness.writeJsonLine(toolCall(QStringLiteral("slow-eof"), QStringLiteral("tag_list")));
    QVERIFY(pumpUntil([calls] { return calls->load() >= 1; }, 3000));
    // Queue additional backlog lines, then close stdin immediately. EOF must win
    // over the pending queue and cancel the slow worker without waiting for it.
    QByteArray backlog;
    for (int index = 0; index < 50; ++index) {
        backlog += QJsonDocument(request(1000 + index, QStringLiteral("ping")))
                       .toJson(QJsonDocument::Compact)
            + '\n';
    }
    harness.writeRaw(backlog);

    QElapsedTimer exitTimer;
    exitTimer.start();
    harness.closeInput();
    QVERIFY2(harness.waitForExit(1500), "helper did not exit promptly on EOF");
    const qint64 elapsedMs = exitTimer.elapsed();
    qInfo().noquote() << QStringLiteral("helper EOF exitMs=%1 with active slow request and 50 queued lines")
        .arg(elapsedMs);
    QVERIFY2(elapsedMs < 700, qPrintable(QStringLiteral("EOF exit took %1 ms").arg(elapsedMs)));
    QCOMPARE(harness.exitCode, 0);
    QVERIFY(harness.parseErrors.isEmpty());
    for (const QJsonObject &message : harness.messages)
        QVERIFY(message.value(QStringLiteral("id")).toString() != QStringLiteral("slow-eof"));
    host.stopHost();
}

void McpStdioTest::enforcesSingleEndToEndDeadlineAcrossPhases()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PhaseServer server;
    server.authDelayMs.store(200);
    server.headerDelayMs.store(200);
    server.bodyDelayMs.store(200);
    QVERIFY2(server.start(directory.path()), qPrintable(server.error));

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("DARKEYE_MCP_TOOL_TIMEOUT_MS"), QStringLiteral("450"));
    StdioHarness harness;
    QVERIFY2(harness.start({QStringLiteral("--endpoint-file"), server.endpointFile}, environment),
             qPrintable(harness.processError));
    QVERIFY(harness.send(request(1, QStringLiteral("initialize"),
                                 QJsonObject{{QStringLiteral("protocolVersion"),
                                              QStringLiteral("2025-06-18")}}))
                .value(QStringLiteral("result")).isObject());

    QElapsedTimer timer;
    timer.start();
    const QJsonObject timeoutResponse = harness.send(
        toolCall(QStringLiteral("deadline-1"), QStringLiteral("tag_list")), 3000);
    const qint64 elapsedMs = timer.elapsed();
    QCOMPARE(timeoutResponse.value(QStringLiteral("id")).toString(), QStringLiteral("deadline-1"));
    const QJsonObject timeoutResult = timeoutResponse.value(QStringLiteral("result")).toObject();
    QCOMPARE(timeoutResult.value(QStringLiteral("isError")).toBool(), true);
    QCOMPARE(toolPayload(timeoutResponse).value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("TIMEOUT"));
    QVERIFY2(elapsedMs < 750, qPrintable(QStringLiteral("deadline exceeded late: %1 ms").arg(elapsedMs)));
    qInfo().noquote() << QStringLiteral("end-to-end tool deadlineMs=450 phaseSumMs=600 observedMs=%1")
        .arg(elapsedMs);

    // Once the slow phases are gone, a retry on the same helper succeeds.
    server.authDelayMs.store(0);
    server.headerDelayMs.store(0);
    server.bodyDelayMs.store(0);
    QTest::qWait(200);
    const QJsonObject retry = harness.send(
        toolCall(QStringLiteral("deadline-retry"), QStringLiteral("tag_list")), 3000);
    QCOMPARE(retry.value(QStringLiteral("id")).toString(), QStringLiteral("deadline-retry"));
    QCOMPARE(retry.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), false);
    QCOMPARE(toolPayload(retry).value(QStringLiteral("phase")).toString(), QStringLiteral("ok"));

    harness.closeInput();
    QVERIFY(harness.waitForExit());
    QCOMPARE(harness.exitCode, 0);
    QVERIFY(harness.parseErrors.isEmpty());
    server.stopAndJoin();
}

void McpStdioTest::queuesConcurrentCallsInOrderAndRejectsWhenFull()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    auto slowFirst = std::make_shared<std::atomic_bool>(false);
    auto dispatchCount = std::make_shared<std::atomic_int>(0);
    auto orderMutex = std::make_shared<QMutex>();
    auto order = std::make_shared<QList<int>>();
    LocalMcpHostConfig config;
    config.dataDirectory = directory.path();
    config.databasePath = directory.filePath(QStringLiteral("synthetic.db"));
    config.allowedTools = {QStringLiteral("tag_list")};
    config.dispatcher = [slowFirst, dispatchCount, orderMutex, order](const QString &tool,
                                                                     const QJsonObject &arguments) {
        const int marker = arguments.value(QStringLiteral("limit")).toInt();
        {
            QMutexLocker locker(orderMutex.get());
            order->append(marker);
        }
        const int count = dispatchCount->fetch_add(1);
        if (count == 0 && slowFirst->load())
            std::this_thread::sleep_for(std::chrono::milliseconds(120));
        return LocalMcpToolResult::success(QJsonObject{{QStringLiteral("tool"), tool},
                                                       {QStringLiteral("marker"), marker}});
    };
    ThreadedHost host(config);
    host.start();
    QVERIFY2(host.waitStarted(), qPrintable(host.startError()));
    StdioHarness harness;
    QVERIFY2(harness.start({QStringLiteral("--endpoint-file"), host.endpointFile()}),
             qPrintable(harness.processError));
    QVERIFY(harness.send(request(1, QStringLiteral("initialize"),
                                 QJsonObject{{QStringLiteral("protocolVersion"),
                                              QStringLiteral("2025-06-18")}}))
                .value(QStringLiteral("result")).isObject());

    // Two back-to-back legal requests complete sequentially without BUSY.
    slowFirst->store(true);
    harness.writeJsonLine(toolCall(QStringLiteral("pair-1"), QStringLiteral("tag_list"),
                                   QJsonObject{{QStringLiteral("limit"), 1}}));
    harness.writeJsonLine(toolCall(QStringLiteral("pair-2"), QStringLiteral("tag_list"),
                                   QJsonObject{{QStringLiteral("limit"), 2}}));
    QVERIFY(harness.waitForLines(3, 4000));
    QCOMPARE(harness.messages.at(1).value(QStringLiteral("id")).toString(), QStringLiteral("pair-1"));
    QCOMPARE(harness.messages.at(2).value(QStringLiteral("id")).toString(), QStringLiteral("pair-2"));
    QCOMPARE(harness.messages.at(1).value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), false);
    QCOMPARE(harness.messages.at(2).value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), false);
    {
        QMutexLocker locker(orderMutex.get());
        QCOMPARE(*order, (QList<int>{1, 2}));
        order->clear();
    }

    // Queue capacity is 4 pending jobs plus the active call; the 6th request is rejected.
    slowFirst->store(true);
    QByteArray burst;
    for (int index = 2; index <= 7; ++index) {
        burst += QJsonDocument(toolCall(index, QStringLiteral("tag_list"),
                                        QJsonObject{{QStringLiteral("limit"), index}}))
                     .toJson(QJsonDocument::Compact)
            + '\n';
    }
    harness.writeRaw(burst);
    const int base = harness.lines.size();
    QVERIFY(harness.waitForLines(base + 6, 6000));
    QList<int> successIds;
    int busyCount = 0;
    for (int index = 0; index < 6; ++index) {
        const QJsonObject message = harness.messages.at(base + index);
        const int id = message.value(QStringLiteral("id")).toInt();
        const QJsonObject result = message.value(QStringLiteral("result")).toObject();
        if (result.value(QStringLiteral("isError")).toBool()) {
            QVERIFY(id == 7);
            QCOMPARE(toolPayload(message).value(QStringLiteral("error")).toObject()
                         .value(QStringLiteral("code")).toString(), QStringLiteral("BUSY"));
            ++busyCount;
        } else {
            successIds.append(id);
        }
    }
    QCOMPARE(busyCount, 1);
    QCOMPARE(successIds, (QList<int>{2, 3, 4, 5, 6}));
    {
        QMutexLocker locker(orderMutex.get());
        QCOMPARE(*order, (QList<int>{2, 3, 4, 5, 6}));
    }

    // After the queue drains, the rejected request can be retried successfully.
    const QJsonObject retry = harness.send(toolCall(
        QStringLiteral("queue-retry"), QStringLiteral("tag_list"),
        QJsonObject{{QStringLiteral("limit"), 99}}), 3000);
    QCOMPARE(retry.value(QStringLiteral("id")).toString(), QStringLiteral("queue-retry"));
    QCOMPARE(retry.value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("isError")).toBool(), false);
    harness.closeInput();
    QVERIFY(harness.waitForExit());
    QCOMPARE(harness.exitCode, 0);
    QVERIFY(harness.parseErrors.isEmpty());
    host.stopHost();
}

QTEST_GUILESS_MAIN(McpStdioTest)
#include "McpStdioTest.moc"
