#include <QCoreApplication>
#include <QMessageBox>
#include <QCloseEvent>
#include "ui/pages/AddWorkTabPage3.h"
#include "ui/pages/PageScrollArea.h"

#include "darkeye_ui/theme/ThemeService.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "darkeye_ui/components/CompleterLineEdit.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/IconButton.h"
#include "ui/components/PersonTransferSelector.h"
#include "ui/components/WorkTagSelector.h"
#include "ui/dialogs/AddActorDialog.h"
#include "ui/dialogs/AddActressDialog.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/components/TokenControls.h"
#include "ui/components/CrawlerFieldSelector.h"
#include "ui/components/ExternalNavigation.h"
#include "ui/components/FanartStripWidget.h"
#include "ui/components/ImageDropWidget.h"
#include "ui/components/AsyncImageLabel.h"
#include "ui/components/WikiTextEdit.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "settings/Paths.h"
#include "settings/Settings.h"
#include "utils/MediaUtils.h"
#include "utils/TextUtils.h"
#include "domain/SerialNumber.h"
#include "database/SqliteConnection.h"
#include "services/WorkCoverStorage.h"
#include "services/SpineThumbnail.h"
#include "cover_maker/SleeveEditor.h"
#include "cover_maker/UpscaleClient.h"
#include "crawler/CrawlerScheduler.h"
#include "services/ImageFetchService.h"
#include "services/LlmTranslationService.h"

#include <QAbstractItemView>
#include <QAction>
#include <QComboBox>
#include <QCompleter>
#include <QDebug>
#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonArray>
#include <QLineEdit>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QShowEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace darkeye
{
namespace
{

void replacePersonId(QList<qint64> &ids, qint64 sourceId, qint64 targetId)
{
    const qsizetype sourceIndex = ids.indexOf(sourceId);
    if (sourceIndex < 0)
        return;
    if (ids.contains(targetId))
        ids.removeAt(sourceIndex);
    else
        ids[sourceIndex] = targetId;
}
constexpr int kFormControlMinimumHeight = 32;
const auto originalCoverSlot = QStringLiteral("cover");
const auto alternateCoverSlot = QStringLiteral("alternate_cover");
const auto hiddenInformationSlot = QStringLiteral("hidden_info");

// Python stores an unknown runtime as 0, while the C++ repository also has to
// handle older rows where the column is NULL.  Both values render as "未知" in
// the editor and must therefore be the same value from the view-model's
// change-tracking perspective.
bool sameRuntime(const std::optional<int> &first, const std::optional<int> &second)
{
    return first == second
        || (!first.has_value() && second.has_value() && *second == 0)
        || (!second.has_value() && first.has_value() && *first == 0);
}

// QPlainTextEdit stores every line break as LF.  Existing databases may still
// contain CRLF (or CR) text from the Python application, so comparing the raw
// database value after loading would make an untouched multi-line field look
// modified.  Compare using the editor's line-ending representation instead.
bool samePlainText(const QString &editorValue, QString storedValue)
{
    storedValue.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    storedValue.replace(QChar('\r'), QChar('\n'));
    return editorValue == storedValue;
}

template <typename Callback>
auto withShortDatabase(const QString &databasePath, bool readOnly, QString *errorMessage,
                       Callback &&callback) -> decltype(callback(QSqlDatabase{}))
{
    using Result = decltype(callback(QSqlDatabase{}));
    SqliteConnection connection;
    if (!connection.open(databasePath, readOnly, errorMessage))
        return Result{};
    return callback(connection.database());
}
} // namespace

AddWorkTabPage3::AddWorkTabPage3(QSqlDatabase database, ThemeService &themes,
                                   CrawlerScheduler &crawlerScheduler,
                                   QString coverDirectory, QString fanartDirectory,
                                   QUrl imageFetchEndpoint,
                                   QWidget *parent, QString actressPortraitDirectory, QString actorPortraitDirectory)
    : LazyWidget(parent), m_database(database), m_repository(database), m_references(database),
      m_people(std::move(database)), m_themes(themes),
      m_actressPortraitDirectory(std::move(actressPortraitDirectory)),
      m_actorPortraitDirectory(std::move(actorPortraitDirectory)), m_coverDirectory(std::move(coverDirectory)),
      m_fanartDirectory(std::move(fanartDirectory)),
      m_imageFetchEndpoint(std::move(imageFetchEndpoint)),
      m_crawlerScheduler(crawlerScheduler)
{
}

void AddWorkTabPage3::lazyLoad()
{
    if (m_fanartDirectory.isEmpty() && !m_coverDirectory.isEmpty())
        m_fanartDirectory =
            QDir(QFileInfo(m_coverDirectory).absolutePath()).filePath(QStringLiteral("fanart"));
    const QString locale = settings::activeInterfaceLocale();
    const bool japaneseInterface = locale == QStringLiteral("ja");
    const bool traditionalChineseInterface = locale == QStringLiteral("zh_TW");
    if (traditionalChineseInterface) {
        m_localizedTitleField = &Work::traditionalChineseTitle;
        m_localizedStoryField = &Work::traditionalChineseStory;
        m_translationTarget = QStringLiteral("zh-TW");
    } else if (locale == QStringLiteral("ko")) {
        m_localizedTitleField = &Work::koreanTitle;
        m_localizedStoryField = &Work::koreanStory;
        m_translationTarget = QStringLiteral("ko");
    }
    const QString sharedLayoutPath = settings::Paths().addWorkWorkspaceLayoutFile();
    m_workspaceLayoutPath = sharedLayoutPath;
    if (japaneseInterface) {
        const QFileInfo sharedLayout(sharedLayoutPath);
        m_workspaceLayoutPath = sharedLayout.dir().filePath(
            sharedLayout.completeBaseName() + QStringLiteral(".ja.json"));
    }
    m_imageDrop = new ImageDropWidget(m_coverDirectory, this);
    m_imageDrop->setObjectName(QStringLiteral("WorkCoverDropWidget"));
    m_imageDrop->setPurpose(QCoreApplication::translate("Darkeye", "作品封面"), QCoreApplication::translate("Darkeye", "把JAV封面拖进来"));
    // Python 的 CoverDropWidget 固定 0.7 宽高比并展示原图右侧（JAV 封面）。
    m_imageDrop->setPreviewAspectRatio(0.7);
    m_imageDrop->setFitMode(ImageFitMode::RightCover);
    m_imageDrop->setQualityBadgeEnabled(true);
    m_alternateCoverDrop = new ImageDropWidget(m_coverDirectory, this);
    m_alternateCoverDrop->setObjectName(QStringLiteral("WorkAlternateCoverDropWidget"));
    m_alternateCoverDrop->setPurpose(QCoreApplication::translate("Darkeye", "处理后封面"),
        QCoreApplication::translate("Darkeye", "可制作或超分封面，生成后将优先显示在作品卡片上。"));
    m_alternateCoverDrop->setPreviewAspectRatio(0.7);
    m_alternateCoverDrop->setFitMode(ImageFitMode::RightCover);

    m_coverSourcesDialog = createCoverSourcesDialog();
    m_coverSourcesAction = m_imageDrop->addAction(QCoreApplication::translate("Darkeye", "封面来源"),
        this, [this] { m_coverSourcesDialog->open(); });
    m_coverSourcesAction->setObjectName(QStringLiteral("WorkCoverSourcesAction"));
    m_editCoverAction = m_imageDrop->addAction(QCoreApplication::translate("Darkeye", "制作封面…"),
                                           this, &AddWorkTabPage3::openCoverEditor);
    m_editCoverAction->setObjectName(QStringLiteral("WorkCustomCoverAction"));
    m_upscaleCoverAction = m_imageDrop->addAction(QCoreApplication::translate("Darkeye", "一键 2 倍超分"),
                                          this, &AddWorkTabPage3::upscaleCover);
    m_upscaleCoverAction->setObjectName(QStringLiteral("WorkUpscaleCoverAction"));
    m_coverUpscaler = new cover_maker::UpscaleClient(this);
    updateAlternateCoverActions();
    connect(m_coverUpscaler, &cover_maker::UpscaleClient::busyChanged, this, [this](bool busy) {
        updateAlternateCoverActions();
        m_upscaleCoverAction->setText(busy ? QCoreApplication::translate("Darkeye", "正在超分…")
                                           : QCoreApplication::translate("Darkeye", "一键 2 倍超分"));
    });
    connect(m_coverUpscaler, &cover_maker::UpscaleClient::failed, this, [this](const QString &error) {
        m_upscaleWork.reset();
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "封面超分失败：%1").arg(error), &m_themes);
    });
    connect(m_coverUpscaler, &cover_maker::UpscaleClient::completed, this, [this](const QImage &result) {
        const auto work = std::exchange(m_upscaleWork, std::nullopt);
        if (!work)
            return;
        const QString path = alternateCoverPath(*work, QStringLiteral("jpg"));
        QString error;
        if (!saveAlternateCover(m_database.databaseName(), m_coverDirectory, *work, path, result, &error))
        {
            Toast::showError(window(), QCoreApplication::translate("Darkeye", "保存超分封面失败：%1").arg(error), &m_themes);
            return;
        }
        alternateCoverSaved(work->id, path);
        Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "2 倍超分封面已保存"), &m_themes);
    });
    const auto applyQualityBadgeTheme = [this]
    {
        const ThemeTokens tokens = m_themes.currentTokens();
        // Keep this identical to Python's _quality_badge_qss_from_tokens():
        // theme background, with warning-coloured text and border.
        m_imageDrop->setQualityBadgeStyleSheet(
            QStringLiteral("QLabel#coverQualityBadge {"
                           "background-color: %1; color: %2; border: %3 solid %2; "
                           "border-radius: %4; font-family: %5; font-size: %6; "
                           "font-weight: 600; padding: 1px 6px; }")
                .arg(tokens.background, tokens.warning, tokens.borderWidth,
                     tokens.radiusMd, tokens.fontFamilyBase, tokens.fontSizeBase),
            QColor(tokens.warning));
    };
    applyQualityBadgeTheme();
    connect(&m_themes, &ThemeService::themeChanged, this,
            [applyQualityBadgeTheme](ThemeId) {
                applyQualityBadgeTheme();
            });
    m_crawlerImageFetch = new ImageFetchService(m_imageFetchEndpoint, this);
    m_highQualityCoverFetch = new ImageFetchService(m_imageFetchEndpoint, this);
    m_coverSourceFetch = new ImageFetchService(m_imageFetchEndpoint, this);
    connect(m_coverSourceFetch, &ImageFetchService::requestFinished, this,
            [this](quint64 requestId, bool succeeded, const QString &path, const QString &error) {
                if (requestId != m_coverSourceRequestId)
                    return;
                m_coverSourceRequestId = 0;
                refreshCoverSourceRows();
                if (!succeeded) {
                    auto *anchor = m_coverSourcesDialog->isVisible() ? m_coverSourcesDialog : window();
                    Toast::showError(anchor, QCoreApplication::translate("Darkeye", "封面下载失败：%1").arg(error),
                                     &m_themes);
                    return;
                }
                if (!m_workUnavailable && m_imageDrop->setPendingImagePath(path)) {
                    showCoverTab(originalCoverSlot);
                    m_coverSourcesDialog->accept();
                    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "原封面已替换，请保存作品"),
                                       &m_themes);
                }
                QFile::remove(path);
            });
    connect(m_crawlerImageFetch, &ImageFetchService::requestFinished, this,
            [this](quint64, bool succeeded, const QString &destinationPath,
                   const QString &errorMessage)
            {
                if (m_crawlSerial.isEmpty())
                    return;
                if (succeeded)
                {
                    m_imageDrop->setPendingImagePath(destinationPath);
                    const QString serial = m_crawlSerial;
                    m_crawlSerial.clear();
                    m_crawlerScheduler.complete(serial, true);
                    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "采集与封面下载完成"), &m_themes);
                    return;
                }
                const QString serial = m_crawlSerial;
                m_crawlSerial.clear();
                m_crawlerScheduler.complete(serial, false);
                Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "信息已采集，但封面下载失败：%1")
                                       .arg(errorMessage), &m_themes);
            });
    connect(m_highQualityCoverFetch, &ImageFetchService::requestFinished, this,
            [this](quint64, bool succeeded, const QString &destinationPath,
                   const QString &errorMessage)
            {
                m_highQualityCoverFetching = false;
                if (!succeeded)
                {
                    Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "高清图下载失败：%1")
                                                   .arg(errorMessage), &m_themes);
                    return;
                }
                m_imageDrop->setPendingImagePath(destinationPath);
                Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "高清封面已更新，请保存作品"),
                                   &m_themes);
            });

    auto *form = new QFormLayout;
    const QString completionDatabasePath = m_database.databaseName();
    m_serialNumber = new CompleterLineEdit(
        [completionDatabasePath]
        {
            QString errorMessage;
            return withShortDatabase(completionDatabasePath, true, &errorMessage,
                                     [](QSqlDatabase connection)
                                     { return WorkRepository(connection).serialSuggestions(); });
        }, this);
    m_serialNumber->setProperty("workControlId", QStringLiteral("WorkSerialInput"));
    m_chineseTitle = new DesignPlainTextEdit(this);
    m_chineseTitle->setProperty("workControlId", QStringLiteral("WorkChineseTitleInput"));
    m_japaneseTitle = new DesignPlainTextEdit(this);
    m_japaneseTitle->setProperty("workControlId", QStringLiteral("WorkJapaneseTitleInput"));
    m_director = new CompleterLineEdit(
        [completionDatabasePath]
        {
            QString errorMessage;
            return withShortDatabase(completionDatabasePath, true, &errorMessage,
                                     [](QSqlDatabase connection)
                                     { return WorkRepository(connection).directorSuggestions(); });
        }, this);
    m_director->setProperty("workControlId", QStringLiteral("WorkDirectorInput"));
    m_releaseDate = new DesignLineEdit(this);
    m_releaseDate->setPlaceholderText(QStringLiteral("YYYY-MM-DD"));
    m_runtime = new TokenSpinBox(this);
    // Keep the same upper bound as Python's AddWorkTabPage3.  Imported works
    // occasionally contain long-running compilation or bonus-disc durations.
    m_runtime->setRange(0, 9999);
    m_runtime->installEventFilter(this);
    m_maker = new DesignComboBox(this);
    m_label = new DesignComboBox(this);
    m_series = new DesignComboBox(this);
    m_maker->setProperty("workControlId", QStringLiteral("WorkMakerInput"));
    m_label->setProperty("workControlId", QStringLiteral("WorkLabelInput"));
    m_series->setProperty("workControlId", QStringLiteral("WorkSeriesInput"));
    // Keep long reference names from determining the combo box width.  The
    // Python fields have no explicit minimum width, so the dock decides it.
    for (QComboBox *combo : {m_maker, m_label, m_series})
    {
        combo->installEventFilter(this);
        combo->setEditable(true);
        combo->setInsertPolicy(QComboBox::NoInsert);
        combo->completer()->setCompletionMode(QCompleter::PopupCompletion);
        combo->completer()->setFilterMode(Qt::MatchContains);
        combo->completer()->popup()->setObjectName(QStringLiteral("DesignComboBoxPopup"));
        connect(combo->lineEdit(), &QLineEdit::editingFinished, this, [combo] {
            // Discard a search that did not change the selected reference.
            combo->setEditText(combo->itemText(combo->currentIndex()));
        });
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(0);
        combo->setMinimumHeight(kFormControlMinimumHeight);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    m_notes = new WikiTextEdit(this);
    m_notes->setProperty("workControlId", QStringLiteral("WorkNotesInput"));
    // Python's WikiTextEdit starts completion loading on QThreadPool.  Use the
    // C++ equivalent rather than creating the full serial-number model while
    // the management page is still building its first frame.
    m_notes->setCompleterLoader(
        [this]
        {
            QString errorMessage;
            return withShortDatabase(m_database.databaseName(), true, &errorMessage,
                                     [](QSqlDatabase connection)
                                     { return WorkRepository(connection).serialSuggestions(); });
        });
    m_notes->setWorkIdResolver([this](const QString &serial) {
        QString errorMessage;
        return withShortDatabase(m_database.databaseName(), true, &errorMessage,
                                 [&serial](QSqlDatabase connection)
                                 { return WorkRepository(connection).findIdBySerial(serial); });
    });
    m_notes->setImageResolver([this](const QString &serial) {
        QString errorMessage;
        const auto id = withShortDatabase(
            m_database.databaseName(), true, &errorMessage,
            [&serial](QSqlDatabase connection)
            { return WorkRepository(connection).findIdBySerial(serial); });
        if (!id) return QString();
        const auto work = withShortDatabase(
            m_database.databaseName(), true, &errorMessage,
            [id](QSqlDatabase connection) { return WorkRepository(connection).findById(*id); });
        return work ? utils::preferredCoverPath(m_coverDirectory, work->imageUrl, work->image2Url)
                    : QString();
    });
    connect(m_notes, &WikiTextEdit::workLinkRequested,
            this, &AddWorkTabPage3::workLinkRequested);
    connect(m_notes, &WikiTextEdit::actressLinkRequested,
            this, &AddWorkTabPage3::actressLinkRequested);
    m_chineseStory = new DesignPlainTextEdit(this);
    m_japaneseStory = new DesignPlainTextEdit(this);
    const auto configureFormField = [](QWidget *widget) {
        widget->setMinimumHeight(kFormControlMinimumHeight);
        widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    };
    const auto createIdInput = [this, &configureFormField](const QString &controlId) {
        auto *input = new DesignLineEdit(this);
        input->setProperty("workControlId", controlId);
        configureFormField(input);
        return input;
    };
    m_fanzaVideoId = createIdInput(QStringLiteral("WorkFanzaVideoIdInput"));
    m_fanzaDvdId = createIdInput(QStringLiteral("WorkFanzaDvdIdInput"));
    m_dugaId = createIdInput(QStringLiteral("WorkDugaIdInput"));
    m_mgsId = createIdInput(QStringLiteral("WorkMgsIdInput"));
    for (QWidget *field : {static_cast<QWidget *>(m_serialNumber),
                           static_cast<QWidget *>(m_director),
                           static_cast<QWidget *>(m_releaseDate),
                           static_cast<QWidget *>(m_runtime)})
        configureFormField(field);

    const auto addFormRow = [this](QFormLayout *target, const QString &label, QWidget *field) {
        auto *formLabel = new DesignLabel(label, this);
        formLabel->setFormLabelColumn();
        target->addRow(formLabel, field);
    };
    // Cover/video paths remain backing fields for the cover and local-video
    // features, but are deliberately not rows in this pane.
    addFormRow(form, QCoreApplication::translate("Darkeye", "番号："), m_serialNumber);
    addFormRow(form, QCoreApplication::translate("Darkeye", "发布日期："), m_releaseDate);
    addFormRow(form, QCoreApplication::translate("Darkeye", "导演："), m_director);
    addFormRow(form, QCoreApplication::translate("Darkeye", "影片长度："), m_runtime);
    addFormRow(form, QCoreApplication::translate("Darkeye", "片商："), m_maker);
    addFormRow(form, QCoreApplication::translate("Darkeye", "厂牌："), m_label);
    addFormRow(form, QCoreApplication::translate("Darkeye", "系列："), m_series);
    m_actresses = new PersonTransferSelector(QCoreApplication::translate("Darkeye", "女优"), this, &m_themes);
    m_actresses->setObjectName(QStringLiteral("WorkActressSelector"));
    m_actors = new PersonTransferSelector(QCoreApplication::translate("Darkeye", "男优"), this, &m_themes);
    m_actors->setObjectName(QStringLiteral("WorkActorSelector"));
    for (auto *selector : {m_actresses, m_actors}) {
        const PersonKind kind = selector == m_actresses ? PersonKind::Actress : PersonKind::Actor;
        connect(selector, &PersonTransferSelector::detailRequested, this,
                [this, kind](qint64 id) { emit personDetailRequested(kind, id); });
        connect(selector, &PersonTransferSelector::editRequested, this,
                [this, kind](qint64 id) { emit personEditRequested(kind, id); });
    }
    QString tagError;
    const QList<TagOption> tagOptions = withShortDatabase(
        m_database.databaseName(), true, &tagError,
        [](QSqlDatabase connection) { return WorkRepository(connection).tagOptions(); });
    m_tags = new WorkTagSelector(tagOptions, &m_themes, this);
    m_tags->setSelectedColumnLayout(WorkTagSelector::SelectedColumnLayout::ThreeColumns);
    m_tags->useResponsiveLayout();
    m_tags->setLoader(
        [this]
        {
            QString errorMessage;
            return withShortDatabase(m_database.databaseName(), true, &errorMessage,
                                     [](QSqlDatabase connection)
                                     { return WorkRepository(connection).tagOptions(); });
        });
    connect(m_actresses, &PersonTransferSelector::addRequested, this, [this] {
        auto *dialog = new AddActressDialog(m_database, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &AddActressDialog::personAdded, this, [this](qint64 id) {
            m_associationsLoaded = false;
            refreshAssociations();
            m_actresses->selectId(id);
            emit peopleChanged(PersonKind::Actress);
        });
        dialog->open();
    });
    connect(m_actors, &PersonTransferSelector::addRequested, this, [this] {
        auto *dialog = new AddActorDialog(m_database, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &AddActorDialog::personAdded, this, [this](qint64 id) {
            m_associationsLoaded = false;
            refreshAssociations();
            m_actors->selectId(id);
            emit peopleChanged(PersonKind::Actor);
        });
        dialog->open();
    });
    m_fanart =
        new FanartStripWidget(m_fanartDirectory, m_coverDirectory, m_imageFetchEndpoint, this);
    m_fanart->setProperty("workControlId", QStringLiteral("WorkFanartStrip"));
    m_fanart->setMode(FanartStripWidget::Mode::Edit);
    m_fanart->setCanAdd(true);
    m_crawlerFields = new CrawlerFieldSelector(this, true);
    // Python uses a compact 32 px IconPushButton here.  A text button makes
    // the second grid column determine the crawler pane's minimum width.
    auto *crawlButton = new IconButton(QStringLiteral("arrow_down_to_line"), &m_themes,
                                       m_crawlerFields);
    crawlButton->setToolTip(QCoreApplication::translate("Darkeye", "通过信息补充器采集当前番号；插队并立即执行。"));
    crawlButton->setIconPixelSize(24);
    crawlButton->setButtonPixelSize(32);
    m_crawlerFields->appendRowWidget(crawlButton, 1);
    m_saveButton = new DesignButton({}, this);
    auto *saveButton = m_saveButton;
    saveButton->setObjectName(QStringLiteral("WorkSaveButton"));
    saveButton->setMinimumHeight(kFormControlMinimumHeight);
    saveButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_detailButton = new IconButton(QStringLiteral("eye"), &m_themes, this);
    m_detailButton->setToolTip(QCoreApplication::translate("Darkeye", "查看作品详情"));
    m_detailButton->setIconPixelSize(16);
    m_detailButton->setButtonPixelSize(28);
    connect(saveButton, &QPushButton::clicked, this, &AddWorkTabPage3::save);
    connect(m_detailButton, &QPushButton::clicked, this, &AddWorkTabPage3::openCurrentWorkDetail);
    connect(crawlButton, &QPushButton::clicked, this, &AddWorkTabPage3::crawlSelectedFields);
    connect(&m_crawlerScheduler, &CrawlerScheduler::workFetched, this,
            &AddWorkTabPage3::applyCrawledData);
    connect(&m_crawlerScheduler, &CrawlerScheduler::workFailed, this,
            [this](const QString &serial, const QString &message)
            {
                if (serial == currentSerialNumber())
                    Toast::showError(window(), QCoreApplication::translate("Darkeye", "采集失败：%1").arg(message),
                                     &m_themes);
            });
    connect(m_imageDrop, &ImageDropWidget::imageRejected, this,
            [this](const QString &message) { Toast::showError(window(), message, &m_themes); });
    connect(m_alternateCoverDrop, &ImageDropWidget::imageRejected, this,
            [this](const QString &message) { Toast::showError(window(), message, &m_themes); });
    connect(m_alternateCoverDrop, &ImageDropWidget::dirtyChanged, this,
            [this](bool) { markEditorChanged(); });
    connect(m_imageDrop, &ImageDropWidget::qualityBadgeClicked, this,
            &AddWorkTabPage3::fetchHighQualityCover);
    connect(m_fanart, &FanartStripWidget::fanartChanged, this,
            [this](const QList<FanartEntry> &) {
                if (m_loadingEditor) return;
                m_fanartDirty = true;
                markEditorChanged();
            });
    connect(m_fanart, &FanartStripWidget::imageRejected, this,
            [this](const QString &message) { Toast::showError(window(), message, &m_themes); });
    const auto trackEditorChange = [this] { markEditorChanged(); };
    connect(m_serialNumber, &QLineEdit::textChanged, this, [this] {
        if (m_normalizingSerial)
            return;
        // The Python view-model stores serials as trimmed upper-case text.
        // Normalize the visible field too, so completion, lookup, crawling and
        // the eventual cover filename all operate on the same value.
        const QString normalized = m_serialNumber->text().trimmed().toUpper();
        if (normalized != m_serialNumber->text())
        {
            m_normalizingSerial = true;
            {
                const QSignalBlocker blocker(m_serialNumber);
                m_serialNumber->setText(normalized);
                m_serialNumber->setCursorPosition(normalized.size());
            }
            m_normalizingSerial = false;
        }
        if (!m_loadingEditor)
        {
            m_pendingCrawledCoverSources.clear();
            m_pendingPriorityCoverSource.clear();
            m_serialLookupWorkId.reset();
            checkSerialAvailability();
        }
        markEditorChanged();
    });
    connect(m_serialNumber, &QLineEdit::editingFinished,
            this, &AddWorkTabPage3::checkSerialAvailability);
    connect(m_serialNumber, &QLineEdit::returnPressed,
            this, &AddWorkTabPage3::checkSerialAvailability);
    connect(m_chineseTitle, &QPlainTextEdit::textChanged, this, trackEditorChange);
    connect(m_japaneseTitle, &QPlainTextEdit::textChanged, this, trackEditorChange);
    connect(m_director, &QLineEdit::textChanged, this, trackEditorChange);
    connect(m_releaseDate, &QLineEdit::textChanged, this, trackEditorChange);
    connect(m_runtime, qOverload<int>(&QSpinBox::valueChanged), this, trackEditorChange);
    connect(m_maker, qOverload<int>(&QComboBox::currentIndexChanged), this, trackEditorChange);
    connect(m_label, qOverload<int>(&QComboBox::currentIndexChanged), this, trackEditorChange);
    connect(m_series, qOverload<int>(&QComboBox::currentIndexChanged), this, trackEditorChange);
    for (auto *input : {m_fanzaVideoId, m_fanzaDvdId, m_dugaId, m_mgsId})
        connect(input, &QLineEdit::textChanged, this, trackEditorChange);
    connect(m_notes, &QTextEdit::textChanged, this, trackEditorChange);
    connect(m_chineseStory, &QPlainTextEdit::textChanged, this, trackEditorChange);
    connect(m_japaneseStory, &QPlainTextEdit::textChanged, this, trackEditorChange);
    connect(m_actresses, &PersonTransferSelector::selectionChanged, this, trackEditorChange);
    connect(m_actors, &PersonTransferSelector::selectionChanged, this, trackEditorChange);
    connect(m_tags, &WorkTagSelector::selectionChanged, this, trackEditorChange);
    connect(m_imageDrop, &ImageDropWidget::imageChanged, this,
            [this](const QString &path) {
                m_imageUrl = path;
                markEditorChanged();
            });
    connect(m_imageDrop, &ImageDropWidget::dirtyChanged, this,
            [this](bool) { markEditorChanged(); });

    // Python 版将这些内容放入 MyADS 工作区而非一个固定表单；保持相同的独立内容槽，
    // 使用户可以拆分、合并和保存标签布局。
    auto container = [this](const QString &slot, const QString &title, bool scrollable = true) {
        auto *widget = new QWidget(this);
        widget->setProperty("addwork_slot", slot);
        widget->setProperty("addwork_title", title);
        auto *layout = new QVBoxLayout(scrollable ? addPageScrollArea(widget) : widget);
        layout->setContentsMargins(8, 8, 8, 8);
        m_slotWidgets.insert(slot, widget);
        return layout;
    };
    auto *coverLayout = container(originalCoverSlot, QCoreApplication::translate("Darkeye", "原封面"));
    coverLayout->addWidget(m_imageDrop, 1);
    auto *alternateCoverLayout = container(
        alternateCoverSlot, QCoreApplication::translate("Darkeye", "处理后封面（选填）"));
    alternateCoverLayout->addWidget(m_alternateCoverDrop, 1);

    auto *basicLayout = container(QStringLiteral("basic"), QCoreApplication::translate("Darkeye", "基础信息"));
    // Python builds each base-information entry as a QHBoxLayout: its label
    // and editor always stay on the same line.  WrapLongRows made the C++
    // QFormLayout move an editor below its label as a dock was narrowed,
    // producing a different (and unstable) compact layout.
    const auto configureForm = [](QFormLayout *layout) {
        layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        layout->setRowWrapPolicy(QFormLayout::DontWrapRows);
        layout->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
        layout->setHorizontalSpacing(6);
        layout->setVerticalSpacing(2);
    };
    configureForm(form);
    basicLayout->addLayout(form);
    auto *actionLayout = new QHBoxLayout();
    actionLayout->addWidget(saveButton, 1);
    actionLayout->addWidget(m_detailButton, 0, Qt::AlignVCenter);
    basicLayout->addLayout(actionLayout);
    basicLayout->addStretch();
    auto *hiddenLayout = container(hiddenInformationSlot, QCoreApplication::translate("Darkeye", "隐藏信息"));
    auto *hiddenForm = new QFormLayout;
    configureForm(hiddenForm);
    addFormRow(hiddenForm, QCoreApplication::translate("Darkeye", "FANZA 视频 ID："), m_fanzaVideoId);
    addFormRow(hiddenForm, QCoreApplication::translate("Darkeye", "FANZA DVD ID："), m_fanzaDvdId);
    addFormRow(hiddenForm, QCoreApplication::translate("Darkeye", "DUGA ID："), m_dugaId);
    addFormRow(hiddenForm, QCoreApplication::translate("Darkeye", "MGS ID："), m_mgsId);
    hiddenLayout->addLayout(hiddenForm);
    hiddenLayout->addStretch();
    if (japaneseInterface || m_localizedTitleField) {
        m_chineseTitle->hide();
        m_chineseStory->hide();
    }
    if (m_localizedTitleField) {
        m_localizedTitle = new DesignPlainTextEdit(this);
        m_localizedStory = new DesignPlainTextEdit(this);
        m_localizedTitle->setProperty("workControlId", QStringLiteral("WorkLocalizedTitleInput"));
        m_localizedStory->setProperty("workControlId", QStringLiteral("WorkLocalizedStoryInput"));
        connect(m_localizedTitle, &QPlainTextEdit::textChanged, this, trackEditorChange);
        connect(m_localizedStory, &QPlainTextEdit::textChanged, this, trackEditorChange);
    }
    auto *translationTitle = m_localizedTitle ? m_localizedTitle : m_chineseTitle;
    auto *translationStory = m_localizedStory ? m_localizedStory : m_chineseStory;
    const QMargins paneMargins;
    constexpr int fieldSpacing = 4;
    constexpr int captionInset = 4;
    if (!japaneseInterface) {
        QString tabTitle = QCoreApplication::translate("Darkeye", "中文标题与剧情");
        QString titleLabel = QCoreApplication::translate("Darkeye", "中文标题");
        QString storyLabel = QCoreApplication::translate("Darkeye", "中文简介");
        if (m_localizedTitle) {
            tabTitle = traditionalChineseInterface
                ? QCoreApplication::translate("Darkeye", "繁中标题与剧情")
                : QCoreApplication::translate("Darkeye", "韩语标题与剧情");
            titleLabel = QCoreApplication::translate("Darkeye", "标题");
            storyLabel = QCoreApplication::translate("Darkeye", "剧情");
        }
        // Keep the original slot ID so layouts also restore in the new languages.
        auto *translations = container(QStringLiteral("cn_text"), tabTitle);
        translations->setContentsMargins(paneMargins);
        translations->setSpacing(fieldSpacing);
        auto *titleCaption = new QLabel(titleLabel, translations->parentWidget());
        titleCaption->setIndent(captionInset);
        translations->addWidget(titleCaption);
        translations->addWidget(translationTitle, 1);
        auto *storyCaption = new QLabel(storyLabel, translations->parentWidget());
        storyCaption->setIndent(captionInset);
        translations->addWidget(storyCaption);
        translations->addWidget(translationStory, 3);
    }
    auto *jpLayout = container(QStringLiteral("jp_text"), QCoreApplication::translate("Darkeye", "日文标题与剧情"));
    jpLayout->setContentsMargins(paneMargins);
    jpLayout->setSpacing(fieldSpacing);
    auto *japaneseTitleRow = new QWidget(m_slotWidgets.value("jp_text"));
    auto *japaneseTitleLayout = new QHBoxLayout(japaneseTitleRow);
    japaneseTitleLayout->setContentsMargins(captionInset, 0, captionInset, 0);
    japaneseTitleLayout->addWidget(new QLabel(QCoreApplication::translate("Darkeye", "日文标题"), japaneseTitleRow));
    japaneseTitleLayout->addStretch();
    if (!japaneseInterface) {
        auto *translateButton = new IconButton(QStringLiteral("languages"), &m_themes, japaneseTitleRow);
        translateButton->setObjectName(QStringLiteral("WorkTranslateJapaneseTitleButton"));
        translateButton->setToolTip(
            QCoreApplication::translate("Darkeye", "将日文标题翻译成当前界面语言"));
        translateButton->setIconPixelSize(16);
        translateButton->setButtonPixelSize(16);
        japaneseTitleLayout->addWidget(translateButton);
        connect(translateButton, &QPushButton::clicked, this,
                [this, translationTitle] {
                    translateJapanese(*m_japaneseTitle, *translationTitle, QStringLiteral("work_title"));
                });
    }
    jpLayout->addWidget(japaneseTitleRow);
    jpLayout->addWidget(m_japaneseTitle, 1);
    auto *japaneseStoryRow = new QWidget(m_slotWidgets.value("jp_text"));
    auto *japaneseStoryLayout = new QHBoxLayout(japaneseStoryRow);
    japaneseStoryLayout->setContentsMargins(captionInset, 0, captionInset, 0);
    japaneseStoryLayout->addWidget(new QLabel(QCoreApplication::translate("Darkeye", "日文简介"), japaneseStoryRow));
    japaneseStoryLayout->addStretch();
    if (!japaneseInterface) {
        auto *translateButton = new IconButton(QStringLiteral("languages"), &m_themes, japaneseStoryRow);
        translateButton->setObjectName(QStringLiteral("WorkTranslateJapaneseStoryButton"));
        translateButton->setToolTip(
            QCoreApplication::translate("Darkeye", "将日文剧情翻译成当前界面语言"));
        translateButton->setIconPixelSize(16);
        translateButton->setButtonPixelSize(16);
        japaneseStoryLayout->addWidget(translateButton);
        connect(translateButton, &QPushButton::clicked, this,
                [this, translationStory] {
                    translateJapanese(*m_japaneseStory, *translationStory, QStringLiteral("work_story"));
                });
    }
    jpLayout->addWidget(japaneseStoryRow);
    jpLayout->addWidget(m_japaneseStory, 3);
    const QString castTitle = QCoreApplication::translate("Darkeye", "参演%1");
    auto *actressLayout = container(QStringLiteral("actress"),
                                    castTitle.arg(QCoreApplication::translate("Darkeye", "女优")));
    actressLayout->setContentsMargins(paneMargins);
    actressLayout->addWidget(m_actresses);
    auto *actorLayout = container(QStringLiteral("actor"),
                                  castTitle.arg(QCoreApplication::translate("Darkeye", "男优")));
    actorLayout->setContentsMargins(paneMargins);
    actorLayout->addWidget(m_actors);
    auto *tagLayout = container(QStringLiteral("tag"), QCoreApplication::translate("Darkeye", "标签选择器"), false);
    tagLayout->setContentsMargins(0, 0, 0, 0);
    auto *tagScroll = new QScrollArea(tagLayout->parentWidget());
    tagScroll->setWidgetResizable(true);
    tagScroll->setFrameShape(QFrame::NoFrame);
    tagScroll->setStyleSheet(QStringLiteral("QScrollArea { border: none; outline: none; }"));
    tagScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tagScroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    tagScroll->setWidget(m_tags);
    tagLayout->addWidget(tagScroll);
    auto *fanartLayout = container(QStringLiteral("fanart"), QCoreApplication::translate("Darkeye", "剧照"));
    fanartLayout->addWidget(m_fanart);
    auto *crawlerLayout = container(QStringLiteral("crawler"), QCoreApplication::translate("Darkeye", "信息补充区"));
    crawlerLayout->addWidget(m_crawlerFields);
    auto *editorLayout = container(QStringLiteral("editor"), QCoreApplication::translate("Darkeye", "自由记录区"));
    editorLayout->setContentsMargins(paneMargins);
    editorLayout->addWidget(m_notes);
    auto *navigation = createExternalNavigation(this, [this] { return currentSerialNumber(); }, &m_themes);
    navigation->setProperty("addwork_slot", QStringLiteral("nav"));
    navigation->setProperty("addwork_title", QCoreApplication::translate("Darkeye", "外部导航"));
    m_slotWidgets.insert(QStringLiteral("nav"), navigation);

    auto *pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    m_workspace = new myads::WorkspaceWidget(this);
    myads::bindDarkeyeTheme(m_workspace, &m_themes);
    pageLayout->addWidget(m_workspace);
    const auto restoreLayout = [this](const QString &path) {
        return QFileInfo::exists(path) && m_workspace->loadLayout(path,
            [this](const QJsonObject &descriptor) { return createWorkspaceContent(descriptor); });
    };
    const bool restored = restoreLayout(m_workspaceLayoutPath)
        || (japaneseInterface && restoreLayout(sharedLayoutPath));
    if (!restored)
        buildDefaultWorkspace();
    const auto restoreMissingTab = [this, restored](const QString &slot, const QString &neighborSlot) {
        const auto tab = contentConfig(slot);
        if (!restored || m_workspace->findPaneByContentId(tab.contentId))
            return false;
        const QString neighborId = contentConfig(neighborSlot).contentId;
        auto *neighborPane = m_workspace->findPaneByContentId(neighborId);
        auto *target = neighborPane ? neighborPane : m_workspace->rootPane();
        const QString selectedId = target->currentContentId();
        const int index = neighborPane ? target->contentIds().indexOf(neighborId) + 1 : -1;
        target->addContent(tab.contentId, tab.title, tab.widget, tab.icon, tab.closeable, index, tab.closePolicy);
        if (!selectedId.isEmpty())
            target->setCurrentContentId(selectedId);
        return true;
    };
    const bool addedCoverTab = restoreMissingTab(alternateCoverSlot, originalCoverSlot);
    const bool addedHiddenTab = restoreMissingTab(hiddenInformationSlot, QStringLiteral("basic"));
    m_workspaceSaveTimer = new QTimer(this);
    m_workspaceSaveTimer->setSingleShot(true);
    m_workspaceSaveTimer->setInterval(250);
    connect(m_workspaceSaveTimer, &QTimer::timeout, this, &AddWorkTabPage3::saveWorkspaceLayout);
    const auto scheduleWorkspaceSave = [this] { m_workspaceSaveTimer->start(); };
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged, this, scheduleWorkspaceSave);
    connect(m_workspace, &myads::WorkspaceWidget::layoutPreferencesChanged, this, scheduleWorkspaceSave);
    if (addedCoverTab || addedHiddenTab)
        scheduleWorkspaceSave();
    // Python's Maker/Label/Series selectors dispatch their initial reloads to
    // QThreadPool.  Keep the first management frame independent of these
    // reference queries and populate the combos when the worker completes.
    loadInitialReferencesAsync();
    m_currentWork = Work{};
    clearEditor();
    m_serialNumber->setReadOnly(false);
    updateEditorActions();
}

AddWorkTabPage3::~AddWorkTabPage3()
{
    if (m_coverSourceFetch)
        cancelCoverSourceDownload();
    if (m_workspaceSaveTimer && m_workspaceSaveTimer->isActive())
        saveWorkspaceLayout();
}

myads::ContentConfig AddWorkTabPage3::contentConfig(const QString &slot) const
{
    QWidget *widget = m_slotWidgets.value(slot);
    return {
        .contentId = QStringLiteral("addwork_") + slot,
        .widget = widget,
        .title = widget ? widget->property("addwork_title").toString() : slot,
        .closeable = false,
    };
}

std::optional<myads::ContentConfig>
AddWorkTabPage3::createWorkspaceContent(const QJsonObject &descriptor) const
{
    const QString slot = descriptor.value(QStringLiteral("addwork_slot")).toString();
    auto content = contentConfig(slot);
    if (!content.widget)
        return std::nullopt;
    // Older layouts saved the label in whichever language was active when they were written.
    content.contentId = descriptor.value(QStringLiteral("content_id")).toString(content.contentId);
    content.closeable = descriptor.value(QStringLiteral("closeable")).toBool(content.closeable);
    return content;
}

void AddWorkTabPage3::buildDefaultWorkspace()
{
    m_workspace->beginLayoutUpdate();
    auto *root = m_workspace->rootPane();
    auto *basic = m_workspace->split(root, myads::Placement::Right, 72);
    // 给最右列分配剩余 72% 宽度的 39%，约占总宽度的 28%。
    auto *tag = m_workspace->split(basic, myads::Placement::Right, 39);
    auto *fanart = m_workspace->split(basic, myads::Placement::Bottom, 20);
    auto *story = m_workspace->split(basic, myads::Placement::Bottom, 42);
    auto *editor = m_workspace->split(tag, myads::Placement::Bottom, 33);
    auto *actress = m_workspace->split(root, myads::Placement::Bottom, 50);
    m_workspace->endLayoutUpdate();
    m_workspace->fillPane(root, contentConfig(originalCoverSlot));
    m_workspace->fillPane(root, contentConfig(alternateCoverSlot));
    m_workspace->fillPane(root, contentConfig(QStringLiteral("crawler")));
    m_workspace->fillPane(root, contentConfig(QStringLiteral("nav")));
    showCoverTab(originalCoverSlot);
    m_workspace->fillPane(basic, contentConfig(QStringLiteral("basic")));
    m_workspace->fillPane(basic, contentConfig(hiddenInformationSlot));
    basic->setCurrentContentId(contentConfig(QStringLiteral("basic")).contentId);
    m_workspace->fillPane(story, contentConfig(QStringLiteral("jp_text")));
    if (m_slotWidgets.contains(QStringLiteral("cn_text")))
        m_workspace->fillPane(story, contentConfig(QStringLiteral("cn_text")));
    m_workspace->fillPane(actress, contentConfig(QStringLiteral("actor")));
    m_workspace->fillPane(actress, contentConfig(QStringLiteral("actress")));
    m_workspace->fillPane(tag, contentConfig(QStringLiteral("tag")));
    m_workspace->fillPane(fanart, contentConfig(QStringLiteral("fanart")));
    m_workspace->fillPane(editor, contentConfig(QStringLiteral("editor")));
}

void AddWorkTabPage3::saveWorkspaceLayout()
{
    QString error;
    if (!QDir().mkpath(QFileInfo(m_workspaceLayoutPath).absolutePath()))
    {
        qWarning() << "Work editor layout save: cannot create data directory";
        return;
    }
    const bool saved = m_workspace->saveLayout(m_workspaceLayoutPath,
        [](const myads::PaneWidget *pane, const QString &contentId) {
            QWidget *widget = pane->contentWidget(contentId);
            const QString slot = widget ? widget->property("addwork_slot").toString() : QString();
            if (slot.isEmpty()) return QJsonObject{};
            return QJsonObject{{QStringLiteral("addwork_slot"), slot},
                               {QStringLiteral("content_id"), contentId},
                               {QStringLiteral("closeable"), pane->isContentCloseable(contentId)}};
        }, {}, &error);
    if (!saved)
        qWarning() << "Work editor layout save:" << error;
}

void AddWorkTabPage3::checkSerialAvailability()
{
    if (m_loadingEditor)
        return;

    const QString serial = currentSerialNumber();
    m_serialLookupWorkId.reset();
    if (!serial.isEmpty())
    {
        QString errorMessage;
        m_serialLookupWorkId = withShortDatabase(
            m_database.databaseName(), true, &errorMessage,
            [&serial, &errorMessage](QSqlDatabase connection)
            { return WorkRepository(connection).findIdBySerial(serial, &errorMessage); });
    }

    const bool isCurrentWork = m_currentWork.has_value() && m_currentWork->id > 0
        && serial::equal(serial, m_currentWork->serialNumber);
    if (!isCurrentWork && (!m_currentWork || m_currentWork->id <= 0))
    {
        // An unknown serial starts a clean add form while retaining the serial.
        m_currentWork = Work{};
        if (!m_serialLookupWorkId.has_value())
            clearEditorExceptSerial();
    }
    updateEditorActions();
}

void AddWorkTabPage3::openCurrentWorkDetail()
{
    const std::optional<qint64> workId =
        m_currentWork.has_value() && m_currentWork->id > 0
            ? std::optional<qint64>(m_currentWork->id) : m_serialLookupWorkId;
    if (!workId.has_value())
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "请先加载或保存作品"), &m_themes);
        return;
    }
    emit workLinkRequested(*workId);
}

void AddWorkTabPage3::setWorkCreationEnabled(bool enabled)
{
    m_workCreationEnabled = enabled;
    if (isInitialized())
        updateEditorActions();
}

void AddWorkTabPage3::beginCreate()
{
    if (!m_workCreationEnabled)
        return;
    initialize();
    if (!m_associationsLoaded)
        refreshAssociations();
    m_loadingEditor = true;
    m_currentWork = Work{};
    m_workUnavailable = false;
    m_serialLookupWorkId.reset();
    clearEditor();
    m_loadingEditor = false;
    m_serialNumber->setReadOnly(false);
    m_serialNumber->setFocus();
    updateEditorActions();
}

bool AddWorkTabPage3::loadWork(qint64 workId)
{
    initialize();
    if (!m_associationsLoaded)
        refreshAssociations();
    QString errorMessage;
    const std::optional<WorkDetails> details = withShortDatabase(
        m_database.databaseName(), true, &errorMessage,
        [workId, &errorMessage](QSqlDatabase connection)
        { return WorkRepository(connection).findDetailsById(workId, &errorMessage); });
    if (!details.has_value())
    {
        Toast::showError(window(),
                         errorMessage.isEmpty() ? QCoreApplication::translate("Darkeye", "作品不存在") : errorMessage,
                         &m_themes);
        return false;
    }
    m_loadingEditor = true;
    m_currentWork = details->work;
    m_workUnavailable = details->work.deleted;
    m_serialLookupWorkId.reset();
    applyWork(details->work);
    loadCoverSources(details->coverSourceUrls);
    QList<qint64> actressIds;
    for (const WorkPersonReference &person : details->actresses)
        actressIds.append(person.id);
    QList<qint64> actorIds;
    for (const WorkPersonReference &person : details->actors)
        actorIds.append(person.id);
    QList<qint64> tagIds;
    for (const TagOption &tag : details->tags)
        tagIds.append(tag.id);
    m_actresses->setSelectedIds(actressIds);
    m_actors->setSelectedIds(actorIds);
    m_tags->setSelectedIds(tagIds);
    m_loadedActressIds = actressIds;
    m_loadedActorIds = actorIds;
    m_loadedTagIds = tagIds;
    m_loadingEditor = false;
    m_serialNumber->setReadOnly(false);
    updateEditorActions();
    return true;
}

void AddWorkTabPage3::loadWorkAsync(qint64 workId)
{
    initialize();
    cancelCoverSourceDownload();
    refreshCoverSourceRows();
    if (!m_associationsLoaded)
        refreshAssociations();

    const quint64 requestSequence = ++m_loadRequestSequence;
    m_loadingWorkId = workId;
    m_loadingWorkAsync = true;
    updateEditorActions();
    m_actorRedirectsDuringLoad.clear();
    m_actressRedirectsDuringLoad.clear();
    const QString databasePath = m_database.databaseName();
    QPointer<AddWorkTabPage3> target(this);
    QThreadPool::globalInstance()->start(
        [target, databasePath, workId, requestSequence]
        {
            QString errorMessage;
            const std::optional<WorkDetails> details = withShortDatabase(
                databasePath, true, &errorMessage,
                [workId, &errorMessage](QSqlDatabase connection)
                { return WorkRepository(connection).findDetailsById(workId, &errorMessage); });
            if (!target)
                return;
            QMetaObject::invokeMethod(
                target.data(),
                [target, details, errorMessage = std::move(errorMessage), requestSequence]() mutable
                {
                    if (target)
                        target->applyLoadedWork(std::move(details), std::move(errorMessage),
                                                requestSequence);
                },
                Qt::QueuedConnection);
        });
}

void AddWorkTabPage3::applyLoadedWork(std::optional<WorkDetails> details, QString errorMessage,
                                      quint64 requestSequence)
{
    if (requestSequence != m_loadRequestSequence)
        return;
    m_loadingWorkAsync = false;
    const auto actorRedirects = std::exchange(m_actorRedirectsDuringLoad, {});
    const auto actressRedirects = std::exchange(m_actressRedirectsDuringLoad, {});
    if (!details.has_value())
    {
        updateEditorActions();
        Toast::showError(window(),
                         errorMessage.isEmpty() ? QCoreApplication::translate("Darkeye", "作品不存在") : errorMessage,
                         &m_themes);
        return;
    }

    m_loadingEditor = true;
    m_currentWork = details->work;
    m_workUnavailable = details->work.deleted;
    m_serialLookupWorkId.reset();
    applyWork(details->work);
    loadCoverSources(details->coverSourceUrls);
    QList<qint64> actressIds;
    for (const WorkPersonReference &person : details->actresses)
        actressIds.append(person.id);
    QList<qint64> actorIds;
    for (const WorkPersonReference &person : details->actors)
        actorIds.append(person.id);
    for (const auto &[sourceId, targetId] : actorRedirects)
        replacePersonId(actorIds, sourceId, targetId);
    for (const auto &[sourceId, targetId] : actressRedirects)
        replacePersonId(actressIds, sourceId, targetId);
    QList<qint64> tagIds;
    for (const TagOption &tag : details->tags)
        tagIds.append(tag.id);
    m_actresses->setSelectedIds(actressIds);
    m_actors->setSelectedIds(actorIds);
    tagIds = resolveTagSelections(tagIds);
    m_tags->setSelectedIds(tagIds);
    m_loadedActressIds = actressIds;
    m_loadedActorIds = actorIds;
    m_loadedTagIds = tagIds;
    m_loadingEditor = false;
    m_serialNumber->setReadOnly(false);
    updateEditorActions();
}

void AddWorkTabPage3::applyPersonRedirect(PersonKind kind, qint64 sourceId, qint64 targetId)
{
    if (!isInitialized())
        return;
    const bool actress = kind == PersonKind::Actress;
    if (m_loadingWorkAsync)
        (actress ? m_actressRedirectsDuringLoad : m_actorRedirectsDuringLoad).append({sourceId, targetId});
    auto *selector = actress ? m_actresses : m_actors;
    const auto previousSelection = selector->selectedIds();
    auto selected = previousSelection;
    replacePersonId(selected, sourceId, targetId);
    replacePersonId(actress ? m_loadedActressIds : m_loadedActorIds, sourceId, targetId);
    if (selected != previousSelection)
    {
        refreshAssociations();
        selector->setSelectedIds(selected);
    }
    updateEditorActions();
}

void AddWorkTabPage3::applyReferenceRedirect(ReferenceKind kind, qint64 sourceId, qint64 targetId)
{
    if (!isInitialized())
        return;
    if (m_loadingWorkAsync) {
        loadWorkAsync(m_loadingWorkId);
        return;
    }
    ++m_referenceLoadSequence;

    auto *combo = m_maker;
    auto field = &Work::makerId;
    switch (kind) {
    case ReferenceKind::Maker: break;
    case ReferenceKind::Label: combo = m_label; field = &Work::labelId; break;
    case ReferenceKind::Series: combo = m_series; field = &Work::seriesId; break;
    }
    if (m_currentWork && (*m_currentWork).*field == sourceId)
        (*m_currentWork).*field = targetId;
    if (combo->currentData().toLongLong() == sourceId) {
        const QSignalBlocker blocker(combo);
        populateReferenceCombo(combo, kind, targetId);
    }
    markEditorChanged();
}

QList<qint64> AddWorkTabPage3::resolveTagSelections(const QList<qint64> &ids) const
{
    QList<qint64> resolved;
    for (qint64 id : ids)
        if (const auto target = m_references.resolveTagId(id); target && !resolved.contains(*target))
            resolved.append(*target);
    return resolved;
}

void AddWorkTabPage3::refreshWorkState()
{
    if (!m_currentWork || m_currentWork->id <= 0)
        return;
    QString error;
    const auto work = m_repository.findById(m_currentWork->id, &error);
    if (!error.isEmpty())
        return;
    m_workUnavailable = !work || work->deleted;
    if (!m_workUnavailable && !m_alternateCoverDrop->isDirty()
        && m_currentWork->image2Url != work->image2Url)
    {
        m_currentWork->image2Url = work->image2Url;
        m_alternateCoverDrop->setImagePath(work->image2Url);
    }
    updateEditorActions();
}

void AddWorkTabPage3::refreshAssociations()
{
    if (!isInitialized())
    {
        m_associationsLoaded = false;
        return;
    }
    const auto loadPeople = [this](PersonKind kind)
    {
        PersonSearch search;
        search.interfaceLocale = settings::activeInterfaceLocale();
        search.kind = kind;
        // Python's ActressSelector/ActorSelector each issue one unbounded
        // SELECT.  Avoid the extra COUNT round trip that was only being used
        // to derive a LIMIT for the same query.
        search.limit = std::numeric_limits<int>::max();
        QString errorMessage;
        const QList<IdLabelOption> options = withShortDatabase(
            m_database.databaseName(), true, &errorMessage,
            [this, &search, &errorMessage](QSqlDatabase connection)
            {
                PersonRepository repository(connection);
                QList<IdLabelOption> people;
                for (const PersonSummary &person : repository.search(search, &errorMessage))
                {
                    const QString directory = search.kind == PersonKind::Actress
                        ? m_actressPortraitDirectory : m_actorPortraitDirectory;
                    const QString path = person.imagePath.isEmpty() || QFileInfo(person.imagePath).isAbsolute()
                        ? person.imagePath : QDir(directory).filePath(person.imagePath);
                    people.append({person.id, person.name, {}, path, person.alternateNames});
                }
                return people;
            });
        if (!errorMessage.isEmpty())
            Toast::showError(window(), errorMessage, &m_themes);
        return options;
    };
    m_actresses->setOptions(loadPeople(PersonKind::Actress));
    m_actors->setOptions(loadPeople(PersonKind::Actor));
    // The constructor has already populated the tag selector.  Python keeps
    // that initial population when opening an editor, so avoid constructing
    // every tag scene twice on the first visit.  Later refreshes still reload
    // tags after a tag/person change signal.
    if (m_associationsLoaded) {
        const auto selected = resolveTagSelections(m_tags->selectedIds());
        m_loadedTagIds = resolveTagSelections(m_loadedTagIds);
        const QSignalBlocker blocker(m_tags);
        m_tags->reloadTags();
        m_tags->setSelectedIds(selected);
    }
    m_associationsLoaded = true;
    markEditorChanged();
}

bool AddWorkTabPage3::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Wheel
        && (watched == m_runtime || watched == m_maker || watched == m_label || watched == m_series)) {
        event->ignore();
        return true;
    }
    return LazyWidget::eventFilter(watched, event);
}

void AddWorkTabPage3::showEvent(QShowEvent *event)
{
    LazyWidget::showEvent(event);
    refreshCompletions();
    if (!m_associationsLoaded)
        refreshAssociations();
}

void AddWorkTabPage3::refreshCompletions()
{
    if (!isInitialized())
        return;
    m_serialNumber->reloadItems();
    m_director->reloadItems();
}

void AddWorkTabPage3::loadInitialReferencesAsync()
{
    const quint64 requestSequence = ++m_referenceLoadSequence;
    const QString databasePath = m_database.databaseName();
    QPointer<AddWorkTabPage3> target(this);
    QThreadPool::globalInstance()->start(
        [target, databasePath, requestSequence]
        {
            QList<ReferenceRecord> makers;
            QList<ReferenceRecord> labels;
            QList<ReferenceRecord> series;
            QString errorMessage;
            SqliteConnection connection;
            if (!connection.open(databasePath, true, &errorMessage))
            {
                // Keep the empty results and report the connection failure on
                // the GUI thread below.
            }
            else
            {
                ReferenceRepository repository(connection.database());
                makers = repository.list(ReferenceKind::Maker, &errorMessage);
                if (errorMessage.isEmpty())
                    labels = repository.list(ReferenceKind::Label, &errorMessage);
                if (errorMessage.isEmpty())
                    series = repository.list(ReferenceKind::Series, &errorMessage);
            }
            if (target.isNull()) return;
            QMetaObject::invokeMethod(
                target,
                [target, requestSequence, makers = std::move(makers),
                 labels = std::move(labels), series = std::move(series),
                 errorMessage = std::move(errorMessage)]
                {
                    if (target.isNull() || requestSequence != target->m_referenceLoadSequence)
                        return;
                    if (!errorMessage.isEmpty())
                    {
                        Toast::showError(target->window(), errorMessage, &target->m_themes);
                        return;
                    }
                    const auto populate = [](QComboBox *combo,
                                             const QList<ReferenceRecord> &records,
                                             std::optional<qint64> selectedId)
                    {
                        const QSignalBlocker blocker(combo);
                        combo->clear();
                        combo->addItem(QCoreApplication::translate("Darkeye", "未选择"), QVariant());
                        for (const ReferenceRecord &record : records)
                        {
                            const QString name = record.chineseName.trimmed().isEmpty()
                                ? record.japaneseName : record.chineseName;
                            combo->addItem(name, record.id);
                        }
                        const int index = selectedId.has_value()
                            ? combo->findData(*selectedId) : 0;
                        combo->setCurrentIndex(index >= 0 ? index : 0);
                    };
                    const std::optional<Work> current = target->m_currentWork;
                    populate(target->m_maker, makers,
                             current.has_value() ? current->makerId : std::nullopt);
                    populate(target->m_label, labels,
                             current.has_value() ? current->labelId : std::nullopt);
                    populate(target->m_series, series,
                             current.has_value() ? current->seriesId : std::nullopt);
                    target->updateModifiedFieldHighlights();
                },
                Qt::QueuedConnection);
        });
}

void AddWorkTabPage3::refreshReferences(bool preserveSelection)
{
    if (!isInitialized())
        return;
    ++m_referenceLoadSequence;
    const Work saved = m_currentWork.value_or(Work{});
    const auto reload = [this, preserveSelection](QComboBox *combo, ReferenceKind kind,
                                                   std::optional<qint64> savedId) {
        const qint64 selectedId = combo->currentData().toLongLong();
        const std::optional<qint64> currentId = selectedId > 0
            ? std::optional<qint64>(selectedId) : std::nullopt;
        const QSignalBlocker blocker(combo);
        populateReferenceCombo(combo, kind, preserveSelection ? currentId : savedId);
    };
    reload(m_maker, ReferenceKind::Maker, saved.makerId);
    reload(m_label, ReferenceKind::Label, saved.labelId);
    reload(m_series, ReferenceKind::Series, saved.seriesId);
    if (preserveSelection)
        markEditorChanged();
}

QString AddWorkTabPage3::currentSerialNumber() const
{
    return m_serialNumber == nullptr ? QString() : m_serialNumber->text().trimmed().toUpper();
}

void AddWorkTabPage3::translateJapanese(const QPlainTextEdit &source, QPlainTextEdit &destination,
                                       const QString &variant)
{
    // Python resolves translation settings at click time, rather than when
    // this persistent editor is constructed.  Do the same so changes saved
    // in Settings take effect immediately without reopening the editor.
    const quint64 loadSequence = m_loadRequestSequence;
    const QString serial = currentSerialNumber();
    auto *translator = new LlmTranslationService(this);
    connect(translator, &LlmTranslationService::translationFinished, this,
            [this, translator, &destination, loadSequence, serial](quint64, const QString &translation,
                                             const QString &errorMessage)
            {
                translator->deleteLater();
                if (loadSequence != m_loadRequestSequence || serial != currentSerialNumber())
                    return;
                if (!errorMessage.isEmpty() || translation.trimmed().isEmpty())
                {
                    Toast::showWarning(window(),
                                       QCoreApplication::translate("Darkeye", "翻译失败：网络/代理不稳定或触发限流，请稍后重试。"),
                                       &m_themes);
                    return;
                }
                destination.setPlainText(translation);
            });
    static_cast<void>(translator->translate(source.toPlainText(), m_translationTarget, variant));
}

void AddWorkTabPage3::applyWork(const Work &work)
{
    m_pendingCrawledCoverSources.clear();
    m_pendingPriorityCoverSource.clear();
    m_serialNumber->setText(work.serialNumber);
    m_chineseTitle->setPlainText(work.chineseTitle);
    m_japaneseTitle->setPlainText(work.japaneseTitle);
    m_director->setText(work.director);
    m_releaseDate->setText(work.releaseDate);
    m_runtime->setValue(work.runtime.value_or(0));
    m_fanzaVideoId->setText(work.fanzaVideoId);
    m_fanzaDvdId->setText(work.fanzaDvdId);
    m_dugaId->setText(work.dugaId);
    m_mgsId->setText(work.mgsId);
    m_imageUrl = work.imageUrl;
    m_imageDrop->setImagePath(work.imageUrl);
    m_alternateCoverDrop->setImagePath(work.image2Url);
    m_videoUrl = work.videoUrl;
    m_notes->setPlainText(work.notes);
    m_chineseStory->setPlainText(work.chineseStory);
    m_japaneseStory->setPlainText(work.japaneseStory);
    if (m_localizedTitle) {
        m_localizedTitle->setPlainText(work.*m_localizedTitleField);
        m_localizedStory->setPlainText(work.*m_localizedStoryField);
    }
    QList<FanartEntry> fanartEntries;
    QString fanartError;
    if (!FanartStripWidget::parseJson(work.fanartJson, &fanartEntries, &fanartError))
        Toast::showWarning(window(), fanartError, &m_themes);
    FanartStripWidget::sortNumberedEntries(work.serialNumber, fanartEntries);
    m_fanart->setEntries(fanartEntries);
    m_fanartDirty = false;
    refreshReferences();
}

void AddWorkTabPage3::crawlSelectedFields()
{
    const QString serial = currentSerialNumber();
    if (serial.isEmpty())
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "请先输入番号"), &m_themes);
        return;
    }
    m_crawlerScheduler.enqueue({serial}, true, m_crawlerFields->selectedFields(), true);
}

void AddWorkTabPage3::applyCrawledData(const QString &serialNumber, const QJsonObject &payload,
                                       const QSet<QString> &selectedFields, bool withGui)
{
    if (!withGui)
        return;
    if (serialNumber != currentSerialNumber())
    {
        m_crawlerScheduler.complete(serialNumber, false);
        return;
    }
    const auto wants = [&selectedFields](const QString &field)
    {
        return selectedFields.isEmpty() || selectedFields.contains(field);
    };
    const bool includeChineseText = settings::allowsSimplifiedChineseCrawlFields();
    const auto text = [&payload](const QString &key) { return payload.value(key).toString(); };
    m_loadingEditor = true;
    if (wants(QStringLiteral("release_date")))
        m_releaseDate->setText(text(QStringLiteral("release_date")));
    if (wants(QStringLiteral("director")))
        m_director->setText(text(QStringLiteral("director")));
    if (wants(QStringLiteral("runtime")))
        m_runtime->setValue(payload.value(QStringLiteral("runtime")).toInt());
    if (includeChineseText && wants(QStringLiteral("cn_title")))
        m_chineseTitle->setPlainText(text(QStringLiteral("cn_title")));
    if (wants(QStringLiteral("jp_title")))
        m_japaneseTitle->setPlainText(text(QStringLiteral("jp_title")));
    if (includeChineseText && wants(QStringLiteral("cn_story")))
        m_chineseStory->setPlainText(text(QStringLiteral("cn_story")));
    if (wants(QStringLiteral("jp_story")))
        m_japaneseStory->setPlainText(text(QStringLiteral("jp_story")));

    if (selectedFields.contains(QStringLiteral("hidden_info")))
    {
        const auto applyPlatformId = [&text](QLineEdit *input, const QString &key) {
            const QString id = text(key).trimmed();
            if (!id.isEmpty())
                input->setText(id);
        };
        applyPlatformId(m_fanzaVideoId, QStringLiteral("fanza_video_id"));
        applyPlatformId(m_fanzaDvdId, QStringLiteral("fanza_dvd_id"));
        applyPlatformId(m_dugaId, QStringLiteral("duga_id"));
        applyPlatformId(m_mgsId, QStringLiteral("mgs_id"));
    }

    const auto jsonStrings = [&payload](const QString &key)
    {
        QStringList values;
        for (const QJsonValue &value : payload.value(key).toArray())
        {
            const QString text = value.toString().trimmed();
            if (!text.isEmpty() && !values.contains(text))
                values.append(text);
        }
        return values;
    };
    const auto ensureReference = [this, &wants, &text](ReferenceKind kind, const QString &field)
    {
        if (!wants(field))
            return std::optional<qint64>{};
        const QString trimmed = text(field).trimmed();
        if (trimmed.isEmpty())
            return std::optional<qint64>{};
        QString errorMessage;
        std::optional<qint64> id = m_references.findByName(kind, trimmed, &errorMessage);
        if (!id.has_value() && errorMessage.isEmpty()) {
            id = m_references.create(
                {.kind = kind, .chineseName = trimmed, .japaneseName = trimmed}, &errorMessage);
            if (id.has_value())
                emit referencesChanged(kind);
        }
        if (!errorMessage.isEmpty())
            Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "创建关联资料失败：%1").arg(errorMessage),
                               &m_themes);
        return id;
    };
    const auto selectReference = [](QComboBox *combo, std::optional<qint64> id)
    {
        const int index = id.has_value() ? combo->findData(*id) : -1;
        if (index >= 0)
            combo->setCurrentIndex(index);
    };
    const auto makerId = ensureReference(ReferenceKind::Maker, QStringLiteral("maker"));
    const auto labelId = ensureReference(ReferenceKind::Label, QStringLiteral("label"));
    const auto seriesId = ensureReference(ReferenceKind::Series, QStringLiteral("series"));
    refreshReferences();
    selectReference(m_maker, makerId);
    selectReference(m_label, labelId);
    selectReference(m_series, seriesId);

    const auto ensurePeople = [this](PersonKind kind, const QStringList &names,
                                     QList<qint64> &newlyCreated)
    {
        QString errorMessage;
        const QList<qint64> created = withShortDatabase(
            m_database.databaseName(), false, &errorMessage,
            [kind, &names, &errorMessage, &newlyCreated](QSqlDatabase connection)
            {
                PersonRepository repository(connection);
                QList<qint64> result;
                for (const QString &name : names)
                {
                    std::optional<qint64> id = repository.findByName(kind, name, &errorMessage);
                    if (!id.has_value() && errorMessage.isEmpty())
                    {
                        id = repository.create(kind, {}, name, &errorMessage);
                        if (id.has_value())
                            newlyCreated.append(*id);
                    }
                    if (!id.has_value() || !errorMessage.isEmpty())
                        return QList<qint64>{};
                    result.append(*id);
                }
                return result;
            });
        if (!errorMessage.isEmpty())
            Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "创建演员资料失败：%1").arg(errorMessage),
                               &m_themes);
        return created;
    };
    QList<qint64> createdActressIds;
    QList<qint64> createdActorIds;
    const QList<qint64> actressIds = wants(QStringLiteral("actress"))
        ? ensurePeople(
            PersonKind::Actress,
            utils::cleanCrawledPersonNames(payload.value(QStringLiteral("actress_list")).toArray()),
            createdActressIds)
        : QList<qint64>{};
    const QList<qint64> actorIds = wants(QStringLiteral("actor"))
        ? ensurePeople(
            PersonKind::Actor,
            utils::cleanCrawledPersonNames(payload.value(QStringLiteral("actor_list")).toArray()),
            createdActorIds)
        : QList<qint64>{};

    QList<qint64> tagIds;
    bool createdTags = false;
    if (wants(QStringLiteral("tag")))
    {
        QString errorMessage;
        QList<TagRecord> records = m_references.listTags(&errorMessage);
        for (const QString &name : jsonStrings(QStringLiteral("tag_list")))
        {
            auto found = std::find_if(records.cbegin(), records.cend(), [&name](const TagRecord &tag)
            { return tag.name == name || tag.aliases.contains(name); });
            std::optional<qint64> id;
            if (found != records.cend())
                id = found->id;
            else if (errorMessage.isEmpty()) {
                id = m_references.createTag({.name = name}, &errorMessage);
                createdTags |= id.has_value();
            }
            if (id.has_value())
                tagIds.append(*id);
        }
        if (!errorMessage.isEmpty())
            Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "创建标签失败：%1").arg(errorMessage),
                               &m_themes);
    }
    if (!actressIds.isEmpty() || !actorIds.isEmpty() || !tagIds.isEmpty())
        refreshAssociations();
    if (wants(QStringLiteral("actress")))
        m_actresses->setSelectedIds(actressIds);
    if (wants(QStringLiteral("actor")))
        m_actors->setSelectedIds(actorIds);
    if (wants(QStringLiteral("tag")))
        m_tags->setSelectedIds(tagIds);
    if (!createdActressIds.isEmpty()) {
        emit peopleChanged(PersonKind::Actress);
        emit actressesCreated(createdActressIds);
    }
    if (!createdActorIds.isEmpty())
        emit peopleChanged(PersonKind::Actor);
    if (createdTags)
        emit tagsChanged();
    m_loadingEditor = false;
    if (wants(QStringLiteral("fanart")))
        m_fanart->mergeRemoteUrls(jsonStrings(QStringLiteral("fanart_url_list")));
    if (wants(QStringLiteral("cover")))
    {
        QStringList coverUrls = jsonStrings(QStringLiteral("cover_url_list"));
        if (!coverUrls.isEmpty())
        {
            const QString fanzaCoverUrl = serial::fanzaPlCoverUrl(
                payload.value(QStringLiteral("fanza_video_id")).toString());
            storeCrawledCoverSources(serialNumber, coverUrls,
                                     coverUrls.contains(fanzaCoverUrl) ? fanzaCoverUrl : QString{});
            markEditorChanged();
            m_crawlSerial = serialNumber;
            fetchCrawledCover(std::move(coverUrls));
            return;
        }
    }
    markEditorChanged();
    m_crawlerScheduler.complete(serialNumber, true);
    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "采集完成"), &m_themes);
}

void AddWorkTabPage3::storeCrawledCoverSources(const QString &serialNumber, const QStringList &urls,
                                             const QString &priorityUrl)
{
    if (!m_currentWork || m_currentWork->id <= 0 || m_currentWork->serialNumber != serialNumber)
    {
        m_pendingCrawledCoverSources.append(urls);
        m_pendingCrawledCoverSources.removeDuplicates();
        if (!priorityUrl.isEmpty())
            m_pendingPriorityCoverSource = priorityUrl;
        return;
    }

    QString errorMessage;
    const bool stored = withShortDatabase(
        m_database.databaseName(), false, &errorMessage,
        [workId = m_currentWork->id, &serialNumber, &urls, &priorityUrl, &errorMessage](QSqlDatabase connection) {
            return WorkRepository(connection).appendCoverSources(workId, serialNumber, urls, &errorMessage,
                                                                 priorityUrl);
        });
    if (!stored)
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "封面来源写入失败：%1").arg(errorMessage),
                           &m_themes);
        return;
    }

    // Keep existing edits in the source dialog while incorporating the saved URLs.
    for (const QString &url : urls)
    {
        if (m_loadedCoverSourceUrls.contains(url))
            continue;
        m_loadedCoverSourceUrls.append(url);
        if (!m_coverSourceUrls.contains(url))
            m_coverSourceUrls.append(url);
    }
    if (!priorityUrl.isEmpty())
    {
        m_loadedCoverSourceUrls.removeAll(priorityUrl);
        m_loadedCoverSourceUrls.prepend(priorityUrl);
        if (m_coverSourceUrls.removeAll(priorityUrl) > 0)
            m_coverSourceUrls.prepend(priorityUrl);
    }
    refreshCoverSourceRows();
}

void AddWorkTabPage3::fetchCrawledCover(QStringList urls)
{
    const QString cacheRoot = settings::Paths().cacheDirectory();
    const QString crawlDirectory = QDir(cacheRoot).filePath(QStringLiteral("crawler-covers"));
    QDir().mkpath(crawlDirectory);
    const QString destination = QDir(crawlDirectory).filePath(
        QStringLiteral("%1.jpg").arg(m_crawlSerial.toUpper()));
    [[maybe_unused]] const auto requestId = m_crawlerImageFetch->fetchCoverToJpeg(
        std::move(urls), destination, ImageFetchService::coverSelection(m_database, m_crawlSerial));
}

void AddWorkTabPage3::fetchHighQualityCover()
{
    if (m_highQualityCoverFetching)
        return;
    const QString serialNumber = currentSerialNumber().trimmed();
    if (serialNumber.isEmpty())
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "请先填写番号，再更新高清图"), &m_themes);
        return;
    }

    // Same Fanza/DMM PL-cover convention as Python's
    // _on_low_quality_cover_badge_clicked().  Keep the fetch independent of
    // crawler cover downloads so its completion cannot alter crawler state.
    const QString fanzaId = serial::convertFanza(serialNumber.toUpper());
    const QUrl sourceUrl(serial::fanzaPlCoverUrl(fanzaId));
    const QString cacheRoot = settings::Paths().cacheDirectory();
    const QString highQualityDirectory = QDir(cacheRoot).filePath(
        QStringLiteral("high-quality-covers"));
    if (!QDir().mkpath(highQualityDirectory))
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "无法创建高清封面临时目录"), &m_themes);
        return;
    }
    QString safeFileName = serialNumber.toUpper();
    for (const QChar character : QStringLiteral("\\/:*?\"<>|"))
        safeFileName.replace(character, QChar('_'));
    m_highQualityCoverFetching = true;
    const quint64 requestId = m_highQualityCoverFetch->fetchToJpeg(
        sourceUrl, QDir(highQualityDirectory).filePath(safeFileName + QStringLiteral(".jpg")));
    Q_UNUSED(requestId);
}

QDialog *AddWorkTabPage3::createCoverSourcesDialog()
{
    auto *editor = new QDialog(this);
    editor->setObjectName(QStringLiteral("WorkCoverSourcesEditor"));
    editor->setWindowTitle(QCoreApplication::translate("Darkeye", "封面来源"));
    editor->resize(620, 300);
    auto *layout = new QVBoxLayout(editor);
    layout->addWidget(new QLabel(QCoreApplication::translate("Darkeye", "越靠上，优先级越高"), editor));

    auto *scrollContainer = new QWidget(editor);
    auto *content = addPageScrollArea(scrollContainer);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    m_coverSourceRows = new QVBoxLayout;
    contentLayout->addLayout(m_coverSourceRows);
    contentLayout->addStretch();
    layout->addWidget(scrollContainer, 1);

    auto *addRow = new QHBoxLayout;
    m_coverSourceInput = new DesignLineEdit(editor);
    m_coverSourceInput->setProperty("workControlId", QStringLiteral("WorkCoverSourceUrlInput"));
    m_coverSourceInput->setPlaceholderText(QStringLiteral("https://…"));
    m_coverSourceInput->setAccessibleName(QCoreApplication::translate("Darkeye", "封面 URL"));
    auto *add = new DesignButton(QCoreApplication::translate("Darkeye", "添加"), editor);
    add->setAutoDefault(false);
    add->setObjectName(QStringLiteral("WorkCoverSourceAddButton"));
    addRow->addWidget(m_coverSourceInput, 1);
    addRow->addWidget(add);
    layout->addLayout(addRow);

    auto *close = new DesignButton(QCoreApplication::translate("Darkeye", "关闭"), editor);
    close->setAutoDefault(false);
    layout->addWidget(close, 0, Qt::AlignRight);
    connect(close, &QPushButton::clicked, editor, &QDialog::accept);

    const auto addUrl = [this] {
        const QString text = m_coverSourceInput->text().trimmed();
        if (text.isEmpty())
            return;
        const QUrl url(text, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty()
            || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))) {
            Toast::showWarning(m_coverSourcesDialog, QCoreApplication::translate("Darkeye", "请输入有效的 HTTP 或 HTTPS 封面 URL"),
                               &m_themes);
            return;
        }
        m_coverSourceInput->clear();
        if (m_coverSourceUrls.contains(text))
            return;
        m_coverSourceUrls.append(text);
        refreshCoverSourceRows();
        markEditorChanged();
    };
    connect(add, &QPushButton::clicked, this, addUrl);
    connect(m_coverSourceInput, &QLineEdit::returnPressed, this, addUrl);
    return editor;
}

void AddWorkTabPage3::refreshCoverSourceRows()
{
    while (auto *item = m_coverSourceRows->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
    for (qsizetype index = 0; index < m_coverSourceUrls.size(); ++index) {
        const QString url = m_coverSourceUrls.at(index);
        auto *row = new QWidget(m_coverSourceRows->parentWidget());
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *address = new DesignLineEdit(row);
        address->setReadOnly(true);
        address->setText(url);
        address->setToolTip(url);
        address->setAccessibleName(QCoreApplication::translate("Darkeye", "封面 URL"));
        auto *moveUp = new DesignButton(QCoreApplication::translate("Darkeye", "上移"), row);
        moveUp->setObjectName(QStringLiteral("WorkCoverSourceMoveUpButton"));
        moveUp->setAutoDefault(false);
        moveUp->setEnabled(index > 0);
        auto *moveDown = new DesignButton(QCoreApplication::translate("Darkeye", "下移"), row);
        moveDown->setObjectName(QStringLiteral("WorkCoverSourceMoveDownButton"));
        moveDown->setAutoDefault(false);
        moveDown->setEnabled(index + 1 < m_coverSourceUrls.size());
        auto *download = new DesignButton(QCoreApplication::translate("Darkeye", "下载"), row);
        download->setAutoDefault(false);
        download->setObjectName(QStringLiteral("WorkCoverSourceDownloadButton"));
        download->setEnabled(m_coverSourceRequestId == 0);
        auto *remove = new DesignButton(QCoreApplication::translate("Darkeye", "删除"), row);
        remove->setAutoDefault(false);
        remove->setObjectName(QStringLiteral("WorkCoverSourceRemoveButton"));
        layout->addWidget(address, 1);
        layout->addWidget(moveUp);
        layout->addWidget(moveDown);
        layout->addWidget(download);
        layout->addWidget(remove);
        m_coverSourceRows->addWidget(row);
        const auto moveSource = [this, index](qsizetype destination) {
            m_coverSourceUrls.move(index, destination);
            refreshCoverSourceRows();
            markEditorChanged();
        };
        connect(moveUp, &QPushButton::clicked, this, [moveSource, index] { moveSource(index - 1); });
        connect(moveDown, &QPushButton::clicked, this, [moveSource, index] { moveSource(index + 1); });
        connect(download, &QPushButton::clicked, this, [this, url] { downloadCoverSource(url); });
        connect(remove, &QPushButton::clicked, this, [this, url] {
            m_coverSourceUrls.removeAll(url);
            refreshCoverSourceRows();
            markEditorChanged();
        });
    }
}

void AddWorkTabPage3::loadCoverSources(const QStringList &urls)
{
    cancelCoverSourceDownload();
    m_coverSourceUrls = urls;
    m_loadedCoverSourceUrls = m_coverSourceUrls;
    m_coverSourceInput->clear();
    refreshCoverSourceRows();
}

void AddWorkTabPage3::downloadCoverSource(const QString &url)
{
    if (m_coverSourceRequestId || m_workUnavailable || m_loadingWorkAsync)
        return;
    if (!m_coverSourceDownloadDirectory || !m_coverSourceDownloadDirectory->isValid())
        m_coverSourceDownloadDirectory = std::make_unique<QTemporaryDir>();
    if (!m_coverSourceDownloadDirectory->isValid()) {
        Toast::showError(m_coverSourcesDialog, QCoreApplication::translate("Darkeye", "无法创建封面下载临时目录"), &m_themes);
        return;
    }
    m_coverSourceRequestId = m_coverSourceFetch->fetchToJpeg(
        QUrl(url.trimmed()), m_coverSourceDownloadDirectory->filePath(QStringLiteral("cover.jpg")));
    refreshCoverSourceRows();
    Toast::showMessage(m_coverSourcesDialog, QCoreApplication::translate("Darkeye", "正在下载封面…"),
                       Toast::Level::Info, 2500, &m_themes);
}

void AddWorkTabPage3::cancelCoverSourceDownload()
{
    const quint64 requestId = std::exchange(m_coverSourceRequestId, 0);
    if (requestId)
        m_coverSourceFetch->cancel(requestId);
}

void AddWorkTabPage3::openCoverEditor()
{
    if (!m_currentWork || m_currentWork->id <= 0)
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "请先保存作品，再制作封面"), &m_themes);
        return;
    }
    emit coverEditorRequested(m_currentWork->id);
}

QWidget *AddWorkTabPage3::createCoverEditor(qint64 workId, std::function<void()> saved)
{
    QString errorMessage;
    const auto work = m_repository.findById(workId, &errorMessage);
    if (!work || work->deleted)
    {
        if (errorMessage.isEmpty())
            errorMessage = QCoreApplication::translate("Darkeye", "作品不存在或已移入回收站");
        Toast::showError(window(), errorMessage, &m_themes);
        return nullptr;
    }

    const auto readImage = [](const QString &filePath) {
        QImageReader reader(filePath);
        reader.setAutoTransform(true);
        return reader.read();
    };
    using namespace cover_maker;
    SleeveDocument document;
    QString coverPath = utils::preferredCoverPath(m_coverDirectory, {}, m_alternateCoverDrop->imagePath());
    QImage image = coverPath.isEmpty() ? QImage() : readImage(coverPath);
    if (image.isNull())
    {
        coverPath = m_imageDrop->resolvedImagePath();
        if (!coverPath.isEmpty())
            image = readImage(coverPath);
    }
    if (!image.isNull())
        document.composition.imageLayers.append(
            makeImageLayer(image, document.outputSize(), QFileInfo(coverPath).fileName()));
    document.unified = true;
    document.composition.editableImageLayers = true;
    document.composition.showImagePlaceholders = false;
    document.composition.outputSize = document.outputSize();

    auto assetFiles = std::make_shared<QTemporaryDir>();
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("WorkCustomCoverPage"));
    page->setWindowTitle(QCoreApplication::translate("Darkeye", "制作封面 · %1").arg(work->serialNumber));
    auto *layout = new QHBoxLayout(page);
    layout->setContentsMargins(12, 12, 12, 12);
    auto *editor = new SleeveEditor(page, true);
    editor->setDocument(document);
    editor->addAssetStrip(createCoverAssetStrip(*editor, *work, *assetFiles));
    layout->addWidget(editor, 1);
    connect(editor, &SleeveEditor::applyRequested, page,
            [source = QPointer(this), page, workId, saved = std::move(saved), assetFiles](const QImage &rendered) {
        if (!source || !source->m_currentWork || source->m_currentWork->id != workId
            || source->m_workUnavailable || source->m_loadingWorkAsync || source->m_coverUpscaler->busy())
        {
            QMessageBox::warning(page, QCoreApplication::translate("Darkeye", "保存封面失败"),
                QCoreApplication::translate("Darkeye", "当前无法暂存封面，请返回作品编辑页检查状态。"));
            return;
        }
        if (!source->m_alternateCoverDrop->setPendingImage(rendered))
            return;

        source->showCoverTab(alternateCoverSlot);
        Toast::showSuccess(page->window(), QCoreApplication::translate("Darkeye", "自制封面已暂存，请保存作品"),
                           &source->m_themes);
        saved();
    });
    return page;
}

QWidget *AddWorkTabPage3::createCoverAssetStrip(cover_maker::SleeveEditor &editor, const Work &work,
                                               const QTemporaryDir &temporaryFiles)
{
    auto *strip = new QWidget(editor.parentWidget());
    strip->setObjectName(QStringLiteral("WorkCoverAssetStrip"));
    auto *layout = new QVBoxLayout(strip);
    constexpr int inset = 10;
    layout->setContentsMargins(inset, inset, inset, inset);
    layout->setSpacing(8);
    auto *heading = new DesignLabel(QCoreApplication::translate("Darkeye", "素材"), strip);
    heading->setObjectName(QStringLiteral("WorkCoverAssetHeading"));
    layout->addWidget(heading);

    auto *scroll = new QScrollArea(strip);
    scroll->setObjectName(QStringLiteral("WorkCoverAssetScroll"));
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    constexpr int tileWidth = 132;
    strip->setFixedWidth(2 * inset + tileWidth
                         + scroll->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, scroll));
    auto *content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("WorkCoverAssetContent"));
    auto *column = new QVBoxLayout(content);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSizeConstraint(QLayout::SetMinimumSize);
    column->setSpacing(8);
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);

    int assetCount = 0;
    const auto addAsset = [&](const QString &label, const QString &path, const QUrl &remote = {}) {
        auto *button = new DesignButton({}, content);
        button->setObjectName(QStringLiteral("WorkCoverAsset"));
        button->setAccessibleName(label);
        button->setAutoDefault(false);
        button->setFixedSize(tileWidth, 94);
        auto *tile = new QVBoxLayout(button);
        tile->setContentsMargins(6, 5, 6, 5);
        tile->setSpacing(2);
        auto *thumbnail = new AsyncImageLabel(button);
        thumbnail->setObjectName(QStringLiteral("WorkCoverAssetThumbnail"));
        thumbnail->setAttribute(Qt::WA_TransparentForMouseEvents);
        thumbnail->setFixedSize(118, 62);
        thumbnail->setSource(path);
        tile->addWidget(thumbnail, 0, Qt::AlignHCenter);
        auto *caption = new QLabel(label, button);
        caption->setAlignment(Qt::AlignCenter);
        caption->setAttribute(Qt::WA_TransparentForMouseEvents);
        tile->addWidget(caption);
        column->addWidget(button, 0, Qt::AlignLeft);
        const int index = ++assetCount;
        if (!path.isEmpty())
        {
            connect(button, &QPushButton::clicked, &editor, [&editor, path] { editor.addImage(path); });
            return;
        }

        const bool downloadable = remote.isValid() && !remote.host().isEmpty()
            && (remote.scheme() == QStringLiteral("http") || remote.scheme() == QStringLiteral("https"));
        thumbnail->setPlaceholderText(downloadable ? QCoreApplication::translate("Darkeye", "点击下载")
                                                   : QCoreApplication::translate("Darkeye", "文件缺失"));
        button->setEnabled(downloadable && temporaryFiles.isValid());
        if (!button->isEnabled())
            return;

        const auto destination = temporaryFiles.filePath(QStringLiteral("fanart-%1.jpg").arg(index));
        connect(button, &QPushButton::clicked, &editor,
                [&editor, button, thumbnail, remote, destination,
                 endpoint = m_imageFetchEndpoint, themes = &m_themes] {
            if (QFileInfo(destination).isFile())
            {
                editor.addImage(destination);
                return;
            }
            button->setEnabled(false);
            thumbnail->setPlaceholderText(QCoreApplication::translate("Darkeye", "下载中…"));
            auto *fetch = new ImageFetchService(endpoint, button);
            connect(fetch, &ImageFetchService::requestFinished, &editor,
                    [themes, &editor, button, thumbnail, fetch](quint64, bool succeeded,
                            const QString &downloadedPath, const QString &error) {
                fetch->deleteLater();
                button->setEnabled(true);
                if (succeeded)
                {
                    thumbnail->setSource(downloadedPath);
                    editor.addImage(downloadedPath);
                }
                else
                {
                    thumbnail->setPlaceholderText(QCoreApplication::translate("Darkeye", "点击重试"));
                    Toast::showError(editor.window(), error, themes);
                }
            });
            [[maybe_unused]] const auto request = fetch->fetchToJpeg(remote, destination);
        });
    };

    if (!work.imageUrl.trimmed().isEmpty())
        addAsset(QCoreApplication::translate("Darkeye", "原封面"),
                 utils::preferredCoverPath(m_coverDirectory, {}, work.imageUrl));

    int fanartIndex = 0;
    for (const auto &entry : m_fanart->entries())
    {
        QString path = entry.resolvedPath(m_fanartDirectory, m_coverDirectory);
        const QUrl url(entry.url);
        if (path.isEmpty() && url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())
            path = url.toLocalFile();
        addAsset(QCoreApplication::translate("Darkeye", "剧照 %1").arg(++fanartIndex), path, url);
    }

    if (assetCount == 0)
    {
        scroll->hide();
        layout->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "暂无素材"),
                                          QStringLiteral("muted"), strip));
        layout->addStretch();
    }
    else
    {
        column->addStretch();
    }
    return strip;
}

void AddWorkTabPage3::upscaleCover()
{
    if (m_coverUpscaler->busy())
        return;
    if (!m_currentWork || m_currentWork->id <= 0)
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "请先保存作品和原封面"), &m_themes);
        return;
    }
    QString error;
    const auto work = m_repository.findById(m_currentWork->id, &error);
    if (!work || work->deleted || work->imageUrl.trimmed().isEmpty())
    {
        if (error.isEmpty())
            error = QCoreApplication::translate("Darkeye", "请先保存作品和原封面");
        Toast::showWarning(window(), error, &m_themes);
        return;
    }

    QImageReader reader(utils::preferredCoverPath(m_coverDirectory, work->imageUrl, {}));
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.width() > 4096 || size.height() > 4096)
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "原封面超过 4096 像素，无法进行 2 倍超分"), &m_themes);
        return;
    }
    const QImage image = reader.read();
    if (image.isNull())
    {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "无法读取原封面：%1").arg(reader.errorString()), &m_themes);
        return;
    }

    m_upscaleWork = work;
    m_coverUpscaler->startConfigured(image);
    if (m_coverUpscaler->busy())
    {
        Toast::showMessage(window(), QCoreApplication::translate("Darkeye", "正在进行 2 倍超分…"),
                           Toast::Level::Info, 2500, &m_themes);
    }
}

void AddWorkTabPage3::showCoverTab(const QString &slot)
{
    const QString id = contentConfig(slot).contentId;
    if (auto *pane = m_workspace->findPaneByContentId(id))
        pane->setCurrentContentId(id);
}

void AddWorkTabPage3::alternateCoverSaved(qint64 workId, const QString &path)
{
    if (m_currentWork && m_currentWork->id == workId && !m_alternateCoverDrop->isDirty())
    {
        m_currentWork->image2Url = path;
        m_alternateCoverDrop->setImagePath(path);
        if (!path.isEmpty())
            showCoverTab(alternateCoverSlot);
        updateAlternateCoverActions();
    }
    emit workSaved(workId, false);
}

void AddWorkTabPage3::updateAlternateCoverActions()
{
    const bool canEdit = !m_coverUpscaler->busy() && !m_workUnavailable && !m_loadingWorkAsync;
    m_editCoverAction->setEnabled(canEdit);
    m_upscaleCoverAction->setEnabled(canEdit && !m_alternateCoverDrop->isDirty());
    m_alternateCoverDrop->setEnabled(canEdit);
}

void AddWorkTabPage3::cleanUpReplacedAlternateCover(const QString &storedPath)
{
    const QDir covers(m_coverDirectory);
    const QFileInfo target(utils::preferredCoverPath(m_coverDirectory, {}, storedPath));
    if (!target.isFile() || target.isSymLink())
        return;
    const QString path = target.absoluteFilePath();
    const QString relative = covers.relativeFilePath(path);
    const QDir canonicalCovers(QFileInfo(covers.absolutePath()).canonicalFilePath());
    const QString canonicalRelative = canonicalCovers.relativeFilePath(target.canonicalFilePath());
    if (relative.startsWith(QStringLiteral("../")) || QDir::isAbsolutePath(relative)
        || canonicalRelative.startsWith(QStringLiteral("../")) || QDir::isAbsolutePath(canonicalRelative))
        return;

    QString error;
    const auto referenced = withShortDatabase(m_database.databaseName(), true, &error,
        [&error, &storedPath, &path, &relative](QSqlDatabase database) {
            return WorkRepository(database).hasCoverReference(
                {storedPath, path, relative, QUrl::fromLocalFile(path).toString()}, &error);
        });
    if (referenced && !*referenced && !QFile::remove(path))
        error = QCoreApplication::translate("Darkeye", "无法删除封面文件：%1").arg(path);
    if (!error.isEmpty())
        Toast::showWarning(window(), error, &m_themes);
}

Work AddWorkTabPage3::editorWork() const
{
    Work work = m_currentWork.value_or(Work{});
    work.serialNumber = currentSerialNumber();
    work.chineseTitle = m_chineseTitle->toPlainText();
    work.japaneseTitle = m_japaneseTitle->toPlainText();
    work.director = m_director->text();
    work.releaseDate = m_releaseDate->text();
    work.runtime = m_runtime->value() == 0 ? std::nullopt : std::optional<int>(m_runtime->value());
    work.imageUrl = m_imageUrl;
    work.videoUrl = m_videoUrl;
    work.notes = m_notes->toPlainText();
    work.chineseStory = m_chineseStory->toPlainText();
    work.japaneseStory = m_japaneseStory->toPlainText();
    if (m_localizedTitle) {
        work.*m_localizedTitleField = m_localizedTitle->toPlainText();
        work.*m_localizedStoryField = m_localizedStory->toPlainText();
    }
    const auto selectedId = [](const QComboBox *combo) -> std::optional<qint64>
    {
        const qint64 id = combo->currentData().toLongLong();
        return id > 0 ? std::optional<qint64>(id) : std::nullopt;
    };
    work.makerId = selectedId(m_maker);
    work.labelId = selectedId(m_label);
    work.seriesId = selectedId(m_series);
    work.fanzaVideoId = m_fanzaVideoId->text();
    work.fanzaDvdId = m_fanzaDvdId->text();
    work.dugaId = m_dugaId->text();
    work.mgsId = m_mgsId->text();
    return work;
}

void AddWorkTabPage3::save()
{
    Work work = editorWork();
    if (m_workUnavailable || m_loadingWorkAsync)
        return;
    if (work.id <= 0 && !m_workCreationEnabled)
        return;
    if (work.serialNumber.isEmpty())
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "番号不能为空"), &m_themes);
        return;
    }
    if (m_serialLookupWorkId && *m_serialLookupWorkId != work.id) {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "该番号已存在"), &m_themes);
        return;
    }
    QString errorMessage;
    const QString oldFanartJson = work.fanartJson;
    const QString oldAlternateCover = work.image2Url;
    const bool alternateCoverChanged = m_alternateCoverDrop->isDirty();
    QString importedCoverPath;
    QList<FanartEntry> finalizedFanart;
    QStringList createdFanartFiles;
    if (m_fanartDirty)
    {
        if (!m_fanart->finalizedEntries(work.serialNumber, &finalizedFanart, &createdFanartFiles,
                                        &errorMessage))
        {
            Toast::showError(window(), QCoreApplication::translate("Darkeye", "保存失败：%1").arg(errorMessage), &m_themes);
            return;
        }
        FanartStripWidget::sortNumberedEntries(work.serialNumber, finalizedFanart);
        work.fanartJson = FanartStripWidget::toJson(finalizedFanart);
    }
    const auto rollbackFanart = [&]()
    {
        bool succeeded = true;
        for (const QString &createdFile : std::as_const(createdFanartFiles))
            succeeded =
                (!QFileInfo::exists(createdFile) || QFile::remove(createdFile)) && succeeded;
        return succeeded;
    };
    QString coverRelativePath;
    QString coverTargetPath;
    QString coverBackupPath;
    QTemporaryDir backupDirectory;
    bool coverWritten = false;
    bool hadExistingCover = false;
    if (m_imageDrop->isDirty() && !m_imageDrop->imagePath().isEmpty())
    {
        QString coverFileName = work.serialNumber.toUpper();
        for (const QChar character : QStringLiteral("\\/:*?\"<>|"))
            coverFileName.replace(character, QChar('_'));
        if (!coverFileName.endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive))
            coverFileName += QStringLiteral(".jpg");
        coverTargetPath = QDir(m_coverDirectory).filePath(coverFileName);
        hadExistingCover = QFileInfo::exists(coverTargetPath);
        if (hadExistingCover)
        {
            if (!backupDirectory.isValid())
            {
                rollbackFanart();
                Toast::showError(window(), QCoreApplication::translate("Darkeye", "保存失败：无法创建封面备份目录"),
                                 &m_themes);
                return;
            }
            coverBackupPath = backupDirectory.filePath(coverFileName);
            if (!QFile::copy(coverTargetPath, coverBackupPath))
            {
                rollbackFanart();
                Toast::showError(window(), QCoreApplication::translate("Darkeye", "保存失败：无法备份原封面"), &m_themes);
                return;
            }
        }
        if (!m_imageDrop->persistAsJpeg(coverFileName, &coverRelativePath, &errorMessage))
        {
            rollbackFanart();
            Toast::showError(window(), QCoreApplication::translate("Darkeye", "保存失败：%1").arg(errorMessage), &m_themes);
            return;
        }
        work.imageUrl = coverRelativePath;
        coverWritten = true;
    }
    else if (m_imageDrop->isDirty())
    {
        work.imageUrl.clear();
    }

    const auto rollbackFiles = [&]()
    {
        const bool succeeded = rollbackFanart();
        const bool removedImport = importedCoverPath.isEmpty() || QFile::remove(importedCoverPath);
        if (!coverWritten)
            return succeeded && removedImport;
        const bool removed = !QFileInfo::exists(coverTargetPath) || QFile::remove(coverTargetPath);
        const bool restored = !hadExistingCover || QFile::copy(coverBackupPath, coverTargetPath);
        return succeeded && removedImport && removed && restored;
    };
    if (alternateCoverChanged)
    {
        work.image2Url.clear();
        if (!m_alternateCoverDrop->imagePath().isEmpty())
        {
            const QString fileName = QStringLiteral("cover-%1.jpg")
                .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
            if (!m_alternateCoverDrop->persistAsJpeg(fileName, &work.image2Url, &errorMessage))
            {
                if (!rollbackFiles())
                    errorMessage += QCoreApplication::translate("Darkeye", "；图片回滚失败");
                Toast::showError(window(), QCoreApplication::translate("Darkeye", "保存失败：%1").arg(errorMessage), &m_themes);
                return;
            }
            importedCoverPath = QDir(m_coverDirectory).filePath(work.image2Url);
        }
    }
    const bool created = work.id <= 0;
    const std::optional<QStringList> changedCoverSources = m_coverSourceUrls == m_loadedCoverSourceUrls
        ? std::nullopt : std::optional<QStringList>(m_coverSourceUrls);
    QStringList coverSourcesWithPending = m_coverSourceUrls + m_pendingCrawledCoverSources;
    coverSourcesWithPending.removeDuplicates();
    if (!m_pendingPriorityCoverSource.isEmpty())
    {
        coverSourcesWithPending.removeAll(m_pendingPriorityCoverSource);
        coverSourcesWithPending.prepend(m_pendingPriorityCoverSource);
    }
    qint64 workId = work.id;
    if (created)
    {
        const auto inserted = withShortDatabase(
            m_database.databaseName(), false, &errorMessage,
            [&work, this, &errorMessage, &coverSourcesWithPending](QSqlDatabase connection)
            {
                WorkRepository repository(connection);
                const auto id = repository.insertComplete(
                    work, m_actresses->selectedIds(), m_actors->selectedIds(),
                    m_tags->selectedIds(), &errorMessage,
                    coverSourcesWithPending);
                if (id && m_fanartDirty)
                {
                    if (const auto saved = repository.findById(*id))
                        work.fanartJson = saved->fanartJson;
                }
                return id;
            });
        if (!inserted.has_value())
        {
            if (!rollbackFiles())
                errorMessage += QCoreApplication::translate("Darkeye", "；图片回滚失败");
            Toast::showError(window(), QCoreApplication::translate("Darkeye", "添加失败：%1").arg(errorMessage), &m_themes);
            return;
        }
        workId = *inserted;
        work.id = workId;
        m_currentWork = work;
        m_serialNumber->setReadOnly(false);
    }
    else if (!withShortDatabase(
                 m_database.databaseName(), false, &errorMessage,
                 [&work, this, &errorMessage, &changedCoverSources, &oldFanartJson,
                  &oldAlternateCover, alternateCoverChanged](QSqlDatabase connection)
                 {
                     WorkRepository repository(connection);
                     if (!repository.updateComplete(
                             work, m_actresses->selectedIds(), m_actors->selectedIds(),
                             m_tags->selectedIds(), &errorMessage, m_currentWork->serialNumber,
                             m_privateDatabasePath, changedCoverSources,
                             m_fanartDirty ? &oldFanartJson : nullptr, !m_fanartDirty,
                             alternateCoverChanged ? &oldAlternateCover : nullptr,
                             m_pendingCrawledCoverSources, m_pendingPriorityCoverSource))
                         return false;
                     if (const auto saved = repository.findById(work.id))
                     {
                         work.fanartJson = saved->fanartJson;
                         if (!alternateCoverChanged)
                             work.image2Url = saved->image2Url;
                     }
                     return true;
                 }))
    {
        if (!rollbackFiles())
            errorMessage += QCoreApplication::translate("Darkeye", "；图片回滚失败");
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "保存失败：%1").arg(errorMessage), &m_themes);
        return;
    }
    else
    {
        m_currentWork = work;
    }
    m_imageUrl = work.imageUrl;
    m_imageDrop->setImagePath(work.imageUrl);
    m_alternateCoverDrop->setImagePath(work.image2Url);
    if (alternateCoverChanged && !oldAlternateCover.isEmpty())
        cleanUpReplacedAlternateCover(oldAlternateCover);
    if (m_fanartDirty)
    {
        QList<FanartEntry> savedFanart;
        if (FanartStripWidget::parseJson(work.fanartJson, &savedFanart))
            m_fanart->setEntries(savedFanart);
        m_fanartDirty = false;
        QList<FanartEntry> oldEntries;
        if (FanartStripWidget::parseJson(oldFanartJson, &oldEntries))
        {
            QSet<QString> retained;
            for (const FanartEntry &entry : std::as_const(finalizedFanart))
                retained.insert(entry.file);
            QStringList removed;
            for (const FanartEntry &entry : std::as_const(oldEntries))
            {
                if (!entry.file.isEmpty() && !retained.contains(entry.file))
                    removed.append(entry.file);
            }
            if (!removed.isEmpty())
            {
                QString cleanupError;
                const auto files = withShortDatabase(
                    m_database.databaseName(), true, &cleanupError,
                    [&removed, &cleanupError](QSqlDatabase connection) {
                        return WorkRepository(connection).unreferencedFanartFiles(removed, &cleanupError);
                    });
                for (const QString &file : files)
                {
                    const QString path = QDir(m_fanartDirectory).filePath(file);
                    if (QFileInfo::exists(path) && !QFile::remove(path))
                        cleanupError = QCoreApplication::translate("Darkeye", "无法删除剧照：%1").arg(path);
                }
                if (!cleanupError.isEmpty())
                    Toast::showWarning(window(), cleanupError, &m_themes);
            }
        }
    }
    else if (work.fanartJson != oldFanartJson)
    {
        QList<FanartEntry> latest;
        if (FanartStripWidget::parseJson(work.fanartJson, &latest))
        {
            FanartStripWidget::sortNumberedEntries(work.serialNumber, latest);
            m_fanart->setEntries(latest);
        }
    }
    m_loadedActressIds = m_actresses->selectedIds();
    m_loadedActorIds = m_actors->selectedIds();
    m_loadedTagIds = m_tags->selectedIds();
    if (!m_pendingCrawledCoverSources.isEmpty()) {
        m_coverSourceUrls = std::move(coverSourcesWithPending);
        m_pendingCrawledCoverSources.clear();
        m_pendingPriorityCoverSource.clear();
        refreshCoverSourceRows();
    }
    m_loadedCoverSourceUrls = m_coverSourceUrls;
    updateEditorActions();
    refreshCompletions();
    if (created || coverWritten)
        prepareSpineThumbnail(utils::preferredCoverPath(m_coverDirectory, work.imageUrl, {}));
    if (created || alternateCoverChanged)
        prepareSpineThumbnail(utils::preferredCoverPath(m_coverDirectory, work.image2Url, {}));
    emit workSaved(workId, created);
    Toast::showSuccess(window(),
                       created ? QCoreApplication::translate("Darkeye", "作品添加成功") : QCoreApplication::translate("Darkeye", "作品信息已保存"),
                       &m_themes);
}

void AddWorkTabPage3::clearEditor()
{
    m_pendingCrawledCoverSources.clear();
    m_pendingPriorityCoverSource.clear();
    loadCoverSources({});
    for (QLineEdit *edit : QList<QLineEdit *>{m_serialNumber, m_director, m_releaseDate,
                                            m_fanzaVideoId, m_fanzaDvdId, m_dugaId, m_mgsId})
        edit->clear();
    m_imageUrl.clear();
    m_videoUrl.clear();
    m_notes->clear();
    for (QPlainTextEdit *edit : {m_chineseTitle, m_japaneseTitle, m_chineseStory,
                                 m_japaneseStory, m_localizedTitle, m_localizedStory})
        if (edit) edit->clear();
    m_runtime->setValue(0);
    m_maker->setCurrentIndex(0);
    m_label->setCurrentIndex(0);
    m_series->setCurrentIndex(0);
    m_imageDrop->setImagePath({});
    m_alternateCoverDrop->setImagePath({});
    m_fanart->setEntries({});
    m_fanartDirty = false;
    m_actresses->clearSelection();
    m_actors->clearSelection();
    m_tags->clearSelection();
    m_loadedActressIds.clear();
    m_loadedActorIds.clear();
    m_loadedTagIds.clear();
}

void AddWorkTabPage3::clearEditorExceptSerial()
{
    const QString serial = currentSerialNumber();
    m_loadingEditor = true;
    clearEditor();
    {
        const QSignalBlocker blocker(m_serialNumber);
        m_serialNumber->setText(serial);
    }
    m_loadingEditor = false;
}

void AddWorkTabPage3::markEditorChanged()
{
    if (!m_loadingEditor)
        updateEditorActions();
}

void AddWorkTabPage3::updateEditorActions()
{
    updateAlternateCoverActions();
    const auto sameIds = [](QList<qint64> first, QList<qint64> second) {
        std::sort(first.begin(), first.end());
        std::sort(second.begin(), second.end());
        return first == second;
    };
    const bool hasSavedWork = m_currentWork.has_value() && m_currentWork->id > 0;
    const bool hasSerialNumber = !currentSerialNumber().isEmpty();
    const bool hasExistingSerial = m_serialLookupWorkId && (!hasSavedWork || *m_serialLookupWorkId != m_currentWork->id);

    m_detailButton->setEnabled(!m_workUnavailable && (hasSavedWork || hasExistingSerial));
    const bool canEditCoverSources = !m_workUnavailable && !m_loadingWorkAsync
        && (hasSavedWork || m_workCreationEnabled);
    m_coverSourcesAction->setEnabled(canEditCoverSources);
    if (!canEditCoverSources && m_coverSourcesDialog->isVisible())
        m_coverSourcesDialog->reject();
    m_saveButton->setToolTip(m_workUnavailable
        ? QCoreApplication::translate("Darkeye", "作品在回收站中或已被删除") : QString{});

    const Work original = m_currentWork.value_or(Work{});
    const Work editedWork = editorWork();
    const bool changed = editedWork.serialNumber != original.serialNumber
        || !samePlainText(editedWork.chineseTitle, original.chineseTitle)
        || !samePlainText(editedWork.japaneseTitle, original.japaneseTitle)
        || editedWork.director != original.director
        || editedWork.releaseDate != original.releaseDate
        || !sameRuntime(editedWork.runtime, original.runtime)
        || editedWork.imageUrl != original.imageUrl
        || !samePlainText(editedWork.notes, original.notes)
        || !samePlainText(editedWork.chineseStory, original.chineseStory)
        || !samePlainText(editedWork.japaneseStory, original.japaneseStory)
        || (m_localizedTitle
            && (!samePlainText(editedWork.*m_localizedTitleField, original.*m_localizedTitleField)
                || !samePlainText(editedWork.*m_localizedStoryField, original.*m_localizedStoryField)))
        || editedWork.makerId != original.makerId
        || editedWork.labelId != original.labelId
        || editedWork.seriesId != original.seriesId
        || editedWork.fanzaVideoId != original.fanzaVideoId
        || editedWork.fanzaDvdId != original.fanzaDvdId
        || editedWork.dugaId != original.dugaId
        || editedWork.mgsId != original.mgsId
        || !sameIds(m_actresses->selectedIds(), m_loadedActressIds)
        || !sameIds(m_actors->selectedIds(), m_loadedActorIds)
        || !sameIds(m_tags->selectedIds(), m_loadedTagIds)
        || m_coverSourceUrls != m_loadedCoverSourceUrls
        || !m_pendingCrawledCoverSources.isEmpty()
        || m_fanartDirty
        || m_imageDrop->isDirty()
        || m_alternateCoverDrop->isDirty();
    updateModifiedFieldHighlights();
    m_hasUnsavedChanges = changed && (hasSavedWork || m_workCreationEnabled);
    const bool canSave = changed && hasSerialNumber && !hasExistingSerial
        && (hasSavedWork || m_workCreationEnabled) && !m_workUnavailable && !m_loadingWorkAsync;
    if (!hasSavedWork) {
        m_saveButton->setText(canSave ? QCoreApplication::translate("Darkeye", "添加") : QStringLiteral("----"));
        m_saveButton->setVariant(canSave ? QStringLiteral("add") : QStringLiteral("disabled"));
        m_saveButton->setEnabled(canSave);
        return;
    }
    m_saveButton->setText(changed ? QCoreApplication::translate("Darkeye", "修改") : QStringLiteral("----"));
    m_saveButton->setVariant(changed ? QStringLiteral("modify")
                                     : QStringLiteral("disabled"));
    m_saveButton->setEnabled(canSave);
}

void AddWorkTabPage3::updateModifiedFieldHighlights()
{
    const auto setModified = [](QWidget *widget, bool modified) {
        widget->setProperty("addWorkModified", modified);
        if (auto *selector = qobject_cast<PersonTransferSelector *>(widget))
            selector->setModified(modified);
        if (auto *selector = qobject_cast<WorkTagSelector *>(widget))
            selector->setModified(modified);
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
        widget->update();
    };

    if (!m_currentWork.has_value() || m_currentWork->id <= 0)
    {
        for (QWidget *widget : {static_cast<QWidget *>(m_chineseTitle),
                                static_cast<QWidget *>(m_japaneseTitle),
                                static_cast<QWidget *>(m_director),
                                static_cast<QWidget *>(m_releaseDate),
                                static_cast<QWidget *>(m_runtime),
                                static_cast<QWidget *>(m_maker),
                                static_cast<QWidget *>(m_label),
                                static_cast<QWidget *>(m_series),
                                static_cast<QWidget *>(m_fanzaVideoId),
                                static_cast<QWidget *>(m_fanzaDvdId),
                                static_cast<QWidget *>(m_dugaId),
                                static_cast<QWidget *>(m_mgsId),
                                static_cast<QWidget *>(m_notes),
                                static_cast<QWidget *>(m_chineseStory),
                                static_cast<QWidget *>(m_japaneseStory),
                                static_cast<QWidget *>(m_imageDrop),
                                static_cast<QWidget *>(m_alternateCoverDrop),
                                static_cast<QWidget *>(m_actresses),
                                static_cast<QWidget *>(m_actors),
                                static_cast<QWidget *>(m_tags),
                                static_cast<QWidget *>(m_fanart)})
            setModified(widget, false);
        if (m_localizedTitle) {
            setModified(m_localizedTitle, false);
            setModified(m_localizedStory, false);
        }
        return;
    }

    const Work editedWork = editorWork();
    const auto sameIds = [](QList<qint64> first, QList<qint64> second) {
        std::sort(first.begin(), first.end());
        std::sort(second.begin(), second.end());
        return first == second;
    };
    setModified(m_chineseTitle,
                !samePlainText(editedWork.chineseTitle, m_currentWork->chineseTitle));
    setModified(m_japaneseTitle,
                !samePlainText(editedWork.japaneseTitle, m_currentWork->japaneseTitle));
    setModified(m_director, editedWork.director != m_currentWork->director);
    setModified(m_releaseDate, editedWork.releaseDate != m_currentWork->releaseDate);
    setModified(m_runtime, !sameRuntime(editedWork.runtime, m_currentWork->runtime));
    setModified(m_maker, editedWork.makerId != m_currentWork->makerId);
    setModified(m_label, editedWork.labelId != m_currentWork->labelId);
    setModified(m_series, editedWork.seriesId != m_currentWork->seriesId);
    setModified(m_fanzaVideoId, editedWork.fanzaVideoId != m_currentWork->fanzaVideoId);
    setModified(m_fanzaDvdId, editedWork.fanzaDvdId != m_currentWork->fanzaDvdId);
    setModified(m_dugaId, editedWork.dugaId != m_currentWork->dugaId);
    setModified(m_mgsId, editedWork.mgsId != m_currentWork->mgsId);
    setModified(m_notes, !samePlainText(editedWork.notes, m_currentWork->notes));
    setModified(m_chineseStory,
                !samePlainText(editedWork.chineseStory, m_currentWork->chineseStory));
    setModified(m_japaneseStory,
                !samePlainText(editedWork.japaneseStory, m_currentWork->japaneseStory));
    if (m_localizedTitle) {
        setModified(m_localizedTitle,
                    !samePlainText(editedWork.*m_localizedTitleField, (*m_currentWork).*m_localizedTitleField));
        setModified(m_localizedStory,
                    !samePlainText(editedWork.*m_localizedStoryField, (*m_currentWork).*m_localizedStoryField));
    }
    setModified(m_imageDrop, m_imageDrop->isDirty());
    setModified(m_alternateCoverDrop, m_alternateCoverDrop->isDirty());
    setModified(m_actresses, !sameIds(m_actresses->selectedIds(), m_loadedActressIds));
    setModified(m_actors, !sameIds(m_actors->selectedIds(), m_loadedActorIds));
    setModified(m_tags, !sameIds(m_tags->selectedIds(), m_loadedTagIds));
    setModified(m_fanart, m_fanartDirty);
}

void AddWorkTabPage3::populateReferenceCombo(QComboBox *combo, ReferenceKind kind,
                                              std::optional<qint64> selectedId)
{
    QString errorMessage;
    const QList<ReferenceRecord> records = withShortDatabase(
        m_database.databaseName(), true, &errorMessage,
        [kind, &errorMessage](QSqlDatabase connection)
        { return ReferenceRepository(connection).list(kind, &errorMessage); });
    if (!errorMessage.isEmpty())
    {
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    combo->clear();
    combo->addItem(QCoreApplication::translate("Darkeye", "未选择"), QVariant());
    for (const ReferenceRecord &record : records)
    {
        const QString name =
            record.chineseName.trimmed().isEmpty() ? record.japaneseName : record.chineseName;
        combo->addItem(name, record.id);
    }
    combo->setCurrentIndex(selectedId.has_value() ? combo->findData(*selectedId) : 0);
    if (combo->currentIndex() < 0)
        combo->setCurrentIndex(0);
}

} // namespace darkeye

namespace darkeye {
void AddWorkTabPage3::closeEvent(QCloseEvent *event) {
    if (!isInitialized()) { event->accept(); return; }
    updateEditorActions();
    if (m_hasUnsavedChanges) {
        const bool canSave = m_saveButton->isEnabled();
        const auto buttons = !canSave ? QMessageBox::Discard | QMessageBox::Cancel
            : QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel;
        const auto choice = QMessageBox::question(this, QCoreApplication::translate("Darkeye", "未保存的修改"),
            QCoreApplication::translate("Darkeye", "关闭前保存作品资料的修改？"), buttons,
            canSave ? QMessageBox::Save : QMessageBox::Cancel);
        if (choice != QMessageBox::Save && choice != QMessageBox::Discard) { event->ignore(); return; }
        if (choice == QMessageBox::Save) {
            save();
            updateEditorActions();
            if (m_hasUnsavedChanges) { event->ignore(); return; }
        }
    }
    m_upscaleWork.reset();
    m_coverUpscaler->cancel();
    event->accept();
}
}
