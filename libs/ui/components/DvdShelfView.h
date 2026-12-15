#pragma once

#include "domain/Work.h"

#include <QSet>
#include <QSqlDatabase>
#include <QVariantList>
#include <QWidget>

class QResizeEvent;
class QLabel;
class QMenu;
class QAction;
class QTimer;
class QScrollArea;
class QSlider;
class QToolButton;

namespace darkeye
{

struct FanartEntry;
class FanartStripWidget;
class ThemeService;
namespace dvd_scene { class DvdSceneWidget; struct DvdItemViewModel; }
class DvdShelfView final : public QWidget
{
    Q_OBJECT

public:
    explicit DvdShelfView(QSqlDatabase database, QSqlDatabase privateDatabase,
                          const QString &coverDirectory,
                          const QString &fanartDirectory, QWidget *parent = nullptr);
    void bindTheme(ThemeService &themes);
    void scrollByStep(int direction);
    void setWorks(const QList<WorkSummary> &works, bool preserveView = false);
    bool openWork(qint64 workId, bool expand = true);
    void refreshCurrentFavorite();
    [[nodiscard]] qint64 currentWorkId() const;
    [[nodiscard]] qint64 focusedWorkId() const { return m_focusedWorkId; }
    [[nodiscard]] qint64 graphWorkId() const;
    [[nodiscard]] bool isReturningToShelf() const;
    [[nodiscard]] qint64 expandedWorkId() const;
    [[nodiscard]] QSet<qint64> displayedWorkIds() const;
    [[nodiscard]] const QList<WorkSummary> &displayedWorks() const { return m_works; }

    Q_PROPERTY(qreal shelfOffset READ shelfOffset NOTIFY shelfOffsetChanged)
    Q_PROPERTY(qreal shelfTargetOffset READ shelfTargetOffset NOTIFY shelfTargetOffsetChanged)
    Q_PROPERTY(QString expandedWorkTitle READ expandedWorkTitle NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QString expandedWorkStory READ expandedWorkStory NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QString expandedWorkCode READ expandedWorkCode NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QString expandedWorkReleaseDate READ expandedWorkReleaseDate NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QVariantList expandedWorkActresses READ expandedWorkActresses NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QVariantList expandedWorkActors READ expandedWorkActors NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QVariantList expandedWorkTags READ expandedWorkTags NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QString expandedWorkDirector READ expandedWorkDirector NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QString expandedWorkStudio READ expandedWorkStudio NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QString expandedWorkLabel READ expandedWorkLabel NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(QString expandedWorkSeries READ expandedWorkSeries NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(qint64 expandedWorkMakerId READ expandedWorkMakerId NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(qint64 expandedWorkLabelId READ expandedWorkLabelId NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(qint64 expandedWorkSeriesId READ expandedWorkSeriesId NOTIFY expandedWorkMetaChanged)
    Q_PROPERTY(bool expandedWorkFavorited READ expandedWorkFavorited NOTIFY expandedWorkFavoritedChanged)
    Q_PROPERTY(bool expandedWorkHasLocalVideo READ expandedWorkHasLocalVideo NOTIFY expandedWorkMetaChanged)

    [[nodiscard]] qreal shelfOffset() const { return m_shelfOffset; }
    [[nodiscard]] qreal shelfTargetOffset() const { return m_shelfTargetOffset; }
    [[nodiscard]] QString expandedWorkTitle() const { return m_title; }
    [[nodiscard]] QString expandedWorkStory() const { return m_story; }
    [[nodiscard]] QString expandedWorkCode() const { return m_code; }
    [[nodiscard]] QString expandedWorkReleaseDate() const { return m_releaseDate; }
    [[nodiscard]] QVariantList expandedWorkActresses() const { return m_actresses; }
    [[nodiscard]] QVariantList expandedWorkActors() const { return m_actors; }
    [[nodiscard]] QVariantList expandedWorkTags() const { return m_tags; }
    [[nodiscard]] QString expandedWorkDirector() const { return m_director; }
    [[nodiscard]] QString expandedWorkStudio() const { return m_studio; }
    [[nodiscard]] QString expandedWorkLabel() const { return m_label; }
    [[nodiscard]] QString expandedWorkSeries() const { return m_series; }
    [[nodiscard]] qint64 expandedWorkMakerId() const { return m_makerId; }
    [[nodiscard]] qint64 expandedWorkLabelId() const { return m_labelId; }
    [[nodiscard]] qint64 expandedWorkSeriesId() const { return m_seriesId; }
    [[nodiscard]] bool expandedWorkFavorited() const { return m_favorited; }
    [[nodiscard]] bool expandedWorkHasLocalVideo() const { return m_hasLocalVideo; }

    Q_INVOKABLE void setShelfOffset(qreal shelfOffset);
    Q_INVOKABLE void on_cd_clicked(int virtualIndex);
    Q_INVOKABLE void refresh_expanded_work_meta(int virtualIndex);
    Q_INVOKABLE void refresh_expanded_favorite_state(int virtualIndex);
    Q_INVOKABLE void on_heart_clicked(int virtualIndex);
    Q_INVOKABLE void on_edit_clicked(int virtualIndex);
    Q_INVOKABLE void on_delete_clicked(int virtualIndex);
    Q_INVOKABLE void copy_to_clipboard(const QString &text) const;
    Q_INVOKABLE void on_actress_clicked(qint64 actressId);
    Q_INVOKABLE void on_actor_clicked(qint64 actorId);
    Q_INVOKABLE void on_tag_clicked(qint64 tagId);
    Q_INVOKABLE void on_director_clicked();
    Q_INVOKABLE void on_studio_clicked();
    Q_INVOKABLE void on_label_clicked();
    Q_INVOKABLE void on_series_clicked();
    Q_INVOKABLE void set_fanart_strip_layout(qreal left, qreal top, qreal width);

signals:
    void currentWorkChanged();
    void focusedWorkChanged();
    void graphContextChanged();
    void expandedWorkChanged();
    void editRequested(qint64 workId);
    void workDeleted(qint64 workId);
    void favoriteChanged(qint64 workId, bool favorite);
    void actressRequested(qint64 actressId);
    void actorRequested(qint64 actorId);
    void tagRequested(qint64 tagId);
    void directorRequested(const QString &director);
    void makerRequested(qint64 makerId);
    void labelRequested(qint64 labelId);
    void seriesRequested(qint64 seriesId);
    void shelfOffsetChanged();
    void shelfTargetOffsetChanged();
    void expandedWorkMetaChanged();
    void expandedWorkFavoritedChanged();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void showContextMenu(const QPoint &position);
    void updateInitialShelfOffset();
    [[nodiscard]] qreal initialShelfOffset() const;
    void updateSelection();
    void updateActions();
    void updateCoverInfo(int width, int maxHeight);
    QWidget *createCoverContent(int textWidth);
    void layoutOverlays();
    void positionOverview();
    void layoutWorkNavigation(const QPoint &offset);
    void recordOpenedWork();
    void updateWorkNavigation();
    [[nodiscard]] std::optional<qsizetype> nextHistoryIndex(qsizetype from, int step) const;
    void navigateWorkHistory(int step);
    void clearTemporaryWorks();
    int ensureHistoryWork(qint64 workId);
    [[nodiscard]] std::optional<WorkSummary> findShelfWork(qint64 workId) const;
    bool focusWork(int index, bool restoreShelfOffsetOnClose, bool expand = true);
    [[nodiscard]] dvd_scene::DvdItemViewModel sceneItem(const WorkSummary &work, int index) const;
    [[nodiscard]] const WorkSummary *workAt(int index) const;
    [[nodiscard]] int selectedIndex() const;
    [[nodiscard]] qint64 workIdAt(int virtualIndex) const;
    void clearExpandedMeta();
    void clearFanartOverlay();
    void hideOverlays();
    void updateFanartGeometry(qreal left, qreal top, qreal width);
    bool persistFanartPreview(qint64 workId, const QString &serial,
                              const FanartEntry &previous, const FanartEntry &updated,
                              QString *error);

    QSqlDatabase m_database;
    QSqlDatabase m_privateDatabase;
    QString m_coverDirectory;
    QString m_fanartDirectory;
    QList<WorkSummary> m_works;
    QList<WorkSummary> m_temporaryWorks;
    QList<qint64> m_workHistory;
    qsizetype m_historyIndex = -1;
    std::optional<qsizetype> m_pendingHistoryIndex;
    qint64 m_focusedWorkId = 0;
    bool m_wasReturningToShelf = false;
    std::optional<qreal> m_returnShelfOffset;
    qreal m_shelfOffset = 0.0;
    qreal m_shelfTargetOffset = 0.0;
    bool m_useInitialShelfOffset = true;
    bool m_settingWorks = false;
    QString m_pendingOpen;
    dvd_scene::DvdSceneWidget *m_scene = nullptr;
    QSlider *m_overview = nullptr;
    QMenu *m_contextMenu = nullptr;
    QAction *m_favoriteAction = nullptr;
    QAction *m_openAction = nullptr;
    QAction *m_playAction = nullptr;
    QPointF m_rightPress;
    bool m_rightDragged = false;
    QLabel *m_sceneError = nullptr;
    QScrollArea *m_coverInfo = nullptr;
    QWidget *m_coverActions = nullptr;
    QToolButton *m_coverFavorite = nullptr;
    QToolButton *m_previousWork = nullptr;
    QToolButton *m_nextWork = nullptr;
    QByteArray m_coverInfoSignature;
    QSize m_fullWidthCoverSize;
    QString m_title, m_story, m_code, m_releaseDate, m_director, m_studio, m_label, m_series;
    QVariantList m_actresses, m_actors, m_tags;
    qint64 m_makerId = -1, m_labelId = -1, m_seriesId = -1;
    bool m_favorited = false;
    bool m_hasLocalVideo = false;
    FanartStripWidget *m_fanartStrip = nullptr;
    QWidget *m_fanartContainer = nullptr;
    qreal m_fanartLeft = -1;
    qreal m_fanartTop = -1;
    qreal m_fanartWidth = 0;
};

} // namespace darkeye
