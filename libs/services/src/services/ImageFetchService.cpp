#include "services/ImageFetchService.h"

#include "database/repositories/ReferenceRepository.h"
#include "domain/SerialNumber.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSize>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace darkeye
{

namespace
{

constexpr qsizetype maximumResponseBytes = 64 * 1024 * 1024;
constexpr int maximumSmallFanzaCoverWidth = 800;
constexpr int minimumLargeCoverEdge = 2000;

bool writeJpeg(QImage image, const QString &destinationPath, QString *errorMessage)
{
    if (image.hasAlphaChannel())
    {
        QImage flattened(image.size(), QImage::Format_RGB32);
        flattened.fill(Qt::white);
        QPainter painter(&flattened);
        painter.drawImage(0, 0, image);
        image = flattened;
    }
    if (!QDir().mkpath(QFileInfo(destinationPath).absolutePath()))
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("无法创建图片目录");
        return false;
    }
    QSaveFile output(destinationPath);
    if (!output.open(QIODevice::WriteOnly) || !image.save(&output, "JPEG", 92) || !output.commit())
    {
        if (errorMessage != nullptr)
            *errorMessage = output.errorString().isEmpty() ? QStringLiteral("图片写入失败")
                                                           : output.errorString();
        return false;
    }
    return true;
}

bool matchesDomain(const QUrl &url, const QString &domain)
{
    const QString host = url.host();
    return host == domain || host.endsWith(QLatin1Char('.') + domain);
}

bool isDuga(const QUrl &url)
{
    return matchesDomain(url, QStringLiteral("duga.jp"));
}

bool isFanza(const QUrl &url)
{
    return matchesDomain(url, QStringLiteral("dmm.co.jp"))
        || matchesDomain(url, QStringLiteral("dmm.com"))
        || matchesDomain(url, QStringLiteral("fanza.com"));
}

bool isMgs(const QUrl &url)
{
    return matchesDomain(url, QStringLiteral("mgstage.com"));
}

bool isPrestigeCandidate(const QUrl &url)
{
    return isDuga(url) || isMgs(url);
}

bool isStandardCover(QSize size)
{
    constexpr double standardRatio = 2184.0 / 1468.0;
    constexpr double tolerance = 0.02;
    const double ratio = static_cast<double>(size.width()) / size.height();
    return std::abs(ratio / standardRatio - 1.0) <= tolerance;
}

qint64 pixelCount(QSize size)
{
    return static_cast<qint64>(size.width()) * size.height();
}

} // namespace

class ImageFetchService::Private final : public QObject
{
public:
    using Response = std::function<void(QJsonObject, QString, bool)>;

    struct Pending final
    {
        QPointer<QNetworkReply> reply;
        QPointer<QTimer> timer;
        QByteArray response;
        Response result;
        bool tooLarge = false;
        bool timedOut = false;
        bool cancelled = false;
    };

    struct CoverDownload final
    {
        QStringList urls;
        QString destination;
        CoverSelection selection;
        QList<std::pair<QUrl, QSize>> ranked;
        QList<QUrl> smallFanza;
        QString error;
        qsizetype next = 0;
    };

    explicit Private(ImageFetchService *owner, QUrl endpoint)
        : QObject(owner), owner(owner), endpoint(std::move(endpoint)), network(this)
    {
    }

    void finish(quint64 requestId)
    {
        if (!pending.contains(requestId))
            return;
        Pending state = pending.take(requestId);
        if (state.timer != nullptr)
            state.timer->stop();
        QNetworkReply *reply = state.reply;
        if (reply != nullptr)
        {
            state.response += reply->readAll();
            if (state.response.size() > maximumResponseBytes)
                state.tooLarge = true;
        }
        QString errorMessage;
        QJsonObject object;
        if (state.cancelled)
            errorMessage = QStringLiteral("图片下载已取消");
        else if (state.timedOut)
            errorMessage = QStringLiteral("图片下载超时");
        else if (state.tooLarge)
            errorMessage = QStringLiteral("图片服务响应超过 64 MiB 限制");
        else if (reply == nullptr)
            errorMessage = QStringLiteral("图片下载连接已失效");
        else if (reply->error() != QNetworkReply::NoError)
        {
            const QJsonDocument errorDocument = QJsonDocument::fromJson(state.response);
            const QJsonValue detail = errorDocument.object().value(QStringLiteral("detail"));
            if (detail.isString())
                errorMessage = detail.toString();
            else if (!detail.isUndefined() && !detail.isNull())
            {
                const QJsonDocument detailDocument = detail.isArray()
                                                         ? QJsonDocument(detail.toArray())
                                                         : QJsonDocument(detail.toObject());
                errorMessage = QString::fromUtf8(detailDocument.toJson(QJsonDocument::Compact));
            }
            if (errorMessage.isEmpty())
                errorMessage = reply->errorString();
        }
        else
        {
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(state.response, &parseError);
            if (parseError.error != QJsonParseError::NoError || !document.isObject())
                errorMessage = QStringLiteral("图片服务返回的 JSON 无效");
            else
            {
                object = document.object();
                if (!object.value(QStringLiteral("success")).toBool())
                    errorMessage = object.value(QStringLiteral("message"))
                                       .toString(object.value(QStringLiteral("detail"))
                                                     .toString(QStringLiteral("下载失败")));
            }
        }
        if (reply != nullptr)
            reply->deleteLater();
        state.result(std::move(object), std::move(errorMessage), state.cancelled);
    }

    void finishCover(quint64 requestId, const CoverDownload &cover, QImage image, QString error)
    {
        const bool succeeded = !image.isNull() && writeJpeg(std::move(image), cover.destination, &error);
        emit owner->requestFinished(requestId, succeeded, cover.destination, error);
    }

    void requestImage(quint64 requestId, const QUrl &sourceUrl, QUrl api, Response result);

    static QString coverSizeError(CoverSelection selection, const QUrl &url, QSize size)
    {
        const bool checkFanza = selection == CoverSelection::Sod && isFanza(url)
            && size.width() > maximumSmallFanzaCoverWidth;
        const bool checkLargeCover = selection == CoverSelection::FirstAvailable
            && std::max(size.width(), size.height()) >= minimumLargeCoverEdge;
        if ((checkFanza || checkLargeCover) && !isStandardCover(size))
            return checkFanza ? QStringLiteral("FANZA 封面比例不符合 SOD 封面标准")
                              : QStringLiteral("大图比例不符合封面标准");
        return {};
    }

    void downloadCandidate(quint64 requestId, const std::shared_ptr<CoverDownload> &cover,
                           const QUrl &url)
    {
        owner->fetchImage(requestId, url, [this, requestId, cover, url](QImage image, QString error,
                                                                       bool cancelled)
        {
            if (cancelled)
            {
                finishCover(requestId, *cover, {}, std::move(error));
                return;
            }
            if (!image.isNull())
            {
                error = coverSizeError(cover->selection, url, image.size());
                if (error.isEmpty())
                {
                    finishCover(requestId, *cover, std::move(image), {});
                    return;
                }
            }
            cover->error = std::move(error);
            fetchNextCover(requestId, cover);
        }, false);
    }

    void fetchNextCover(quint64 requestId, const std::shared_ptr<CoverDownload> &cover)
    {
        const bool exhausted = cover->next == cover->urls.size();
        const QUrl url = exhausted ? QUrl() : QUrl(cover->urls.at(cover->next));
        const bool checkFanza = cover->selection == CoverSelection::Sod && isFanza(url);
        const bool compare = cover->selection == CoverSelection::Prestige && isPrestigeCandidate(url);

        if (!compare && !cover->ranked.isEmpty())
        {
            // Keep the source order when two candidates have the same pixel count.
            const auto best = std::max_element(cover->ranked.begin(), cover->ranked.end(),
                [](const auto &left, const auto &right) {
                    return pixelCount(left.second) < pixelCount(right.second);
                });
            const QUrl candidate = best->first;
            cover->ranked.erase(best);
            downloadCandidate(requestId, cover, candidate);
            return;
        }
        if (!cover->smallFanza.isEmpty() && !checkFanza && !isDuga(url) && !isMgs(url))
        {
            const QUrl candidate = cover->smallFanza.takeFirst();
            downloadCandidate(requestId, cover, candidate);
            return;
        }
        if (exhausted)
        {
            finishCover(requestId, *cover, {}, cover->error);
            return;
        }

        ++cover->next;
        QUrl dimensionsEndpoint = endpoint;
        QString path = dimensionsEndpoint.path();
        if (path.endsWith(QLatin1Char('/')))
            path.chop(1);
        dimensionsEndpoint.setPath(path + QStringLiteral("-dimensions"));
        requestImage(requestId, url, dimensionsEndpoint,
            [this, requestId, cover, url, checkFanza, compare](QJsonObject object, QString error,
                                                              bool cancelled)
        {
            if (cancelled)
            {
                finishCover(requestId, *cover, {}, std::move(error));
                return;
            }
            const QSize size(object.value(QStringLiteral("width")).toInt(),
                             object.value(QStringLiteral("height")).toInt());
            if (error.isEmpty())
                error = size.isEmpty() ? QStringLiteral("图片服务未返回有效宽高")
                                       : coverSizeError(cover->selection, url, size);
            if (!error.isEmpty())
                cover->error = std::move(error);
            else if (checkFanza && size.width() <= maximumSmallFanzaCoverWidth)
                cover->smallFanza.append(url);
            else if (compare)
                cover->ranked.append({url, size});
            else
            {
                downloadCandidate(requestId, cover, url);
                return;
            }
            fetchNextCover(requestId, cover);
        });
    }

    ImageFetchService *owner;
    QUrl endpoint;
    QNetworkAccessManager network;
    QHash<quint64, Pending> pending;
    quint64 nextRequestId = 1;
    int timeoutMilliseconds = 50'000;
};

ImageFetchService::ImageFetchService(QUrl endpoint, QObject *parent)
    : QObject(parent), d(new Private(this, std::move(endpoint)))
{
}

quint64 ImageFetchService::fetchToJpeg(const QUrl &sourceUrl, const QString &destinationPath)
{
    const quint64 requestId = d->nextRequestId++;
    fetchImage(requestId, sourceUrl,
               [this, requestId, destination = QDir::cleanPath(destinationPath)](QImage image, QString error, bool)
    {
        const bool succeeded = !image.isNull() && writeJpeg(std::move(image), destination, &error);
        emit requestFinished(requestId, succeeded, destination, error);
    }, true);
    return requestId;
}

ImageFetchService::CoverSelection ImageFetchService::coverSelection(
    const QSqlDatabase &database, const QString &serialNumber)
{
    static const QRegularExpression prefixPattern(QStringLiteral(R"(^([A-Z]+)-?\d)"));
    const QString prefix = prefixPattern.match(serial::normalizeNumber(serialNumber).toUpper()).captured(1);
    if (prefix.isEmpty())
        return CoverSelection::FirstAvailable;

    for (const MakerPrefixRecord &record : ReferenceRepository(database).listMakerPrefixes())
    {
        if (record.prefix.compare(prefix, Qt::CaseInsensitive) != 0)
            continue;
        const QString maker = record.makerName.trimmed().toLower();
        if (maker == QStringLiteral("sod create"))
            return CoverSelection::Sod;
        if (maker == QStringLiteral("prestige"))
            return CoverSelection::Prestige;
    }
    return CoverSelection::FirstAvailable;
}

quint64 ImageFetchService::fetchCoverToJpeg(QStringList urls, const QString &destinationPath,
                                           CoverSelection selection)
{
    if (selection == CoverSelection::Sod)
    {
        const auto afterFanza = std::stable_partition(urls.begin(), urls.end(), [](const QString &url)
        {
            return isFanza(QUrl(url));
        });
        const auto afterDuga = std::stable_partition(afterFanza, urls.end(), [](const QString &url)
        {
            return isDuga(QUrl(url));
        });
        std::stable_partition(afterDuga, urls.end(), [](const QString &url) { return isMgs(QUrl(url)); });
    }
    else if (selection == CoverSelection::Prestige)
        std::stable_partition(urls.begin(), urls.end(), [](const QString &url) { return isPrestigeCandidate(QUrl(url)); });

    const quint64 requestId = d->nextRequestId++;
    auto cover = std::make_shared<Private::CoverDownload>();
    cover->urls = std::move(urls);
    cover->destination = QDir::cleanPath(destinationPath);
    cover->selection = selection;
    if (cover->urls.isEmpty())
    {
        QTimer::singleShot(0, this, [this, requestId, cover] { d->fetchNextCover(requestId, cover); });
        return requestId;
    }
    d->fetchNextCover(requestId, cover);
    emit requestStarted(requestId);
    return requestId;
}

void ImageFetchService::fetchImage(quint64 requestId, const QUrl &sourceUrl, ImageResult result,
                                   bool notifyStarted)
{
    d->requestImage(requestId, sourceUrl, d->endpoint,
        [result = std::move(result)](QJsonObject object, QString error, bool cancelled)
    {
        QImage image;
        if (error.isEmpty())
        {
            const QByteArray encoded =
                object.value(QStringLiteral("image")).toString().trimmed().toLatin1();
            const QByteArray raw = QByteArray::fromBase64(encoded, QByteArray::AbortOnBase64DecodingErrors);
            if (encoded.isEmpty())
                error = QStringLiteral("无图片数据");
            else if (raw.isEmpty())
                error = QStringLiteral("图片 Base64 解码失败");
            else if (!image.loadFromData(raw))
                error = QStringLiteral("下载内容不是可读取的图片");
        }
        result(std::move(image), std::move(error), cancelled);
    });
    if (notifyStarted && d->pending.contains(requestId))
        emit requestStarted(requestId);
}

void ImageFetchService::Private::requestImage(quint64 requestId, const QUrl &sourceUrl, QUrl api,
                                               Response result)
{
    if (!sourceUrl.isValid() || (sourceUrl.scheme() != QStringLiteral("http") &&
                                 sourceUrl.scheme() != QStringLiteral("https")))
    {
        QTimer::singleShot(0, this,
                           [result = std::move(result)]()
                           {
                               result({}, QStringLiteral("网址需要以 http(s) 开头"), false);
                           });
        return;
    }
    if (!api.isValid() || (api.scheme() != QStringLiteral("http") &&
                                   api.scheme() != QStringLiteral("https")))
    {
        QTimer::singleShot(0, this,
                           [result = std::move(result)]()
                           {
                               result({}, QStringLiteral("图片服务地址无效"), false);
                           });
        return;
    }

    QNetworkRequest request(api);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QByteArray body =
        QJsonDocument(QJsonObject{{QStringLiteral("url"), sourceUrl.toString()}})
            .toJson(QJsonDocument::Compact);
    QNetworkReply *reply = network.post(request, body);
    auto *timer = new QTimer(reply);
    timer->setSingleShot(true);
    Pending state;
    state.reply = reply;
    state.timer = timer;
    state.result = std::move(result);
    pending.insert(requestId, state);
    connect(reply, &QIODevice::readyRead, this,
            [this, requestId]()
            {
                if (!pending.contains(requestId))
                    return;
                Pending &state = pending[requestId];
                if (state.reply == nullptr)
                    return;
                state.response += state.reply->readAll();
                if (state.response.size() > maximumResponseBytes)
                {
                    state.tooLarge = true;
                    state.reply->abort();
                }
            });
    connect(reply, &QNetworkReply::finished, this, [this, requestId]() { finish(requestId); });
    connect(timer, &QTimer::timeout, this,
            [this, requestId]()
            {
                if (!pending.contains(requestId))
                    return;
                pending[requestId].timedOut = true;
                if (pending[requestId].reply != nullptr)
                    pending[requestId].reply->abort();
            });
    timer->start(timeoutMilliseconds);
}

bool ImageFetchService::cancel(quint64 requestId)
{
    if (!d->pending.contains(requestId))
        return false;
    d->pending[requestId].cancelled = true;
    if (d->pending[requestId].reply != nullptr)
        d->pending[requestId].reply->abort();
    return true;
}

void ImageFetchService::cancelAll()
{
    const QList<quint64> requestIds = d->pending.keys();
    for (const quint64 requestId : requestIds)
        cancel(requestId);
}

void ImageFetchService::setTimeoutMilliseconds(int timeoutMilliseconds)
{
    d->timeoutMilliseconds = qMax(1, timeoutMilliseconds);
}

int ImageFetchService::timeoutMilliseconds() const noexcept
{
    return d->timeoutMilliseconds;
}

bool ImageFetchService::isBusy() const noexcept
{
    return !d->pending.isEmpty();
}

QString ImageFetchService::suggestedJpegFileName(const QUrl &sourceUrl)
{
    QString base = QFileInfo(sourceUrl.path(QUrl::FullyDecoded)).fileName();
    if (base.isEmpty() || base == QStringLiteral(".") || base == QStringLiteral(".."))
        return {};
    QString stem = QFileInfo(base).completeBaseName();
    for (const QChar character : QStringLiteral("\\/:*?\"<>|"))
        stem.replace(character, QChar('_'));
    for (int index = 0; index < stem.size(); ++index)
    {
        if (stem.at(index).unicode() < 0x20)
            stem[index] = QChar('_');
    }
    while (stem.endsWith(QChar(' ')) || stem.endsWith(QChar('.')))
        stem.chop(1);
    while (stem.startsWith(QChar(' ')))
        stem.remove(0, 1);
    return stem.isEmpty() ? QStringLiteral("fanart.jpg") : stem + QStringLiteral(".jpg");
}

} // namespace darkeye
