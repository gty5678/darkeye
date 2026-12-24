#pragma once

#include "DataChangeNotifier.h"

#include "settings/Paths.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "domain/Person.h"
#include "settings/Settings.h"

#include <QElapsedTimer>
#include <QFlags>
#include <QMainWindow>
#include <QMap>
#include <QSqlDatabase>
#include <QSet>
#include <QPointer>

#include <array>
#include <memory>
#include <optional>

class QAction;
class QActionGroup;
class QComboBox;
class QLabel;
class QJsonObject;
class QPushButton;
class QVBoxLayout;
class QUrl;

namespace darkeye
{

namespace myads { struct ContentConfig; class PaneWidget; class WorkspaceWidget; }
class DesktopRuntime;
class CaptureCoordinator;
class WorkspaceController;
class IconButton;
class WorkspaceSearch;
class BatchCoverUpscale;
class SettingsDialog;
class LocalApiServer;
class TagMergeController;
enum class ReferenceKind;

class MainWindow final : public QMainWindow
{
public:
    explicit MainWindow(ThemeService &themeService,
                        QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                        settings::Paths paths, DesktopRuntime &runtime, QWidget *parent = nullptr,
                        TagMergeController *mergeController = nullptr);

    ~MainWindow() override;
    void showInitial();
    /// Connects the HTTP bridge after both the window and local API are constructed.
    void setLocalApiServer(LocalApiServer &api);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
#ifdef Q_OS_WIN
    bool event(QEvent *event) override;
#endif
#ifdef Q_OS_MACOS
    void showEvent(QShowEvent *event) override;
#endif
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void buildUi();
    QWidget *buildNavigationBar(QWidget *parent);
    IconButton *addNavigationButton(QVBoxLayout *column, const QString &id,
                                    const QString &title, const QString &icon);
    void refreshSavedWorkspaceButtons();
    QList<IconButton *> orderedNavigationButtons(const AppSettings &settings) const;
    void updateNavigationBar(const AppSettings &settings);
    void updateSidebarSettings(const AppSettings &settings);
#ifdef Q_OS_MACOS
    void updateMacTitleBarBackground();
#endif
#ifdef Q_OS_WIN
    void updateNativeTitleBarColors();
#endif
    void ensureSettingsDialog();
    void openSettings();
    void startBatchCoverUpscale();
    void populateThemeSelector();
    void changeTheme(int index);
    void registerApplicationActions();
    [[nodiscard]] QWidget *activeBrowsePage() const;
    void scrollActiveBrowsePage(int direction);
    [[nodiscard]] QWidget *activePersonCapturePage() const;
    void captureActivePersonPage();
    void updatePopupBackdrop(const QWidget *hiding);

    ThemeService &m_themeService;
    settings::Paths m_paths;
    BatchCoverUpscale *m_batchCoverUpscale = nullptr;
    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    TagMergeController *m_mergeController = nullptr;
    DesktopRuntime &m_runtime;
    CaptureCoordinator &m_capture;
    DataChangeNotifier &m_changes;
    QWidget *m_navigationBar = nullptr;
    QLabel *m_navigationHint = nullptr;
    QList<IconButton *> m_navigationButtons;
    QVBoxLayout *m_savedWorkspaceButtonsLayout = nullptr;
    myads::WorkspaceWidget *m_workspace = nullptr;
    WorkspaceController *m_controller = nullptr;
    WorkspaceSearch *m_globalSearch = nullptr;
    QWidget *m_popupBackdrop = nullptr;
    QActionGroup *m_shortcutActions = nullptr;
    QList<QAction *> m_navigationActions;
    QSet<QAction *> m_repeatingTextActions;
    QElapsedTimer m_navigationPrefix;
    std::array<QKeyCombination, 4> m_navigationKeys;
    qsizetype m_navigationKeyCount = 0;
    QPointer<SettingsDialog> m_settingsDialog;
    QPointer<QComboBox> m_themeSelector;
};

} // namespace darkeye
