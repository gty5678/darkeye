#include "cover_maker/UpscaleClient.h"
#include "UpscaleRequest.h"
#include "UpscaleSettings.h"
#include <QBuffer>
#include <QHostAddress>
#include <QHttpMultiPart>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QFile>
#include <QUrlQuery>
#include <algorithm>
#include <optional>

namespace darkeye::cover_maker {
namespace {
constexpr qsizetype maxResponse = 256 * 1024 * 1024;
constexpr int defaultResponseTimeoutSeconds = 120;
const auto urlSetting = QStringLiteral("coverMaker/srUrl");
const auto responseTimeoutSetting = QStringLiteral("coverMaker/srResponseTimeoutSeconds");
std::optional<QString> sessionUrl;
}

QString UpscaleClient::configuredUrl()
{
    return sessionUrl ? *sessionUrl
        : qEnvironmentVariable("DARKEYE_SR_URL", upscaleSettings().value(
            urlSetting, QStringLiteral("http://127.0.0.1:8443/v1/upscale")).toString());
}

void UpscaleClient::setConfiguredUrl(const QString &url)
{
    sessionUrl = url;
    upscaleSettings().setValue(urlSetting, url);
}

int UpscaleClient::responseTimeoutSeconds()
{
    const int seconds = upscaleSettings().value(responseTimeoutSetting).toInt();
    return seconds >= minResponseTimeoutSeconds && seconds <= maxResponseTimeoutSeconds
        ? seconds : defaultResponseTimeoutSeconds;
}

void UpscaleClient::setResponseTimeoutSeconds(int seconds)
{
    upscaleSettings().setValue(responseTimeoutSetting,
                               std::clamp(seconds, minResponseTimeoutSeconds, maxResponseTimeoutSeconds));
}

QNetworkRequest upscaleRequest(const QUrl &url, int timeout)
{
    QNetworkRequest request(url);
    request.setTransferTimeout(timeout);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    const QString caPath = qEnvironmentVariable("DARKEYE_SR_CA_FILE");
    if (!caPath.isEmpty()) {
        auto ssl = request.sslConfiguration();
        auto certs = ssl.caCertificates();
        certs.append(QSslCertificate::fromPath(caPath));
        ssl.setCaCertificates(certs);
        request.setSslConfiguration(ssl);
    }
    return request;
}

UpscaleClient::UpscaleClient(QObject *parent) : QObject(parent), m_network(new QNetworkAccessManager(this)) {}

UpscaleClient::~UpscaleClient()
{
    if (m_reply) {
        // Aborting can emit finished synchronously while the editor is being destroyed.
        disconnect(m_reply, nullptr, this, nullptr);
        m_reply->abort();
    }
}

bool UpscaleClient::validEndpoint(const QUrl &url)
{
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasFragment())
        return false;
    if (url.scheme() == QStringLiteral("https"))
        return true;
    if (url.scheme() != QStringLiteral("http"))
        return false;

    const QHostAddress address(url.host());
    return url.host().compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0
        || address.isLoopback() || address.isPrivateUse() || address.isLinkLocal()
        || address.isUniqueLocalUnicast();
}
void UpscaleClient::startConfigured(const QImage &image, Scale scale)
{
    start(QUrl(configuredUrl()), image, scale);
}

void UpscaleClient::start(const QUrl &url, const QImage &image, Scale scale)
{
    if(busy())return;
    if(!validEndpoint(url)){emit failed(QStringLiteral("请输入 HTTPS 地址，或使用本机地址、局域网 IP 的 HTTP 地址。"));return;}
    const int factor = static_cast<int>(scale);
    if(image.isNull() || image.width()>8192/factor || image.height()>8192/factor) {
        emit failed(QStringLiteral("图片为空或增强后尺寸超过 8192 像素。"));return;
    }
    QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);
    if(!image.save(&buffer,"PNG")){emit failed(QStringLiteral("无法编码图片。"));return;}
    if(png.size()>20*1024*1024){emit failed(QStringLiteral("上传图片超过 20 MB。"));return;}
    auto *multipart=new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart file;file.setHeader(QNetworkRequest::ContentDispositionHeader,QStringLiteral("form-data; name=\"image\"; filename=\"image.png\""));
    file.setHeader(QNetworkRequest::ContentTypeHeader,QStringLiteral("image/png"));file.setBody(png);multipart->append(file);
    QUrl requestUrl = url;
    QUrlQuery query(url);
    if (scale != Scale::X2 || query.hasQueryItem(QStringLiteral("scale"))) {
        query.removeAllQueryItems(QStringLiteral("scale"));
        query.addQueryItem(QStringLiteral("scale"), QString::number(factor));
        requestUrl.setQuery(query);
    }
    const auto request = upscaleRequest(requestUrl, responseTimeoutSeconds() * 1000);
    m_data.clear();m_cancelled=false;m_tooLarge=false;m_expected=image.size()*factor;
    auto *reply=m_network->post(request,multipart);multipart->setParent(reply);m_reply=reply;
    connect(reply,&QNetworkReply::readyRead,this,[this,reply]{
        m_data.append(reply->readAll());if(m_data.size()>maxResponse){m_tooLarge=true;reply->abort();}
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply]{
        if(reply->isOpen())m_data.append(reply->readAll());const auto data=std::move(m_data);const auto expected=m_expected;
        const bool cancelled=m_cancelled,tooLarge=m_tooLarge || data.size()>maxResponse;
        const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto error=reply->error();const QString errorString=reply->errorString();
        reply->deleteLater();m_reply=nullptr;emit busyChanged(false);
        if(cancelled)return;
        if(tooLarge){emit failed(QStringLiteral("超分返回数据超过限制。"));return;}
        if (status == 504) {
            emit failed(QStringLiteral("超分服务处理超时，请缩小图片后重试。"));
            return;
        }
        if (error == QNetworkReply::TimeoutError || error == QNetworkReply::OperationCanceledError) {
            emit failed(QStringLiteral("等待超分服务响应超时，可在超分设置中延长返回超时后重试。"));
            return;
        }
        if(error!=QNetworkReply::NoError || status!=200) {
            const auto object=QJsonDocument::fromJson(data).object();const QString message=object.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
            emit failed(message.isEmpty()?QStringLiteral("超分请求失败（HTTP %1）：%2").arg(status).arg(errorString):message);return;
        }
        QBuffer input;input.setData(data);input.open(QIODevice::ReadOnly);QImageReader reader(&input,"PNG");
        if(reader.size()!=expected || qint64(expected.width())*expected.height()>64000000) {
            emit failed(QStringLiteral("服务返回的图片尺寸不符合请求。"));return;
        }
        const QImage result=reader.read();if(result.isNull())emit failed(QStringLiteral("服务返回的 PNG 无法读取。"));else emit completed(result);
    });
    emit busyChanged(true);
}
void UpscaleClient::cancel() {if(m_reply){m_cancelled=true;m_reply->abort();}}
}
