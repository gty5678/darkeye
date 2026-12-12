#pragma once

#include <QDate>
#include <QGraphicsView>
#include <QHash>
#include <QStringList>
#include <QWidget>

namespace darkeye {

class ThemeService;

class CalendarHeatmap final : public QWidget
{
public:
    explicit CalendarHeatmap(int year = 2025,
                             const QHash<QDate, int> &data = {},
                             ThemeService *themes = nullptr,
                             QWidget *parent = nullptr);
    int year() const;
    QHash<QDate, int> data() const;
    void updateData(int year, const QHash<QDate, int> &data);
    QSize sizeHint() const override;

protected:
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    int columnForDate(const QDate &date) const;

    int m_year = 2025;
    QHash<QDate, int> m_data;
    ThemeService *m_themes = nullptr;
};

class RadarChartWidget final : public QGraphicsView
{
public:
    // Values are normalized to [0, 1]. Non-finite or omitted values leave gaps.
    explicit RadarChartWidget(const QStringList &categories = {},
                              const QVector<qreal> &values = {},
                              const QStringList &displayValues = {},
                              int layers = 5, ThemeService *themes = nullptr,
                              QWidget *parent = nullptr);
    void updateChart(const QStringList &categories,
                     const QVector<qreal> &values,
                     const QStringList &displayValues = {});
    QStringList categories() const;
    QVector<qreal> values() const;
    QSize sizeHint() const override;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateItems();
    void layoutItems();

    struct AxisItems
    {
        QGraphicsLineItem *line;
        QGraphicsSimpleTextItem *category;
        QGraphicsSimpleTextItem *value;
    };

    QStringList m_categories;
    QVector<qreal> m_values;
    QStringList m_displayValues;
    int m_layers = 5;
    ThemeService *m_themes = nullptr;
    QList<AxisItems> m_axes;
    QList<QGraphicsPolygonItem *> m_grid;
    QList<QGraphicsSimpleTextItem *> m_ticks;
    QGraphicsPathItem *m_dataPath = nullptr;
    QGraphicsPathItem *m_markers = nullptr;
};

} // namespace darkeye
