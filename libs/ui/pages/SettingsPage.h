#pragma once

#include "settings/Settings.h"
#include "settings/Paths.h"
#include "database/repositories/ReferenceRepository.h"
#include "darkeye_ui/base/LazyWidget.h"
#include "darkeye_ui/theme/ThemeService.h"

#include <QDialog>
#include <QJsonObject>
#include <QMap>
#include <QSqlDatabase>
#include <QStringList>
#include <QWidget>

#include <functional>

class QActionGroup;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QSpinBox;

namespace darkeye
{

class ColorPicker;
struct OklchColor;
class ToggleSwitch;
class MultiplePathManagement;

class AboutSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit AboutSettingsPage(ThemeService &themeService, QWidget *parent = nullptr,
                               settings::Paths paths = {});

private:
    void lazyLoad() override;

    ThemeService &m_themeService;
    settings::Paths m_runtimePaths;
};

class VideoSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit VideoSettingsPage(QSqlDatabase publicDatabase = {},
                               QWidget *parent = nullptr);

signals:
    void worksChanged();
    void quickWorkRequested(const QStringList &serials);

private:
    void lazyLoad() override;
    void savePlayer();
    void savePaths();
    void browsePlayer();
    void scanMissingSerials();
    void synchronizeVideoUrls();
    [[nodiscard]] QStringList configuredPaths() const;
    void showFilesWithoutSerial(const QList<QPair<QString, QString>> &entries);

    QLineEdit *m_player = nullptr;
    MultiplePathManagement *m_paths = nullptr;
    QSqlDatabase m_publicDatabase;
};

class ShortcutSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit ShortcutSettingsPage(const QString &shortcutsFile, const QActionGroup &actions,
                                  QWidget *parent = nullptr);

private:
    void lazyLoad() override;
    bool saveShortcut(const QString &actionId, const QJsonValue &value);

    QString m_shortcutsFile;
    const QActionGroup &m_actions;
    QJsonObject m_userShortcuts;
};

class CommonSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit CommonSettingsPage(ThemeService &themeService,
                                QWidget *parent = nullptr, QString settingsFile = {});

    [[nodiscard]] QComboBox *themeSelector() const;

private:
    void lazyLoad() override;
    void updatePrimaryPickerState();
    void savePrimaryColor(const OklchColor &color);

    ThemeService &m_themeService;
    QString m_settingsFile;
    QWidget *m_primaryColorRow = nullptr;
    ColorPicker *m_colorPicker = nullptr;
    QComboBox *m_themeSelector = nullptr;
};

class SidebarSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    SidebarSettingsPage(ThemeService &themeService, QString settingsFile, QWidget *parent);

signals:
    void sidebarSettingsChanged();

private:
    void lazyLoad() override;

    ThemeService &m_themeService;
    QString m_settingsFile;
};

struct NavigationSettingsItem
{
    QString id;
    QString title;
    QString iconName;
};

class NavigationSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    NavigationSettingsPage(ThemeService &themeService, QString settingsFile,
                           QList<NavigationSettingsItem> items, QWidget *parent);

signals:
    void navigationBarSettingsChanged();

private:
    void lazyLoad() override;

    ThemeService &m_themeService;
    QString m_settingsFile;
    QList<NavigationSettingsItem> m_items;
};

class CrawlerSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit CrawlerSettingsPage(ThemeService &themeService, QWidget *parent = nullptr);

private:
    void lazyLoad() override;
    void save();
    void browseCollector();
    void startCollector();
    void stopCollector();
    void testCollector();
    void resetCrawlerUrl(QLineEdit *field, const QUrl &value);
    void setCollectorStatus(const QString &status);

    ThemeService &m_themeService;
    QLineEdit *m_workApi = nullptr;
    QLineEdit *m_actressApi = nullptr;
    QLineEdit *m_coverApi = nullptr;
    QLineEdit *m_topActressesApi = nullptr;
    QLineEdit *m_collectorExecutable = nullptr;
    ToggleSwitch *m_autoStartCollector = nullptr;
    QLabel *m_collectorStatus = nullptr;
    quint64 m_collectorStatusRevision = 0;
};

class NfoSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit NfoSettingsPage(QSqlDatabase publicDatabase, settings::Paths paths,
                             QWidget *parent = nullptr);

signals:
    void referencesChanged(ReferenceKind kind);
    void tagsChanged();
    void actressesChanged();
    void actorsChanged();
    void worksChanged();

private:
    void lazyLoad() override;
    void importFile(bool mdcz);
    void importFolder(bool mdcz, bool useVideoPaths);
    void preflightImport(const QStringList &files, const QStringList &roots, bool mdcz);
    QSqlDatabase m_publicDatabase;
    settings::Paths m_paths;
    bool m_batchImportRunning = false;
};

class TranslationSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit TranslationSettingsPage(ThemeService &themeService, QWidget *parent = nullptr);
    ~TranslationSettingsPage() override;

private:
    void lazyLoad() override;
    void save();
    void updateModeFields();
    void browseServerExecutable();
    void browseModel();
    void startLlamaServer();
    void stopLlamaServer();
    void testLlamaServer();
    void testTranslation();
    void updateCommandPreview();
    QStringList llamaArguments() const;
    void setLlamaStatus(const QString &status);
    void appendLlamaLog(const QString &text);
    void applyLlamaPreset();
    void updateLlamaRunButtons();

    ThemeService &m_themeService;
    QLineEdit *m_model = nullptr;
    QLineEdit *m_baseUrl = nullptr;
    QLineEdit *m_apiKey = nullptr;
    QComboBox *m_fallback = nullptr;
    QLineEdit *m_serverExecutable = nullptr;
    QLineEdit *m_modelPath = nullptr;
    QLineEdit *m_host = nullptr;
    QComboBox *m_mode = nullptr;
    QComboBox *m_llamaPreset = nullptr;
    ToggleSwitch *m_mlock = nullptr;
    ToggleSwitch *m_autoSync = nullptr;
    ToggleSwitch *m_autoStart = nullptr;
    QSpinBox *m_timeout = nullptr;
    QSpinBox *m_retries = nullptr;
    QSpinBox *m_port = nullptr;
    QSpinBox *m_contextSize = nullptr;
    QSpinBox *m_gpuLayers = nullptr;
    QSpinBox *m_threads = nullptr;
    QSpinBox *m_threadsBatch = nullptr;
    QSpinBox *m_batchSize = nullptr;
    QSpinBox *m_microBatchSize = nullptr;
    QPlainTextEdit *m_commandPreview = nullptr;
    QPlainTextEdit *m_llamaLog = nullptr;
    QPlainTextEdit *m_testInput = nullptr;
    QPlainTextEdit *m_testOutput = nullptr;
    QLabel *m_llamaStatus = nullptr;
    QPushButton *m_startLlamaButton = nullptr;
    QPushButton *m_stopLlamaButton = nullptr;
};

struct McpSettingsModel final
{
    std::function<QString()> accessTier;
    std::function<bool(const QString &, QString *)> setAccessTier;
    std::function<bool()> readOnly;
    std::function<bool(bool)> setReadOnly;
    std::function<void()> showMergePermissions;
    std::function<void()> showHistory;
    std::function<bool()> isEnabled;
    std::function<bool(bool, QString *)> setEnabled;
    std::function<bool()> isListening;
    std::function<bool(QString *)> rotateToken;
    std::function<bool(bool, bool, QString *)> setPermissions;
    std::function<bool()> allowDetails;
    std::function<bool()> allowSamples;
    std::function<QString()> endpointFilePath;
    std::function<QString()> databasePath;
    std::function<QString()> lastError;
    std::function<QString()> clientConfigurationText;
    std::function<QString()> clientTomlConfigurationText;
    std::function<QString(QString *)> testConnection;
    std::function<QString()> persistenceError;
    std::function<bool(QString *)> retryPersist;

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return static_cast<bool>(isEnabled) || static_cast<bool>(accessTier);
    }
};

class McpSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit McpSettingsPage(ThemeService &themeService, McpSettingsModel model,
                             QWidget *parent = nullptr);

    [[nodiscard]] const McpSettingsModel &model() const noexcept { return m_model; }

private:
    void lazyLoad() override;
    void refreshState();
    void refreshPersistenceStatus();
    void onAccessTierChanged(int index);
    void rotateToken();
    void copyClientConfiguration();
    void copyTomlConfiguration();
    void testConnection();
    void updatePermissions();
    void retryPersist();
    [[nodiscard]] QString currentTier() const;

    ThemeService &m_themeService;
    McpSettingsModel m_model;
    ToggleSwitch *m_allowDetails = nullptr;
    ToggleSwitch *m_allowSamples = nullptr;
    QComboBox *m_tier = nullptr;
    QLabel *m_state = nullptr;
    QLabel *m_database = nullptr;
    QLabel *m_permissions = nullptr;
    QLabel *m_endpoint = nullptr;
    QLabel *m_copyStatus = nullptr;
    QLabel *m_persistStatus = nullptr;
    QPushButton *m_rotateButton = nullptr;
    QPushButton *m_copyButton = nullptr;
    QPushButton *m_copyTomlButton = nullptr;
    QPushButton *m_testButton = nullptr;
    QPushButton *m_retryButton = nullptr;
};

struct DatabaseMaintenanceResult;

class DatabaseSettingsPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit DatabaseSettingsPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                                  settings::Paths paths, ThemeService &themeService,
                                  QWidget *parent = nullptr);

private:
    void lazyLoad() override;
    void createPublicSnapshot();
    void restorePublicSnapshot();
    void createSimpleBackup(bool privateDatabase);
    void restoreSimpleBackup(bool privateDatabase);
    void vacuumDatabases();
    void checkImages();
    void rebuildPrivateLinks();
    void saveWebDavSettings();
    void refreshWebDavCredentialStatus();
    void saveWebDavCredentials();
    void clearWebDavCredentials();
    void testWebDavConnection();
    void uploadLatestBackup();
    void listWebDavBackups();
    void restoreWebDavBackup();
    void showResult(const QString &title, const DatabaseMaintenanceResult &result) const;

    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    settings::Paths m_paths;
    ThemeService &m_themeService;
    ToggleSwitch *m_webDavEnabled = nullptr;
    QLineEdit *m_webDavProfile = nullptr;
    QLineEdit *m_webDavBaseUrl = nullptr;
    QLineEdit *m_webDavRemoteRoot = nullptr;
    QSpinBox *m_webDavTimeout = nullptr;
    ToggleSwitch *m_webDavAutoUpload = nullptr;
    QLabel *m_webDavCredentialStatus = nullptr;
};

class SettingsDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(ThemeService &themeService, const QActionGroup &shortcutActions,
                          QSqlDatabase publicDatabase = {}, QSqlDatabase privateDatabase = {},
                          settings::Paths paths = {},
                          QWidget *parent = nullptr,
                          const QList<NavigationSettingsItem> &navigationItems = {},
                          const McpSettingsModel &mcpSettings = {});

    static constexpr QLatin1StringView workspaceCommandPrefix{"settings_command_"};
    static QMap<QString, QString> workspaceCommands();
    void runWorkspaceCommand(const QString &id);
    [[nodiscard]] QComboBox *themeSelector() const;

signals:
    void navigationBarSettingsChanged();
    void sidebarSettingsChanged();
    void referencesChanged(ReferenceKind kind);
    void tagsChanged();
    void actressesChanged();
    void actorsChanged();
    void worksChanged();
    void quickWorkRequested(const QStringList &serials);

private:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

    ThemeService &m_themeService;
    CommonSettingsPage *m_commonPage = nullptr;
    std::function<void(const QString &)> m_runWorkspaceCommand;
};

} // namespace darkeye
