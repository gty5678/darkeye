#include "McpTagController.h"

#include "database/repositories/TagQueryRepository.h"
#include "mcp/McpTools.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSettings>

namespace
{

QJsonValue nullableString(const std::optional<QString> &value)
{
    return value.has_value() ? QJsonValue(*value) : QJsonValue(QJsonValue::Null);
}

QJsonValue nullableId(const std::optional<qint64> &value)
{
    return value.has_value() ? QJsonValue(QString::number(*value))
                             : QJsonValue(QJsonValue::Null);
}

QJsonObject aliasJson(const darkeye::TagAliasInfo &alias)
{
    return QJsonObject{
        {QStringLiteral("id"), QString::number(alias.id)},
        {QStringLiteral("name"), alias.name},
        {QStringLiteral("name_language"), nullableString(alias.language)},
    };
}

QJsonArray aliasesJson(const QList<darkeye::TagAliasInfo> &aliases)
{
    QJsonArray array;
    for (const auto &alias : aliases)
        array.append(aliasJson(alias));
    return array;
}

void setIssueResult(darkeye::LocalMcpToolResult *result, const darkeye::TagQueryIssue &issue)
{
    QString code = QStringLiteral("TOOL_FAILED");
    switch (issue.code) {
    case darkeye::TagQueryError::None:
        return;
    case darkeye::TagQueryError::InvalidArgument:
        code = QStringLiteral("INVALID_PARAMS");
        break;
    case darkeye::TagQueryError::UnknownTagId:
        code = QStringLiteral("UNKNOWN_TAG_ID");
        break;
    case darkeye::TagQueryError::InvalidCursor:
        code = QStringLiteral("INVALID_CURSOR");
        break;
    case darkeye::TagQueryError::FilterMismatch:
        code = QStringLiteral("FILTER_MISMATCH");
        break;
    case darkeye::TagQueryError::StaleSnapshot:
        code = QStringLiteral("STALE_SNAPSHOT");
        break;
    case darkeye::TagQueryError::RedirectAnomaly:
        code = QStringLiteral("BROKEN_REDIRECT");
        break;
    case darkeye::TagQueryError::SqlFailure:
        code = QStringLiteral("SQL_ERROR");
        break;
    }
    *result = darkeye::LocalMcpToolResult::failure(code, issue.message);
}

struct PersistedReadResult final
{
    darkeye::McpPersistedSettings settings;
    bool ok = true;
};

PersistedReadResult readPersistedSettings(const QString &settingsFile)
{
    PersistedReadResult result;
    const QFileInfo info(settingsFile);
    if (info.exists() && (!info.isFile() || !info.isReadable())) {
        result.ok = false;
        return result;
    }
    QSettings store(settingsFile, QSettings::IniFormat);
    result.settings.enabled = store.value(QStringLiteral("Mcp/Enabled"), false).toBool();
    result.settings.allowDetails = store.value(QStringLiteral("Mcp/AllowDetails"), false).toBool();
    result.settings.allowSamples = store.value(QStringLiteral("Mcp/AllowSamples"), false).toBool();
    if (store.status() != QSettings::NoError) {
        result = {};
        result.ok = false;
    }
    return result;
}

bool writePersistedSettings(const QString &settingsFile, const darkeye::McpPersistedSettings &settings,
                            QString *errorMessage)
{
    const QFileInfo info(settingsFile);
    if (!info.absolutePath().isEmpty() && !QDir().mkpath(info.absolutePath())) {
        if (errorMessage)
            *errorMessage = QStringLiteral("无法创建设置目录：%1").arg(info.absolutePath());
        return false;
    }
    if (info.exists() && !info.isFile()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("设置路径不是普通文件：%1").arg(settingsFile);
        return false;
    }
    QSettings store(settingsFile, QSettings::IniFormat);
    store.setValue(QStringLiteral("Mcp/Enabled"), settings.enabled);
    store.setValue(QStringLiteral("Mcp/AllowDetails"), settings.allowDetails);
    store.setValue(QStringLiteral("Mcp/AllowSamples"), settings.allowSamples);
    store.sync();
    if (store.status() != QSettings::NoError) {
        if (errorMessage)
            *errorMessage = QStringLiteral("MCP 配置写入失败（错误码 %1）").arg(int(store.status()));
        return false;
    }
    return true;
}

QString helperExecutablePath()
{
    QString name = QStringLiteral("darkeye-mcp");
#ifdef Q_OS_WIN
    name += QStringLiteral(".exe");
#endif
    return QFileInfo(QDir(QCoreApplication::applicationDirPath()).filePath(name)).absoluteFilePath();
}

} // namespace

namespace darkeye
{

McpTagController::McpTagController(QSqlDatabase publicDatabase, settings::Paths paths,
                                   QObject *parent, McpSettingsWriter settingsWriter)
    : QObject(parent), m_database(std::move(publicDatabase)), m_paths(std::move(paths)),
      m_settingsWriter(std::move(settingsWriter))
{
    const PersistedReadResult persisted = readPersistedSettings(m_paths.settingsFile());
    if (!persisted.ok) {
        // Unreadable or malformed settings fail closed: disabled and no detail/sample permission.
        m_allowDetails = false;
        m_allowSamples = false;
        m_persistError = QStringLiteral("无法读取 MCP 配置，已采用保守默认（停用且不返回明细/样本）");
    } else {
        m_allowDetails = persisted.settings.allowDetails;
        m_allowSamples = persisted.settings.allowSamples;
    }
}

McpTagController::~McpTagController()
{
    if (m_host != nullptr)
        m_host->stop();
}

bool McpTagController::configuredEnabled() const
{
    const PersistedReadResult persisted = readPersistedSettings(m_paths.settingsFile());
    return persisted.ok && persisted.settings.enabled;
}

bool McpTagController::persistCurrent(QString *errorMessage)
{
    const McpPersistedSettings settings{m_enabled, m_allowDetails, m_allowSamples};
    QString writeError;
    const bool ok = m_settingsWriter
        ? m_settingsWriter(settings, &writeError)
        : writePersistedSettings(m_paths.settingsFile(), settings, &writeError);
    if (!ok) {
        if (writeError.isEmpty())
            writeError = QStringLiteral("MCP 配置写入失败");
        m_persistError = writeError;
        if (errorMessage)
            *errorMessage = writeError;
        return false;
    }
    m_persistError.clear();
    return true;
}

QString McpTagController::persistenceError() const
{
    return m_persistError;
}

bool McpTagController::retryPersist(QString *errorMessage)
{
    const bool ok = persistCurrent(errorMessage);
    if (ok)
        emit stateChanged();
    return ok;
}

bool McpTagController::startHost(QString *errorMessage)
{
    if (!m_database.isValid() || !m_database.isOpen()) {
        m_lastError = QStringLiteral("公共数据库尚未打开，无法启动 MCP");
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }
    const QString dataDirectory = m_paths.dataDirectory();
    if (dataDirectory.trimmed().isEmpty()) {
        m_lastError = QStringLiteral("无法确定 DarkEye 数据目录，无法启动 MCP");
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }
    if (m_host == nullptr) {
        m_host = std::make_unique<LocalMcpHost>();
        connect(m_host.get(), &LocalMcpHost::stateChanged, this,
                &McpTagController::stateChanged);
    }
    LocalMcpHostConfig config;
    config.dataDirectory = dataDirectory;
    config.databasePath = m_database.databaseName();
    for (const QString &tool : mcp::toolNames())
        config.allowedTools.insert(tool);
    config.dispatcher = [this](const QString &tool, const QJsonObject &arguments) {
        return dispatchTool(tool, arguments);
    };
    QString error;
    if (!m_host->start(config, &error)) {
        m_lastError = error.isEmpty() ? m_host->lastError() : error;
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }
    m_lastError.clear();
    return true;
}

bool McpTagController::setEnabled(bool enabled, QString *errorMessage)
{
    if (enabled) {
        if (m_enabled && m_host != nullptr && m_host->isListening())
            return persistCurrent(errorMessage);
        if (!startHost(errorMessage)) {
            m_enabled = false;
            emit stateChanged();
            return false;
        }
        m_enabled = true;
        const bool persisted = persistCurrent(errorMessage);
        emit stateChanged();
        return persisted;
    }
    const bool wasEnabled = m_enabled;
    if (m_host != nullptr)
        m_host->stop();
    m_enabled = false;
    m_lastError.clear();
    const bool persisted = persistCurrent(errorMessage);
    if (wasEnabled)
        emit stateChanged();
    return persisted;
}

void McpTagController::stop()
{
    if (m_host != nullptr)
        m_host->stop();
    const bool wasEnabled = m_enabled;
    m_enabled = false;
    if (wasEnabled)
        emit stateChanged();
}

bool McpTagController::rotateToken(QString *errorMessage)
{
    if (!m_enabled || m_host == nullptr || !m_host->isListening()) {
        m_lastError = QStringLiteral("MCP 本地服务未启用，无法轮换授权令牌");
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }
    m_host->stop();
    if (!startHost(errorMessage)) {
        m_enabled = false;
        QString persistError;
        persistCurrent(&persistError);
        emit stateChanged();
        return false;
    }
    m_enabled = true;
    emit stateChanged();
    return true;
}

bool McpTagController::setPermissions(bool allowDetails, bool allowSamples,
                                      QString *errorMessage)
{
    m_allowDetails = allowDetails;
    m_allowSamples = allowSamples;
    const bool persisted = persistCurrent(errorMessage);
    emit stateChanged();
    return persisted;
}

bool McpTagController::enabled() const noexcept
{
    return m_enabled;
}

bool McpTagController::isListening() const noexcept
{
    return m_host != nullptr && m_host->isListening();
}

bool McpTagController::allowDetails() const noexcept
{
    return m_allowDetails;
}

bool McpTagController::allowSamples() const noexcept
{
    return m_allowSamples;
}

QString McpTagController::endpointFilePath() const
{
    if (m_host != nullptr && !m_host->endpointFilePath().isEmpty())
        return m_host->endpointFilePath();
    const QString dataDirectory = m_paths.dataDirectory();
    return dataDirectory.isEmpty() ? QString()
                                   : QDir(dataDirectory).filePath(QStringLiteral("mcp/endpoint.json"));
}

QString McpTagController::databasePath() const
{
    const QString name = m_database.databaseName();
    if (name.isEmpty())
        return m_paths.publicDatabase();
    if (name == QStringLiteral(":memory:"))
        return name;
    return QFileInfo(name).absoluteFilePath();
}

QString McpTagController::dataDirectory() const
{
    return m_paths.dataDirectory();
}

QString McpTagController::instanceId() const
{
    return m_host != nullptr ? m_host->instanceId() : QString();
}

QString McpTagController::lastError() const
{
    return m_lastError;
}

QJsonObject McpTagController::clientConfiguration() const
{
    const QJsonObject server{
        {QStringLiteral("command"), helperExecutablePath()},
        {QStringLiteral("args"), QJsonArray{QStringLiteral("--endpoint-file"), endpointFilePath()}},
    };
    return QJsonObject{
        {QStringLiteral("mcpServers"), QJsonObject{{QStringLiteral("darkeye"), server}}},
    };
}

QString McpTagController::clientConfigurationText() const
{
    return QString::fromUtf8(
        QJsonDocument(clientConfiguration()).toJson(QJsonDocument::Indented));
}

LocalMcpToolResult McpTagController::dispatchTool(const QString &tool, const QJsonObject &arguments)
{
    if (!m_enabled || m_host == nullptr || !m_host->isListening()) {
        return LocalMcpToolResult::failure(QStringLiteral("MCP_DISABLED"),
                                           QStringLiteral("DarkEye MCP 本地服务未启用"));
    }
    if (!mcp::toolNames().contains(tool))
        return LocalMcpToolResult::failure(QStringLiteral("UNKNOWN_TOOL"),
                                           QStringLiteral("未知工具：%1").arg(tool));
    const QString validation = mcp::validateToolArguments(tool, arguments);
    if (!validation.isEmpty())
        return LocalMcpToolResult::failure(QStringLiteral("INVALID_PARAMS"), validation);
    if (tool == mcp::tagListTool)
        return handleTagList(arguments);
    if (tool == mcp::tagListRedirectsTool)
        return handleTagListRedirects(arguments);
    if (tool == mcp::tagGetContextTool)
        return handleTagGetContext(arguments);
    return LocalMcpToolResult::failure(QStringLiteral("UNKNOWN_TOOL"),
                                       QStringLiteral("未知工具：%1").arg(tool));
}

LocalMcpToolResult McpTagController::handleTagList(const QJsonObject &arguments)
{
    TagListQuery query;
    query.limit = arguments.contains(QStringLiteral("limit"))
        && !arguments.value(QStringLiteral("limit")).isUndefined()
        ? arguments.value(QStringLiteral("limit")).toInt(100) : 100;
    if (arguments.contains(QStringLiteral("cursor"))
        && arguments.value(QStringLiteral("cursor")).isString())
        query.cursor = arguments.value(QStringLiteral("cursor")).toString();
    if (arguments.contains(QStringLiteral("type_id"))) {
        query.hasTypeFilter = true;
        const QJsonValue typeIdValue = arguments.value(QStringLiteral("type_id"));
        if (!typeIdValue.isNull()) {
            qint64 typeId = 0;
            QString parseError;
            if (!mcp::parseIdString(typeIdValue, &typeId, &parseError))
                return LocalMcpToolResult::failure(QStringLiteral("INVALID_PARAMS"), parseError);
            query.typeId = typeId;
        }
    }
    const bool requestedDetails = arguments.value(QStringLiteral("include_details")).toBool(false);
    if (requestedDetails && !m_allowDetails) {
        return LocalMcpToolResult::failure(
            QStringLiteral("DETAILS_NOT_AUTHORIZED"),
            QStringLiteral("未在 DarkEye 设置中授权返回标签 detail，请在设置中开启权限后重试"));
    }
    query.includeDetails = requestedDetails;
    query.snapshotScope = m_host->snapshotScope();

    TagQueryRepository repository(m_database);
    TagQueryIssue issue;
    const TagListPage page = repository.listTags(query, &issue);
    if (issue.code != TagQueryError::None) {
        LocalMcpToolResult result;
        setIssueResult(&result, issue);
        return result;
    }

    QJsonArray tags;
    for (const auto &item : page.items) {
        QJsonObject object{
            {QStringLiteral("id"), QString::number(item.id)},
            {QStringLiteral("name"), item.name},
            {QStringLiteral("name_language"), nullableString(item.language)},
            {QStringLiteral("type_id"), nullableId(item.typeId)},
            {QStringLiteral("type_name"), nullableString(item.typeName)},
            {QStringLiteral("protected"), item.protectedTag},
            {QStringLiteral("usage_count"), item.usageCount},
            {QStringLiteral("active_count"), item.activeCount},
            {QStringLiteral("aliases"), aliasesJson(item.aliases)},
        };
        if (query.includeDetails)
            object.insert(QStringLiteral("detail"), nullableString(item.detail));
        tags.append(object);
    }
    QJsonObject result{
        {QStringLiteral("tags"), tags},
        {QStringLiteral("total"), page.total},
        {QStringLiteral("next_cursor"),
         page.nextCursor.has_value() ? QJsonValue(*page.nextCursor)
                                     : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("snapshot_token"), page.snapshotToken},
    };
    return LocalMcpToolResult::success(result);
}

LocalMcpToolResult McpTagController::handleTagListRedirects(const QJsonObject &arguments)
{
    TagListQuery query;
    query.limit = arguments.contains(QStringLiteral("limit"))
        && !arguments.value(QStringLiteral("limit")).isUndefined()
        ? arguments.value(QStringLiteral("limit")).toInt(100) : 100;
    if (arguments.contains(QStringLiteral("cursor"))
        && arguments.value(QStringLiteral("cursor")).isString())
        query.cursor = arguments.value(QStringLiteral("cursor")).toString();
    query.snapshotScope = m_host->snapshotScope();

    TagQueryRepository repository(m_database);
    TagQueryIssue issue;
    const TagRedirectPage page = repository.listRedirects(query, &issue);
    if (issue.code != TagQueryError::None) {
        LocalMcpToolResult result;
        setIssueResult(&result, issue);
        return result;
    }
    QJsonArray redirects;
    for (const auto &item : page.items) {
        redirects.append(QJsonObject{
            {QStringLiteral("id"), QString::number(item.id)},
            {QStringLiteral("name"), item.name},
            {QStringLiteral("name_language"), nullableString(item.language)},
            {QStringLiteral("target_id"), QString::number(item.targetId)},
            {QStringLiteral("anomaly"), nullableString(item.anomaly)},
        });
    }
    return LocalMcpToolResult::success(QJsonObject{
        {QStringLiteral("redirects"), redirects},
        {QStringLiteral("total"), page.total},
        {QStringLiteral("next_cursor"),
         page.nextCursor.has_value() ? QJsonValue(*page.nextCursor)
                                     : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("snapshot_token"), page.snapshotToken},
    });
}

LocalMcpToolResult McpTagController::handleTagGetContext(const QJsonObject &arguments)
{
    TagContextQuery query;
    const QJsonArray ids = arguments.value(QStringLiteral("tag_ids")).toArray();
    query.tagIds.reserve(ids.size());
    for (const QJsonValue &value : ids) {
        qint64 id = 0;
        QString parseError;
        if (!mcp::parseIdString(value, &id, &parseError))
            return LocalMcpToolResult::failure(QStringLiteral("INVALID_PARAMS"), parseError);
        query.tagIds.append(id);
    }
    const bool requestedDetails = arguments.value(QStringLiteral("include_details")).toBool(false);
    if (requestedDetails && !m_allowDetails) {
        return LocalMcpToolResult::failure(
            QStringLiteral("DETAILS_NOT_AUTHORIZED"),
            QStringLiteral("未在 DarkEye 设置中授权返回标签 detail，请在设置中开启权限后重试"));
    }
    query.includeDetails = requestedDetails;
    query.sampleLimit = arguments.contains(QStringLiteral("sample_limit"))
        ? arguments.value(QStringLiteral("sample_limit")).toInt(0) : 0;
    if (query.sampleLimit > 0 && !m_allowSamples) {
        return LocalMcpToolResult::failure(
            QStringLiteral("SAMPLES_NOT_AUTHORIZED"),
            QStringLiteral("未在 DarkEye 设置中授权返回作品样本，请在设置中开启权限后重试"));
    }
    query.snapshotScope = m_host->snapshotScope();

    TagQueryRepository repository(m_database);
    TagQueryIssue issue;
    const auto items = repository.getContext(query, &issue);
    if (!items.has_value() || issue.code != TagQueryError::None) {
        LocalMcpToolResult result;
        setIssueResult(&result, issue);
        if (issue.code == TagQueryError::None)
            result = LocalMcpToolResult::failure(QStringLiteral("SQL_ERROR"),
                                                 QStringLiteral("读取标签上下文失败"));
        return result;
    }

    QJsonArray tags;
    for (const auto &item : *items) {
        QJsonObject object{
            {QStringLiteral("id"), QString::number(item.id)},
            {QStringLiteral("name"), item.name},
            {QStringLiteral("name_language"), nullableString(item.language)},
            {QStringLiteral("type_id"), nullableId(item.typeId)},
            {QStringLiteral("type_name"), nullableString(item.typeName)},
            {QStringLiteral("protected"), item.protectedTag},
            {QStringLiteral("usage_count"), item.usageCount},
            {QStringLiteral("active_count"), item.activeCount},
            {QStringLiteral("aliases"), aliasesJson(item.aliases)},
        };
        if (query.includeDetails)
            object.insert(QStringLiteral("detail"), nullableString(item.detail));
        QJsonArray cooccurring;
        for (const auto &co : item.cooccurring) {
            cooccurring.append(QJsonObject{
                {QStringLiteral("id"), QString::number(co.id)},
                {QStringLiteral("name"), co.name},
                {QStringLiteral("type_id"), nullableId(co.typeId)},
                {QStringLiteral("type_name"), nullableString(co.typeName)},
                {QStringLiteral("count"), co.count},
                {QStringLiteral("protected"), co.protectedTag},
            });
        }
        object.insert(QStringLiteral("cooccurring_tags"), cooccurring);
        if (query.sampleLimit > 0) {
            QJsonArray samples;
            for (const auto &sample : item.samples) {
                samples.append(QJsonObject{
                    {QStringLiteral("work_id"), QString::number(sample.workId)},
                    {QStringLiteral("serial_number"), sample.serialNumber},
                    {QStringLiteral("title"), sample.title},
                    {QStringLiteral("release_date"), sample.releaseDate},
                });
            }
            object.insert(QStringLiteral("samples"), samples);
        }
        tags.append(object);
    }
    return LocalMcpToolResult::success(QJsonObject{{QStringLiteral("tags"), tags}});
}

} // namespace darkeye
