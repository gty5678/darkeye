#include "crawler/CollectorNavigationClient.h"
#include "crawler/ManagedCollector.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>

namespace darkeye
{
void CollectorNavigationClient::openActress(const QUrl &workApi, qint64 actressId, const QUrl &url)
{
    QUrl endpoint(collectorBridgeUrl(workApi));
    endpoint.setPath(endpoint.path() + QStringLiteral("/api/v1/navigate"));

    QNetworkRequest request(endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(5000);
    const QJsonObject body{
        {QStringLiteral("url"), url.toString(QUrl::FullyEncoded)},
        {QStringLiteral("target"), QStringLiteral("new_tab")},
        {QStringLiteral("context"), QJsonObject{{QStringLiteral("actress_id"), QString::number(actressId)}}},
    };
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    auto *reply = m_network->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const auto response = QJsonDocument::fromJson(reply->readAll()).object();
        const bool opened = reply->error() == QNetworkReply::NoError
            && response.value(QStringLiteral("count")).toInt() > 0;
        reply->deleteLater();
        if (!opened)
            emit navigationFailed();
    });
}
} // namespace darkeye
