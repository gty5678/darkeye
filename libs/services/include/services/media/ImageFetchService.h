#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <functional>

class QImage;
class QSqlDatabase;

namespace darkeye
{

class ImageFetchService final : public QObject
{
    Q_OBJECT

public:
    enum class CoverSelection { FirstAvailable, Sod, Prestige };

    explicit ImageFetchService(
        QUrl endpoint = QUrl(QStringLiteral("http://127.0.0.1:56790/api/v1/image")),
        QObject *parent = nullptr);

    [[nodiscard]] quint64 fetchToJpeg(const QUrl &sourceUrl, const QString &destinationPath);
    [[nodiscard]] quint64 fetchCoverToJpeg(QStringList urls, const QString &destinationPath,
                                          CoverSelection selection);
    [[nodiscard]] static CoverSelection coverSelection(const QSqlDatabase &database,
                                                       const QString &serialNumber);
    bool cancel(quint64 requestId);
    void cancelAll();
    void setTimeoutMilliseconds(int timeoutMilliseconds);
    [[nodiscard]] int timeoutMilliseconds() const noexcept;
    [[nodiscard]] bool isBusy() const noexcept;

    [[nodiscard]] static QString suggestedJpegFileName(const QUrl &sourceUrl);

signals:
    void requestStarted(quint64 requestId);
    void requestFinished(quint64 requestId, bool succeeded, const QString &destinationPath,
                         const QString &errorMessage);

private:
    using ImageResult = std::function<void(QImage, QString, bool cancelled)>;
    void fetchImage(quint64 requestId, const QUrl &sourceUrl, ImageResult result, bool notifyStarted);
    class Private;
    Private *d = nullptr;
};

} // namespace darkeye
