#include "mcp/LocalMcpHost.h"
#include "mcp/McpTools.h"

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
#include <aclapi.h>
#include <qt_windows.h>
#include <vector>
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/stat.h>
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

#ifdef Q_OS_WIN
bool currentUserTokenBuffer(std::vector<BYTE> *buffer, QString *errorMessage)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法读取当前用户令牌（错误 %1）").arg(GetLastError());
        return false;
    }
    DWORD needed = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    if (needed == 0) {
        const DWORD code = GetLastError();
        CloseHandle(token);
        if (errorMessage)
            *errorMessage = QStringLiteral("无法确定当前用户 SID（错误 %1）").arg(code);
        return false;
    }
    buffer->resize(needed);
    if (!GetTokenInformation(token, TokenUser, buffer->data(), needed, &needed)) {
        const DWORD code = GetLastError();
        CloseHandle(token);
        if (errorMessage)
            *errorMessage = QStringLiteral("无法读取当前用户 SID（错误 %1）").arg(code);
        return false;
    }
    CloseHandle(token);
    return true;
}

bool protectPathForCurrentUser(const QString &path, bool directory, QString *errorMessage)
{
    const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
    const DWORD attributes = GetFileAttributesW(native.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        if (errorMessage)
            *errorMessage = QStringLiteral("路径不存在（错误 %1）").arg(GetLastError());
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("拒绝使用符号链接或重解析点：%1").arg(path);
        return false;
    }
    if (directory && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        if (errorMessage) *errorMessage = QStringLiteral("目标不是目录：%1").arg(path);
        return false;
    }
    if (!directory && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        if (errorMessage) *errorMessage = QStringLiteral("目标不是文件：%1").arg(path);
        return false;
    }

    std::vector<BYTE> tokenBuffer;
    QString tokenError;
    if (!currentUserTokenBuffer(&tokenBuffer, &tokenError)) {
        if (errorMessage) *errorMessage = tokenError;
        return false;
    }
    const PSID userSid = reinterpret_cast<TOKEN_USER *>(tokenBuffer.data())->User.Sid;

    EXPLICIT_ACCESSW entry{};
    entry.grfAccessPermissions = GENERIC_ALL;
    entry.grfAccessMode = SET_ACCESS;
    entry.grfInheritance = directory ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE) : NO_INHERITANCE;
    entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    entry.Trustee.TrusteeType = TRUSTEE_IS_USER;
    entry.Trustee.ptstrName = reinterpret_cast<LPWSTR>(userSid);
    PACL acl = nullptr;
    DWORD result = SetEntriesInAclW(1, &entry, nullptr, &acl);
    if (result != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法生成仅当前用户 ACL（错误 %1）").arg(result);
        return false;
    }
    result = SetNamedSecurityInfoW(
        const_cast<LPWSTR>(native.c_str()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
        userSid, nullptr, acl, nullptr);
    if (acl != nullptr)
        LocalFree(acl);
    if (result != ERROR_SUCCESS) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法设置当前用户独占权限（错误 %1）").arg(result);
        return false;
    }

    PSID owner = nullptr;
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    result = GetNamedSecurityInfoW(native.c_str(), SE_FILE_OBJECT,
                                   OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                   &owner, nullptr, &dacl, nullptr, &descriptor);
    bool valid = result == ERROR_SUCCESS && owner != nullptr && dacl != nullptr
        && EqualSid(owner, userSid);
    if (valid) {
        SECURITY_DESCRIPTOR_CONTROL control = 0;
        DWORD revision = 0;
        valid = GetSecurityDescriptorControl(descriptor, &control, &revision)
            && (control & SE_DACL_PROTECTED) != 0;
    }
    if (valid) {
        ACL_SIZE_INFORMATION info{};
        if (!GetAclInformation(dacl, &info, sizeof(info), AclSizeInformation)) {
            valid = false;
        } else {
            for (DWORD index = 0; valid && index < info.AceCount; ++index) {
                void *ace = nullptr;
                if (!GetAce(dacl, index, &ace) || ace == nullptr) {
                    valid = false;
                    break;
                }
                const auto *header = static_cast<const ACE_HEADER *>(ace);
                if (header->AceType != ACCESS_ALLOWED_ACE_TYPE) {
                    valid = false;
                    break;
                }
                const auto *allowed = static_cast<const ACCESS_ALLOWED_ACE *>(ace);
                const PSID sid = reinterpret_cast<PSID>(
                    const_cast<DWORD *>(&allowed->SidStart));
                if (!EqualSid(sid, userSid)) {
                    valid = false;
                    break;
                }
            }
        }
    }
    if (descriptor != nullptr)
        LocalFree(descriptor);
    if (!valid) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法验证端点路径仅受当前用户保护：%1").arg(path);
        return false;
    }
    return true;
}
#else
bool protectPathForCurrentUser(const QString &path, bool directory, QString *errorMessage)
{
    const QByteArray encoded = QFile::encodeName(path);
    struct stat status{};
    if (::lstat(encoded.constData(), &status) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法检查路径：%1").arg(QString::fromLocal8Bit(::strerror(errno)));
        return false;
    }
    if (S_ISLNK(status.st_mode)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("拒绝使用符号链接：%1").arg(path);
        return false;
    }
    const mode_t wanted = directory ? 0700 : 0600;
    if (::chmod(encoded.constData(), wanted) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法设置权限：%1").arg(QString::fromLocal8Bit(::strerror(errno)));
        return false;
    }
    if (::stat(encoded.constData(), &status) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法验证权限：%1").arg(QString::fromLocal8Bit(::strerror(errno)));
        return false;
    }
    const bool correctType = directory ? S_ISDIR(status.st_mode)
                                       : (S_ISREG(status.st_mode) || S_ISSOCK(status.st_mode));
    if (!correctType || (status.st_mode & 0777) != wanted || status.st_uid != geteuid()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("路径权限或所有者不符合仅当前用户要求：%1").arg(path);
        return false;
    }
    return true;
}
#endif

bool protectSocketForCurrentUser(const QString &path, QString *errorMessage)
{
#ifdef Q_OS_WIN
    Q_UNUSED(path);
    Q_UNUSED(errorMessage);
    return true;
#else
    return protectPathForCurrentUser(path, false, errorMessage);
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
    QString protectionError;
    if (!protectPathForCurrentUser(directory, true, &protectionError)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法保护 MCP 端点目录：%1").arg(protectionError);
        return false;
    }
    if (QFileInfo(endpointFile).isSymLink()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("MCP 端点配置为符号链接，拒绝写入：%1").arg(endpointFile);
        return false;
    }
    const bool mergeRequestAllowed =
        config.allowedTools.contains(QStringLiteral("tag_merge_apply"));
    const QString tierText = config.accessTier.isEmpty()
        ? (mergeRequestAllowed ? QStringLiteral("merge_request") : QStringLiteral("read_only"))
        : config.accessTier;
    QStringList allowedToolNames = config.allowedTools.values();
    allowedToolNames.sort();
    QJsonArray allowedTools;
    for (const QString &name : allowedToolNames)
        allowedTools.append(name);
    QJsonArray permissions{QStringLiteral("tags:read")};
    if (config.allowedTools.contains(mcp::tagSearchTool))
        permissions.append(QStringLiteral("tags:search"));
    if (mergeRequestAllowed)
        permissions.append(QStringLiteral("tags:merge:request"));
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
        {QStringLiteral("access_tier"), tierText},
        {QStringLiteral("allowed_tools"), allowedTools},
        {QStringLiteral("permissions"), permissions},
        {QStringLiteral("read_only"), !mergeRequestAllowed},
        {QStringLiteral("write_requires_gui_confirmation"), mergeRequestAllowed},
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
    if (!QFileInfo::exists(endpointFile)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("MCP 端点文件提交后不存在：%1").arg(endpointFile);
        return false;
    }
    if (!protectPathForCurrentUser(endpointFile, false, &protectionError)) {
        QFile::remove(endpointFile);
        if (errorMessage)
            *errorMessage = QStringLiteral("无法保护 MCP 端点文件：%1").arg(protectionError);
        return false;
    }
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
    const QFileInfo endpointDirInfo(mcpDirectory());
    if ((endpointDirInfo.exists() && endpointDirInfo.isSymLink())
        || QFileInfo(endpointFile).isSymLink())
    {
        lastError = QStringLiteral("MCP 端点目录或配置是符号链接，拒绝启动");
        if (errorMessage) *errorMessage = lastError;
        config = {};
        return false;
    }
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
    QString socketError;
    if (!protectSocketForCurrentUser(server->fullServerName(), &socketError)) {
        lastError = QStringLiteral("无法保护 MCP 本地套接字：%1").arg(socketError);
        if (errorMessage) *errorMessage = lastError;
        stop();
        return false;
    }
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
    const bool mergeRequestAllowed =
        config.allowedTools.contains(QStringLiteral("tag_merge_apply"));
    const QString tierText = config.accessTier.isEmpty()
        ? (mergeRequestAllowed ? QStringLiteral("merge_request") : QStringLiteral("read_only"))
        : config.accessTier;
    QStringList allowedToolNames = config.allowedTools.values();
    allowedToolNames.sort();
    QJsonArray allowedTools;
    for (const QString &name : allowedToolNames)
        allowedTools.append(name);
    QJsonArray permissions{QStringLiteral("tags:read")};
    if (config.allowedTools.contains(mcp::tagSearchTool))
        permissions.append(QStringLiteral("tags:search"));
    if (mergeRequestAllowed)
        permissions.append(QStringLiteral("tags:merge:request"));
    writeFrame(connection.socket, QJsonObject{
        {QStringLiteral("type"), QStringLiteral("auth_result")},
        {QStringLiteral("ok"), true},
        {QStringLiteral("protocol"), ipcProtocolVersion},
        {QStringLiteral("session_id"), connection.sessionId},
        {QStringLiteral("instance_id"), instanceId},
        {QStringLiteral("access_tier"), tierText},
        {QStringLiteral("allowed_tools"), allowedTools},
        {QStringLiteral("read_only"), !mergeRequestAllowed},
        {QStringLiteral("permissions"), permissions},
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
        if (mcp::toolNames().contains(tool)) {
            sendRequestError(connection.socket, id, QStringLiteral("PERMISSION_DENIED"),
                             QStringLiteral("当前为只读查询档位，工具 %1 未授权；"
                                            "请在 DarkEye 设置 → MCP 本地服务切换为"
                                            "“允许申请归并（每批仍需 GUI 确认）”并重新连接客户端")
                                 .arg(tool));
        } else {
            sendRequestError(connection.socket, id, QStringLiteral("UNKNOWN_TOOL"),
                             QStringLiteral("未知工具：%1").arg(tool));
        }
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
    if (QJsonDocument(response).toJson(QJsonDocument::Compact).size() > maxFrameBytes) {
        // Keep the original request ID and connection so the caller can retry a
        // smaller page instead of seeing an unassociated protocol failure.
        response = QJsonObject{
            {QStringLiteral("type"), QStringLiteral("response")},
            {QStringLiteral("id"), id},
            {QStringLiteral("ok"), false},
            {QStringLiteral("error"), QJsonObject{
                {QStringLiteral("code"), QStringLiteral("RESPONSE_TOO_LARGE")},
                {QStringLiteral("message"),
                 QStringLiteral("响应超过 1 MiB 上限，请减小 limit、关闭 include_details、"
                                "显式设置 tag_list 的 alias_preview_limit 并用 "
                                "tag_list_redirects(root_id) 分页补取别名后重试")}}},
        };
    }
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
