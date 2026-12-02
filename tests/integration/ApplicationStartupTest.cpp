#include "Application.h"
#include "MainWindow.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "dvd_scene/DvdSceneWidget.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/WorkRepository.h"
#include "settings/Settings.h"
#include "darkeye_ui/components/ColorWheel.h"

#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QScreen>
#include <QSplashScreen>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>
#include <QtTest>

#include <vector>

// Application owns QApplication, so this integration test uses its own main.
int main(int argc, char **argv)
{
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
    QSplashScreen *splash = nullptr;
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        if (widget->objectName() == QStringLiteral("startupSplash"))
            splash = qobject_cast<QSplashScreen *>(widget);
    }
    if (!splash || !splash->isVisible() || splash->isEnabled()
        || splash->pixmap().isNull()
        || !splash->testAttribute(Qt::WA_TranslucentBackground)
        || splash->pixmap().toImage().pixelColor(0, 0).alpha() != 0
        || splash->message() != QCoreApplication::translate("Darkeye", "正在准备运行环境"))
        return 2;
    const auto configuredApp = darkeye::settings::app(runtimePaths.settingsFile());
    if (darkeye::settings::activeInterfaceLocale() != configuredApp.interfaceLanguage) return 12;
    const auto gamut = configuredApp.colorMode == QStringLiteral("SRGB")
        ? QColorSpace::SRgb : QColorSpace::DisplayP3;
#ifdef Q_OS_MACOS
    const auto actual = splash->windowHandle()->format().colorSpace();
    if (actual.primaries() != QColorSpace(gamut).primaries()) return 11;
#endif
    if (!splash->grab().save(QDir(QCoreApplication::applicationDirPath())
                               .filePath(QStringLiteral("startup-splash.png"))))
        return 3;

    const QString publicDb = runtimePaths.publicDatabase();
    const QString privateDb = runtimePaths.privateDatabase();
    if (QFileInfo::exists(publicDb) || QFileInfo::exists(privateDb)) return 8;

    // Seed one DVD so the first visit to the shelf also exercises rendering.
    {
        darkeye::SqliteConnection connection;
        QString error;
        if (!connection.open(publicDb, false, &error)
            || !darkeye::SchemaManager::initializeEmptyDatabase(
                connection, darkeye::DatabaseKind::Public, &error)) {
            qWarning().noquote() << error;
            return 13;
        }
        darkeye::Work work;
        work.serialNumber = QStringLiteral("STARTUP-001");
        darkeye::WorkRepository works(connection.database());
        QList<qint64> tags;
        for (const auto &tag : works.tagOptions())
            if (tag.name == QStringLiteral("绿色封面")) tags.append(tag.id);
        if (!works.insertComplete(work, {}, {}, tags, &error)) {
            qWarning().noquote() << error;
            return 13;
        }
    }

    bool mainWindowSeen = false;
    bool splashClosed = false;
    bool failed = false;
    QTimer observer;
    observer.setInterval(20);
    QObject::connect(&observer, &QTimer::timeout, qApp, [&] {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            if (auto *dialog = qobject_cast<QDialog *>(widget);
                dialog && dialog->isVisible() && dialog->isModal() && !mainWindowSeen) {
                qWarning() << "Unexpected startup dialog:" << dialog->windowTitle();
                failed = true;
                dialog->reject();
                return;
            }
            if (auto *window = dynamic_cast<darkeye::MainWindow *>(widget);
                window && window->isVisible() && !mainWindowSeen) {
                // Prewarm pumps events before Application::run enters exec().
                // Do not finish the test while startup still owns the splash.
                bool starting = false;
                for (QWidget *top : QApplication::topLevelWidgets())
                    starting |= top->objectName() == QStringLiteral("startupSplash");
                if (starting) return;
                if (const auto primary = darkeye::OklchColor::fromString(configuredApp.customPrimaryOklch)) {
                    const auto *themes = qApp->findChild<darkeye::ThemeService *>();
                    failed |= !themes || QColor(themes->customPrimary()) != QColor(primary->hex(gamut));
                }
                mainWindowSeen = true;
                // Check after startup's finish() has returned and the first
                // background services have had a chance to execute.
                QTimer::singleShot(1500, qApp, [&, window] {
#ifdef Q_OS_WIN
                    constexpr auto titleBarHints =
                        Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint;
                    const auto *nativeWindow = window->windowHandle();
                    if ((nativeWindow->flags() & titleBarHints) || nativeWindow->frameMargins().top() <= 0
                        || !window->rect().contains(window->centralWidget()->geometry())) {
                        qWarning() << "Expected a native title bar outside the client area:"
                                   << nativeWindow->flags() << nativeWindow->frameMargins()
                                   << window->centralWidget()->geometry();
                        failed = true;
                    }
#endif
#ifdef Q_OS_MACOS
                    const auto *nativeWindow = window->windowHandle();
                    const auto hasNativeTitleBar = [nativeWindow] {
                        return !nativeWindow->flags().testFlag(Qt::ExpandedClientAreaHint)
                            && nativeWindow->frameMargins().top() > 0;
                    };
                    if (!hasNativeTitleBar()) {
                        qWarning() << "Mac title bar must be outside the client area"
                                   << nativeWindow->flags() << nativeWindow->frameMargins();
                        failed = true;
                    }
#endif
                    if (const auto *screen = window->screen()) {
                        const QSize expected = screen->availableGeometry().size() * 0.85;
                        if (window->size() != expected) {
                            qWarning() << "Unexpected visible startup size:" << window->size()
                                       << "expected" << expected;
                            failed = true;
                        }
                    } else {
                        failed = true;
                    }
                    splashClosed = true;
                    for (QWidget *topLevel : QApplication::topLevelWidgets())
                        if (topLevel->objectName() == QStringLiteral("startupSplash"))
                            splashClosed = false;
                    using darkeye::myads::SidebarSide;
                    auto *workspace = window->findChild<darkeye::myads::WorkspaceWidget *>();
                    auto *scene = window->findChild<darkeye::dvd_scene::DvdSceneWidget *>(
                        QStringLiteral("ShelfDvdScene"));
                    if (!workspace || !scene) {
                        failed = true;
                    } else {
                        failed |= workspace->activePane()->currentContentId() != QStringLiteral("shelf")
                            || !workspace->isSidebarOpen(SidebarSide::Left)
                            || !workspace->isSidebarOpen(SidebarSide::Right);
                        auto *renderer = scene->renderWidget();
                        QElapsedTimer frameWait;
                        frameWait.start();
                        while (renderer->statistics().submittedFrames == 0 && frameWait.elapsed() < 3000)
                            QTest::qWait(20);
                        failed |= !scene->isVisible()
                            || scene->itemCount() != 1 || scene->visibleItemCount() != 1
                            || renderer->statistics().submittedFrames == 0
                            || renderer->statistics().resourceGenerations == 0
                            || renderer->statistics().pixelSize.isEmpty()
                            || renderer->statistics().samples != 4
                            || !renderer->lastError().isEmpty();
                    }
#ifdef Q_OS_WIN
                    window->showMaximized();
                    const bool fitsMaximizedWorkArea = QTest::qWaitFor([&] {
                        const auto *screen = window->screen();
                        const auto *central = window->centralWidget();
                        const QRect content(central->mapToGlobal(QPoint()), central->size());
                        return window->isMaximized() && screen && nativeWindow->frameMargins().top() > 0
                            && content.top() > screen->availableGeometry().top()
                            && screen->availableGeometry().contains(content);
                    }, 3000);
                    if (!fitsMaximizedWorkArea) {
                        qWarning() << "Maximized content must fit below the Windows title bar:"
                                   << window->geometry() << nativeWindow->frameMargins();
                        failed = true;
                    }
#endif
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
                                   << nativeWindow->frameMargins();
                        failed = true;
                    }
#endif
                    QCoreApplication::quit();
                });
            }
        }
    });
    observer.start();
    QTimer::singleShot(20000, qApp, [&] {
        qWarning() << "Startup test timed out; main window/splash closed:"
                   << mainWindowSeen << splashClosed;
        failed = true;
        QCoreApplication::exit(5);
    });
    const int result = application.run();
    if (result != 0 || failed) return 6;
    if (!mainWindowSeen || !splashClosed || !QFileInfo::exists(privateDb)) return 7;
    return 0;
}
