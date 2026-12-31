#include "Application.h"
#include "MainWindow.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "dvd_scene/DvdSceneWidget.h"
#include "database/SchemaManager.h"
#include "database/SqlScriptRunner.h"
#include "database/SqliteConnection.h"
#include "database/repositories/WorkRepository.h"
#include "settings/Settings.h"
#include "darkeye_ui/components/ColorWheel.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QMessageBox>
#include <QScreen>
#include <QSplashScreen>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>
#include <QtTest>

#include <memory>
#include <vector>

namespace
{

struct ObserverState
{
    bool splashSeen = false;
    bool splashPainted = false;
    QStringList splashMessages;
    bool promptSeen = false;
    bool promptHadSplash = false;
    bool failureDialogSeen = false;
    bool failureDialogHadSplash = false;
    bool mainWindowSeen = false;
    bool splashVisibleWithWindow = false;
    bool failed = false;
};

bool createCurrentDatabase(const QString &path, darkeye::DatabaseKind kind, bool seedWork,
                           QString *error)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        *error = QStringLiteral("cannot create database directory");
        return false;
    }
    QFile::remove(path);
    darkeye::SqliteConnection connection;
    if (!connection.open(path, false, error)
        || !darkeye::SchemaManager::initializeEmptyDatabase(connection, kind, error))
        return false;
    if (seedWork) {
        darkeye::Work work;
        work.serialNumber = QStringLiteral("STARTUP-001");
        darkeye::WorkRepository works(connection.database());
        QList<qint64> tags;
        for (const auto &tag : works.tagOptions())
            if (tag.name == QStringLiteral("绿色封面")) tags.append(tag.id);
        if (!works.insertComplete(work, {}, {}, tags, error)) return false;
    }
    connection.close();
    return true;
}

bool createLegacyPublicV2Database(const QString &path, QString *error)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        *error = QStringLiteral("cannot create database directory");
        return false;
    }
    QFile::remove(path);
    darkeye::SqliteConnection connection;
    if (!connection.open(path, false, error)
        || !darkeye::SqlScriptRunner::executeResource(
            connection.database(), QStringLiteral(":/sql/fixtures/initPublicTable-v2.sql"), error))
        return false;
    if (connection.schemaVersion(error) != QStringLiteral("2")) return false;
    connection.close();
    return true;
}

bool anyVisibleSplash()
{
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        if (widget->objectName() == QStringLiteral("startupSplash") && widget->isVisible())
            return true;
    }
    return false;
}

} // namespace

// Application owns QApplication, so this integration test uses its own main.
int main(int argc, char **argv)
{
    const QString scenario = qEnvironmentVariable("DARKEYE_STARTUP_SCENARIO", "fast");
    if (scenario == QStringLiteral("slow"))
        qputenv("DARKEYE_STARTUP_TEST_DELAY_MS", "1100");
    else if (scenario == QStringLiteral("prewarm_timeout")) {
        qputenv("DARKEYE_PREWARM_TIMEOUT_MS", "1");
        qputenv("DARKEYE_STARTUP_TEST_STALL_PREWARM", "1");
    }

    QTemporaryDir data;
    if (!data.isValid()) return 4;
    QByteArray dataDirectory = data.path().toLocal8Bit();
    char dataOption[] = "--data-dir";
    std::vector<char *> startupArgs(argv, argv + argc);
    startupArgs.push_back(dataOption);
    startupArgs.push_back(dataDirectory.data());
    startupArgs.push_back(nullptr);
    argc += 2;
    darkeye::Application application(argc, startupArgs.data());
    const darkeye::settings::Paths runtimePaths;
    const QStringList arguments = QCoreApplication::arguments();
    for (const auto &entry : {qMakePair(QStringLiteral("--config-dir"), runtimePaths.configDirectory()),
                              qMakePair(QStringLiteral("--avwiki-dir"), runtimePaths.wikiDirectory()),
                              qMakePair(QStringLiteral("--data-dir"), runtimePaths.dataDirectory())}) {
        const int index = arguments.indexOf(entry.first);
        if (index < 0 || index + 1 >= arguments.size()
            || entry.second != QDir(arguments.at(index + 1)).absolutePath()) return 9;
    }
    if (QFileInfo::exists(QDir(runtimePaths.dataDirectory()).filePath(QStringLiteral("avwiki")))) return 10;

    const auto configuredApp = darkeye::settings::app(runtimePaths.settingsFile());
    if (darkeye::settings::activeInterfaceLocale() != configuredApp.interfaceLanguage) return 12;
    const auto gamut = configuredApp.colorMode == QStringLiteral("SRGB")
        ? QColorSpace::SRgb : QColorSpace::DisplayP3;

    const QString publicDb = runtimePaths.publicDatabase();
    const QString privateDb = runtimePaths.privateDatabase();
    QString setupError;
    const bool existingInstall = scenario == QStringLiteral("fast")
        || scenario == QStringLiteral("slow")
        || scenario == QStringLiteral("early_close")
        || scenario == QStringLiteral("background_failure")
        || scenario == QStringLiteral("prewarm_timeout");
    if (existingInstall) {
        if (!runtimePaths.ensureRuntimeDirectories(&setupError)
            || !darkeye::settings::ensureDefaults(runtimePaths.settingsFile(), &setupError)
            || !createCurrentDatabase(publicDb, darkeye::DatabaseKind::Public, true, &setupError)
            || !createCurrentDatabase(privateDb, darkeye::DatabaseKind::Private, false, &setupError)) {
            qWarning().noquote() << setupError;
            return 13;
        }
    } else if (scenario == QStringLiteral("migration")) {
        if (!runtimePaths.ensureRuntimeDirectories(&setupError)
            || !darkeye::settings::ensureDefaults(runtimePaths.settingsFile(), &setupError)
            || !createLegacyPublicV2Database(publicDb, &setupError)
            || !createCurrentDatabase(privateDb, darkeye::DatabaseKind::Private, false, &setupError)) {
            qWarning().noquote() << setupError;
            return 13;
        }
    } else if (scenario == QStringLiteral("db_failure")) {
        // A directory at the database path makes SQLite fail to open it.
        if (!QDir().mkpath(publicDb)) {
            qWarning() << "could not create conflicting database directory";
            return 13;
        }
    }

    std::unique_ptr<QTcpServer> portBlocker;
    if (scenario == QStringLiteral("background_failure")) {
        portBlocker = std::make_unique<QTcpServer>();
        if (!portBlocker->listen(QHostAddress::LocalHost, 56789))
            qWarning() << "Could not reserve port 56789 before startup:"
                       << portBlocker->errorString();
    }

    ObserverState state;
    QTimer observer;
    observer.setInterval(5);
    QObject::connect(&observer, &QTimer::timeout, qApp, [&] {
        const bool visibleSplash = anyVisibleSplash();
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            if (widget->objectName() != QStringLiteral("startupSplash") || !widget->isVisible())
                continue;
            state.splashSeen = true;
            if (auto *splash = qobject_cast<QSplashScreen *>(widget)) {
                if (!splash->pixmap().isNull() && !splash->message().isEmpty()
                    && !splash->grab().isNull()) {
                    state.splashPainted = true;
                    if (!state.splashMessages.contains(splash->message()))
                        state.splashMessages.append(splash->message());
                }
            }
        }
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            auto *dialog = qobject_cast<QDialog *>(widget);
            if (!dialog || !dialog->isVisible() || !dialog->isModal() || state.mainWindowSeen)
                continue;
            if (scenario == QStringLiteral("first_init") && !state.promptSeen) {
                state.promptSeen = true;
                state.promptHadSplash = visibleSplash;
                dialog->reject();
                return;
            }
            if (scenario == QStringLiteral("db_failure") && !state.failureDialogSeen) {
                state.failureDialogSeen = true;
                state.failureDialogHadSplash = visibleSplash;
                dialog->reject();
                return;
            }
            qWarning() << "Unexpected startup dialog:" << dialog->windowTitle()
                       << "scenario:" << scenario;
            state.failed = true;
            dialog->reject();
            return;
        }
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            auto *window = dynamic_cast<darkeye::MainWindow *>(widget);
            if (!window || !window->isVisible() || state.mainWindowSeen) continue;
            if (scenario == QStringLiteral("early_close")) {
                state.mainWindowSeen = true;
                window->close();
                QCoreApplication::quit();
                return;
            }
            state.mainWindowSeen = true;
            state.splashVisibleWithWindow = visibleSplash;
            if (visibleSplash) {
                qWarning() << "Startup splash is still visible with the main window";
                state.failed = true;
            }
            observer.stop();
            const int postDelay = scenario == QStringLiteral("background_failure") ? 1600 : 1500;
            QTimer::singleShot(postDelay, qApp, [&, window] {
                if (const auto *screen = window->screen()) {
                    const QSize expected = screen->availableGeometry().size() * 0.85;
                    // macOS may change the available geometry by a pixel or two
                    // between resize() and this check (hidden menu bar / dock).
                    const bool sizeMatches = qAbs(window->width() - expected.width()) <= 4
                        && qAbs(window->height() - expected.height()) <= 4;
                    if (!sizeMatches) {
                        qWarning() << "Unexpected visible startup size:" << window->size()
                                   << "expected" << expected;
                        state.failed = true;
                    }
                } else {
                    qWarning() << "Main window has no screen";
                    state.failed = true;
                }
#ifdef Q_OS_WIN
                constexpr auto titleBarHints =
                    Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint;
                const auto *nativeWindow = window->windowHandle();
                if ((nativeWindow->flags() & titleBarHints) || nativeWindow->frameMargins().top() <= 0
                    || !window->rect().contains(window->centralWidget()->geometry())) {
                    qWarning() << "Expected a native title bar outside the client area:"
                               << nativeWindow->flags() << nativeWindow->frameMargins()
                               << window->centralWidget()->geometry();
                    state.failed = true;
                }
#endif
#ifdef Q_OS_MACOS
                const auto *nativeWindow = window->windowHandle();
                // The macOS backing surface must use the configured color space.
                const auto actual = nativeWindow->format().colorSpace();
                if (actual.primaries() != QColorSpace(gamut).primaries()) {
                    qWarning() << "Unexpected window color space primaries:"
                               << int(actual.primaries()) << "expected"
                               << int(QColorSpace(gamut).primaries());
                    state.failed = true;
                }
                const auto hasNativeTitleBar = [nativeWindow] {
                    return !nativeWindow->flags().testFlag(Qt::ExpandedClientAreaHint)
                        && nativeWindow->frameMargins().top() > 0;
                };
                if (!hasNativeTitleBar()) {
                    qWarning() << "Mac title bar must be outside the client area"
                               << nativeWindow->flags() << nativeWindow->frameMargins();
                    state.failed = true;
                }
#endif
                using darkeye::myads::SidebarSide;
                auto *workspace = window->findChild<darkeye::myads::WorkspaceWidget *>();
                auto *scene = window->findChild<darkeye::dvd_scene::DvdSceneWidget *>(
                    QStringLiteral("ShelfDvdScene"));
                if (!workspace || !scene) {
                    qWarning() << "Missing workspace or shelf scene:" << workspace << scene;
                    state.failed = true;
                } else {
                    if (workspace->activePane()->currentContentId() != QStringLiteral("shelf")
                        || !workspace->isSidebarOpen(SidebarSide::Left)
                        || !workspace->isSidebarOpen(SidebarSide::Right)) {
                        qWarning() << "Unexpected workspace startup state:"
                                   << workspace->activePane()->currentContentId()
                                   << workspace->isSidebarOpen(SidebarSide::Left)
                                   << workspace->isSidebarOpen(SidebarSide::Right);
                        state.failed = true;
                    }
                    auto *renderer = scene->renderWidget();
                    QElapsedTimer frameWait;
                    frameWait.start();
                    while (renderer->statistics().submittedFrames == 0 && frameWait.elapsed() < 3000)
                        QTest::qWait(20);
                    const int expectedItems = existingInstall ? 1 : 0;
                    const bool sceneReady = scene->isVisible()
                        && scene->itemCount() == expectedItems
                        && scene->visibleItemCount() == expectedItems
                        && renderer->statistics().submittedFrames > 0
                        && renderer->statistics().resourceGenerations > 0
                        && !renderer->statistics().pixelSize.isEmpty()
                        && renderer->statistics().samples == 4
                        && renderer->lastError().isEmpty();
                    if (!sceneReady) {
                        qWarning() << "Shelf scene not ready:" << scene->isVisible()
                                   << scene->itemCount() << scene->visibleItemCount()
                                   << renderer->statistics().submittedFrames
                                   << renderer->statistics().resourceGenerations
                                   << renderer->statistics().pixelSize
                                   << renderer->statistics().samples
                                   << renderer->lastError();
                        state.failed = true;
                    }
                }
                if (scenario == QStringLiteral("prewarm_timeout")) {
                    if (!application.graphicsPrewarmTimedOut()
                        || !application.startupTimings().prewarmTimedOut) {
                        qWarning() << "Expected graphics prewarm timeout to be reported";
                        state.failed = true;
                    }
                    if (window->centralWidget()->findChild<QWidget *>(
                            QStringLiteral("graphicsPrewarm"))) {
                        qWarning() << "Timed-out prewarm widget was not destroyed";
                        state.failed = true;
                    }
                }
                if (scenario == QStringLiteral("background_failure")) {
                    QFile log(runtimePaths.logFile());
                    if (!log.open(QIODevice::ReadOnly)
                        || !log.readAll().contains("Local HTTP API did not start")) {
                        qWarning() << "Expected local API failure to be handled without blocking startup";
                        state.failed = true;
                    }
                }
#ifdef Q_OS_MACOS
                window->windowHandle()->showFullScreen();
                const bool enteredFullScreen = QTest::qWaitFor([&] {
                    return window->isFullScreen();
                }, 5000);
                window->windowHandle()->showNormal();
                const bool restoredTitleBar = QTest::qWaitFor([&] {
                    return !window->isFullScreen() && hasNativeTitleBar();
                }, 5000);
                if (!enteredFullScreen || !restoredTitleBar) {
                    qWarning() << "Unexpected title bar after fullscreen round trip:"
                               << enteredFullScreen << restoredTitleBar << window->windowState()
                               << window->windowHandle()->frameMargins();
                    state.failed = true;
                }
#endif
                QCoreApplication::quit();
            });
            return;
        }
    });
    observer.start();
    QTimer::singleShot(25000, qApp, [&] {
        qWarning() << "Startup test timed out; scenario:" << scenario
                   << "main window seen:" << state.mainWindowSeen
                   << "splash seen:" << state.splashSeen;
        state.failed = true;
        QCoreApplication::exit(5);
    });
    const int result = application.run();
    if (darkeye::ThemeService::plexFontsLoaded()) return 18;

    if (scenario == QStringLiteral("db_failure")) {
        if (result == 0 || !state.failureDialogSeen || state.failureDialogHadSplash
            || state.mainWindowSeen || anyVisibleSplash())
            return 6;
        return 0;
    }
    if (result != 0 || state.failed) return 6;
    if (!state.mainWindowSeen) return 7;
    if (scenario == QStringLiteral("fast")) {
        if (state.splashSeen || application.startupSplashShown()
            || application.startupTimings().splashShown
            || application.startupTimings().scenario != QStringLiteral("normal"))
            return 14;
    } else if (scenario == QStringLiteral("slow")) {
        if (!state.splashSeen || !state.splashPainted
            || application.startupTimings().scenario != QStringLiteral("normal"))
            return 15;
    } else if (scenario == QStringLiteral("first_init")) {
        if (!state.promptSeen || state.promptHadSplash || !state.splashSeen
            || application.startupTimings().scenario != QStringLiteral("firstLaunch"))
            return 16;
    } else if (scenario == QStringLiteral("migration")) {
        const QStringList backups = QDir(runtimePaths.publicBackupDirectory())
            .entryList({QStringLiteral("*-pre-migration-*.db")}, QDir::Files);
        if (backups.isEmpty() || !state.splashSeen
            || application.startupTimings().scenario != QStringLiteral("migration"))
            return 17;
    } else if (scenario == QStringLiteral("prewarm_timeout")) {
        if (!application.graphicsPrewarmTimedOut()) return 18;
    } else if (scenario == QStringLiteral("early_close")) {
        if (state.splashSeen || application.startupSplashShown()) return 19;
        return 0;
    } else if (scenario == QStringLiteral("background_failure")) {
        if (state.splashSeen) return 20;
    }
    if (!QFileInfo::exists(privateDb)) return 7;
    return 0;
}
