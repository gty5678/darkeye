#pragma once

#include "domain/Person.h"
#include "domain/Work.h"

#include <QPoint>
#include "darkeye_ui/base/LazyWidget.h"

class QScrollArea;

namespace darkeye {

class DesignButton;
class OctImage;
class ThemeService;
class TimelineCanvas;

class ActressWorkTimeline final : public LazyWidget
{
    Q_OBJECT

public:
    explicit ActressWorkTimeline(QWidget *parent = nullptr, QString coverDirectory = {},
                                 QString actressImageDirectory = {}, ThemeService *themes = nullptr);

    void setActress(const PersonDetails &actress);
    void setActresses(const QList<PersonDetails> &actresses);
    void setWorks(const QList<PersonWorkSummary> &works);
    void setFilteredWorks(const QList<WorkSummary> &works);
    [[nodiscard]] QList<PersonWorkSummary> works() const;
    [[nodiscard]] int markerCount() const noexcept;
    [[nodiscard]] double pixelsPerDay() const noexcept;
    [[nodiscard]] QPoint markerCenter(qint64 workId) const;
    [[nodiscard]] bool hoverPreviewVisible() const noexcept;

signals:
    void initialized();
    void workRequested(qint64 workId);

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void lazyLoad() override;
    void updateTracks(QList<QList<PersonWorkSummary>> tracks, const QString &emptyMessage);
    void positionThumbnails();
    void fitDefaultWindow();
    void chooseDateRange();

    QWidget *m_axisHead = nullptr;
    QWidget *m_thumbnailViewport = nullptr;
    QString m_coverDirectory;
    QString m_actressImageDirectory;
    ThemeService *m_themes;
    QList<OctImage *> m_actressThumbnails;
    QScrollArea *m_scroll = nullptr;
    TimelineCanvas *m_canvas = nullptr;
    QWidget *m_empty = nullptr;
    DesignButton *m_fitButton = nullptr;
    DesignButton *m_rangeButton = nullptr;
    DesignButton *m_unknownButton = nullptr;
    bool m_initialFitPending = false;
    bool m_initialFitScheduled = false;
};

} // namespace darkeye
