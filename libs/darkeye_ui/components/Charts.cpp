#include "darkeye_ui/components/Charts.h"

#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/ThemeService.h"

#include <QEvent>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QLocale>
#include <QPainter>
#include <QtNumeric>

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

} // namespace

CalendarHeatmap::CalendarHeatmap(int year, const QHash<QDate, int> &data,
                                 ThemeService *themes, QWidget *parent)
    : QWidget(parent), m_year(year), m_data(data), m_themes(themes)
{
    setObjectName(QStringLiteral("DesignCalendarHeatmap"));
    setFixedSize(750, 155);
    setAttribute(Qt::WA_TranslucentBackground);
    if (m_themes != nullptr) {
        connect(m_themes, &ThemeService::themeChanged, this, [this] { update(); });
    }
}

int CalendarHeatmap::year() const { return m_year; }
QHash<QDate, int> CalendarHeatmap::data() const { return m_data; }
void CalendarHeatmap::updateData(int year, const QHash<QDate, int> &data)
{
    m_year = year;
    m_data = data;
    update();
}

QSize CalendarHeatmap::sizeHint() const
{
    const int columns = columnForDate(QDate(m_year, 12, 31)) + 1;
    return {columns * 10 + qMax(0, columns - 1) * 3, 7 * 10 + 6 * 3};
}

int CalendarHeatmap::columnForDate(const QDate &date) const
{
    const QDate first(m_year, 1, 1);
    return (first.dayOfWeek() - 1 + first.daysTo(date)) / 7;
}

void CalendarHeatmap::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LocaleChange)
        update();
}

void CalendarHeatmap::paintEvent(QPaintEvent *)
{
    const ThemeTokens tokens = tokensFor(m_themes);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(tokens.border), 2));
    painter.setBrush(QColor(tokens.background));
    painter.drawPath(chamferPath(rect().adjusted(10, 10, -10, -10), 8));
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
        const int firstColumn = columnForDate(QDate(m_year, month, 1));
        const int lastColumn = columnForDate(QDate(m_year, month,
                                                   QDate(m_year, month, 1).daysInMonth()));
        const qreal center = 40 + ((firstColumn + lastColumn + 1) / 2.0) * 13;
        const QString label = labelLocale.standaloneMonthName(month, monthFormat);
        painter.drawText(qRound(center - painter.fontMetrics().horizontalAdvance(label) / 2.0),
                         30, label);
    }
    for (QDate date(m_year, 1, 1); date <= QDate(m_year, 12, 31);
         date = date.addDays(1)) {
        const int column = columnForDate(date);
        const int row = date.dayOfWeek() - 1;
        const int value = qBound(0, m_data.value(date, 0), 4);
        static const QColor colors[] = {QColor(230, 230, 230), QColor(100, 255, 100),
                                        QColor(150, 200, 50), QColor(255, 200, 0),
                                        QColor(255, 100, 100)};
        painter.setPen(Qt::NoPen);
        painter.setBrush(colors[value]);
        painter.drawRoundedRect(QRectF(40 + column * 13, 40 + row * 13, 10, 10),
                                2, 2);
    }
}

RadarChartWidget::RadarChartWidget(const QStringList &categories,
                                   const QVector<qreal> &values,
                                   const QStringList &displayValues, int layers,
                                   ThemeService *themes, QWidget *parent)
    : QGraphicsView(parent), m_categories(categories), m_values(values),
      m_displayValues(displayValues),
      m_layers(qMax(1, layers)), m_themes(themes)
{
    setObjectName(QStringLiteral("DesignRadarChart"));
    setFrameStyle(QFrame::NoFrame);
    setScene(new QGraphicsScene(this));
    setRenderHint(QPainter::Antialiasing);
    setStyleSheet(QStringLiteral("background:transparent;border:none;"));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    for (int layer = 0; layer < m_layers; ++layer)
        m_grid.append(scene()->addPolygon({}));
    m_dataPath = scene()->addPath({});
    m_dataPath->setZValue(1);
    m_markers = scene()->addPath({});
    m_markers->setZValue(2);
    QFont tickFont = font();
    tickFont.setPixelSize(10);
    for (int layer = 0; layer <= m_layers; ++layer) {
        const auto label = QStringLiteral("%1%").arg(100.0 * layer / m_layers, 0, 'f',
                                                       100 % m_layers == 0 ? 0 : 1);
        auto *tick = scene()->addSimpleText(label, tickFont);
        tick->setZValue(3);
        m_ticks.append(tick);
    }
    if (m_themes != nullptr) {
        connect(m_themes, &ThemeService::themeChanged, this, [this] { updateItems(); });
    }
    updateItems();
}

void RadarChartWidget::updateChart(const QStringList &categories,
                                   const QVector<qreal> &values,
                                   const QStringList &displayValues)
{
    m_categories = categories;
    m_values = values;
    m_displayValues = displayValues;
    updateItems();
}

QStringList RadarChartWidget::categories() const { return m_categories; }
QVector<qreal> RadarChartWidget::values() const { return m_values; }
QSize RadarChartWidget::sizeHint() const { return {250, 220}; }

void RadarChartWidget::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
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
    for (auto *tick : m_ticks) {
        tick->setBrush(QColor(tokens.text));
        tick->setVisible(count > 0);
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

        const qreal value = m_values.value(index, qQNaN());
        const bool valid = std::isfinite(value);
        available.append(valid);
        points.append(valid ? center + radius * qBound(0.0, value, 1.0) * direction
                            : QPointF());
        if (valid)
            markers.addEllipse(points.last(), 2.5, 2.5);
    }

    for (int layer = 0; layer <= m_layers; ++layer) {
        const qreal levelRadius = radius * layer / m_layers;
        auto *tick = m_ticks.at(layer);
        tick->setPos(center.x() + gap, center.y() - levelRadius
                     - tick->boundingRect().height() / 2.0);
        if (layer == 0)
            continue;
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
