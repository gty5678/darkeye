#include "mcp/LocalMcpClient.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLocalSocket>

#include <algorithm>

namespace
{

bool parseEndpointFile(const QString &path, QJsonObject *endpoint, QString *code, QString *message)
{
    if (path.trimmed().isEmpty()) {
        if (code) *code = QStringLiteral("GUI_NOT_RUNNING");
        if (message)
            *message = QStringLiteral("未指定 DarkEye MCP 端点文件（请通过 --endpoint-file 提供）");
        return false;
    }
    QFile file(path);
    if (!file.exists()) {
        if (code) *code = QStringLiteral("GUI_NOT_RUNNING");
        if (message)
            *message = QStringLiteral(
                "未找到 DarkEye MCP 端点配置：DarkEye 未启动或未在设置中启用 MCP 本地服务");
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (code) *code = QStringLiteral("INVALID_ENDPOINT_FILE");
        if (message) *message = QStringLiteral("无法读取 DarkEye MCP 端点配置：%1").arg(file.errorString());
        return false;
    }
    if (file.size() > 256 * 1024) {
        if (code) *code = QStringLiteral("INVALID_ENDPOINT_FILE");
        if (message) *message = QStringLiteral("DarkEye MCP 端点配置过大");
        return false;
    }
    const QByteArray bytes = file.readAll();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (code) *code = QStringLiteral("INVALID_ENDPOINT_FILE");
        if (message) *message = QStringLiteral("DarkEye MCP 端点配置不是有效的 JSON");
        return false;
    }
    const QJsonObject object = document.object();
    const QJsonValue version = object.value(QStringLiteral("version"));
    const QJsonValue ipcProtocol = object.value(QStringLiteral("ipc_protocol"));
    if (!version.isDouble() || version.toDouble() != 1.0
        || !ipcProtocol.isDouble()
        || ipcProtocol.toDouble() != double(darkeye::LocalMcpHost::ipcProtocolVersion))
    {
        if (code) *code = QStringLiteral("VERSION_MISMATCH");
        if (message) *message = QStringLiteral("DarkEye MCP 本地端点协议版本不兼容");
        return false;
    }
    for (const QString &field : {QStringLiteral("endpoint"), QStringLiteral("token"),
                                 QStringLiteral("instance_id")}) {
        const QJsonValue value = object.value(field);
        if (!value.isString() || value.toString().isEmpty()) {
            if (code) *code = QStringLiteral("INVALID_ENDPOINT_FILE");
            if (message) *message = QStringLiteral("DarkEye MCP 端点配置缺少字段：%1").arg(field);
            return false;
        }
    }
    *endpoint = object;
    return true;
}

quint32 frameLength(const QByteArray &bytes)
{
    const auto *raw = reinterpret_cast<const uchar *>(bytes.constData());
    return (quint32(raw[0]) << 24) | (quint32(raw[1]) << 16) | (quint32(raw[2]) << 8)
        | quint32(raw[3]);
}

QString errorCodeFrom(const QJsonObject &object)
{
    return object.value(QStringLiteral("error")).toObject()
        .value(QStringLiteral("code")).toString();
}

QString errorMessageFrom(const QJsonObject &object)
{
    return object.value(QStringLiteral("error")).toObject()
        .value(QStringLiteral("message")).toString();
}

bool cancelled(const std::atomic_bool *flag)
{
    return flag != nullptr && flag->load();
}

bool failCancelled(QString *code, QString *message)
{
    if (code) *code = QStringLiteral("CANCELLED");
    if (message) *message = QStringLiteral("请求已取消");
    return false;
}

} // namespace

namespace darkeye
{

LocalMcpClient::LocalMcpClient(QString endpointFilePath)
    : m_endpointFilePath(std::move(endpointFilePath))
{
}

LocalMcpClient::~LocalMcpClient()
{
    reset();
}

void LocalMcpClient::setEndpointFilePath(QString endpointFilePath)
{
    if (m_endpointFilePath == endpointFilePath)
        return;
    reset();
    m_endpointFilePath = std::move(endpointFilePath);
}

QString LocalMcpClient::endpointFilePath() const
{
    return m_endpointFilePath;
}

bool LocalMcpClient::isAuthenticated() const noexcept
{
    return m_authenticated;
}

QString LocalMcpClient::sessionId() const
{
    return m_sessionId;
}

QString LocalMcpClient::instanceId() const
{
    return m_instanceId;
}

void LocalMcpClient::reset()
{
    m_authenticated = false;
    m_sessionId.clear();
    m_instanceId.clear();
    m_readBuffer.clear();
    if (m_socket != nullptr) {
        m_socket->abort();
        delete m_socket;
        m_socket = nullptr;
    }
}

bool LocalMcpClient::waitForBytes(qsizetype needed, const QDeadlineTimer &deadline,
                                  QString *code, QString *message, const std::atomic_bool *cancelFlag)
{
    if (cancelled(cancelFlag))
        return failCancelled(code, message);
    if (m_socket == nullptr) {
        if (code) *code = QStringLiteral("DISCONNECTED");
        if (message) *message = QStringLiteral("本地 MCP 连接已关闭");
        return false;
    }
    while (m_readBuffer.size() < needed) {
        if (cancelled(cancelFlag))
            return failCancelled(code, message);
        if (deadline.hasExpired()) {
            if (code) *code = QStringLiteral("TIMEOUT");
            if (message) *message = QStringLiteral("DarkEye 本地 MCP 调用超过总时限");
            return false;
        }
        if (m_socket->bytesAvailable() > 0) {
            m_readBuffer.append(m_socket->readAll());
            continue;
        }
        const qint64 remaining = deadline.remainingTime();
        if (remaining <= 0) {
            if (code) *code = QStringLiteral("TIMEOUT");
            if (message) *message = QStringLiteral("DarkEye 本地 MCP 调用超过总时限");
            return false;
        }
        if (!m_socket->waitForReadyRead(int(std::min<qint64>(remaining, 100)))) {
            if (cancelled(cancelFlag))
                return failCancelled(code, message);
            if (m_socket->bytesAvailable() > 0)
                continue;
            if (m_socket->state() != QLocalSocket::ConnectedState) {
                if (code) *code = QStringLiteral("DISCONNECTED");
                if (message)
                    *message = QStringLiteral("与 DarkEye 本地 MCP 服务的连接已断开");
                return false;
            }
            if (deadline.hasExpired()) {
                if (code) *code = QStringLiteral("TIMEOUT");
                if (message) *message = QStringLiteral("DarkEye 本地 MCP 调用超过总时限");
                return false;
            }
        }
    }
    return true;
}

bool LocalMcpClient::writeFrame(const QJsonObject &object, const QDeadlineTimer &deadline,
                                QString *code, QString *message,
                                const std::atomic_bool *cancelFlag)
{
    if (cancelled(cancelFlag))
        return failCancelled(code, message);
    if (deadline.hasExpired()) {
        if (code) *code = QStringLiteral("TIMEOUT");
        if (message) *message = QStringLiteral("DarkEye 本地 MCP 调用超过总时限");
        return false;
    }
    if (m_socket == nullptr || m_socket->state() != QLocalSocket::ConnectedState) {
        if (code) *code = QStringLiteral("DISCONNECTED");
        if (message) *message = QStringLiteral("本地 MCP 连接未建立或已断开");
        return false;
    }
    const QByteArray payload = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (payload.size() > LocalMcpHost::maxFrameBytes) {
        if (code) *code = QStringLiteral("FRAME_TOO_LARGE");
        if (message) *message = QStringLiteral("请求帧超过 1 MiB 限制");
        return false;
    }
    const quint32 length = quint32(payload.size());
    QByteArray frame;
    frame.resize(4);
    frame[0] = char((length >> 24) & 0xff);
    frame[1] = char((length >> 16) & 0xff);
    frame[2] = char((length >> 8) & 0xff);
    frame[3] = char(length & 0xff);
    frame.append(payload);
    if (m_socket->write(frame) != frame.size()) {
        if (code) *code = QStringLiteral("DISCONNECTED");
        if (message) *message = QStringLiteral("写入本地 MCP 请求失败：%1").arg(m_socket->errorString());
        return false;
    }
    while (m_socket->bytesToWrite() > 0) {
        if (cancelled(cancelFlag))
            return failCancelled(code, message);
        if (deadline.hasExpired()) {
            if (code) *code = QStringLiteral("TIMEOUT");
            if (message) *message = QStringLiteral("DarkEye 本地 MCP 调用超过总时限");
            return false;
        }
        if (m_socket->state() != QLocalSocket::ConnectedState) {
            if (code) *code = QStringLiteral("DISCONNECTED");
            if (message) *message = QStringLiteral("发送本地 MCP 请求时连接已断开");
            return false;
        }
        m_socket->waitForBytesWritten(int(std::min<qint64>(100, std::max<qint64>(1, deadline.remainingTime()))));
    }
    return true;
}

bool LocalMcpClient::readFrame(QJsonObject *object, const QDeadlineTimer &deadline,
                               QString *code, QString *message,
                               const std::atomic_bool *cancelFlag)
{
    if (!waitForBytes(4, deadline, code, message, cancelFlag))
        return false;
    const quint32 length = frameLength(m_readBuffer);
    if (length == 0 || length > quint32(LocalMcpHost::maxFrameBytes)) {
        if (code) *code = QStringLiteral("FRAME_TOO_LARGE");
        if (message) *message = QStringLiteral("DarkEye 返回了无效或过大的 IPC 帧");
        return false;
    }
    if (!waitForBytes(4 + qsizetype(length), deadline, code, message, cancelFlag))
        return false;
    const QByteArray payload = m_readBuffer.mid(4, int(length));
    m_readBuffer.remove(0, int(4 + length));
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (code) *code = QStringLiteral("INVALID_RESPONSE");
        if (message) *message = QStringLiteral("DarkEye 返回的 IPC 帧不是 JSON 对象");
        return false;
    }
    *object = document.object();
    return true;
}

LocalMcpToolResult LocalMcpClient::authenticate(int timeoutMs, const std::atomic_bool *cancelFlag)
{
    return authenticateUntil(QDeadlineTimer(timeoutMs, Qt::PreciseTimer), cancelFlag);
}

LocalMcpToolResult LocalMcpClient::authenticateUntil(const QDeadlineTimer &deadline,
                                                     const std::atomic_bool *cancelFlag)
{
    if (cancelled(cancelFlag))
        return LocalMcpToolResult::failure(QStringLiteral("CANCELLED"), QStringLiteral("请求已取消"));
    if (deadline.hasExpired())
        return LocalMcpToolResult::failure(QStringLiteral("TIMEOUT"),
                                           QStringLiteral("DarkEye 本地 MCP 调用超过总时限"));
    reset();
    QJsonObject endpoint;
    QString code;
    QString message;
    if (!parseEndpointFile(m_endpointFilePath, &endpoint, &code, &message))
        return LocalMcpToolResult::failure(code, message);

    const QString endpointName = endpoint.value(QStringLiteral("endpoint")).toString();
    const QString token = endpoint.value(QStringLiteral("token")).toString();
    const QString instanceId = endpoint.value(QStringLiteral("instance_id")).toString();

    m_socket = new QLocalSocket();
    m_socket->connectToServer(endpointName);
    bool connected = false;
    bool refused = false;
    while (!deadline.hasExpired()) {
        if (cancelled(cancelFlag)) {
            reset();
            return LocalMcpToolResult::failure(QStringLiteral("CANCELLED"),
                                               QStringLiteral("请求已取消"));
        }
        const qint64 remaining = deadline.remainingTime();
        if (remaining <= 0)
            break;
        if (m_socket->waitForConnected(int(std::min<qint64>(remaining, 100)))) {
            connected = true;
            break;
        }
        if (m_socket->state() == QLocalSocket::UnconnectedState) {
            refused = true;
            break;
        }
    }
    if (!connected) {
        reset();
        if (cancelled(cancelFlag))
            return LocalMcpToolResult::failure(QStringLiteral("CANCELLED"),
                                               QStringLiteral("请求已取消"));
        if (refused)
            return LocalMcpToolResult::failure(
                QStringLiteral("GUI_NOT_RUNNING"),
                QStringLiteral("无法连接 DarkEye 本地 MCP 服务（DarkEye 未运行、MCP 已停用或端点已失效）"));
        return LocalMcpToolResult::failure(QStringLiteral("TIMEOUT"),
                                           QStringLiteral("DarkEye 本地 MCP 调用超过总时限"));
    }
    if (!writeFrame(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("auth")},
                        {QStringLiteral("protocol"), LocalMcpHost::ipcProtocolVersion},
                        {QStringLiteral("token"), token},
                        {QStringLiteral("instance_id"), instanceId},
                        {QStringLiteral("client"), QStringLiteral("darkeye-mcp")},
                    },
                    deadline, &code, &message, cancelFlag))
    {
        reset();
        return LocalMcpToolResult::failure(code, message);
    }
    QJsonObject response;
    if (!readFrame(&response, deadline, &code, &message, cancelFlag)) {
        reset();
        return LocalMcpToolResult::failure(code, message);
    }
    const QString type = response.value(QStringLiteral("type")).toString();
    if (type != QStringLiteral("auth_result") && type != QStringLiteral("error")) {
        reset();
        return LocalMcpToolResult::failure(QStringLiteral("INVALID_RESPONSE"),
                                           QStringLiteral("DarkEye MCP 握手响应类型无效"));
    }
    if (!response.value(QStringLiteral("ok")).toBool()) {
        const QString failureCode = errorCodeFrom(response);
        const QString failureMessage = errorMessageFrom(response);
        reset();
        return LocalMcpToolResult::failure(
            failureCode.isEmpty() ? QStringLiteral("UNAUTHENTICATED") : failureCode,
            failureMessage.isEmpty() ? QStringLiteral("DarkEye MCP 本地认证失败") : failureMessage);
    }
    const QJsonValue protocol = response.value(QStringLiteral("protocol"));
    const QJsonValue session = response.value(QStringLiteral("session_id"));
    const QJsonValue responseInstance = response.value(QStringLiteral("instance_id"));
    if (!protocol.isDouble()
        || protocol.toDouble() != double(LocalMcpHost::ipcProtocolVersion)
        || !session.isString() || session.toString().isEmpty()
        || !responseInstance.isString() || responseInstance.toString() != instanceId)
    {
        reset();
        return LocalMcpToolResult::failure(QStringLiteral("VERSION_MISMATCH"),
                                           QStringLiteral("DarkEye MCP 握手返回的版本或实例不匹配"));
    }
    m_sessionId = session.toString();
    m_instanceId = responseInstance.toString();
    m_authenticated = true;
    return LocalMcpToolResult::success();
}

LocalMcpToolResult LocalMcpClient::callTool(const QString &tool, const QJsonObject &arguments,
                                            int timeoutMs, const std::atomic_bool *cancelFlag)
{
    return callToolUntil(tool, arguments, QDeadlineTimer(timeoutMs, Qt::PreciseTimer), cancelFlag);
}

LocalMcpToolResult LocalMcpClient::callToolUntil(const QString &tool, const QJsonObject &arguments,
                                                 const QDeadlineTimer &deadline,
                                                 const std::atomic_bool *cancelFlag)
{
    if (cancelled(cancelFlag))
        return LocalMcpToolResult::failure(QStringLiteral("CANCELLED"), QStringLiteral("请求已取消"));
    if (deadline.hasExpired())
        return LocalMcpToolResult::failure(QStringLiteral("TIMEOUT"),
                                           QStringLiteral("DarkEye 本地 MCP 调用超过总时限"));
    if (!m_authenticated) {
        const LocalMcpToolResult auth = authenticateUntil(deadline, cancelFlag);
        if (!auth.ok)
            return auth;
    }
    const QString requestId = QStringLiteral("req-%1").arg(++m_nextRequestId);
    QString code;
    QString message;
    if (!writeFrame(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("request")},
                        {QStringLiteral("id"), requestId},
                        {QStringLiteral("session_id"), m_sessionId},
                        {QStringLiteral("tool"), tool},
                        {QStringLiteral("arguments"), arguments},
                    },
                    deadline, &code, &message, cancelFlag))
    {
        reset();
        return LocalMcpToolResult::failure(code, message);
    }
    QJsonObject response;
    if (!readFrame(&response, deadline, &code, &message, cancelFlag)) {
        reset();
        return LocalMcpToolResult::failure(code, message);
    }
    if (response.value(QStringLiteral("type")).toString() != QStringLiteral("response")
        || !response.value(QStringLiteral("id")).isString()
        || response.value(QStringLiteral("id")).toString() != requestId)
    {
        reset();
        return LocalMcpToolResult::failure(QStringLiteral("INVALID_RESPONSE"),
                                           QStringLiteral("DarkEye IPC 响应关联 ID 不匹配"));
    }
    if (!response.value(QStringLiteral("ok")).toBool()) {
        const QString failureCode = errorCodeFrom(response);
        const QString failureMessage = errorMessageFrom(response);
        if (failureCode == QStringLiteral("INVALID_SESSION")
            || failureCode == QStringLiteral("DISCONNECTED"))
            reset();
        return LocalMcpToolResult::failure(
            failureCode.isEmpty() ? QStringLiteral("TOOL_FAILED") : failureCode,
            failureMessage.isEmpty() ? QStringLiteral("DarkEye 本地工具调用失败") : failureMessage);
    }
    const QJsonValue result = response.value(QStringLiteral("result"));
    if (!result.isObject())
        return LocalMcpToolResult::failure(QStringLiteral("INVALID_RESPONSE"),
                                           QStringLiteral("DarkEye 本地工具响应缺少结果对象"));
    return LocalMcpToolResult::success(result.toObject());
}

} // namespace darkeye
