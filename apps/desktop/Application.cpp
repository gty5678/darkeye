#include "CaptureCoordinator.h"
#include "Application.h"
#include "FontDownload.h"

#include "app/LogService.h"
#include "app/Resources.h"
#include "crawler/ManagedCollector.h"
#include "cover_maker/UpscaleService.h"
#include "database/DatabaseMaintenanceService.h"
#include "database/repositories/WorkRepository.h"
#include "darkeye_ui/components/ColorWheel.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "http/LocalApiServer.h"
#include "MainWindow.h"
#include "PeopleSeedDownload.h"
#include "graph_view/ForceViewRhiWidget.h"
#include "motion/Motion.h"
#include "render3d/RhiSceneWidget.h"
#include "dvd_scene/DvdSceneWidget.h"
#include "dvd_scene/DvdModelAsset.h"
#include "services/external/UpdateService.h"
#include "services/external/LlamaRuntime.h"

#include <QColor>
#include <QCoreApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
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
#include <QRhiWidget>
#include <QSettings>
#include <QStackedWidget>
#include <QSplashScreen>
#include <QSurfaceFormat>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <functional>

namespace darkeye {

namespace
{

const auto logoPath = QStringLiteral(":/icons/logo.svg");
constexpr int startupSplashDelayMs = 16;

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

// Watches the native window for its first expose without polling the GUI thread.
class MainWindowExposeObserver final : public QObject
{
public:
    MainWindowExposeObserver(QWindow *window, std::function<void()> callback)
        : QObject(window), m_window(window), m_callback(std::move(callback))
    {
        window->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_window && event->type() == QEvent::Expose && m_window->isVisible()) {
            const auto callback = std::move(m_callback);
            m_callback = {};
            if (callback) callback();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QPointer<QWindow> m_window;
    std::function<void()> m_callback;
};

QString currentIsoWeek()
{
    int year = 0;
    const int week = QDate::currentDate().weekNumber(&year);
    return QStringLiteral("%1-%2").arg(year).arg(week, 2, 10, QLatin1Char('0'));
}

int environmentMilliseconds(const char *name, int fallback, int minimum)
{
    bool ok = false;
    const int value = qEnvironmentVariableIntValue(name, &ok);
    return ok ? std::max(minimum, value) : fallback;
}

} // namespace

Application::Application(int &argc, char **argv)
    : m_application(argc, argv), m_themeService(m_application)
{
    initializeResources();
    configureIdentity();
    // Startup stages between the first-launch prompt and the main window have
    // no visible window; closing the prompt must not terminate the process.
    m_application.setQuitOnLastWindowClosed(false);
    QString argumentError;
    if (!settings::Paths::configureFromArguments(m_application.arguments(), &argumentError)) {
        qCritical().noquote() << argumentError;
        m_startupExitCode = 2;
        return;
    }
    m_paths = settings::Paths();
    m_startupSplashThresholdMs = environmentMilliseconds(
        "DARKEYE_STARTUP_SPLASH_THRESHOLD_MS", 800, 0);
    m_prewarmTimeoutMs = environmentMilliseconds(
        "DARKEYE_PREWARM_TIMEOUT_MS", 2000, 1);
    m_testStartupDelayMs = environmentMilliseconds(
        "DARKEYE_STARTUP_TEST_DELAY_MS", 0, 0);
    m_testStartupDelayMs = std::min(m_testStartupDelayMs, 10000);

    const auto appSettings = settings::app(m_paths.settingsFile());
    motion::Motion::setLevel(motion::Motion::fromSettings(appSettings.motionLevel));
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
    // Load the bundle artwork directly so the Dock doesn't reuse a cached icon.
    const QIcon dockIcon(QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/logo.icns"));
    if (!dockIcon.availableSizes().isEmpty())
        m_application.setWindowIcon(dockIcon);
#else
    QIcon windowIcon(logoPath);
#ifdef Q_OS_WIN
    // Use the same small and large icon images as the Windows executable.
    const QIcon windowsIcon(QStringLiteral(":/icons/logo.ico"));
    if (!windowsIcon.availableSizes().isEmpty())
        windowIcon = windowsIcon;
#endif
    m_application.setWindowIcon(windowIcon);
#endif
    m_constructNs = m_constructClock.nsecsElapsed();
    m_timings.constructMs = m_constructNs / 1000000;
}

int Application::failStartup(const QString &title, const QString &error)
{
    destroyStartupSplash();
    qCritical().noquote() << title << error;
    QMessageBox::critical(nullptr, title, error);
    m_startupFailed = true;
    return 1;
}

void Application::failStage(int exitCode)
{
    m_startupExitCode = exitCode;
    QTimer::singleShot(0, &m_application, [this, exitCode] { m_application.exit(exitCode); });
}

void Application::reportStartupStatus(const QString &text)
{
    qInfo().noquote() << "[startup]" << text;
    updateStartupStatus(text);
}

void Application::updateStartupStatus(const QString &status)
{
    if (m_splash && m_splash->isVisible() && m_splash->message() != status)
        m_splash->showMessage(status);
}

void Application::showStartupSplash(const QString &status)
{
    double creationMs = 0.0;
    if (!m_splash) {
        QElapsedTimer creation;
        creation.start();
        const QPixmap logo(logoPath);
        m_splash = std::make_unique<QSplashScreen>(logo);
        m_splash->setAttribute(Qt::WA_TranslucentBackground);
        m_splash->setObjectName(QStringLiteral("startupSplash"));
        m_splash->setEnabled(false);
        creationMs = double(creation.nsecsElapsed()) / 1e6;
        if (creationMs >= 50.0)
            qInfo().noquote() << QStringLiteral("[startup-timing] splashCreationMs=%1").arg(creationMs, 0, 'f', 1);
    }
    m_splash->showMessage(status);
    QElapsedTimer showTimer;
    showTimer.start();
    if (!m_splash->isVisible()) m_splash->show();
    const double showMs = double(showTimer.nsecsElapsed()) / 1e6;
    m_splashDisplayWaitMs += qRound64(creationMs + showMs);
    if (showMs >= 20.0)
        qInfo().noquote() << QStringLiteral("[startup-timing] splashShowMs=%1").arg(showMs, 0, 'f', 1);
    m_splashShown = true;
    m_timings.splashShown = true;
}

void Application::paintStartupSplashNow(const QString &status)
{
    // Only used before a known blocking path where the event loop cannot run
    // (database creation/migration). User input is excluded because the main
    // window does not exist yet.
    showStartupSplash(status);
    m_splash->repaint();
    m_application.processEvents(QEventLoop::ExcludeUserInputEvents);
}

void Application::destroyStartupSplash()
{
    m_splash.reset();
}

void Application::finishStartupSplash(QWidget *window)
{
    if (!m_splash) return;
    if (m_splash->isVisible()) m_splash->finish(window);
    m_splash.reset();
}

bool Application::beginStage(const QString &status, bool predictedSlow)
{
    if (m_loggedStageStatus != status) {
        qInfo().noquote() << "[startup]" << status;
        m_loggedStageStatus = status;
    }
    if (m_splash && m_splash->isVisible()) {
        if (m_splash->message() != status) m_splash->showMessage(status);
        return false;
    }
    if (!predictedSlow && decisionStartupElapsedMs() < m_startupSplashThresholdMs)
        return false;
    showStartupSplash(status);
    return true;
}

void Application::scheduleStage(void (Application::*stage)(), int delayMs)
{
    QTimer::singleShot(delayMs, &m_application, [this, stage] {
        if (m_startupFailed) return;
        (this->*stage)();
    });
}

qint64 Application::activeStartupElapsedMs() const
{
    const qint64 constructedMs = m_constructNs > 0 ? m_constructNs / 1000000 : 0;
    const qint64 stagedNs = m_startupClock.isValid() ? m_startupClock.nsecsElapsed() : 0;
    return constructedMs + (stagedNs - m_excludedWaitMs * 1000000) / 1000000;
}

qint64 Application::decisionStartupElapsedMs() const
{
    // Time spent inside QSplashScreen::show() itself must not make every later
    // stage look slow enough to show the splash again (notably on macOS).
    return std::max<qint64>(0, activeStartupElapsedMs() - m_splashDisplayWaitMs);
}

void Application::logPhase(const char *phase, qint64 durationNs, const QString &detail)
{
    const double durationMs = double(durationNs) / 1e6;
    qInfo().noquote() << QStringLiteral("[startup-timing] phase=%1 durationMs=%2 atMs=%3%4")
                             .arg(QString::fromLatin1(phase))
                             .arg(durationMs, 0, 'f', 1)
                             .arg(activeStartupElapsedMs())
                             .arg(detail.isEmpty() ? QString() : QStringLiteral(" ") + detail);
}

void Application::logSummary(const char *reason)
{
    if (m_summaryLogged) return;
    m_summaryLogged = true;
    if (!m_logInitialized) return;
    m_timings.totalMs = m_timings.interactiveMs >= 0 ? m_timings.interactiveMs
                                                      : activeStartupElapsedMs();
    auto field = [](qint64 value) {
        return value < 0 ? QStringLiteral("-") : QString::number(value);
    };
    QStringList fields = {
        QStringLiteral("reason=%1").arg(QString::fromLatin1(reason)),
        QStringLiteral("scenario=%1").arg(m_timings.scenario.isEmpty() ? QStringLiteral("unknown")
                                                                        : m_timings.scenario),
        QStringLiteral("totalMs=%1").arg(m_timings.totalMs),
        QStringLiteral("constructMs=%1").arg(field(m_timings.constructMs)),
        QStringLiteral("runtimeEnvironmentMs=%1").arg(field(m_timings.runtimeEnvironmentMs)),
        QStringLiteral("databaseMs=%1").arg(field(m_timings.databaseMs)),
        QStringLiteral("themeMs=%1").arg(field(m_timings.themeMs)),
        QStringLiteral("firstLaunchPromptMs=%1").arg(field(m_timings.firstLaunchPromptMs)),
        QStringLiteral("mainWindowBuildMs=%1").arg(field(m_timings.mainWindowBuildMs)),
        QStringLiteral("mainWindowVisibleMs=%1").arg(field(m_timings.mainWindowVisibleMs)),
        QStringLiteral("firstExposeMs=%1").arg(field(m_timings.firstExposeMs)),
        QStringLiteral("interactiveMs=%1").arg(field(m_timings.interactiveMs)),
        QStringLiteral("prewarmMs=%1").arg(field(m_timings.prewarmMs)),
        QStringLiteral("splashShown=%1").arg(m_timings.splashShown ? "true" : "false"),
        QStringLiteral("prewarmTimedOut=%1").arg(m_timings.prewarmTimedOut ? "true" : "false"),
    };
    qInfo().noquote() << QStringLiteral("[startup-timing] summary ") + fields.join(QLatin1Char(' '));
}

void Application::maybeLogSummary()
{
    if (m_summaryLogged || !m_firstExposeRecorded || !m_prewarmCompleted) return;
    logSummary(m_prewarmTimedOut ? "readyWithPrewarmTimeout" : "ready");
}

void Application::injectTestStartupDelay(const char *phase)
{
    if (m_testStartupDelayMs <= 0 || m_testDelayApplied) return;
    if (qstrcmp(phase, "database") != 0) return;
    m_testDelayApplied = true;
    QThread::msleep(static_cast<unsigned long>(m_testStartupDelayMs));
}

int Application::run()
{
    if (m_startupExitCode != 0)
        return m_startupExitCode;
    if (m_runStarted)
        return 1;
    m_runStarted = true;
    ThemeService::setPlexFontsLoaded(loadPlexFonts(plexFontDirectory(m_paths.dataDirectory())));
    scheduleStage(&Application::stagePrepareEnvironment);
    const int exitCode = m_application.exec();
    if (m_startupFailed) return m_startupExitCode != 0 ? m_startupExitCode : 1;
    return m_startupExitCode != 0 ? m_startupExitCode : exitCode;
}

void Application::stagePrepareEnvironment()
{
    if (!m_startupClock.isValid()) m_startupClock.start();
    const QString status = QCoreApplication::translate("Darkeye", "正在准备运行环境");
    const bool firstRunLayout = !QFileInfo::exists(m_paths.dataDirectory())
        || !QFileInfo::exists(m_paths.settingsFile());
    if (beginStage(status, firstRunLayout)) {
        scheduleStage(&Application::stagePrepareEnvironment, startupSplashDelayMs);
        return;
    }
    QElapsedTimer phase;
    phase.start();
    QString errorMessage;
    if (!m_paths.ensureRuntimeDirectories(&errorMessage) || !settings::ensureDefaults(&errorMessage)) {
        failStage(failStartup(QCoreApplication::translate("Darkeye", "Darkeye 启动失败"), errorMessage));
        return;
    }

    m_logInitialized = LogService::initialize(m_paths.logFile());
    qInfo() << "Darkeye C++ starting" << QCoreApplication::applicationVersion();
    qInfo() << "Runtime mode:" << (m_paths.isPortable() ? "portable" : "standard");
    qInfo() << "Runtime data directory:" << m_paths.dataDirectory();
    qInfo() << "Configuration directory:" << m_paths.configDirectory();
    qInfo() << "AV wiki directory:" << m_paths.wikiDirectory();
    qInfo() << "Public database:" << m_paths.publicDatabase();
    logPhase("applicationConstruct", m_constructNs);
    m_timings.runtimeEnvironmentMs = phase.nsecsElapsed() / 1000000;
    logPhase("runtimeEnvironment", phase.nsecsElapsed());
    scheduleStage(&Application::stageInitializeDatabase);
}

void Application::stageInitializeDatabase()
{
    m_firstLibrary = !QFileInfo::exists(m_paths.publicDatabase());
    const QString status = QCoreApplication::translate("Darkeye", "正在初始化数据库");
    const bool predictedSlow = m_firstLibrary || m_testStartupDelayMs > 0;
    if (beginStage(status, predictedSlow)) {
        scheduleStage(&Application::stageInitializeDatabase, startupSplashDelayMs);
        return;
    }
    injectTestStartupDelay("database");
    QElapsedTimer phase;
    phase.start();
    QString errorMessage;
    DatabaseStartupInfo info;
    const DatabaseSlowPathCallback slowPath = [this](DatabaseKind, bool migrating) {
        const QByteArray utf8 = migrating
            ? QCoreApplication::translate("Darkeye", "正在迁移数据库").toUtf8()
            : QCoreApplication::translate("Darkeye", "正在初始化数据库").toUtf8();
        paintStartupSplashNow(QString::fromUtf8(utf8));
    };
    if (!m_databaseManager.initialize(m_paths, &errorMessage, &info, slowPath)) {
        failStage(failStartup(QCoreApplication::translate("Darkeye", "Darkeye 数据库错误"), errorMessage));
        return;
    }
    if (info.anyCreated()) m_timings.scenario = QStringLiteral("firstLaunch");
    else if (info.anyMigrated()) m_timings.scenario = QStringLiteral("migration");
    else m_timings.scenario = QStringLiteral("normal");
    m_timings.databaseMs = phase.nsecsElapsed() / 1000000;
    logPhase("database", phase.nsecsElapsed(),
             QStringLiteral("created=%1 migrated=%2")
                 .arg(info.anyCreated() ? "true" : "false",
                      info.anyMigrated() ? "true" : "false"));
    scheduleStage(&Application::stageApplyTheme);
}

void Application::stageApplyTheme()
{
    const QString status = QCoreApplication::translate("Darkeye", "正在加载样式");
    if (beginStage(status, false)) {
        scheduleStage(&Application::stageApplyTheme, startupSplashDelayMs);
        return;
    }
    QElapsedTimer phase;
    phase.start();
    applyInitialTheme();
    m_timings.themeMs = phase.nsecsElapsed() / 1000000;
    logPhase("theme", phase.nsecsElapsed());
    scheduleStage(&Application::stageFirstLaunchPrompt);
}

void Application::stageFirstLaunchPrompt()
{
    if (m_firstLibrary
        && DatabaseManager::peopleLibraryEmpty(m_databaseManager.publicConnection().database())) {
        destroyStartupSplash();
        QElapsedTimer prompt;
        prompt.start();
        QMessageBox choice(QMessageBox::Question,
                           QStringLiteral("初始人物資料"),
                           QStringLiteral("要下載初始男女優資料和頭像嗎？稍後也可以從人物頁下載。"),
                           QMessageBox::NoButton);
        auto *download = choice.addButton(QStringLiteral("下載初始人物資料"),
                                          QMessageBox::AcceptRole);
        auto *skip = choice.addButton(QStringLiteral("從空白開始"),
                                      QMessageBox::RejectRole);
        choice.setDefaultButton(skip);
        choice.setEscapeButton(skip);
        choice.exec();
        const bool downloadSelected = choice.clickedButton() == download;
        if (downloadSelected)
            downloadInitialPeople(m_databaseManager.publicConnection().database(), m_paths);
        m_timings.firstLaunchPromptMs = prompt.nsecsElapsed() / 1000000;
        m_excludedWaitMs += m_timings.firstLaunchPromptMs;
        logPhase("firstLaunchPrompt", prompt.nsecsElapsed(),
                 downloadSelected ? QStringLiteral("downloaded") : QStringLiteral("skipped"));
    }
    scheduleStage(&Application::stageBuildMainWindow);
}

void Application::stageBuildMainWindow()
{
    const QString status = QCoreApplication::translate("Darkeye", "主窗口加载");
    if (beginStage(status, false)) {
        scheduleStage(&Application::stageBuildMainWindow, startupSplashDelayMs);
        return;
    }
    QElapsedTimer phase;
    phase.start();
    m_runtime = std::make_unique<DesktopRuntime>(m_databaseManager.publicConnection().database(),
                                                 m_databaseManager.privateConnection().database(), m_paths);
    m_mainWindow = std::make_unique<MainWindow>(
        m_themeService, m_databaseManager.publicConnection().database(),
        m_databaseManager.privateConnection().database(), m_paths, *m_runtime);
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
    m_timings.mainWindowBuildMs = phase.nsecsElapsed() / 1000000;
    logPhase("mainWindowBuild", phase.nsecsElapsed());
    scheduleStage(&Application::stageShowMainWindow);
}

void Application::stageShowMainWindow()
{
    // Render small native DVD and ForceView scenes during startup.
    // Keep both QRhi users in the top-level widget tree before the window is
    // shown so their native surfaces are created with the window, then let the
    // event loop drive rendering without blocking the first visible frame.
    const QString status = QCoreApplication::translate("Darkeye", "正在预热图形引擎");
    if (beginStage(status, false)) {
        scheduleStage(&Application::stageShowMainWindow, startupSplashDelayMs);
        return;
    }
    QElapsedTimer phase;
    phase.start();
    QElapsedTimer prep;
    prep.start();
    prepareGraphicsPrewarm();
    logPhase("graphicsPrewarmPrepare", prep.nsecsElapsed());
    m_mainWindow->winId();
    installMainWindowObserver();
    m_prewarmStartNs = m_startupClock.nsecsElapsed();
    m_mainWindow->showInitial();
    m_application.setQuitOnLastWindowClosed(true);
    m_timings.mainWindowVisibleMs = activeStartupElapsedMs();
    logPhase("mainWindowVisible", phase.nsecsElapsed());
    finishStartupSplash(m_mainWindow.get());

    if (!m_prewarmCompleted) {
        if (!m_prewarmTimer) {
            m_prewarmTimer = new QTimer(&m_application);
            m_prewarmTimer->setSingleShot(true);
            QObject::connect(m_prewarmTimer, &QTimer::timeout, &m_application,
                             [this] { completeGraphicsPrewarm(true); });
        }
        m_prewarmTimer->start(m_prewarmTimeoutMs);
    }
    if (!m_exposeFallbackTimer) {
        m_exposeFallbackTimer = new QTimer(&m_application);
        m_exposeFallbackTimer->setSingleShot(true);
        QObject::connect(m_exposeFallbackTimer, &QTimer::timeout, &m_application,
                         [this] { onMainWindowFirstExposed(); });
    }
    m_exposeFallbackTimer->start(750);
    onPrewarmProgress();
}

void Application::prepareGraphicsPrewarm()
{
    m_dvdFrameReady = true;
    m_graphFrameReady = false;
    m_prewarmCompleted = false;
    auto *pageStack = m_mainWindow->centralWidget();
    // Attach the populated subtree in one step. If the main window already
    // has a native surface, Qt checks for RHI widgets during reparenting.
    auto *prewarm = new QWidget();
    prewarm->setObjectName(QStringLiteral("graphicsPrewarm"));
    prewarm->setAttribute(Qt::WA_TransparentForMouseEvents);
    prewarm->setGeometry(0, 0, 240, 248);

    auto *layout = new QVBoxLayout(prewarm);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Test-only seam: build the widgets but never signal readiness so the
    // bounded timeout path can be exercised deterministically.
    const bool stalled = qEnvironmentVariableIsSet("DARKEYE_STARTUP_TEST_STALL_PREWARM");
    auto *dvdPrewarm = new dvd_scene::DvdSceneWidget(prewarm);
    dvdPrewarm->setMotionLevel(motion::Motion::level());
    dvdPrewarm->setFixedHeight(48);
    render3d::GltfLoader loader;
    const auto model = dvd_scene::loadDvdModel(loader);
    if (model && dvdPrewarm->setModel(model.asset)) {
        dvdPrewarm->setItems({{QStringLiteral("prewarm"), {}, QStringLiteral("DVD"), 0, false, false, {}}});
        m_dvdFrameReady = false;
        if (!stalled) {
            if (auto *canvas = dvdPrewarm->renderWidget()) {
                QObject::connect(canvas, &QRhiWidget::frameSubmitted, &m_application,
                                 [this] { onDvdFrameSubmitted(); });
            }
        }
    } else {
        qWarning() << "DVD prewarm model could not be loaded; skipping DVD prewarm readiness";
    }
    layout->addWidget(dvdPrewarm);

    auto *graphPrewarm = new ForceViewRhiWidget(prewarm);
    graphPrewarm->setMotionLevel(motion::Motion::level());
    layout->addWidget(graphPrewarm);
    graphPrewarm->setGraph(
        1, {}, {0.0f, 0.0f}, {QStringLiteral("prewarm")},
        {QStringLiteral("prewarm")}, {4.0f}, {QColor(QStringLiteral("#808080"))});
    if (!stalled) {
        QObject::connect(graphPrewarm, &ForceViewRhiWidget::firstFrameSubmitted, &m_application,
                         [this] { onGraphFirstFrame(); });
    }
    prewarm->setParent(pageStack);
    prewarm->move(0, 0);
    prewarm->show();
    prewarm->lower();
    m_prewarmWidget = prewarm;
    m_dvdPrewarm = dvdPrewarm;
    m_graphPrewarm = graphPrewarm;
}

void Application::onDvdFrameSubmitted()
{
    if (m_prewarmCompleted || !m_dvdPrewarm) return;
    auto *canvas = m_dvdPrewarm->renderWidget();
    if (!canvas) return;
    const auto &statistics = canvas->statistics();
    // A submitted frame alone is not enough: the real DVD renderer must have
    // generated its GPU resources and produced a non-empty target.
    if (statistics.submittedFrames == 0 || statistics.resourceGenerations == 0
        || statistics.pixelSize.isEmpty())
        return;
    m_dvdFrameReady = true;
    onPrewarmProgress();
}

void Application::onGraphFirstFrame()
{
    if (m_prewarmCompleted || !m_graphPrewarm) return;
    m_graphFrameReady = true;
    onPrewarmProgress();
}

void Application::onPrewarmProgress()
{
    if (m_prewarmCompleted) return;
    if (m_dvdFrameReady && m_graphFrameReady)
        completeGraphicsPrewarm(false);
}

void Application::completeGraphicsPrewarm(bool timedOut)
{
    if (m_prewarmCompleted) return;
    m_prewarmCompleted = true;
    const qint64 elapsedNs = m_prewarmStartNs > 0
        ? m_startupClock.nsecsElapsed() - m_prewarmStartNs : 0;
    m_timings.prewarmMs = elapsedNs / 1000000;
    if (timedOut) {
        m_prewarmTimedOut = true;
        m_timings.prewarmTimedOut = true;
        qWarning().noquote() << QStringLiteral(
            "[startup-timing] phase=graphicsPrewarm timeoutMs=%1 dvdReady=%2 graphReady=%3")
            .arg(m_timings.prewarmMs)
            .arg(m_dvdFrameReady ? "true" : "false", m_graphFrameReady ? "true" : "false");
    } else {
        qInfo().noquote() << QStringLiteral("[startup-timing] phase=graphicsPrewarm durationMs=%1")
            .arg(m_timings.prewarmMs);
    }
    cleanupGraphicsPrewarm(false);
    maybeLogSummary();
}

void Application::cleanupGraphicsPrewarm(bool immediate)
{
    if (m_prewarmTimer) {
        QTimer *timer = m_prewarmTimer;
        m_prewarmTimer = nullptr;
        timer->stop();
        QObject::disconnect(timer, nullptr, &m_application, nullptr);
        if (immediate) delete timer;
        else timer->deleteLater();
    }
    if (m_dvdPrewarm) {
        if (auto *canvas = m_dvdPrewarm->renderWidget())
            QObject::disconnect(canvas, nullptr, &m_application, nullptr);
    }
    if (m_graphPrewarm)
        QObject::disconnect(m_graphPrewarm, nullptr, &m_application, nullptr);
    m_dvdPrewarm = nullptr;
    m_graphPrewarm = nullptr;
    if (m_prewarmWidget) {
        QWidget *widget = m_prewarmWidget.data();
        m_prewarmWidget.clear();
        widget->hide();
        if (immediate) delete widget;
        else widget->deleteLater();
    }
}

void Application::installMainWindowObserver()
{
    auto *handle = m_mainWindow->windowHandle();
    if (!handle) return;
    m_windowObserver = new MainWindowExposeObserver(handle, [this] { onMainWindowFirstExposed(); });
}

void Application::onMainWindowFirstExposed()
{
    if (m_firstExposeRecorded) return;
    m_firstExposeRecorded = true;
    if (m_exposeFallbackTimer) m_exposeFallbackTimer->stop();
    m_timings.firstExposeMs = activeStartupElapsedMs();
    if (m_timings.interactiveMs < 0) m_timings.interactiveMs = m_timings.firstExposeMs;
    const qint64 sinceShowNs = m_prewarmStartNs > 0
        ? m_startupClock.nsecsElapsed() - m_prewarmStartNs : 0;
    logPhase("firstExpose", sinceShowNs);
    if (!m_backgroundServicesStarted) {
        m_backgroundServicesStarted = true;
        QTimer::singleShot(0, &m_application, [this] { startBackgroundServices(); });
    }
    maybeLogSummary();
}

Application::~Application()
{
    if (m_exposeFallbackTimer) {
        QTimer *timer = m_exposeFallbackTimer;
        m_exposeFallbackTimer = nullptr;
        timer->stop();
        delete timer;
    }
    cleanupGraphicsPrewarm(true);
    if (m_windowObserver) {
        delete m_windowObserver;
        m_windowObserver = nullptr;
    }
    if (!m_summaryLogged && m_logInitialized)
        logSummary(m_startupFailed ? "failed" : "earlyClose");
    if (m_localApiServer) m_localApiServer->stop();
    if (m_runtime) m_runtime->capture.stop();
    if (m_mainWindow) collectorRuntime().stop();
    stopLlamaServer();
    m_localApiServer.reset();
    m_mainWindow.reset();
    m_runtime.reset();
    runAutomaticBackup(false);
    if (m_logInitialized) qInfo() << "Darkeye C++ stopped";
    if (m_logInitialized) LogService::shutdown();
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
    QTimer::singleShot(300, &m_application, [this] { runAutomaticBackup(true); });
}

void Application::runAutomaticBackup(bool startup)
{
    if (m_startupFailed) return;
    const AppSettings::Backup backup = settings::app(m_paths.settingsFile()).backup;
    if (!backup.enabled || (startup ? !backup.onStartup : !backup.onExit)) return;
    auto &publicDatabase = m_databaseManager.publicConnection();
    auto &privateDatabase = m_databaseManager.privateConnection();
    if (!publicDatabase.isOpen() || !privateDatabase.isOpen()) return;

    QElapsedTimer elapsed;
    elapsed.start();
    const auto result = DatabaseMaintenanceService::createAutomaticBackups(
        publicDatabase.database(), privateDatabase.database(),
        m_paths.publicBackupDirectory(), m_paths.privateBackupDirectory(),
        backup.retentionCount);
    const QString timing = QStringLiteral("%1 ms").arg(elapsed.elapsed());
    if (result.succeeded) {
        qInfo().noquote() << QStringLiteral("[backup] %1 automatic backup succeeded in %2: %3")
                                 .arg(startup ? QStringLiteral("startup") : QStringLiteral("exit"),
                                      timing, result.message);
        return;
    }
    qWarning().noquote() << QStringLiteral("[backup] %1 automatic backup failed in %2: %3")
                                .arg(startup ? QStringLiteral("startup") : QStringLiteral("exit"),
                                     timing, result.message);
    if (startup && m_mainWindow) {
        Toast::showWarning(m_mainWindow.get(),
                           QCoreApplication::translate("Darkeye", "自动备份失败：%1").arg(result.message),
                           &m_themeService, 8000);
    }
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
