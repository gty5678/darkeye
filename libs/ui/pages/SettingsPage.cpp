#include "ui/pages/SettingsPage.h"
#include "darkeye_ui/theme/Spacing.h"
#include "utils/Documentation.h"
#include "ui/pages/NfoImport.h"
#include "ui/pages/NfoExport.h"
#include "settings/Paths.h"
#include "motion/Motion.h"

#include "darkeye_ui/components/AnimatedIndicators.h"
#include "darkeye_ui/components/ColorPicker.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/LinkCard.h"
#include "darkeye_ui/components/TokenControls.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/IconProvider.h"
#include "ui/components/PathManagement.h"
#include "ui/components/WorkFilter.h"
#include "darkeye_ui/components/TokenViews.h"
#include "crawler/ManagedCollector.h"
#include "cover_maker/UpscaleClient.h"
#include "cover_maker/UpscaleService.h"
#include "services/media/VideoLibraryService.h"
#include "services/external/LlmTranslationService.h"
#include "services/external/LlamaRuntime.h"
#include "services/external/UpdateService.h"
#include "database/DatabaseMaintenanceService.h"
#include "database/WebDavBackupService.h"
#include "database/WebDavCredentialStore.h"
#include "database/SqliteConnection.h"
#include "database/SchemaManager.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/WorkRepository.h"

#include <QAbstractButton>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListView>
#include <QStringListModel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QRegion>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextCursor>
#include <QVBoxLayout>
#include <QUrl>
#include <QProgressDialog>
#include <QPointer>
#include <QImageReader>
#include <QEventLoop>
#include <QThreadPool>
#include <QSettings>
#include <QTimer>
#include <QXmlStreamReader>

#include <tuple>
#include <utility>
#include <algorithm>
#include <atomic>
#include <memory>

namespace darkeye
{
namespace
{

const auto navigationBarVisibilityLabel = QT_TRANSLATE_NOOP("Darkeye", "显示左侧页面导航栏");

struct SidebarSetting {
    const char *label;
    QString objectName;
    bool AppSettings::*member;
};

const SidebarSetting sidebarSettings[] = {
    {QT_TRANSLATE_NOOP("Darkeye", "显示左边栏展开／收起按钮"), QStringLiteral("leftSidebarToggleVisible"),
     &AppSettings::leftSidebarToggleVisible},
    {QT_TRANSLATE_NOOP("Darkeye", "显示右边栏展开／收起按钮"), QStringLiteral("rightSidebarToggleVisible"),
     &AppSettings::rightSidebarToggleVisible},
    {QT_TRANSLATE_NOOP("Darkeye", "焦点离开左边栏时自动收起"), QStringLiteral("leftSidebarAutoCollapse"),
     &AppSettings::leftSidebarAutoCollapse},
    {QT_TRANSLATE_NOOP("Darkeye", "焦点离开右边栏时自动收起"), QStringLiteral("rightSidebarAutoCollapse"),
     &AppSettings::rightSidebarAutoCollapse},
};

struct SettingsCommand
{
    const char *id;
    const char *title;
    const QMetaObject &pageType;
};

const SettingsCommand settingsCommands[] = {
    {"sync_video_paths", QT_TRANSLATE_NOOP("Darkeye", "同步本地视频路径"), VideoSettingsPage::staticMetaObject},
    {"start_collector", QT_TRANSLATE_NOOP("Darkeye", "启动信息服务器（信息补充器）"), CrawlerSettingsPage::staticMetaObject},
    {"start_llama", QT_TRANSLATE_NOOP("Darkeye", "启动 llama.cpp（llama-server）"), TranslationSettingsPage::staticMetaObject},
    {"vacuum_databases", QT_TRANSLATE_NOOP("Darkeye", "数据库清理碎片"), DatabaseSettingsPage::staticMetaObject},
    {"check_images", QT_TRANSLATE_NOOP("Darkeye", "图片数据一致性检查"), DatabaseSettingsPage::staticMetaObject},
    {"backup_public_snapshot", QT_TRANSLATE_NOOP("Darkeye", "全量备份公共数据库"), DatabaseSettingsPage::staticMetaObject},
    {"restore_public_snapshot", QT_TRANSLATE_NOOP("Darkeye", "全量还原公共数据库"), DatabaseSettingsPage::staticMetaObject},
    {"backup_public_database", QT_TRANSLATE_NOOP("Darkeye", "精简备份公共数据库"), DatabaseSettingsPage::staticMetaObject},
    {"restore_public_database", QT_TRANSLATE_NOOP("Darkeye", "精简还原公共数据库"), DatabaseSettingsPage::staticMetaObject},
    {"backup_private_database", QT_TRANSLATE_NOOP("Darkeye", "备份私有数据库"), DatabaseSettingsPage::staticMetaObject},
    {"restore_private_database", QT_TRANSLATE_NOOP("Darkeye", "还原私有数据库"), DatabaseSettingsPage::staticMetaObject},
    {"rebuild_private_links", QT_TRANSLATE_NOOP("Darkeye", "重建私有库与公共库的关联"), DatabaseSettingsPage::staticMetaObject},
    {"test_webdav", QT_TRANSLATE_NOOP("Darkeye", "WebDAV 测试连接"), DatabaseSettingsPage::staticMetaObject},
    {"upload_webdav_backup", QT_TRANSLATE_NOOP("Darkeye", "WebDAV 上传最近一次本地备份"), DatabaseSettingsPage::staticMetaObject},
    {"browse_webdav_backups", QT_TRANSLATE_NOOP("Darkeye", "WebDAV 浏览云端备份"), DatabaseSettingsPage::staticMetaObject},
    {"restore_webdav_backup", QT_TRANSLATE_NOOP("Darkeye", "WebDAV 从云端下载并恢复"), DatabaseSettingsPage::staticMetaObject},
    {"check_update", QT_TRANSLATE_NOOP("Darkeye", "检查更新"), AboutSettingsPage::staticMetaObject},
    {"local_update", QT_TRANSLATE_NOOP("Darkeye", "使用本地安装包更新"), AboutSettingsPage::staticMetaObject},
};

QWidget *operationDialogParent(QWidget *page)
{
    auto *settings = qobject_cast<SettingsDialog *>(page->window());
    if (settings && settings->isHidden() && settings->parentWidget())
        return settings->parentWidget();
    return page;
}

QString detectedDatabaseVersion(const QString &path)
{
    SqliteConnection connection;
    QString error;
    if (!connection.open(path, true, &error)) {
        return QCoreApplication::translate("Darkeye", "未检测到");
    }
    const QString version = connection.schemaVersion(&error);
    if (!error.isEmpty()) {
        return QCoreApplication::translate("Darkeye", "未检测到");
    }
    return version.isEmpty() ? QCoreApplication::translate("Darkeye", "无版本") : version;
}

QString executableFileFilter()
{
#ifdef Q_OS_WIN
    return QCoreApplication::translate("Darkeye", "可执行文件 (*.exe);;所有文件 (*)");
#else
    return QCoreApplication::translate("Darkeye", "可执行文件 (*)");
#endif
}

bool startUpdater(QWidget *parent, const QStringList &additionalArguments)
{
    QString error;
    if (UpdateService::launchUpdater(&error, additionalArguments)) return true;
    QMessageBox::critical(parent, QCoreApplication::translate("Darkeye", "更新失败"), error);
    return false;
}

void addRightAlignedField(QFormLayout *form, QLabel *label, QWidget *field)
{
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(field);
    form->addRow(label, row);
}

ToggleSwitch *addSwitchRow(QFormLayout *form, DesignLabel *label, ThemeService &themeService)
{
    auto *toggle = new ToggleSwitch(40, 24, &themeService, form->parentWidget());
    toggle->setAccessibleName(label->text());
    label->setBuddy(toggle);
    addRightAlignedField(form, label, toggle);
    return toggle;
}

class WorkFilterSettingsPage final : public LazyWidget
{
public:
    WorkFilterSettingsPage(ThemeService &themeService, QString settingsFile, QWidget *parent)
        : LazyWidget(parent), m_themeService(themeService), m_settingsFile(std::move(settingsFile))
    {
    }

private:
    void lazyLoad() override
    {
        auto *layout = new QFormLayout(this);
        layout->setHorizontalSpacing(Spacing::ColumnGap);
        const auto appSettings = settings::app(m_settingsFile);
        const auto addSelector = [this, layout](const QString &label, const QString &name) {
            auto *selector = new DesignComboBox(this);
            selector->setObjectName(name);
            selector->setAccessibleName(label);
            selector->setToolTip(QCoreApplication::translate("Darkeye", "下次初始化作品过滤器时生效"));
            auto *caption = new DesignLabel(label, this);
            caption->setBuddy(selector);
            addRightAlignedField(layout, caption, selector);
            return selector;
        };

        auto *scope = addSelector(QCoreApplication::translate("Darkeye", "初始范围"), QStringLiteral("workFilterInitialScope"));
        WorkFilter::setupScopeSelector(*scope, appSettings.workFilterInitialScope);
        connect(scope, &QComboBox::currentIndexChanged, this, [this, scope] {
            auto appSettings = settings::app(m_settingsFile);
            appSettings.workFilterInitialScope = scope->currentData().toInt();
            settings::saveApp(appSettings, m_settingsFile);
        });

        auto *sort = addSelector(QCoreApplication::translate("Darkeye", "初始排序"), QStringLiteral("workFilterInitialSortOrder"));
        WorkFilter::setupSortSelector(*sort, appSettings.workFilterInitialSortOrder);
        connect(sort, &QComboBox::currentIndexChanged, this, [this, sort] {
            auto appSettings = settings::app(m_settingsFile);
            appSettings.workFilterInitialSortOrder = sort->currentData().toInt();
            settings::saveApp(appSettings, m_settingsFile);
        });

        auto *greenCover =
            addSwitchRow(layout, new DesignLabel(QCoreApplication::translate("Darkeye", "初始过滤器添加绿色封面"), this),
                         m_themeService);
        greenCover->setObjectName(QStringLiteral("workFilterAddGreenCover"));
        greenCover->setToolTip(QCoreApplication::translate("Darkeye", "下次初始化作品过滤器时生效"));
        greenCover->setChecked(appSettings.workFilterAddGreenCover);
        connect(greenCover, &ToggleSwitch::toggled, this, [this](bool enabled) {
            auto appSettings = settings::app(m_settingsFile);
            appSettings.workFilterAddGreenCover = enabled;
            settings::saveApp(appSettings, m_settingsFile);
        });
    }

    ThemeService &m_themeService;
    QString m_settingsFile;
};

class UpscaleSettingsPage final : public LazyWidget
{
public:
    UpscaleSettingsPage(ThemeService &theme, QWidget *parent)
        : LazyWidget(parent), m_theme(theme)
    {}

private:
    void showEvent(QShowEvent *event) override
    {
        LazyWidget::showEvent(event);
        if (!m_url->isModified())
            m_url->setText(cover_maker::UpscaleClient::configuredUrl());
        cover_maker::UpscaleService::instance().checkConnection();
    }

    void lazyLoad() override
    {
        using cover_maker::UpscaleClient;
        using cover_maker::UpscaleService;
        auto &service = UpscaleService::instance();

        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout;
        form->setHorizontalSpacing(Spacing::ColumnGap);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        layout->addLayout(form);
        layout->addStretch();

        auto *executable = new DesignLineEdit(this);
        executable->setText(QDir::toNativeSeparators(UpscaleService::executable()));
        executable->setReadOnly(true);
        auto *browse = new DesignButton(QCoreApplication::translate("Darkeye", "选择文件…"), this);
        auto *clear = new DesignButton(QCoreApplication::translate("Darkeye", "清除"), this);
        auto *pathRow = new QHBoxLayout;
        pathRow->addWidget(executable, 1);
        pathRow->addWidget(browse);
        pathRow->addWidget(clear);
        form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "超分程序"), this), pathRow);

        auto *url = m_url = new DesignLineEdit(this);
        url->setText(UpscaleClient::configuredUrl());
        form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "超分服务地址"), this), url);

        auto *responseTimeout = new TokenSpinBox(this);
        responseTimeout->setRange(UpscaleClient::minResponseTimeoutSeconds, UpscaleClient::maxResponseTimeoutSeconds);
        responseTimeout->setSuffix(QCoreApplication::translate("Darkeye", " 秒"));
        responseTimeout->setKeyboardTracking(false);
        responseTimeout->setValue(UpscaleClient::responseTimeoutSeconds());
        responseTimeout->setToolTip(QCoreApplication::translate("Darkeye",
            "超分请求在这段时间内没有数据传输时会超时。修改后自动保存，对新请求生效。"));
        addRightAlignedField(form, new DesignLabel(QCoreApplication::translate("Darkeye", "返回超时"), this),
                             responseTimeout);
        connect(responseTimeout, &QSpinBox::valueChanged, this, &UpscaleClient::setResponseTimeoutSeconds);

        auto *autoStart = new ToggleSwitch(40, 24, &m_theme, this);
        autoStart->setChecked(UpscaleService::autoStart());
        addRightAlignedField(form, new DesignLabel(QCoreApplication::translate("Darkeye", "打开软件自动启动超分服务"), this),
                             autoStart);
        auto *hint = new DesignLabel(QCoreApplication::translate("Darkeye",
            "本地启动使用本机 HTTP 地址。连接局域网服务时可填写 HTTP 和局域网 IP。"
            "封面制作器和修改作品共用此处的设置。"), this);
        hint->setWordWrap(true);
        form->addRow(hint);

        auto *controls = new QHBoxLayout;
        auto *check = new DesignButton(QCoreApplication::translate("Darkeye", "保存并检测连接"), this);
        auto *start = new DesignButton(QCoreApplication::translate("Darkeye", "启动"), this);
        auto *stop = new DesignButton(QCoreApplication::translate("Darkeye", "停止"), this);
        controls->addWidget(check);
        controls->addWidget(start);
        controls->addWidget(stop);
        controls->addStretch();
        form->addRow(controls);

        auto *connectionStatus = new DesignLabel({}, this);
        auto *processStatus = new DesignLabel({}, this);
        for (auto *label : {connectionStatus, processStatus}) {
            label->setWordWrap(true);
            label->setTextFormat(Qt::PlainText);
        }
        form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "连接状态"), this), connectionStatus);
        form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "本地进程"), this), processStatus);

        connect(browse, &QPushButton::clicked, this, [this, executable] {
#ifdef Q_OS_WIN
            const QString filter = QCoreApplication::translate("Darkeye", "可执行文件 (*.exe)");
#else
            const QString filter;
#endif
            const QString path = QFileDialog::getOpenFileName(this,
                QCoreApplication::translate("Darkeye", "选择 SRkit 可执行文件"),
                UpscaleService::executable(), filter);
            if (!path.isEmpty()) {
                UpscaleService::setExecutable(path);
                executable->setText(QDir::toNativeSeparators(path));
            }
        });
        connect(clear, &QPushButton::clicked, this, [executable] {
            UpscaleService::setExecutable({});
            executable->clear();
        });
        connect(autoStart, &ToggleSwitch::toggled, this, &UpscaleService::setAutoStart);

        const auto saveEndpoint = [this, url] {
            const QString endpoint = url->text().trimmed();
            if (!UpscaleClient::validEndpoint(QUrl(endpoint))) {
                QMessageBox::warning(this, QCoreApplication::translate("Darkeye", "地址无效"),
                    QCoreApplication::translate("Darkeye", "请输入 HTTPS 地址，或使用本机地址、局域网 IP 的 HTTP 地址。"));
                return false;
            }
            if (endpoint != UpscaleClient::configuredUrl())
                UpscaleClient::setConfiguredUrl(endpoint);
            url->setText(endpoint);
            url->setModified(false);
            return true;
        };
        connect(check, &QPushButton::clicked, this, [saveEndpoint, &service] {
            if (saveEndpoint())
                service.checkConnection();
        });
        connect(start, &QPushButton::clicked, this, [saveEndpoint, &service] {
            if (saveEndpoint())
                service.start();
        });
        connect(stop, &QPushButton::clicked, this, [&service] {
            service.stop();
            service.checkConnection();
        });

        const auto updateStatus = [&service, connectionStatus, processStatus, start, stop] {
            connectionStatus->setText(service.connectionStatus());
            processStatus->setText(service.processStatus());
            start->setEnabled(!service.managesProcess());
            stop->setEnabled(service.managesProcess());
        };
        connect(&service, &UpscaleService::statusChanged, this, updateStatus);
        updateStatus();

    }

    ThemeService &m_theme;
    QLineEdit *m_url = nullptr;
};

} // namespace

NfoSettingsPage::NfoSettingsPage(QSqlDatabase publicDatabase, settings::Paths paths, QWidget *parent)
    : LazyWidget(parent), m_publicDatabase(std::move(publicDatabase)), m_paths(std::move(paths)) {}

void NfoSettingsPage::lazyLoad()
{
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "批量导入使用“视频”设置中配置的视频文件夹路径；请先在那里添加有效路径。"), this));
    const auto addButton = [this, layout](const QString &text, const QString &tip, auto callback) {
        auto *button = new DesignButton(text, this); button->setToolTip(tip);
        connect(button, &QPushButton::clicked, this, callback); layout->addWidget(button);
    };
    addButton(QCoreApplication::translate("Darkeye", "选择作品导出 NFO"), QCoreApplication::translate("Darkeye", "按番号或标题选择多部作品并导出到文件夹。"),
              [this] { nfo::chooseWorksToExport(this, m_publicDatabase, m_paths); });
    addButton(QCoreApplication::translate("Darkeye", "从视频路径扫描并导入 Jvedio NFO"), QCoreApplication::translate("Darkeye", "递归查找 .nfo 并预检。"), [this] { importFolder(false, true); });
    addButton(QCoreApplication::translate("Darkeye", "从文件夹导入 Jvedio NFO"), QCoreApplication::translate("Darkeye", "选择任意文件夹后递归导入其中的 .nfo。"), [this] { importFolder(false, false); });
    addButton(QCoreApplication::translate("Darkeye", "从 Jvedio NFO 导入作品"), QCoreApplication::translate("Darkeye", "选择一个 Jvedio/Kodi 风格的 .nfo 文件。"), [this] { importFile(false); });
    layout->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "以下为 MDCZ 风格 NFO 独立导入入口。"), this));
    addButton(QCoreApplication::translate("Darkeye", "从视频路径扫描并导入 MDCZ NFO"), QCoreApplication::translate("Darkeye", "递归查找 .nfo 并预检。"), [this] { importFolder(true, true); });
    addButton(QCoreApplication::translate("Darkeye", "从文件夹导入 MDCZ NFO"), QCoreApplication::translate("Darkeye", "选择任意文件夹后递归导入其中的 .nfo。"), [this] { importFolder(true, false); });
    addButton(QCoreApplication::translate("Darkeye", "从 MDCZ NFO 导入作品"), QCoreApplication::translate("Darkeye", "选择一个 MDCZ 风格的 .nfo 文件。"), [this] { importFile(true); });
    layout->addStretch();
}

void NfoSettingsPage::importFile(bool mdcz)
{
    const QString path = QFileDialog::getOpenFileName(this, QCoreApplication::translate("Darkeye", "选择 NFO 文件"), {}, QCoreApplication::translate("Darkeye", "NFO 文件 (*.nfo);;所有文件 (*.*)"));
    if (path.isEmpty()) return;
    preflightImport({path}, {}, mdcz);
}

void NfoSettingsPage::importFolder(bool mdcz, bool useVideoPaths)
{
    QStringList roots;
    if (useVideoPaths) {
        roots = settings::app().videoPaths;
        if (roots.isEmpty()) {
            QMessageBox::information(this, tr("NFO 导入"), tr("请先配置至少一个有效的视频文件夹路径。"));
            return;
        }
    } else {
        const QString root = QFileDialog::getExistingDirectory(this, tr("选择包含 NFO 的文件夹"));
        if (root.isEmpty())
            return;
        roots.append(root);
    }
    preflightImport({}, roots, mdcz);
}

namespace
{
QString nfoStatusLabel(nfo::Status status)
{
    switch (status) {
    case nfo::Status::New: return NfoSettingsPage::tr("新增");
    case nfo::Status::Existing: return NfoSettingsPage::tr("已存在");
    case nfo::Status::Conflict: return NfoSettingsPage::tr("冲突");
    case nfo::Status::Invalid: return NfoSettingsPage::tr("无效");
    }
    return {};
}

bool confirmNfoImport(QWidget *parent, const QList<nfo::ImportEntry> &entries, nfo::ImportMode mode)
{
    using nfo::Status;
    QDialog dialog(parent);
    dialog.setWindowTitle(NfoSettingsPage::tr("NFO 导入预检"));
    dialog.resize(800, 550);
    auto *layout = new QVBoxLayout(&dialog);
    QMap<Status, qsizetype> counts;
    qsizetype added = 0, updated = 0;
    QStringList rows;
    for (const auto &entry : entries) {
        ++counts[entry.status];
        if (entry.actionable) {
            if (entry.workId) ++updated;
            else ++added;
        }
        const QString name = entry.parsed ? entry.parsed->serial : QFileInfo(entry.path).fileName();
        rows.append(QStringLiteral("%1  ·  %2  ·  %3")
            .arg(nfoStatusLabel(entry.status), name, QFileInfo(entry.path).fileName()));
    }
    layout->addWidget(new QLabel(NfoSettingsPage::tr(
        "%1 个 NFO 文件    新增作品 %2    已存在作品 %3    数据冲突 %4    无效文件 %5")
        .arg(entries.size()).arg(counts[Status::New]).arg(counts[Status::Existing])
        .arg(counts[Status::Conflict]).arg(counts[Status::Invalid]), &dialog));
    if (mode != nfo::ImportMode::Preview) {
        layout->addWidget(new QLabel(NfoSettingsPage::tr("预计新增 %1 部，更新 %2 部，跳过 %3 个文件")
            .arg(added).arg(updated).arg(entries.size() - added - updated), &dialog));
    }
    auto *filter = new QComboBox(&dialog);
    filter->addItem(NfoSettingsPage::tr("全部文件"));
    for (const auto status : {Status::New, Status::Existing, Status::Conflict, Status::Invalid})
        filter->addItem(nfoStatusLabel(status), static_cast<int>(status));
    layout->addWidget(filter);

    QList<qsizetype> visibleRows;
    auto *list = new QListView(&dialog);
    list->setUniformItemSizes(true);
    auto *model = new QStringListModel(list);
    list->setModel(model);
    layout->addWidget(list, 1);
    auto *details = new QPlainTextEdit(&dialog);
    details->setReadOnly(true);
    layout->addWidget(details, 2);
    QObject::connect(list->selectionModel(), &QItemSelectionModel::currentChanged, &dialog,
                     [&, details](const QModelIndex &index) {
        if (!index.isValid())
            return;
        const auto &entry = entries.at(visibleRows.at(index.row()));
        QStringList lines{entry.path};
        if (!entry.message.isEmpty())
            lines.append(entry.message);
        if (entry.differences.isEmpty() && entry.message.isEmpty())
            lines.append(NfoSettingsPage::tr("未发现字段差异。"));
        for (const auto &change : entry.differences) {
            const QString action = mode == nfo::ImportMode::Preview
                ? (change.conflict ? NfoSettingsPage::tr("值冲突") : NfoSettingsPage::tr("有差异"))
                : (change.apply ? (change.conflict ? NfoSettingsPage::tr("替换") : NfoSettingsPage::tr("写入"))
                                : NfoSettingsPage::tr("保留本地"));
            lines.append(NfoSettingsPage::tr("%1  ·  %2\n本地：%3\nNFO：%4")
                .arg(nfo::fieldLabel(change.field), action,
                     change.local.isEmpty() ? NfoSettingsPage::tr("空") : change.local, change.incoming));
        }
        details->setPlainText(lines.join(QStringLiteral("\n\n")));
    });
    const auto refresh = [&, list, model, filter, details] {
        QStringList filtered;
        visibleRows.clear();
        const auto status = static_cast<Status>(filter->currentData().toInt());
        for (qsizetype i = 0; i < entries.size(); ++i) {
            if (filter->currentIndex() == 0 || entries.at(i).status == status) {
                filtered.append(rows.at(i));
                visibleRows.append(i);
            }
        }
        details->clear();
        model->setStringList(filtered);
        if (!filtered.isEmpty())
            list->setCurrentIndex(model->index(0, 0));
    };
    QObject::connect(filter, &QComboBox::currentIndexChanged, &dialog, refresh);
    refresh();
    const bool canWrite = added + updated > 0;
    auto *buttons = new QDialogButtonBox(canWrite ? QDialogButtonBox::Cancel : QDialogButtonBox::Close, &dialog);
    if (canWrite) {
        auto *apply = buttons->addButton(NfoSettingsPage::tr("确认导入"), QDialogButtonBox::AcceptRole);
        apply->setAutoDefault(false);
        buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
    }
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    return dialog.exec() == QDialog::Accepted && canWrite;
}
} // namespace

void NfoSettingsPage::preflightImport(const QStringList &files, const QStringList &roots, bool mdcz)
{
    if (m_batchImportRunning)
        return;
    const QStringList modes{tr("仅新增"), tr("补充缺失"), tr("合并数据"), tr("预览差异")};
    bool accepted = false;
    const QString choice = QInputDialog::getItem(this, tr("NFO 导入模式"),
        tr("补充缺失保留已有值。合并数据使用 NFO 的非空文本、时长和厂商、发行商、系列，并追加演职员、标签和剧照。"),
        modes, 0, false, &accepted);
    if (!accepted)
        return;
    const auto mode = QList{nfo::ImportMode::AddOnly, nfo::ImportMode::FillMissing,
                            nfo::ImportMode::Merge, nfo::ImportMode::Preview}.at(modes.indexOf(choice));
    m_batchImportRunning = true;
    auto *progress = new QProgressDialog(tr("正在扫描并预检 NFO…"), tr("取消"), 0, 0, this);
    progress->setWindowModality(Qt::WindowModal);
    progress->show();
    const auto cancelled = std::make_shared<std::atomic_bool>(false);
    connect(progress, &QProgressDialog::canceled, this, [cancelled] { cancelled->store(true); });
    connect(progress, &QObject::destroyed, qApp, [cancelled] { cancelled->store(true); });

    const QString databasePath = m_publicDatabase.databaseName();
    const settings::Paths paths = m_paths;
    const QPointer<NfoSettingsPage> page(this);
    QThreadPool::globalInstance()->start([=, scanProgress = QPointer(progress)] {
        QStringList found = files;
        for (const auto &root : roots) {
            QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
            while (!cancelled->load() && it.hasNext()) {
                const QString path = it.next();
                if (path.endsWith(QStringLiteral(".nfo"), Qt::CaseInsensitive))
                    found.append(path);
            }
        }
        found.sort();
        found.removeDuplicates();

        QString error;
        QList<nfo::ImportEntry> entries;
        SqliteConnection connection;
        if (!cancelled->load() && !found.isEmpty() && connection.open(databasePath, true, &error)) {
            entries = nfo::preflight(connection.database(), found, mdcz, mode, &error,
                [cancelled] { return cancelled->load(); });
        }
        QMetaObject::invokeMethod(qApp, [=, entries = std::move(entries)] {
            const bool stopped = cancelled->load();
            if (scanProgress) {
                scanProgress->hide();
                scanProgress->deleteLater();
            }
            if (!page)
                return;
            if (stopped || !error.isEmpty() || entries.isEmpty()
                || !confirmNfoImport(page, entries, mode)) {
                page->m_batchImportRunning = false;
                if (!stopped && !error.isEmpty())
                    QMessageBox::warning(page, tr("NFO 预检失败"), error);
                else if (!stopped && entries.isEmpty())
                    QMessageBox::information(page, tr("NFO 导入"), tr("未发现 .nfo 文件。"));
                return;
            }

            const qsizetype total = std::count_if(entries.cbegin(), entries.cend(),
                [](const auto &entry) { return entry.actionable; });
            auto *writing = new QProgressDialog(tr("正在导入 NFO…"), tr("取消"), 0, total, page);
            writing->setWindowModality(Qt::WindowModal);
            writing->setAutoClose(false);
            writing->setAutoReset(false);
            writing->show();
            const auto stop = std::make_shared<std::atomic_bool>(false);
            connect(writing, &QProgressDialog::canceled, page, [stop] { stop->store(true); });
            connect(writing, &QObject::destroyed, qApp, [stop] { stop->store(true); });
            QThreadPool::globalInstance()->start([=, writeProgress = QPointer(writing)] {
                SqliteConnection writer;
                qsizetype added = 0, updated = 0, failed = 0;
                QStringList errors;
                QString message;
                if (!writer.open(databasePath, false, &message)) {
                    failed = total;
                    errors.append(message);
                } else {
                    for (const auto &entry : entries) {
                        if (stop->load())
                            break;
                        if (!entry.actionable)
                            continue;
                        if (nfo::applyEntry(writer.database(), entry, mdcz, mode, paths, &message)) {
                            if (entry.workId) ++updated;
                            else ++added;
                            if (!message.isEmpty() && errors.size() < 8)
                                errors.append(entry.parsed->serial + QStringLiteral(" · ") + message);
                        } else {
                            ++failed;
                            if (errors.size() < 8)
                                errors.append(entry.parsed->serial + QStringLiteral(" · ") + message);
                        }
                        const qsizetype done = added + updated + failed;
                        if (done % 8 == 0 || done == total) {
                            QMetaObject::invokeMethod(qApp, [writeProgress, done] {
                                if (writeProgress)
                                    writeProgress->setValue(done);
                            }, Qt::QueuedConnection);
                        }
                    }
                }
                QMetaObject::invokeMethod(qApp, [=, scanned = entries.size()] {
                    if (writeProgress) {
                        writeProgress->hide();
                        writeProgress->deleteLater();
                    }
                    if (!page)
                        return;
                    page->m_batchImportRunning = false;
                    if (added + updated > 0) {
                        emit page->referencesChanged(ReferenceKind::Maker);
                        emit page->referencesChanged(ReferenceKind::Label);
                        emit page->referencesChanged(ReferenceKind::Series);
                        emit page->tagsChanged();
                        emit page->actressesChanged();
                        emit page->actorsChanged();
                        emit page->worksChanged();
                    }
                    QString result = tr("扫描 %1 个 NFO\n新增 %2 部\n更新 %3 部\n预检跳过 %4 个\n失败 %5 个\n未处理 %6 个")
                        .arg(scanned).arg(added).arg(updated).arg(scanned - total).arg(failed)
                        .arg(total - added - updated - failed);
                    if (!errors.isEmpty())
                        result += QStringLiteral("\n\n") + errors.join(u'\n');
                    QMessageBox::information(page, tr("NFO 导入结果"), result);
                }, Qt::QueuedConnection);
            });
        }, Qt::QueuedConnection);
    });
}

AboutSettingsPage::AboutSettingsPage(ThemeService &themeService, QWidget *parent, settings::Paths paths)
    : LazyWidget(parent), m_themeService(themeService), m_runtimePaths(std::move(paths))
{
}

void AboutSettingsPage::lazyLoad()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, Spacing::PanelMargin, Spacing::M, Spacing::M);
    layout->setSpacing(Spacing::GroupGap);

    const auto addPanel = [this, layout] {
        auto *panel = new QFrame(this);
        panel->setObjectName(QStringLiteral("AboutSoftwarePanel"));
        panel->setAttribute(Qt::WA_StyledBackground);
        auto *panelLayout = new QVBoxLayout(panel);
        panelLayout->setContentsMargins(Spacing::Panel);
        panelLayout->setSpacing(Spacing::ControlGap);
        layout->addWidget(panel);
        return panelLayout;
    };
    const auto sectionTitle = [this](const QString &text) {
        auto *label = new DesignLabel(text, this);
        label->setObjectName(QStringLiteral("AboutSoftwareSectionTitle"));
        return label;
    };

    auto *overview = addPanel();
    auto *identity = new QHBoxLayout;
    identity->setSpacing(Spacing::GroupGap);
    auto *logo = new QLabel(overview->parentWidget());
    logo->setObjectName(QStringLiteral("AboutSoftwareLogo"));
    logo->setFixedSize(64, 64);
    logo->setAlignment(Qt::AlignCenter);
    logo->setPixmap(QIcon(QStringLiteral(":/icons/logo.svg"))
                        .pixmap(logo->size(), logo->devicePixelRatioF()));
    identity->addWidget(logo, 0, Qt::AlignVCenter);
    auto *identityText = new QVBoxLayout;
    identityText->setSpacing(Spacing::XS);
    auto *name = new DesignLabel(QStringLiteral("Darkeye"), overview->parentWidget());
    name->setObjectName(QStringLiteral("AboutSoftwareName"));
    identityText->addWidget(name);
    auto *version = new DesignLabel(
        QCoreApplication::translate("Darkeye", "当前版本 %1").arg(QStringLiteral(DARKEYE_VERSION)),
        overview->parentWidget());
    identityText->addWidget(version);
    identity->addLayout(identityText, 1);
    overview->addLayout(identity);

    auto *updateActions = new QHBoxLayout;
    updateActions->setSpacing(Spacing::ControlGap);
    auto *checkUpdate = new DesignButton(QCoreApplication::translate("Darkeye", "检查更新"), overview->parentWidget());
    checkUpdate->setVariant(QStringLiteral("primary"));
    checkUpdate->setProperty("settingsCommand", QStringLiteral("check_update"));
    checkUpdate->setToolTip(QCoreApplication::translate("Darkeye", "检查官方发布的最新版本。"));
    connect(checkUpdate, &QPushButton::clicked, this, [this, checkUpdate] {
        checkUpdate->setEnabled(false);
        checkUpdate->setText(QCoreApplication::translate("Darkeye", "检查中…"));
        auto *service = new UpdateService(this);
        connect(service, &UpdateService::finished, this,
                [this, checkUpdate, service](const utils::UpdateCheckResult &result) {
            checkUpdate->setText(QCoreApplication::translate("Darkeye", "检查更新"));
            checkUpdate->setEnabled(true);
            service->deleteLater();
            if (!result.success) {
                QMessageBox::critical(operationDialogParent(this), result.title, result.message);
                return;
            }
            if (!result.updateAvailable) {
                QMessageBox::information(operationDialogParent(this), result.title, result.message);
                return;
            }

            const QString prompt = result.message
                + QCoreApplication::translate("Darkeye", "\n\n已检测到新版本。软件将退出以完成更新，是否立即更新？");
            if (QMessageBox::question(operationDialogParent(this), result.title, prompt,
                                      QMessageBox::Yes | QMessageBox::No,
                                      QMessageBox::Yes) != QMessageBox::Yes) {
                QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "已取消更新"),
                                         QCoreApplication::translate("Darkeye", "你已取消更新。"));
                return;
            }
            if (!startUpdater(operationDialogParent(this), {})) return;
            QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "开始更新"),
                                     result.message + QCoreApplication::translate("Darkeye", "\n\n已启动更新程序，软件即将退出完成更新。"));
            QTimer::singleShot(200, qApp, &QCoreApplication::quit);
        });
        service->check(UpdateService::manifestUrl(),
                       QStringLiteral(DARKEYE_VERSION));
    });
    updateActions->addWidget(checkUpdate);

    auto *localUpdate = new DesignButton(QCoreApplication::translate("Darkeye", "使用本地安装包更新…"), overview->parentWidget());
    localUpdate->setProperty("settingsCommand", QStringLiteral("local_update"));
    localUpdate->setToolTip(
        QCoreApplication::translate("Darkeye", "选择从 GitHub Release 下载的 zip 或 tar.zst，由更新程序离线安装。"));
    connect(localUpdate, &QPushButton::clicked, this, [this] {
        const QString explanation = QCoreApplication::translate("Darkeye",
            "本地更新不会校验版本号，请确认所选程序更新包适用于当前系统和架构。\n\n"
            "更新包中的程序文件将被覆盖，原有数据、便携配置及包外文件会保留。\n\n确定继续？");
        if (QMessageBox::question(operationDialogParent(this), QCoreApplication::translate("Darkeye", "覆盖安装说明"), explanation,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
            return;
        const QString packagePath = QFileDialog::getOpenFileName(
            operationDialogParent(this), QCoreApplication::translate("Darkeye", "选择本地安装包"), {},
            QCoreApplication::translate("Darkeye", "安装包 (*.zip *.tar.zst);;ZIP 压缩包 (*.zip);;Zstandard (*.tar.zst);;所有文件 (*.*)"));
        if (packagePath.isEmpty()) return;
        if (!QFileInfo(packagePath).isFile()) {
            QMessageBox::critical(operationDialogParent(this), QCoreApplication::translate("Darkeye", "更新失败"), QCoreApplication::translate("Darkeye", "所选文件无效。"));
            return;
        }
        const QString prompt = QCoreApplication::translate("Darkeye", "将使用以下文件更新：\n%1\n\n软件将退出以完成更新，是否继续？")
                                   .arg(QDir::toNativeSeparators(packagePath));
        if (QMessageBox::question(operationDialogParent(this), QCoreApplication::translate("Darkeye", "使用本地安装包更新"), prompt,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes) {
            QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "已取消更新"), QCoreApplication::translate("Darkeye", "你已取消更新。"));
            return;
        }
        if (!startUpdater(operationDialogParent(this), {QStringLiteral("--local-package"), packagePath})) return;
        QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "开始更新"),
                                 QCoreApplication::translate("Darkeye", "已启动更新程序，软件即将退出完成更新。"));
        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    });

    updateActions->addWidget(localUpdate);
    updateActions->addStretch();
    overview->addLayout(updateActions);

    auto *updateOptions = new QFormLayout;
    updateOptions->setHorizontalSpacing(Spacing::ColumnGap);
    overview->addLayout(updateOptions);
    const QString settingsFile = m_runtimePaths.settingsFile();
    auto *automaticUpdate =
        addSwitchRow(updateOptions,
                     new DesignLabel(QCoreApplication::translate("Darkeye", "自动检查更新并提醒（每周一次）"),
                                     overview->parentWidget()),
                     m_themeService);
    automaticUpdate->setChecked(settings::app(settingsFile).update.checkAndNotify);
    connect(automaticUpdate, &ToggleSwitch::toggled, this,
            [settingsFile](bool enabled) {
        AppSettings saved = settings::app(settingsFile);
        saved.update.checkAndNotify = enabled;
        settings::saveApp(saved, settingsFile);
    });
    auto *directoryPanel = addPanel();
    directoryPanel->addWidget(sectionTitle(QCoreApplication::translate("Darkeye", "运行目录")));
    auto *runtimePaths = new QFormLayout;
    runtimePaths->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    runtimePaths->setRowWrapPolicy(QFormLayout::WrapLongRows);
    runtimePaths->setHorizontalSpacing(Spacing::ColumnGap);
    runtimePaths->setVerticalSpacing(Spacing::ControlGap);
    directoryPanel->addLayout(runtimePaths);
    const auto addRuntimePath = [runtimePaths](const QString &title, const QString &path)
    {
        auto *parent = runtimePaths->parentWidget();
        auto *value = new DesignLabel(QDir::toNativeSeparators(QDir(path).absolutePath()), parent);
        value->setTextFormat(Qt::PlainText);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        value->setWordWrap(true);
        runtimePaths->addRow(new DesignLabel(title, parent), value);
    };
    addRuntimePath(QCoreApplication::translate("Darkeye", "数据目录（data-dir）"), m_runtimePaths.dataDirectory());
    addRuntimePath(QCoreApplication::translate("Darkeye", "配置目录（config）"), m_runtimePaths.configDirectory());
    addRuntimePath(QCoreApplication::translate("Darkeye", "知识库目录（avwiki）"), m_runtimePaths.wikiDirectory());
    auto *resources = addPanel();
    auto *resourceActions = new QHBoxLayout;
    resourceActions->setSpacing(Spacing::ControlGap);
    resourceActions->addWidget(sectionTitle(QCoreApplication::translate("Darkeye", "项目与支持")), 1);
    const auto addExternalButton = [this, resources, resourceActions](const QString &text, const QString &url)
    {
        auto *button = new DesignButton(text, resources->parentWidget());
        connect(button, &QPushButton::clicked, this,
                [url] { QDesktopServices::openUrl(QUrl(url)); });
        resourceActions->addWidget(button);
    };
    addExternalButton(QCoreApplication::translate("Darkeye", "意见反馈"),
                      QStringLiteral("https://github.com/gty5678/darkeye/issues"));
    addExternalButton(QCoreApplication::translate("Darkeye", "版本记录"),
                      utils::changelogUrl().toString());
    resources->addLayout(resourceActions);

    auto *links = new QGridLayout;
    links->setHorizontalSpacing(Spacing::ColumnGap);
    links->setVerticalSpacing(Spacing::ControlGap);
    links->setColumnStretch(0, 1);
    links->setColumnStretch(1, 1);
    const auto addLinks = [this, resources, links](int column, const QString &heading,
                                                  const QList<std::tuple<QString, QString, QString>> &entries)
    {
        auto *parent = resources->parentWidget();
        links->addWidget(new DesignLabel(heading, parent), 0, column);
        int row = 1;
        for (const auto &[title, description, url] : entries) {
            auto *card = new TokenLinkCard(title, description, url, &m_themeService, parent);
            card->setMinimumWidth(0);
            card->setMaximumWidth(QWIDGETSIZE_MAX);
            card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            links->addWidget(card, row++, column);
        }
    };
    const QList<std::tuple<QString, QString, QString>> projects = {
        {QStringLiteral("GitHub"), QCoreApplication::translate("Darkeye", "源代码仓库与问题反馈"),
         utils::projectRepositoryUrl().toString()},
        {QStringLiteral("Discord"), QCoreApplication::translate("Darkeye", "社区讨论与支持频道"),
         QStringLiteral("https://discord.gg/N7wJVNVA")},
        {QCoreApplication::translate("Darkeye", "官网"), QCoreApplication::translate("Darkeye", "产品介绍与主页"),
         QStringLiteral("https://gty5678.github.io/darkeye-webpage/")},
        {QCoreApplication::translate("Darkeye", "Mosaic 桥接器"), QCoreApplication::translate("Darkeye", "信息获取服务与桥接器"),
         QStringLiteral("https://github.com/gty5678/mosaic.git")},
    };
    const QList<std::tuple<QString, QString, QString>> references = {
        {QStringLiteral("mdcz"), QCoreApplication::translate("Darkeye", "开源媒体库元数据刮削与管理"),
         QStringLiteral("https://github.com/ShotHeadman/mdcz")},
        {QStringLiteral("Jvedio"), QCoreApplication::translate("Darkeye", "Windows 本地影片管理与刮削工具"),
         QStringLiteral("https://github.com/hitchao/Jvedio")},
        {QStringLiteral("JavSP"), QCoreApplication::translate("Darkeye", "JAV 刮削工具"),
         QStringLiteral("https://github.com/Yuukiy/JavSP")},
        {QStringLiteral("JAV-JHS"), QCoreApplication::translate("Darkeye", "油猴脚本，站点体验增强"),
         QStringLiteral("https://sleazyfork.org/zh-CN/scripts/558525-jav-jhs")},
    };
    addLinks(0, QCoreApplication::translate("Darkeye", "项目链接"), projects);
    addLinks(1, QCoreApplication::translate("Darkeye", "参考项目"), references);
    resources->addLayout(links);
    layout->addStretch();
}

VideoSettingsPage::VideoSettingsPage(QSqlDatabase publicDatabase,
                                     QWidget *parent)
    : LazyWidget(parent), m_publicDatabase(std::move(publicDatabase))
{
}

void VideoSettingsPage::lazyLoad()
{
    auto *layout = new QVBoxLayout(this);

    auto *playerRow = new QHBoxLayout;
    playerRow->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "本地播放器（可选）："), this));
    m_player = new DesignLineEdit(this);
    m_player->setPlaceholderText(
        QCoreApplication::translate("Darkeye", "留空则使用系统默认程序；书架/DVD 与作品页播放本地文件时生效"));
    m_player->setClearButtonEnabled(true);
    const AppSettings appSettings = settings::app();
    m_player->setText(appSettings.localVideoPlayer);
    playerRow->addWidget(m_player, 1);
    auto *browse = new DesignButton(QCoreApplication::translate("Darkeye", "浏览…"), this);
#ifdef Q_OS_MACOS
    browse->setToolTip(QCoreApplication::translate("Darkeye", "选择播放器应用（如 IINA.app、VLC.app）"));
#else
    browse->setToolTip(QCoreApplication::translate("Darkeye", "选择播放器可执行文件（如 VLC、MPC-HC 等）"));
#endif
    playerRow->addWidget(browse);
    layout->addLayout(playerRow);

    m_paths = new MultiplePathManagement(QCoreApplication::translate("Darkeye", "视频文件夹路径管理："), this);
    m_paths->setObjectName(QStringLiteral("VideoPathManagement"));
    m_paths->setMinimumHeight(300);
    m_paths->loadPaths(appSettings.videoPaths);
    layout->addWidget(m_paths);

    auto *nasHint = new DesignLabel(
        QCoreApplication::translate("Darkeye", "支持通过 SMB 挂载扫描 NAS 上的视频并同步作品的视频路径。"
                       "请先在系统中挂载 SMB 共享，再将挂载后的文件夹添加到上方列表。"),
        this);
    nasHint->setWordWrap(true);
    layout->addWidget(nasHint);

    auto *scan = new DesignButton(QCoreApplication::translate("Darkeye", "扫描本地视频提取番号并录入数据库"), this);
    scan->setToolTip(
        QCoreApplication::translate("Darkeye", "扫描本地视频的路径下的所有视频，并提取视频番号，将没有的番号尝试去抓取信息"));
    layout->addWidget(scan);
    auto *match = new DesignButton(QCoreApplication::translate("Darkeye", "同步作品本地视频路径"), this);
    match->setProperty("settingsCommand", QStringLiteral("sync_video_paths"));
    match->setToolTip(QCoreApplication::translate("Darkeye",
        "扫描已配置文件夹中的视频，从文件名提取番号并与库中作品匹配，"
        "将匹配到的本地绝对路径写入作品表的 video_url（多条英文逗号分隔、去重）；"
        "以本次扫描结果为准完全覆盖，不保留库中旧路径"));
    layout->addWidget(match);

    connect(m_player, &QLineEdit::editingFinished, this, &VideoSettingsPage::savePlayer);
    connect(browse, &QPushButton::clicked, this, &VideoSettingsPage::browsePlayer);
    connect(m_paths, &MultiplePathManagement::pathsChanged, this,
            &VideoSettingsPage::savePaths);
    connect(scan, &QPushButton::clicked, this, &VideoSettingsPage::scanMissingSerials);
    connect(match, &QPushButton::clicked, this, &VideoSettingsPage::synchronizeVideoUrls);
}

void VideoSettingsPage::savePlayer()
{
    AppSettings appSettings = settings::app();
    appSettings.localVideoPlayer = m_player->text().trimmed();
    settings::saveApp(appSettings);
}

void VideoSettingsPage::savePaths()
{
    QStringList paths;
    for (const QString &path : m_paths->paths())
    {
        const QString normalized = path.trimmed();
        if (!normalized.isEmpty() && normalized != QStringLiteral("."))
        {
            paths.append(normalized);
        }
    }
    AppSettings appSettings = settings::app();
    appSettings.videoPaths = paths;
    settings::saveApp(appSettings);
}

void VideoSettingsPage::browsePlayer()
{
#ifdef Q_OS_MACOS
    const QFileInfo currentPlayer(QDir::cleanPath(m_player->text().trimmed()));
    const QString initialFolder = currentPlayer.exists() ? currentPlayer.absolutePath()
                                                        : QStringLiteral("/Applications");
    const QString path = QFileDialog::getOpenFileName(
        this, QCoreApplication::translate("Darkeye", "选择播放器应用"), initialFolder,
        QCoreApplication::translate("Darkeye", "应用程序 (*.app);;所有文件 (*)"));
#else
    const QString path = QFileDialog::getOpenFileName(
        this, QCoreApplication::translate("Darkeye", "选择播放器可执行文件"), QString{},
        executableFileFilter());
#endif
    if (!path.isEmpty())
    {
        m_player->setText(path);
        savePlayer();
    }
}

QStringList VideoSettingsPage::configuredPaths() const
{
    QStringList paths;
    for (const QString &path : m_paths->paths())
    {
        const QString normalized = path.trimmed();
        if (!normalized.isEmpty() && normalized != QStringLiteral("."))
            paths.append(normalized);
    }
    return paths;
}

void VideoSettingsPage::showFilesWithoutSerial(
    const QList<QPair<QString, QString>> &entries)
{
    if (entries.isEmpty()) return;
    constexpr qsizetype limit = 80;
    QStringList lines;
    for (qsizetype index = 0; index < qMin(limit, entries.size()); ++index)
        lines.append(entries.at(index).first + QLatin1Char('\n') + entries.at(index).second);
    QString suffix;
    if (entries.size() > limit)
        suffix = QCoreApplication::translate("Darkeye", "\n\n… 另有 %1 条未列出（共 %2 个文件）")
                     .arg(entries.size() - limit).arg(entries.size());
    QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "无法提取番号"),
                         QCoreApplication::translate("Darkeye", "以下视频未能从文件名识别番号：\n\n")
                             + lines.join(QStringLiteral("\n\n")) + suffix);
}

void VideoSettingsPage::scanMissingSerials()
{
    const QStringList paths = configuredPaths();
    if (paths.isEmpty())
    {
        QMessageBox::information(this, QCoreApplication::translate("Darkeye", "提示"),
                                 QCoreApplication::translate("Darkeye", "请先在上方配置至少一个视频文件夹路径"));
        return;
    }
    const VideoLibraryScanResult result =
        VideoLibraryService(m_publicDatabase).scanMissingSerials(paths);
    if (!result.succeeded)
    {
        QMessageBox::critical(this, QCoreApplication::translate("Darkeye", "扫描失败"), result.errorMessage);
        return;
    }
    showFilesWithoutSerial(result.filesWithoutSerial);
    if (result.missingSerials.isEmpty())
    {
        QMessageBox::information(this, QCoreApplication::translate("Darkeye", "提示"),
                                 QCoreApplication::translate("Darkeye", "本地视频的番号均已存在于数据库中"));
        return;
    }
    emit quickWorkRequested(result.missingSerials);
}

void VideoSettingsPage::synchronizeVideoUrls()
{
    const QStringList paths = configuredPaths();
    if (paths.isEmpty())
    {
        QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "提示"),
                                 QCoreApplication::translate("Darkeye", "请先在设置的「视频」页配置至少一个视频文件夹路径"));
        return;
    }
    const VideoLibraryScanResult result =
        VideoLibraryService(m_publicDatabase).synchronizeVideoUrls(paths);
    if (!result.succeeded)
    {
        QMessageBox::critical(operationDialogParent(this), QCoreApplication::translate("Darkeye", "同步失败"), result.errorMessage);
        return;
    }
    showFilesWithoutSerial(result.filesWithoutSerial);
    if (result.updatedWorks > 0) emit worksChanged();
    QMessageBox::information(
        operationDialogParent(this), QCoreApplication::translate("Darkeye", "完成"),
        QCoreApplication::translate("Darkeye", "共扫描 %1 个视频文件；无法提取番号 %2 个；"
                       "番号在库中无匹配 %3 个；已更新/清理 %4 条作品的 video_url。")
            .arg(result.scannedFiles).arg(result.filesWithoutSerial.size())
            .arg(result.unmatchedSerials).arg(result.updatedWorks));
}

CommonSettingsPage::CommonSettingsPage(ThemeService &themeService,
                                       QWidget *parent, QString settingsFile)
    : LazyWidget(parent), m_themeService(themeService), m_settingsFile(std::move(settingsFile))
{
}

void CommonSettingsPage::lazyLoad()
{
    auto *layout = new QFormLayout(this);
    layout->setHorizontalSpacing(Spacing::ColumnGap);

    m_primaryColorRow = new QWidget(this);
    m_primaryColorRow->setProperty("designScrollMenuContent", true);
    m_primaryColorRow->setObjectName(QStringLiteral("PrimaryColorRow"));
    auto *primaryLayout = new QHBoxLayout(m_primaryColorRow);
    primaryLayout->setContentsMargins(0, 0, 0, 0);
    const QString initialPrimary = ThemeService::sourceTokens(m_themeService.current(),
                                                               m_themeService.customPrimary()).primary;
    m_colorPicker = new ColorPicker(QColor(initialPrimary), false, ColorPicker::Shape::Octagon,
                                    m_primaryColorRow, ThemeService::colorMode());
    primaryLayout->addStretch();
    primaryLayout->addWidget(m_colorPicker);

    m_themeSelector = new DesignComboBox(this);
    m_themeSelector->setAccessibleName(QCoreApplication::translate("Darkeye", "主题"));

    layout->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "主色"), this), m_primaryColorRow);
    layout->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "主题"), this), m_themeSelector);

    const auto appSettings = settings::app(m_settingsFile);
    auto *language = new DesignComboBox(this);
    language->setObjectName(QStringLiteral("interfaceLanguageSelector"));
    language->setAccessibleName(QCoreApplication::translate("Darkeye", "界面语言"));
    language->setToolTip(QCoreApplication::translate("Darkeye", "重启 Darkeye 后应用界面语言。"));
    language->addItem(QStringLiteral("简体中文"), QStringLiteral("zh_CN"));
    language->addItem(QStringLiteral("繁體中文"), QStringLiteral("zh_TW"));
    language->addItem(QStringLiteral("日本語"), QStringLiteral("ja"));
    language->addItem(QStringLiteral("한국어"), QStringLiteral("ko"));
    language->setCurrentIndex(qMax(0, language->findData(appSettings.interfaceLanguage)));
    layout->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "界面语言"), this), language);

    auto *motionLevel = new DesignComboBox(this);
    motionLevel->setObjectName(QStringLiteral("motionLevelSelector"));
    motionLevel->setAccessibleName(QCoreApplication::translate("Darkeye", "动效"));
    motionLevel->addItem(QCoreApplication::translate("Darkeye", "完整"),
                         motion::Motion::toSettings(motion::MotionLevel::Full));
    motionLevel->addItem(QCoreApplication::translate("Darkeye", "减少"),
                         motion::Motion::toSettings(motion::MotionLevel::Reduced));
    motionLevel->addItem(QCoreApplication::translate("Motion", "关闭"),
                         motion::Motion::toSettings(motion::MotionLevel::Off));
    motionLevel->setCurrentIndex(qMax(
        0, motionLevel->findData(motion::Motion::toSettings(motion::Motion::level()))));
    layout->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "动效"), this), motionLevel);
    connect(motionLevel, &QComboBox::currentIndexChanged, this, [this, motionLevel](int index) {
        if (index < 0) return;
        auto updated = settings::app(m_settingsFile);
        updated.motionLevel = motionLevel->itemData(index).toString();
        settings::saveApp(updated, m_settingsFile);
        motion::Motion::setLevel(motion::Motion::fromSettings(updated.motionLevel));
    });

    connect(language, &QComboBox::currentIndexChanged, this, [this, language](int index) {
        if (index < 0) return;
        auto appSettings = settings::app(m_settingsFile);
        appSettings.interfaceLanguage = language->itemData(index).toString();
        settings::saveApp(appSettings, m_settingsFile);
        Toast::showMessage(window(), QCoreApplication::translate("Darkeye", "重启 Darkeye 后应用界面语言。"),
                           Toast::Level::Info, 3000, &m_themeService);
    });

    auto *colorMode = new DesignComboBox(this);
    colorMode->setObjectName(QStringLiteral("colorModeSelector"));
    colorMode->setAccessibleName(QCoreApplication::translate("Darkeye", "颜色模式"));
    colorMode->setToolTip(QCoreApplication::translate("Darkeye", "切换颜色模式后，重启 DarkEye 生效。"));
    colorMode->addItem(QStringLiteral("sRGB"), QStringLiteral("SRGB"));
    colorMode->addItem(QStringLiteral("Display P3"), QStringLiteral("DISPLAY_P3"));
    colorMode->setCurrentIndex(appSettings.colorMode == QStringLiteral("SRGB") ? 0 : 1);
    layout->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "颜色模式"), this), colorMode);
    connect(colorMode, &QComboBox::currentIndexChanged, this, [this, colorMode](int index) {
        if (index < 0) return;
        auto appSettings = settings::app(m_settingsFile);
        appSettings.colorMode = colorMode->itemData(index).toString();
        settings::saveApp(appSettings, m_settingsFile);
        const auto mode = appSettings.colorMode == QStringLiteral("SRGB")
            ? QColorSpace::SRgb : QColorSpace::DisplayP3;
        if (mode != ThemeService::colorMode()) {
            Toast::showMessage(window(), QCoreApplication::translate("Darkeye", "重启 DarkEye 后应用颜色模式。"),
                               Toast::Level::Info, 3000, &m_themeService);
        }
    });
    connect(m_colorPicker, &ColorPicker::oklchConfirmed, this,
            &CommonSettingsPage::savePrimaryColor);
    connect(&m_themeService, &ThemeService::themeChanged, this,
            [this](ThemeId) { updatePrimaryPickerState(); });
    updatePrimaryPickerState();
}

QComboBox *CommonSettingsPage::themeSelector() const
{
    const_cast<CommonSettingsPage *>(this)->initialize();
    return m_themeSelector;
}

void CommonSettingsPage::updatePrimaryPickerState()
{
    const ThemeId theme = m_themeService.current();
    const bool supportsCustomPrimary = theme == ThemeId::Light || theme == ThemeId::Dark;
    m_primaryColorRow->setEnabled(supportsCustomPrimary);
    if (!supportsCustomPrimary) return;
    const QString color = ThemeService::sourceTokens(theme, m_themeService.customPrimary()).primary;
    m_colorPicker->setColor(color);
    const auto appSettings = settings::app(m_settingsFile);
    auto primary = OklchColor::fromString(appSettings.customPrimaryOklch);
    if (!primary) primary = OklchColor::fromHex(appSettings.customPrimary, ThemeTokens::defaultColorSpace);
    m_colorPicker->setOklch(primary);
}

void CommonSettingsPage::savePrimaryColor(const OklchColor &color)
{
    if (m_themeService.current() != ThemeId::Light && m_themeService.current() != ThemeId::Dark)
    {
        return;
    }
    if (!m_themeService.setTheme(m_themeService.current(), color.hex(ThemeService::colorMode()))) return;
    AppSettings appSettings = settings::app(m_settingsFile);
    appSettings.customPrimary = color.hex(ThemeTokens::defaultColorSpace);
    appSettings.customPrimaryOklch = color.toString();
    settings::saveApp(appSettings, m_settingsFile);
    m_colorPicker->setOklch(color);
}

SidebarSettingsPage::SidebarSettingsPage(ThemeService &themeService, QString settingsFile, QWidget *parent)
    : LazyWidget(parent), m_themeService(themeService), m_settingsFile(std::move(settingsFile))
{
}

void SidebarSettingsPage::lazyLoad()
{
    auto *layout = new QFormLayout(this);
    layout->setHorizontalSpacing(Spacing::ColumnGap);
    const auto appSettings = settings::app(m_settingsFile);
    for (const auto &setting : sidebarSettings) {
        auto *toggle = addSwitchRow(layout, new DesignLabel(QCoreApplication::translate("Darkeye", setting.label), this), m_themeService);
        toggle->setObjectName(setting.objectName);
        toggle->setChecked(appSettings.*setting.member);
        connect(toggle, &ToggleSwitch::toggled, this, [this, member = setting.member](bool enabled) {
            auto appSettings = settings::app(m_settingsFile);
            appSettings.*member = enabled;
            settings::saveApp(appSettings, m_settingsFile);
            emit sidebarSettingsChanged();
        });
    }
}

NavigationSettingsPage::NavigationSettingsPage(ThemeService &themeService, QString settingsFile,
                                               QList<NavigationSettingsItem> items, QWidget *parent)
    : LazyWidget(parent), m_themeService(themeService), m_settingsFile(std::move(settingsFile)),
      m_items(std::move(items))
{
}

void NavigationSettingsPage::lazyLoad()
{
    auto *layout = new QFormLayout(this);
    layout->setHorizontalSpacing(Spacing::ColumnGap);
    layout->setVerticalSpacing(Spacing::ControlGap);
    const auto appSettings = settings::app(m_settingsFile);
    auto *navigationBar = addSwitchRow(layout, new DesignLabel(QCoreApplication::translate("Darkeye", navigationBarVisibilityLabel), this),
                                       m_themeService);
    navigationBar->setObjectName(QStringLiteral("navigationBarVisible"));
    navigationBar->setChecked(appSettings.navigationBarVisible);
    connect(navigationBar, &ToggleSwitch::toggled, this, [this](bool visible) {
        auto appSettings = settings::app(m_settingsFile);
        appSettings.navigationBarVisible = visible;
        settings::saveApp(appSettings, m_settingsFile);
        emit navigationBarSettingsChanged();
    });

    auto *items = new TokenListWidget(this);
    items->setObjectName(QStringLiteral("navigationItems"));
    items->setAccessibleName(QCoreApplication::translate("Darkeye", "导航栏"));
    const auto instructions = QCoreApplication::translate("Darkeye", "勾选要显示的项目，可拖动调整顺序。");
    items->setAccessibleDescription(instructions);
    auto *hint = new DesignLabel(instructions, this);
    hint->setObjectName(QStringLiteral("navigationItemsHint"));
    hint->setWordWrap(true);
    layout->addRow(hint);

    items->setUniformItemSizes(true);
    items->setIconSize(QSize(18, 18));
    items->setMouseTracking(true);
    items->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    items->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    items->setDragDropMode(QAbstractItemView::InternalMove);
    items->setDragDropOverwriteMode(false);
    items->setDefaultDropAction(Qt::MoveAction);
    items->setDropIndicatorShown(true);
    constexpr int iconNameRole = Qt::UserRole + 1;
    for (const auto &[id, title, iconName] : m_items) {
        auto *item = new QListWidgetItem(title, items);
        item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
        item->setData(Qt::UserRole, id);
        item->setData(iconNameRole, iconName);
        item->setToolTip(title);
        item->setCheckState(appSettings.hiddenNavigationItems.contains(id) ? Qt::Unchecked : Qt::Checked);
    }
    layout->addRow(items);

    auto *buttons = new QHBoxLayout;
    auto *moveUp = new DesignButton(QCoreApplication::translate("Darkeye", "上移"), this);
    auto *moveDown = new DesignButton(QCoreApplication::translate("Darkeye", "下移"), this);
    moveUp->setObjectName(QStringLiteral("navigationMoveUp"));
    moveDown->setObjectName(QStringLiteral("navigationMoveDown"));
    for (auto *button : {moveUp, moveDown}) {
        button->setIconSize(QSize(16, 16));
        button->setAutoDefault(false);
    }
    const auto refreshIcons = [this, items, moveUp, moveDown] {
        const QColor color(m_themeService.currentTokens().icon);
        const QSignalBlocker blocker(items);
        for (int row = 0; row < items->count(); ++row) {
            auto *item = items->item(row);
            item->setIcon(IconProvider::builtIn(item->data(iconNameRole).toString(), items->iconSize(), color));
        }
        moveUp->setIcon(IconProvider::builtIn(QStringLiteral("arrow_up"), moveUp->iconSize(), color));
        moveDown->setIcon(IconProvider::builtIn(QStringLiteral("arrow_down"), moveDown->iconSize(), color));
    };
    refreshIcons();
    connect(&m_themeService, &ThemeService::themeChanged, this, refreshIcons);
    buttons->addWidget(moveUp);
    buttons->addWidget(moveDown);
    buttons->addStretch();
    layout->addRow(buttons);

    const auto updateMoveButtons = [items, moveUp, moveDown](int row) {
        moveUp->setEnabled(row > 0);
        moveDown->setEnabled(row >= 0 && row + 1 < items->count());
    };
    connect(items, &QListWidget::currentRowChanged, this, updateMoveButtons);
    connect(items->model(), &QAbstractItemModel::rowsMoved, this, [items, updateMoveButtons] {
        updateMoveButtons(items->currentRow());
    });
    updateMoveButtons(items->currentRow());

    connect(items, &QListWidget::itemChanged, this, [this](const QListWidgetItem *item) {
        auto appSettings = settings::app(m_settingsFile);
        const auto id = item->data(Qt::UserRole).toString();
        appSettings.hiddenNavigationItems.removeAll(id);
        if (item->checkState() == Qt::Unchecked)
            appSettings.hiddenNavigationItems.append(id);
        settings::saveApp(appSettings, m_settingsFile);
        emit navigationBarSettingsChanged();
    });

    connect(items->model(), &QAbstractItemModel::rowsMoved, this, [this, items] {
        auto appSettings = settings::app(m_settingsFile);
        appSettings.navigationItemOrder.clear();
        for (int index = 0; index < items->count(); ++index)
            appSettings.navigationItemOrder.append(items->item(index)->data(Qt::UserRole).toString());
        settings::saveApp(appSettings, m_settingsFile);
        emit navigationBarSettingsChanged();
    });

    const auto moveItem = [items](int offset) {
        const int row = items->currentRow();
        const int destination = row + offset;
        if (row < 0 || destination < 0 || destination >= items->count())
            return;

        // Moving down inserts before the row after the destination.
        const int insertionRow = offset > 0 ? destination + 1 : destination;
        if (items->model()->moveRow({}, row, {}, insertionRow))
            items->scrollToItem(items->currentItem());
    };
    connect(moveUp, &QPushButton::clicked, this, [moveItem] { moveItem(-1); });
    connect(moveDown, &QPushButton::clicked, this, [moveItem] { moveItem(1); });
}

CrawlerSettingsPage::CrawlerSettingsPage(ThemeService &themeService, QWidget *parent)
    : LazyWidget(parent), m_themeService(themeService)
{
}

void CrawlerSettingsPage::lazyLoad()
{
    const CrawlerSettings values = settings::crawler();
    auto *layout = new QVBoxLayout(this);
    const auto wrappingLabel = [this](const QString &text) {
        auto *label = new DesignLabel(text, this);
        label->setWordWrap(true);
        return label;
    };
    layout->addWidget(wrappingLabel(QCoreApplication::translate("Darkeye", "<h3>外部信息服务</h3>")));
    auto *openExtensions = new DesignButton(
        QCoreApplication::translate("Darkeye", "打开浏览器扩展文件夹"), this);
    layout->addWidget(openExtensions, 0, Qt::AlignLeft);
    connect(openExtensions, &QPushButton::clicked, this, [this] {
        const QString directory = settings::Paths().bundledBrowserExtensionsDirectory();
        if (QFileInfo(directory).isDir() && QDesktopServices::openUrl(QUrl::fromLocalFile(directory)))
            return;
        QMessageBox::warning(operationDialogParent(this),
            QCoreApplication::translate("Darkeye", "无法打开文件夹"),
            QCoreApplication::translate("Darkeye", "无法打开浏览器扩展文件夹：%1")
                .arg(QDir::toNativeSeparators(directory)));
    });
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(Spacing::ColumnGap);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    const auto addUrlRow = [this, form](const QString &label, const QUrl &value,
                                        const QUrl &defaultValue, QLineEdit **field) {
        *field = new DesignLineEdit(this);
        (*field)->setText(value.toString());
        (*field)->setClearButtonEnabled(true);
        auto *row = new QWidget(this);
        row->setProperty("designScrollMenuContent", true);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *reset = new DesignButton(QCoreApplication::translate("Darkeye", "还原默认"), row);
        rowLayout->addWidget(*field, 1);
        rowLayout->addWidget(reset);
        form->addRow(new DesignLabel(label, this), row);
        connect(*field, &QLineEdit::editingFinished, this, &CrawlerSettingsPage::save);
        connect(reset, &QPushButton::clicked, this,
                [this, field, defaultValue] { resetCrawlerUrl(*field, defaultValue); });
    };
    const CrawlerSettings defaults;
    addUrlRow(QCoreApplication::translate("Darkeye", "作品 API 前缀"), values.workApiBaseUrl, defaults.workApiBaseUrl, &m_workApi);
    addUrlRow(QCoreApplication::translate("Darkeye", "女优 API 前缀"), values.actressApiBaseUrl, defaults.actressApiBaseUrl, &m_actressApi);
    addUrlRow(QCoreApplication::translate("Darkeye", "图片下载 API"), values.coverFetchApiUrl, defaults.coverFetchApiUrl, &m_coverApi);
    addUrlRow(QCoreApplication::translate("Darkeye", "热门女优 API"), values.topActressesApiUrl, defaults.topActressesApiUrl, &m_topActressesApi);
    auto *apiRules = wrappingLabel(QCoreApplication::translate("Darkeye",
        "接口地址使用 HTTP 或 HTTPS。默认服务地址为 %1。\n\n"
        "作品 · GET /api/v1/work/{serial}\n"
        "填写到 /work 的地址前缀。程序会编码并追加番号。"
        "成功响应包含布尔值 ok: true 和非空的作品对象 data。\n\n"
        "女优 · GET /api/v1/actress/{name}\n"
        "填写到 /actress 的地址前缀。程序会编码并追加日文名，"
        "有已保存的链接时会附带 minnano_url 查询参数。"
        "成功响应包含布尔值 ok: true，资料可放在 data 对象中或直接放在响应顶层。\n\n"
        "图片下载 · POST /api/v1/image\n"
        "填写完整地址。请求类型为 application/json，请求体为 {\"url\":\"图片原始地址\"}。"
        "成功响应包含布尔值 success: true，image 为 Base64 编码的图片。\n\n"
        "热门女优 · GET /api/v1/top-actresses\n"
        "填写完整地址。成功响应包含布尔值 ok: true 和日文姓名数组 names，程序最多读取前 50 项。\n\n"
        "以上四个接口均返回 JSON 对象。「测试」根据作品 API 前缀请求 GET /api/v1/exist，"
        "检查中转服务和浏览器插件的连接状态。")
        .arg(collectorBridgeUrl(defaults.workApiBaseUrl)));
    apiRules->setTextFormat(Qt::PlainText);
    apiRules->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "接口规则"), this), apiRules);

    m_collectorExecutable = new DesignLineEdit(this);
    m_collectorExecutable->setText(values.collectorExecutable);
    m_collectorExecutable->setPlaceholderText(QCoreApplication::translate("Darkeye", "可选：信息补充器的可执行文件"));
    m_collectorExecutable->setToolTip(QCoreApplication::translate("Darkeye", "相对路径以 DarkEye 主程序所在目录为基准。"));
    m_collectorExecutable->setClearButtonEnabled(true);
    auto *collectorRow = new QHBoxLayout;
    collectorRow->addWidget(m_collectorExecutable, 1);
    auto *browse = new DesignButton(QCoreApplication::translate("Darkeye", "浏览…"), this);
    collectorRow->addWidget(browse);
    form->addRow(wrappingLabel(QCoreApplication::translate("Darkeye", "信息补充器可执行文件")), collectorRow);
    m_autoStartCollector = new ToggleSwitch(40, 24, &m_themeService, this);
    m_autoStartCollector->setChecked(values.autoStartCollector);
    addRightAlignedField(form, wrappingLabel(QCoreApplication::translate("Darkeye", "打开软件自动启动信息补充器")),
                         m_autoStartCollector);
    auto *controls = new QWidget(this);
    controls->setProperty("designScrollMenuContent", true);
    auto *controlsLayout = new QHBoxLayout(controls);
    controlsLayout->setContentsMargins(0, 0, 0, 0);
    auto *start = new DesignButton(QCoreApplication::translate("Darkeye", "启动"), controls);
    auto *stop = new DesignButton(QCoreApplication::translate("Darkeye", "关闭"), controls);
    auto *test = new DesignButton(QCoreApplication::translate("Darkeye", "测试"), controls);
    start->setProperty("settingsCommand", QStringLiteral("start_collector"));
    start->setToolTip(QCoreApplication::translate("Darkeye", "独立启动信息补充器；程序退出时不会结束该进程。"));
    stop->setToolTip(QCoreApplication::translate("Darkeye", "查找并结束本机运行的信息补充器进程。"));
    test->setToolTip(QCoreApplication::translate("Darkeye", "检测中转服务和浏览器插件的连接状态。"));
    controlsLayout->addWidget(start);
    controlsLayout->addWidget(stop);
    controlsLayout->addWidget(test);
    controlsLayout->addStretch();
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "信息服务器控制"), this), controls);
    m_collectorStatus = wrappingLabel(QCoreApplication::translate("Darkeye", "状态：未检测"));
    m_collectorStatus->setTextFormat(Qt::PlainText);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "运行状态"), this), m_collectorStatus);
    layout->addLayout(form);
    layout->addStretch();

    connect(m_collectorExecutable, &QLineEdit::editingFinished, this, &CrawlerSettingsPage::save);
    connect(browse, &QPushButton::clicked, this, &CrawlerSettingsPage::browseCollector);
    connect(m_autoStartCollector, &ToggleSwitch::toggled, this,
            [this](bool) { save(); });
    connect(start, &QPushButton::clicked, this, &CrawlerSettingsPage::startCollector);
    connect(stop, &QPushButton::clicked, this, &CrawlerSettingsPage::stopCollector);
    connect(test, &QPushButton::clicked, this, &CrawlerSettingsPage::testCollector);
    QTimer::singleShot(0, this, [this] {
        if (m_collectorStatusRevision == 0) testCollector();
    });
}

void CrawlerSettingsPage::save()
{
    CrawlerSettings values = settings::crawler();
    values.workApiBaseUrl = QUrl::fromUserInput(m_workApi->text().trimmed());
    values.actressApiBaseUrl = QUrl::fromUserInput(m_actressApi->text().trimmed());
    values.coverFetchApiUrl = QUrl::fromUserInput(m_coverApi->text().trimmed());
    values.topActressesApiUrl = QUrl::fromUserInput(m_topActressesApi->text().trimmed());
    values.collectorExecutable = m_collectorExecutable->text().trimmed();
    values.autoStartCollector = m_autoStartCollector->isChecked();
    settings::saveCrawler(values);
}

void CrawlerSettingsPage::browseCollector()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QCoreApplication::translate("Darkeye", "选择信息补充器可执行文件"), QString{},
        executableFileFilter());
    if (!path.isEmpty())
    {
        m_collectorExecutable->setText(path);
        save();
    }
}

void CrawlerSettingsPage::resetCrawlerUrl(QLineEdit *field, const QUrl &value)
{
    field->setText(value.toString());
    save();
}

void CrawlerSettingsPage::setCollectorStatus(const QString &status)
{
    if (!m_collectorStatus) return;
    ++m_collectorStatusRevision;

    // Network errors can include URLs or hostnames without any spaces.
    static const QRegularExpression longToken(QStringLiteral("([!-~]{20})(?=[!-~])"));
    QString displayStatus = status;
    displayStatus.replace(longToken, QStringLiteral("\\1\u200B"));
    m_collectorStatus->setText(QCoreApplication::translate("Darkeye", "状态：") + displayStatus);
}

void CrawlerSettingsPage::startCollector()
{
    save();
    const QString executable = settings::crawler().collectorExecutable;
    m_collectorExecutable->setText(executable);
    if (executable.isEmpty()) {
        QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "提示"), QCoreApplication::translate("Darkeye", "请先选择信息补充器可执行文件。"));
        return;
    }
    if (!collectorRuntime().startDetached(executable)) {
        setCollectorStatus(QCoreApplication::translate("Darkeye", "启动失败"));
        QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "无法启动"), QCoreApplication::translate("Darkeye", "无法启动信息补充器：%1").arg(executable));
        return;
    }
    setCollectorStatus(QCoreApplication::translate("Darkeye", "已启动，等待服务就绪…"));
    QTimer::singleShot(1000, this, [this, revision = m_collectorStatusRevision] {
        if (revision == m_collectorStatusRevision) testCollector();
    });
}

void CrawlerSettingsPage::stopCollector()
{
    save();
    switch (collectorRuntime().stopRunning(settings::crawler().collectorExecutable)) {
    case ManagedCollector::StopResult::Stopped:
        setCollectorStatus(QCoreApplication::translate("Darkeye", "本地信息补充器已关闭"));
        break;
    case ManagedCollector::StopResult::NotFound:
        setCollectorStatus(QCoreApplication::translate("Darkeye", "未找到运行中的本地信息补充器"));
        break;
    case ManagedCollector::StopResult::Failed:
        setCollectorStatus(QCoreApplication::translate("Darkeye", "关闭本地信息补充器失败"));
        break;
    }
}

void CrawlerSettingsPage::testCollector()
{
    save();
    const QUrl endpoint = collectorProbeUrl(QUrl::fromUserInput(m_workApi->text().trimmed()));
    if (!endpoint.isValid() || endpoint.scheme().isEmpty()) {
        setCollectorStatus(QCoreApplication::translate("Darkeye", "地址无效"));
        return;
    }
    setCollectorStatus(QCoreApplication::translate("Darkeye", "检测服务…"));
    auto *manager = new QNetworkAccessManager(this);
    QNetworkRequest request(endpoint);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply = manager->get(request);
    auto *timeout = new QTimer(reply);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, [reply] { reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, manager, revision = m_collectorStatusRevision] {
        if (revision == m_collectorStatusRevision) {
            if (reply->error() != QNetworkReply::NoError) {
                setCollectorStatus(QCoreApplication::translate("Darkeye", "未启动或不可达：") + reply->errorString());
            } else {
                const auto response = QJsonDocument::fromJson(reply->readAll()).object();
                const auto extensionConnected = response.value(QStringLiteral("extension_connected"));
                if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
                    || !response.value(QStringLiteral("ok")).toBool()) {
                    setCollectorStatus(QCoreApplication::translate("Darkeye", "中转服务响应异常"));
                } else if (!extensionConnected.isBool()) {
                    setCollectorStatus(QCoreApplication::translate("Darkeye", "中转服务在线，无法确认浏览器插件状态"));
                } else if (extensionConnected.toBool()) {
                    setCollectorStatus(QCoreApplication::translate("Darkeye", "浏览器插件已连接"));
                } else {
                    setCollectorStatus(QCoreApplication::translate("Darkeye", "中转服务在线，浏览器插件未连接"));
                }
            }
        }
        reply->deleteLater(); manager->deleteLater();
    });
    timeout->start(5000);
}

TranslationSettingsPage::TranslationSettingsPage(ThemeService &themeService, QWidget *parent)
    : LazyWidget(parent), m_themeService(themeService)
{
}

TranslationSettingsPage::~TranslationSettingsPage() = default;

void TranslationSettingsPage::lazyLoad()
{
    const TranslationSettings values = settings::translation();
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(Spacing::ColumnGap);
    const auto spin = [this](int minimum, int maximum, int value) {
        auto *control = new TokenSpinBox(this);
        control->setRange(minimum, maximum);
        control->setValue(value);
        connect(control, &QSpinBox::valueChanged, this, [this](int) { save(); });
        return control;
    };

    const auto line = [this](QFormLayout *target, const QString &label, const QString &value,
                             QLineEdit **field) {
        *field = new DesignLineEdit(this);
        (*field)->setText(value);
        (*field)->setClearButtonEnabled(true);
        target->addRow(new DesignLabel(label, this), *field);
        connect(*field, &QLineEdit::editingFinished, this, &TranslationSettingsPage::save);
    };
    line(form, QCoreApplication::translate("Darkeye", "模型"), values.model, &m_model);
    line(form, QStringLiteral("Base URL"), values.baseUrl, &m_baseUrl);
    line(form, QStringLiteral("API Key"), values.apiKey, &m_apiKey);
    m_model->setPlaceholderText(QCoreApplication::translate("Darkeye", "例如: deepseek-chat / gpt-4.1-mini"));
    m_baseUrl->setPlaceholderText(QCoreApplication::translate("Darkeye", "例如: https://api.openai.com/v1"));
    m_apiKey->setPlaceholderText(QCoreApplication::translate("Darkeye", "输入 API Key"));
    m_timeout = spin(1, 120, values.timeoutSeconds);
    m_retries = spin(0, 10, values.retries);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "超时（秒）"), this), m_timeout);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "重试次数"), this), m_retries);
    m_fallback = new DesignComboBox(this);
    m_fallback->addItem(QCoreApplication::translate("Darkeye", "失败返回空字符串"), QStringLiteral("empty"));
    m_fallback->addItem(QCoreApplication::translate("Darkeye", "失败返回原文"), QStringLiteral("source"));
    m_fallback->setCurrentIndex(m_fallback->findData(values.fallback.trimmed().toLower()));
    if (m_fallback->currentIndex() < 0) m_fallback->setCurrentIndex(0);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "失败回退"), this), m_fallback);
    m_testInput = new DesignPlainTextEdit(this);
    m_testInput->setPlaceholderText(QCoreApplication::translate("Darkeye", "输入要测试翻译的文本（日文）"));
    m_testInput->setFixedHeight(96);
    m_testOutput = new DesignPlainTextEdit(this);
    m_testOutput->setReadOnly(true);
    m_testOutput->setFixedHeight(96);
    auto *testTranslationButton = new DesignButton(QCoreApplication::translate("Darkeye", "测试翻译"), this);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "测试输入"), this), m_testInput);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "测试输出"), this), m_testOutput);
    form->addRow(testTranslationButton);
    layout->addLayout(form);

    layout->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "<h3>llama.cpp 辅助</h3>"), this));
    auto *llamaForm = new QFormLayout;
    llamaForm->setHorizontalSpacing(Spacing::ColumnGap);
    auto *llamaLinks = new QWidget(this);
    llamaLinks->setProperty("designScrollMenuContent", true);
    auto *llamaLinksLayout = new QHBoxLayout(llamaLinks);
    llamaLinksLayout->setContentsMargins(0, 0, 0, 0);
    const auto addLlamaLink = [this, llamaLinksLayout](const QString &text, const QString &url) {
        auto *button = new DesignButton(text, this);
        connect(button, &QPushButton::clicked, this,
                [url] { QDesktopServices::openUrl(QUrl(url)); });
        llamaLinksLayout->addWidget(button);
    };
    addLlamaLink(QCoreApplication::translate("Darkeye", "打开 llama.cpp Releases"),
                 QStringLiteral("https://github.com/ggml-org/llama.cpp/releases"));
    addLlamaLink(QCoreApplication::translate("Darkeye", "打开 7B 模型页"),
                 QStringLiteral("https://huggingface.co/SakuraLLM/Sakura-7B-Qwen2.5-v1.0-GGUF/tree/main"));
    addLlamaLink(QCoreApplication::translate("Darkeye", "打开 14B 模型页"),
                 QStringLiteral("https://huggingface.co/SakuraLLM/Sakura-14B-Qwen3-v1.5-GGUF/tree/main"));
    addLlamaLink(QCoreApplication::translate("Darkeye", "打开教程"),
                 utils::documentationUrl(QStringLiteral("usage/#llamacpp")).toString());
    llamaLinksLayout->addStretch();
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "快速下载"), this), llamaLinks);
    m_serverExecutable = new DesignLineEdit(this);
    m_serverExecutable->setText(values.llama.serverExecutable);
    m_serverExecutable->setPlaceholderText(QCoreApplication::translate("Darkeye", "llama-server 的绝对路径"));
    m_modelPath = new DesignLineEdit(this);
    m_modelPath->setText(values.llama.modelPath);
    m_modelPath->setPlaceholderText(QCoreApplication::translate("Darkeye", "GGUF 模型文件路径"));
    connect(m_serverExecutable, &QLineEdit::editingFinished, this, &TranslationSettingsPage::save);
    connect(m_modelPath, &QLineEdit::editingFinished, this, &TranslationSettingsPage::save);
    auto *serverBrowse = new DesignButton(QCoreApplication::translate("Darkeye", "浏览…"), this);
    auto *modelBrowse = new DesignButton(QCoreApplication::translate("Darkeye", "浏览…"), this);
    auto *serverRow = new QHBoxLayout;
    serverRow->addWidget(m_serverExecutable, 1);
    serverRow->addWidget(serverBrowse);
    auto *modelRow = new QHBoxLayout;
    modelRow->addWidget(m_modelPath, 1);
    modelRow->addWidget(modelBrowse);
    llamaForm->addRow(new DesignLabel(QStringLiteral("llama-server"), this), serverRow);
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "GGUF 模型"), this), modelRow);
    m_host = new DesignLineEdit(this);
    m_host->setText(values.llama.host);
    m_host->setPlaceholderText(QStringLiteral("127.0.0.1"));
    connect(m_host, &QLineEdit::editingFinished, this, &TranslationSettingsPage::save);
    m_port = spin(1, 65535, values.llama.port);
    auto *hostRow = new QHBoxLayout;
    hostRow->addWidget(new DesignLabel(QStringLiteral("host"), this));
    hostRow->addWidget(m_host, 1);
    hostRow->addWidget(new DesignLabel(QStringLiteral("port"), this));
    hostRow->addWidget(m_port);
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "监听地址"), this), hostRow);
    m_mode = new DesignComboBox(this);
    m_mode->addItem(QStringLiteral("GPU"), QStringLiteral("gpu"));
    m_mode->addItem(QStringLiteral("CPU"), QStringLiteral("cpu"));
    m_mode->setCurrentIndex(m_mode->findData(values.llama.mode.trimmed().toLower()));
    if (m_mode->currentIndex() < 0) m_mode->setCurrentIndex(0);
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "运行模式"), this), m_mode);
    m_llamaPreset = new DesignComboBox(this);
    m_llamaPreset->addItem(QCoreApplication::translate("Darkeye", "不应用预设"), QStringLiteral("none"));
    m_llamaPreset->addItem(QCoreApplication::translate("Darkeye", "8G 显卡预设"), QStringLiteral("gpu_8g"));
    m_llamaPreset->addItem(QCoreApplication::translate("Darkeye", "低显存预设"), QStringLiteral("gpu_low"));
    m_llamaPreset->addItem(QCoreApplication::translate("Darkeye", "8核 CPU 预设"), QStringLiteral("cpu_8"));
    m_llamaPreset->addItem(QCoreApplication::translate("Darkeye", "16核 CPU 预设"), QStringLiteral("cpu_16"));
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "参数预设"), this), m_llamaPreset);
    m_contextSize = spin(256, 32768, values.llama.contextSize);
    m_gpuLayers = spin(0, 200, values.llama.gpuLayers);
    m_threads = spin(1, 256, values.llama.threads);
    m_threadsBatch = spin(1, 512, values.llama.threadsBatch);
    m_batchSize = spin(1, 8192, values.llama.batchSize);
    m_microBatchSize = spin(1, 4096, values.llama.microBatchSize);
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "上下文大小"), this), m_contextSize);
    llamaForm->addRow(new DesignLabel(QStringLiteral("GPU layers"), this), m_gpuLayers);
    llamaForm->addRow(new DesignLabel(QStringLiteral("threads"), this), m_threads);
    llamaForm->addRow(new DesignLabel(QStringLiteral("threads-batch"), this), m_threadsBatch);
    llamaForm->addRow(new DesignLabel(QStringLiteral("batch-size"), this), m_batchSize);
    llamaForm->addRow(new DesignLabel(QStringLiteral("ubatch-size"), this), m_microBatchSize);
    m_mlock = new ToggleSwitch(40, 24, &m_themeService, this);
    m_autoSync = new ToggleSwitch(40, 24, &m_themeService, this);
    m_autoStart = new ToggleSwitch(40, 24, &m_themeService, this);
    m_mlock->setChecked(values.llama.mlock);
    m_autoSync->setChecked(values.llama.autoSyncTranslation);
    m_autoStart->setChecked(values.llama.autoStart);
    addRightAlignedField(llamaForm, new DesignLabel(QStringLiteral("mlock"), this), m_mlock);
    addRightAlignedField(llamaForm, new DesignLabel(QCoreApplication::translate("Darkeye", "自动回填翻译配置"), this), m_autoSync);
    addRightAlignedField(llamaForm, new DesignLabel(QCoreApplication::translate("Darkeye", "打开软件自动启动"), this), m_autoStart);
    m_commandPreview = new DesignPlainTextEdit(this);
    m_commandPreview->setReadOnly(true);
    m_commandPreview->setFixedHeight(72);
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "命令预览"), this), m_commandPreview);
    auto *controls = new QWidget(this);
    controls->setProperty("designScrollMenuContent", true);
    auto *controlsLayout = new QHBoxLayout(controls);
    controlsLayout->setContentsMargins(0, 0, 0, 0);
    m_startLlamaButton = new DesignButton(QCoreApplication::translate("Darkeye", "启动 llama-server"), controls);
    m_startLlamaButton->setProperty("settingsCommand", QStringLiteral("start_llama"));
    m_stopLlamaButton = new DesignButton(QCoreApplication::translate("Darkeye", "停止"), controls);
    auto *probe = new DesignButton(QCoreApplication::translate("Darkeye", "测试 /v1/models"), controls);
    controlsLayout->addWidget(m_startLlamaButton); controlsLayout->addWidget(m_stopLlamaButton); controlsLayout->addWidget(probe); controlsLayout->addStretch();
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "控制"), this), controls);
    m_llamaStatus = new DesignLabel(QCoreApplication::translate("Darkeye", "状态：未启动"), this);
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "运行状态"), this), m_llamaStatus);
    m_llamaLog = new DesignPlainTextEdit(this);
    m_llamaLog->setReadOnly(true);
    m_llamaLog->setFixedHeight(96);
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "日志输出"), this), m_llamaLog);
    llamaForm->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "提示"), this),
                      new DesignLabel(QCoreApplication::translate("Darkeye", "显存不足请先降 GPU layers；启动后可点 /v1/models 检查。"), this));
    layout->addLayout(llamaForm);
    layout->addStretch();

    connect(m_fallback, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { save(); });
    connect(m_mode, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { updateModeFields(); save(); });
    connect(m_llamaPreset, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { applyLlamaPreset(); });
    connect(m_mlock, &ToggleSwitch::toggled, this, [this](bool) { save(); });
    connect(m_autoSync, &ToggleSwitch::toggled, this, [this](bool) { save(); });
    connect(m_autoStart, &ToggleSwitch::toggled, this, [this](bool) { save(); });
    connect(serverBrowse, &QPushButton::clicked, this, &TranslationSettingsPage::browseServerExecutable);
    connect(modelBrowse, &QPushButton::clicked, this, &TranslationSettingsPage::browseModel);
    connect(m_startLlamaButton, &QPushButton::clicked, this, &TranslationSettingsPage::startLlamaServer);
    connect(m_stopLlamaButton, &QPushButton::clicked, this, &TranslationSettingsPage::stopLlamaServer);
    connect(probe, &QPushButton::clicked, this, &TranslationSettingsPage::testLlamaServer);
    connect(testTranslationButton, &QPushButton::clicked, this, &TranslationSettingsPage::testTranslation);
    const auto refreshPreview = [this] { updateCommandPreview(); };
    connect(m_serverExecutable, &QLineEdit::editingFinished, this, refreshPreview);
    connect(m_modelPath, &QLineEdit::editingFinished, this, refreshPreview);
    connect(m_host, &QLineEdit::editingFinished, this, refreshPreview);
    connect(m_port, qOverload<int>(&QSpinBox::valueChanged), this, [refreshPreview](int) { refreshPreview(); });
    connect(m_contextSize, qOverload<int>(&QSpinBox::valueChanged), this, [refreshPreview](int) { refreshPreview(); });
    connect(m_gpuLayers, qOverload<int>(&QSpinBox::valueChanged), this, [refreshPreview](int) { refreshPreview(); });
    connect(m_threads, qOverload<int>(&QSpinBox::valueChanged), this, [refreshPreview](int) { refreshPreview(); });
    connect(m_threadsBatch, qOverload<int>(&QSpinBox::valueChanged), this, [refreshPreview](int) { refreshPreview(); });
    connect(m_batchSize, qOverload<int>(&QSpinBox::valueChanged), this, [refreshPreview](int) { refreshPreview(); });
    connect(m_microBatchSize, qOverload<int>(&QSpinBox::valueChanged), this, [refreshPreview](int) { refreshPreview(); });
    connect(m_mlock, &ToggleSwitch::toggled, this, [refreshPreview](bool) { refreshPreview(); });
    auto &runtime = get_llama_runtime();
    connect(&runtime, &LlamaRuntime::statusChanged, this, &TranslationSettingsPage::setLlamaStatus);
    connect(&runtime, &LlamaRuntime::logAppended, this, &TranslationSettingsPage::appendLlamaLog);
    connect(&runtime, &LlamaRuntime::runningChanged, this,
            [this](bool) { updateLlamaRunButtons(); });
    setLlamaStatus(runtime.status());
    appendLlamaLog(runtime.logs().join(u'\n'));
    updateModeFields();
    updateCommandPreview();
    updateLlamaRunButtons();
}

void TranslationSettingsPage::save()
{
    TranslationSettings values = settings::translation();
    values.model = m_model->text().trimmed();
    values.baseUrl = m_baseUrl->text().trimmed();
    values.apiKey = m_apiKey->text();
    values.timeoutSeconds = m_timeout->value();
    values.retries = m_retries->value();
    values.fallback = m_fallback->currentData().toString();
    values.llama.serverExecutable = m_serverExecutable->text().trimmed();
    values.llama.modelPath = m_modelPath->text().trimmed();
    values.llama.host = m_host->text().trimmed();
    values.llama.port = m_port->value();
    values.llama.mode = m_mode->currentData().toString();
    values.llama.contextSize = m_contextSize->value();
    values.llama.gpuLayers = m_gpuLayers->value();
    values.llama.threads = m_threads->value();
    values.llama.threadsBatch = m_threadsBatch->value();
    values.llama.batchSize = m_batchSize->value();
    values.llama.microBatchSize = m_microBatchSize->value();
    values.llama.mlock = m_mlock->isChecked();
    values.llama.autoSyncTranslation = m_autoSync->isChecked();
    values.llama.autoStart = m_autoStart->isChecked();
    settings::saveTranslation(values);
}

void TranslationSettingsPage::updateModeFields()
{
    m_gpuLayers->setEnabled(m_mode->currentData().toString() == QStringLiteral("gpu"));
}

QStringList TranslationSettingsPage::llamaArguments() const
{
    LlamaCppSettings values;
    values.modelPath = m_modelPath->text().trimmed();
    values.host = m_host->text().trimmed();
    values.port = m_port->value();
    values.contextSize = m_contextSize->value();
    values.threads = m_threads->value();
    values.threadsBatch = m_threadsBatch->value();
    values.batchSize = m_batchSize->value();
    values.microBatchSize = m_microBatchSize->value();
    values.mode = m_mode->currentData().toString();
    values.gpuLayers = m_gpuLayers->value();
    values.mlock = m_mlock->isChecked();
    return LlamaRuntime::buildArguments(values);
}

void TranslationSettingsPage::updateCommandPreview()
{
    const QString executable = m_serverExecutable->text().trimmed();
    m_commandPreview->setPlainText(executable.isEmpty()
        ? QCoreApplication::translate("Darkeye", "请先选择 llama-server 路径。")
        : QStringLiteral("\"") + executable + QStringLiteral("\" ") + llamaArguments().join(u' '));
}

void TranslationSettingsPage::setLlamaStatus(const QString &status)
{
    m_llamaStatus->setText(QCoreApplication::translate("Darkeye", "状态：") + status);
}

void TranslationSettingsPage::appendLlamaLog(const QString &text)
{
    QStringList lines = m_llamaLog->toPlainText().split(u'\n', Qt::SkipEmptyParts);
    for (const QString &line : text.split(u'\n', Qt::SkipEmptyParts)) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty()) lines.append(trimmed);
    }
    constexpr qsizetype maxLogLines = 120;
    if (lines.size() > maxLogLines)
        lines = lines.sliced(lines.size() - maxLogLines);
    m_llamaLog->setPlainText(lines.join(u'\n'));
    m_llamaLog->moveCursor(QTextCursor::End);
}

void TranslationSettingsPage::applyLlamaPreset()
{
    const QString preset = m_llamaPreset->currentData().toString();
    if (preset == QStringLiteral("gpu_8g")) {
        m_mode->setCurrentIndex(m_mode->findData(QStringLiteral("gpu")));
        m_gpuLayers->setValue(99); m_batchSize->setValue(512);
        m_microBatchSize->setValue(256); m_contextSize->setValue(1024);
    } else if (preset == QStringLiteral("gpu_low")) {
        m_mode->setCurrentIndex(m_mode->findData(QStringLiteral("gpu")));
        m_gpuLayers->setValue(30); m_batchSize->setValue(128);
        m_microBatchSize->setValue(64); m_contextSize->setValue(1024);
    } else if (preset == QStringLiteral("cpu_8")) {
        m_mode->setCurrentIndex(m_mode->findData(QStringLiteral("cpu")));
        m_gpuLayers->setValue(0); m_threads->setValue(8); m_threadsBatch->setValue(8);
        m_batchSize->setValue(128); m_microBatchSize->setValue(128); m_contextSize->setValue(1024);
    } else if (preset == QStringLiteral("cpu_16")) {
        m_mode->setCurrentIndex(m_mode->findData(QStringLiteral("cpu")));
        m_gpuLayers->setValue(0); m_threads->setValue(16); m_threadsBatch->setValue(16);
        m_batchSize->setValue(128); m_microBatchSize->setValue(128); m_contextSize->setValue(1024);
    }
    updateModeFields();
    save();
    updateCommandPreview();
}

void TranslationSettingsPage::updateLlamaRunButtons()
{
    const bool running = get_llama_runtime().isRunning();
    m_startLlamaButton->setEnabled(!running);
    m_stopLlamaButton->setEnabled(running);
}

void TranslationSettingsPage::startLlamaServer()
{
    save(); updateCommandPreview();
    const QString error = get_llama_runtime().start(settings::translation().llama);
    if (!error.isEmpty())
        QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "提示"), error);
}

void TranslationSettingsPage::stopLlamaServer()
{
    get_llama_runtime().stop();
}

void TranslationSettingsPage::testLlamaServer()
{
    QUrl endpoint(QStringLiteral("http://%1:%2/v1/models").arg(
        m_host->text().trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : m_host->text().trimmed()).arg(m_port->value()));
    appendLlamaLog(QCoreApplication::translate("Darkeye", "检测 /v1/models …"));
    auto *manager = new QNetworkAccessManager(this);
    auto *reply = manager->get(QNetworkRequest(endpoint));
    auto *timeout = new QTimer(reply); timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, [reply] { reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, manager] {
        const bool reachable = reply->error() == QNetworkReply::NoError;
        const QString result = reachable ? QCoreApplication::translate("Darkeye", "/v1/models 可用")
                                         : QCoreApplication::translate("Darkeye", "不可达：") + reply->errorString();
        appendLlamaLog(result);
        reply->deleteLater(); manager->deleteLater();
    });
    timeout->start(5000);
}

void TranslationSettingsPage::testTranslation()
{
    const QString source = m_testInput->toPlainText().trimmed();
    if (source.isEmpty()) { QMessageBox::information(this, QCoreApplication::translate("Darkeye", "提示"), QCoreApplication::translate("Darkeye", "请先输入测试文本。")); return; }
    save();
    auto *translator = new LlmTranslationService(this);
    m_testOutput->setPlainText(QCoreApplication::translate("Darkeye", "翻译中…"));
    connect(translator, &LlmTranslationService::translationFinished, this,
            [this, translator](quint64, const QString &translation, const QString &error) {
                m_testOutput->setPlainText(error.isEmpty() ? translation : QCoreApplication::translate("Darkeye", "翻译失败：") + error);
                translator->deleteLater();
            });
    const quint64 requestId = translator->translate(source);
    Q_UNUSED(requestId);
}

void TranslationSettingsPage::browseServerExecutable()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QCoreApplication::translate("Darkeye", "选择 llama-server"), QString{},
        executableFileFilter());
    if (!path.isEmpty()) { m_serverExecutable->setText(path); save(); updateCommandPreview(); }
}

void TranslationSettingsPage::browseModel()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QCoreApplication::translate("Darkeye", "选择 GGUF 模型文件"), QString{},
        QCoreApplication::translate("Darkeye", "GGUF (*.gguf);;所有文件 (*.*)"));
    if (!path.isEmpty()) { m_modelPath->setText(path); save(); updateCommandPreview(); }
}

DatabaseSettingsPage::DatabaseSettingsPage(QSqlDatabase publicDatabase,
                                           QSqlDatabase privateDatabase,
                                           settings::Paths paths, ThemeService &themeService,
                                           QWidget *parent)
    : LazyWidget(parent), m_publicDatabase(std::move(publicDatabase)),
      m_privateDatabase(std::move(privateDatabase)), m_paths(std::move(paths)),
      m_themeService(themeService)
{
}

void DatabaseSettingsPage::lazyLoad()
{
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "<h3>本地数据库运维</h3>"), this));
    const QString publicPath = m_publicDatabase.databaseName().isEmpty()
        ? m_paths.publicDatabase() : m_publicDatabase.databaseName();
    const QString privatePath = m_privateDatabase.databaseName().isEmpty()
        ? m_paths.privateDatabase() : m_privateDatabase.databaseName();
    const auto addDatabasePath = [this, layout](const QString &title, const QString &path) {
        auto *label = new DesignLabel(title.arg(QDir::toNativeSeparators(path)), this);
        label->setTextFormat(Qt::PlainText);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        label->setWordWrap(true);
        layout->addWidget(label);
    };
    addDatabasePath(QCoreApplication::translate("Darkeye", "公共数据库位置：%1"), publicPath);
    addDatabasePath(QCoreApplication::translate("Darkeye", "私有数据库位置：%1"), privatePath);

    auto *publicVersion = new DesignLabel(
        QCoreApplication::translate("Darkeye", "软件所需公共数据库版本：%1  |  当前公共数据库版本：%2")
            .arg(SchemaManager::requiredVersion(DatabaseKind::Public),
                 detectedDatabaseVersion(publicPath)), this);
    publicVersion->setTextFormat(Qt::PlainText);
    publicVersion->setWordWrap(true);
    layout->addWidget(publicVersion);
    auto *privateVersion = new DesignLabel(
        QCoreApplication::translate("Darkeye", "软件所需私有数据库版本：%1  |  当前私有数据库版本：%2")
            .arg(SchemaManager::requiredVersion(DatabaseKind::Private),
                 detectedDatabaseVersion(privatePath)), this);
    privateVersion->setTextFormat(Qt::PlainText);
    privateVersion->setWordWrap(true);
    layout->addWidget(privateVersion);
    layout->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "备份、恢复与检查均仅在本机执行。"), this));
    const auto addButton = [this, layout](const QString &id, const QString &text,
                                          const QString &toolTip, auto callback) {
        auto *button = new DesignButton(text, this);
        button->setProperty("settingsCommand", id);
        button->setToolTip(toolTip);
        connect(button, &QPushButton::clicked, this, callback);
        layout->addWidget(button);
    };
    addButton(QStringLiteral("vacuum_databases"), QCoreApplication::translate("Darkeye", "数据库清理碎片"), QCoreApplication::translate("Darkeye", "先备份公共库与私库，再执行 VACUUM。"), &DatabaseSettingsPage::vacuumDatabases);
    addButton(QStringLiteral("check_images"), QCoreApplication::translate("Darkeye", "图片数据一致性检查"), QCoreApplication::translate("Darkeye", "检查数据库图片记录与本地文件夹；不会删除文件。"), &DatabaseSettingsPage::checkImages);
    addButton(QStringLiteral("backup_public_snapshot"), QCoreApplication::translate("Darkeye", "全量备份公共数据库"), QCoreApplication::translate("Darkeye", "备份公共数据库和封面、剧照、人物图片。"), &DatabaseSettingsPage::createPublicSnapshot);
    addButton(QStringLiteral("restore_public_snapshot"), QCoreApplication::translate("Darkeye", "全量还原公共数据库"), QCoreApplication::translate("Darkeye", "从 meta.json 恢复公共数据库及图片快照。"), &DatabaseSettingsPage::restorePublicSnapshot);
    addButton(QStringLiteral("backup_public_database"), QCoreApplication::translate("Darkeye", "精简备份公共数据库"), QCoreApplication::translate("Darkeye", "仅备份公共数据库 .db 文件。"), [this] { createSimpleBackup(false); });
    addButton(QStringLiteral("restore_public_database"), QCoreApplication::translate("Darkeye", "精简还原公共数据库"), QCoreApplication::translate("Darkeye", "从 .db 文件恢复公共数据库。"), [this] { restoreSimpleBackup(false); });
    addButton(QStringLiteral("backup_private_database"), QCoreApplication::translate("Darkeye", "备份私有数据库"), QCoreApplication::translate("Darkeye", "备份私有数据库 .db 文件。"), [this] { createSimpleBackup(true); });
    addButton(QStringLiteral("restore_private_database"), QCoreApplication::translate("Darkeye", "还原私有数据库"), QCoreApplication::translate("Darkeye", "从 .db 文件恢复私有数据库。"), [this] { restoreSimpleBackup(true); });
    addButton(QStringLiteral("rebuild_private_links"), QCoreApplication::translate("Darkeye", "重建私有库与公共库的关联"), QCoreApplication::translate("Darkeye", "公共库替换后，按番号和日文名重新建立私库关联。"), &DatabaseSettingsPage::rebuildPrivateLinks);
    layout->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "<h3>WebDAV 云备份</h3>"), this));
    const CrawlerSettings crawler = settings::crawler(m_paths.settingsFile());
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(Spacing::ColumnGap);
    m_webDavEnabled = new ToggleSwitch(40, 24, &m_themeService, this); m_webDavEnabled->setChecked(crawler.webDav.enabled);
    m_webDavProfile = new DesignLineEdit(this);
    m_webDavProfile->setText(crawler.webDav.profileName);
    m_webDavBaseUrl = new DesignLineEdit(this);
    m_webDavBaseUrl->setText(crawler.webDav.baseUrl.toString());
    m_webDavRemoteRoot = new DesignLineEdit(this);
    m_webDavRemoteRoot->setText(crawler.webDav.remoteRoot);
    m_webDavTimeout = new TokenSpinBox(this); m_webDavTimeout->setRange(3, 300); m_webDavTimeout->setValue(crawler.webDav.timeoutSeconds);
    m_webDavAutoUpload = new ToggleSwitch(40, 24, &m_themeService, this); m_webDavAutoUpload->setChecked(crawler.webDav.autoUploadOnBackup);
    m_webDavCredentialStatus = new DesignLabel(QString{}, this);
    addRightAlignedField(form, new DesignLabel(QCoreApplication::translate("Darkeye", "启用 WebDAV"), this), m_webDavEnabled);
    form->addRow(new DesignLabel(QStringLiteral("Profile"), this), m_webDavProfile);
    form->addRow(new DesignLabel(QStringLiteral("Base URL"), this), m_webDavBaseUrl);
    form->addRow(new DesignLabel(QStringLiteral("Remote Root"), this), m_webDavRemoteRoot);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "超时(秒)"), this), m_webDavTimeout);
    addRightAlignedField(form, new DesignLabel(QCoreApplication::translate("Darkeye", "备份后自动上传"), this), m_webDavAutoUpload);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "凭据状态"), this), m_webDavCredentialStatus);
    auto *credentials = new QWidget(this); auto *credentialsLayout = new QHBoxLayout(credentials);
    credentials->setProperty("designScrollMenuContent", true);
    credentialsLayout->setContentsMargins(0, 0, 0, 0);
    auto *saveCredentials = new DesignButton(QCoreApplication::translate("Darkeye", "保存/更新凭据"), credentials);
    auto *clearCredentials = new DesignButton(QCoreApplication::translate("Darkeye", "清除凭据"), credentials);
    credentialsLayout->addWidget(saveCredentials); credentialsLayout->addWidget(clearCredentials); credentialsLayout->addStretch();
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "凭据管理"), this), credentials);
    auto *operations = new QWidget(this); auto *operationsLayout = new QHBoxLayout(operations);
    operations->setProperty("designScrollMenuContent", true);
    operationsLayout->setContentsMargins(0, 0, 0, 0);
    auto *test = new DesignButton(QCoreApplication::translate("Darkeye", "测试连接"), operations);
    test->setProperty("settingsCommand", QStringLiteral("test_webdav"));
    auto *upload = new DesignButton(QCoreApplication::translate("Darkeye", "上传最近一次本地备份"), operations);
    upload->setProperty("settingsCommand", QStringLiteral("upload_webdav_backup"));
    auto *list = new DesignButton(QCoreApplication::translate("Darkeye", "浏览云端备份"), operations);
    list->setProperty("settingsCommand", QStringLiteral("browse_webdav_backups"));
    auto *restore = new DesignButton(QCoreApplication::translate("Darkeye", "从云端下载并恢复"), operations);
    restore->setProperty("settingsCommand", QStringLiteral("restore_webdav_backup"));
    operationsLayout->addWidget(test); operationsLayout->addWidget(upload); operationsLayout->addWidget(list); operationsLayout->addWidget(restore); operationsLayout->addStretch();
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "云端操作"), this), operations);
    layout->addLayout(form);
    const auto persist = [this] { saveWebDavSettings(); };
    connect(m_webDavEnabled, &ToggleSwitch::toggled, this, persist);
    connect(m_webDavProfile, &QLineEdit::editingFinished, this, persist);
    connect(m_webDavBaseUrl, &QLineEdit::editingFinished, this, persist);
    connect(m_webDavRemoteRoot, &QLineEdit::editingFinished, this, persist);
    connect(m_webDavTimeout, qOverload<int>(&QSpinBox::valueChanged), this, [persist](int) { persist(); });
    connect(m_webDavAutoUpload, &ToggleSwitch::toggled, this, persist);
    connect(saveCredentials, &QPushButton::clicked, this, &DatabaseSettingsPage::saveWebDavCredentials);
    connect(clearCredentials, &QPushButton::clicked, this, &DatabaseSettingsPage::clearWebDavCredentials);
    connect(test, &QPushButton::clicked, this, &DatabaseSettingsPage::testWebDavConnection);
    connect(upload, &QPushButton::clicked, this, &DatabaseSettingsPage::uploadLatestBackup);
    connect(list, &QPushButton::clicked, this, &DatabaseSettingsPage::listWebDavBackups);
    connect(restore, &QPushButton::clicked, this, &DatabaseSettingsPage::restoreWebDavBackup);
    refreshWebDavCredentialStatus();
    layout->addStretch();
}

void DatabaseSettingsPage::showResult(const QString &title, const DatabaseMaintenanceResult &result) const
{
    const QString message = result.outputPath.isEmpty() ? result.message : result.message + QCoreApplication::translate("Darkeye", "\n\n位置：%1").arg(result.outputPath);
    auto *parent = operationDialogParent(const_cast<DatabaseSettingsPage *>(this));
    if (result.succeeded) QMessageBox::information(parent, title, message);
    else QMessageBox::critical(parent, title, message);
}

void DatabaseSettingsPage::createPublicSnapshot()
{
    const QString directory = QFileDialog::getExistingDirectory(operationDialogParent(this), QCoreApplication::translate("Darkeye", "选择完整快照保存位置"), m_paths.publicBackupDirectory());
    if (directory.isEmpty()) return;
    const auto result = WebDavBackupService::uploadPublicSnapshot(
        m_publicDatabase, directory, m_paths.workCoverDirectory(), m_paths.fanartDirectory(),
        m_paths.actressImageDirectory(), m_paths.actorImageDirectory(),
        settings::crawler(m_paths.settingsFile()).webDav);
    showResult(QCoreApplication::translate("Darkeye", "完整备份"), {.succeeded = result.succeeded,
                                          .message = result.message, .outputPath = result.localPath});
}

void DatabaseSettingsPage::restorePublicSnapshot()
{
    const QString metaPath = QFileDialog::getOpenFileName(operationDialogParent(this), QCoreApplication::translate("Darkeye", "选择快照 meta.json"), m_paths.publicBackupDirectory(), QCoreApplication::translate("Darkeye", "JSON 文件 (meta.json)"));
    if (metaPath.isEmpty()) return;
    if (QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "确认恢复"), QCoreApplication::translate("Darkeye", "这会覆盖公共数据库中的数据，并合并恢复快照图片。是否继续？"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    showResult(QCoreApplication::translate("Darkeye", "完整恢复"), DatabaseMaintenanceService::restorePublicSnapshot(m_publicDatabase, metaPath, m_paths.workCoverDirectory(), m_paths.fanartDirectory(), m_paths.actressImageDirectory(), m_paths.actorImageDirectory()));
}

void DatabaseSettingsPage::createSimpleBackup(bool privateDatabase)
{
    const QString initialDirectory = privateDatabase ? m_paths.privateBackupDirectory() : m_paths.publicBackupDirectory();
    const QString directory = QFileDialog::getExistingDirectory(operationDialogParent(this), QCoreApplication::translate("Darkeye", "选择备份保存位置"), initialDirectory);
    if (directory.isEmpty()) return;
    const auto result = WebDavBackupService::uploadDatabaseBackup(
        privateDatabase ? m_privateDatabase : m_publicDatabase, directory,
        privateDatabase ? QStringLiteral("darkeye-private") : QStringLiteral("darkeye-public"),
        settings::crawler(m_paths.settingsFile()).webDav);
    if (result.succeeded) QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "数据库备份"), result.message);
    else QMessageBox::critical(operationDialogParent(this), QCoreApplication::translate("Darkeye", "数据库备份失败"), result.message);
}

void DatabaseSettingsPage::restoreSimpleBackup(bool privateDatabase)
{
    const QString initialDirectory = privateDatabase ? m_paths.privateBackupDirectory() : m_paths.publicBackupDirectory();
    const QString backupPath = QFileDialog::getOpenFileName(operationDialogParent(this), QCoreApplication::translate("Darkeye", "选择数据库备份"), initialDirectory, QCoreApplication::translate("Darkeye", "SQLite 数据库 (*.db)"));
    if (backupPath.isEmpty()) return;
    if (QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "确认恢复"), QCoreApplication::translate("Darkeye", "这会覆盖当前数据库中的数据。是否继续？"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    showResult(QCoreApplication::translate("Darkeye", "数据库恢复"), DatabaseMaintenanceService::restoreBackup(privateDatabase ? m_privateDatabase : m_publicDatabase, backupPath));
}

void DatabaseSettingsPage::vacuumDatabases()
{
    if (QMessageBox::question(operationDialogParent(this), QCoreApplication::translate("Darkeye", "确认清理"), QCoreApplication::translate("Darkeye", "将先创建本地备份，再整理公共库和私库碎片。是否继续？")) != QMessageBox::Yes) return;
    showResult(QCoreApplication::translate("Darkeye", "数据库清理"), DatabaseMaintenanceService::backupAndVacuum(m_publicDatabase, m_privateDatabase, m_paths.publicBackupDirectory(), m_paths.privateBackupDirectory()));
}

void DatabaseSettingsPage::checkImages()
{
    showResult(QCoreApplication::translate("Darkeye", "图片一致性检查"),
               DatabaseMaintenanceService::inspectLibraryImages(m_publicDatabase,
                   m_paths.workCoverDirectory(), m_paths.fanartDirectory(),
                   m_paths.actressImageDirectory(), m_paths.actorImageDirectory()));
}

void DatabaseSettingsPage::rebuildPrivateLinks()
{
    if (QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "确认重建"), QCoreApplication::translate("Darkeye", "公共库变更后才需要此操作；它可能会为缺失的番号或女优创建空记录。是否继续？"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    auto result = DatabaseMaintenanceService::rebuildPrivateLinks(m_publicDatabase, m_privateDatabase.databaseName());
    if (result.succeeded) result.message += QCoreApplication::translate("Darkeye", " 新增作品 %1 条，新增女优 %2 条。").arg(result.createdWorks).arg(result.createdActresses);
    showResult(QCoreApplication::translate("Darkeye", "重建私库关联"), result);
}

void DatabaseSettingsPage::saveWebDavSettings()
{
    CrawlerSettings crawler = settings::crawler(m_paths.settingsFile());
    crawler.webDav.enabled = m_webDavEnabled->isChecked();
    crawler.webDav.profileName = m_webDavProfile->text().trimmed();
    if (crawler.webDav.profileName.isEmpty()) crawler.webDav.profileName = QStringLiteral("default");
    crawler.webDav.baseUrl = QUrl(m_webDavBaseUrl->text().trimmed());
    crawler.webDav.remoteRoot = m_webDavRemoteRoot->text().trimmed();
    crawler.webDav.timeoutSeconds = m_webDavTimeout->value();
    crawler.webDav.autoUploadOnBackup = m_webDavAutoUpload->isChecked();
    settings::saveCrawler(crawler, m_paths.settingsFile());
    refreshWebDavCredentialStatus();
}

void DatabaseSettingsPage::refreshWebDavCredentialStatus()
{
    const QString profile = m_webDavProfile->text().trimmed().isEmpty() ? QStringLiteral("default") : m_webDavProfile->text().trimmed();
    m_webDavCredentialStatus->setText(WebDavCredentialStore::has(profile) ? QCoreApplication::translate("Darkeye", "已保存") : QCoreApplication::translate("Darkeye", "未保存"));
}

void DatabaseSettingsPage::saveWebDavCredentials()
{
    const QString profile = m_webDavProfile->text().trimmed().isEmpty() ? QStringLiteral("default") : m_webDavProfile->text().trimmed();
    bool accepted = false;
    const QString username = QInputDialog::getText(this, QCoreApplication::translate("Darkeye", "保存 WebDAV 凭据"), QCoreApplication::translate("Darkeye", "请输入用户名："), QLineEdit::Normal, {}, &accepted).trimmed();
    if (!accepted) return;
    const QString password = QInputDialog::getText(this, QCoreApplication::translate("Darkeye", "保存 WebDAV 凭据"), QCoreApplication::translate("Darkeye", "请输入密码："), QLineEdit::Password, {}, &accepted);
    if (!accepted) return;
    QString error;
    if (!WebDavCredentialStore::save(profile, {username, password}, &error)) { QMessageBox::warning(this, QCoreApplication::translate("Darkeye", "保存失败"), error); return; }
    refreshWebDavCredentialStatus();
    QMessageBox::information(this, QCoreApplication::translate("Darkeye", "保存成功"), QCoreApplication::translate("Darkeye", "WebDAV 凭据已写入系统凭据管理器。"));
}

void DatabaseSettingsPage::clearWebDavCredentials()
{
    const QString profile = m_webDavProfile->text().trimmed().isEmpty() ? QStringLiteral("default") : m_webDavProfile->text().trimmed();
    QString error;
    if (!WebDavCredentialStore::clear(profile, &error)) { QMessageBox::warning(this, QCoreApplication::translate("Darkeye", "清除失败"), error); return; }
    refreshWebDavCredentialStatus();
    QMessageBox::information(this, QCoreApplication::translate("Darkeye", "清除成功"), QCoreApplication::translate("Darkeye", "WebDAV 凭据已清除。"));
}

void DatabaseSettingsPage::testWebDavConnection()
{
    saveWebDavSettings();
    const auto result = WebDavBackupService::testConnection(settings::crawler(m_paths.settingsFile()).webDav);
    if (result.succeeded) QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "连接成功"), result.message);
    else QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "连接失败"), result.message);
}

void DatabaseSettingsPage::uploadLatestBackup()
{
    saveWebDavSettings();
    bool accepted = false;
    const auto scope = QInputDialog::getItem(operationDialogParent(this), QCoreApplication::translate("Darkeye", "选择上传对象"), QCoreApplication::translate("Darkeye", "请选择要上传的备份："), {QStringLiteral("public"), QStringLiteral("private")}, 0, false, &accepted);
    if (!accepted || scope.isEmpty()) return;
    const bool privateDatabase = scope == QStringLiteral("private");
    const auto backup = DatabaseMaintenanceService::createBackup(privateDatabase ? m_privateDatabase : m_publicDatabase,
                                                                   privateDatabase ? m_paths.privateBackupDirectory() : m_paths.publicBackupDirectory(),
                                                                   privateDatabase ? QStringLiteral("darkeye-private") : QStringLiteral("darkeye-public"));
    if (!backup.succeeded) { showResult(QCoreApplication::translate("Darkeye", "上传失败"), backup); return; }
    const auto result = WebDavBackupService::uploadFile(backup.outputPath, settings::crawler(m_paths.settingsFile()).webDav);
    if (result.succeeded) QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "上传成功"), result.message);
    else QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "上传失败"), result.message);
}

void DatabaseSettingsPage::listWebDavBackups()
{
    saveWebDavSettings(); QStringList files;
    const auto result = WebDavBackupService::listBackups(settings::crawler(m_paths.settingsFile()).webDav, &files);
    if (!result.succeeded) { QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "列举失败"), result.message); return; }
    QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "云端备份列表"), files.isEmpty() ? QCoreApplication::translate("Darkeye", "云端暂无备份文件。") : result.message + QStringLiteral("\n\n") + files.join(QLatin1Char('\n')));
}

void DatabaseSettingsPage::restoreWebDavBackup()
{
    saveWebDavSettings(); QStringList files;
    const auto settings = darkeye::settings::crawler(m_paths.settingsFile()).webDav;
    const auto listed = WebDavBackupService::listBackups(settings, &files);
    if (!listed.succeeded) { QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "获取列表失败"), listed.message); return; }
    bool accepted = false;
    const QString remotePath = QInputDialog::getItem(operationDialogParent(this), QCoreApplication::translate("Darkeye", "选择云端备份"), QCoreApplication::translate("Darkeye", "请选择要恢复的备份："), files, 0, false, &accepted);
    if (!accepted || remotePath.isEmpty()) return;
    const QString name = QFileInfo(remotePath).fileName();
    const QStringList scopes{QCoreApplication::translate("Darkeye", "公共数据库"),
                             QCoreApplication::translate("Darkeye", "私有数据库")};
    const QString scope = QInputDialog::getItem(operationDialogParent(this),
        QCoreApplication::translate("Darkeye", "选择恢复目标"), name, scopes,
        name.startsWith(QStringLiteral("darkeye-private-")) ? 1 : 0, false, &accepted);
    if (!accepted || scope.isEmpty()) return;
    if (QMessageBox::warning(operationDialogParent(this), QCoreApplication::translate("Darkeye", "确认恢复"),
            QCoreApplication::translate("Darkeye", "是否使用 %1 覆盖现有%2？操作不可撤销！").arg(name, scope),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    const auto result = WebDavBackupService::restoreDatabaseBackup(
        scope == scopes.last() ? m_privateDatabase : m_publicDatabase, remotePath,
        QDir(m_paths.dataDirectory()).filePath(QStringLiteral("temp/webdav_restore")), settings);
    if (result.succeeded) QMessageBox::information(operationDialogParent(this), QCoreApplication::translate("Darkeye", "恢复成功"), result.message);
    else QMessageBox::critical(operationDialogParent(this), QCoreApplication::translate("Darkeye", "恢复失败"), result.message);
}

McpSettingsPage::McpSettingsPage(ThemeService &themeService, McpSettingsModel model,
                                 QWidget *parent)
    : LazyWidget(parent), m_themeService(themeService), m_model(std::move(model))
{
}

void McpSettingsPage::lazyLoad()
{
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(Spacing::ControlGap);

    auto *intro = new DesignLabel(
        QCoreApplication::translate(
            "Darkeye",
            "MCP 允许外部 AI 连接当前库。权限分三档：停用 / 只读查询 / 允许申请归并（每批仍需 GUI 确认）。"
            "外部 AI 客户端可能把工具返回内容发送给远端模型；所有标签名称、说明和作品样本"
            "都只会被当作数据，不会成为 DarkEye 的指令。"),
        this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *formWidget = new QWidget(this);
    auto *form = new QFormLayout(formWidget);
    form->setHorizontalSpacing(Spacing::ColumnGap);

    m_tier = new QComboBox(this);
    m_tier->setObjectName(QStringLiteral("mcpAccessTier"));
    m_tier->addItem(tr("停用"), QStringLiteral("disabled"));
    m_tier->addItem(tr("只读查询"), QStringLiteral("read_only"));
    m_tier->addItem(tr("允许申请归并（每批仍需 GUI 确认）"), QStringLiteral("merge_request"));
    QString initialTier;
    if (m_model.accessTier) {
        initialTier = m_model.accessTier();
    } else if (m_model.isEnabled && m_model.isEnabled()) {
        initialTier = (m_model.readOnly && !m_model.readOnly())
            ? QStringLiteral("merge_request") : QStringLiteral("read_only");
    } else {
        initialTier = QStringLiteral("disabled");
    }
    const int tierIndex = m_tier->findData(initialTier);
    m_tier->setCurrentIndex(tierIndex >= 0 ? tierIndex : 0);
    connect(m_tier, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &McpSettingsPage::onAccessTierChanged);
    form->addRow(new DesignLabel(tr("MCP 本地服务权限"), this), m_tier);

    m_allowDetails = addSwitchRow(
        form, new DesignLabel(QCoreApplication::translate("Darkeye", "允许工具请求标签详细说明（detail）"), this),
        m_themeService);
    m_allowDetails->setObjectName(QStringLiteral("mcpAllowDetails"));
    m_allowDetails->setChecked(m_model.allowDetails ? m_model.allowDetails() : false);
    connect(m_allowDetails, &ToggleSwitch::toggled, this, [this](bool) { updatePermissions(); });

    m_allowSamples = addSwitchRow(
        form, new DesignLabel(QCoreApplication::translate("Darkeye", "允许工具请求作品最小样本（一次调用所有标签合计最多 5 条）"), this),
        m_themeService);
    m_allowSamples->setObjectName(QStringLiteral("mcpAllowSamples"));
    m_allowSamples->setChecked(m_model.allowSamples ? m_model.allowSamples() : false);
    connect(m_allowSamples, &ToggleSwitch::toggled, this, [this](bool) { updatePermissions(); });

    m_state = new QLabel(this);
    m_state->setObjectName(QStringLiteral("mcpState"));
    m_state->setWordWrap(true);
    m_state->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "运行状态"), this), m_state);

    m_database = new QLabel(this);
    m_database->setObjectName(QStringLiteral("mcpDatabase"));
    m_database->setWordWrap(true);
    m_database->setTextInteractionFlags(Qt::TextSelectableByMouse);
    const QString databasePath = m_model.databasePath ? m_model.databasePath() : QString();
    m_database->setText(databasePath.isEmpty()
                            ? QString()
                            : QStringLiteral("%1（%2）").arg(QFileInfo(databasePath).fileName(), databasePath));
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "当前数据库"), this), m_database);

    m_endpoint = new QLabel(this);
    m_endpoint->setObjectName(QStringLiteral("mcpEndpoint"));
    m_endpoint->setWordWrap(true);
    m_endpoint->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_endpoint->setText(m_model.endpointFilePath ? m_model.endpointFilePath() : QString());
    form->addRow(new DesignLabel(QCoreApplication::translate("Darkeye", "端点配置文件"), this), m_endpoint);
    layout->addWidget(formWidget);

    m_permissions = new DesignLabel(QString(), this);
    m_permissions->setObjectName(QStringLiteral("mcpPermissions"));
    m_permissions->setWordWrap(true);
    layout->addWidget(m_permissions);

    auto *buttons = new QHBoxLayout;
    if (m_model.showMergePermissions) {
        auto *permissionsButton = new QPushButton(tr("锁定标签与授权"), this);
        connect(permissionsButton, &QPushButton::clicked, this, m_model.showMergePermissions);
        buttons->addWidget(permissionsButton);
    }
    if (m_model.showHistory) {
        auto *history = new QPushButton(tr("归并记录与撤销"), this);
        connect(history, &QPushButton::clicked, this, m_model.showHistory);
        buttons->addWidget(history);
    }
    m_copyButton = new QPushButton(QCoreApplication::translate("Darkeye", "复制通用 JSON"), this);
    m_copyButton->setObjectName(QStringLiteral("mcpCopyConfig"));
    connect(m_copyButton, &QPushButton::clicked, this, &McpSettingsPage::copyClientConfiguration);
    buttons->addWidget(m_copyButton);
    m_copyTomlButton = new QPushButton(QCoreApplication::translate("Darkeye", "复制 Codex TOML"), this);
    m_copyTomlButton->setObjectName(QStringLiteral("mcpCopyToml"));
    connect(m_copyTomlButton, &QPushButton::clicked, this, &McpSettingsPage::copyTomlConfiguration);
    buttons->addWidget(m_copyTomlButton);
    m_testButton = new QPushButton(QCoreApplication::translate("Darkeye", "测试连接"), this);
    m_testButton->setObjectName(QStringLiteral("mcpTestConnection"));
    connect(m_testButton, &QPushButton::clicked, this, &McpSettingsPage::testConnection);
    buttons->addWidget(m_testButton);
    m_rotateButton = new QPushButton(QCoreApplication::translate("Darkeye", "轮换授权令牌"), this);
    m_rotateButton->setObjectName(QStringLiteral("mcpRotateToken"));
    connect(m_rotateButton, &QPushButton::clicked, this, &McpSettingsPage::rotateToken);
    buttons->addWidget(m_rotateButton);
    m_retryButton = new QPushButton(QCoreApplication::translate("Darkeye", "重试保存设置"), this);
    m_retryButton->setObjectName(QStringLiteral("mcpRetryPersist"));
    connect(m_retryButton, &QPushButton::clicked, this, &McpSettingsPage::retryPersist);
    buttons->addWidget(m_retryButton);
    buttons->addStretch();
    layout->addLayout(buttons);

    m_copyStatus = new QLabel(this);
    m_copyStatus->setObjectName(QStringLiteral("mcpCopyStatus"));
    m_copyStatus->setWordWrap(true);
    layout->addWidget(m_copyStatus);

    m_persistStatus = new QLabel(this);
    m_persistStatus->setObjectName(QStringLiteral("mcpPersistStatus"));
    m_persistStatus->setWordWrap(true);
    layout->addWidget(m_persistStatus);
    refreshState();
}

QString McpSettingsPage::currentTier() const
{
    if (m_tier != nullptr)
        return m_tier->currentData().toString();
    if (m_model.accessTier)
        return m_model.accessTier();
    if (m_model.isEnabled && m_model.isEnabled()) {
        if (m_model.readOnly && !m_model.readOnly())
            return QStringLiteral("merge_request");
        return QStringLiteral("read_only");
    }
    return QStringLiteral("disabled");
}
void McpSettingsPage::refreshPersistenceStatus()
{
    const QString persistence = m_model.persistenceError ? m_model.persistenceError() : QString();
    if (m_persistStatus != nullptr) {
        if (persistence.isEmpty()) {
            m_persistStatus->clear();
            m_persistStatus->setVisible(false);
        } else {
            m_persistStatus->setText(QCoreApplication::translate(
                "Darkeye",
                "设置尚未保存：%1。当前会话的更改已立即生效，但重启后可能恢复旧配置，请点击“重试保存设置”。")
                .arg(persistence));
            m_persistStatus->setVisible(true);
        }
    }
    if (m_retryButton != nullptr) {
        m_retryButton->setVisible(!persistence.isEmpty());
        m_retryButton->setEnabled(!persistence.isEmpty());
    }
}

void McpSettingsPage::refreshState()
{
    if (m_state == nullptr)
        return;
    const QString tier = currentTier();
    const bool enabled = m_model.isEnabled ? m_model.isEnabled()
                                           : tier != QStringLiteral("disabled");
    const bool listening = m_model.isListening && m_model.isListening();
    if (enabled && listening) {
        if (tier == QStringLiteral("merge_request")) {
            m_state->setText(QCoreApplication::translate(
                "Darkeye", "运行中（允许申请归并，每批仍需 GUI 确认；仅当前系统用户可连接）"));
        } else {
            m_state->setText(QCoreApplication::translate(
                "Darkeye", "运行中（只读查询，仅当前系统用户可连接）"));
        }
    } else if (!enabled) {
        m_state->setText(QCoreApplication::translate("Darkeye", "已停用（默认关闭）"));
    } else {
        const QString error = m_model.lastError ? m_model.lastError() : QString();
        m_state->setText(QCoreApplication::translate("Darkeye", "启动失败：%1").arg(error));
    }
    if (m_permissions != nullptr) {
        if (tier == QStringLiteral("merge_request")) {
            m_permissions->setText(QCoreApplication::translate(
                "Darkeye",
                "权限范围：只读查询 tag_list、tag_list_redirects、tag_get_context、tag_search；"
                "以及 tag_merge_preview、tag_merge_apply、tag_merge_status、tag_merge_history、"
                "tag_merge_undo_preview、tag_merge_undo_apply。归并/撤销每次仍需在 DarkEye GUI 明确确认；"
                "没有无人值守写入、任意 SQL、文件或命令执行入口。detail 与作品样本需另行授权且每次调用显式请求。"
                "令牌仅保存在受保护端点文件中，不会写入日志、命令行参数或工具返回。"));
        } else {
            m_permissions->setText(QCoreApplication::translate(
                "Darkeye",
                "权限范围：只读 tag_list、tag_list_redirects、tag_get_context、tag_search；"
                "不提供归并、撤销或任何写入工具。如需申请归并，请切换为“允许申请归并（每批仍需 GUI 确认）”并重新连接客户端。"
                "令牌仅保存在受保护端点文件中，不会写入日志、命令行参数或工具返回。"));
        }
    }
    if (m_rotateButton != nullptr)
        m_rotateButton->setEnabled(listening);
    if (m_copyTomlButton != nullptr)
        m_copyTomlButton->setEnabled(m_model.clientTomlConfigurationText != nullptr);
    if (m_testButton != nullptr)
        m_testButton->setEnabled(m_model.testConnection != nullptr);
    if (m_database != nullptr && m_model.databasePath) {
        const QString databasePath = m_model.databasePath();
        m_database->setText(databasePath.isEmpty()
                                ? QString()
                                : QStringLiteral("%1（%2）").arg(QFileInfo(databasePath).fileName(),
                                                               databasePath));
    }
    if (m_endpoint != nullptr && m_model.endpointFilePath)
        m_endpoint->setText(m_model.endpointFilePath());
    refreshPersistenceStatus();
}

void McpSettingsPage::onAccessTierChanged(int)
{
    if (!m_model.setAccessTier || m_tier == nullptr)
        return;
    const QString tier = m_tier->currentData().toString();
    QString error;
    const bool persisted = m_model.setAccessTier(tier, &error);
    const QString actual = m_model.accessTier ? m_model.accessTier() : tier;
    if (m_tier->currentData().toString() != actual) {
        const QSignalBlocker blocker(m_tier);
        const int index = m_tier->findData(actual);
        if (index >= 0)
            m_tier->setCurrentIndex(index);
    }
    const QString persistence = m_model.persistenceError ? m_model.persistenceError() : QString();
    if (!persisted && persistence.isEmpty()) {
        if (m_copyStatus != nullptr)
            m_copyStatus->setText(error);
        refreshState();
        return;
    }
    if (m_copyStatus != nullptr)
        m_copyStatus->clear();
    refreshState();
}
void McpSettingsPage::rotateToken()
{
    if (!m_model.rotateToken)
        return;
    QString error;
    if (!m_model.rotateToken(&error)) {
        if (m_copyStatus != nullptr)
            m_copyStatus->setText(error);
        refreshState();
        return;
    }
    if (m_copyStatus != nullptr)
        m_copyStatus->setText(QCoreApplication::translate(
            "Darkeye", "已轮换授权令牌，旧的已认证会话立即失效，客户端需要重新连接。"));
    refreshState();
}

void McpSettingsPage::copyClientConfiguration()
{
    if (!m_model.clientConfigurationText)
        return;
    if (auto *clipboard = QApplication::clipboard()) {
        clipboard->setText(m_model.clientConfigurationText());
        if (m_copyStatus != nullptr)
            m_copyStatus->setText(QCoreApplication::translate(
                "Darkeye", "已复制通用 JSON 客户端配置（包含显式端点文件路径，不含授权令牌）。"));
    }
}

void McpSettingsPage::copyTomlConfiguration()
{
    if (!m_model.clientTomlConfigurationText)
        return;
    if (auto *clipboard = QApplication::clipboard()) {
        clipboard->setText(m_model.clientTomlConfigurationText());
        if (m_copyStatus != nullptr)
            m_copyStatus->setText(QCoreApplication::translate(
                "Darkeye", "已复制 Codex TOML 配置（包含显式端点文件路径，不含授权令牌）。"));
    }
}

void McpSettingsPage::testConnection()
{
    if (!m_model.testConnection)
        return;
    QString error;
    const QString summary = m_model.testConnection(&error);
    if (m_copyStatus != nullptr) {
        if (!summary.isEmpty())
            m_copyStatus->setText(summary);
        else
            m_copyStatus->setText(error.isEmpty()
                                      ? QCoreApplication::translate("Darkeye", "连接自检失败")
                                      : error);
    }
    refreshState();
}

void McpSettingsPage::updatePermissions()
{
    if (!m_model.setPermissions)
        return;
    QString error;
    const bool persisted = m_model.setPermissions(
        m_allowDetails != nullptr && m_allowDetails->isChecked(),
        m_allowSamples != nullptr && m_allowSamples->isChecked(), &error);
    const QString persistence = m_model.persistenceError ? m_model.persistenceError() : QString();
    if (!persisted && persistence.isEmpty()) {
        if (m_copyStatus != nullptr)
            m_copyStatus->setText(error);
    } else if (m_copyStatus != nullptr) {
        m_copyStatus->clear();
    }
    refreshPersistenceStatus();
}

void McpSettingsPage::retryPersist()
{
    if (!m_model.retryPersist)
        return;
    QString error;
    if (m_model.retryPersist(&error)) {
        if (m_copyStatus != nullptr)
            m_copyStatus->setText(QCoreApplication::translate("Darkeye", "MCP 设置已保存。"));
    } else {
        const QString persistence = m_model.persistenceError ? m_model.persistenceError() : error;
        if (m_copyStatus != nullptr)
            m_copyStatus->setText(persistence);
    }
    refreshState();
}

SettingsDialog::SettingsDialog(ThemeService &themeService, const QActionGroup &shortcutActions,
                               QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                               settings::Paths paths, QWidget *parent,
                               const QList<NavigationSettingsItem> &navigationItems,
                               const McpSettingsModel &mcpSettings)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
      m_themeService(themeService)
{
    setObjectName(QStringLiteral("SettingsDialog"));
    setWindowTitle(QCoreApplication::translate("Darkeye", "设置"));
    setAttribute(Qt::WA_TranslucentBackground);
    const auto publishDialogColors = [this] {
        const auto tokens = m_themeService.currentTokens();
        setProperty("dialogBackground", QColor(tokens.background));
        setProperty("dialogBorder", QColor(tokens.border));
    };
    publishDialogColors();
    connect(&m_themeService, &ThemeService::themeChanged, this, [this, publishDialogColors] {
        publishDialogColors();
        update();
    });
    const QSize screenSize = (parent ? parent->screen() : screen())->availableGeometry().size();
    setFixedWidth(qMin(920, screenSize.width() - 32));
    resize(width(), qMin(720, screenSize.height() - 48));

    m_commonPage = new CommonSettingsPage(themeService, this, paths.settingsFile());
    auto *sidebarPage = new SidebarSettingsPage(themeService, paths.settingsFile(), this);
    connect(sidebarPage, &SidebarSettingsPage::sidebarSettingsChanged,
            this, &SettingsDialog::sidebarSettingsChanged);
    auto *navigationPage = new NavigationSettingsPage(themeService, paths.settingsFile(), navigationItems, this);
    connect(navigationPage, &NavigationSettingsPage::navigationBarSettingsChanged,
            this, &SettingsDialog::navigationBarSettingsChanged);
    auto *videoPage = new VideoSettingsPage(publicDatabase, this);
    auto *nfoPage = new NfoSettingsPage(publicDatabase, paths, this);
    auto *crawlerPage = new CrawlerSettingsPage(themeService, this);
    struct Section {
        QString title;
        LazyWidget *page;
        QStringList searchLabels;
    };
    QStringList shortcutLabels;
    for (const auto *action : shortcutActions.actions())
        shortcutLabels.append(action->text());
    QStringList navigationLabels{QCoreApplication::translate("Darkeye", navigationBarVisibilityLabel)};
    for (const auto &item : navigationItems)
        navigationLabels.append(item.title);
    QStringList sidebarLabels;
    for (const auto &setting : sidebarSettings)
        sidebarLabels.append(QCoreApplication::translate("Darkeye", setting.label));

    QList<Section> sections = {
        {QCoreApplication::translate("Darkeye", "常规"), m_commonPage, {QCoreApplication::translate("Darkeye", "主题"), QCoreApplication::translate("Darkeye", "主色"), QCoreApplication::translate("Darkeye", "界面语言"), QCoreApplication::translate("Darkeye", "动效")}},
        {QCoreApplication::translate("Darkeye", "导航栏"), navigationPage, navigationLabels},
        {QCoreApplication::translate("Darkeye", "边栏"), sidebarPage, sidebarLabels},
        {QCoreApplication::translate("Darkeye", "作品过滤器"), new WorkFilterSettingsPage(themeService, paths.settingsFile(), this),
         {QCoreApplication::translate("Darkeye", "初始范围"), QCoreApplication::translate("Darkeye", "初始排序"), QCoreApplication::translate("Darkeye", "初始过滤器添加绿色封面")}},
        {QCoreApplication::translate("Darkeye", "视频"), videoPage,
         {QCoreApplication::translate("Darkeye", "本地播放器（可选）："),
          QCoreApplication::translate("Darkeye", "视频文件夹路径管理："),
          QCoreApplication::translate("Darkeye", "扫描本地视频提取番号并录入数据库"),
          QCoreApplication::translate("Darkeye", "同步作品本地视频路径")}},
        {QStringLiteral("NFO"), nfoPage,
         {QCoreApplication::translate("Darkeye", "选择作品导出 NFO"),
          QCoreApplication::translate("Darkeye", "从视频路径扫描并导入 Jvedio NFO"),
          QCoreApplication::translate("Darkeye", "从文件夹导入 Jvedio NFO"),
          QCoreApplication::translate("Darkeye", "从 Jvedio NFO 导入作品"),
          QCoreApplication::translate("Darkeye", "从视频路径扫描并导入 MDCZ NFO"),
          QCoreApplication::translate("Darkeye", "从文件夹导入 MDCZ NFO"),
          QCoreApplication::translate("Darkeye", "从 MDCZ NFO 导入作品")}},
        {QCoreApplication::translate("Darkeye", "外部信息服务"), crawlerPage,
         {QCoreApplication::translate("Darkeye", "打开浏览器扩展文件夹"),
          QCoreApplication::translate("Darkeye", "作品 API 前缀"),
          QCoreApplication::translate("Darkeye", "女优 API 前缀"),
          QCoreApplication::translate("Darkeye", "图片下载 API"),
          QCoreApplication::translate("Darkeye", "热门女优 API"),
          QCoreApplication::translate("Darkeye", "接口规则"),
          QCoreApplication::translate("Darkeye", "信息补充器可执行文件"),
          QCoreApplication::translate("Darkeye", "打开软件自动启动信息补充器"),
          QCoreApplication::translate("Darkeye", "信息服务器控制"),
          QCoreApplication::translate("Darkeye", "运行状态")}},
        {QCoreApplication::translate("Darkeye", "外部翻译服务"), new TranslationSettingsPage(themeService, this),
         {QCoreApplication::translate("Darkeye", "翻译引擎"),
          QCoreApplication::translate("Darkeye", "模型"),
          QStringLiteral("Base URL"),
          QStringLiteral("API Key"),
          QCoreApplication::translate("Darkeye", "超时（秒）"),
          QCoreApplication::translate("Darkeye", "重试次数"),
          QCoreApplication::translate("Darkeye", "失败回退"),
          QCoreApplication::translate("Darkeye", "测试输入"),
          QCoreApplication::translate("Darkeye", "测试输出"),
          QCoreApplication::translate("Darkeye", "测试翻译"),
          QStringLiteral("llama-server"),
          QCoreApplication::translate("Darkeye", "GGUF 模型"),
          QCoreApplication::translate("Darkeye", "监听地址"),
          QCoreApplication::translate("Darkeye", "运行模式"),
          QCoreApplication::translate("Darkeye", "参数预设"),
          QCoreApplication::translate("Darkeye", "上下文大小"),
          QStringLiteral("GPU layers"),
          QStringLiteral("threads"),
          QStringLiteral("threads-batch"),
          QStringLiteral("batch-size"),
          QStringLiteral("ubatch-size"),
          QStringLiteral("mlock"),
          QCoreApplication::translate("Darkeye", "自动回填翻译配置"),
          QCoreApplication::translate("Darkeye", "打开软件自动启动"),
          QCoreApplication::translate("Darkeye", "命令预览"),
          QCoreApplication::translate("Darkeye", "运行状态"),
          QCoreApplication::translate("Darkeye", "日志输出")}},
        {QCoreApplication::translate("Darkeye", "外部超分服务"), new UpscaleSettingsPage(themeService, this),
         {QCoreApplication::translate("Darkeye", "超分程序"),
          QCoreApplication::translate("Darkeye", "超分服务地址"),
          QCoreApplication::translate("Darkeye", "打开软件自动启动超分服务"),
          QCoreApplication::translate("Darkeye", "保存并检测连接"),
          QCoreApplication::translate("Darkeye", "连接状态")}},
        {QCoreApplication::translate("Darkeye", "数据库"), new DatabaseSettingsPage(publicDatabase, privateDatabase, paths, themeService, this),
         {QCoreApplication::translate("Darkeye", "公共数据库位置"),
          QCoreApplication::translate("Darkeye", "私有数据库位置"),
          QCoreApplication::translate("Darkeye", "数据库清理碎片"),
          QCoreApplication::translate("Darkeye", "图片数据一致性检查"),
          QCoreApplication::translate("Darkeye", "全量备份公共数据库"),
          QCoreApplication::translate("Darkeye", "全量还原公共数据库"),
          QCoreApplication::translate("Darkeye", "精简备份公共数据库"),
          QCoreApplication::translate("Darkeye", "精简还原公共数据库"),
          QCoreApplication::translate("Darkeye", "备份私有数据库"),
          QCoreApplication::translate("Darkeye", "还原私有数据库"),
          QCoreApplication::translate("Darkeye", "重建私有库与公共库的关联"),
          QCoreApplication::translate("Darkeye", "启用 WebDAV"),
          QStringLiteral("Profile"),
          QStringLiteral("Base URL"),
          QStringLiteral("Remote Root"),
          QCoreApplication::translate("Darkeye", "超时(秒)"),
          QCoreApplication::translate("Darkeye", "备份后自动上传"),
          QCoreApplication::translate("Darkeye", "凭据管理"),
          QCoreApplication::translate("Darkeye", "云端操作")}},
        {QCoreApplication::translate("Darkeye", "快捷键"), new ShortcutSettingsPage(paths.shortcutsFile(), shortcutActions, this), shortcutLabels},
        {QCoreApplication::translate("Darkeye", "关于软件"), new AboutSettingsPage(themeService, this, paths),
         {QCoreApplication::translate("Darkeye", "检查更新"),
          QCoreApplication::translate("Darkeye", "使用本地安装包更新…"),
          QCoreApplication::translate("Darkeye", "自动检查更新并提醒（每周一次）"),
          QCoreApplication::translate("Darkeye", "意见反馈"),
          QCoreApplication::translate("Darkeye", "版本记录"),
          QCoreApplication::translate("Darkeye", "数据目录（data-dir）"),
          QCoreApplication::translate("Darkeye", "配置目录（config）"),
          QCoreApplication::translate("Darkeye", "知识库目录（avwiki）"),
          QCoreApplication::translate("Darkeye", "项目链接"),
          QCoreApplication::translate("Darkeye", "参考项目")}},
    };
    if (static_cast<bool>(mcpSettings)) {
        sections.insert(sections.size() - 2,
                        {QCoreApplication::translate("Darkeye", "MCP 本地服务"),
                         new McpSettingsPage(themeService, mcpSettings, this),
                         {QCoreApplication::translate("Darkeye", "启用 MCP 本地服务"),
                          QCoreApplication::translate("Darkeye", "复制客户端配置"),
                          QCoreApplication::translate("Darkeye", "轮换授权令牌"),
                          QCoreApplication::translate("Darkeye", "当前数据库"),
                          QCoreApplication::translate("Darkeye", "权限"),
                          QCoreApplication::translate("Darkeye", "端点配置文件")}});
    }

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(Spacing::Dialog);
    layout->setSpacing(Spacing::GroupGap);

    auto *sidebar = new QWidget(this);
    sidebar->setFixedWidth(176);
    auto *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(0, 0, 0, 0);
    auto *search = new DesignLineEdit(sidebar);
    search->setAccessibleName(QCoreApplication::translate("Darkeye", "搜索设置"));
    search->setPlaceholderText(QCoreApplication::translate("Darkeye", "搜索设置"));
    search->setClearButtonEnabled(true);
    sidebarLayout->addWidget(search);

    auto *menu = new QListWidget(sidebar);
    menu->setObjectName(QStringLiteral("DesignListWidget"));
    menu->setAccessibleName(QCoreApplication::translate("Darkeye", "设置分类与搜索结果"));
    menu->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sidebarLayout->addWidget(menu, 1);
    auto *empty = new DesignLabel(QCoreApplication::translate("Darkeye", "未找到匹配的设置"), sidebar);
    empty->setAlignment(Qt::AlignCenter);
    sidebarLayout->addWidget(empty, 1);
    layout->addWidget(sidebar);

    auto *content = new QVBoxLayout;
    auto *title = new DesignLabel(sections.first().title, this);
    title->setObjectName(QStringLiteral("DesignModalTitle"));
    auto *closeButton = new IconButton(QStringLiteral("x"), QCoreApplication::translate("Darkeye", "关闭设置"),
                                       &themeService, this);
    closeButton->setButtonPixelSize(28);
    closeButton->setIconPixelSize(20);
    closeButton->setAutoDefault(false);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);

    auto *heading = new QHBoxLayout;
    heading->addWidget(title, 1);
    heading->addWidget(closeButton, 0, Qt::AlignTop | Qt::AlignRight);
    content->addLayout(heading);
    auto *stack = new QStackedWidget(this);
    for (const auto &section : sections) {
        auto *area = new QScrollArea(stack);
        area->setObjectName(QStringLiteral("DesignScrollMenuArea"));
        area->viewport()->setObjectName(QStringLiteral("DesignScrollMenuViewport"));
        area->setFrameShape(QFrame::NoFrame);
        area->setWidgetResizable(true);
        if (section.page == crawlerPage)
            area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *body = new QWidget;
        body->setProperty("designScrollMenuContent", true);
        auto *bodyLayout = new QVBoxLayout(body);
        bodyLayout->setContentsMargins(0, 0, 0, 0);
        bodyLayout->setSizeConstraint(QLayout::SetMinimumSize);
        bodyLayout->addWidget(section.page);
        if (section.page != navigationPage)
            bodyLayout->addStretch();
        section.page->setProperty("designScrollMenuContent", true);
        area->setWidget(body);
        stack->addWidget(area);
    }
    content->addWidget(stack, 1);
    layout->addLayout(content, 1);

    const auto populate = [menu, empty, stack, sections](const QString &text) {
        menu->clear();
        const auto query = text.simplified();
        const auto words = query.split(u' ');
        for (int index = 0; index < sections.size(); ++index) {
            const auto &section = sections.at(index);
            const auto addItem = [menu, index](const QString &caption, const QString &anchor = {}) {
                auto *item = new QListWidgetItem(caption, menu);
                item->setData(Qt::UserRole, index);
                item->setData(Qt::UserRole + 1, anchor);
                item->setToolTip(caption);
                item->setSizeHint(QSize(0, 34));
            };
            if (query.isEmpty() || section.title.contains(query, Qt::CaseInsensitive))
                addItem(section.title);
            if (query.isEmpty()) continue;
            for (const auto &label : section.searchLabels) {
                const auto searchable = section.title + u' ' + label;
                if (std::ranges::all_of(words, [&searchable](const QString &word) {
                        return searchable.contains(word, Qt::CaseInsensitive);
                    }))
                    addItem(label + QStringLiteral(" · ") + section.title, label);
            }
        }
        menu->setVisible(menu->count() > 0);
        empty->setVisible(menu->count() == 0);
        if (menu->count() > 0)
            menu->setCurrentRow(query.isEmpty() ? stack->currentIndex() : 0);
    };
    const auto openSection = [stack, title, sections](int index) {
        const auto &section = sections.at(index);
        section.page->initialize();
        auto *area = static_cast<QScrollArea *>(stack->widget(index));
        area->widget()->layout()->activate();
        stack->setCurrentIndex(index);
        title->setText(section.title);
        return area;
    };
    const auto openItem = [sections, openSection](const QListWidgetItem *item) {
        if (!item) return;
        const int index = item->data(Qt::UserRole).toInt();
        auto *area = openSection(index);
        const auto anchor = item->data(Qt::UserRole + 1).toString();
        if (anchor.isEmpty()) return;

        for (auto *widget : sections.at(index).page->findChildren<QWidget *>()) {
            const auto *label = qobject_cast<QLabel *>(widget);
            const auto *button = qobject_cast<QAbstractButton *>(widget);
            if ((label && label->text() == anchor) || (button && button->text() == anchor)) {
                QTimer::singleShot(0, area, [area, target = QPointer<QWidget>(widget)] {
                    if (target) area->ensureWidgetVisible(target, 12, 24);
                });
                break;
            }
        }
    };
    connect(search, &QLineEdit::textChanged, this, populate);
    connect(search, &QLineEdit::returnPressed, this, [menu, openItem] { openItem(menu->currentItem()); });
    for (const auto &[key, step] : {std::pair{Qt::Key_Up, -1}, std::pair{Qt::Key_Down, 1}}) {
        auto *shortcut = new QShortcut(QKeySequence(key), search);
        shortcut->setContext(Qt::WidgetShortcut);
        connect(shortcut, &QShortcut::activated, menu, [menu, step] {
            if (menu->count() > 0)
                menu->setCurrentRow(qBound(0, menu->currentRow() + step, menu->count() - 1));
        });
    }
    connect(menu, &QListWidget::itemClicked, this, openItem);
    connect(menu, &QListWidget::itemActivated, this, openItem);
    m_runWorkspaceCommand = [sections](const QString &id) {
        const auto command = std::ranges::find_if(settingsCommands, [&id](const SettingsCommand &entry) {
            return id == QLatin1StringView(entry.id);
        });
        if (command == std::end(settingsCommands)) return;

        for (const auto &section : sections) {
            auto *page = section.page;
            if (!command->pageType.cast(page)) continue;

            page->initialize();
            for (auto *button : page->findChildren<QAbstractButton *>()) {
                if (button->property("settingsCommand").toString() != id) continue;
                QTimer::singleShot(0, button, &QAbstractButton::click);
                return;
            }
            return;
        }
    };
    populate({});
    search->setFocus();

    connect(videoPage, &VideoSettingsPage::worksChanged, this, &SettingsDialog::worksChanged);
    connect(videoPage, &VideoSettingsPage::quickWorkRequested, this, &SettingsDialog::quickWorkRequested);
    connect(nfoPage, &NfoSettingsPage::referencesChanged, this, &SettingsDialog::referencesChanged);
    connect(nfoPage, &NfoSettingsPage::tagsChanged, this, &SettingsDialog::tagsChanged);
    connect(nfoPage, &NfoSettingsPage::actressesChanged, this, &SettingsDialog::actressesChanged);
    connect(nfoPage, &NfoSettingsPage::actorsChanged, this, &SettingsDialog::actorsChanged);
    connect(nfoPage, &NfoSettingsPage::worksChanged, this, &SettingsDialog::worksChanged);
}

QMap<QString, QString> SettingsDialog::workspaceCommands()
{
    QMap<QString, QString> commands;
    for (const auto &command : settingsCommands) {
        QString title = QCoreApplication::translate("Darkeye", command.title);
        if (&command.pageType == &DatabaseSettingsPage::staticMetaObject)
            title.prepend(QCoreApplication::translate("Darkeye", "数据库运维 · "));
        commands.insert(QString(workspaceCommandPrefix) + QLatin1StringView(command.id), title);
    }
    return commands;
}

void SettingsDialog::runWorkspaceCommand(const QString &id)
{
    m_runWorkspaceCommand(id);
}

namespace {
constexpr qreal settingsCornerCut = 14.0;
}

void SettingsDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    const auto outline = chamferPath(QRectF(rect()), settingsCornerCut);
    setMask(QRegion(outline.toFillPolygon().toPolygon()));
}

void SettingsDialog::paintEvent(QPaintEvent *)
{
    const auto tokens = m_themeService.currentTokens();
    setProperty("dialogBackground", QColor(tokens.background));
    setProperty("dialogBorder", QColor(tokens.border));
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(QColor(tokens.background));
    painter.setPen(QPen(QColor(tokens.border), 1));
    painter.drawPath(chamferPath(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), settingsCornerCut));
}

QComboBox *SettingsDialog::themeSelector() const
{
    return m_commonPage->themeSelector();
}

} // namespace darkeye
