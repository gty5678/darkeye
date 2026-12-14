#pragma once

#include "settings/Paths.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "database/DatabaseManager.h"
#include "settings/Settings.h"

#include <QApplication>
#include <QTranslator>
#include <memory>

class QSplashScreen;

namespace darkeye {

class DesktopRuntime;
class MainWindow;
class LocalApiServer;

class Application final
{
public:
    Application(int &argc, char **argv);
    ~Application();

    int run();

private:
    void configureIdentity();
    void applyInitialTheme();
    void showMainWindowWithGraphicsPrewarm();
    int failStartup(const QString &title, const QString &error);
    void startBackgroundServices();
    void startCollector();
    void startLlamaServer();
    void reportStartupStatus(const QString &text);
    void checkForUpdatesAutomatically();
    void stopLlamaServer();

    QApplication m_application;
    QTranslator m_translator;
    int m_startupExitCode = 0;
    bool m_runStarted = false;
    settings::Paths m_paths;
    ThemeService m_themeService;
    DatabaseManager m_databaseManager;
    std::unique_ptr<QSplashScreen> m_splash;
    std::unique_ptr<DesktopRuntime> m_runtime;
    std::unique_ptr<MainWindow> m_mainWindow;
    std::unique_ptr<LocalApiServer> m_localApiServer;
};

} // namespace darkeye
