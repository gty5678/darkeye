#include "mcp/LocalMcpHost.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTimer>
#include <QUuid>
#include <QVariant>

#include <cstring>
#include <exception>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <cerrno>
#include <csignal>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace
{

constexpr int authTimeoutMs = 5000;

QString canonicalOrAbsolute(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
}

QString sha256Hex(const QString &text)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString endpointNameFor(const QString &canonicalDataDir)
{
    return QStringLiteral("darkeye-mcp-") + sha256Hex(canonicalDataDir).left(24);
}

QString randomHexToken(int bytes)
{
    QByteArray raw(bytes, Qt::Uninitialized);
    auto *generator = QRandomGenerator::system();
    for (int index = 0; index < bytes; ++index)
        raw[index] = char(generator->bounded(256));
    return QString::fromLatin1(raw.toHex());
}

bool constantTimeEquals(const QString &left, const QString &right)
{
    const QByteArray a = QCryptographicHash::hash(left.toUtf8(), QCryptographicHash::Sha256);
    const QByteArray b = QCryptographicHash::hash(right.toUtf8(), QCryptographicHash::Sha256);
    if (a.size() != b.size())
        return false;
    unsigned char difference = 0;
    for (int index = 0; index < a.size(); ++index)
        difference |= static_cast<unsigned char>(a[index] ^ b[index]);
    return difference == 0;
}

bool processAlive(qint64 pid)
{
    if (pid <= 0)
        return false;
#ifdef Q_OS_WIN
    if (pid > 0xffffffffLL)
        return false;
    const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (handle == nullptr)
        return GetLastError() == ERROR_ACCESS_DENIED;
    DWORD exitCode = 0;
    const bool alive = GetExitCodeProcess(handle, &exitCode) && exitCode == STILL_ACTIVE;
    CloseHandle(handle);
    return alive;
#else
    if (::kill(static_cast<pid_t>(pid), 0) == 0)
        return true;
    return errno == EPERM;
#endif
}

void restrictFilePermissions(const QString &path, bool directory)
{
#ifndef Q_OS_WIN
    QFileDevice::Permissions permissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (directory)
        permissions |= QFileDevice::ExeOwner;
    QFile::setPermissions(path, permissions);
#else
    Q_UNUSED(path);
    Q_UNUSED(directory);
#endif
}

QJsonValue readJsonFile(const QString &path, bool *valid)
{
    *valid = false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = file.read(256 * 1024);
    if (file.size() > 256 * 1024)
        return {};
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return {};
    *valid = true;
    return document.isObject() ? QJsonValue(document.object()) : QJsonValue();
}

struct Connection final
{
    QLocalSocket *socket = nullptr;
    QByteArray buffer;
    bool authenticated = false;
    QString sessionId;
    QTimer *authTimer = nullptr;
};

} // namespace

namespace darkeye
{

class LocalMcpHost::Private final
{
public:
    explicit Private(LocalMcpHost *owner) : owner(owner) {}
    ~Private() { stop(); }

    bool start(const LocalMcpHostConfig &config, QString *errorMessage);
    void stop();
    bool writeFrame(QLocalSocket *socket, const QJsonObject &object);
    void sendAuthErrorAndClose(QLocalSocket *socket, const QString &code, const QString &message);
    void sendRequestError(QLocalSocket *socket, const QJsonValue &id, const QString &code,
                          const QString &message);
    void onNewConnection();
    void onReadyRead(QLocalSocket *socket);
    void handleFrame(Connection &connection, const QByteArray &frame);
    void handleAuth(Connection &connection, const QJsonObject &object);
    void handleRequest(Connection &connection, const QJsonObject &object);
    void rejectConnection(QLocalSocket *socket, const QString &code, const QString &message);
    void removeOwnEndpointFile();
    bool writeEndpointFile(QString *errorMessage);
    QString mcpDirectory() const;

    LocalMcpHost *owner = nullptr;
    QLocalServer *server = nullptr;
    QHash<QLocalSocket *, Connection> connections;
    LocalMcpHostConfig config;
    QString dataDir;
    QString endpointFile;
    QString endpointName;
    QString token;
    QString instanceId;
    QString sessionId;
    QString snapshotScope;
    QString lastError;
    bool listening = false;
};

QString LocalMcpHost::Private::mcpDirectory() const
{
    return QDir(dataDir).filePath(QStringLiteral("mcp"));
}

bool LocalMcpHost::Private::writeFrame(QLocalSocket *socket, const QJsonObject &object)
{
    if (socket == nullptr || socket->state() != QLocalSocket::ConnectedState)
        return false;
    QByteArray payload = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (payload.size() > maxFrameBytes)
        payload = QJsonDocument(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("error")},
            {QStringLiteral("ok"), false},
            {QStringLiteral("error"), QJsonObject{
                {QStringLiteral("code"), QStringLiteral("RESPONSE_TOO_LARGE")},
                {QStringLiteral("message"), QStringLiteral("响应超过大小限制")}}}})
            .toJson(QJsonDocument::Compact);
    const quint32 length = quint32(payload.size());
    QByteArray frame;
    frame.resize(4);
    frame[0] = char((length >> 24) & 0xff);
    frame[1] = char((length >> 16) & 0xff);
    frame[2] = char((length >> 8) & 0xff);
    frame[3] = char(length & 0xff);
    frame.append(payload);
    return socket->write(frame) == frame.size();
}

void LocalMcpHost::Private::sendAuthErrorAndClose(QLocalSocket *socket, const QString &code,
                                                  const QString &message)
{
    writeFrame(socket, QJsonObject{
        {QStringLiteral("type"), QStringLiteral("auth_result")},
        {QStringLiteral("ok"), false},
        {QStringLiteral("error"), QJsonObject{
            {QStringLiteral("code"), code},
            {QStringLiteral("message"), message}}}});
    if (socket != nullptr) {
        socket->flush();
        socket->disconnectFromServer();
    }
}

void LocalMcpHost::Private::sendRequestError(QLocalSocket *socket, const QJsonValue &id,
                                             const QString &code, const QString &message)
{
    writeFrame(socket, QJsonObject{
        {QStringLiteral("type"), QStringLiteral("response")},
        {QStringLiteral("id"), id},
        {QStringLiteral("ok"), false},
        {QStringLiteral("error"), QJsonObject{
            {QStringLiteral("code"), code},
            {QStringLiteral("message"), message}}}});
    if (socket != nullptr)
        socket->flush();
}

void LocalMcpHost::Private::rejectConnection(QLocalSocket *socket, const QString &code,
                                             const QString &message)
{
    writeFrame(socket, QJsonObject{
        {QStringLiteral("type"), QStringLiteral("error")},
        {QStringLiteral("ok"), false},
        {QStringLiteral("error"), QJsonObject{
            {QStringLiteral("code"), code},
            {QStringLiteral("message"), message}}}});
    if (socket != nullptr) {
        socket->flush();
        socket->disconnectFromServer();
    }
}

bool LocalMcpHost::Private::writeEndpointFile(QString *errorMessage)
{
    const QString directory = mcpDirectory();
    if (!QDir().mkpath(directory)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法创建 MCP 端点目录：%1").arg(directory);
        return false;
    }
    restrictFilePermissions(directory, true);
    QJsonObject data{
        {QStringLiteral("version"), 1},
        {QStringLiteral("ipc_protocol"), ipcProtocolVersion},
        {QStringLiteral("endpoint"), endpointName},
        {QStringLiteral("token"), token},
        {QStringLiteral("instance_id"), instanceId},
        {QStringLiteral("session_id"), sessionId},
        {QStringLiteral("pid"), double(QCoreApplication::applicationPid())},
        {QStringLiteral("database_path"), canonicalOrAbsolute(config.databasePath)},
        {QStringLiteral("data_directory"), dataDir},
        {QStringLiteral("permissions"), QJsonArray{QStringLiteral("tags:read")}},
        {QStringLiteral("read_only"), true},
        {QStringLiteral("created_at"),
         QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
    };
    QSaveFile file(endpointFile);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法写入 MCP 端点文件：%1").arg(file.errorString());
        return false;
    }
    file.write(QJsonDocument(data).toJson(QJsonDocument::Compact));
    if (!file.commit()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法提交 MCP 端点文件：%1").arg(file.errorString());
        return false;
    }
    restrictFilePermissions(endpointFile, false);
    return true;
}

void LocalMcpHost::Private::removeOwnEndpointFile()
{
    if (endpointFile.isEmpty())
        return;
    bool valid = false;
    const QJsonValue value = readJsonFile(endpointFile, &valid);
    if (!valid || !value.isObject()) {
        if (QFileInfo::exists(endpointFile) && !listening)
            QFile::remove(endpointFile);
        return;
    }
    const QJsonObject object = value.toObject();
    if (object.value(QStringLiteral("session_id")).toString() == sessionId
        && object.value(QStringLiteral("instance_id")).toString() == instanceId)
        QFile::remove(endpointFile);
}

bool LocalMcpHost::Private::start(const LocalMcpHostConfig &newConfig, QString *errorMessage)
{
    if (listening || server != nullptr) {
        if (errorMessage)
            *errorMessage = QStringLiteral("MCP 本地服务已在运行");
        return false;
    }
    lastError.clear();
    if (newConfig.dataDirectory.trimmed().isEmpty()) {
        lastError = QStringLiteral("未配置数据目录，无法启动 MCP");
        if (errorMessage) *errorMessage = lastError;
        return false;
    }
    if (newConfig.databasePath.trimmed().isEmpty()) {
        lastError = QStringLiteral("数据库尚未打开，无法启动 MCP");
        if (errorMessage) *errorMessage = lastError;
        return false;
    }
    if (!newConfig.dispatcher) {
        lastError = QStringLiteral("MCP 工具回调尚未配置");
        if (errorMessage) *errorMessage = lastError;
        return false;
    }

    config = newConfig;
    const QString requestedDataDir = QDir::cleanPath(QDir(newConfig.dataDirectory).absolutePath());
    if (!QDir().mkpath(requestedDataDir)) {
        lastError = QStringLiteral("无法创建数据目录：%1").arg(requestedDataDir);
        if (errorMessage) *errorMessage = lastError;
        return false;
    }
    dataDir = canonicalOrAbsolute(requestedDataDir);
    endpointName = endpointNameFor(dataDir);
    endpointFile = QDir(dataDir).filePath(QStringLiteral("mcp/endpoint.json"));
    instanceId = sha256Hex(canonicalOrAbsolute(newConfig.databasePath) + QStringLiteral("\n") + dataDir)
                     .left(32);
    sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    token = randomHexToken(32);
    snapshotScope = instanceId + u':' + sessionId;

    // Refuse to replace an endpoint that another live process still owns. Only
    // clean stale files after verifying their recorded PID is gone and their
    // endpoint name matches the deterministic name for this data directory.
    bool verifiedStaleOwnEndpoint = false;
    if (QFileInfo::exists(endpointFile)) {
        bool valid = false;
        const QJsonValue existingValue = readJsonFile(endpointFile, &valid);
        if (valid && existingValue.isObject()) {
            const QJsonObject existing = existingValue.toObject();
            const QString existingName = existing.value(QStringLiteral("endpoint")).toString();
            const qint64 existingPid = static_cast<qint64>(
                existing.value(QStringLiteral("pid")).toDouble(0));
            if (existingPid > 0 && processAlive(existingPid)) {
                lastError = QStringLiteral("当前数据目录已有活动的 DarkEye MCP 实例");
                if (errorMessage) *errorMessage = lastError;
                config = {};
                return false;
            }
            verifiedStaleOwnEndpoint = existingName == endpointName && existingPid > 0;
        }
    }

    auto *newServer = new QLocalServer(owner);
    newServer->setSocketOptions(QLocalServer::UserAccessOption);
    newServer->setMaxPendingConnections(maxConnections);
    connect(newServer, &QLocalServer::newConnection, owner, [this] { onNewConnection(); });

    const auto tryListen = [newServer, this]() { return newServer->listen(endpointName); };
    bool listened = tryListen();
    if (!listened) {
        // Probe whether an existing endpoint actually answers before touching
        // anything. A failed connection means the local socket is stale.
        QLocalSocket probe;
        probe.connectToServer(endpointName);
        const bool occupied = probe.waitForConnected(150);
        if (occupied) {
            probe.abort();
            lastError = QStringLiteral("本地 MCP 端点已被其他实例占用：%1").arg(endpointName);
            delete newServer;
            config = {};
            if (errorMessage) *errorMessage = lastError;
            return false;
        }
        probe.abort();
        bool mayRemoveStale = verifiedStaleOwnEndpoint;
#ifndef Q_OS_WIN
        const QFileInfo socketInfo(QDir::temp().filePath(endpointName));
        mayRemoveStale = mayRemoveStale
            || (socketInfo.exists()
                && socketInfo.ownerId() == static_cast<uint>(::getuid()));
#endif
        if (mayRemoveStale) {
            QLocalServer::removeServer(endpointName);
            listened = tryListen();
        }
        if (!listened) {
            lastError = QStringLiteral("无法监听本地 MCP 端点：%1").arg(newServer->errorString());
            delete newServer;
            config = {};
            if (errorMessage) *errorMessage = lastError;
            return false;
        }
    }

    server = newServer;
    listening = true;
    if (QFileInfo::exists(endpointFile))
        QFile::remove(endpointFile);
#ifndef Q_OS_WIN
    restrictFilePermissions(server->fullServerName(), false);
#endif
    QString endpointError;
    if (!writeEndpointFile(&endpointError)) {
        lastError = endpointError;
        if (errorMessage) *errorMessage = lastError;
        stop();
        return false;
    }
    emit owner->stateChanged();
    return true;
}

void LocalMcpHost::Private::stop()
{
    const bool wasListening = listening;
    listening = false;
    for (auto it = connections.begin(); it != connections.end(); ++it) {
        if (it.value().socket != nullptr) {
            QObject::disconnect(it.value().socket, nullptr, owner, nullptr);
            it.value().socket->abort();
        }
    }
    connections.clear();
    const QString oldEndpointName = endpointName;
    const QString oldToken = token;
    const QString oldSessionId = sessionId;
    const QString oldInstanceId = instanceId;
    if (server != nullptr) {
        QObject::disconnect(server, nullptr, owner, nullptr);
        server->close();
        delete server;
        server = nullptr;
        if (wasListening && !oldEndpointName.isEmpty())
            QLocalServer::removeServer(oldEndpointName);
    }
    if (wasListening)
        removeOwnEndpointFile();
    config.dispatcher = {};
    config = {};
    token.clear();
    sessionId.clear();
    snapshotScope.clear();
    instanceId.clear();
    Q_UNUSED(oldToken);
    Q_UNUSED(oldSessionId);
    Q_UNUSED(oldInstanceId);
    if (wasListening)
        emit owner->stateChanged();
}

void LocalMcpHost::Private::onNewConnection()
{
    if (server == nullptr || !listening)
        return;
    while (QLocalSocket *socket = server->nextPendingConnection()) {
        socket->setParent(server);
        if (connections.size() >= maxConnections) {
            rejectConnection(socket, QStringLiteral("BUSY"),
                             QStringLiteral("MCP 服务连接数已达上限，请稍后重试"));
            socket->disconnectFromServer();
            socket->deleteLater();
            continue;
        }
        Connection connection;
        connection.socket = socket;
        auto *timer = new QTimer(socket);
        timer->setSingleShot(true);
        connection.authTimer = timer;
        connections.insert(socket, connection);

        connect(socket, &QLocalSocket::readyRead, owner,
                [this, socket] { onReadyRead(socket); });
        connect(socket, &QLocalSocket::disconnected, owner,
                [this, socket] { connections.remove(socket); socket->deleteLater(); });
        connect(socket, &QLocalSocket::errorOccurred, owner,
                [this, socket](QLocalSocket::LocalSocketError) {
                    connections.remove(socket);
                    socket->deleteLater();
                });
        connect(timer, &QTimer::timeout, owner, [this, socket] {
            if (connections.contains(socket) && !connections.value(socket).authenticated) {
                sendAuthErrorAndClose(socket, QStringLiteral("AUTH_TIMEOUT"),
                                      QStringLiteral("MCP 握手超时"));
                connections.remove(socket);
            }
        });
        timer->start(authTimeoutMs);
        if (socket->bytesAvailable() > 0)
            onReadyRead(socket);
    }
}

void LocalMcpHost::Private::onReadyRead(QLocalSocket *socket)
{
    auto it = connections.find(socket);
    if (it == connections.end())
        return;
    Connection &connection = it.value();
    connection.buffer.append(socket->readAll());
    while (true) {
        if (connection.buffer.size() < 4)
            return;
        const auto *raw = reinterpret_cast<const uchar *>(connection.buffer.constData());
        const quint32 length = (quint32(raw[0]) << 24) | (quint32(raw[1]) << 16)
            | (quint32(raw[2]) << 8) | quint32(raw[3]);
        if (length == 0 || length > maxFrameBytes) {
            if (connection.authenticated)
                sendRequestError(socket, QJsonValue(), QStringLiteral("FRAME_TOO_LARGE"),
                                 QStringLiteral("IPC 帧无效或超过 1 MiB"));
            else
                sendAuthErrorAndClose(socket, QStringLiteral("FRAME_TOO_LARGE"),
                                      QStringLiteral("IPC 帧无效或超过 1 MiB"));
            if (socket != nullptr) {
                socket->flush();
                socket->disconnectFromServer();
            }
            connections.remove(socket);
            return;
        }
        if (connection.buffer.size() < int(4 + length))
            return;
        const QByteArray frame = connection.buffer.mid(4, int(length));
        connection.buffer.remove(0, int(4 + length));
        handleFrame(connection, frame);
        if (!connections.contains(socket))
            return;
        // handleFrame may have closed the connection, in which case the map
        // was cleared by the disconnect handler or explicit removal.
        auto current = connections.find(socket);
        if (current == connections.end())
            return;
        if (current->buffer.isEmpty())
            return;
    }
}

void LocalMcpHost::Private::handleFrame(Connection &connection, const QByteArray &frame)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(frame, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (connection.authenticated) {
            sendRequestError(connection.socket, QJsonValue(), QStringLiteral("INVALID_FRAME"),
                             QStringLiteral("IPC 帧不是有效的 UTF-8 JSON 对象"));
            return;
        }
        sendAuthErrorAndClose(connection.socket, QStringLiteral("INVALID_FRAME"),
                              QStringLiteral("IPC 握手帧不是有效的 JSON 对象"));
        connections.remove(connection.socket);
        return;
    }
    const QJsonObject object = document.object();
    if (!connection.authenticated)
        handleAuth(connection, object);
    else
        handleRequest(connection, object);
}

void LocalMcpHost::Private::handleAuth(Connection &connection, const QJsonObject &object)
{
    if (object.value(QStringLiteral("type")).toString() != QStringLiteral("auth")) {
        sendAuthErrorAndClose(connection.socket, QStringLiteral("UNAUTHENTICATED"),
                              QStringLiteral("请先完成 MCP 本地认证握手"));
        connections.remove(connection.socket);
        return;
    }
    const QJsonValue protocolValue = object.value(QStringLiteral("protocol"));
    if (!protocolValue.isDouble()
        || protocolValue.toDouble() != double(ipcProtocolVersion))
    {
        sendAuthErrorAndClose(connection.socket, QStringLiteral("VERSION_MISMATCH"),
                              QStringLiteral("MCP 本地 IPC 协议版本不兼容"));
        connections.remove(connection.socket);
        return;
    }
    const QJsonValue instanceValue = object.value(QStringLiteral("instance_id"));
    if (!instanceValue.isString() || instanceValue.toString() != instanceId) {
        sendAuthErrorAndClose(connection.socket, QStringLiteral("WRONG_DATABASE"),
                              QStringLiteral("端点实例 ID 与当前数据库不匹配，请更新客户端配置"));
        connections.remove(connection.socket);
        return;
    }
    const QJsonValue tokenValue = object.value(QStringLiteral("token"));
    if (!tokenValue.isString() || !constantTimeEquals(tokenValue.toString(), token)) {
        sendAuthErrorAndClose(connection.socket, QStringLiteral("UNAUTHENTICATED"),
                              QStringLiteral("MCP 本地授权令牌无效或已过期"));
        connections.remove(connection.socket);
        return;
    }
    connection.authenticated = true;
    connection.sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (connection.authTimer != nullptr)
        connection.authTimer->stop();
    writeFrame(connection.socket, QJsonObject{
        {QStringLiteral("type"), QStringLiteral("auth_result")},
        {QStringLiteral("ok"), true},
        {QStringLiteral("protocol"), ipcProtocolVersion},
        {QStringLiteral("session_id"), connection.sessionId},
        {QStringLiteral("instance_id"), instanceId},
        {QStringLiteral("read_only"), true},
        {QStringLiteral("permissions"), QJsonArray{QStringLiteral("tags:read")}},
    });
    connection.socket->flush();
}

void LocalMcpHost::Private::handleRequest(Connection &connection, const QJsonObject &object)
{
    const QJsonValue id = object.contains(QStringLiteral("id"))
        ? object.value(QStringLiteral("id")) : QJsonValue(QJsonValue::Null);
    if (object.value(QStringLiteral("type")).toString() != QStringLiteral("request")) {
        sendRequestError(connection.socket, id, QStringLiteral("INVALID_REQUEST"),
                         QStringLiteral("IPC 消息类型无效"));
        return;
    }
    if (!id.isString() && !id.isDouble()) {
        sendRequestError(connection.socket, QJsonValue(QJsonValue::Null),
                         QStringLiteral("INVALID_REQUEST"), QStringLiteral("请求缺少有效的 request_id"));
        return;
    }
    const QJsonValue sessionValue = object.value(QStringLiteral("session_id"));
    if (!sessionValue.isString() || sessionValue.toString() != connection.sessionId) {
        sendRequestError(connection.socket, id, QStringLiteral("INVALID_SESSION"),
                         QStringLiteral("会话无效或已过期，请重新连接并认证"));
        connection.socket->flush();
        connection.socket->disconnectFromServer();
        connections.remove(connection.socket);
        return;
    }
    const QJsonValue toolValue = object.value(QStringLiteral("tool"));
    if (!toolValue.isString() || toolValue.toString().isEmpty()) {
        sendRequestError(connection.socket, id, QStringLiteral("INVALID_REQUEST"),
                         QStringLiteral("缺少工具名称"));
        return;
    }
    const QString tool = toolValue.toString();
    if (!config.allowedTools.contains(tool)) {
        sendRequestError(connection.socket, id, QStringLiteral("UNKNOWN_TOOL"),
                         QStringLiteral("未知或未授权的工具：%1").arg(tool));
        return;
    }
    const QJsonValue argumentsValue = object.value(QStringLiteral("arguments"));
    if (!argumentsValue.isUndefined() && !argumentsValue.isNull()
        && !argumentsValue.isObject())
    {
        sendRequestError(connection.socket, id, QStringLiteral("INVALID_PARAMS"),
                         QStringLiteral("arguments 必须是 JSON 对象"));
        return;
    }
    const QJsonObject arguments = argumentsValue.isObject() ? argumentsValue.toObject()
                                                            : QJsonObject{};
    if (!listening || !config.dispatcher) {
        sendRequestError(connection.socket, id, QStringLiteral("BUSY"),
                         QStringLiteral("MCP 服务正在停止或暂不可用"));
        return;
    }
    LocalMcpToolResult result;
    try {
        result = config.dispatcher(tool, arguments);
    } catch (const std::exception &exception) {
        result = LocalMcpToolResult::failure(
            QStringLiteral("INTERNAL_ERROR"),
            QStringLiteral("工具执行异常：%1").arg(QString::fromUtf8(exception.what())));
    } catch (...) {
        result = LocalMcpToolResult::failure(QStringLiteral("INTERNAL_ERROR"),
                                             QStringLiteral("工具执行异常"));
    }
    QJsonObject response{
        {QStringLiteral("type"), QStringLiteral("response")},
        {QStringLiteral("id"), id},
        {QStringLiteral("ok"), result.ok},
    };
    if (result.ok)
        response.insert(QStringLiteral("result"), result.result);
    else
        response.insert(QStringLiteral("error"), QJsonObject{
            {QStringLiteral("code"), result.errorCode.isEmpty()
                 ? QStringLiteral("TOOL_FAILED") : result.errorCode},
            {QStringLiteral("message"), result.errorMessage}});
    writeFrame(connection.socket, response);
    connection.socket->flush();
}

LocalMcpHost::LocalMcpHost(QObject *parent)
    : QObject(parent), d(std::make_unique<Private>(this))
{
}

LocalMcpHost::~LocalMcpHost() = default;

bool LocalMcpHost::start(const LocalMcpHostConfig &config, QString *errorMessage)
{
    return d->start(config, errorMessage);
}

void LocalMcpHost::stop()
{
    d->stop();
}

bool LocalMcpHost::isListening() const noexcept
{
    return d->listening;
}

QString LocalMcpHost::endpointName() const
{
    return d->endpointName;
}

QString LocalMcpHost::endpointFilePath() const
{
    return d->endpointFile;
}

QString LocalMcpHost::dataDirectory() const
{
    return d->dataDir;
}

QString LocalMcpHost::databasePath() const
{
    return d->config.databasePath;
}

QString LocalMcpHost::instanceId() const
{
    return d->instanceId;
}

QString LocalMcpHost::sessionId() const
{
    return d->sessionId;
}

QString LocalMcpHost::snapshotScope() const
{
    return d->snapshotScope;
}

QString LocalMcpHost::lastError() const
{
    return d->lastError;
}

int LocalMcpHost::activeConnections() const noexcept
{
    return d->connections.size();
}

} // namespace darkeye
