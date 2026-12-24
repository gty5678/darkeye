#pragma once

#include "settings/Paths.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "database/DatabaseManager.h"
#include "settings/Settings.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QString>
#include <QTranslator>
#include <QWidget>

#include <memory>

class QSplashScreen;
class QTimer;
class ForceViewRhiWidget;

namespace darkeye
{

class DesktopRuntime;
class MainWindow;
class LocalApiServer;
class TagMergeController;
namespace dvd_scene { class DvdSceneWidget; }

// Measured wall-clock durations of the staged startup path. All values are
// milliseconds; "-1" means the stage did not run (for example an early exit).
struct StartupTimings
{
    qint64 constructMs = -1;
    qint64 runtimeEnvironmentMs = -1;
    qint64 databaseMs = -1;
    qint64 themeMs = -1;
    qint64 firstLaunchPromptMs = -1;
    qint64 mainWindowBuildMs = -1;
    qint64 mainWindowVisibleMs = -1;
    qint64 firstExposeMs = -1;
    qint64 interactiveMs = -1;
    qint64 prewarmMs = -1;
    qint64 totalMs = -1;
    QString scenario;
    bool splashShown = false;
    bool prewarmTimedOut = false;
};

class Application final
{
public:
    Application(int &argc, char **argv);
    ~Application();

    int run();

    [[nodiscard]] const StartupTimings &startupTimings() const noexcept { return m_timings; }
    [[nodiscard]] bool startupSplashShown() const noexcept { return m_splashShown; }
    [[nodiscard]] bool graphicsPrewarmTimedOut() const noexcept { return m_prewarmTimedOut; }

private:
    // Staged startup; every stage runs from the event loop so slow-start
    // feedback can be painted between stages.
    void stagePrepareEnvironment();
    void stageInitializeDatabase();
    void stageApplyTheme();
    void stageFirstLaunchPrompt();
    void stageBuildMainWindow();
    void stageShowMainWindow();

    // Slow-start feedback is created lazily and every call tolerates absence.
    bool beginStage(const QString &status, bool predictedSlow);
    void showStartupSplash(const QString &status);
    void updateStartupStatus(const QString &status);
    void paintStartupSplashNow(const QString &status);
    void finishStartupSplash(QWidget *window);
    void destroyStartupSplash();
    void reportStartupStatus(const QString &text);
    void configureIdentity();
    void applyInitialTheme();
    void scheduleStage(void (Application::*stage)(), int delayMs = 0);

    // Startup measurements.
    [[nodiscard]] qint64 activeStartupElapsedMs() const;
    [[nodiscard]] qint64 decisionStartupElapsedMs() const;
    void logPhase(const char *phase, qint64 durationNs, const QString &detail = {});
    void logSummary(const char *reason);
    void maybeLogSummary();
    void injectTestStartupDelay(const char *phase);

    // Graphics prewarm runs after the main window is shown and waits for real
    // DVD/ForceView frame readiness with a bounded timeout.
    void prepareGraphicsPrewarm();
    void onDvdFrameSubmitted();
    void onGraphFirstFrame();
    void onPrewarmProgress();
    void completeGraphicsPrewarm(bool timedOut);
    void cleanupGraphicsPrewarm(bool immediate);
    void installMainWindowObserver();
    void onMainWindowFirstExposed();

    int failStartup(const QString &title, const QString &error);
    void failStage(int exitCode);
    void startBackgroundServices();
    void startCollector();
    void startLlamaServer();
    void checkForUpdatesAutomatically();
    void stopLlamaServer();

    // Declared before m_application so the clock starts before QApplication
    // construction; that work is part of the measured startup path.
    QElapsedTimer m_constructClock{
        [] {
            QElapsedTimer clock;
            clock.start();
            return clock;
        }()
    };
    QElapsedTimer m_startupClock;
    QApplication m_application;
    QTranslator m_translator;
    int m_startupExitCode = 0;
    bool m_runStarted = false;
    bool m_startupFailed = false;
    bool m_splashShown = false;
    bool m_prewarmTimedOut = false;
    bool m_firstLibrary = false;
    bool m_logInitialized = false;
    bool m_backgroundServicesStarted = false;
    bool m_prewarmCompleted = false;
    bool m_dvdFrameReady = true;
    bool m_graphFrameReady = false;
    bool m_summaryLogged = false;
    bool m_firstExposeRecorded = false;
    bool m_testDelayApplied = false;
    qint64 m_constructNs = -1;
    qint64 m_excludedWaitMs = 0;
    qint64 m_splashDisplayWaitMs = 0;
    qint64 m_prewarmStartNs = 0;
    int m_startupSplashThresholdMs = 800;
    int m_prewarmTimeoutMs = 2000;
    int m_testStartupDelayMs = 0;
    QString m_loggedStageStatus;
    StartupTimings m_timings;
    settings::Paths m_paths;
    ThemeService m_themeService;
    DatabaseManager m_databaseManager;
    std::unique_ptr<QSplashScreen> m_splash;
    std::unique_ptr<DesktopRuntime> m_runtime;
    std::unique_ptr<MainWindow> m_mainWindow;
    std::unique_ptr<LocalApiServer> m_localApiServer;
    std::unique_ptr<TagMergeController> m_mergeController;
    QPointer<QWidget> m_prewarmWidget;
    dvd_scene::DvdSceneWidget *m_dvdPrewarm = nullptr;
    ForceViewRhiWidget *m_graphPrewarm = nullptr;
    QTimer *m_prewarmTimer = nullptr;
    QTimer *m_exposeFallbackTimer = nullptr;
    QObject *m_windowObserver = nullptr;
};

} // namespace darkeye
