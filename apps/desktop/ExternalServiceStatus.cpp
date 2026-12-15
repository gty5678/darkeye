#include "ExternalServiceStatus.h"

#include "cover_maker/UpscaleService.h"
#include "crawler/ManagedCollector.h"
#include "services/external/LlmTranslationService.h"
#include "settings/Settings.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMainWindow>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <utility>

namespace darkeye
{
namespace
{

class ExternalServiceStatus final : public QObject
{
public:
    ExternalServiceStatus(QMainWindow &window, QString settingsFile)
        : QObject(&window), m_window(window), m_settingsFile(std::move(settingsFile)),
          m_upscale(cover_maker::UpscaleService::instance())
    {
        connect(&m_upscale, &cover_maker::UpscaleService::statusChanged,
                this, &ExternalServiceStatus::updateTitle);
        m_timer.setInterval(5000);
        m_timer.setTimerType(Qt::PreciseTimer);
        connect(&m_timer, &QTimer::timeout, this, &ExternalServiceStatus::refresh);
        updateTitle();
        QTimer::singleShot(0, this, &ExternalServiceStatus::refresh);
        m_timer.start();
    }

private:
    enum class Status { Checking, Available, Unavailable };

    static QString indicator(Status status)
    {
#ifdef Q_OS_WIN
        // The native Windows caption can render colored emoji as monochrome glyphs.
        return status == Status::Available ? QStringLiteral("✓")
            : status == Status::Unavailable ? QStringLiteral("×") : QStringLiteral("…");
#else
        return status == Status::Available ? QStringLiteral("🟢")
            : status == Status::Unavailable ? QStringLiteral("🔴") : QStringLiteral("⚪");
#endif
    }

    void updateTitle()
    {
        using State = cover_maker::UpscaleService::ConnectionState;
        const State upscale = m_upscale.connectionState();
        const Status upscaleStatus = upscale == State::Unchecked ? Status::Checking
            : upscale == State::Ready ? Status::Available : Status::Unavailable;
        const QString format = QCoreApplication::translate("Darkeye", "信息 %1  翻译 %2  超分 %3");
        const QString status = format.arg(indicator(m_collectorStatus),
            indicator(m_translationStatus), indicator(upscaleStatus));
        const QString title = m_versionTitle + QStringLiteral("   ") + status;
        if (m_window.windowTitle() != title)
            m_window.setWindowTitle(title);
    }

    void refresh()
    {
        probe(QNetworkRequest(collectorProbeUrl(settings::crawler(m_settingsFile).workApiBaseUrl)),
              m_collectorStatus, [](const QJsonObject &object) {
            return object.value(QStringLiteral("ok")).toBool()
                && object.value(QStringLiteral("extension_connected")).toBool();
        });
        probe(LlmTranslationService::apiRequest(settings::translation(m_settingsFile), QStringLiteral("/models")),
              m_translationStatus, [](const QJsonObject &object) {
            return object.value(QStringLiteral("data")).isArray();
        });
        m_upscale.checkConnection();
    }

    void probe(QNetworkRequest request, Status &status, bool (*validResponse)(const QJsonObject &))
    {
        const auto url = request.url();
        if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
            || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))) {
            status = Status::Unavailable;
            updateTitle();
            return;
        }

        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        auto *reply = m_network.get(request);
        constexpr qint64 maxBody = 1024 * 1024;
        reply->setReadBufferSize(maxBody + 1);
        connect(reply, &QNetworkReply::readyRead, reply, [reply] {
            if (reply->bytesAvailable() > maxBody)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, &status, validResponse] {
            const bool connected = reply->error() == QNetworkReply::NoError
                && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200
                && validResponse(QJsonDocument::fromJson(reply->readAll()).object());
            reply->deleteLater();
            status = connected ? Status::Available : Status::Unavailable;
            updateTitle();
        });
        QTimer::singleShot(3500, reply, [reply] {
            if (!reply->isFinished())
                reply->abort();
        });
    }

    QMainWindow &m_window;
    const QString m_settingsFile;
    const QString m_versionTitle = QStringLiteral("DarkEye V%1")
        .arg(QStringLiteral(DARKEYE_VERSION));
    cover_maker::UpscaleService &m_upscale;
    QNetworkAccessManager m_network;
    QTimer m_timer;
    Status m_collectorStatus = Status::Checking;
    Status m_translationStatus = Status::Checking;
};

} // namespace

void monitorExternalServices(QMainWindow &window, const QString &settingsFile)
{
    new ExternalServiceStatus(window, settingsFile);
}

} // namespace darkeye
