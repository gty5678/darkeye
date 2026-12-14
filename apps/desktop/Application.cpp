#include "CaptureCoordinator.h"
#include "Application.h"

#include "app/LogService.h"
#include "app/Resources.h"
#include "crawler/ManagedCollector.h"
#include "cover_maker/UpscaleService.h"
#include "database/repositories/WorkRepository.h"
#include "darkeye_ui/components/ColorWheel.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "http/LocalApiServer.h"
#include "MainWindow.h"
#include "PeopleSeedDownload.h"
#include "graph_view/ForceViewRhiWidget.h"
#include "dvd_scene/DvdSceneWidget.h"
#include "dvd_scene/DvdModelAsset.h"
#include "services/UpdateService.h"
#include "services/LlamaRuntime.h"

#include <QColor>
#include <QCoreApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QIcon>
#ifdef Q_OS_WIN
#include <QIconEngine>
#endif
#include <QMessageBox>
#include <QFileInfo>
#include <QProcess>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QSplashScreen>
#include <QSurfaceFormat>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace darkeye {

namespace
{

const auto logoPath = QStringLiteral(":/icons/logo.svg");

#ifdef Q_OS_WIN
class WindowsWindowIconEngine final : public QIconEngine
{
public:
    WindowsWindowIconEngine(const QIcon &captionIcon, const QIcon &shellIcon)
        : m_captionIcon(captionIcon), m_shellIcon(shellIcon)
    {
    }

    // Qt paints the expanded title bar directly and requests pixmaps for native window icons.
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        m_captionIcon.paint(painter, rect, Qt::AlignCenter, mode, state);
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return m_shellIcon.pixmap(size, 1.0, mode, state);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        return m_shellIcon.pixmap(size, scale, mode, state);
    }

    QIconEngine *clone() const override
    {
        return new WindowsWindowIconEngine(m_captionIcon, m_shellIcon);
    }

private:
    QIcon m_captionIcon;
    QIcon m_shellIcon;
};
#endif

QString currentIsoWeek()
{
    int year = 0;
    const int week = QDate::currentDate().weekNumber(&year);
    return QStringLiteral("%1-%2").arg(year).arg(week, 2, 10, QLatin1Char('0'));
}

} // namespace

Application::Application(int &argc, char **argv)
    : m_application(argc, argv), m_themeService(m_application)
{
    initializeResources();
    configureIdentity();
    QString argumentError;
    if (!settings::Paths::configureFromArguments(m_application.arguments(), &argumentError)) {
        qCritical().noquote() << argumentError;
        m_startupExitCode = 2;
        return;
    }
    m_paths = settings::Paths();
    const auto appSettings = settings::app(m_paths.settingsFile());
    const QString &locale = appSettings.interfaceLanguage;
    m_application.setProperty(settings::activeInterfaceLocaleProperty, locale);
    if (m_translator.load(QStringLiteral(":/i18n/darkeye_") + locale + QStringLiteral(".qm"))) {
        m_application.installTranslator(&m_translator);
    } else {
        qWarning() << "Could not load interface translations for" << locale;
    }
    ThemeService::setColorMode(appSettings.colorMode == QStringLiteral("SRGB")
                                   ? QColorSpace::SRgb : QColorSpace::DisplayP3);
#ifdef Q_OS_MACOS
    // Cocoa takes the backing surface's color space when creating the window.
    auto format = QSurfaceFormat::defaultFormat();
    format.setColorSpace(QColorSpace(ThemeService::colorMode()));
    QSurfaceFormat::setDefaultFormat(format);
#endif
    QIcon windowIcon(logoPath);
#ifdef Q_OS_WIN
    // Use the same small and large icon images as the Windows executable.
    const QIcon windowsIcon(QStringLiteral(":/icons/logo.ico"));
    if (!windowsIcon.availableSizes().isEmpty())
        windowIcon = windowsIcon;
#endif
    m_application.setWindowIcon(windowIcon);
    const QPixmap logo(logoPath);
    m_splash = std::make_unique<QSplashScreen>(logo);
    m_splash->setAttribute(Qt::WA_TranslucentBackground);
    m_splash->setObjectName(QStringLiteral("startupSplash"));
    m_splash->setEnabled(false);
    m_splash->show();
    reportStartupStatus(QCoreApplication::translate("Darkeye", "正在准备运行环境"));

    QString errorMessage;
    if (!m_paths.ensureRuntimeDirectories(&errorMessage) || !settings::ensureDefaults(&errorMessage)) {
        m_startupExitCode = failStartup(QCoreApplication::translate("Darkeye", "Darkeye 启动失败"), errorMessage);
        return;
    }

    LogService::initialize(m_paths.logFile());
    qInfo() << "Darkeye C++ starting" << QCoreApplication::applicationVersion();
    qInfo() << "Runtime mode:" << (m_paths.isPortable() ? "portable" : "standard");
    qInfo() << "Runtime data directory:" << m_paths.dataDirectory();
    qInfo() << "Configuration directory:" << m_paths.configDirectory();
    qInfo() << "AV wiki directory:" << m_paths.wikiDirectory();
    qInfo() << "Public database:" << m_paths.publicDatabase();
}

int Application::failStartup(const QString &title, const QString &error)
{
    m_splash.reset();
    qCritical().noquote() << title << error;
    QMessageBox::critical(nullptr, title, error);
    return 1;
}

void Application::reportStartupStatus(const QString &text)
{
    qInfo().noquote() << "[startup]" << text;
    if (m_splash) {
        m_splash->showMessage(text);
        m_application.processEvents(QEventLoop::ExcludeUserInputEvents);
    }
}

int Application::run()
{
    if (m_startupExitCode != 0)
        return m_startupExitCode;
    if (m_runStarted)
        return 1;
    m_runStarted = true;
    QString errorMessage;
    const bool firstLibrary = !QFileInfo::exists(m_paths.publicDatabase());
    reportStartupStatus(QCoreApplication::translate("Darkeye", "正在初始化数据库"));
    if (!m_databaseManager.initialize(m_paths, &errorMessage))
        return failStartup(QCoreApplication::translate("Darkeye", "Darkeye 数据库错误"), errorMessage);
    reportStartupStatus(QCoreApplication::translate("Darkeye", "正在加载样式"));
    applyInitialTheme();
    if (firstLibrary && DatabaseManager::peopleLibraryEmpty(m_databaseManager.publicConnection().database())) {
        m_splash->hide();
        QMessageBox choice(QMessageBox::Question,
                           QCoreApplication::translate("Darkeye", "初始人物资料"),
                           QCoreApplication::translate("Darkeye", "要下载初始男女优资料和头像吗？稍后也可以从人物页下载。"),
                           QMessageBox::NoButton);
        auto *download = choice.addButton(QCoreApplication::translate("Darkeye", "下载初始人物资料"),
                                          QMessageBox::AcceptRole);
        auto *skip = choice.addButton(QCoreApplication::translate("Darkeye", "从空白开始"),
                                      QMessageBox::RejectRole);
        choice.setDefaultButton(skip);
        choice.setEscapeButton(skip);
        choice.exec();
        if (choice.clickedButton() == download)
            downloadInitialPeople(m_databaseManager.publicConnection().database(), m_paths);
        m_splash->show();
    }
    reportStartupStatus(QCoreApplication::translate("Darkeye", "主窗口加载"));
    m_runtime = std::make_unique<DesktopRuntime>(m_databaseManager.publicConnection().database(),
                                                 m_databaseManager.privateConnection().database(), m_paths);
    m_mainWindow = std::make_unique<MainWindow>(
        m_themeService, m_databaseManager.publicConnection().database(),
        m_databaseManager.privateConnection().database(), m_paths, nullptr, m_runtime.get());
#ifdef Q_OS_WIN
    m_mainWindow->setWindowIcon(QIcon(new WindowsWindowIconEngine(QIcon(logoPath), m_application.windowIcon())));
#endif
    m_localApiServer = std::make_unique<LocalApiServer>(
        [works = WorkRepository(m_databaseManager.publicConnection().database())](
            const QStringList &normalizedSerials, QString *error)
        {
            return works.existingSerials(normalizedSerials, error);
        });
    m_mainWindow->setLocalApiServer(*m_localApiServer);
    reportStartupStatus(QCoreApplication::translate("Darkeye", "正在预热图形引擎"));
    showMainWindowWithGraphicsPrewarm();
    m_splash->finish(m_mainWindow.get());
    m_splash.reset();
    reportStartupStatus(QStringLiteral("主窗口已显示，后台初始化继续进行"));
    QTimer::singleShot(0, &m_application, [this] { startBackgroundServices(); });
    return m_application.exec();
}

void Application::showMainWindowWithGraphicsPrewarm()
{
    // Render small native DVD and ForceView scenes during startup.
    // Keep both QRhi users in the top-level widget tree long enough to submit
    // real frames so the first visible shelf/graph page does not initialize the
    // graphics stack on the user's click.
    auto *pageStack = m_mainWindow->centralWidget();
    // Attach the populated subtree in one step. If the main window already
    // has a native surface, Qt checks for RHI widgets during reparenting.
    bool graphFrameSubmitted = false;
    auto prewarm = std::make_unique<QWidget>();
    prewarm->setAttribute(Qt::WA_TransparentForMouseEvents);
    prewarm->setGeometry(0, 0, 240, 248);

    auto *layout = new QVBoxLayout(prewarm.get());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *dvdPrewarm = new dvd_scene::DvdSceneWidget(prewarm.get());
    dvdPrewarm->setFixedHeight(48);
    render3d::GltfLoader loader;
    const auto model=dvd_scene::loadDvdModel(loader);
    if(model && dvdPrewarm->setModel(model.asset))
        dvdPrewarm->setItems({{QStringLiteral("prewarm"), {}, QStringLiteral("DVD"), 0, false, false, {}}});
    layout->addWidget(dvdPrewarm);

    auto *graphPrewarm = new ForceViewRhiWidget(prewarm.get());
    layout->addWidget(graphPrewarm);
    graphPrewarm->setGraph(
        1, {}, {0.0f, 0.0f}, {QStringLiteral("prewarm")},
        {QStringLiteral("prewarm")}, {4.0f}, {QColor(QStringLiteral("#808080"))});
    QObject::connect(graphPrewarm, &ForceViewRhiWidget::firstFrameSubmitted,
                     graphPrewarm,
                     [&graphFrameSubmitted] { graphFrameSubmitted = true; });
    prewarm->setParent(pageStack);
    prewarm->move(0, 0);
    prewarm->show();
    prewarm->lower();
    m_mainWindow->showInitial();
    for (int frame = 0; frame < 10; ++frame) {
        m_application.processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(16);
    }
    if (!graphFrameSubmitted) {
        qWarning() << "Graph renderer prewarm did not submit a frame";
    }
}

Application::~Application()
{
    if (m_localApiServer) m_localApiServer->stop();
    if (m_runtime) m_runtime->capture.stop();
    if (m_mainWindow) collectorRuntime().stop();
    stopLlamaServer();
    m_localApiServer.reset();
    m_mainWindow.reset();
    m_runtime.reset();
    qInfo() << "Darkeye C++ stopped";
    LogService::shutdown();
}

void Application::startBackgroundServices()
{
    reportStartupStatus(QStringLiteral("正在后台启动本地 API 服务"));
    QString errorMessage;
    if (!m_localApiServer->start(56789, &errorMessage))
        qWarning() << "Local HTTP API did not start:" << errorMessage;
    else
    {
        qInfo() << "Local HTTP API listening on 127.0.0.1:" << m_localApiServer->port();
        reportStartupStatus(QStringLiteral("本地 API 服务已启动"));
    }
    QTimer::singleShot(900, &m_application, [this] { startCollector(); });
    QTimer::singleShot(1200, &m_application, [this] { startLlamaServer(); });
    QTimer::singleShot(1500, &m_application, [] {
        if (cover_maker::UpscaleService::autoStart())
            cover_maker::UpscaleService::instance().start();
    });
    QTimer::singleShot(2000, &m_application, [this] { checkForUpdatesAutomatically(); });
}

void Application::startCollector()
{
    const CrawlerSettings crawlerSettings = settings::crawler();
    if (!crawlerSettings.autoStartCollector) return;
    if (crawlerSettings.collectorExecutable.trimmed().isEmpty()) {
        reportStartupStatus(QStringLiteral("采集器自启动已跳过：未配置可执行文件"));
        return;
    }
    reportStartupStatus(QStringLiteral("正在后台启动采集器服务"));
    QString errorMessage;
    if (!collectorRuntime().start(crawlerSettings.collectorExecutable, &errorMessage)) {
        qWarning() << "Collector did not start:" << errorMessage;
        reportStartupStatus(QStringLiteral("采集器自启动失败：%1").arg(errorMessage));
    } else {
        reportStartupStatus(QStringLiteral("采集器服务已启动"));
    }
}

void Application::startLlamaServer()
{
    const TranslationSettings translation = settings::translation();
    const LlamaCppSettings &llama = translation.llama;
    if (!llama.autoStart) return;
    if (llama.serverExecutable.trimmed().isEmpty() || llama.modelPath.trimmed().isEmpty()) {
        qWarning() << "llama-server auto start skipped: executable or model is not configured";
        return;
    }
    reportStartupStatus(QStringLiteral("正在后台启动 llama 服务"));
    auto &runtime = get_llama_runtime();
    QObject::connect(&runtime, &LlamaRuntime::statusChanged, &m_application,
                     [this](const QString &status) {
        reportStartupStatus(QStringLiteral("llama 服务：%1").arg(status));
    });
    const QString error = runtime.start(llama);
    if (!error.isEmpty())
        reportStartupStatus(QStringLiteral("llama 自启动失败：%1").arg(error));
}

void Application::checkForUpdatesAutomatically()
{
    AppSettings appSettings = settings::app();
    if (!appSettings.update.checkAndNotify)
        return;

    const QString week = currentIsoWeek();
    if (appSettings.update.lastAutoCheckWeek == week)
        return;

    // Persist the attempt before issuing the request. This matches the Python
    // client's once-per-week policy and avoids a network failure delaying startup
    // with another check on every launch.
    appSettings.update.lastAutoCheckWeek = week;
    settings::saveApp(appSettings);

    auto *service = new UpdateService(&m_application);
    QObject::connect(service, &UpdateService::finished, &m_application,
                     [this, service](const utils::UpdateCheckResult &result)
                     {
                service->deleteLater();
                if (!result.success) {
                    qWarning() << "Automatic update check failed:" << result.message;
                    return;
                }
                if (!result.updateAvailable || m_mainWindow == nullptr
                    || !settings::app().update.checkAndNotify)
                    return;

                const QString prompt = result.message
                    + QCoreApplication::translate("Darkeye", "\n\n是否立即更新？软件将退出以完成更新。");
                if (QMessageBox::question(m_mainWindow.get(), QCoreApplication::translate("Darkeye", "发现新版本"), prompt,
                                          QMessageBox::Yes | QMessageBox::No,
                                          QMessageBox::Yes) != QMessageBox::Yes)
                    return;
                QString error;
                if (!UpdateService::launchUpdater(&error)) {
                    QMessageBox::critical(m_mainWindow.get(), QCoreApplication::translate("Darkeye", "更新失败"),
                                          error);
                    return;
                }
                QCoreApplication::quit();
                     });
    service->check(UpdateService::manifestUrl(), QStringLiteral(DARKEYE_VERSION));
}

void Application::stopLlamaServer()
{
    get_llama_runtime().stop();
}

void Application::configureIdentity()
{
    QCoreApplication::setOrganizationName(QStringLiteral("Darkeye"));
    QCoreApplication::setApplicationName(QStringLiteral("Darkeye"));
    QCoreApplication::setApplicationVersion(QStringLiteral(DARKEYE_VERSION));
}

void Application::applyInitialTheme()
{
    const AppSettings appSettings = settings::app(m_paths.settingsFile());
    auto primary = OklchColor::fromString(appSettings.customPrimaryOklch);
    if (!primary) primary = OklchColor::fromHex(appSettings.customPrimary, ThemeTokens::defaultColorSpace);
    m_themeService.setTheme(ThemeService::fromSettings(appSettings.themeId),
                            primary ? primary->hex(ThemeService::colorMode()) : QString());
}

} // namespace darkeye
