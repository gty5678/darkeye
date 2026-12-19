#include "ui/components/ActressWorkTimeline.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/OctImage.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "ui/components/WorkCard.h"

#include "settings/Settings.h"
#include "motion/Motion.h"

#include <QCoreApplication>
#include <QApplication>
#include <QDate>
#include <QFrame>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPalette>
#include <QPolygonF>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSet>
#include <QShowEvent>
#include <QTimer>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtMath>
#include <algorithm>
#include <functional>

namespace darkeye {
namespace {
constexpr int axisY = 38;
constexpr int rulerHeight = axisY + 1;
constexpr int thumbnailSize = 32;
constexpr int markerSize = 16;
constexpr qreal markerHalfSize = 6.5;
constexpr int laneStride = 20;
constexpr int trackPad = 14;
constexpr int endPad = 30;
constexpr double defaultPpd = 0.25;
constexpr double maxPpd = 300.0;
const QDate timelineStart(2000, 1, 1);
const QDate timelineEnd(2030, 12, 31);

QDate releaseDate(const PersonWorkSummary &work)
{
    return QDate::fromString(work.releaseDate.left(10), Qt::ISODate);
}

QPolygonF markerDiamond(const QPointF &center, qreal halfSize)
{
    return {center + QPointF(0, -halfSize), center + QPointF(halfSize, 0),
            center + QPointF(0, halfSize), center + QPointF(-halfSize, 0)};
}

QColor tagColor(int tagId, const QPalette &palette)
{
    switch (tagId) {
    case 1: return QColor(QStringLiteral("#80B0F8"));
    case 2: return QColor(QStringLiteral("#F88441"));
    case 3: return QColor(QStringLiteral("#FDEB48"));
    default: return palette.color(QPalette::Highlight);
    }
}
}

class TimelineCanvas final : public QWidget
{
public:
    explicit TimelineCanvas(QScrollArea *scroll, QString coverDirectory, ThemeService *themes,
                            QWidget *parent = nullptr)
        : QWidget(parent), m_scroll(scroll), m_coverDirectory(std::move(coverDirectory))
    {
        setObjectName(QStringLiteral("ActressWorkTimelineCanvas"));
        setMouseTracking(true);
        setCursor(Qt::ArrowCursor);
        m_popup = new QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                                       | Qt::NoDropShadowWindowHint | Qt::WindowTransparentForInput);
        m_popup->setAttribute(Qt::WA_ShowWithoutActivating);
        m_popup->setAttribute(Qt::WA_TranslucentBackground);
        m_popup->setStyleSheet(QStringLiteral("QWidget { background: transparent; }"));
        auto *popupLayout = new QVBoxLayout(m_popup);
        popupLayout->setContentsMargins(0, 0, 0, 0);
        popupLayout->setSpacing(0);
        connect(m_scroll->horizontalScrollBar(), &QScrollBar::valueChanged,
                this, [this] { hidePopup(); });
        connect(m_scroll->horizontalScrollBar(), &QScrollBar::sliderPressed,
                this, [this] { stopScrollAnimation(false); });
        connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged,
                this, [this](int offset) {
                    hidePopup();
                    // Repaint the visible canvas to erase the ruler at its old location.
                    update(QRect(QPoint(m_scroll->horizontalScrollBar()->value(), offset),
                                 m_scroll->viewport()->size()));
                });
        applyTheme(themes ? themes->currentTokens() : ThemeService::tokens(ThemeId::Light));
        if (themes) {
            connect(themes, &ThemeService::themeChanged, this, [this, themes] {
                applyTheme(themes->currentTokens());
            });
        }
        connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
                [this](motion::MotionLevel level) {
            if (level != motion::MotionLevel::Full)
                stopScrollAnimation(true);
        });
    }

    ~TimelineCanvas() override { delete m_popup; }

    void setTracks(QList<QList<PersonWorkSummary>> tracks, bool hasThumbnails)
    {
        auto *horizontal = m_scroll->horizontalScrollBar();
        const double leftDay = (horizontal->value() - trackPad) / m_ppd;
        const QDate previousStart = m_dateMin;
        const double previousScale = m_ppd;

        m_tracks = std::move(tracks);
        if (m_tracks.isEmpty()) stopScrollAnimation(false);
        m_firstRelease = {};
        m_lastRelease = {};
        for (const auto &track : m_tracks) {
            for (const auto &work : track) {
                const QDate date = releaseDate(work);
                if (!m_firstRelease.isValid() || date < m_firstRelease) m_firstRelease = date;
                if (!m_lastRelease.isValid() || date > m_lastRelease) m_lastRelease = date;
            }
        }
        m_dateMin = m_firstRelease.isValid() ? qMin(timelineStart, m_firstRelease) : QDate{};
        m_numDays = m_dateMin.isValid() ? m_dateMin.daysTo(qMax(timelineEnd, m_lastRelease)) + 1 : 0;
        m_ppd = qMin(m_ppd, maximumPpd());

        m_firstTrackY = hasThumbnails ? rulerHeight + thumbnailSize / 2 : axisY;
        rebuild();
        if (previousStart.isValid() && m_dateMin.isValid()
            && (previousStart != m_dateMin || previousScale != m_ppd)) {
            horizontal->setValue(qRound(trackPad + (m_dateMin.daysTo(previousStart) + leftDay) * m_ppd));
        }
    }
    QList<PersonWorkSummary> works() const
    {
        QList<PersonWorkSummary> result;
        for (const auto &track : m_tracks) result.append(track);
        return result;
    }
    const QList<int> &axes() const { return m_axes; }
    int markerCount() const { return m_markers.size(); }
    double ppd() const { return m_ppd; }
    void fitWorks()
    {
        if (!m_firstRelease.isValid()) {
            stopScrollAnimation(false);
            return;
        }
        hidePopup();
        stopScrollAnimation(false);
        const int viewportWidth = m_scroll->viewport()->width();
        const double span = m_firstRelease.daysTo(m_lastRelease);
        setPpd(qMax(1.0, viewportWidth - 64.0) / qMax(30.0, span + 1));
        const double centerDay = m_dateMin.daysTo(m_firstRelease) + span / 2;
        animateScrollTo(qRound(trackPad + centerDay * m_ppd - viewportWidth / 2.0));
    }
    QPoint markerCenter(qint64 workId) const
    {
        const auto marker = std::find_if(m_markers.cbegin(), m_markers.cend(),
            [workId](const Marker &item) { return item.work.id == workId; });
        return marker == m_markers.cend() ? QPoint{} : marker->rect.center();
    }
    bool hoverPreviewVisible() const { return m_popup->isVisible(); }
    bool scrollAnimationActive() const { return m_scrollAnimating; }
    int scrollAnimationDurationMs() const { return m_lastScrollDuration; }
    void stopScrollAnimation(bool finishToTarget=false)
    {
        if (m_scrollAnimation && m_scrollAnimation->state() == QAbstractAnimation::Running)
            m_scrollAnimation->stop();
        m_scrollAnimating = false;
        if (finishToTarget && m_scrollTarget >= 0 && m_scroll)
            m_scroll->horizontalScrollBar()->setValue(m_scrollTarget);
    }
    void animateScrollTo(int target)
    {
        auto *bar = m_scroll->horizontalScrollBar();
        m_scrollTarget = qBound(bar->minimum(), target, bar->maximum());
        m_scrollStart = bar->value();
        if (m_scrollAnimation == nullptr) {
            m_scrollAnimation = new QVariantAnimation(this);
            m_scrollAnimation->setStartValue(0.0);
            m_scrollAnimation->setEndValue(1.0);
            m_scrollAnimation->setEasingCurve(QEasingCurve::Linear);
            connect(m_scrollAnimation, &QVariantAnimation::valueChanged, this,
                    [this](const QVariant &value) {
                auto *scrollBar = m_scroll->horizontalScrollBar();
                if (!isVisible()) {
                    m_scrollAnimation->stop();
                    scrollBar->setValue(m_scrollTarget);
                    m_scrollAnimating = false;
                    return;
                }
                const qreal t = std::clamp(value.toReal(), 0.0, 1.0);
                scrollBar->setValue(qRound(m_scrollStart + (m_scrollTarget - m_scrollStart) * t));
            });
            connect(m_scrollAnimation, &QVariantAnimation::finished, this, [this] {
                m_scrollAnimating = false;
                if (m_scroll && m_scrollTarget >= 0)
                    m_scroll->horizontalScrollBar()->setValue(m_scrollTarget);
            });
        }
        const int duration = motion::Motion::feedbackDuration(200);
        m_lastScrollDuration = duration;
        if (m_scrollStart == m_scrollTarget || duration <= 0) {
            if (m_scrollAnimation && m_scrollAnimation->state() == QAbstractAnimation::Running)
                m_scrollAnimation->stop();
            bar->setValue(m_scrollTarget);
            m_scrollAnimating = false;
            return;
        }
        if (m_scrollAnimation->state() == QAbstractAnimation::Running)
            m_scrollAnimation->stop();
        m_scrollAnimation->setDuration(duration);
        m_scrollAnimating = true;
        m_scrollAnimation->start();
    }
    void setPpd(double value)
    {
        const int availableWidth = m_scroll->viewport()->width() - trackPad - endPad;
        const double maximum = maximumPpd();
        const double minimum = qMin(maximum, qMax(1, availableWidth) / double(qMax(1, m_numDays - 1)));
        const double scale = qBound(minimum, value, maximum);
        if (scale == m_ppd) return;
        m_ppd = scale;
        rebuild();
    }
    std::function<void(qint64)> activate;
    std::function<void()> axesChanged;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPainter painter(this);
        const auto &colors = m_colors;
        const QRect exposed = event->rect();
        const int rulerTop = m_scroll->verticalScrollBar()->value();
        const int rulerBottom = rulerTop + axisY;
        painter.fillRect(exposed, colors.color(QPalette::Base));
        painter.setRenderHint(QPainter::Antialiasing);

        if (m_dateMin.isValid() && m_numDays > 0)
            paintRuler(painter, exposed, colors, rulerTop);

        if (rulerTop > 0 || m_firstTrackY > axisY) {
            painter.setPen(colors.color(QPalette::Mid));
            painter.drawLine(exposed.left(), rulerBottom, exposed.right(), rulerBottom);
            painter.setClipRect(QRect(QPoint(0, rulerBottom + 1), rect().bottomRight()));
        }
        painter.setPen(colors.color(QPalette::Mid));
        for (const int y : m_axes)
            painter.drawLine(exposed.left(), y, exposed.right(), y);

        auto guideColor = colors.color(QPalette::Text);
        guideColor.setAlphaF(0.24f);
        painter.setPen(guideColor);
        for (const QLine &stem : m_stems) {
            if (stem.x1() >= exposed.left() && stem.x1() <= exposed.right())
                painter.drawLine(stem);
        }

        for (const Marker &marker : std::as_const(m_markers)) {
            if (!exposed.intersects(marker.rect)) continue;
            const QPointF center = marker.rect.center();
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors.color(QPalette::Base));
            painter.drawConvexPolygon(markerDiamond(center, markerHalfSize));
            painter.setBrush(tagColor(marker.work.highlightTagId, colors));
            painter.drawConvexPolygon(markerDiamond(center, 4.5));
        }
    }

    void wheelEvent(QWheelEvent *event) override
    {
        stopScrollAnimation(false);
        hidePopup();
        const QPoint pixels = event->pixelDelta();
        const QPoint angles = event->angleDelta();
        const QPoint delta = pixels.isNull() ? angles : pixels;
        if (event->modifiers().testFlag(Qt::ControlModifier)) {
            m_scroll->horizontalScrollBar()->setValue(
                m_scroll->horizontalScrollBar()->value() - (delta.y() != 0 ? delta.y() : delta.x()));
            event->accept();
            return;
        }
        if (event->modifiers().testFlag(Qt::ShiftModifier)) {
            m_scroll->verticalScrollBar()->setValue(
                m_scroll->verticalScrollBar()->value() - delta.y());
            event->accept();
            return;
        }
        // macOS also supplies pixel deltas for ordinary mouse wheels.
        const bool scrollGesture = event->phase() != Qt::NoScrollPhase
            || event->pointingDevice()->type() == QInputDevice::DeviceType::TouchPad;
        if (scrollGesture || qAbs(delta.x()) > qAbs(delta.y())) {
            m_scroll->horizontalScrollBar()->setValue(
                m_scroll->horizontalScrollBar()->value() - delta.x());
            if (!pixels.isNull())
                m_scroll->verticalScrollBar()->setValue(
                    m_scroll->verticalScrollBar()->value() - delta.y());
            event->accept();
            return;
        }
        if (angles.y() == 0 || !m_dateMin.isValid()) {
            event->accept();
            return;
        }
        const double canvasX = event->position().x();
        const double viewportX = canvasX - m_scroll->horizontalScrollBar()->value();
        const double anchorDate = m_dateMin.toJulianDay() + (canvasX - trackPad) / m_ppd;
        setPpd(m_ppd * qPow(1.2, angles.y() / 120.0));
        const double newCanvasX = trackPad + (anchorDate - m_dateMin.toJulianDay()) * m_ppd;
        m_scroll->horizontalScrollBar()->setValue(
            qRound(newCanvasX - viewportX));
        event->accept();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_panButton != Qt::NoButton) {
            event->accept();
            return;
        }
        if (event->button() == Qt::MiddleButton
            || (event->button() == Qt::LeftButton && !markerAt(event->position()))) {
            stopScrollAnimation(false);
            m_panButton = event->button();
            m_lastGlobalPosition = event->globalPosition();
            setCursor(Qt::ClosedHandCursor);
            grabMouse();
            hidePopup();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_panButton != Qt::NoButton) {
            const QPointF delta = event->globalPosition() - m_lastGlobalPosition;
            m_lastGlobalPosition = event->globalPosition();
            m_scroll->horizontalScrollBar()->setValue(
                m_scroll->horizontalScrollBar()->value() - qRound(delta.x()));
            m_scroll->verticalScrollBar()->setValue(
                m_scroll->verticalScrollBar()->value() - qRound(delta.y()));
            event->accept();
            return;
        }
        const Marker *marker = markerAt(event->position());
        setCursor(marker ? Qt::PointingHandCursor : Qt::OpenHandCursor);
        if (marker) showPopup(*marker);
        else hidePopup();
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == m_panButton) {
            m_panButton = Qt::NoButton;
            releaseMouse();
            setCursor(Qt::ArrowCursor);
            event->accept();
            return;
        }
        if (m_panButton == Qt::NoButton && event->button() == Qt::LeftButton) {
            if (const Marker *marker = markerAt(event->position())) {
                if (activate) activate(marker->work.id);
                event->accept();
                return;
            }
        }
        QWidget::mouseReleaseEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        hidePopup();
        QWidget::leaveEvent(event);
    }

    void hideEvent(QHideEvent *event) override
    {
        stopScrollAnimation(true);
        hidePopup();
        QWidget::hideEvent(event);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::UngrabMouse) {
            m_panButton = Qt::NoButton;
            setCursor(Qt::ArrowCursor);
        }
        if (event->type() == QEvent::ToolTip) {
            // A delayed tooltip event may refer to a marker the pointer has left.
            event->accept();
            return true;
        }
        return QWidget::event(event);
    }

private:
    struct Marker { QRect rect; PersonWorkSummary work; };

    void applyTheme(const ThemeTokens &tokens)
    {
        m_colors.setColor(QPalette::Base, QColor(tokens.pageBackground));
        m_colors.setColor(QPalette::Mid, QColor(tokens.border));
        m_colors.setColor(QPalette::Text, QColor(tokens.text));
        m_colors.setColor(QPalette::PlaceholderText, QColor(tokens.textPlaceholder));
        m_colors.setColor(QPalette::Highlight, QColor(tokens.primary));
        setProperty("timelineBackground", QColor(tokens.pageBackground));
        setProperty("timelineMarkerColor", QColor(tokens.primary));
        setProperty("timelineGridColor", QColor(tokens.border));
        update();
    }

    void paintRuler(QPainter &painter, const QRect &exposed, const QPalette &colors, int rulerTop) const
    {
        const auto firstDay = qBound(0, qFloor((exposed.left() - trackPad - 65) / m_ppd), m_numDays - 1);
        const auto lastDay = qMin(m_numDays - 1, qCeil((exposed.right() - trackPad + 65) / m_ppd));
        const QDate firstDate = m_dateMin.addDays(firstDay);
        const QDate lastDate = m_dateMin.addDays(lastDay);
        const auto minor = colors.color(QPalette::PlaceholderText);
        const auto major = colors.color(QPalette::Text);
        auto grid = major;
        grid.setAlphaF(0.09f);
        const int rulerBottom = rulerTop + axisY;
        const auto drawTick = [&](const QDate &date, const QString &label, bool emphasized) {
            const int x = qRound(trackPad + m_dateMin.daysTo(date) * m_ppd);
            if (exposed.bottom() > rulerBottom) {
                painter.setPen(grid);
                painter.drawLine(x, rulerBottom, x, exposed.bottom());
            }
            painter.setPen(emphasized ? major : minor);
            painter.drawLine(x, rulerBottom - (emphasized ? 6 : 4), x, rulerBottom);
            const int labelWidth = painter.fontMetrics().horizontalAdvance(label) + 2;
            const int labelX = qBound(0, x - labelWidth / 2, qMax(0, width() - labelWidth));
            painter.drawText(QRect(labelX, rulerTop, labelWidth, axisY - 7), Qt::AlignCenter, label);
        };

        const int dayLabelSpacing = painter.fontMetrics().horizontalAdvance(QStringLiteral("0000-00-00")) + 12;
        if (15 * m_ppd >= dayLabelSpacing) {
            int step = 1;
            for (const int days : {1, 2, 5, 10, 15}) {
                step = days;
                if (days * m_ppd >= dayLabelSpacing) break;
            }
            for (QDate month(firstDate.year(), firstDate.month(), 1); month <= lastDate;
                 month = month.addMonths(1)) {
                for (int day = 1; day <= month.daysInMonth(); day += step) {
                    const QDate date = month.addDays(day - 1);
                    if (date < firstDate || date > lastDate) continue;
                    // Skip the final subdivision when it sits too close to the next month.
                    if (day > 1 && (month.daysInMonth() + 1 - day) * m_ppd < dayLabelSpacing) continue;
                    drawTick(date, date.toString(QStringLiteral("yyyy-MM-dd")), day == 1);
                }
            }
            return;
        }

        const int monthLabelSpacing = painter.fontMetrics().horizontalAdvance(QStringLiteral("0000-00")) + 16;
        int step = 1;
        for (const int months : {1, 2, 3, 6, 12, 24, 60, 120}) {
            step = months;
            if (months * 28.0 * m_ppd >= monthLabelSpacing) break;
        }
        if (step == 120)
            step *= qMax(1, qCeil(monthLabelSpacing / (step * 28.0 * m_ppd)));
        const int monthIndex = (firstDate.year() - timelineStart.year()) * 12 + firstDate.month() - 1;
        const int aligned = monthIndex - ((monthIndex % step + step) % step);
        for (QDate date = timelineStart.addMonths(aligned); date <= lastDate; date = date.addMonths(step)) {
            if (date < firstDate) continue;
            const bool january = date.month() == 1;
            const QString format = step >= 12 ? QStringLiteral("yyyy") : QStringLiteral("yyyy-MM");
            drawTick(date, date.toString(format), january);
        }
    }

    const Marker *markerAt(const QPointF &position) const
    {
        const int rulerTop = m_scroll->verticalScrollBar()->value();
        if ((rulerTop > 0 || m_firstTrackY > axisY) && position.y() < rulerTop + rulerHeight)
            return nullptr;
        const auto marker = std::find_if(m_markers.cbegin(), m_markers.cend(),
            [&position](const Marker &item) {
                const QPointF offset = position - item.rect.center();
                return qAbs(offset.x()) + qAbs(offset.y()) <= markerHalfSize;
            });
        return marker == m_markers.cend() ? nullptr : &*marker;
    }

    void showPopup(const Marker &marker)
    {
        if (m_previewMarker == &marker && m_popup->isVisible()) return;
        hidePopup();
        WorkSummary summary;
        summary.id = marker.work.id;
        summary.serialNumber = marker.work.serialNumber;
        summary.chineseTitle = marker.work.title;
        summary.releaseDate = marker.work.releaseDate;
        summary.imageUrl = marker.work.imageUrl;
        summary.image2Url = marker.work.image2Url;
        summary.highlightTagId = marker.work.highlightTagId;
        summary.standard = marker.work.standard;
        auto *card = new WorkCard(summary, m_coverDirectory, false, m_popup);
        m_popup->layout()->addWidget(card);
        m_previewMarker = &marker;
        m_popup->adjustSize();
        QPoint position = mapToGlobal(QPoint(marker.rect.center().x() - m_popup->width() / 2,
                                             marker.rect.bottom() + 8));
        if (QScreen *screen = QApplication::screenAt(mapToGlobal(marker.rect.center()))) {
            const QRect available = screen->availableGeometry();
            position.setX(qBound(available.left(), position.x(),
                                 available.right() - m_popup->width() + 1));
            if (position.y() + m_popup->height() > available.bottom()) {
                position.setY(mapToGlobal(QPoint(0, marker.rect.top() - m_popup->height() - 8)).y());
            }
        }
        m_popup->move(position);
        m_popup->show();
        m_popup->raise();
    }

    void hidePopup()
    {
        if (!m_popup->isVisible()) return;
        m_popup->hide();
        m_previewMarker = nullptr;
        if (QLayoutItem *item = m_popup->layout()->takeAt(0)) {
            delete item->widget();
            delete item;
        }
    }

    void rebuild()
    {
        hidePopup();
        m_markers.clear();
        m_stems.clear();
        m_axes.clear();
        const int endX = qRound(trackPad + qMax(0, m_numDays - 1) * m_ppd);
        int trackY = m_firstTrackY;
        int bottom = axisY;
        for (const auto &track : m_tracks) {
            m_axes.append(trackY);
            bottom = layoutTrack(track, trackY);
            trackY = qMax(trackY + 44, bottom + 32);
        }
        setMinimumWidth(qMax(200, endX + endPad));
        setMinimumHeight(qMax(96, bottom + 22));
        if (axesChanged) axesChanged();
        update();
    }

    double maximumPpd() const
    {
        return qMin(maxPpd, (QWIDGETSIZE_MAX - trackPad - endPad - 1.0)
                               / qMax(1, m_numDays - 1));
    }

    int layoutTrack(const QList<PersonWorkSummary> &works, int trackY)
    {
        QMap<QDate, QList<const PersonWorkSummary *>> dates;
        for (const auto &work : works)
            dates[releaseDate(work)].append(&work);
        QList<int> laneEnds{-markerSize};
        int bottom = trackY;
        const auto placeGroup = [&](int x, const QList<const PersonWorkSummary *> &group, int lane) {
            int y = trackY;
            for (const auto *work : group) {
                // Near dates can share a rounded x coordinate at low zoom.
                while (lane < laneEnds.size() && x - laneEnds.at(lane) < markerSize)
                    ++lane;
                if (lane >= laneEnds.size()) laneEnds.append(x);
                else laneEnds[lane] = x;
                y = trackY + lane * laneStride;
                m_markers.append({QRect(x - markerSize / 2 + 1, y - markerSize / 2 + 1,
                                        markerSize, markerSize), *work});
                ++lane;
            }
            bottom = qMax(bottom, y);
            if (y > trackY) m_stems.append(QLine(x, trackY, x, y));
        };
        for (auto it = dates.cbegin(); it != dates.cend(); ++it) {
            const int x = qRound(trackPad + m_dateMin.daysTo(it.key()) * m_ppd);
            placeGroup(x, it.value(), it.value().size() == 1 ? 0 : 1);
        }
        return bottom;
    }

    QScrollArea *m_scroll = nullptr;
    QString m_coverDirectory;
    QPalette m_colors;
    QWidget *m_popup = nullptr;
    QList<QList<PersonWorkSummary>> m_tracks;
    int m_firstTrackY = axisY;
    QList<int> m_axes;
    QList<Marker> m_markers;
    QList<QLine> m_stems;
    QDate m_dateMin;
    QDate m_firstRelease;
    QDate m_lastRelease;
    int m_numDays = 0;
    double m_ppd = defaultPpd;
    const Marker *m_previewMarker = nullptr;
    Qt::MouseButton m_panButton = Qt::NoButton;
    QPointF m_lastGlobalPosition;
    QVariantAnimation *m_scrollAnimation = nullptr;
    int m_scrollStart = 0;
    int m_scrollTarget = -1;
    int m_lastScrollDuration = 0;
    bool m_scrollAnimating = false;
};

ActressWorkTimeline::ActressWorkTimeline(QWidget *parent, QString coverDirectory,
                                         QString actressImageDirectory, ThemeService *themes)
    : LazyWidget(parent), m_coverDirectory(std::move(coverDirectory)),
      m_actressImageDirectory(std::move(actressImageDirectory)), m_themes(themes)
{
    setObjectName(QStringLiteral("ActressWorkTimeline"));
    setProperty("myadsUsePageBackground", true);
    setAttribute(Qt::WA_StyledBackground);
    setMinimumHeight(130);
}

void ActressWorkTimeline::lazyLoad()
{
    auto *page = new QVBoxLayout(this);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(0);

    auto *root = new QHBoxLayout;
    root->setSpacing(0);
    page->addLayout(root, 1);

    m_axisHead = new QWidget(this);
    m_axisHead->setFixedWidth(8 + thumbnailSize + 6);
    root->addWidget(m_axisHead);
    auto *thumbnailLayout = new QVBoxLayout(m_axisHead);
    thumbnailLayout->setContentsMargins(0, rulerHeight, 0, 0);
    m_thumbnailViewport = new QWidget(m_axisHead);
    thumbnailLayout->addWidget(m_thumbnailViewport);

    auto *layout = new QVBoxLayout;
    root->addLayout(layout, 1);
    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_canvas = new TimelineCanvas(m_scroll, std::move(m_coverDirectory), m_themes, m_scroll);
    m_canvas->activate = [this](qint64 id) { emit workRequested(id); };
    m_scroll->setWidget(m_canvas);
    m_canvas->axesChanged = [this] { positionThumbnails(); };
    connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged,
            this, &ActressWorkTimeline::positionThumbnails);
    m_empty = new DesignLabel(QCoreApplication::translate("Darkeye", "暂无关联作品"), this);
    static_cast<DesignLabel *>(m_empty)->setTone(QStringLiteral("muted"));
    layout->addWidget(m_empty, 0, Qt::AlignCenter);
    layout->addWidget(m_scroll, 1);
    setWorks({});
}

void ActressWorkTimeline::setActress(const PersonDetails &actress)
{
    setActresses({actress});
}

void ActressWorkTimeline::setActresses(const QList<PersonDetails> &actresses)
{
    initialize();
    QList<QList<PersonWorkSummary>> tracks;
    tracks.reserve(actresses.size());
    const QString locale = settings::activeInterfaceLocale();
    for (qsizetype i = 0; i < actresses.size(); ++i) {
        if (i == m_actressThumbnails.size()) {
            auto *thumbnail = new OctImage({}, m_actressImageDirectory, thumbnailSize, false,
                                           m_thumbnailViewport, true);
            thumbnail->setObjectName(QStringLiteral("TimelineActressThumbnail"));
            m_actressThumbnails.append(thumbnail);
        }
        auto *thumbnail = m_actressThumbnails.at(i);
        const auto &actress = actresses.at(i);
        const auto displayName = actress.names.value(0).displayName(locale);
        thumbnail->setToolTip(displayName);
        thumbnail->setAccessibleName(displayName);
        thumbnail->updateImage(actress.imagePath);
        thumbnail->setImageActive(true);
        thumbnail->show();
        tracks.append(actress.works);
    }
    while (m_actressThumbnails.size() > actresses.size())
        delete m_actressThumbnails.takeLast();
    m_axisHead->setVisible(!actresses.isEmpty());
    updateTracks(std::move(tracks), QCoreApplication::translate("Darkeye", "这部作品暂无关联女优"));
}

void ActressWorkTimeline::setWorks(const QList<PersonWorkSummary> &works)
{
    initialize();
    m_axisHead->hide();
    qDeleteAll(m_actressThumbnails);
    m_actressThumbnails.clear();
    updateTracks({works}, QCoreApplication::translate("Darkeye", "暂无关联作品"));
}

void ActressWorkTimeline::updateTracks(QList<QList<PersonWorkSummary>> tracks, const QString &emptyMessage)
{
    for (auto &track : tracks) {
        track.removeIf([](const PersonWorkSummary &work) {
            return !releaseDate(work).isValid();
        });
    }
    const bool empty = std::all_of(tracks.cbegin(), tracks.cend(), [](const auto &track) {
        return track.isEmpty();
    });
    static_cast<DesignLabel *>(m_empty)->setText(tracks.isEmpty() ? emptyMessage
                                                                : QCoreApplication::translate("Darkeye", "暂无关联作品"));
    m_empty->setVisible(empty);
    m_scroll->setVisible(!empty);
    m_canvas->setTracks(std::move(tracks), !m_actressThumbnails.isEmpty());
    m_fitPending = !empty;
    scheduleFitWorks();
}

void ActressWorkTimeline::positionThumbnails()
{
    const auto &axes = m_canvas->axes();
    const int offset = m_scroll->verticalScrollBar()->value() + rulerHeight;
    for (qsizetype i = 0; i < qMin(axes.size(), m_actressThumbnails.size()); ++i)
        m_actressThumbnails.at(i)->move(8, axes.at(i) - thumbnailSize / 2 - offset);
}

void ActressWorkTimeline::setFilteredWorks(const QList<WorkSummary> &works)
{
    QList<PersonWorkSummary> summaries;
    QSet<qint64> seen;
    summaries.reserve(works.size());
    for (const auto &work : works) {
        if (seen.contains(work.id)) continue;
        seen.insert(work.id);
        summaries.append({work.id, work.serialNumber, work.chineseTitle, work.releaseDate,
                          work.imageUrl, work.highlightTagId, work.standard, work.image2Url});
    }
    setWorks(summaries);
}

QList<PersonWorkSummary> ActressWorkTimeline::works() const { return m_canvas ? m_canvas->works() : QList<PersonWorkSummary>{}; }
int ActressWorkTimeline::markerCount() const noexcept { return m_canvas ? m_canvas->markerCount() : 0; }
double ActressWorkTimeline::pixelsPerDay() const noexcept { return m_canvas ? m_canvas->ppd() : defaultPpd; }
QPoint ActressWorkTimeline::markerCenter(qint64 workId) const
{
    return m_canvas ? m_canvas->markerCenter(workId) : QPoint{};
}
bool ActressWorkTimeline::hoverPreviewVisible() const noexcept
{
    return m_canvas && m_canvas->hoverPreviewVisible();
}
bool ActressWorkTimeline::isProgrammaticScrollAnimating() const noexcept
{
    return m_canvas && m_canvas->scrollAnimationActive();
}
int ActressWorkTimeline::programmaticScrollDurationMs() const noexcept
{
    return m_canvas ? m_canvas->scrollAnimationDurationMs() : 0;
}

void ActressWorkTimeline::showEvent(QShowEvent *event)
{
    const bool firstShow = !isInitialized();
    LazyWidget::showEvent(event);
    if (firstShow) emit initialized();
    scheduleFitWorks();
}

void ActressWorkTimeline::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    scheduleFitWorks();
}

void ActressWorkTimeline::scheduleFitWorks()
{
    if (!m_fitPending || m_fitScheduled || !isVisible()) return;
    m_fitScheduled = true;
    // The workspace layout and QScrollArea geometry settle after show/resize.
    QTimer::singleShot(0, this, [this] {
        m_fitScheduled = false;
        if (!m_fitPending || !isVisible() || m_scroll->viewport()->width() <= 0) return;
        m_fitPending = false;
        m_scroll->verticalScrollBar()->setValue(0);
        m_canvas->fitWorks();
    });
}

} // namespace darkeye
