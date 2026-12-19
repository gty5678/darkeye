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
#include <QProcess>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>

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

    bool start(const QStringList &arguments)
    {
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
    QCOMPARE(toolList.size(), 3);
    QStringList toolNames;
    for (const QJsonValue &value : toolList) {
        const QJsonObject tool = value.toObject();
        toolNames.append(tool.value(QStringLiteral("name")).toString());
        QVERIFY(tool.value(QStringLiteral("inputSchema")).isObject());
        QCOMPARE(tool.value(QStringLiteral("annotations")).toObject()
                     .value(QStringLiteral("readOnlyHint")).toBool(), true);
    }
    QVERIFY(toolNames.contains(QStringLiteral("tag_list")));
    QVERIFY(toolNames.contains(QStringLiteral("tag_list_redirects")));
    QVERIFY(toolNames.contains(QStringLiteral("tag_get_context")));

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
    update.prepare(QStringLiteral("UPDATE tag SET detail='changed' WHERE tag_id=?"));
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
                 .value(QStringLiteral("tools")).toArray().size(), 3);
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

QTEST_GUILESS_MAIN(McpStdioTest)
#include "McpStdioTest.moc"
