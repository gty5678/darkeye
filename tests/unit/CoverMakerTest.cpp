#include "cover_maker/CoverEditor.h"
#include "cover_maker/UpscaleClient.h"
#include "cover_maker/UpscaleService.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QBuffer>
#include <QFile>
#include <QScopeGuard>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QMimeData>
#include <QMessageBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QWheelEvent>
#include <QUndoStack>
#include <QTreeWidget>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QStackedWidget>
#include "cover_maker/SleeveEditor.h"
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QTabWidget>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QComboBox>
#include <QPainter>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
using namespace darkeye::cover_maker;
class CoverMakerTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_settingsDir;

private slots:
    void initTestCase() {
        QVERIFY(m_settingsDir.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("CoverMakerTest"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, m_settingsDir.path());
        QVERIFY(qputenv("DARKEYE_DATA_DIR", QFile::encodeName(m_settingsDir.path())));
    }

    void fitOriginalToCanvas_data() {
        QTest::addColumn<QSize>("sourceSize");
        QTest::addColumn<QSizeF>("widthFit");
        QTest::addColumn<QSizeF>("heightFit");
        QTest::newRow("portrait") << QSize(400, 1200) << QSizeF(600, 1800) << QSizeF(300, 900);
        QTest::newRow("landscape") << QSize(1200, 600) << QSizeF(600, 300) << QSizeF(1800, 900);
        QTest::newRow("small") << QSize(200, 200) << QSizeF(600, 600) << QSizeF(900, 900);
    }
    void fitOriginalToCanvas() {
        QFETCH(QSize, sourceSize);
        QFETCH(QSizeF, widthFit);
        QFETCH(QSizeF, heightFit);
        CoverEditor editor;
        CoverDocument document;
        document.outputSize = {600, 900};
        document.editableImageLayers = true;
        QImage source(sourceSize, QImage::Format_RGB32);
        source.fill(Qt::red);
        auto layer = makeImageLayer(source, document.outputSize);
        layer.crop = {.2, .2, .5, .5};
        document.imageLayers.append(layer);
        editor.setDocument(document);
        const auto baseline = editor.document();

        auto *priority = editor.findChild<QComboBox *>(QStringLiteral("fitImagePriority"));
        auto *reset = editor.findChild<QPushButton *>(QStringLiteral("resetImage"));
        QVERIFY(priority && priority->isEnabled());
        QVERIFY(reset && reset->isEnabled());
        QCOMPARE(priority->currentIndex(), 0);
        reset->click();
        const auto widthFitted = editor.document();
        QCOMPARE(widthFitted.imageLayers[0].crop, QRectF(0, 0, 1, 1));
        const auto widthRect = imageLayerRect(widthFitted.imageLayers[0], document.outputSize);
        QCOMPARE(widthRect.size(), widthFit);
        QCOMPARE(widthRect.center(), QPointF(300, 450));
        const auto widthRender = renderCover(widthFitted);
        QCOMPARE(widthRender.pixelColor(0, 450), QColor(Qt::red));
        QCOMPARE(widthRender.pixelColor(599, 450), QColor(Qt::red));

        editor.undoStack()->undo();
        QCOMPARE(editor.document(), baseline);
        priority->setCurrentIndex(1);
        QCOMPARE(editor.document(), baseline);
        reset->click();
        const auto heightFitted = editor.document();
        QCOMPARE(heightFitted.imageLayers[0].crop, QRectF(0, 0, 1, 1));
        const auto heightRect = imageLayerRect(heightFitted.imageLayers[0], document.outputSize);
        QCOMPARE(heightRect.size(), heightFit);
        QCOMPARE(heightRect.center(), QPointF(300, 450));
        const auto heightRender = renderCover(heightFitted);
        QCOMPARE(heightRender.pixelColor(300, 0), QColor(Qt::red));
        QCOMPARE(heightRender.pixelColor(300, 899), QColor(Qt::red));
        editor.undoStack()->undo();
        QCOMPARE(editor.document(), baseline);
    }
    void fitOriginalToCoverHalves() {
        CoverEditor editor;CoverDocument d;d.outputSize={1000,600};d.editableImageLayers=true;
        QImage source(200,400,QImage::Format_RGB32);source.fill(Qt::red);
        auto layer=makeImageLayer(source,d.outputSize);layer.crop={.2,.2,.5,.5};layer.z=7;
        d.imageLayers.append(layer);editor.setDocument(d);
        const auto baseline=editor.document();
        auto *left=editor.findChild<QPushButton *>(QStringLiteral("fitImageLeft"));
        auto *right=editor.findChild<QPushButton *>(QStringLiteral("fitImageRight"));
        auto *priority = editor.findChild<QComboBox *>(QStringLiteral("fitImagePriority"));
        QVERIFY(left);QVERIFY(right);QVERIFY(priority);
        left->click();
        QCOMPARE(imageLayerRect(editor.document().imageLayers[0],d.outputSize),QRectF(0,-200,500,1000));
        QCOMPARE(editor.document().imageLayers[0].crop,QRectF(0,0,1,1));
        QCOMPARE(editor.document().imageLayers[0].z,baseline.imageLayers[0].z);
        editor.undoStack()->undo();QVERIFY(editor.document()==baseline);
        editor.setGuideLines({.35,.55});
        const auto fittedRect = [&editor, &d] {
            return imageLayerRect(editor.document().imageLayers[0], d.outputSize);
        };
        right->click();
        QCOMPARE(fittedRect(), QRectF(550, -150, 450, 900));
        left->click();
        QCOMPARE(fittedRect(), QRectF(0, -50, 350, 700));

        priority->setCurrentIndex(1);
        right->click();
        QCOMPARE(fittedRect(), QRectF(625, 0, 300, 600));
        left->click();
        QCOMPARE(fittedRect(), QRectF(25, 0, 300, 600));
    }
    void wheelZoomsViewWithoutEditingImage() {
        CoverEditor editor;CoverDocument d;d.outputSize={600,900};d.editableImageLayers=true;
        QImage source(200,100,QImage::Format_RGB32);source.fill(Qt::red);
        d.imageLayers.append(makeImageLayer(source,d.outputSize));
        editor.setDocument(d);editor.resize(1000,900);editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto *canvas=editor.findChild<QWidget *>(QStringLiteral("coverCanvas"));QVERIFY(canvas);
        const QPoint center=canvas->rect().center();
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,center);
        const auto before=editor.document();
        const int history=editor.undoStack()->count();
        QCOMPARE(canvas->property("viewZoom").toDouble(),1.0);
        QCOMPARE(canvas->property("viewOffset").toPointF(),QPointF());
        QWheelEvent wheel(center,canvas->mapToGlobal(center),QPoint(),QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(canvas,&wheel);
        QVERIFY(wheel.isAccepted());QVERIFY(editor.document()==before);
        QCOMPARE(editor.undoStack()->count(),history);
        const qreal zoomed = canvas->property("viewZoom").toDouble();
        const QPointF zoomedOffset = canvas->property("viewOffset").toPointF();
        QVERIFY(zoomed > 1.0);
        const QPoint moved=center+QPoint(45,30);
        QTest::mousePress(canvas,Qt::MiddleButton,Qt::NoModifier,center);
        QCOMPARE(canvas->cursor().shape(),Qt::ClosedHandCursor);
        QTest::mouseMove(canvas,moved);
        QTest::mouseRelease(canvas,Qt::MiddleButton,Qt::NoModifier,moved);
        QVERIFY(editor.document()==before);
        QCOMPARE(editor.undoStack()->count(),history);
        QCOMPARE(canvas->property("viewZoom").toDouble(),zoomed);
        QVERIFY(canvas->property("viewOffset").toPointF()!=zoomedOffset);
        QVERIFY((canvas->property("viewOffset").toPointF()-zoomedOffset).x() > 0);
        QTest::mousePress(canvas,Qt::MiddleButton,Qt::NoModifier,moved);
        QTest::mouseMove(canvas,center);
        QTest::mouseRelease(canvas,Qt::MiddleButton,Qt::NoModifier,center);
        QCOMPARE(canvas->property("viewZoom").toDouble(),zoomed);
        QCOMPARE(canvas->property("viewOffset").toPointF(),zoomedOffset);
    }
    void upscaleLiveService() {
        const auto url=qEnvironmentVariable("DARKEYE_SR_TEST_URL");
        if(url.isEmpty())QSKIP("Set DARKEYE_SR_TEST_URL to test a running SRkit instance");
        UpscaleClient client;QSignalSpy done(&client,&UpscaleClient::completed),failed(&client,&UpscaleClient::failed);
        // With a large image, set QTEST_FUNCTION_TIMEOUT above the request deadline.
        const QString imagePath = qEnvironmentVariable("DARKEYE_SR_TEST_IMAGE");
        QImage image(16, 12, QImage::Format_ARGB32);
        image.fill(QColor(100, 70, 40, 97));
        if (!imagePath.isEmpty())
            QVERIFY2(image.load(imagePath), qPrintable(imagePath));

        client.start(QUrl(url), image, UpscaleClient::Scale::X3);
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), imagePath.isEmpty() ? 240000 : 12 * 60 * 1000);
        QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed[0][0].toString()));
        QCOMPARE(done.count(), 1);
        const auto result = qvariant_cast<QImage>(done[0][0]);
        QCOMPARE(result.size(), image.size() * 3);
        if (imagePath.isEmpty())
            QCOMPARE(qAlpha(result.pixel(0, 0)), 97);
    }
    void upscaleManagedService() {
        const auto executable = qEnvironmentVariable("DARKEYE_SR_TEST_EXECUTABLE");
        if (executable.isEmpty())
            QSKIP("Set DARKEYE_SR_TEST_EXECUTABLE to test a packaged SRkit executable");

        QTcpServer reservation;
        QVERIFY(reservation.listen(QHostAddress::LocalHost));
        const auto endpoint = QStringLiteral("http://127.0.0.1:%1/v1/upscale").arg(reservation.serverPort());
        reservation.close();

        auto &service = UpscaleService::instance();
        const auto previousExecutable = UpscaleService::executable();
        const auto previousUrl = qgetenv("DARKEYE_SR_URL");
        const auto restore = qScopeGuard([&] {
            service.stop();
            UpscaleService::setExecutable(previousExecutable);
            if (previousUrl.isNull()) qunsetenv("DARKEYE_SR_URL");
            else qputenv("DARKEYE_SR_URL", previousUrl);
        });
        qputenv("DARKEYE_SR_URL", endpoint.toUtf8());
        UpscaleService::setExecutable(executable);

        service.start();
        QTRY_COMPARE_WITH_TIMEOUT(service.connectionStatus(), QStringLiteral("已连接 · 服务就绪"), 20000);
        QVERIFY(service.managesProcess());
        const auto runningStatus = service.processStatus();
        service.start();
        QCOMPARE(service.processStatus(), runningStatus);

        UpscaleClient client;
        QSignalSpy done(&client, &UpscaleClient::completed);
        QSignalSpy failed(&client, &UpscaleClient::failed);
        QImage image(16, 12, QImage::Format_ARGB32);
        image.fill(QColor(100, 70, 40, 97));
        client.startConfigured(image);
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 45000);
        QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed[0][0].toString()));
        QCOMPARE(done.count(), 1);
        QCOMPARE(qvariant_cast<QImage>(done[0][0]).size(), QSize(32, 24));

        service.stop();
        QVERIFY(!service.managesProcess());
        service.checkConnection();
        QTRY_VERIFY(service.connectionStatus().startsWith(QStringLiteral("无法连接")));
    }

    void upscaleHttpContract_data() {
        QTest::addColumn<int>("status");QTest::addColumn<bool>("wrongSize");
        QTest::newRow("png")<<200<<false;QTest::newRow("bad-size")<<200<<true;QTest::newRow("service-error")<<503<<false;
        QTest::newRow("service-timeout") << 504 << false;
    }
    void upscaleHttpContract() {
        QFETCH(int,status);QFETCH(bool,wrongSize);
        QTcpServer server;QVERIFY(server.listen(QHostAddress::LocalHost));QByteArray request;
        QImage result(wrongSize?QSize(3,3):QSize(24,16),QImage::Format_ARGB32);result.fill(Qt::green);
        QByteArray body;QBuffer buffer(&body);buffer.open(QIODevice::WriteOnly);QVERIFY(result.save(&buffer,"PNG"));
        if (status == 503)
            body = R"({"error":{"code":503,"message":"Engine unavailable"}})";
        if (status == 504)
            body = R"({"error":{"code":504,"message":"Inference timed out"}})";
        connect(&server,&QTcpServer::newConnection,this,[&]{
            auto *socket=server.nextPendingConnection();
            connect(socket,&QTcpSocket::readyRead,this,[&,socket]{
                request+=socket->readAll();const auto end=request.indexOf("\r\n\r\n");if(end<0)return;
                qsizetype length=-1;for(auto header:request.left(end).split('\n'))if(header.toLower().startsWith("content-length:"))length=header.mid(15).trimmed().toLongLong();
                if(length<0 || request.size()<end+4+length)return;
                socket->write("HTTP/1.1 "+QByteArray::number(status)+" Result\r\nContent-Type: "+(status==200?QByteArray("image/png"):QByteArray("application/json"))+"\r\nContent-Length: "+QByteArray::number(body.size())+"\r\nConnection: close\r\n\r\n"+body);
                socket->disconnectFromHost();
            });
        });
        UpscaleClient client;QSignalSpy done(&client,&UpscaleClient::completed),failed(&client,&UpscaleClient::failed);
        QImage image(12,8,QImage::Format_ARGB32);image.fill(Qt::red);
        client.start(QUrl(QStringLiteral("http://127.0.0.1:%1/v1/upscale").arg(server.serverPort())), image);
        QVERIFY(client.busy());QTRY_VERIFY_WITH_TIMEOUT(!client.busy(),5000);
        QVERIFY(request.startsWith("POST /v1/upscale "));
        QVERIFY(!request.toLower().contains("\r\nauthorization:"));
        QVERIFY(request.contains("name=\"image\""));QVERIFY(!request.contains("name=\"scale\""));QVERIFY(!request.contains("name=\"mode\""));
        QCOMPARE(request.toLower().count("content-disposition: form-data;"),1);
        if(status==200 && !wrongSize){QCOMPARE(done.count(),1);QCOMPARE(failed.count(),0);QCOMPARE(qvariant_cast<QImage>(done[0][0]),result);}
        else {
            QCOMPARE(done.count(), 0);
            QCOMPARE(failed.count(), 1);
            if (status == 503)
                QCOMPARE(failed[0][0].toString(), QStringLiteral("Engine unavailable"));
            if (status == 504)
                QCOMPARE(failed[0][0].toString(), QStringLiteral("超分服务处理超时，请缩小图片后重试。"));
        }
    }
    void upscaleEditorPreservesLayoutAndUndo_data() {
        QTest::addColumn<int>("factor");
        QTest::addColumn<bool>("editWhileWaiting");
        QTest::newRow("2x") << 2 << false;
        QTest::newRow("3x") << 3 << false;
        QTest::newRow("3x-edit-and-duplicate") << 3 << true;
    }
    void upscaleEditorPreservesLayoutAndUndo() {
        QFETCH(int, factor);
        QFETCH(bool, editWhileWaiting);
        QTcpServer server;QVERIFY(server.listen(QHostAddress::LocalHost));QByteArray request;
        QImage enhanced(12 * factor, 8 * factor, QImage::Format_ARGB32);enhanced.fill(Qt::green);QByteArray png;QBuffer output(&png);output.open(QIODevice::WriteOnly);QVERIFY(enhanced.save(&output,"PNG"));
        connect(&server,&QTcpServer::newConnection,this,[&]{
            auto *socket=server.nextPendingConnection();
            connect(socket,&QTcpSocket::readyRead,this,[&,socket]{
                request+=socket->readAll();const auto end=request.indexOf("\r\n\r\n");if(end<0)return;
                qsizetype length=-1;for(auto header:request.left(end).split('\n'))if(header.toLower().startsWith("content-length:"))length=header.mid(15).trimmed().toLongLong();
                if(length<0 || request.size()<end+4+length)return;
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: "+QByteArray::number(png.size())+"\r\nConnection: close\r\n\r\n"+png);socket->disconnectFromHost();
            });
        });
        const auto previous=qgetenv("DARKEYE_SR_URL");qputenv("DARKEYE_SR_URL",QStringLiteral("http://127.0.0.1:%1/v1/upscale").arg(server.serverPort()).toUtf8());
        const auto restoreUrl = qScopeGuard([&] {
            if (previous.isNull()) qunsetenv("DARKEYE_SR_URL");
            else qputenv("DARKEYE_SR_URL", previous);
        });
        // Existing installations may still export this variable.
        const auto previousToken = qgetenv("DARKEYE_SR_TOKEN");
        qputenv("DARKEYE_SR_TOKEN", "cover-test-token");
        const auto restoreToken = qScopeGuard([&] {
            if (previousToken.isNull()) qunsetenv("DARKEYE_SR_TOKEN");
            else qputenv("DARKEYE_SR_TOKEN", previousToken);
        });
        CoverEditor editor;
        CoverDocument document;
        document.outputSize = {60, 40};
        document.editableImageLayers = true;
        ImageLayer layer;
        layer.image = QImage(12, 8, QImage::Format_ARGB32);
        layer.image.fill(Qt::red);
        layer.frame = {.2, .3, .1, .1};
        layer.crop = {.1, .2, .5, .5};
        document.imageLayers.append(layer);
        editor.setDocument(document);
        const auto baseline = editor.document();
        auto *enlarge = editor.findChild<QPushButton *>(QStringLiteral("enlargeImage"));
        QVERIFY(enlarge);
        enlarge->click();
        QCOMPARE(editor.document(), baseline);
        auto *upscale = editor.findChild<UpscaleClient *>();
        QVERIFY(upscale);
        auto *enhance2x = editor.findChild<QPushButton *>(QStringLiteral("upscaleImage2x"));
        auto *enhance3x = editor.findChild<QPushButton *>(QStringLiteral("upscaleImage3x"));
        QVERIFY(enhance2x && enhance2x->isEnabled());
        QVERIFY(enhance3x && enhance3x->isEnabled());
        (factor == 2 ? enhance2x : enhance3x)->click();
        QVERIFY(upscale->busy());
        QVERIFY(!enhance2x->isEnabled());
        QVERIFY(!enhance3x->isEnabled());
        auto expected = baseline;
        if (editWhileWaiting) {
            editor.findChild<QPushButton *>(QStringLiteral("fitImageRight"))->click();
            editor.findChild<QPushButton *>(QStringLiteral("duplicateLayer"))->click();
            QCOMPARE(editor.document().imageLayers.size(), 2);
            QVERIFY(editor.document().imageLayers[0].frame != layer.frame);
            expected = editor.document();
            QSignalSpy completed(upscale, &UpscaleClient::completed);
            editor.findChild<QPushButton *>(QStringLiteral("cropImage"))->click();
            QTimer::singleShot(2000, &editor, [] {
                if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    message->accept();
            });
            QTRY_COMPARE(completed.count(), 1);
            QCOMPARE(editor.document().imageLayers[0].image, layer.image);
            editor.findChild<QPushButton *>(QStringLiteral("cancelCrop"))->click();
        }

        QTRY_COMPARE_WITH_TIMEOUT(editor.document().imageLayers[0].image, enhanced, 5000);
        QVERIFY(request.startsWith(factor == 2 ? "POST /v1/upscale " : "POST /v1/upscale?scale=3 "));
        QVERIFY(!request.toLower().contains("\r\nauthorization:"));
        QVERIFY(enhance2x->isEnabled());
        QVERIFY(enhance3x->isEnabled());
        auto enhancedDocument = expected;
        enhancedDocument.imageLayers[0].image = enhanced;
        QCOMPARE(editor.document(), enhancedDocument);
        QCOMPARE(editor.undoStack()->count(), editWhileWaiting ? 3 : 1);
        editor.undoStack()->undo();
        QCOMPARE(editor.document(), expected);
        editor.undoStack()->redo();
        QCOMPARE(editor.document(), enhancedDocument);
        if (editWhileWaiting)
            return;
        for (int i = 0; i < 12; ++i)
            enlarge->click();
        QCOMPARE(imageLayerRect(editor.document().imageLayers[0], document.outputSize).size(),
                 QSizeF(6 * factor, 4 * factor));
    }
    void upscaleUsesConfiguredResponseTimeout() {
        QCOMPARE(UpscaleClient::responseTimeoutSeconds(), 120);
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("coverMaker/srResponseTimeoutSeconds")); });
        UpscaleClient::setResponseTimeoutSeconds(1);
        QCOMPARE(UpscaleClient::responseTimeoutSeconds(), 1);

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        UpscaleClient client;
        QSignalSpy failed(&client, &UpscaleClient::failed);
        QImage image(10, 10, QImage::Format_RGB32);
        image.fill(Qt::white);
        const QUrl endpoint(QStringLiteral("http://127.0.0.1:%1/v1/upscale").arg(server.serverPort()));
        client.start(endpoint, image);
        QTRY_VERIFY(server.hasPendingConnections());
        QVERIFY(server.nextPendingConnection());
        QVERIFY(failed.wait(5000));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.first().first().toString(),
                 QStringLiteral("等待超分服务响应超时，可在超分设置中延长返回超时后重试。"));
        QVERIFY(!client.busy());
    }
    void upscaleCancellationAndEndpoint() {
        QVERIFY(UpscaleClient::validEndpoint(QUrl("https://example.com/v1/upscale")));
        QVERIFY(UpscaleClient::validEndpoint(QUrl("http://127.0.0.0:8443/v1/upscale")));
        QVERIFY(UpscaleClient::validEndpoint(QUrl("http://192.168.8.119:8843/v1/upscale")));
        QVERIFY(UpscaleClient::validEndpoint(QUrl("http://10.0.0.5/v1/upscale")));
        QVERIFY(UpscaleClient::validEndpoint(QUrl("http://172.31.0.5/v1/upscale")));
        QVERIFY(UpscaleClient::validEndpoint(QUrl("http://[fd00::5]/v1/upscale")));
        QVERIFY(!UpscaleClient::validEndpoint(QUrl("http://172.32.0.5/v1/upscale")));
        QVERIFY(!UpscaleClient::validEndpoint(QUrl("http://example.com/v1/upscale")));
        QVERIFY(!UpscaleClient::validEndpoint(QUrl("https://user:pass@example.com/v1/upscale")));
        QTcpServer server;QVERIFY(server.listen(QHostAddress::LocalHost));
        UpscaleClient client;QSignalSpy done(&client,&UpscaleClient::completed),failed(&client,&UpscaleClient::failed);
        QImage image(10,10,QImage::Format_RGB32);image.fill(Qt::white);
        client.start(QUrl(QStringLiteral("http://127.0.0.1:%1/v1/upscale").arg(server.serverPort())), image);
        QVERIFY(client.busy());client.cancel();QTRY_VERIFY(!client.busy());QCOMPARE(done.count(),0);QCOMPARE(failed.count(),0);
    }
    void rotationAcceptsTypedFractionalAngles() {
        CoverEditor editor;CoverDocument d;d.outputSize={600,900};d.editableTextLayers=true;TextLayer text;text.text=QStringLiteral("旋转测试");text.fontSize=60;d.textLayers.append(text);
        editor.setDocument(d);editor.resize(1100,950);editor.show();QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto *rotation=editor.findChild<QDoubleSpinBox *>(QStringLiteral("textRotation"));QVERIFY(rotation);QVERIFY(rotation->isVisible());
        auto *input=rotation->findChild<QLineEdit *>();QVERIFY(input);input->setFocus();input->selectAll();
        QTest::keyClicks(input,"37.25");QTest::keyClick(input,Qt::Key_Return);
        QCOMPARE(editor.document().textLayers[0].rotation,37.25);QCOMPARE(rotation->value(),37.25);
        QCOMPARE(editor.undoStack()->count(),1);editor.undoStack()->undo();QCOMPARE(rotation->value(),0.);editor.undoStack()->redo();QCOMPARE(rotation->value(),37.25);
        rotation->setValue(-12.5);QCOMPARE(editor.document().textLayers[0].rotation,-12.5);
        const auto saved=editor.document();const auto image=renderCover(saved);editor.setDocument(saved);
        QCOMPARE(rotation->value(),-12.5);QCOMPARE(renderCover(editor.document()),image);
    }
    void horizontalTrackingAndModeSwitch() {
        TextLayer text;text.text=QStringLiteral("HHH");text.fontSize=60;
        const auto normal=textLayerRect(text);text.horizontalSpacing=12;const auto wider=textLayerRect(text);
        QVERIFY(qAbs(wider.width()-normal.width()-24)<1);
        text.horizontalSpacing=-6;QVERIFY(textLayerRect(text).width()<normal.width());
        text.vertical=true;const auto vertical=textLayerRect(text);text.horizontalSpacing=99;QCOMPARE(textLayerRect(text),vertical);
        CoverEditor editor;CoverDocument d;d.outputSize={600,900};d.editableTextLayers=true;text.vertical=false;text.horizontalSpacing=0;d.textLayers.append(text);
        editor.setDocument(d);editor.resize(1100,950);editor.show();QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto *spacing=editor.findChild<QSpinBox *>(QStringLiteral("horizontalTextSpacing"));QVERIFY(spacing);QVERIFY(spacing->isVisible());
        auto *mode=editor.findChild<QComboBox *>(QStringLiteral("textWritingMode"));QVERIFY(mode);
        spacing->setValue(12);QCOMPARE(editor.document().textLayers[0].horizontalSpacing,12);
        const auto bounds=textLayerRect(editor.document().textLayers[0]);QVERIFY(qAbs(bounds.width()-normal.width()-24)<1);
        editor.undoStack()->undo();QCOMPARE(editor.document().textLayers[0].horizontalSpacing,0);editor.undoStack()->redo();QCOMPARE(spacing->value(),12);
        editor.findChild<QPushButton *>(QStringLiteral("align1"))->click();
        editor.findChild<QPushButton *>(QStringLiteral("align4"))->click();
        const auto centered=textLayerBounds(editor.document().textLayers[0],d.outputSize);QCOMPARE(centered.center(),QPointF(300,450));
        mode->setCurrentIndex(1);QVERIFY(!spacing->isVisible());QCOMPARE(editor.document().textLayers[0].horizontalSpacing,12);
        mode->setCurrentIndex(0);QVERIFY(spacing->isVisible());QCOMPARE(spacing->value(),12);
    }
    void glyphIntersectionsRemainFilled() {
        for(bool bold:{false,true}) {
            CoverDocument d;d.outputSize={800,400};d.backgroundColor=Qt::transparent;d.editableImageLayers=true;d.editableTextLayers=true;
            TextLayer layer;layer.text=QStringLiteral("重田中 B8O");layer.fontSize=80;layer.bold=bold;d.textLayers.append(layer);
            QPainterPath expectedPath;expectedPath.setFillRule(Qt::WindingFill);
            expectedPath.addText(0,0,textLayerFont(layer),layer.text);
            expectedPath.translate(-expectedPath.boundingRect().center());
            QImage expected(d.outputSize,QImage::Format_ARGB32_Premultiplied);expected.fill(Qt::transparent);
            {QPainter p(&expected);p.setRenderHint(QPainter::Antialiasing);p.translate(400,200);p.fillPath(expectedPath,Qt::white);}
            QCOMPARE(renderCover(d),expected);
            layer.vertical=true;layer.text=QStringLiteral("HH");layer.verticalSpacing=-80;
            QCOMPARE(textLayerShape(layer).fillRule(),Qt::WindingFill);
        }
    }
    void textBoundsMatchPaintedPixels() {
        const auto inkBounds=[](const QImage &image){
            int left=image.width(),right=-1,top=image.height(),bottom=-1;
            for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x)
                if(qAlpha(image.pixel(x,y))>0){left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);}
            return QRect(left,top,right-left+1,bottom-top+1);
        };
        for(bool vertical:{false,true})for(qreal angle:{0.,31.,90.})for(bool effects:{false,true}) {
            CoverDocument d;d.outputSize={700,700};d.backgroundColor=Qt::transparent;d.editableImageLayers=true;d.editableTextLayers=true;
            TextLayer text;text.text=QStringLiteral("jÁgy 测试\n封套");text.fontSize=52;text.vertical=vertical;text.rotation=angle;
            text.horizontalSpacing=vertical?0:11;text.stroke=effects;text.strokeWidth=4;text.shadow=effects;text.shadowOffset={12,-9};text.background=effects;
            d.textLayers.append(text);const auto pixels=inkBounds(renderCover(d));QVERIFY(!pixels.isEmpty());
            const auto bounds=textLayerBounds(text,d.outputSize);
            QVERIFY2(qAbs(pixels.left()-bounds.left())<2,qPrintable(QStringLiteral("left %1 vs %2").arg(pixels.left()).arg(bounds.left())));
            QVERIFY(qAbs(pixels.top()-bounds.top())<2);QVERIFY(qAbs(pixels.right()+1-bounds.right())<2);QVERIFY(qAbs(pixels.bottom()+1-bounds.bottom())<2);
            if(angle==0){QVERIFY(qAbs(bounds.center().x()-350)<2);QVERIFY(qAbs(bounds.center().y()-350)<2);}
            // Test the actual alignment action, including rotated non-rectangular shapes.
            text.center={.3,.4};d.textLayers[0]=text;CoverEditor editor;editor.setDocument(d);
            editor.findChild<QPushButton *>(QStringLiteral("align1"))->click();
        editor.findChild<QPushButton *>(QStringLiteral("align4"))->click();
            const auto centered=inkBounds(renderCover(editor.document()));
            QVERIFY(qAbs(centered.center().x()-350)<2);QVERIFY(qAbs(centered.center().y()-350)<2);
        }
    }
    void simpleWorkflowDropAndInlineText() {
        CoverEditor editor;CoverDocument d;d.outputSize={600,900};editor.setDocument(d);
        editor.resize(1100,950);editor.show();QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto *advanced=editor.findChild<QWidget *>(QStringLiteral("advancedOptions"));
        auto *more=editor.findChild<QToolButton *>(QStringLiteral("moreOptions"));QVERIFY(advanced && more);
        QVERIFY(!advanced->isVisible());QVERIFY(!more->isChecked());
        auto *canvas=editor.findChild<QWidget *>(QStringLiteral("coverCanvas"));QVERIFY(canvas);QVERIFY(canvas->acceptDrops());
        QTemporaryDir dir;QImage source(200,100,QImage::Format_RGB32);source.fill(Qt::blue);
        const auto path=dir.filePath("photo.png");QVERIFY(source.save(path));QMimeData mime;mime.setUrls({QUrl::fromLocalFile(path)});
        const QPoint point(canvas->width()/2,canvas->height()/2);
        QDragEnterEvent enter(QPointF(point),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(canvas,&enter);QVERIFY(enter.isAccepted());
        QDropEvent drop(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(canvas,&drop);QVERIFY(drop.isAccepted());
        QCOMPARE(editor.document().imageLayers.size(),1);QCOMPARE(editor.undoStack()->count(),1);
        const auto rect=imageLayerRect(editor.document().imageLayers[0],d.outputSize);
        QCOMPARE(rect.size(), QSizeF(source.size()));
        QVERIFY(qAbs(editor.document().imageLayers[0].frame.center().x()-.5)<.01);
        editor.undoStack()->undo();QVERIFY(editor.document().imageLayers.isEmpty());editor.undoStack()->redo();QCOMPARE(editor.document().imageLayers.size(),1);
        editor.findChild<QPushButton *>(QStringLiteral("addText"))->click();
        auto *inlineText=editor.findChild<QPlainTextEdit *>(QStringLiteral("inlineTextEditor"));QVERIFY(inlineText);QVERIFY(inlineText->isVisible());
        QTest::keyClicks(inlineText,"Quick cover");QCOMPARE(editor.document().textLayers.last().text,QStringLiteral("Quick cover"));
        QTest::keyClick(inlineText,Qt::Key_Return);QVERIFY(!inlineText->isVisible());
        QVERIFY(!advanced->isVisible());
        const auto snapshot=qEnvironmentVariable("DARKEYE_SIMPLE_SNAPSHOT");if(!snapshot.isEmpty())QVERIFY(editor.grab().save(snapshot));
        more->click();QVERIFY(advanced->isVisible());
        auto *tree=editor.findChild<QTreeWidget *>(QStringLiteral("allLayers"));QVERIFY(tree->isVisible());QCOMPARE(tree->topLevelItemCount(),2);
        QVERIFY(editor.findChild<QCheckBox *>(QStringLiteral("textStroke"))->isVisible());
        more->click();QVERIFY(!advanced->isVisible());
        editor.findChild<QPushButton *>(QStringLiteral("align1"))->click();
        editor.findChild<QPushButton *>(QStringLiteral("align4"))->click();
        QCOMPARE(editor.document().textLayers.last().center,QPointF(.5,.5));
        QTest::mouseDClick(canvas,Qt::LeftButton,Qt::NoModifier,point);QVERIFY(inlineText->isVisible());
        QTest::keyClicks(inlineText,"Changed");QTest::keyClick(inlineText,Qt::Key_Return,Qt::ShiftModifier);QTest::keyClicks(inlineText,"Title");
        QTest::keyClick(inlineText,Qt::Key_Return);QCOMPARE(editor.document().textLayers.last().text,QStringLiteral("Changed\nTitle"));
        SleeveEditor sleeve;sleeve.setApplyVisible(false);QVERIFY(sleeve.findChild<QPushButton *>(QStringLiteral("sleeveApply"))->isHidden());
    }
    void deleteKeyRemovesSelectedLayersAndEditsText() {
        SleeveEditor sleeve;
        auto *editor = sleeve.findChild<CoverEditor *>(QStringLiteral("sleeveComposition"));
        QVERIFY(editor);
        auto document = sleeve.document();
        QImage source(100, 100, QImage::Format_RGB32);
        source.fill(Qt::red);
        document.composition.imageLayers.append(makeImageLayer(source, document.outputSize()));
        sleeve.setDocument(document);
        sleeve.resize(1200, 900);
        sleeve.show();
        QVERIFY(QTest::qWaitForWindowExposed(&sleeve));

        auto *canvas = editor->findChild<QWidget *>(QStringLiteral("coverCanvas"));
        auto *addText = editor->findChild<QPushButton *>(QStringLiteral("addText"));
        auto *inlineText = editor->findChild<QPlainTextEdit *>(QStringLiteral("inlineTextEditor"));
        QVERIFY(canvas && addText && inlineText);
        addText->click();
        QVERIFY(inlineText->hasFocus());
        QTest::keyClicks(inlineText, "Text");
        QTest::keyClick(inlineText, Qt::Key_Home);
        QTest::keyClick(inlineText, Qt::Key_Delete);
        QCOMPARE(editor->document().textLayers.size(), 1);
        QCOMPARE(editor->document().textLayers.constFirst().text, QStringLiteral("ext"));

        QTest::keyClick(inlineText, Qt::Key_Return);
        QVERIFY(canvas->hasFocus());
        QTest::keyClick(canvas, Qt::Key_Delete);
        QVERIFY(editor->document().textLayers.isEmpty());
        QCOMPARE(editor->document().imageLayers.size(), 1);
        editor->undoStack()->undo();
        QCOMPARE(editor->document().textLayers.size(), 1);
        editor->undoStack()->redo();

        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->rect().center());
        QTest::keyClick(canvas, Qt::Key_Delete);
        QVERIFY(editor->document().imageLayers.isEmpty());
        editor->undoStack()->undo();
        QCOMPARE(editor->document().imageLayers.size(), 1);
    }
    void historyAndUnifiedLayerActions() {
        CoverEditor editor;CoverDocument d;d.outputSize={600,900};d.editableImageLayers=true;
        QImage source(100,100,QImage::Format_RGB32);source.fill(Qt::red);d.imageLayers.append(makeImageLayer(source,d.outputSize,QStringLiteral("原图")));
        editor.setDocument(d);editor.resize(1100,1000);editor.show();QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto *stack=editor.undoStack();QCOMPARE(stack->count(),0);
        auto *tree=editor.findChild<QTreeWidget *>(QStringLiteral("allLayers"));QVERIFY(tree);QCOMPARE(tree->topLevelItemCount(),1);
        editor.findChild<QPushButton *>(QStringLiteral("addText"))->click();QCOMPARE(stack->count(),1);QCOMPARE(tree->topLevelItemCount(),2);
        auto *content=editor.findChild<QPlainTextEdit *>(QStringLiteral("textContent"));content->setPlainText(QStringLiteral("TEST"));
        auto *stroke=editor.findChild<QCheckBox *>(QStringLiteral("textStroke"));QVERIFY(stroke);stroke->setChecked(true);
        QVERIFY(editor.document().textLayers[0].stroke);stack->undo();QVERIFY(!editor.document().textLayers[0].stroke);stack->redo();QVERIFY(editor.document().textLayers[0].stroke);
        QTest::keySequence(content,QKeySequence(QKeySequence::Undo));QVERIFY(!editor.document().textLayers[0].stroke);
        stack->redo();QVERIFY(editor.document().textLayers[0].stroke);
        const auto rendered=renderCover(editor.document());
        editor.findChild<QPushButton *>(QStringLiteral("duplicateLayer"))->click();QCOMPARE(editor.document().textLayers.size(),2);QCOMPARE(tree->topLevelItemCount(),3);
        stack->undo();QCOMPARE(editor.document().textLayers.size(),1);QCOMPARE(renderCover(editor.document()),rendered);
        stack->redo();QCOMPARE(editor.document().textLayers.size(),2);
        auto *topLayer = tree->topLevelItem(0);
        const QPersistentModelIndex layerIndex(tree->indexFromItem(topLayer));
        topLayer->setCheckState(2, Qt::Checked);
        QVERIFY(layerIndex.isValid());
        QVERIFY(editor.document().textLayers[1].locked);
        QVERIFY(!content->isEnabled());
        stack->undo();QVERIFY(!editor.document().textLayers[1].locked);QVERIFY(content->isEnabled());
        tree->topLevelItem(0)->setCheckState(1,Qt::Unchecked);QVERIFY(!editor.document().textLayers[1].visible);
        stack->undo();QVERIFY(editor.document().textLayers[1].visible);
        editor.findChild<QPushButton *>(QStringLiteral("deleteLayer"))->click();QCOMPARE(editor.document().textLayers.size(),1);
        stack->undo();QCOMPARE(editor.document().textLayers.size(),2);
        // Cross-type ordering changes the actual export, not just the list display.
        d.editableTextLayers=true;TextLayer text;text.text=QStringLiteral("X");text.fontSize=90;text.background=true;text.textBackground=Qt::green;text.z=2;d.textLayers.append(text);
        d.imageLayers[0].frame={0,0,1,1};editor.setDocument(d);
        const auto above=renderCover(editor.document());
        editor.findChild<QPushButton *>(QStringLiteral("layerDown"))->click();
        const auto below=renderCover(editor.document());QVERIFY(above!=below);QCOMPARE(below.pixelColor(300,450),QColor(Qt::red));
        stack->undo();QCOMPARE(renderCover(editor.document()),above);
        const auto snapshot=qEnvironmentVariable("DARKEYE_FEATURE_SNAPSHOT");
        if(!snapshot.isEmpty()) {
            editor.findChild<QCheckBox *>(QStringLiteral("textStroke"))->setChecked(true);
            editor.findChild<QCheckBox *>(QStringLiteral("textShadow"))->setChecked(true);
            QVERIFY(editor.grab().save(snapshot));QVERIFY(renderCover(editor.document()).save(snapshot+QStringLiteral(".cover.png")));
        }
    }
    void snapAlignAndGestureHistory() {
        CoverEditor editor;CoverDocument d;d.outputSize={600,900};d.editableImageLayers=true;
        QImage source(100,100,QImage::Format_RGB32);source.fill(Qt::red);auto layer=makeImageLayer(source,d.outputSize);layer.frame={.25,.25,.2,.2};d.imageLayers.append(layer);
        editor.setDocument(d);editor.setGuideLines({.4,.6});editor.resize(1100,900);editor.show();QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto *canvas=editor.findChild<QWidget *>(QStringLiteral("coverCanvas"));QVERIFY(canvas);
        QSizeF a(d.outputSize);a.scale(QSizeF(canvas->width()-48,canvas->height()-48),Qt::KeepAspectRatio);
        const QPointF origin((canvas->width()-a.width())/2,(canvas->height()-a.height())/2);
        const auto start=(origin+QPointF(.35*a.width(),.35*a.height())).toPoint();
        const auto end=start+QPoint(qRound(.15*a.width())-2,0);
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,start);QTest::mouseMove(canvas,end);QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,end);
        QVERIFY(qAbs(editor.document().imageLayers[0].frame.center().x()-.5)<.00001);
        QCOMPARE(editor.undoStack()->count(),1);editor.undoStack()->undo();QCOMPARE(editor.document().imageLayers[0].frame,layer.frame);
        editor.undoStack()->redo();
        auto *target=editor.findChild<QComboBox *>(QStringLiteral("alignTarget"));QVERIFY(target);target->setCurrentIndex(3);
        editor.findChild<QPushButton *>(QStringLiteral("align0"))->click();QVERIFY(qAbs(editor.document().imageLayers[0].frame.left()-.6)<.00001);
        const auto aligned=editor.document();editor.undoStack()->undo();QVERIFY(editor.document().imageLayers[0].frame!=aligned.imageLayers[0].frame);
        editor.undoStack()->redo();QCOMPARE(editor.document().imageLayers[0].frame,aligned.imageLayers[0].frame);
        editor.setDocument(d);editor.findChild<QCheckBox *>(QStringLiteral("snapLayers"))->setChecked(false);
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,start);QTest::mouseMove(canvas,end);QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,end);
        QVERIFY(qAbs(editor.document().imageLayers[0].frame.center().x()-.5)>.001);
    }
    void effectsSharePreviewAndExport() {
        CoverDocument d;d.outputSize={400,600};d.editableImageLayers=true;d.editableTextLayers=true;
        TextLayer text;text.text=QStringLiteral("封套\nTEST");text.fontSize=60;d.textLayers.append(text);
        const auto plain=renderCover(d);
        d.textLayers[0].stroke=true;d.textLayers[0].strokeColor=Qt::yellow;d.textLayers[0].strokeWidth=4;
        const auto stroke=renderCover(d);QVERIFY(stroke!=plain);
        d.textLayers[0].shadow=true;d.textLayers[0].shadowOffset={20,20};QVERIFY(renderCover(d)!=stroke);
        d.textLayers[0].background=true;d.textLayers[0].textBackground=Qt::green;
        d.textLayers[0].vertical=true;d.textLayers[0].rotation=25;
        QImage preview(d.outputSize,QImage::Format_ARGB32_Premultiplied);preview.fill(Qt::transparent);
        {QPainter painter(&preview);paintCover(painter,QRectF(QPointF(),QSizeF(d.outputSize)),d);}
        QCOMPARE(preview,renderCover(d));
        QTemporaryDir dir;QString error;QVERIFY2(saveCover(d,dir.filePath("effects.png"),&error),qPrintable(error));
        QCOMPARE(QImage(dir.filePath("effects.png")),renderCover(d).convertToFormat(QImage(dir.filePath("effects.png")).format()));
    }
    void propertiesFollowSingleSelection() {
        CoverEditor editor;CoverDocument d;d.outputSize={600,900};editor.setDocument(d);
        auto *properties=editor.findChild<QStackedWidget *>(QStringLiteral("selectionProperties"));QVERIFY(properties);
        QCOMPARE(properties->currentWidget()->objectName(),QStringLiteral("emptyProperties"));
        auto *addImage=editor.findChild<QPushButton *>(QStringLiteral("addImage"));
        auto *addText=editor.findChild<QPushButton *>(QStringLiteral("addText"));QVERIFY(addImage && addText);
        QVERIFY(!addImage->icon().isNull());QVERIFY(!addText->icon().isNull());
        QVERIFY(addImage->text().isEmpty());QVERIFY(addText->text().isEmpty());
        addText->click();QCOMPARE(properties->currentWidget()->objectName(),QStringLiteral("textProperties"));
        d.editableImageLayers=true;QImage image(20,20,QImage::Format_RGB32);image.fill(Qt::red);
        d.imageLayers.append(makeImageLayer(image,d.outputSize));editor.setDocument(d);
        QCOMPARE(properties->currentWidget()->objectName(),QStringLiteral("imageProperties"));
        QVERIFY(!properties->widget(2)->isVisible());
        addText->click();QCOMPARE(properties->currentWidget()->objectName(),QStringLiteral("textProperties"));
        QVERIFY(!properties->widget(1)->isVisible());
    }
    void unifiedCanvasDoesNotClipAtGuides() {
        SleeveDocument d;d.backWidth=120;d.spineWidth=20;d.frontWidth=120;d.height=180;
        d.unified=true;d.composition.outputSize=d.outputSize();d.composition.editableImageLayers=true;
        d.composition.editableTextLayers=true;
        QImage image(20,20,QImage::Format_RGB32);image.fill(Qt::red);
        auto layer=makeImageLayer(image,d.outputSize());layer.frame={.25,.25,.5,.5};d.composition.imageLayers.append(layer);
        TextLayer text;text.text=QStringLiteral("跨区域文字");text.center={.5,.2};text.fontSize=20;d.composition.textLayers.append(text);
        const auto rendered=renderSleeve(d);QCOMPARE(rendered,renderCover(d.composition));
        for (int x : {119,120,139,140}) QCOMPARE(rendered.pixelColor(x,90),QColor(Qt::red));
        SleeveEditor editor;editor.setDocument(d);
        auto *composition=editor.findChild<CoverEditor *>(QStringLiteral("sleeveComposition"));QVERIFY(composition);
        QCOMPARE(composition->document().imageLayers[0].frame,layer.frame);
        // Changing a guide's position without changing total size leaves the composition intact.
        d.backWidth=110;d.frontWidth=130;editor.setDocument(d);
        QCOMPARE(renderSleeve(editor.document()),rendered);
        QSignalSpy spy(&editor,&SleeveEditor::applyRequested);
        for(auto *button:editor.findChildren<QPushButton *>()) if(button->objectName()==QStringLiteral("sleeveApply"))button->click();
        QCOMPARE(spy.count(),1);QCOMPARE(qvariant_cast<QImage>(spy.first().first()),rendered);
    }
    void horizontalAndVerticalText() {
        TextLayer layer; layer.text=QStringLiteral("天地玄黄");layer.fontSize=40;
        const auto horizontal=textLayerRect(layer);
        layer.vertical=true;const auto vertical=textLayerRect(layer);
        QVERIFY(vertical.height()>vertical.width());
        QVERIFY(horizontal.width()>horizontal.height());
        layer.text=QStringLiteral("甲乙\n丙");const auto twoColumns=textLayerRect(layer);
        layer.text=QStringLiteral("甲乙");const auto oneColumn=textLayerRect(layer);
        QVERIFY(twoColumns.width()>oneColumn.width());
        QVERIFY(qAbs(twoColumns.height()-oneColumn.height())<3);
        layer.text=QStringLiteral("甲");
        QVERIFY(qAbs(oneColumn.height()-textLayerRect(layer).height()-layer.fontSize)<3);
        layer.text=QString::fromUtf8("é");QVERIFY(textLayerRect(layer).height()>0);
        layer.text=QStringLiteral("e");QVERIFY(textLayerRect(layer).height()>0);
        layer.text=QString::fromUtf8("😀");QVERIFY(textLayerRect(layer).height()>0);
        CoverEditor editor;CoverDocument d;d.outputSize={600,900};d.showImagePlaceholders=false;
        editor.setDocument(d);editor.resize(1000,950);editor.show();QVERIFY(QTest::qWaitForWindowExposed(&editor));
        editor.findChild<QPushButton *>(QStringLiteral("addText"))->click();
        editor.findChild<QPlainTextEdit *>(QStringLiteral("textContent"))->setPlainText(QStringLiteral("天地玄黄"));
        auto *mode=editor.findChild<QComboBox *>(QStringLiteral("textWritingMode"));QVERIFY(mode);mode->setCurrentIndex(1);
        QVERIFY(editor.document().textLayers[0].vertical);
        QCOMPARE(editor.document().textLayers[0].rotation,0.);
        auto *spacing=editor.findChild<QSpinBox *>(QStringLiteral("verticalTextSpacing"));QVERIFY(spacing);
        QVERIFY(spacing->isVisible());
        const auto originalBounds=textLayerRect(editor.document().textLayers[0]);
        spacing->setValue(20);
        QCOMPARE(editor.document().textLayers[0].verticalSpacing,20);
        QCOMPARE(textLayerRect(editor.document().textLayers[0]).height(),originalBounds.height()+60);
        spacing->setValue(-5);
        QCOMPARE(textLayerRect(editor.document().textLayers[0]).height(),originalBounds.height()-15);

        const auto position=editor.document().textLayers[0].center;
        auto *canvas=editor.findChild<QWidget *>(QStringLiteral("coverCanvas"));QVERIFY(canvas);
        const QPoint center(canvas->width()/2,canvas->height()/2);
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,center);
        QTest::mouseMove(canvas,center+QPoint(20,30));
        QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,center+QPoint(20,30));
        QVERIFY(editor.document().textLayers[0].center.y()>position.y());
        const auto snapshot=qEnvironmentVariable("DARKEYE_COVER_TEST_SNAPSHOT");
        if(!snapshot.isEmpty()) {QVERIFY(editor.grab().save(snapshot));QVERIFY(renderCover(editor.document()).save(snapshot+QStringLiteral(".cover.png")));}
        QImage preview(600,900,QImage::Format_ARGB32_Premultiplied);preview.fill(Qt::transparent);
        {QPainter p(&preview);paintCover(p,QRectF(0,0,600,900),editor.document());}
        QCOMPARE(preview,renderCover(editor.document()));
        const auto saved=editor.document();editor.setDocument(saved);QCOMPARE(mode->currentIndex(),1);
        const auto moved=editor.document().textLayers[0].center;
        mode->setCurrentIndex(0);QVERIFY(!editor.document().textLayers[0].vertical);
        QVERIFY(!spacing->isVisible());
        QCOMPARE(editor.document().textLayers[0].verticalSpacing,-5);
        const auto horizontalBounds=textLayerRect(editor.document().textLayers[0]);
        auto horizontalLayer=editor.document().textLayers[0];horizontalLayer.verticalSpacing=100;
        QCOMPARE(textLayerRect(horizontalLayer),horizontalBounds);

        QCOMPARE(editor.document().textLayers[0].center,moved);
        QCOMPARE(editor.document().textLayers[0].text,QStringLiteral("天地玄黄"));
    }
    void freeImagesMoveResizeCropAndRestore() {
        CoverEditor editor; CoverDocument d;d.outputSize={600,900};d.editableImageLayers=true;
        QImage source(200,100,QImage::Format_RGB32);source.fill(Qt::red);
        {QPainter p(&source);p.fillRect(100,0,100,100,Qt::blue);}
        d.imageLayers.append(makeImageLayer(source,d.outputSize,QStringLiteral("素材")));
        editor.setDocument(d);editor.resize(1000,900);editor.show();QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto *canvas=editor.findChild<QWidget *>(QStringLiteral("coverCanvas"));QVERIFY(canvas);
        const QPoint center(canvas->width()/2,canvas->height()/2);
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,center);
        QTest::mouseMove(canvas,center+QPoint(30,20));
        QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,center+QPoint(30,20));
        QVERIFY(editor.document().imageLayers[0].frame.x()>d.imageLayers[0].frame.x());
        const auto before=editor.document().imageLayers[0];
        QSizeF display(d.outputSize);display.scale(QSizeF(canvas->width()-48,canvas->height()-48),Qt::KeepAspectRatio);
        const QPointF topLeft((canvas->width()-display.width())/2,(canvas->height()-display.height())/2);
        const QPointF corners[]={before.frame.topLeft(),before.frame.topRight(),before.frame.bottomLeft(),before.frame.bottomRight()};
        for(int i=0;i<4;++i) {
            const auto point=(topLeft+QPointF(corners[i].x()*display.width(),corners[i].y()*display.height())).toPoint();
            QTest::mouseMove(canvas,point);
            QCOMPARE(canvas->cursor().shape(),i==0 || i==3?Qt::SizeFDiagCursor:Qt::SizeBDiagCursor);
        }
        QTest::mouseMove(canvas,center);
        QCOMPARE(canvas->cursor().shape(),Qt::OpenHandCursor);
        const auto screenCorner = [&](const QRectF &frame) {
            return (topLeft + QPointF(frame.right() * display.width(), frame.bottom() * display.height())).toPoint();
        };
        auto corner = screenCorner(before.frame);
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, corner);
        QTest::mouseMove(canvas, corner - QPoint(30, 15));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, corner - QPoint(30, 15));
        const auto shrunk = editor.document().imageLayers[0].frame;
        QVERIFY(shrunk.width() < before.frame.width());

        corner = screenCorner(shrunk);
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, corner);
        QTest::mouseMove(canvas, corner + QPoint(60, 30));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, corner + QPoint(60, 30));
        const auto resized = imageLayerRect(editor.document().imageLayers[0], d.outputSize);
        QCOMPARE(resized.size(), QSizeF(source.size()));
        auto *crop=editor.findChild<QPushButton *>(QStringLiteral("cropImage"));QVERIFY(crop);
        const auto cropBefore=editor.document();const int historyBeforeCrop=editor.undoStack()->count();
        crop->click();QVERIFY(!QApplication::activeModalWidget());
        const auto cropFrame=editor.document().imageLayers[0].frame;
        const auto cropPoint=[&](QPointF normalized){return (topLeft+QPointF(normalized.x()*display.width(),normalized.y()*display.height())).toPoint();};
        const auto edge=cropPoint(QPointF(cropFrame.left(),cropFrame.center().y()));
        const auto middle=cropPoint(cropFrame.center());
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,edge);
        QTest::mouseMove(canvas,middle);
        // The document and final renderer change before mouse release or confirmation.
        QVERIFY(qAbs(editor.document().imageLayers[0].crop.x()-.5)<.01);
        QVERIFY(editor.document().imageLayers[0].frame.width()<cropFrame.width());
        QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,middle);
        QCOMPARE(editor.document().imageLayers[0].crop.width(), qAbs(editor.document().imageLayers[0].crop.width()));
        QVERIFY(editor.document().imageLayers[0].frame.width() < cropFrame.width());
        const auto snapshot=qEnvironmentVariable("DARKEYE_CROP_SNAPSHOT");
        if(!snapshot.isEmpty())QVERIFY(editor.grab().save(snapshot));
        QCOMPARE(editor.document().imageLayers[0].image,source);
        const auto cropped=editor.document();const auto rendered=renderCover(cropped);
        const auto rect=imageLayerRect(cropped.imageLayers[0],cropped.outputSize);
        QCOMPARE(rendered.pixelColor(rect.center().toPoint()),QColor(Qt::blue));
        QCOMPARE(editor.undoStack()->count(),historyBeforeCrop);
        QTest::keyClick(canvas,Qt::Key_Return);
        QCOMPARE(editor.undoStack()->count(),historyBeforeCrop+1);
        editor.undoStack()->undo();QCOMPARE(editor.document().imageLayers[0].frame,cropBefore.imageLayers[0].frame);
        QCOMPARE(editor.document().imageLayers[0].crop,cropBefore.imageLayers[0].crop);
        editor.undoStack()->redo();QCOMPARE(editor.document().imageLayers[0].crop,cropped.imageLayers[0].crop);
        QVERIFY(editor.findChild<QPushButton *>(QStringLiteral("cropImage"))->isEnabled());
        crop->click();
        const auto current=editor.document().imageLayers[0].frame;
        const auto right=cropPoint(QPointF(current.right(),current.center().y()));
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,right);
        QTest::mouseMove(canvas,right-QPoint(20,0));
        QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,right-QPoint(20,0));
        QVERIFY(editor.document().imageLayers[0].crop!=cropped.imageLayers[0].crop);
        QTest::keyClick(canvas,Qt::Key_Escape);
        QCOMPARE(editor.document().imageLayers[0].crop,cropped.imageLayers[0].crop);
        QCOMPARE(editor.document().imageLayers[0].frame,cropped.imageLayers[0].frame);
        auto *reset=editor.findChild<QPushButton *>(QStringLiteral("resetImage"));QVERIFY(reset);reset->click();
        QCOMPARE(editor.document().imageLayers[0].crop,QRectF(0,0,1,1));
        const auto fitted=imageLayerRect(editor.document().imageLayers[0],d.outputSize);
        QCOMPARE(fitted.size(), QSizeF(600, 300));
        QCOMPARE(fitted.center(),QPointF(300,450));

        corner = screenCorner(editor.document().imageLayers[0].frame);
        const QPoint inward = corner - QPoint(12, 6);
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, corner);
        QTest::mouseMove(canvas, inward);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, inward);
        const auto afterFitDrag = imageLayerRect(editor.document().imageLayers[0], d.outputSize);
        QVERIFY(afterFitDrag.width() < fitted.width());
        QVERIFY(afterFitDrag.width() > fitted.width() * .9);

        auto *remove=editor.findChild<QPushButton *>(QStringLiteral("removeImage"));QVERIFY(remove);remove->click();
        const auto saved=editor.document();editor.setDocument(saved);QVERIFY(editor.document().imageLayers.isEmpty());
    }
    void cropCanvasAndImageComposition() {
        QImage source(200,100,QImage::Format_RGB32);source.fill(Qt::green);
        SleeveDocument d;d.backWidth=120;d.spineWidth=20;d.frontWidth=120;d.height=180;
        auto &panel=d.panels[1];panel.editableImageLayers=true;panel.showImagePlaceholders=false;
        auto layer=makeImageLayer(source,{20,180});layer.crop={.25,.25,.5,.5};layer.frame={-.5,.25,2,.5};panel.imageLayers.append(layer);
        const auto composite=renderSleeve(d);panel.outputSize={20,180};
        QCOMPARE(composite.copy(120,0,20,180),renderCover(panel));
        QCOMPARE(composite.pixelColor(119,90),d.panels[0].backgroundColor);
        QCOMPARE(composite.pixelColor(140,90),d.panels[2].backgroundColor);
    }
    void freeTextControlsAndDragging() {
        CoverEditor editor; CoverDocument d; d.outputSize = {600,900}; d.showImagePlaceholders = false;
        editor.setDocument(d); editor.resize(1000,900); editor.show(); QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto *add = editor.findChild<QPushButton *>(QStringLiteral("addText"));
        auto *remove = editor.findChild<QPushButton *>(QStringLiteral("removeText"));
        auto *content = editor.findChild<QPlainTextEdit *>(QStringLiteral("textContent"));
        auto *size = editor.findChild<QSpinBox *>(QStringLiteral("textSize"));
        auto *family = editor.findChild<QComboBox *>(QStringLiteral("textFont"));
        auto *canvas = editor.findChild<QWidget *>(QStringLiteral("coverCanvas"));
        QVERIFY(add && remove && content && size && family && canvas);
        add->click(); content->setPlainText(QStringLiteral("自由文字\n第二行")); size->setValue(60);
        QVERIFY(family->count() > 1); family->setCurrentIndex(1);
        QCOMPARE(editor.document().textLayers.size(),1);
        QCOMPARE(editor.document().textLayers[0].fontSize,60);
        QCOMPARE(editor.document().textLayers[0].fontFamily,family->currentData().toString());
        const auto before = editor.document();
        const QPoint center(canvas->width()/2,canvas->height()/2);
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,center);
        QTest::mouseMove(canvas,center+QPoint(30,40));
        QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,center+QPoint(30,40));
        QVERIFY(editor.document().textLayers[0].center.x() > before.textLayers[0].center.x());
        QVERIFY(editor.document().textLayers[0].center.y() > before.textLayers[0].center.y());
        QCOMPARE(editor.document().imageSlots[0].position,before.imageSlots[0].position);
        add->click(); QCOMPARE(editor.document().textLayers.size(),2);
        content->setPlainText(QStringLiteral("另一段文字"));
        QCOMPARE(editor.document().textLayers[0].text,QStringLiteral("自由文字\n第二行"));
        remove->click(); remove->click();
        QVERIFY(editor.document().textLayers.isEmpty());
        // Removed legacy layers must not reappear after switching entries.
        const auto saved = editor.document(); editor.setDocument(saved);
        QVERIFY(editor.document().textLayers.isEmpty());
    }
    void rotatedTextMatchesCompositeAndClipsToPanel() {
        SleeveDocument d; d.backWidth=120; d.spineWidth=30; d.frontWidth=120; d.height=180;
        for (auto &panel : d.panels) { panel.editableTextLayers=true; panel.showImagePlaceholders=false; }
        TextLayer layer; layer.text=QStringLiteral("Spine text"); layer.fontSize=20; layer.rotation=90;
        d.panels[1].textLayers.append(layer);
        const auto image=renderSleeve(d);
        auto panel=d.panels[1]; panel.outputSize={30,180};
        QCOMPARE(image.copy(120,0,30,180),renderCover(panel));
        layer.text=QStringLiteral("This text is much wider than the panel"); layer.rotation=0; layer.fontSize=100;
        d.panels[1].textLayers[0]=layer;
        const auto largeText=renderSleeve(d);
        QCOMPARE(largeText.copy(0,0,120,180),image.copy(0,0,120,180));
        QCOMPARE(largeText.copy(150,0,120,180),image.copy(150,0,120,180));
    }
    void sleeveSeamsAndPanelIsolation() {
        SleeveDocument d;
        QCOMPARE(d.outputSize(), QSize(2184,1468));
        QCOMPARE(panelRect(d, 0), QRectF(0, 0, 1035, 1468));
        QCOMPARE(panelRect(d, 1), QRectF(1035, 0, 114, 1468));
        QCOMPARE(panelRect(d, 2), QRectF(1149, 0, 1035, 1468));
        d.backWidth = 120; d.spineWidth = 15; d.frontWidth = 125; d.height = 180;
        const QColor colors[] = {Qt::red, Qt::green, Qt::blue};
        for (int i = 0; i < 3; ++i) d.panels[i].backgroundColor = colors[i];
        const auto image = renderSleeve(d);
        QCOMPARE(image.size(), QSize(260,180));
        // Every boundary pixel is covered exactly once, with no guide lines.
        for (int y : {0, 90, 179}) {
            QCOMPARE(image.pixelColor(119,y), colors[0]);
            QCOMPARE(image.pixelColor(120,y), colors[1]);
            QCOMPARE(image.pixelColor(134,y), colors[1]);
            QCOMPARE(image.pixelColor(135,y), colors[2]);
            QCOMPARE(image.pixelColor(259,y), colors[2]);
        }
        d.panels[1].title = QStringLiteral("书脊"); d.panels[1].subtitle = QStringLiteral("DEMO");
        const auto withSpineText = renderSleeve(d);
        QCOMPARE(withSpineText.copy(0,0,120,180), image.copy(0,0,120,180));
        QCOMPARE(withSpineText.copy(135,0,125,180), image.copy(135,0,125,180));
        QVERIFY(withSpineText.copy(120,0,15,180) != image.copy(120,0,15,180));
        QTemporaryDir dir; QString error;
        QVERIFY2(saveSleeve(d,dir.filePath("sleeve.png"),&error), qPrintable(error));
        QCOMPARE(QImage(dir.filePath("sleeve.png")).size(), d.outputSize());
        d.spineWidth = 0; QVERIFY(renderSleeve(d).isNull());
        d.spineWidth = 8192; QVERIFY(renderSleeve(d).isNull());
    }
    void sleeveEditorStartsWithWhiteCanvasAndRightTools() {
        SleeveEditor editor;
        auto *assets = new QWidget;
        assets->setFixedWidth(132);
        editor.addAssetStrip(assets);
        editor.resize(1200, 800);
        editor.show();
        const auto *canvas = editor.findChild<QWidget *>(QStringLiteral("coverCanvas"));
        QVERIFY(canvas);
        const auto canvasLeft = canvas->mapTo(&editor, QPoint()).x();
        const auto canvasRight = canvasLeft + canvas->width();
        QVERIFY(assets->isVisible());
        QVERIFY(assets->mapTo(&editor, QPoint(assets->width(), 0)).x() <= canvasLeft);
        for (const auto *name : {"addImage", "addText", "undoCover", "redoCover", "snapLayers",
                                 "showSleeveGuides", "sleeveBackground", "sleeveSettings", "sleeveApply"}) {
            const auto *tool = editor.findChild<QWidget *>(QString::fromLatin1(name));
            QVERIFY(tool && tool->isVisible());
            QVERIFY(tool->mapTo(&editor, QPoint()).x() >= canvasRight);
        }
        const auto document = editor.document();
        QCOMPARE(document.composition.backgroundColor, QColor(Qt::white));
        QCOMPARE(renderSleeve(document).pixelColor(0, 0), QColor(Qt::white));
    }
    void sleeveEditorPreservesIndependentPanelsAndAppliesComposite() {
        SleeveEditor editor; SleeveDocument d;
        d.panels[0].title = QStringLiteral("封底简介"); d.panels[1].title = QStringLiteral("书脊标题");
        d.panels[2].title = QStringLiteral("封面标题"); editor.setDocument(d);
        QVERIFY(editor.findChildren<QTabWidget *>().isEmpty());
        auto *composition = editor.findChild<CoverEditor *>(QStringLiteral("sleeveComposition")); QVERIFY(composition);
        QVERIFY(editor.document().unified);
        QCOMPARE(composition->document().textLayers.size(),3);
        QCOMPARE(composition->document().textLayers[0].text,d.panels[0].title);
        QCOMPARE(composition->document().textLayers[2].text,d.panels[2].title);
        QVERIFY(editor.findChildren<QSpinBox *>(QRegularExpression(QStringLiteral("sleeveDimension.*"))).isEmpty());
        auto *settings=editor.findChild<QPushButton *>(QStringLiteral("sleeveSettings"));QVERIFY(settings);
        QTimer::singleShot(0,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());QVERIFY(dialog);
            auto *width=dialog->findChild<QSpinBox *>(QStringLiteral("sleeveDimension1"));QVERIFY(width);
            width->setValue(200);QCOMPARE(editor.document().spineWidth,d.spineWidth);
            const auto snapshot=qEnvironmentVariable("DARKEYE_SETTINGS_SNAPSHOT");
            if(!snapshot.isEmpty())QVERIFY(dialog->grab().save(snapshot));
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        settings->click();
        QCOMPARE(editor.document().spineWidth,200);
        QCOMPARE(editor.document().composition.outputSize,QSize(2270,1468));
        composition->undoStack()->undo();QCOMPARE(editor.document().spineWidth,d.spineWidth);
        composition->undoStack()->redo();QCOMPARE(editor.document().spineWidth,200);
        QCOMPARE(editor.document().panels[0].title,d.panels[0].title);
        QTimer::singleShot(0,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());QVERIFY(dialog);
            auto *width=dialog->findChild<QSpinBox *>(QStringLiteral("sleeveDimension1"));QVERIFY(width);
            width->setValue(8192);QVERIFY(!dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled());
            dialog->findChild<QPushButton *>(QStringLiteral("restoreSleeveDimensions"))->click();
            QCOMPARE(width->value(),d.spineWidth);
            dialog->reject();
        });
        settings->click();QCOMPARE(editor.document().spineWidth,200);
        QSignalSpy spy(&editor,&SleeveEditor::applyRequested);
        for (auto *button : editor.findChildren<QPushButton *>())
            if (button->objectName() == QStringLiteral("sleeveApply")) button->click();
        QCOMPARE(spy.count(),1);
        QCOMPARE(qvariant_cast<QImage>(spy.first().first()), renderSleeve(editor.document()));
    }
    void cropAndLayout() {
        CoverDocument d; d.outputSize = {120, 180}; d.layout = Layout::Split;
        d.imageSlots[0].image = QImage(200,100,QImage::Format_RGB32); d.imageSlots[0].image.fill(Qt::red);
        d.imageSlots[1].image = QImage(100,200,QImage::Format_RGB32); d.imageSlots[1].image.fill(Qt::blue);
        const auto image = renderCover(d);
        QCOMPARE(image.size(), d.outputSize);
        QCOMPARE(image.pixelColor(60,40), QColor(Qt::red));
        QCOMPARE(image.pixelColor(60,140), QColor(Qt::blue));
        d.layout = Layout::Inset;
        const auto inset = renderCover(d);
        QCOMPARE(inset.pixelColor(90,40), QColor(Qt::blue));
        QCOMPARE(inset.pixelColor(20,40), QColor(Qt::red));
        ImageSlot slot; slot.image = QImage(200,100,QImage::Format_RGB32);
        slot.position = {0,0}; const QRectF frame(0,0,100,100);
        QCOMPARE(imageRect(slot,frame), QRectF(0,0,200,100));
        slot.position = {1,1}; QCOMPARE(imageRect(slot,frame), QRectF(-100,0,200,100));
        slot.zoom = 2; QVERIFY(imageRect(slot,frame).contains(frame));
    }
    void previewMatchesExportAndAtomicSave() {
        CoverDocument d; d.outputSize = {300,450}; d.title = QStringLiteral("测试标题"); d.subtitle = QStringLiteral("DEMO-001");
        d.imageSlots[0].image = QImage(200,100,QImage::Format_RGB32); d.imageSlots[0].image.fill(Qt::green);
        QImage preview(300,450,QImage::Format_ARGB32_Premultiplied); preview.fill(Qt::black);
        { QPainter painter(&preview); paintCover(painter, QRectF(0,0,300,450), d); }
        QCOMPARE(preview, renderCover(d));
        QTemporaryDir dir; QString error; const auto path = dir.filePath("cover.png");
        QVERIFY2(saveCover(d,path,&error), qPrintable(error));
        QCOMPARE(QImage(path), renderCover(d).convertToFormat(QImage(path).format()));
        d.outputSize = {9000,9000}; QVERIFY(!saveCover(d,path,&error));
        QCOMPARE(QImage(path).size(), QSize(300,450));
        QVERIFY(!saveCover(CoverDocument{},dir.filePath("missing/cover.png"),&error));
    }
    void editorDeliversImageWithoutPersistence() {
        CoverEditor editor; CoverDocument d;
        d.imageSlots[0].image = QImage(100,100,QImage::Format_RGB32); d.imageSlots[0].image.fill(Qt::yellow);
        d.title = QStringLiteral("条目标题"); editor.setDocument(d);
        QSignalSpy spy(&editor, &CoverEditor::applyRequested);
        QPushButton *apply = nullptr;
        for (auto *button : editor.findChildren<QPushButton *>())
            if (button->text() == QStringLiteral("应用到当前条目")) apply = button;
        QVERIFY(apply); apply->click(); QCOMPARE(spy.count(),1);
        QCOMPARE(qvariant_cast<QImage>(spy.first().first()), renderCover(d));
    }

    void upscaleSettingsUseDataDirectoryIni()
    {
        QTemporaryDir dataDirectory;
        QVERIFY(dataDirectory.isValid());
        const auto previousDirectory = qgetenv("DARKEYE_DATA_DIR");
        const auto previousUrl = qgetenv("DARKEYE_SR_URL");
        const auto restoreEnvironment = qScopeGuard([&] {
            qputenv("DARKEYE_DATA_DIR", previousDirectory);
            if (previousUrl.isNull())
                qunsetenv("DARKEYE_SR_URL");
            else
                qputenv("DARKEYE_SR_URL", previousUrl);
        });
        QVERIFY(qputenv("DARKEYE_DATA_DIR", QFile::encodeName(dataDirectory.path())));
        qunsetenv("DARKEYE_SR_URL");

        const auto urlKey = QStringLiteral("coverMaker/srUrl");
        const auto timeoutKey = QStringLiteral("coverMaker/srResponseTimeoutSeconds");
        const auto executableKey = QStringLiteral("coverMaker/srExecutable");
        const auto autoStartKey = QStringLiteral("coverMaker/srAutoStart");
        const auto oldUrl = QStringLiteral("http://192.168.0.10:8443/v1/upscale");
        QSettings legacy;
        legacy.setValue(urlKey, oldUrl);
        legacy.setValue(timeoutKey, 90);
        legacy.setValue(executableKey, QStringLiteral("old-srkit"));
        legacy.setValue(autoStartKey, true);

        QCOMPARE(UpscaleClient::configuredUrl(), QStringLiteral("http://127.0.0.1:8443/v1/upscale"));
        QCOMPARE(UpscaleClient::responseTimeoutSeconds(), 120);
        QVERIFY(UpscaleService::executable().isEmpty());
        QVERIFY(!UpscaleService::autoStart());

        const auto url = QStringLiteral("http://127.0.0.1:8444/v1/upscale");
        const auto executable = QStringLiteral("srkit");
        QSettings ini(dataDirectory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        ini.setValue(urlKey, url);
        QCOMPARE(UpscaleClient::configuredUrl(), url);

        UpscaleClient::setConfiguredUrl(oldUrl);
        UpscaleClient::setResponseTimeoutSeconds(45);
        UpscaleService::setExecutable(executable);
        UpscaleService::setAutoStart(true);
        ini.sync();
        QCOMPARE(ini.value(urlKey).toString(), oldUrl);
        QCOMPARE(ini.value(timeoutKey).toInt(), 45);
        QCOMPARE(ini.value(executableKey).toString(), executable);
        QCOMPARE(ini.value(autoStartKey).toBool(), true);
        QCOMPARE(UpscaleClient::responseTimeoutSeconds(), 45);
        QCOMPARE(UpscaleService::executable(), executable);
        QVERIFY(UpscaleService::autoStart());
    }
};
QTEST_MAIN(CoverMakerTest)
#include "CoverMakerTest.moc"
