#pragma once
#include <QObject>
#include <QImage>
#include <QUrl>
class QNetworkAccessManager;
class QNetworkReply;
namespace darkeye::cover_maker {
class UpscaleClient final : public QObject {
    Q_OBJECT
public:
    enum class Scale { X2 = 2, X3 = 3 };

    explicit UpscaleClient(QObject *parent = nullptr);
    ~UpscaleClient() override;
    bool busy() const { return m_reply != nullptr; }
    void startConfigured(const QImage &image, Scale scale = Scale::X2);
    void start(const QUrl &url, const QImage &image, Scale scale = Scale::X2);
    void cancel();
    static bool validEndpoint(const QUrl &url);
    static QString configuredUrl();
    static void setConfiguredUrl(const QString &url);
    static constexpr int minResponseTimeoutSeconds = 1;
    static constexpr int maxResponseTimeoutSeconds = 3600;
    static int responseTimeoutSeconds();
    static void setResponseTimeoutSeconds(int seconds);
signals:
    void completed(const QImage &image);
    void failed(const QString &message);
    void busyChanged(bool busy);
private:
    QNetworkAccessManager *m_network;
    QNetworkReply *m_reply = nullptr;
    QByteArray m_data;
    bool m_cancelled = false;
    bool m_tooLarge = false;
    QSize m_expected;
};
}
