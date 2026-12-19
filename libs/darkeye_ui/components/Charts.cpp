#include "darkeye_ui/components/Charts.h"

#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "motion/Motion.h"

#include <QEvent>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QLocale>
#include <QPainter>
#include <QVariantAnimation>
#include <QtNumeric>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace darkeye {
namespace {

ThemeTokens tokensFor(ThemeService *themes)
{
    return ThemeService::tokens(themes == nullptr ? ThemeId::Light
                                                   : themes->current(),
                                themes == nullptr ? QString()
                                                   : themes->customPrimary());
}

QPointF radarDirection(int index, int count)
{
    const qreal angle = -2.0 * std::numbers::pi * index / count
                        + std::numbers::pi / 2.0;
    return {std::cos(angle), -std::sin(angle)};
}

bool sameRadarValues(const QVector<qreal> &left, const QVector<qreal> &right)
{
    const qsizetype count = qMax(left.size(), right.size());
    for (qsizetype index = 0; index < count; ++index) {
        const qreal a = left.value(index, qQNaN());
        const qreal b = right.value(index, qQNaN());
        if (!std::isfinite(a) && !std::isfinite(b))
            continue;
        if (std::isfinite(a) != std::isfinite(b) || a != b)
            return false;
    }
    return true;
}

} // namespace

CalendarHeatmap::CalendarHeatmap(int year, const QHash<QDate, int> &data,
                                 ThemeService *themes, QWidget *parent)
    : QWidget(parent), m_year(year), m_data(data), m_themes(themes)
{
    setObjectName(QStringLiteral("DesignCalendarHeatmap"));
    setFixedSize(750, 155);
    setAttribute(Qt::WA_TranslucentBackground);
    if (m_themes != nullptr) {
        connect(m_themes, &ThemeService::themeChanged, this, [this] {
            if (m_transition != nullptr) m_fromSnapshot = renderContentImage();
            update();
        });
    }
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel level) {
        if (level != motion::MotionLevel::Full && isTransitionActive()) {
            if (m_transition != nullptr) m_transition->stop();
            finishTransition();
        }
    });
}

int CalendarHeatmap::year() const { return m_year; }
QHash<QDate, int> CalendarHeatmap::data() const { return m_data; }
qreal CalendarHeatmap::transitionProgress() const { return m_progress; }
bool CalendarHeatmap::isTransitionActive() const { return m_progress < 1.0; }
int CalendarHeatmap::lastTransitionDurationMs() const { return m_lastDurationMs; }

void CalendarHeatmap::updateData(int year, const QHash<QDate, int> &data)
{
    if (year == m_year && data == m_data)
        return;

    const bool running = isTransitionActive();
    const bool sameYearAsTarget = (year == m_year);
    int fromYear = m_year;
    QHash<QDate, int> fromData = m_data;
    QHash<QDate, qreal> fromValues;
    QPixmap snapshot;
    bool useValues = false;

    if (running) {
        // Continue from the currently visible result. For a same-layout color
        // transition the sampled values can be retargeted directly; any layout
        // change captures the visible composite once instead of retaining a
        // history of layers.
        const bool currentIsValueInterpolation = m_useValues && m_fromSnapshot.isNull();
        if (currentIsValueInterpolation && sameYearAsTarget) {
            const QDate first(m_year, 1, 1);
            const QDate last(m_year, 12, 31);
            for (QDate date = first; date <= last; date = date.addDays(1)) {
                const qreal oldValue = m_fromValues.value(date, 0.0);
                const qreal target = m_data.value(date, 0);
                fromValues.insert(date, oldValue + (target - oldValue) * m_progress);
            }
            useValues = true;
            fromYear = m_year;
        } else {
            snapshot = renderContentImage();
        }
    } else if (sameYearAsTarget) {
        const QDate first(m_year, 1, 1);
        const QDate last(m_year, 12, 31);
        for (QDate date = first; date <= last; date = date.addDays(1))
            fromValues.insert(date, m_data.value(date, 0));
        useValues = true;
    }

    m_year = year;
    m_data = data;
    m_fromYear = fromYear;
    m_fromData = useValues ? QHash<QDate, int>{} : std::move(fromData);
    m_fromValues = std::move(fromValues);
    m_fromSnapshot = std::move(snapshot);
    m_useValues = useValues;
    m_progress = 0.0;

    const int duration = motion::Motion::feedbackDuration(200);
    m_lastDurationMs = duration;
    if (m_transition == nullptr) {
        m_transition = new QVariantAnimation(this);
        m_transition->setStartValue(0.0);
        m_transition->setEndValue(1.0);
        m_transition->setEasingCurve(QEasingCurve::Linear);
        connect(m_transition, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
            if (!isVisible()) {
                if (m_transition != nullptr) m_transition->stop();
                finishTransition();
                return;
            }
            m_progress = std::clamp(value.toReal(), 0.0, 1.0);
            update();
        });
        connect(m_transition, &QVariantAnimation::finished, this, [this] {
            finishTransition();
        });
    }
    m_transition->stop();
    if (duration <= 0) {
        finishTransition();
        return;
    }
    m_transition->setDuration(duration);
    m_transition->start();
    update();
}

void CalendarHeatmap::setTransitionProgress(qreal progress)
{
    if (!isTransitionActive())
        return;
    m_progress = std::clamp(progress, 0.0, 1.0);
    if (m_progress >= 1.0) {
        if (m_transition != nullptr) m_transition->stop();
        finishTransition();
    } else {
        update();
    }
}

void CalendarHeatmap::finishTransition()
{
    if (m_transition != nullptr && m_transition->state() == QAbstractAnimation::Running)
        m_transition->stop();
    m_progress = 1.0;
    if (!m_fromSnapshot.isNull()) m_fromSnapshot = {};
    m_fromData.clear();
    m_fromValues.clear();
    m_useValues = false;
    m_fromYear = 0;
    update();
}

QColor CalendarHeatmap::colorForValue(qreal value)
{
    static const QColor colors[] = {QColor(230, 230, 230), QColor(100, 255, 100),
                                    QColor(150, 200, 50), QColor(255, 200, 0),
                                    QColor(255, 100, 100)};
    const qreal clamped = std::clamp(value, 0.0, 4.0);
    const int lower = qMin(4, static_cast<int>(std::floor(clamped)));
    const int upper = qMin(4, lower + 1);
    const qreal fraction = clamped - std::floor(clamped);
    const QColor &a = colors[lower];
    const QColor &b = colors[upper];
    return QColor(qRound(a.red() + (b.red() - a.red()) * fraction),
                  qRound(a.green() + (b.green() - a.green()) * fraction),
                  qRound(a.blue() + (b.blue() - a.blue()) * fraction));
}

QColor CalendarHeatmap::displayedColorForDate(const QDate &date) const
{
    if (isTransitionActive() && m_useValues) {
        const qreal from = m_fromValues.value(date, 0.0);
        const qreal target = m_data.value(date, 0);
        return colorForValue(from + (target - from) * m_progress);
    }
    return colorForValue(m_data.value(date, 0));
}

QSize CalendarHeatmap::sizeHint() const
{
    const int columns = columnForDate(m_year, QDate(m_year, 12, 31)) + 1;
    return {columns * 10 + qMax(0, columns - 1) * 3, 7 * 10 + 6 * 3};
}

int CalendarHeatmap::columnForDate(const QDate &date) const
{
    return columnForDate(m_year, date);
}

int CalendarHeatmap::columnForDate(int year, const QDate &date)
{
    const QDate first(year, 1, 1);
    return (first.dayOfWeek() - 1 + first.daysTo(date)) / 7;
}

void CalendarHeatmap::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LocaleChange)
        update();
}

void CalendarHeatmap::paintBackdrop(QPainter &painter) const
{
    const ThemeTokens tokens = tokensFor(m_themes);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(tokens.border), 2));
    painter.setBrush(QColor(tokens.background));
    painter.drawPath(chamferPath(rect().adjusted(10, 10, -10, -10), 8));
    painter.restore();
}

void CalendarHeatmap::paintLayoutContent(QPainter &painter, int year,
                                         const QHash<QDate, int> &data, qreal opacity) const
{
    if (opacity <= 0.0 || year <= 0)
        return;
    const ThemeTokens tokens = tokensFor(m_themes);
    painter.save();
    painter.setOpacity(opacity);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QColor(tokens.text));
    QFont font = painter.font();
    font.setBold(true);
    painter.setFont(font);
    const QLocale labelLocale = locale();
    const auto monthFormat = labelLocale.language() == QLocale::Chinese
        ? QLocale::LongFormat : QLocale::ShortFormat;
    for (int row = 0; row < 7; ++row) {
        painter.drawText(15, 40 + row * 13 + 8,
                         labelLocale.standaloneDayName(row + 1, QLocale::NarrowFormat));
    }
    for (int month = 1; month <= 12; ++month) {
        const int firstColumn = columnForDate(year, QDate(year, month, 1));
        const int lastColumn = columnForDate(year, QDate(year, month,
                                                         QDate(year, month, 1).daysInMonth()));
        const qreal center = 40 + ((firstColumn + lastColumn + 1) / 2.0) * 13;
        const QString label = labelLocale.standaloneMonthName(month, monthFormat);
        painter.drawText(qRound(center - painter.fontMetrics().horizontalAdvance(label) / 2.0),
                         30, label);
    }
    painter.setPen(Qt::NoPen);
    for (QDate date(year, 1, 1); date <= QDate(year, 12, 31); date = date.addDays(1)) {
        const int column = columnForDate(year, date);
        const int row = date.dayOfWeek() - 1;
        const int value = qBound(0, data.value(date, 0), 4);
        static const QColor colors[] = {QColor(230, 230, 230), QColor(100, 255, 100),
                                        QColor(150, 200, 50), QColor(255, 200, 0),
                                        QColor(255, 100, 100)};
        painter.setBrush(colors[value]);
        painter.drawRoundedRect(QRectF(40 + column * 13, 40 + row * 13, 10, 10), 2, 2);
    }
    painter.restore();
}

void CalendarHeatmap::paintValueContent(QPainter &painter, int year,
                                        const QHash<QDate, qreal> &from,
                                        const QHash<QDate, int> &to, qreal progress,
                                        qreal opacity) const
{
    if (opacity <= 0.0 || year <= 0)
        return;
    const ThemeTokens tokens = tokensFor(m_themes);
    painter.save();
    painter.setOpacity(opacity);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QColor(tokens.text));
    QFont font = painter.font();
    font.setBold(true);
    painter.setFont(font);
    const QLocale labelLocale = locale();
    const auto monthFormat = labelLocale.language() == QLocale::Chinese
        ? QLocale::LongFormat : QLocale::ShortFormat;
    for (int row = 0; row < 7; ++row) {
        painter.drawText(15, 40 + row * 13 + 8,
                         labelLocale.standaloneDayName(row + 1, QLocale::NarrowFormat));
    }
    for (int month = 1; month <= 12; ++month) {
        const int firstColumn = columnForDate(year, QDate(year, month, 1));
        const int lastColumn = columnForDate(year, QDate(year, month,
                                                         QDate(year, month, 1).daysInMonth()));
        const qreal center = 40 + ((firstColumn + lastColumn + 1) / 2.0) * 13;
        const QString label = labelLocale.standaloneMonthName(month, monthFormat);
        painter.drawText(qRound(center - painter.fontMetrics().horizontalAdvance(label) / 2.0),
                         30, label);
    }
    painter.setPen(Qt::NoPen);
    for (QDate date(year, 1, 1); date <= QDate(year, 12, 31); date = date.addDays(1)) {
        const int column = columnForDate(year, date);
        const int row = date.dayOfWeek() - 1;
        const qreal start = from.value(date, 0.0);
        const qreal target = qBound(0, to.value(date, 0), 4);
        const qreal value = start + (target - start) * progress;
        painter.setBrush(colorForValue(value));
        painter.drawRoundedRect(QRectF(40 + column * 13, 40 + row * 13, 10, 10), 2, 2);
    }
    painter.restore();
}

QPixmap CalendarHeatmap::renderContentImage() const
{
    const qreal dpr = devicePixelRatioF();
    QPixmap pixmap(QSize(qCeil(width() * dpr), qCeil(height() * dpr)));
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    paintCurrentContent(painter);
    return pixmap;
}

void CalendarHeatmap::paintSnapshot(QPainter &painter, qreal opacity) const
{
    if (m_fromSnapshot.isNull() || opacity <= 0.0)
        return;
    painter.save();
    painter.setOpacity(opacity);
    painter.drawPixmap(0, 0, m_fromSnapshot);
    painter.restore();
}

void CalendarHeatmap::paintCurrentContent(QPainter &painter) const
{
    if (!isTransitionActive() || !m_useValues) {
        if (!m_fromSnapshot.isNull() && isTransitionActive()) {
            paintSnapshot(painter, 1.0 - m_progress);
            paintLayoutContent(painter, m_year, m_data, m_progress);
        } else {
            paintLayoutContent(painter, m_year, m_data, 1.0);
        }
        return;
    }
    paintValueContent(painter, m_year, m_fromValues, m_data, m_progress, 1.0);
}

void CalendarHeatmap::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    paintBackdrop(painter);
    if (!isTransitionActive()) {
        paintLayoutContent(painter, m_year, m_data, 1.0);
        return;
    }
    if (m_useValues) {
        paintValueContent(painter, m_year, m_fromValues, m_data, m_progress, 1.0);
        return;
    }
    if (!m_fromSnapshot.isNull()) {
        paintLayoutContent(painter, m_year, m_data, m_progress);
        paintSnapshot(painter, 1.0 - m_progress);
        return;
    }
    paintLayoutContent(painter, m_fromYear, m_fromData, 1.0 - m_progress);
    paintLayoutContent(painter, m_year, m_data, m_progress);
}

RadarChartWidget::RadarChartWidget(const QStringList &categories,
                                   const QVector<qreal> &values,
                                   const QStringList &displayValues, int layers,
                                   ThemeService *themes, QWidget *parent)
    : QGraphicsView(parent), m_categories(categories), m_values(values),
      m_displayValues(displayValues), m_layers(qMax(1, layers)), m_themes(themes),
      m_drawnValues(values)
{
    setObjectName(QStringLiteral("DesignRadarChart"));
    setFrameStyle(QFrame::NoFrame);
    setScene(new QGraphicsScene(this));
    setRenderHint(QPainter::Antialiasing);
    setStyleSheet(QStringLiteral("background:transparent;border:none;"));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_hasDisplayedValid = categories.size() >= 3;
    for (int layer = 0; layer < m_layers; ++layer)
        m_grid.append(scene()->addPolygon({}));
    m_dataPath = scene()->addPath({});
    m_dataPath->setZValue(1);
    m_markers = scene()->addPath({});
    m_markers->setZValue(2);
    if (m_themes != nullptr) {
        connect(m_themes, &ThemeService::themeChanged, this, [this] { updateItems(); });
    }
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel level) {
        if (level != motion::MotionLevel::Full && isTransitionActive()) {
            if (m_transition != nullptr) m_transition->stop();
            finishTransition();
        }
    });
    updateItems();
}

QVector<qreal> RadarChartWidget::sampledValues(const QVector<qreal> &from,
                                               const QVector<qreal> &to,
                                               qreal progress) const
{
    QVector<qreal> result(to.size(), qQNaN());
    for (qsizetype index = 0; index < to.size(); ++index) {
        const qreal target = to.value(index, qQNaN());
        if (!std::isfinite(target))
            continue;
        const qreal source = from.value(index, qQNaN());
        const qreal start = std::isfinite(source) ? source : target;
        result[index] = start + (target - start) * progress;
    }
    return result;
}

void RadarChartWidget::removeFadeItems()
{
    if (m_fadePath != nullptr) {
        delete m_fadePath;
        m_fadePath = nullptr;
    }
    if (m_fadeMarkers != nullptr) {
        delete m_fadeMarkers;
        m_fadeMarkers = nullptr;
    }
}

void RadarChartWidget::startTransition(TransitionKind kind, int durationMs)
{
    if (m_transition == nullptr) {
        m_transition = new QVariantAnimation(this);
        m_transition->setStartValue(0.0);
        m_transition->setEndValue(1.0);
        m_transition->setEasingCurve(QEasingCurve::Linear);
        connect(m_transition, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
            if (!isVisible()) {
                if (m_transition != nullptr) m_transition->stop();
                finishTransition();
                return;
            }
            applyTransitionProgress(std::clamp(value.toReal(), 0.0, 1.0));
        });
        connect(m_transition, &QVariantAnimation::finished, this, [this] {
            finishTransition();
        });
    }
    m_transition->stop();
    m_transitionKind = kind;
    m_progress = 0.0;
    m_lastDurationMs = durationMs;
    if (durationMs <= 0) {
        m_progress = 1.0;
        applyTransitionProgress(1.0);
        finishTransition();
        return;
    }
    m_transition->setDuration(durationMs);
    applyTransitionProgress(0.0);
    // Deterministic apply above sets opacity/geometry at progress zero, but the
    // animation still needs to start its own progress clock.
    m_transition->start();
}

void RadarChartWidget::applyTransitionProgress(qreal progress)
{
    m_progress = std::clamp(progress, 0.0, 1.0);
    switch (m_transitionKind) {
    case TransitionKind::Interpolate:
        m_drawnValues = sampledValues(m_fromValues, m_values, m_progress);
        layoutItems();
        break;
    case TransitionKind::CrossFade:
        m_drawnValues = m_values;
        if (m_dataPath != nullptr) m_dataPath->setOpacity(m_progress);
        if (m_markers != nullptr) m_markers->setOpacity(m_progress);
        if (m_fadePath != nullptr) m_fadePath->setOpacity(1.0 - m_progress);
        if (m_fadeMarkers != nullptr) m_fadeMarkers->setOpacity(1.0 - m_progress);
        update();
        break;
    case TransitionKind::FadeIn:
        m_drawnValues = m_values;
        if (m_dataPath != nullptr) m_dataPath->setOpacity(m_progress);
        if (m_markers != nullptr) m_markers->setOpacity(m_progress);
        update();
        break;
    case TransitionKind::None:
        m_drawnValues = m_values;
        break;
    }
}

void RadarChartWidget::finishTransition()
{
    if (m_transition != nullptr && m_transition->state() == QAbstractAnimation::Running)
        m_transition->stop();
    m_progress = 1.0;
    m_drawnValues = m_values;
    m_transitionKind = TransitionKind::None;
    removeFadeItems();
    if (m_dataPath != nullptr) m_dataPath->setOpacity(1.0);
    if (m_markers != nullptr) m_markers->setOpacity(1.0);
    layoutItems();
    update();
}

void RadarChartWidget::updateChart(const QStringList &categories,
                                   const QVector<qreal> &values,
                                   const QStringList &displayValues)
{
    const bool sameDimensions = categories == m_categories;
    if (sameDimensions && sameRadarValues(values, m_values)) {
        // Repeated refresh with unchanged data (including label-only switches
        // and independently allocated NaN containers) keeps the current state
        // instead of replaying an animation.
        m_displayValues = displayValues;
        updateItems();
        return;
    }

    const bool wasActive = isTransitionActive();
    if (wasActive)
        applyTransitionProgress(m_progress);
    const QVector<qreal> currentDrawn = wasActive ? m_drawnValues : m_values;
    const bool hadValid = m_hasDisplayedValid && m_categories.size() >= 3;
    const bool newValid = categories.size() >= 3;

    if (!newValid) {
        if (m_transition != nullptr) m_transition->stop();
        removeFadeItems();
        m_categories = categories;
        m_values = values;
        m_displayValues = displayValues;
        m_drawnValues = values;
        m_fromValues.clear();
        m_transitionKind = TransitionKind::None;
        m_progress = 1.0;
        // Keep first-presentation qualification so valid -> empty -> valid does
        // not replay the one-time 250ms expand.
        if (m_dataPath != nullptr) m_dataPath->setOpacity(1.0);
        if (m_markers != nullptr) m_markers->setOpacity(1.0);
        updateItems();
        update();
        return;
    }

    if (hadValid && sameDimensions) {
        m_fromValues = currentDrawn;
        m_categories = categories;
        m_values = values;
        m_displayValues = displayValues;
        m_drawnValues = values;
        m_hasDisplayedValid = true;
        if (motion::Motion::isFull()) {
            updateItems();
            startTransition(TransitionKind::Interpolate, 200);
        } else if (motion::Motion::isReduced()) {
            updateItems();
            startTransition(TransitionKind::FadeIn, motion::Motion::feedbackDuration(200));
        } else {
            updateItems();
            m_lastDurationMs = 0;
            finishTransition();
        }
        return;
    }

    if (hadValid && !sameDimensions) {
        // Different dimensions never interpolate vertices by index; one bounded
        // pair of temporary items holds the outgoing outline for a short crossfade.
        removeFadeItems();
        if (m_dataPath != nullptr) {
            m_fadePath = scene()->addPath(m_dataPath->path());
            m_fadePath->setPen(m_dataPath->pen());
            m_fadePath->setBrush(m_dataPath->brush());
            m_fadePath->setZValue(1);
            m_fadePath->setOpacity(m_dataPath->opacity());
        }
        if (m_markers != nullptr) {
            m_fadeMarkers = scene()->addPath(m_markers->path());
            m_fadeMarkers->setPen(m_markers->pen());
            m_fadeMarkers->setBrush(m_markers->brush());
            m_fadeMarkers->setZValue(2);
            m_fadeMarkers->setOpacity(m_markers->opacity());
        }
        m_categories = categories;
        m_values = values;
        m_displayValues = displayValues;
        m_drawnValues = values;
        m_fromValues.clear();
        m_hasDisplayedValid = true;
        updateItems();
        if (motion::Motion::isFull()) {
            startTransition(TransitionKind::CrossFade, 150);
        } else if (motion::Motion::isReduced()) {
            removeFadeItems();
            startTransition(TransitionKind::FadeIn, motion::Motion::feedbackDuration(150));
        } else {
            m_lastDurationMs = 0;
            finishTransition();
        }
        return;
    }

    // First valid presentation may expand once for 250ms; a later valid state
    // after an empty result uses only a short fade without replaying expand.
    const bool firstPresentation = !m_hasDisplayedValid;
    m_categories = categories;
    m_values = values;
    m_displayValues = displayValues;
    m_drawnValues = values;
    m_fromValues.clear();
    updateItems();
    if (!hadValid && newValid) {
        m_hasDisplayedValid = true;
        if (firstPresentation && motion::Motion::isFull()) {
            QVector<qreal> origin(values.size(), qQNaN());
            for (qsizetype index = 0; index < values.size(); ++index) {
                if (std::isfinite(values.value(index, qQNaN())))
                    origin[index] = 0.0;
            }
            m_fromValues = origin;
            m_drawnValues = sampledValues(m_fromValues, m_values, 0.0);
            layoutItems();
            startTransition(TransitionKind::Interpolate, 250);
        } else if (firstPresentation && motion::Motion::isReduced()) {
            startTransition(TransitionKind::FadeIn, motion::Motion::feedbackDuration(200));
        } else if (!firstPresentation && motion::Motion::isFull()) {
            startTransition(TransitionKind::FadeIn, 150);
        } else if (!firstPresentation && motion::Motion::isReduced()) {
            startTransition(TransitionKind::FadeIn, motion::Motion::feedbackDuration(150));
        } else {
            m_lastDurationMs = 0;
            finishTransition();
        }
    } else {
        m_lastDurationMs = 0;
        finishTransition();
    }
    update();
}

QStringList RadarChartWidget::categories() const { return m_categories; }
QVector<qreal> RadarChartWidget::values() const { return m_values; }
QVector<qreal> RadarChartWidget::drawnValues() const { return m_drawnValues; }
qreal RadarChartWidget::transitionProgress() const { return m_progress; }
bool RadarChartWidget::isTransitionActive() const
{
    return m_transitionKind != TransitionKind::None && m_progress < 1.0;
}
int RadarChartWidget::lastTransitionDurationMs() const { return m_lastDurationMs; }

void RadarChartWidget::setTransitionProgress(qreal progress)
{
    if (!isTransitionActive())
        return;
    const qreal clamped = std::clamp(progress, 0.0, 1.0);
    if (clamped >= 1.0) {
        if (m_transition != nullptr) m_transition->stop();
        applyTransitionProgress(1.0);
        finishTransition();
        return;
    }
    applyTransitionProgress(clamped);
}

QSize RadarChartWidget::sizeHint() const { return {250, 220}; }

void RadarChartWidget::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    if (m_transitionKind == TransitionKind::CrossFade && isTransitionActive()) {
        // The outgoing outline was captured for the previous radius; finish
        // instead of leaving a stale-scale layer over the resized target.
        finishTransition();
        return;
    }
    layoutItems();
}

void RadarChartWidget::updateItems()
{
    const int count = m_categories.size() >= 3 ? m_categories.size() : 0;
    while (m_axes.size() > count) {
        const auto axis = m_axes.takeLast();
        delete axis.line;
        delete axis.category;
        delete axis.value;
    }
    while (m_axes.size() < count) {
        const AxisItems axis{scene()->addLine({}), scene()->addSimpleText({}),
                             scene()->addSimpleText({})};
        axis.category->setZValue(3);
        axis.value->setZValue(3);
        m_axes.append(axis);
    }

    const ThemeTokens tokens = tokensFor(m_themes);
    const QPen gridPen(QColor(tokens.border), 1);
    const QColor primary(tokens.primary);
    for (auto *ring : m_grid) {
        ring->setPen(gridPen);
        ring->setVisible(count > 0);
    }
    m_markers->setPen(Qt::NoPen);
    m_markers->setBrush(primary);

    for (int index = 0; index < count; ++index) {
        const auto &axis = m_axes.at(index);
        const qreal value = m_values.value(index, qQNaN());
        const QString shown = index < m_displayValues.size()
            ? m_displayValues.at(index)
            : std::isfinite(value) ? QString::number(value) : QStringLiteral("—");
        axis.line->setPen(gridPen);
        axis.category->setText(m_categories.at(index));
        axis.category->setBrush(QColor(tokens.text));
        axis.value->setText(shown);
        axis.value->setBrush(std::isfinite(value) ? primary : QColor(tokens.textPlaceholder));
    }
    layoutItems();
}

void RadarChartWidget::layoutItems()
{
    if (!m_dataPath)
        return;

    const QRectF bounds(viewport()->rect());
    scene()->setSceneRect(bounds);
    const QPointF center = bounds.center();
    const int count = m_axes.size();
    const auto positionText = [](QGraphicsSimpleTextItem *item, qreal x, qreal y) {
        item->setPos(x - item->boundingRect().width() / 2.0, y);
    };

    // Reserve space for the captions at the end of the spokes.
    constexpr qreal gap = 4.0;
    qreal horizontalMargin = gap;
    qreal verticalMargin = gap;
    for (int index = 0; index < count; ++index) {
        const auto &axis = m_axes.at(index);
        const QPointF direction = radarDirection(index, count);
        const auto categoryBounds = axis.category->boundingRect();
        const auto valueBounds = axis.value->boundingRect();
        const qreal width = qMax(categoryBounds.width(), valueBounds.width());
        const qreal height = categoryBounds.height() + valueBounds.height();
        if (qAbs(direction.x()) > 0.25)
            horizontalMargin = qMax(horizontalMargin, width + 2 * gap);
        verticalMargin = qMax(verticalMargin, height + 2 * gap);
    }
    const qreal radius = qMax(0.0, qMin(bounds.width() / 2.0 - horizontalMargin,
                                        bounds.height() / 2.0 - verticalMargin));
    QList<QPointF> points;
    QList<bool> available;
    QPainterPath markers;
    const QVector<qreal> &renderValues = m_drawnValues.size() == m_values.size()
        ? m_drawnValues : m_values;
    for (int index = 0; index < count; ++index) {
        const auto &axis = m_axes.at(index);
        const QPointF direction = radarDirection(index, count);
        const QPointF outer = center + radius * direction;
        axis.line->setLine(QLineF(center, outer));

        const auto categoryBounds = axis.category->boundingRect();
        const auto valueBounds = axis.value->boundingRect();
        const qreal width = qMax(categoryBounds.width(), valueBounds.width());
        const qreal height = categoryBounds.height() + valueBounds.height();
        QPointF caption = outer;
        if (qAbs(direction.x()) > 0.25)
            caption.rx() += std::copysign(gap + width / 2.0, direction.x());
        else
            caption.ry() += std::copysign(gap + height / 2.0, direction.y());
        positionText(axis.category, caption.x(), caption.y() - height / 2.0);
        positionText(axis.value, caption.x(), caption.y() - height / 2.0
                     + categoryBounds.height());

        const qreal value = renderValues.value(index, qQNaN());
        const bool valid = std::isfinite(value);
        available.append(valid);
        points.append(valid ? center + radius * qBound(0.0, value, 1.0) * direction
                            : QPointF());
        if (valid)
            markers.addEllipse(points.last(), 2.5, 2.5);
    }

    for (int layer = 1; layer <= m_layers; ++layer) {
        const qreal levelRadius = radius * layer / m_layers;
        QPolygonF polygon;
        for (int index = 0; index < count; ++index)
            polygon << center + levelRadius * radarDirection(index, count);
        m_grid.at(layer - 1)->setPolygon(polygon);
    }

    QPainterPath data;
    QColor fill = m_markers->brush().color();
    fill.setAlpha(100);
    const bool complete = count > 0 && !available.contains(false);
    if (complete) {
        data.addPolygon(QPolygonF(points));
        data.closeSubpath();
    } else {
        for (int index = 0; index < count; ++index) {
            const int next = (index + 1) % count;
            if (available.at(index) && available.at(next)) {
                data.moveTo(points.at(index));
                data.lineTo(points.at(next));
            }
        }
    }
    m_dataPath->setPen(QPen(m_markers->brush().color(), 2));
    m_dataPath->setBrush(complete ? QBrush(fill) : QBrush(Qt::NoBrush));
    m_dataPath->setPath(data);
    m_markers->setPath(markers);
}

} // namespace darkeye
