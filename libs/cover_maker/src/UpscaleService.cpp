#include "cover_maker/UpscaleService.h"
#include "cover_maker/UpscaleClient.h"
#include "UpscaleRequest.h"
#include "UpscaleSettings.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace darkeye::cover_maker {
namespace {
const auto executableKey = QStringLiteral("coverMaker/srExecutable");
const auto autoStartKey = QStringLiteral("coverMaker/srAutoStart");

bool supportsLocalStart(const QUrl &endpoint)
{
    const auto host = endpoint.host().toLower();
    return endpoint.scheme() == QStringLiteral("http") && UpscaleClient::validEndpoint(endpoint)
        && (host == QStringLiteral("localhost") || host == QStringLiteral("127.0.0.0")
            || host == QStringLiteral("127.0.0.1")
            || host == QStringLiteral("::1"));
}
}

UpscaleService &UpscaleService::instance()
{
    static QPointer<UpscaleService> service;
    if (!service)
        service = new UpscaleService(QCoreApplication::instance());
    return *service;
}

UpscaleService::UpscaleService(QCoreApplication *parent)
    : QObject(parent), m_network(new QNetworkAccessManager(this)),
      m_connectionStatus(tr("尚未检测")), m_processStatus(tr("未启动"))
{
    m_process.setStandardOutputFile(QProcess::nullDevice());
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_process, &QProcess::started, this, [this] {
        m_startupTime.start();
        m_processStatus = tr("运行中（PID %1）").arg(m_process.processId());
        checkConnection();
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (m_stopping || error == QProcess::Crashed)
            return;
        m_processStatus = tr("进程错误：%1").arg(m_process.errorString());
        emit statusChanged();
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_startupTime.invalidate();
        m_processStatus = m_stopping ? tr("已停止")
            : status == QProcess::CrashExit ? tr("进程异常退出") : tr("进程已退出（退出码 %1）").arg(code);
        if (!m_stopping)
            checkConnection();
    });
    connect(parent, &QCoreApplication::aboutToQuit, this, [this] {
        disconnect(&m_process, nullptr, this, nullptr);
        stop();
    });
}

UpscaleService::~UpscaleService()
{
    disconnect(&m_process, nullptr, this, nullptr);
    stop();
}

QString UpscaleService::executable() { return upscaleSettings().value(executableKey).toString(); }
void UpscaleService::setExecutable(const QString &path) { upscaleSettings().setValue(executableKey, path); }
bool UpscaleService::autoStart() { return upscaleSettings().value(autoStartKey, false).toBool(); }
void UpscaleService::setAutoStart(bool enabled) { upscaleSettings().setValue(autoStartKey, enabled); }

bool UpscaleService::managesProcess() const
{
    return m_startRequested || m_process.state() != QProcess::NotRunning;
}

void UpscaleService::checkConnection()
{
    const QUrl endpoint(UpscaleClient::configuredUrl());
    if (m_probe && endpoint == m_probeEndpoint) {
        emit statusChanged();
        return;
    }
    if (m_startRequested && m_probe) {
        m_startRequested = false;
        m_processStatus = tr("服务地址已变更，请重新启动");
    }
    cancelProbe();
    probe(endpoint);
}

void UpscaleService::probe(const QUrl &endpoint)
{
    if (!UpscaleClient::validEndpoint(endpoint)) {
        m_connectionState = ConnectionState::Unavailable;
        m_connectionStatus = tr("服务地址无效");
        emit statusChanged();
        return;
    }

    QUrl health = endpoint;
    const auto path = endpoint.path();
    const QString suffix = QStringLiteral("/v1/upscale");
    health.setPath(path.endsWith(suffix)
        ? path.chopped(suffix.size()) + QStringLiteral("/health") : QStringLiteral("/health"));
    health.setQuery(QString{});
    auto *reply = m_network->get(upscaleRequest(health, 3000));
    reply->setReadBufferSize(8193);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 8192)
            reply->abort();
    });
    m_probe = reply;
    m_probeEndpoint = endpoint;
    m_connectionStatus = tr("正在检测…");
    emit statusChanged();

    QTimer::singleShot(3500, reply, [reply] {
        if (!reply->isFinished())
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, endpoint] {
        m_probe = nullptr;
        reply->deleteLater();
        if (endpoint != QUrl(UpscaleClient::configuredUrl())) {
            if (m_startRequested) {
                m_startRequested = false;
                m_processStatus = tr("服务地址已变更，请重新启动");
            }
            checkConnection();
            return;
        }

        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto error = reply->error();
        const auto status = error == QNetworkReply::NoError
            ? QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("status")).toString()
            : QString{};
        const bool ok = error == QNetworkReply::NoError && httpStatus == 200;
        const bool ready = ok && status == QStringLiteral("ready");
        const bool notReady = ok && status == QStringLiteral("not_ready");

        m_connectionState = ready ? ConnectionState::Ready
            : notReady ? ConnectionState::NotReady : ConnectionState::Unavailable;
        if (ready)
            m_connectionStatus = tr("已连接 · 服务就绪");
        else if (notReady)
            m_connectionStatus = tr("已连接 · 引擎或模型未就绪");
        else if (httpStatus != 0)
            m_connectionStatus = tr("健康检查响应异常（HTTP %1）").arg(httpStatus);
        else
            m_connectionStatus = tr("无法连接：%1").arg(reply->errorString());

        if (m_startRequested) {
            m_startRequested = false;
            if (error == QNetworkReply::ConnectionRefusedError) {
                launch(endpoint);
            } else {
                m_processStatus = ready || notReady ? tr("使用已运行的服务") : tr("未启动 · 请检查服务地址");
            }
        } else if (m_startupTime.isValid()) {
            if (!ready && !notReady && m_startupTime.elapsed() < 20000) {
                QTimer::singleShot(1000, this, [this] {
                    if (m_startupTime.isValid())
                        checkConnection();
                });
            } else {
                m_startupTime.invalidate();
            }
        }
        emit statusChanged();
    });
}

void UpscaleService::start()
{
    if (managesProcess())
        return;
    if (!supportsLocalStart(QUrl(UpscaleClient::configuredUrl()))) {
        m_processStatus = tr("本地启动需要本机 HTTP 服务地址");
        emit statusChanged();
        return;
    }
    if (m_probe && QUrl(UpscaleClient::configuredUrl()) != m_probeEndpoint)
        cancelProbe();
    m_startRequested = true;
    m_processStatus = tr("正在检查已有服务…");
    checkConnection();
}

void UpscaleService::launch(const QUrl &endpoint)
{
    const QFileInfo file(executable());
    if (!file.isAbsolute() || !file.isFile() || !file.isExecutable()) {
        m_processStatus = tr("请选择有效的 SRkit 可执行文件");
        return;
    }

    m_processStatus = tr("正在启动…");
    m_process.setWorkingDirectory(file.absolutePath());
#ifdef Q_OS_WIN
    m_process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
#endif
    m_process.start(file.absoluteFilePath(),
                    {QStringLiteral("--host"), endpoint.host(), QStringLiteral("--port"),
                     QString::number(endpoint.port(80))});
}

void UpscaleService::stop()
{
    m_startRequested = false;
    m_startupTime.invalidate();
    cancelProbe();
    m_stopping = true;
    if (m_process.state() == QProcess::Starting)
        m_process.waitForStarted(1000);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.terminate();
        if (!m_process.waitForFinished(1000)) {
            m_process.kill();
            m_process.waitForFinished(1000);
        }
    }
    cancelProbe();
    m_processStatus = tr("已停止");
    m_connectionState = ConnectionState::Unchecked;
    m_connectionStatus = tr("尚未检测");
    m_stopping = false;
    emit statusChanged();
}

void UpscaleService::cancelProbe()
{
    if (!m_probe)
        return;
    disconnect(m_probe, nullptr, this, nullptr);
    m_probe->abort();
    m_probe->deleteLater();
    m_probe = nullptr;
}

}
