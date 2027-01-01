#pragma once

#include <QPointer>
#include "CoverSourceDraft.h"

#include "darkeye_ui/base/LazyWidget.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/WorkRepository.h"
#include "ui/layouts/myads/WorkspaceWidget.h"

#include <QJsonObject>
#include <QList>
#include <QUrl>
#include <QHash>
#include <functional>
#include <memory>
#include <optional>

class QAction;
class QComboBox;
class QLabel;
class QImage;
class QLineEdit;
class QPlainTextEdit;
class QShowEvent;
class QSpinBox;
class QTimer;
class QTemporaryDir;
class QVBoxLayout;

namespace darkeye
{

namespace cover_maker { class SleeveEditor; class UpscaleClient; }

class CrawlerFieldSelector;
class CompleterLineEdit;
class FanartStripWidget;
class ImageDropWidget;
class IdCheckList;
class PersonTransferSelector;
class WorkTagSelector;
class ThemeService;
class WikiTextEdit;
class IconButton;
class DesignButton;
class CrawlerScheduler;
class ImageFetchService;

// 对应 Python 的 AddWorkTabPage3.py。它也作为作品页的
// 共用编辑器使用，因此不再额外维护一套添加作品逻辑。
class AddWorkTabPage3 final : public LazyWidget
{
    Q_OBJECT

public:
    explicit AddWorkTabPage3(
        QSqlDatabase database, ThemeService &themes, CrawlerScheduler &crawlerScheduler,
        QString coverDirectory = {},
        QString fanartDirectory = {},
        QUrl imageFetchEndpoint = QUrl(QStringLiteral("http://127.0.0.1:56790/api/v1/image")),
        QWidget *parent = nullptr,
        QString actressPortraitDirectory = {}, QString actorPortraitDirectory = {});
    ~AddWorkTabPage3() override;

    void setWorkCreationEnabled(bool enabled);
    void setPrivateDatabasePath(QString path) { m_privateDatabasePath = std::move(path); }
    void beginCreate();
    // Restored tabs keep their identity without constructing the form until first use.
    void setInitialWork(qint64 workId, const QString &serialNumber);
    void loadInitialWork();
    bool loadWork(qint64 workId);
    /// Mirrors Python's asynchronous editor load used by route-based work editing.
    void loadWorkAsync(qint64 workId);
    void refreshReferences(bool preserveSelection = false);
    void refreshAssociations();
    void applyPersonRedirect(PersonKind kind, qint64 sourceId, qint64 targetId);
    void applyReferenceRedirect(ReferenceKind kind, qint64 sourceId, qint64 targetId);
    void refreshWorkState(bool resourcesChanged = false);
    void refreshCompletions();
    void focusField(const QString &field);
    [[nodiscard]] qint64 workId() const { return m_currentWork ? m_currentWork->id : m_initialWorkId; }
    [[nodiscard]] QString currentSerialNumber() const;
    void applyCrawledData(const QString &serialNumber, const QJsonObject &payload,
                          const QSet<QString> &selectedFields);
    QWidget *createCoverEditor(qint64 workId, std::function<void()> saved);

signals:
    void workSaved(qint64 workId, bool created);
    void coverEditorRequested(qint64 workId);
    void peopleChanged(PersonKind kind);
    void tagsChanged();
    void referencesChanged(ReferenceKind kind);
    /// Emitted only for actresses created while applying a GUI crawl result.
    /// The application shell uses this to queue Minnano enrichment.
    void actressesCreated(const QList<qint64> &actressIds);
    void workLinkRequested(qint64 workId);
    void actressLinkRequested(qint64 actressId);
    void personDetailRequested(PersonKind kind, qint64 personId);
    void personEditRequested(PersonKind kind, qint64 personId);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void lazyLoad() override;
    void resetWorkLoad();
    void applyRelations(const WorkRelations &relations);
    using PersonRedirects = QList<QPair<qint64, qint64>>;
    void populateEditor(const WorkDetails &details, const PersonRedirects &actorRedirects,
                        const PersonRedirects &actressRedirects);
    void applyLoadedWork(std::optional<WorkDetails> details, QString errorMessage,
                         quint64 requestSequence);
    void applyWork(const Work &work);
    void applyFanart(const Work &work);
    [[nodiscard]] Work editorWork() const;
    void save();
    void clearEditor();
    void populateReferenceCombo(QComboBox *combo, ReferenceKind kind,
                                std::optional<qint64> selectedId = std::nullopt);
    void loadInitialReferencesAsync();
    void buildDefaultWorkspace();
    void saveWorkspaceLayout();
    void openCurrentWorkDetail();
    void checkSerialAvailability();
    [[nodiscard]] QList<qint64> resolveTagSelections(const QList<qint64> &ids) const;
    void updateEditorActions();
    void updateModifiedFieldHighlights();
    void markEditorChanged();
    void crawlSelectedFields();
    void translateJapanese(const QPlainTextEdit &source, QPlainTextEdit &destination,
                           const QString &variant);
    void storeCrawledCoverSources(const QString &serialNumber, const QStringList &urls,
                                  const QString &priorityUrl);
    void fetchCrawledCover(QStringList urls);
    void fetchHighQualityCover();
    QWidget *createCoverSourcesEditor();
    void refreshCoverSourceRows();
    void loadCoverSources(const QStringList &urls);
    void downloadCoverSource(const QString &url);
    void cancelCoverSourceDownload();
    void openCoverEditor();
    QWidget *createCoverAssetStrip(cover_maker::SleeveEditor &editor, const Work &work,
                                   const QTemporaryDir &temporaryFiles);
    void upscaleCover();
    void updateAlternateCoverActions();
    void showCoverTab(const QString &slot);
    void alternateCoverSaved(qint64 workId, const QString &path);
    [[nodiscard]] myads::ContentConfig contentConfig(const QString &slot) const;
    [[nodiscard]] std::optional<myads::ContentConfig>
    createWorkspaceContent(const QJsonObject &descriptor) const;

    QSqlDatabase m_database;
    WorkRepository m_repository;
    ReferenceRepository m_references;
    PersonRepository m_people;
    ThemeService &m_themes;
    QString m_actressPortraitDirectory;
    QString m_actorPortraitDirectory;
    QString m_coverDirectory;
    QString m_fanartDirectory;
    QString m_privateDatabasePath;
    QUrl m_imageFetchEndpoint;
    QPointer<CrawlerScheduler> m_crawlerScheduler;
    ImageFetchService *m_crawlerImageFetch = nullptr;
    ImageFetchService *m_highQualityCoverFetch = nullptr;
    ImageFetchService *m_coverSourceFetch = nullptr;
    std::unique_ptr<QTemporaryDir> m_coverSourceDownloadDirectory;
    quint64 m_coverSourceRequestId = 0;
    QString m_crawlSerial;
    quint64 m_highQualityCoverRequestId = 0;
    QString m_workspaceLayoutPath;
    QTimer *m_workspaceSaveTimer = nullptr;
    cover_maker::UpscaleClient *m_coverUpscaler = nullptr;
    std::optional<Work> m_upscaleWork;
    std::optional<Work> m_currentWork;
    qint64 m_initialWorkId = 0;
    QString m_initialSerialNumber;
    bool m_workCreationEnabled = true;
    bool m_associationsLoaded = false;
    bool m_fanartDirty = false;
    bool m_loadingEditor = false;
    bool m_loadingWorkAsync = false;
    bool m_workUnavailable = false;
    bool m_hasUnsavedChanges = false;
    qint64 m_loadingWorkId = 0;
    bool m_normalizingSerial = false;
    quint64 m_loadRequestSequence = 0;
    quint64 m_referenceLoadSequence = 0;
    QList<qint64> m_loadedActressIds;
    QList<qint64> m_loadedActorIds;
    PersonRedirects m_actorRedirectsDuringLoad;
    PersonRedirects m_actressRedirectsDuringLoad;
    QList<qint64> m_loadedTagIds;
    std::optional<qint64> m_serialLookupWorkId;
    ImageDropWidget *m_imageDrop = nullptr;
    ImageDropWidget *m_alternateCoverDrop = nullptr;
    QAction *m_editCoverAction = nullptr;
    QAction *m_upscaleCoverAction = nullptr;
    QAction *m_coverSourcesAction = nullptr;
    QWidget *m_coverSourcesEditor = nullptr;
    QLabel *m_coverSourcesTitle = nullptr;
    QLineEdit *m_coverSourceInput = nullptr;
    QVBoxLayout *m_coverSourceRows = nullptr;
    CoverSourceDraft m_sources;
    CompleterLineEdit *m_serialNumber = nullptr;
    QPlainTextEdit *m_chineseTitle = nullptr;
    QPlainTextEdit *m_localizedTitle = nullptr;
    QPlainTextEdit *m_localizedStory = nullptr;
    QString Work::*m_localizedTitleField = nullptr;
    QString Work::*m_localizedStoryField = nullptr;
    QString m_translationTarget = QStringLiteral("zh-CN");
    QPlainTextEdit *m_japaneseTitle = nullptr;
    CompleterLineEdit *m_director = nullptr;
    QLineEdit *m_releaseDate = nullptr;
    QSpinBox *m_runtime = nullptr;
    QString m_imageUrl;
    QString m_videoUrl;
    QComboBox *m_maker = nullptr;
    QComboBox *m_label = nullptr;
    QComboBox *m_series = nullptr;
    QLineEdit *m_fanzaVideoId = nullptr;
    QLineEdit *m_fanzaDvdId = nullptr;
    QLineEdit *m_dugaId = nullptr;
    QLineEdit *m_mgsId = nullptr;
    WikiTextEdit *m_notes = nullptr;
    QPlainTextEdit *m_chineseStory = nullptr;
    QPlainTextEdit *m_japaneseStory = nullptr;
    PersonTransferSelector *m_actresses = nullptr;
    PersonTransferSelector *m_actors = nullptr;
    WorkTagSelector *m_tags = nullptr;
    FanartStripWidget *m_fanart = nullptr;
    CrawlerFieldSelector *m_crawlerFields = nullptr;
    DesignButton *m_saveButton = nullptr;
    IconButton *m_detailButton = nullptr;
    myads::WorkspaceWidget *m_workspace = nullptr;
    QHash<QString, QWidget *> m_slotWidgets;
};

} // namespace darkeye
