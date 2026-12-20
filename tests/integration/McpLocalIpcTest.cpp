#include "McpTagController.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/ReferenceRepository.h"
#include "mcp/LocalMcpClient.h"
#include "mcp/LocalMcpHost.h"
#include "settings/Paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QSettings>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#include <unistd.h>
#endif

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

bool runWorker(std::function<void()> function, int timeoutMs = 8000)
{
    auto done = std::make_shared<std::atomic_bool>(false);
    std::thread worker([function = std::move(function), done]() mutable {
        function();
        done->store(true);
    });
    const bool finished = pumpUntil([done] { return done->load(); }, timeoutMs);
    if (finished)
        worker.join();
    else
        worker.detach();
    return finished;
}

QByteArray makeFrame(const QJsonObject &object)
{
    const QByteArray payload = QJsonDocument(object).toJson(QJsonDocument::Compact);
    const quint32 length = quint32(payload.size());
    QByteArray frame;
    frame.resize(4);
    frame[0] = char((length >> 24) & 0xff);
    frame[1] = char((length >> 16) & 0xff);
    frame[2] = char((length >> 8) & 0xff);
    frame[3] = char(length & 0xff);
    frame.append(payload);
    return frame;
}

bool readRawFrame(QLocalSocket &socket, QByteArray *buffer, QJsonObject *object, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    const auto waitForBytes = [&](qsizetype needed) {
        while (buffer->size() < needed && timer.elapsed() < timeoutMs) {
            if (socket.bytesAvailable() > 0) {
                buffer->append(socket.readAll());
                continue;
            }
            if (!socket.waitForReadyRead(100)) {
                if (socket.bytesAvailable() > 0)
                    continue;
                if (socket.state() != QLocalSocket::ConnectedState && buffer->size() < needed)
                    return false;
            }
        }
        return buffer->size() >= needed;
    };
    if (!waitForBytes(4))
        return false;
    const auto *raw = reinterpret_cast<const uchar *>(buffer->constData());
    const quint32 length = (quint32(raw[0]) << 24) | (quint32(raw[1]) << 16)
        | (quint32(raw[2]) << 8) | quint32(raw[3]);
    if (length == 0 || length > quint32(LocalMcpHost::maxFrameBytes))
        return false;
    if (!waitForBytes(4 + qsizetype(length)))
        return false;
    const QByteArray payload = buffer->mid(4, int(length));
    buffer->remove(0, int(4 + length));
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    *object = document.object();
    return true;
}

QJsonObject readEndpoint(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool writeJsonFile(const QString &path, const QJsonObject &object)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(QJsonDocument(object).toJson(QJsonDocument::Compact)) > 0;
}

struct HostFixture
{
    QTemporaryDir directory;
    QString databasePath;
    QJsonObject lastArguments;
};

LocalMcpHostConfig echoConfig(HostFixture &fixture, const QString &marker)
{
    LocalMcpHostConfig config;
    config.dataDirectory = fixture.directory.path();
    config.databasePath = fixture.databasePath;
    config.allowedTools = {QStringLiteral("tag_list")};
    config.dispatcher = [&fixture, marker](const QString &tool, const QJsonObject &arguments) {
        fixture.lastArguments = arguments;
        return LocalMcpToolResult::success(QJsonObject{
            {QStringLiteral("tool"), tool},
            {QStringLiteral("marker"), marker},
            {QStringLiteral("arguments"), arguments},
        });
    };
    return config;
}

} // namespace

class McpLocalIpcTest final : public QObject
{
    Q_OBJECT

private slots:
    void genericHostClientRoundTripAndStop();
    void rejectsBadAuthWrongInstanceAndMalformedFrames();
    void controllerLifecyclePermissionsRotationAndStop();
    void isolatesDataDirectoriesAndCleansOnlyVerifiedStaleEndpoint();
    void rejectsUnprotectedEndpointDirectory();
    void reportsPersistenceFailuresAndSupportsRetry();
    void holdsIndependentTierPerDatabaseAndPersistsAcrossRestart();
    void oversizedResponsePreservesRequestIdAndConnection();
};

void McpLocalIpcTest::genericHostClientRoundTripAndStop()
{
    HostFixture fixture;
    QVERIFY(fixture.directory.isValid());
    fixture.databasePath = fixture.directory.filePath(QStringLiteral("public.db"));
    LocalMcpHost host;
    QString error;
    QVERIFY2(host.start(echoConfig(fixture, QStringLiteral("A")), &error), qPrintable(error));
    QVERIFY(host.isListening());
    QVERIFY(!host.instanceId().isEmpty());
    QVERIFY(!host.sessionId().isEmpty());
    QVERIFY(host.snapshotScope().contains(host.instanceId()));
    const QString endpointFile = host.endpointFilePath();
    QVERIFY(QFileInfo::exists(endpointFile));
#ifndef Q_OS_WIN
    const QFileDevice::Permissions permissions = QFileInfo(endpointFile).permissions();
    QVERIFY(!permissions.testFlag(QFileDevice::ReadGroup));
    QVERIFY(!permissions.testFlag(QFileDevice::ReadOther));
    QVERIFY(!permissions.testFlag(QFileDevice::WriteGroup));
    QVERIFY(!permissions.testFlag(QFileDevice::WriteOther));
    struct stat fileStatus{};
    QCOMPARE(::stat(QFile::encodeName(endpointFile).constData(), &fileStatus), 0);
    QCOMPARE(fileStatus.st_mode & 0777, mode_t(0600));
    struct stat dirStatus{};
    const QString endpointDir = QFileInfo(endpointFile).absolutePath();
    QCOMPARE(::stat(QFile::encodeName(endpointDir).constData(), &dirStatus), 0);
    QCOMPARE(dirStatus.st_mode & 0777, mode_t(0700));
#endif
    const QJsonObject endpoint = readEndpoint(endpointFile);
    QCOMPARE(endpoint.value(QStringLiteral("version")).toInt(), 1);
    QCOMPARE(endpoint.value(QStringLiteral("ipc_protocol")).toInt(), 1);
    QCOMPARE(endpoint.value(QStringLiteral("endpoint")).toString(), host.endpointName());
    QCOMPARE(endpoint.value(QStringLiteral("instance_id")).toString(), host.instanceId());
    QCOMPARE(endpoint.value(QStringLiteral("read_only")).toBool(), true);
    QVERIFY(endpoint.value(QStringLiteral("token")).toString().size() >= 32);
    QVERIFY(endpoint.value(QStringLiteral("permissions")).toArray()
                .contains(QStringLiteral("tags:read")));

    auto outcome = std::make_shared<LocalMcpToolResult>();
    auto authOutcome = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, outcome, authOutcome] {
        LocalMcpClient client(endpointFile);
        *authOutcome = client.authenticate(3000);
        if (!authOutcome->ok)
            return;
        *outcome = client.callTool(QStringLiteral("tag_list"),
                                   QJsonObject{{QStringLiteral("limit"), 7}}, 3000);
    }));
    QVERIFY2(authOutcome->ok, qPrintable(authOutcome->errorMessage));
    QVERIFY2(outcome->ok, qPrintable(outcome->errorMessage));
    QCOMPARE(outcome->result.value(QStringLiteral("tool")).toString(), QStringLiteral("tag_list"));
    QCOMPARE(outcome->result.value(QStringLiteral("marker")).toString(), QStringLiteral("A"));
    QCOMPARE(outcome->result.value(QStringLiteral("arguments")).toObject()
                 .value(QStringLiteral("limit")).toInt(), 7);
    QCOMPARE(fixture.lastArguments.value(QStringLiteral("limit")).toInt(), 7);
    QVERIFY(!outcome->errorMessage.contains(endpoint.value(QStringLiteral("token")).toString()));

    // Unknown tool is rejected by the host allow-list without invoking the dispatcher.
    auto unknownOutcome = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, unknownOutcome] {
        LocalMcpClient client(endpointFile);
        *unknownOutcome = client.callTool(QStringLiteral("write_tag"), {}, 3000);
    }));
    QVERIFY(!unknownOutcome->ok);
    QCOMPARE(unknownOutcome->errorCode, QStringLiteral("UNKNOWN_TOOL"));

    QElapsedTimer stopTimer;
    stopTimer.start();
    host.stop();
    qInfo().noquote() << QStringLiteral("local MCP host stopMs=%1").arg(stopTimer.elapsed());
    QVERIFY(!host.isListening());
    QVERIFY(!QFileInfo::exists(endpointFile));
    auto stoppedOutcome = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, stoppedOutcome] {
        LocalMcpClient client(endpointFile);
        *stoppedOutcome = client.authenticate(1500);
    }));
    QVERIFY(!stoppedOutcome->ok);
    QCOMPARE(stoppedOutcome->errorCode, QStringLiteral("GUI_NOT_RUNNING"));
}

void McpLocalIpcTest::rejectsBadAuthWrongInstanceAndMalformedFrames()
{
    HostFixture fixture;
    QVERIFY(fixture.directory.isValid());
    fixture.databasePath = fixture.directory.filePath(QStringLiteral("public.db"));
    LocalMcpHost host;
    QString error;
    QVERIFY2(host.start(echoConfig(fixture, QStringLiteral("A")), &error), qPrintable(error));
    const QString endpointFile = host.endpointFilePath();
    const QJsonObject endpoint = readEndpoint(endpointFile);

    const QString badTokenFile = fixture.directory.filePath(QStringLiteral("bad-token.json"));
    QJsonObject badToken = endpoint;
    badToken.insert(QStringLiteral("token"), QStringLiteral("00") + endpoint.value(QStringLiteral("token")).toString());
    QVERIFY(writeJsonFile(badTokenFile, badToken));
    auto result = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([badTokenFile, result] {
        LocalMcpClient client(badTokenFile);
        *result = client.authenticate(3000);
    }));
    QVERIFY(!result->ok);
    QCOMPARE(result->errorCode, QStringLiteral("UNAUTHENTICATED"));

    const QString wrongDbFile = fixture.directory.filePath(QStringLiteral("wrong-db.json"));
    QJsonObject wrongDb = endpoint;
    wrongDb.insert(QStringLiteral("instance_id"), QStringLiteral("not-this-database"));
    QVERIFY(writeJsonFile(wrongDbFile, wrongDb));
    QVERIFY(runWorker([wrongDbFile, result] {
        LocalMcpClient client(wrongDbFile);
        *result = client.authenticate(3000);
    }));
    QVERIFY(!result->ok);
    QCOMPARE(result->errorCode, QStringLiteral("WRONG_DATABASE"));

    const QString badJsonFile = fixture.directory.filePath(QStringLiteral("bad-json.json"));
    QFile badFile(badJsonFile);
    QVERIFY(badFile.open(QIODevice::WriteOnly));
    badFile.write("{broken");
    badFile.close();
    QVERIFY(runWorker([badJsonFile, result] {
        LocalMcpClient client(badJsonFile);
        *result = client.authenticate(3000);
    }));
    QVERIFY(!result->ok);
    QCOMPARE(result->errorCode, QStringLiteral("INVALID_ENDPOINT_FILE"));

    const QString badVersionFile = fixture.directory.filePath(QStringLiteral("bad-version.json"));
    QJsonObject badVersion = endpoint;
    badVersion.insert(QStringLiteral("ipc_protocol"), 99);
    QVERIFY(writeJsonFile(badVersionFile, badVersion));
    QVERIFY(runWorker([badVersionFile, result] {
        LocalMcpClient client(badVersionFile);
        *result = client.authenticate(3000);
    }));
    QVERIFY(!result->ok);
    QCOMPARE(result->errorCode, QStringLiteral("VERSION_MISMATCH"));

    const QString token = endpoint.value(QStringLiteral("token")).toString();
    const QString instanceId = host.instanceId();
    const QString endpointName = host.endpointName();

    auto rawVersionError = std::make_shared<QJsonObject>();
    QVERIFY(runWorker([endpointName, token, instanceId, rawVersionError] {
        QLocalSocket socket;
        socket.connectToServer(endpointName);
        if (!socket.waitForConnected(2000))
            return;
        QByteArray buffer;
        socket.write(makeFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("auth")},
            {QStringLiteral("protocol"), 2},
            {QStringLiteral("token"), token},
            {QStringLiteral("instance_id"), instanceId},
        }));
        socket.flush();
        readRawFrame(socket, &buffer, rawVersionError.get(), 2000);
    }));
    QCOMPARE(rawVersionError->value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("VERSION_MISMATCH"));

    auto rawOversizeError = std::make_shared<QJsonObject>();
    auto rawOversizeDone = std::make_shared<std::atomic_bool>(false);
    QVERIFY(runWorker([endpointName, rawOversizeError, rawOversizeDone] {
        QLocalSocket socket;
        socket.connectToServer(endpointName);
        if (!socket.waitForConnected(2000))
            return;
        const quint32 tooBig = quint32(LocalMcpHost::maxFrameBytes) + 1;
        QByteArray header(4, Qt::Uninitialized);
        header[0] = char((tooBig >> 24) & 0xff);
        header[1] = char((tooBig >> 16) & 0xff);
        header[2] = char((tooBig >> 8) & 0xff);
        header[3] = char(tooBig & 0xff);
        socket.write(header);
        socket.flush();
        QByteArray buffer;
        readRawFrame(socket, &buffer, rawOversizeError.get(), 2000);
        rawOversizeDone->store(true);
    }));
    QCOMPARE(rawOversizeError->value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("FRAME_TOO_LARGE"));

    // The oversize connection must be rejected without harming later hosts/clients.
    QCOMPARE(host.activeConnections(), 0);
    auto afterOversize = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, afterOversize] {
        LocalMcpClient client(endpointFile);
        *afterOversize = client.callTool(QStringLiteral("tag_list"), {}, 3000);
    }));
    QVERIFY2(afterOversize->ok, qPrintable(afterOversize->errorMessage));
}

void McpLocalIpcTest::controllerLifecyclePermissionsRotationAndStop()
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
    tag.name = QStringLiteral("MCP临时标签");
    tag.detail = QStringLiteral("仅授权后可见");
    const auto tagId = references.createTag(tag, &error);
    QVERIFY2(tagId.has_value(), qPrintable(error));

    McpTagController controller(connection.database(), paths);
    QVERIFY(!controller.enabled());
    QVERIFY(!controller.isListening());
    QVERIFY(!controller.configuredEnabled());
    const QString endpointFile = controller.endpointFilePath();
    auto missing = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, missing] {
        LocalMcpClient client(endpointFile);
        *missing = client.callTool(QStringLiteral("tag_list"), {}, 1500);
    }));
    QVERIFY(!missing->ok);
    QCOMPARE(missing->errorCode, QStringLiteral("GUI_NOT_RUNNING"));

    QVERIFY2(controller.setEnabled(true, &error), qPrintable(error));
    QVERIFY(controller.enabled());
    QVERIFY(controller.isListening());
    QVERIFY(controller.configuredEnabled());
    QVERIFY(QFileInfo::exists(endpointFile));
    const QJsonObject endpoint = readEndpoint(endpointFile);
    const QString endpointName = endpoint.value(QStringLiteral("endpoint")).toString();
    const QString firstToken = endpoint.value(QStringLiteral("token")).toString();
    QCOMPARE(endpoint.value(QStringLiteral("database_path")).toString(),
             QFileInfo(paths.publicDatabase()).canonicalFilePath());
    QCOMPARE(endpoint.value(QStringLiteral("access_tier")).toString(), QStringLiteral("read_only"));
    QCOMPARE(endpoint.value(QStringLiteral("allowed_tools")).toArray().size(), 4);
    QVERIFY(endpoint.value(QStringLiteral("read_only")).toBool());
    QVERIFY(!endpoint.value(QStringLiteral("write_requires_gui_confirmation")).toBool());
    const QString configText = controller.clientConfigurationText();
    QVERIFY(!configText.contains(firstToken));
    QVERIFY(configText.contains(QStringLiteral("darkeye-mcp")));
    QVERIFY(configText.contains(QStringLiteral("--endpoint-file")));
    QVERIFY(configText.contains(endpointFile));
    const QString tomlText = controller.clientTomlConfigurationText();
    QVERIFY(!tomlText.contains(firstToken));
    QVERIFY(tomlText.contains(QStringLiteral("[mcp_servers.darkeye]")));
    QVERIFY(tomlText.contains(QStringLiteral("command = ")));
    QVERIFY2(tomlText.contains(QStringLiteral("args = [\"--endpoint-file\", \"%1\"]")
                                   .arg(controller.endpointFilePath())),
             qPrintable(tomlText));

    auto listResult = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, listResult] {
        LocalMcpClient client(endpointFile);
        *listResult = client.callTool(QStringLiteral("tag_list"), {}, 5000);
    }));
    QVERIFY2(listResult->ok, qPrintable(listResult->errorMessage));
    QVERIFY(listResult->result.contains(QStringLiteral("tags")));
    QVERIFY(listResult->result.contains(QStringLiteral("total")));
    QVERIFY(listResult->result.contains(QStringLiteral("next_cursor")));
    QVERIFY(!listResult->result.value(QStringLiteral("snapshot_token")).toString().isEmpty());
    QVERIFY(listResult->result.value(QStringLiteral("total")).toInteger() >= 1);

    auto deniedDetails = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, deniedDetails] {
        LocalMcpClient client(endpointFile);
        *deniedDetails = client.callTool(
            QStringLiteral("tag_list"),
            QJsonObject{{QStringLiteral("include_details"), true}}, 5000);
    }));
    QVERIFY(!deniedDetails->ok);
    QCOMPARE(deniedDetails->errorCode, QStringLiteral("DETAILS_NOT_AUTHORIZED"));

    QVERIFY(controller.setPermissions(true, false, &error));
    QVERIFY(controller.allowDetails());
    QVERIFY(!controller.allowSamples());
    auto allowedDetails = std::make_shared<LocalMcpToolResult>();
    const QString tagIdString = QString::number(*tagId);
    QVERIFY(runWorker([endpointFile, allowedDetails, tagIdString] {
        LocalMcpClient client(endpointFile);
        *allowedDetails = client.callTool(
            QStringLiteral("tag_get_context"),
            QJsonObject{{QStringLiteral("tag_ids"), QJsonArray{tagIdString}},
                        {QStringLiteral("include_details"), true}}, 5000);
    }));
    QVERIFY2(allowedDetails->ok, qPrintable(allowedDetails->errorMessage));
    const QJsonArray contextTags =
        allowedDetails->result.value(QStringLiteral("tags")).toArray();
    QCOMPARE(contextTags.size(), 1);
    const QJsonObject contextTag = contextTags.at(0).toObject();
    QCOMPARE(contextTag.value(QStringLiteral("name")).toString(), QStringLiteral("MCP临时标签"));
    QCOMPARE(contextTag.value(QStringLiteral("detail")).toString(), QStringLiteral("仅授权后可见"));
    QCOMPARE(contextTag.value(QStringLiteral("protected")).toBool(), false);

    // Hold an authenticated raw session and verify rotation immediately drops it.
    auto rawAuthenticated = std::make_shared<std::atomic_bool>(false);
    auto rawDisconnected = std::make_shared<std::atomic_bool>(false);
    auto rawDone = std::make_shared<std::atomic_bool>(false);
    std::thread rawWorker([endpointName, token = firstToken,
                           instanceId = controller.instanceId(), rawAuthenticated,
                           rawDisconnected, rawDone] {
        QLocalSocket socket;
        socket.connectToServer(endpointName);
        if (!socket.waitForConnected(2000)) {
            rawDone->store(true);
            return;
        }
        QByteArray buffer;
        socket.write(makeFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("auth")},
            {QStringLiteral("protocol"), 1},
            {QStringLiteral("token"), token},
            {QStringLiteral("instance_id"), instanceId},
        }));
        socket.flush();
        QJsonObject authResult;
        if (readRawFrame(socket, &buffer, &authResult, 2000)
            && authResult.value(QStringLiteral("ok")).toBool())
        {
            rawAuthenticated->store(true);
            rawDisconnected->store(socket.waitForDisconnected(4000));
        }
        rawDone->store(true);
    });
    QVERIFY(pumpUntil([rawAuthenticated] { return rawAuthenticated->load(); }));
    QVERIFY2(controller.rotateToken(&error), qPrintable(error));
    QVERIFY(pumpUntil([rawDone] { return rawDone->load(); }));
    if (rawWorker.joinable())
        rawWorker.join();
    QVERIFY(rawDisconnected->load());
    const QJsonObject rotatedEndpoint = readEndpoint(endpointFile);
    const QString secondToken = rotatedEndpoint.value(QStringLiteral("token")).toString();
    QVERIFY(!secondToken.isEmpty());
    QVERIFY(secondToken != firstToken);

    const QString oldTokenFile = directory.filePath(QStringLiteral("old-token.json"));
    QJsonObject oldEndpoint = endpoint;
    oldEndpoint.insert(QStringLiteral("instance_id"), controller.instanceId());
    QVERIFY(writeJsonFile(oldTokenFile, oldEndpoint));
    auto oldTokenResult = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([oldTokenFile, oldTokenResult] {
        LocalMcpClient client(oldTokenFile);
        *oldTokenResult = client.authenticate(3000);
    }));
    QVERIFY(!oldTokenResult->ok);
    QCOMPARE(oldTokenResult->errorCode, QStringLiteral("UNAUTHENTICATED"));

    auto rotatedClient = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, rotatedClient] {
        LocalMcpClient client(endpointFile);
        *rotatedClient = client.callTool(QStringLiteral("tag_list"), {}, 5000);
    }));
    QVERIFY2(rotatedClient->ok, qPrintable(rotatedClient->errorMessage));

    QVERIFY(controller.setEnabled(false, &error));
    QVERIFY(!controller.enabled());
    QVERIFY(!controller.isListening());
    QVERIFY(!controller.configuredEnabled());
    QVERIFY(!QFileInfo::exists(endpointFile));
    auto afterDisable = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile, afterDisable] {
        LocalMcpClient client(endpointFile);
        *afterDisable = client.callTool(QStringLiteral("tag_list"), {}, 1500);
    }));
    QVERIFY(!afterDisable->ok);
    QCOMPARE(afterDisable->errorCode, QStringLiteral("GUI_NOT_RUNNING"));

    QVERIFY2(controller.setEnabled(true, &error), qPrintable(error));
    QVERIFY(controller.isListening());
    QVERIFY(QFileInfo::exists(endpointFile));
    QVERIFY(readEndpoint(endpointFile).value(QStringLiteral("token")).toString() != secondToken);
    controller.stop();
    QVERIFY(!QFileInfo::exists(endpointFile));
}

void McpLocalIpcTest::isolatesDataDirectoriesAndCleansOnlyVerifiedStaleEndpoint()
{
    HostFixture fixtureA;
    HostFixture fixtureB;
    QVERIFY(fixtureA.directory.isValid());
    QVERIFY(fixtureB.directory.isValid());
    fixtureA.databasePath = fixtureA.directory.filePath(QStringLiteral("db-a.db"));
    fixtureB.databasePath = fixtureB.directory.filePath(QStringLiteral("db-b.db"));

    LocalMcpHost hostA;
    LocalMcpHost hostB;
    QString error;
    QVERIFY2(hostA.start(echoConfig(fixtureA, QStringLiteral("A")), &error), qPrintable(error));
    QVERIFY2(hostB.start(echoConfig(fixtureB, QStringLiteral("B")), &error), qPrintable(error));
    QVERIFY(hostA.endpointName() != hostB.endpointName());
    QVERIFY(hostA.instanceId() != hostB.instanceId());
    QVERIFY(hostA.endpointFilePath() != hostB.endpointFilePath());
    const QString endpointFileA = hostA.endpointFilePath();
    const QString endpointFileB = hostB.endpointFilePath();
    const QJsonObject endpointA = readEndpoint(endpointFileA);
    const QJsonObject endpointB = readEndpoint(endpointFileB);
    QVERIFY(endpointA.value(QStringLiteral("token")).toString()
            != endpointB.value(QStringLiteral("token")).toString());

    // A second local host for the same data directory must not take over the endpoint.
    LocalMcpHost duplicate;
    QVERIFY(!duplicate.start(echoConfig(fixtureA, QStringLiteral("Duplicate")), &error));
    QVERIFY(error.contains(QStringLiteral("活动")) || error.contains(QStringLiteral("占用")));
    QVERIFY(hostA.isListening());
    QCOMPARE(readEndpoint(endpointFileA).value(QStringLiteral("session_id")).toString(),
             endpointA.value(QStringLiteral("session_id")).toString());

    auto resultA = std::make_shared<LocalMcpToolResult>();
    auto resultB = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFileA, resultA] {
        LocalMcpClient client(endpointFileA);
        *resultA = client.callTool(QStringLiteral("tag_list"), {}, 3000);
    }));
    QVERIFY(runWorker([endpointFileB, resultB] {
        LocalMcpClient client(endpointFileB);
        *resultB = client.callTool(QStringLiteral("tag_list"), {}, 3000);
    }));
    QVERIFY2(resultA->ok, qPrintable(resultA->errorMessage));
    QVERIFY2(resultB->ok, qPrintable(resultB->errorMessage));
    QCOMPARE(resultA->result.value(QStringLiteral("marker")).toString(), QStringLiteral("A"));
    QCOMPARE(resultB->result.value(QStringLiteral("marker")).toString(), QStringLiteral("B"));

    // Cross-database endpoint file substitution fails instance validation.
    const QString crossFile = fixtureA.directory.filePath(QStringLiteral("cross.json"));
    QJsonObject cross = endpointA;
    cross.insert(QStringLiteral("endpoint"), hostB.endpointName());
    QVERIFY(writeJsonFile(crossFile, cross));
    auto crossResult = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([crossFile, crossResult] {
        LocalMcpClient client(crossFile);
        *crossResult = client.authenticate(3000);
    }));
    QVERIFY(!crossResult->ok);
    QCOMPARE(crossResult->errorCode, QStringLiteral("WRONG_DATABASE"));

    const QString oldToken = endpointA.value(QStringLiteral("token")).toString();
    hostA.stop();
    QVERIFY(!QFileInfo::exists(endpointFileA));
    QVERIFY(QFileInfo::exists(endpointFileB));

    // Simulate a crashed GUI's stale discovery/socket for data directory A only.
    QJsonObject stale = endpointA;
    stale.insert(QStringLiteral("pid"), 99999999);
    QVERIFY(writeJsonFile(endpointFileA, stale));
    LocalMcpHost restartedA;
    QVERIFY2(restartedA.start(echoConfig(fixtureA, QStringLiteral("A2")), &error),
             qPrintable(error));
    const QJsonObject newEndpointA = readEndpoint(endpointFileA);
    QVERIFY(newEndpointA.value(QStringLiteral("token")).toString() != oldToken);
    QCOMPARE(newEndpointA.value(QStringLiteral("endpoint")).toString(),
             restartedA.endpointName());
    QCOMPARE(readEndpoint(endpointFileB).value(QStringLiteral("session_id")).toString(),
             endpointB.value(QStringLiteral("session_id")).toString());
    QVERIFY(hostB.isListening());

    const QString oldTokenFile = fixtureA.directory.filePath(QStringLiteral("stale-old-token.json"));
    QJsonObject oldFile = endpointA;
    oldFile.insert(QStringLiteral("endpoint"), restartedA.endpointName());
    oldFile.insert(QStringLiteral("instance_id"), restartedA.instanceId());
    QVERIFY(writeJsonFile(oldTokenFile, oldFile));
    auto staleAuth = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([oldTokenFile, staleAuth] {
        LocalMcpClient client(oldTokenFile);
        *staleAuth = client.authenticate(3000);
    }));
    QVERIFY(!staleAuth->ok);
    QCOMPARE(staleAuth->errorCode, QStringLiteral("UNAUTHENTICATED"));
    restartedA.stop();
    hostB.stop();
}

void McpLocalIpcTest::rejectsUnprotectedEndpointDirectory()
{
#ifndef Q_OS_WIN
    HostFixture fixture;
    QVERIFY(fixture.directory.isValid());
    fixture.databasePath = fixture.directory.filePath(QStringLiteral("public.db"));
    QTemporaryDir target;
    QVERIFY(target.isValid());
    const QString dataDir = fixture.directory.filePath(QStringLiteral("portable-data"));
    QVERIFY(QDir().mkpath(dataDir));
    QVERIFY(QFile::link(target.path(), QDir(dataDir).filePath(QStringLiteral("mcp"))));
    QVERIFY(QFileInfo(QDir(dataDir).filePath(QStringLiteral("mcp"))).isSymLink());

    LocalMcpHostConfig config = echoConfig(fixture, QStringLiteral("A"));
    config.dataDirectory = dataDir;
    LocalMcpHost host;
    QString error;
    QVERIFY(!host.start(config, &error));
    QVERIFY(!host.isListening());
    QVERIFY2(error.contains(QStringLiteral("符号链接")) || error.contains(QStringLiteral("保护")),
             qPrintable(error));
    QVERIFY(!QFileInfo::exists(QDir(target.path()).filePath(QStringLiteral("endpoint.json"))));

    // A protected directory whose discovery file path is a symlink must also fail
    // closed without overwriting the link target.
    const QString secondDataDir = fixture.directory.filePath(QStringLiteral("portable-data-2"));
    const QString mcpDir = QDir(secondDataDir).filePath(QStringLiteral("mcp"));
    QVERIFY(QDir().mkpath(mcpDir));
    const QString targetFile = fixture.directory.filePath(QStringLiteral("outside.json"));
    QVERIFY(writeJsonFile(targetFile, QJsonObject{{QStringLiteral("sentinel"), true}}));
    QVERIFY(QFile::link(targetFile, QDir(mcpDir).filePath(QStringLiteral("endpoint.json"))));
    config.dataDirectory = secondDataDir;
    LocalMcpHost secondHost;
    QVERIFY(!secondHost.start(config, &error));
    QVERIFY(!secondHost.isListening());
    QCOMPARE(readEndpoint(targetFile).value(QStringLiteral("sentinel")).toBool(), true);
#else
    QSKIP("POSIX symlink protection case");
#endif
}

void McpLocalIpcTest::holdsIndependentTierPerDatabaseAndPersistsAcrossRestart()
{
    QTemporaryDir directoryA;
    QTemporaryDir directoryB;
    QVERIFY(directoryA.isValid() && directoryB.isValid());
    const settings::Paths pathsA(QCoreApplication::applicationDirPath(), directoryA.path());
    const settings::Paths pathsB(QCoreApplication::applicationDirPath(), directoryB.path());
    QVERIFY(QDir().mkpath(QFileInfo(pathsA.publicDatabase()).absolutePath()));
    QVERIFY(QDir().mkpath(QFileInfo(pathsB.publicDatabase()).absolutePath()));
    SqliteConnection connectionA;
    SqliteConnection connectionB;
    QString error;
    QVERIFY2(connectionA.open(pathsA.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(connectionB.open(pathsB.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connectionA, DatabaseKind::Public, &error),
             qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(connectionB, DatabaseKind::Public, &error),
             qPrintable(error));

    McpTagController controllerA(connectionA.database(), pathsA);
    McpTagController controllerB(connectionB.database(), pathsB);
    QVERIFY2(controllerA.setAccessTier(mcp::McpAccessTier::ReadOnly, &error), qPrintable(error));
    QVERIFY2(controllerB.setAccessTier(mcp::McpAccessTier::MergeRequest, &error),
             qPrintable(error));
    const QJsonObject endpointA = readEndpoint(controllerA.endpointFilePath());
    const QJsonObject endpointB = readEndpoint(controllerB.endpointFilePath());
    QCOMPARE(endpointA.value(QStringLiteral("access_tier")).toString(), QStringLiteral("read_only"));
    QCOMPARE(endpointB.value(QStringLiteral("access_tier")).toString(),
             QStringLiteral("merge_request"));
    QVERIFY(endpointA.value(QStringLiteral("allowed_tools")).toArray().size()
            < endpointB.value(QStringLiteral("allowed_tools")).toArray().size());
    QVERIFY(!endpointA.value(QStringLiteral("allowed_tools")).toArray().contains(
        QStringLiteral("tag_merge_apply")));
    QVERIFY(endpointB.value(QStringLiteral("allowed_tools")).toArray().contains(
        QStringLiteral("tag_merge_apply")));
    QVERIFY(endpointA.value(QStringLiteral("instance_id")).toString()
            != endpointB.value(QStringLiteral("instance_id")).toString());

    auto denied = std::make_shared<LocalMcpToolResult>();
    const QString endpointFileA = controllerA.endpointFilePath();
    QVERIFY(runWorker([endpointFileA, denied] {
        LocalMcpClient client(endpointFileA);
        *denied = client.callTool(QStringLiteral("tag_merge_preview"),
                                  QJsonObject{{QStringLiteral("merges"), QJsonArray{}}}, 3000);
    }));
    QVERIFY(!denied->ok);
    QCOMPARE(denied->errorCode, QStringLiteral("PERMISSION_DENIED"));
    QVERIFY(denied->errorMessage.contains(QStringLiteral("允许申请归并")));

    controllerA.stop();
    controllerB.stop();
    McpTagController restartedA(connectionA.database(), pathsA);
    McpTagController restartedB(connectionB.database(), pathsB);
    QCOMPARE(restartedA.accessTier(), mcp::McpAccessTier::ReadOnly);
    QCOMPARE(restartedB.accessTier(), mcp::McpAccessTier::MergeRequest);
    QVERIFY2(restartedA.setEnabled(true, &error), qPrintable(error));
    QVERIFY2(restartedB.setEnabled(true, &error), qPrintable(error));
    QCOMPARE(readEndpoint(restartedA.endpointFilePath()).value(QStringLiteral("access_tier")).toString(),
             QStringLiteral("read_only"));
    QCOMPARE(readEndpoint(restartedB.endpointFilePath()).value(QStringLiteral("access_tier")).toString(),
             QStringLiteral("merge_request"));
}

void McpLocalIpcTest::reportsPersistenceFailuresAndSupportsRetry()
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

    struct WriterState
    {
        int failures = 0;
        int writes = 0;
    };
    const auto state = std::make_shared<WriterState>();
    const QString settingsFile = paths.settingsFile();
    McpSettingsWriter writer = [state, settingsFile](const McpPersistedSettings &values,
                                                     QString *writeError) {
        if (state->failures > 0) {
            --state->failures;
            if (writeError)
                *writeError = QStringLiteral("模拟 AccessError：设置文件不可写");
            return false;
        }
        ++state->writes;
        QSettings store(settingsFile, QSettings::IniFormat);
        store.setValue(QStringLiteral("Mcp/Enabled"), values.enabled);
        store.setValue(QStringLiteral("Mcp/AllowDetails"), values.allowDetails);
        store.setValue(QStringLiteral("Mcp/AllowSamples"), values.allowSamples);
        store.sync();
        if (store.status() != QSettings::NoError) {
            if (writeError) *writeError = QStringLiteral("模拟 AccessError");
            return false;
        }
        return true;
    };
    McpTagController controller(connection.database(), paths, nullptr, writer);
    QVERIFY(!controller.configuredEnabled());
    QVERIFY(controller.persistenceError().isEmpty());
    QVERIFY(!controller.allowDetails());
    QVERIFY(!controller.allowSamples());

    // Enabling takes effect for this session even when saving fails, but reports
    // the persistence failure instead of pretending it was saved.
    state->failures = 1;
    QVERIFY(!controller.setEnabled(true, &error));
    QVERIFY(error.contains(QStringLiteral("模拟 AccessError")));
    QVERIFY(controller.enabled());
    QVERIFY(controller.isListening());
    QVERIFY(!controller.persistenceError().isEmpty());
    QVERIFY(!controller.configuredEnabled());
    QVERIFY(!QFileInfo::exists(settingsFile));
    QVERIFY2(controller.retryPersist(&error), qPrintable(error));
    QVERIFY(controller.persistenceError().isEmpty());
    QVERIFY(controller.configuredEnabled());
    QVERIFY(QFileInfo::exists(settingsFile));

    // Granting detail/sample permissions with a failed write keeps runtime
    // effect, reports pending save, and retry persists it.
    state->failures = 1;
    QVERIFY(!controller.setPermissions(true, true, &error));
    QVERIFY(controller.allowDetails());
    QVERIFY(controller.allowSamples());
    QVERIFY(!controller.persistenceError().isEmpty());
    {
        McpTagController reader(connection.database(), paths);
        QVERIFY(!reader.allowDetails());
        QVERIFY(!reader.allowSamples());
    }
    QVERIFY2(controller.retryPersist(&error), qPrintable(error));
    QVERIFY(controller.persistenceError().isEmpty());
    {
        McpTagController reader(connection.database(), paths);
        QVERIFY(reader.allowDetails());
        QVERIFY(reader.allowSamples());
    }

    // Revoking permissions is immediate even if saving fails; retry writes the
    // revoked values so a later launch cannot restore the old grant.
    state->failures = 1;
    QVERIFY(!controller.setPermissions(false, false, &error));
    QVERIFY(!controller.allowDetails());
    QVERIFY(!controller.allowSamples());
    QVERIFY(!controller.persistenceError().isEmpty());
    {
        McpTagController reader(connection.database(), paths);
        QVERIFY(reader.allowDetails());
        QVERIFY(reader.allowSamples());
    }
    QVERIFY2(controller.retryPersist(&error), qPrintable(error));
    {
        McpTagController reader(connection.database(), paths);
        QVERIFY(!reader.allowDetails());
        QVERIFY(!reader.allowSamples());
    }

    // Disabling stops the endpoint immediately even when saving fails; retry
    // persists the disabled state.
    state->failures = 1;
    QVERIFY(!controller.setEnabled(false, &error));
    QVERIFY(!controller.enabled());
    QVERIFY(!controller.isListening());
    QVERIFY(!QFileInfo::exists(controller.endpointFilePath()));
    QVERIFY(!controller.persistenceError().isEmpty());
    {
        McpTagController reader(connection.database(), paths);
        QVERIFY(reader.configuredEnabled());
    }
    QVERIFY2(controller.retryPersist(&error), qPrintable(error));
    QVERIFY(controller.persistenceError().isEmpty());
    {
        McpTagController reader(connection.database(), paths);
        QVERIFY(!reader.configuredEnabled());
    }

    // Unreadable persisted settings fail closed with conservative defaults.
    QTemporaryDir unreadableDirectory;
    QVERIFY(unreadableDirectory.isValid());
    const settings::Paths unreadablePaths(QCoreApplication::applicationDirPath(),
                                          unreadableDirectory.path());
    QVERIFY(QDir().mkpath(unreadablePaths.settingsFile()));
    McpTagController unreadable(connection.database(), unreadablePaths);
    QVERIFY(!unreadable.configuredEnabled());
    QVERIFY(!unreadable.allowDetails());
    QVERIFY(!unreadable.allowSamples());
    QVERIFY(!unreadable.persistenceError().isEmpty());
}

void McpLocalIpcTest::oversizedResponsePreservesRequestIdAndConnection()
{
    HostFixture fixture;
    QVERIFY(fixture.directory.isValid());
    fixture.databasePath = fixture.directory.filePath(QStringLiteral("public.db"));
    LocalMcpHostConfig config;
    config.dataDirectory = fixture.directory.path();
    config.databasePath = fixture.databasePath;
    config.allowedTools = {QStringLiteral("tag_list")};
    config.dispatcher = [](const QString &, const QJsonObject &arguments) {
        if (arguments.value(QStringLiteral("big")).toBool()) {
            return LocalMcpToolResult::success(QJsonObject{
                {QStringLiteral("huge"), QString(1024 * 1024 + 128, QLatin1Char('x'))}});
        }
        return LocalMcpToolResult::success(QJsonObject{{QStringLiteral("small"), true}});
    };
    LocalMcpHost host;
    QString error;
    QVERIFY2(host.start(config, &error), qPrintable(error));
    const QJsonObject endpoint = readEndpoint(host.endpointFilePath());

    auto rawFirst = std::make_shared<QJsonObject>();
    auto rawSecond = std::make_shared<QJsonObject>();
    QVERIFY(runWorker([endpoint, rawFirst, rawSecond] {
        QLocalSocket socket;
        socket.connectToServer(endpoint.value(QStringLiteral("endpoint")).toString());
        if (!socket.waitForConnected(2000))
            return;
        QByteArray buffer;
        socket.write(makeFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("auth")},
            {QStringLiteral("protocol"), 1},
            {QStringLiteral("token"), endpoint.value(QStringLiteral("token")).toString()},
            {QStringLiteral("instance_id"), endpoint.value(QStringLiteral("instance_id")).toString()},
        }));
        socket.flush();
        QJsonObject authResult;
        if (!readRawFrame(socket, &buffer, &authResult, 2000)
            || !authResult.value(QStringLiteral("ok")).toBool())
            return;
        const QString sessionId = authResult.value(QStringLiteral("session_id")).toString();
        socket.write(makeFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("request")},
            {QStringLiteral("id"), QStringLiteral("big-req-7")},
            {QStringLiteral("session_id"), sessionId},
            {QStringLiteral("tool"), QStringLiteral("tag_list")},
            {QStringLiteral("arguments"), QJsonObject{{QStringLiteral("big"), true}}},
        }));
        socket.flush();
        if (!readRawFrame(socket, &buffer, rawFirst.get(), 3000))
            return;
        socket.write(makeFrame(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("request")},
            {QStringLiteral("id"), 8},
            {QStringLiteral("session_id"), sessionId},
            {QStringLiteral("tool"), QStringLiteral("tag_list")},
            {QStringLiteral("arguments"), QJsonObject{}},
        }));
        socket.flush();
        readRawFrame(socket, &buffer, rawSecond.get(), 3000);
    }));
    QCOMPARE(rawFirst->value(QStringLiteral("type")).toString(), QStringLiteral("response"));
    QCOMPARE(rawFirst->value(QStringLiteral("id")).toString(), QStringLiteral("big-req-7"));
    QCOMPARE(rawFirst->value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(rawFirst->value(QStringLiteral("error")).toObject()
                 .value(QStringLiteral("code")).toString(), QStringLiteral("RESPONSE_TOO_LARGE"));
    QVERIFY(rawFirst->value(QStringLiteral("error")).toObject()
                .value(QStringLiteral("message")).toString().contains(QStringLiteral("1 MiB")));
    QCOMPARE(rawSecond->value(QStringLiteral("type")).toString(), QStringLiteral("response"));
    QCOMPARE(rawSecond->value(QStringLiteral("id")).toInt(), 8);
    QCOMPARE(rawSecond->value(QStringLiteral("ok")).toBool(), true);
    QCOMPARE(rawSecond->value(QStringLiteral("result")).toObject()
                 .value(QStringLiteral("small")).toBool(), true);

    auto clientLarge = std::make_shared<LocalMcpToolResult>();
    auto clientSmall = std::make_shared<LocalMcpToolResult>();
    QVERIFY(runWorker([endpointFile = host.endpointFilePath(), clientLarge, clientSmall] {
        LocalMcpClient client(endpointFile);
        *clientLarge = client.callTool(QStringLiteral("tag_list"),
                                       QJsonObject{{QStringLiteral("big"), true}}, 3000);
        *clientSmall = client.callTool(QStringLiteral("tag_list"), QJsonObject{}, 3000);
    }));
    QVERIFY(!clientLarge->ok);
    QCOMPARE(clientLarge->errorCode, QStringLiteral("RESPONSE_TOO_LARGE"));
    QVERIFY(!clientLarge->errorMessage.contains(QStringLiteral("INVALID_RESPONSE")));
    QVERIFY2(clientSmall->ok, qPrintable(clientSmall->errorMessage));
    QCOMPARE(clientSmall->result.value(QStringLiteral("small")).toBool(), true);
    host.stop();
}

QTEST_GUILESS_MAIN(McpLocalIpcTest)
#include "McpLocalIpcTest.moc"
