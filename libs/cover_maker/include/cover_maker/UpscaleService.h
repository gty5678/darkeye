#pragma once

#include <QElapsedTimer>
#include <QProcess>
#include <QUrl>

class QCoreApplication;
class QNetworkAccessManager;
class QNetworkReply;

namespace darkeye::cover_maker {

class UpscaleService final : public QObject
{
    Q_OBJECT

public:
    enum class ConnectionState { Unchecked, Unavailable, NotReady, Ready };

    static UpscaleService &instance();
    static QString executable();
    static void setExecutable(const QString &path);
    static bool autoStart();
    static void setAutoStart(bool enabled);

    void checkConnection();
    void start();
    void stop();

    ConnectionState connectionState() const { return m_connectionState; }
    QString connectionStatus() const { return m_connectionStatus; }
    QString processStatus() const { return m_processStatus; }
    bool managesProcess() const;

signals:
    void statusChanged();

private:
    explicit UpscaleService(QCoreApplication *parent);
    ~UpscaleService() override;
    void probe(const QUrl &endpoint);
    void launch(const QUrl &endpoint);
    void cancelProbe();

    QProcess m_process;
    QNetworkAccessManager *m_network;
    QNetworkReply *m_probe = nullptr;
    QUrl m_probeEndpoint;
    QElapsedTimer m_startupTime;
    ConnectionState m_connectionState = ConnectionState::Unchecked;
    QString m_connectionStatus;
    QString m_processStatus;
    bool m_startRequested = false;
    bool m_stopping = false;
};

}
