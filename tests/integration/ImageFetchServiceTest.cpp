#include "QtTestEntry.h"

#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/ReferenceRepository.h"
#include "services/media/ImageFetchService.h"
#include "ui/components/FanartStripWidget.h"

#include <QBuffer>
#include <QDialog>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

namespace
{

const QString brokenWinner = QStringLiteral("https://image.mgstage.com/broken.jpg");

class FakeImageProxy final : public QObject
{
public:
    explicit FakeImageProxy(QByteArray responseBody, bool respond = true, int delayMs = 0)
        : m_responseBody(std::move(responseBody)), m_respond(respond), m_delayMs(delayMs)
    {
        connect(&m_server, &QTcpServer::newConnection, this,
                [this]
                {
                    QTcpSocket *socket = m_server.nextPendingConnection();
                    connect(
                        socket, &QTcpSocket::readyRead, this,
                        [this, socket]
                        {
                            m_request = socket->property("request").toByteArray() + socket->readAll();
                            socket->setProperty("request", m_request);
                            const qsizetype headerEnd = m_request.indexOf("\r\n\r\n");
                            if (headerEnd < 0)
                                return;
                            qsizetype contentLength = 0;
                            const QList<QByteArray> headers = m_request.left(headerEnd).split('\n');
                            for (QByteArray header : headers)
                            {
                                header = header.trimmed();
                                if (header.toLower().startsWith("content-length:"))
                                    contentLength = header.mid(sizeof("content-length:") - 1)
                                                        .trimmed()
                                                        .toLongLong();
                            }
                            if (m_request.size() - headerEnd - 4 < contentLength || !m_respond)
                                return;
                            const QString url = QJsonDocument::fromJson(requestBody()).object()
                                                    .value(QStringLiteral("url")).toString();
                            const QByteArray image = m_responses.value(url, m_responseBody);
                            const bool probe = requestLine().startsWith("POST /api/v1/image-dimensions ");
                            if (!probe)
                                m_downloads.append(url);
                            const QByteArray body = probe ? dimensionsResponse(url, image) : image;
                            const QByteArray response =
                                QByteArrayLiteral(
                                    "HTTP/1.1 200 OK\r\nContent-Type: "
                                    "application/json\r\nConnection: close\r\nContent-Length: ") +
                                QByteArray::number(body.size()) +
                                QByteArrayLiteral("\r\n\r\n") + body;
                            QTimer::singleShot(m_delayMs, socket, [socket, response] {
                                socket->write(response);
                                socket->disconnectFromHost();
                            });
                        });
                });
        const bool listening = m_server.listen(QHostAddress::LocalHost, 0);
        Q_ASSERT(listening);
    }

    [[nodiscard]] QUrl endpoint() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/api/v1/image").arg(m_server.serverPort()));
    }

    [[nodiscard]] QByteArray requestBody() const
    {
        const qsizetype separator = m_request.indexOf("\r\n\r\n");
        return separator < 0 ? QByteArray() : m_request.mid(separator + 4);
    }

    [[nodiscard]] QByteArray requestLine() const
    {
        return m_request.left(m_request.indexOf("\r\n"));
    }

    void respondTo(const QString &url, const QByteArray &body) { m_responses.insert(url, body); }
    void setDimensions(const QString &url, QSize size) { m_dimensions.insert(url, size); }
    const QStringList &downloads() const { return m_downloads; }

private:
    QByteArray dimensionsResponse(const QString &url, const QByteArray &image) const
    {
        QJsonObject object = QJsonDocument::fromJson(image).object();
        const QByteArray bytes = QByteArray::fromBase64(object.take(QStringLiteral("image")).toString().toLatin1());
        QBuffer buffer;
        buffer.setData(bytes);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        const QSize size = m_dimensions.value(url, reader.size());
        object.insert(QStringLiteral("success"), !size.isEmpty());
        if (!size.isEmpty())
        {
            object.insert(QStringLiteral("width"), size.width());
            object.insert(QStringLiteral("height"), size.height());
        }
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    }

    QTcpServer m_server;
    QByteArray m_responseBody;
    QByteArray m_request;
    QHash<QString, QByteArray> m_responses;
    QHash<QString, QSize> m_dimensions;
    QStringList m_downloads;
    bool m_respond = true;
    int m_delayMs = 0;
};

QByteArray pngPayload(QSize size = QSize(3, 2))
{
    QImage image(size, QImage::Format_ARGB32);
    image.fill(QColor(20, 80, 160, 120));
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

QByteArray proxyResponse(bool success, const QByteArray &image = {}, const QString &message = {})
{
    QJsonObject object{{QStringLiteral("success"), success}};
    if (!image.isEmpty())
        object.insert(QStringLiteral("image"), QString::fromLatin1(image.toBase64()));
    if (!message.isEmpty())
        object.insert(QStringLiteral("message"), message);
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

class ImageFetchServiceTest final : public QObject
{
    Q_OBJECT

private slots:
    void downloadsThroughProxyAsJpeg();
    void recognizesCoverMakerBySerialPrefix();
    void selectsCrawlerCover_data();
    void selectsCrawlerCover();
    void reportsProxyFailure();
    void preservesExistingFileForInvalidImage();
    void timesOutStalledRequest();
    void suggestsSafeJpegFileName();
    void updatesFanartEntryAfterDownload();
    void displayPreviewPublishesDownloadWithoutConfirmation();
    void changingEntriesAbandonsOldDownload();
    void previewNavigatesWhileDownloading();
};

void ImageFetchServiceTest::downloadsThroughProxyAsJpeg()
{
    FakeImageProxy proxy(proxyResponse(true, pngPayload()));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString destination = directory.filePath(QStringLiteral("sample.jpg"));
    darkeye::ImageFetchService service(proxy.endpoint());
    QSignalSpy finished(&service, &darkeye::ImageFetchService::requestFinished);

    const QUrl source(QStringLiteral("https://images.example.test/a%20b.png?size=large"));
    const quint64 requestId = service.fetchToJpeg(source, destination);
    QVERIFY(finished.wait(2000));
    QCOMPARE(finished.count(), 1);
    const QList<QVariant> arguments = finished.takeFirst();
    QCOMPARE(arguments.at(0).toULongLong(), requestId);
    QVERIFY(arguments.at(1).toBool());
    QCOMPARE(arguments.at(2).toString(), destination);
    QVERIFY(arguments.at(3).toString().isEmpty());
    QVERIFY(proxy.requestLine().startsWith("POST /api/v1/image HTTP/1.1"));
    const QJsonObject request = QJsonDocument::fromJson(proxy.requestBody()).object();
    QCOMPARE(request.value(QStringLiteral("url")).toString(), source.toString());
    QImage saved(destination);
    QVERIFY(!saved.isNull());
    QCOMPARE(saved.size(), QSize(3, 2));
    QCOMPARE(QFileInfo(destination).suffix().toLower(), QStringLiteral("jpg"));
}

void ImageFetchServiceTest::recognizesCoverMakerBySerialPrefix()
{
    using Service = darkeye::ImageFetchService;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public,
                                                            &error), qPrintable(error));
    darkeye::ReferenceRepository references(connection.database());
    const auto sod = references.create({.kind = darkeye::ReferenceKind::Maker,
                                        .japaneseName = QStringLiteral("SOD Create")}, &error);
    const auto prestige = references.create({.kind = darkeye::ReferenceKind::Maker,
                                             .japaneseName = QStringLiteral("prestige")}, &error);
    QVERIFY2(sod && prestige, qPrintable(error));
    QVERIFY(references.createMakerPrefix(QStringLiteral("STARS"), *sod));
    QVERIFY(references.createMakerPrefix(QStringLiteral("ABP"), *prestige));

    QCOMPARE(Service::coverSelection(connection.database(), QStringLiteral("stars-123")),
             Service::CoverSelection::Sod);
    QCOMPARE(Service::coverSelection(connection.database(), QStringLiteral("ABP123")),
             Service::CoverSelection::Prestige);
    QCOMPARE(Service::coverSelection(connection.database(), QStringLiteral("STARSX-123")),
             Service::CoverSelection::FirstAvailable);
}

void ImageFetchServiceTest::selectsCrawlerCover_data()
{
    using Selection = darkeye::ImageFetchService::CoverSelection;
    QTest::addColumn<int>("selection");
    QTest::addColumn<QStringList>("urls");
    QTest::addColumn<QSize>("expectedSize");

    const QString oddFanza = QStringLiteral("https://awsimgsrc.dmm.co.jp/nonstandard.jpg");
    const QString normalFanza = QStringLiteral("https://awsimgsrc.dmm.co.jp/standard.jpg");
    const QString smallFanza = QStringLiteral("https://awsimgsrc.dmm.co.jp/small.jpg");
    const QString duga = QStringLiteral("https://pic.duga.jp/cover.jpg");
    const QString badDuga = QStringLiteral("https://pic.duga.jp/unavailable.jpg");
    const QString mgs = QStringLiteral("https://image.mgstage.com/cover.jpg");
    const QString badMgs = QStringLiteral("https://image.mgstage.com/unavailable.jpg");
    const QString other = QStringLiteral("https://example.test/cover.jpg");
    const QString largePortrait = QStringLiteral("https://example.test/portrait.jpg");
    const QString smallNonstandard = QStringLiteral("https://example.test/small.jpg");
    QTest::newRow("SOD prefers a standard FANZA large cover") << int(Selection::Sod)
        << QStringList{duga, smallFanza, normalFanza} << QSize(2184, 1480);
    QTest::newRow("SOD prefers DUGA to a small or nonstandard FANZA cover") << int(Selection::Sod)
        << QStringList{smallFanza, oddFanza, mgs, duga} << QSize(1400, 940);
    QTest::newRow("SOD uses MGS when DUGA is missing") << int(Selection::Sod)
        << QStringList{smallFanza, oddFanza, mgs} << QSize(1300, 1100);
    QTest::newRow("SOD uses MGS when DUGA fails") << int(Selection::Sod)
        << QStringList{smallFanza, badDuga, mgs} << QSize(1300, 1100);
    QTest::newRow("SOD uses a small FANZA cover with no DUGA or MGS candidate") << int(Selection::Sod)
        << QStringList{oddFanza, smallFanza} << QSize(800, 540);
    QTest::newRow("SOD uses a small FANZA cover if DUGA and MGS fail") << int(Selection::Sod)
        << QStringList{other, smallFanza, badDuga, badMgs} << QSize(800, 540);
    QTest::newRow("SOD skips nonstandard FANZA and allows a small ratio difference")
        << int(Selection::Sod) << QStringList{oddFanza, normalFanza} << QSize(2184, 1480);
    QTest::newRow("SOD rejects a lone nonstandard cover") << int(Selection::Sod)
        << QStringList{oddFanza} << QSize();
    QTest::newRow("Prestige chooses larger MGS by pixel area") << int(Selection::Prestige)
        << QStringList{other, duga, mgs} << QSize(1300, 1100);
    QTest::newRow("Prestige retries the runner-up if the largest download fails")
        << int(Selection::Prestige) << QStringList{brokenWinner, duga, mgs} << QSize(1300, 1100);
    QTest::newRow("Prestige uses DUGA if MGS fails") << int(Selection::Prestige)
        << QStringList{badMgs, duga} << QSize(1400, 940);
    QTest::newRow("other makers skip a nonstandard large cover and use a smaller one")
        << int(Selection::FirstAvailable) << QStringList{oddFanza, smallNonstandard} << QSize(1999, 1541);
    QTest::newRow("other makers check the long edge at 2000 pixels")
        << int(Selection::FirstAvailable) << QStringList{largePortrait, duga} << QSize(1400, 940);
    QTest::newRow("other makers accept a standard large cover")
        << int(Selection::FirstAvailable) << QStringList{normalFanza, duga} << QSize(2184, 1480);
}

void ImageFetchServiceTest::selectsCrawlerCover()
{
    using Selection = darkeye::ImageFetchService::CoverSelection;
    QFETCH(int, selection);
    QFETCH(QStringList, urls);
    QFETCH(QSize, expectedSize);
    FakeImageProxy proxy(proxyResponse(false));
    proxy.respondTo(QStringLiteral("https://awsimgsrc.dmm.co.jp/nonstandard.jpg"),
                    proxyResponse(true, pngPayload(QSize(2184, 1541))));
    proxy.respondTo(QStringLiteral("https://awsimgsrc.dmm.co.jp/standard.jpg"),
                    proxyResponse(true, pngPayload(QSize(2184, 1480))));
    proxy.respondTo(QStringLiteral("https://awsimgsrc.dmm.co.jp/small.jpg"),
                    proxyResponse(true, pngPayload(QSize(800, 540))));
    proxy.respondTo(QStringLiteral("https://pic.duga.jp/cover.jpg"),
                    proxyResponse(true, pngPayload(QSize(1400, 940))));
    proxy.respondTo(QStringLiteral("https://image.mgstage.com/cover.jpg"),
                    proxyResponse(true, pngPayload(QSize(1300, 1100))));
    proxy.respondTo(QStringLiteral("https://example.test/cover.jpg"),
                    proxyResponse(true, pngPayload(QSize(2184, 1468))));
    proxy.respondTo(QStringLiteral("https://example.test/portrait.jpg"),
                    proxyResponse(true, pngPayload(QSize(1400, 2000))));
    proxy.respondTo(QStringLiteral("https://example.test/small.jpg"),
                    proxyResponse(true, pngPayload(QSize(1999, 1541))));

    proxy.setDimensions(brokenWinner, QSize(2184, 1468));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString destination = directory.filePath(QStringLiteral("cover.jpg"));
    darkeye::ImageFetchService service(proxy.endpoint());
    QSignalSpy finished(&service, &darkeye::ImageFetchService::requestFinished);
    const auto requestId = service.fetchCoverToJpeg(urls, destination, static_cast<Selection>(selection));
    QVERIFY(finished.wait(5000));
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.first().at(0).toULongLong(), requestId);
    QCOMPARE(finished.first().at(1).toBool(), expectedSize.isValid());
    if (expectedSize.isValid())
    {
        QCOMPARE(QImage(destination).size(), expectedSize);
        if (urls.contains(brokenWinner))
        {
            const QStringList expectedDownloads{
                brokenWinner, QStringLiteral("https://image.mgstage.com/cover.jpg")};
            QCOMPARE(proxy.downloads(), expectedDownloads);
        }
        else
        {
            QCOMPARE(proxy.downloads().size(), 1);
        }
    }
    else
    {
        QVERIFY(!QFile::exists(destination));
        QVERIFY(proxy.downloads().isEmpty());
    }
}

void ImageFetchServiceTest::reportsProxyFailure()
{
    FakeImageProxy proxy(proxyResponse(false, {}, QStringLiteral("上游拒绝访问")));
    QTemporaryDir directory;
    darkeye::ImageFetchService service(proxy.endpoint());
    QSignalSpy finished(&service, &darkeye::ImageFetchService::requestFinished);

    QVERIFY(service.fetchToJpeg(QUrl(QStringLiteral("https://example.test/fanart.jpg")),
                                directory.filePath(QStringLiteral("fanart.jpg"))) > 0);
    QVERIFY(finished.wait(2000));
    QVERIFY(!finished.first().at(1).toBool());
    QCOMPARE(finished.first().at(3).toString(), QStringLiteral("上游拒绝访问"));
}

void ImageFetchServiceTest::preservesExistingFileForInvalidImage()
{
    const QByteArray invalidImage("this is not an image");
    FakeImageProxy proxy(proxyResponse(true, invalidImage));
    QTemporaryDir directory;
    const QString destination = directory.filePath(QStringLiteral("existing.jpg"));
    QImage original(2, 2, QImage::Format_RGB32);
    original.fill(Qt::red);
    QVERIFY(original.save(destination, "JPEG"));
    QFile beforeFile(destination);
    QVERIFY(beforeFile.open(QIODevice::ReadOnly));
    const QByteArray before = beforeFile.readAll();
    beforeFile.close();
    darkeye::ImageFetchService service(proxy.endpoint());
    QSignalSpy finished(&service, &darkeye::ImageFetchService::requestFinished);

    QVERIFY(service.fetchToJpeg(QUrl(QStringLiteral("https://example.test/invalid.jpg")),
                                destination) > 0);
    QVERIFY(finished.wait(2000));
    QVERIFY(!finished.first().at(1).toBool());
    QVERIFY(finished.first().at(3).toString().contains(QStringLiteral("不是可读取")));
    QFile afterFile(destination);
    QVERIFY(afterFile.open(QIODevice::ReadOnly));
    QCOMPARE(afterFile.readAll(), before);
}

void ImageFetchServiceTest::timesOutStalledRequest()
{
    FakeImageProxy proxy({}, false);
    QTemporaryDir directory;
    darkeye::ImageFetchService service(proxy.endpoint());
    service.setTimeoutMilliseconds(30);
    QSignalSpy finished(&service, &darkeye::ImageFetchService::requestFinished);

    QVERIFY(service.fetchToJpeg(QUrl(QStringLiteral("https://example.test/slow.jpg")),
                                directory.filePath(QStringLiteral("slow.jpg"))) > 0);
    QVERIFY(finished.wait(2000));
    QVERIFY(!finished.first().at(1).toBool());
    QVERIFY(finished.first().at(3).toString().contains(QStringLiteral("超时")));
    QVERIFY(!service.isBusy());
}

void ImageFetchServiceTest::suggestsSafeJpegFileName()
{
    QCOMPARE(darkeye::ImageFetchService::suggestedJpegFileName(
                 QUrl(QStringLiteral("https://example.test/path/my%20fanart.webp?size=large"))),
             QStringLiteral("my fanart.jpg"));
    QCOMPARE(darkeye::ImageFetchService::suggestedJpegFileName(
                 QUrl(QStringLiteral("https://example.test/path/CON%3Acover.png"))),
             QStringLiteral("CON_cover.jpg"));
    QVERIFY(darkeye::ImageFetchService::suggestedJpegFileName(
                QUrl(QStringLiteral("https://example.test/")))
                .isEmpty());
}

void ImageFetchServiceTest::updatesFanartEntryAfterDownload()
{
    FakeImageProxy proxy(proxyResponse(true, pngPayload()));
    QTemporaryDir directory;
    darkeye::FanartStripWidget strip(directory.path(), {}, proxy.endpoint());
    strip.setMode(darkeye::FanartStripWidget::Mode::Display);
    strip.setDownloadCommit(QStringLiteral("IPX-247"), {});
    const QString occupied = directory.filePath(QStringLiteral("IPX-247-fanart-1.jpg"));
    QFile existing(occupied);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write("existing"), 8);
    existing.close();
    strip.setEntries({{QStringLiteral("https://images.example.test/remote.png"), {}, {}}});
    QSignalSpy changed(&strip, &darkeye::FanartStripWidget::fanartChanged);
    QSignalSpy downloadState(&strip, &darkeye::FanartStripWidget::downloadStateChanged);

    QVERIFY(strip.downloadEntry(0));
    QVERIFY(strip.downloadInProgress());
    QVERIFY(changed.wait(2000));
    QVERIFY(!strip.downloadInProgress());
    QCOMPARE(strip.entries().at(0).file, QStringLiteral("IPX-247-fanart-2.jpg"));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("IPX-247-fanart-2.jpg"))));
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("existing"));
    QCOMPARE(downloadState.count(), 2);
    QVERIFY(downloadState.at(0).at(0).toBool());
    QVERIFY(!downloadState.at(1).at(0).toBool());

    strip.setDownloadCommit(QStringLiteral("IPX-247"),
        [](int, const darkeye::FanartEntry &, const darkeye::FanartEntry &, QString *error) {
            *error = QStringLiteral("DB write failed");
            return false;
        });
    QSignalSpy rejected(&strip, &darkeye::FanartStripWidget::imageRejected);
    QVERIFY(strip.downloadEntry(0));
    QVERIFY(rejected.wait(2000));
    QCOMPARE(strip.entries().at(0).file, QStringLiteral("IPX-247-fanart-2.jpg"));
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("IPX-247-fanart-3.jpg"))));
}

void ImageFetchServiceTest::changingEntriesAbandonsOldDownload()
{
    FakeImageProxy proxy({}, false);
    QTemporaryDir directory;
    darkeye::FanartStripWidget strip(directory.path(), {}, proxy.endpoint());
    strip.setEntries({{QStringLiteral("https://images.example.test/old.png"), {}, {}}});
    QSignalSpy rejected(&strip, &darkeye::FanartStripWidget::imageRejected);

    QVERIFY(strip.downloadEntry(0));
    strip.setEntries({{QStringLiteral("https://images.example.test/new.png"), {}, {}}});
    QVERIFY(!strip.downloadInProgress());
    QTest::qWait(100);
    QCOMPARE(strip.entries().size(), 1);
    QCOMPARE(strip.entries().at(0).url, QStringLiteral("https://images.example.test/new.png"));
    QCOMPARE(rejected.count(), 0);
}

void ImageFetchServiceTest::displayPreviewPublishesDownloadWithoutConfirmation()
{
    FakeImageProxy proxy(proxyResponse(true, pngPayload()), true, 50);
    QTemporaryDir directory;
    darkeye::FanartStripWidget strip(directory.path(), {}, proxy.endpoint());
    strip.setMode(darkeye::FanartStripWidget::Mode::Display);
    strip.setDownloadCommit(QStringLiteral("IPX-247"), {});
    strip.setStyleSheet(QStringLiteral("QWidget { background: transparent; } QLabel { color: #354052; }"));
    strip.setEntries({{QStringLiteral("https://images.example.test/scene.png"), {}, {}}});
    strip.show();
    QSignalSpy changed(&strip, &darkeye::FanartStripWidget::fanartChanged);
    QString persistedJson;
    connect(&strip, &darkeye::FanartStripWidget::fanartChanged, &strip,
            [&](const QList<darkeye::FanartEntry> &entries) {
                persistedJson = darkeye::FanartStripWidget::toJson(entries);
            });
    bool checked = false;
    QTimer::singleShot(5000, &strip, [&] {
        if (auto *dialog = strip.findChild<QDialog *>(QStringLiteral("FanartPreviewDialog")))
            dialog->reject();
    });
    connect(&strip, &darkeye::FanartStripWidget::fanartChanged, &strip, [&] {
        QTimer::singleShot(50, &strip, [&] {
            auto *dialog = strip.findChild<QDialog *>(QStringLiteral("FanartPreviewDialog"));
            QVERIFY(dialog);
            QCOMPARE(changed.count(), 1);
            QVERIFY(dialog->isVisible());
            auto *image = dialog->findChild<QLabel *>(QStringLiteral("FanartPreviewImage"));
            QVERIFY(image);
            QVERIFY(!image->pixmap().isNull());
            QVERIFY(!strip.entries().first().file.isEmpty());
            QVERIFY(QFile::exists(directory.filePath(strip.entries().first().file)));
            QVERIFY(persistedJson.contains(strip.entries().first().file));
            for (auto *button : dialog->findChildren<QPushButton *>())
                QVERIFY(!button->isVisible() || (button->text() != QStringLiteral("确定") &&
                                                 button->text() != QStringLiteral("取消")));
            checked = true;
            dialog->reject();
        });
    });
    auto *cell = strip.findChild<QWidget *>(QStringLiteral("FanartCell"));
    QVERIFY(cell);
    QTest::mouseClick(cell, Qt::LeftButton);
    QTRY_VERIFY(checked);
    QCOMPARE(changed.count(), 1);
}

void ImageFetchServiceTest::previewNavigatesWhileDownloading()
{
    FakeImageProxy proxy(proxyResponse(true, pngPayload()), true, 250);
    QTemporaryDir directory;
    const QString localPath = directory.filePath(QStringLiteral("local.png"));
    QImage localImage(40, 20, QImage::Format_RGB32);
    localImage.fill(Qt::red);
    QVERIFY(localImage.save(localPath));
    darkeye::FanartStripWidget strip(directory.path(), {}, proxy.endpoint());
    strip.setEntries({{QStringLiteral("https://images.example.test/first.png"), {}, {}},
                      {{}, {}, localPath},
                      {QStringLiteral("https://images.example.test/third.png"), {}, {}}});
    strip.show();
    bool checked = false;
    QTimer::singleShot(5000, &strip, [&strip] {
        if (auto *dialog = strip.findChild<QDialog *>(QStringLiteral("FanartPreviewDialog")))
            dialog->reject();
    });
    QTimer::singleShot(50, &strip, [&] {
        auto *dialog = strip.findChild<QDialog *>(QStringLiteral("FanartPreviewDialog"));
        QVERIFY(dialog);
        QVERIFY(strip.downloadInProgress());
        auto *previous = dialog->findChild<QPushButton *>(QStringLiteral("FanartPrevious"));
        auto *next = dialog->findChild<QPushButton *>(QStringLiteral("FanartNext"));
        auto *reveal = dialog->findChild<QPushButton *>(QStringLiteral("FanartRevealButton"));
        auto *image = dialog->findChild<QLabel *>(QStringLiteral("FanartPreviewImage"));
        auto *url = dialog->findChild<QLineEdit *>();
        QVERIFY(previous && next && reveal && image && url);
        QVERIFY(reveal->isHidden());
        QVERIFY(previous->isEnabled());
        QVERIFY(next->isEnabled());
        next->click();
        QVERIFY(!image->pixmap().isNull());
        QVERIFY(reveal->isVisible());
        const QSize beforeResize = image->pixmap().size();
        dialog->resize(dialog->width() + 120, dialog->height() + 120);
        QTRY_VERIFY(image->pixmap().width() > beforeResize.width());
        url->setFocus();
        QTest::keyClick(url, Qt::Key_Right);
        QCOMPARE(url->text(), QString());
        QTest::keyClicks(url, "https://images.example.test/local.png");
        next->setFocus();
        QTest::keyClick(next, Qt::Key_Right);
        QCOMPARE(url->text(), QStringLiteral("https://images.example.test/third.png"));
        QVERIFY(reveal->isHidden());
        // Completion belongs to the original entry; the selected remote entry
        // starts once it finishes, without moving the preview back.
        QTRY_VERIFY(QFileInfo::exists(strip.entries().at(0).localPath));
        QCOMPARE(url->text(), QStringLiteral("https://images.example.test/third.png"));
        QTRY_VERIFY(QFileInfo::exists(strip.entries().at(2).localPath));
        QTRY_VERIFY(!strip.downloadInProgress());
        QVERIFY(!image->pixmap().isNull());
        QVERIFY(reveal->isVisible());
        next->click();
        QCOMPARE(url->text(), QStringLiteral("https://images.example.test/first.png"));
        previous->click();
        QCOMPARE(url->text(), QStringLiteral("https://images.example.test/third.png"));
        previous->click();
        QCOMPARE(url->text(), QStringLiteral("https://images.example.test/local.png"));
        checked = true;
        auto *confirm = dialog->findChild<QPushButton *>(QStringLiteral("DesignButton"));
        QVERIFY(confirm);
        confirm->click();
    });
    auto *cell = strip.findChild<QWidget *>(QStringLiteral("FanartCell"));
    QVERIFY(cell);
    QTest::mouseClick(cell, Qt::LeftButton);
    QTRY_VERIFY(checked);
    QCOMPARE(strip.entries().at(1).url, QStringLiteral("https://images.example.test/local.png"));
}

DARKEYE_TEST_MAIN(ImageFetchServiceTest, QApplication)
#include "ImageFetchServiceTest.moc"


