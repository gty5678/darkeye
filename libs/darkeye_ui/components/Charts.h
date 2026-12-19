#pragma once

#include <QColor>
#include <QDate>
#include <QGraphicsView>
#include <QHash>
#include <QPixmap>
#include <QStringList>
#include <QWidget>

class QPainter;
class QVariantAnimation;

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
    [[nodiscard]] qreal transitionProgress() const;
    [[nodiscard]] bool isTransitionActive() const;
    [[nodiscard]] int lastTransitionDurationMs() const;
    // Deterministic progress hook used by tests; target data is never changed.
    void setTransitionProgress(qreal progress);
    [[nodiscard]] QColor displayedColorForDate(const QDate &date) const;
    QSize sizeHint() const override;

protected:
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    int columnForDate(const QDate &date) const;
    static int columnForDate(int year, const QDate &date);
    void finishTransition();
    void paintBackdrop(QPainter &painter) const;
    void paintLayoutContent(QPainter &painter, int year, const QHash<QDate, int> &data,
                            qreal opacity) const;
    void paintValueContent(QPainter &painter, int year, const QHash<QDate, qreal> &from,
                           const QHash<QDate, int> &to, qreal progress, qreal opacity) const;
    void paintSnapshot(QPainter &painter, qreal opacity) const;
    void paintCurrentContent(QPainter &painter) const;
    [[nodiscard]] QPixmap renderContentImage() const;
    [[nodiscard]] static QColor colorForValue(qreal value);

    int m_year = 2025;
    QHash<QDate, int> m_data;
    ThemeService *m_themes = nullptr;
    QVariantAnimation *m_transition = nullptr;
    qreal m_progress = 1.0;
    int m_lastDurationMs = 0;
    int m_fromYear = 0;
    QHash<QDate, int> m_fromData;
    QHash<QDate, qreal> m_fromValues;
    QPixmap m_fromSnapshot;
    bool m_useValues = false;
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
    [[nodiscard]] QVector<qreal> drawnValues() const;
    [[nodiscard]] qreal transitionProgress() const;
    [[nodiscard]] bool isTransitionActive() const;
    [[nodiscard]] int lastTransitionDurationMs() const;
    // Deterministic progress hook for tests; real target data is preserved.
    void setTransitionProgress(qreal progress);
    QSize sizeHint() const override;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    enum class TransitionKind { None, Interpolate, CrossFade, FadeIn };
    void updateItems();
    void layoutItems();
    void startTransition(TransitionKind kind, int durationMs);
    void applyTransitionProgress(qreal progress);
    void finishTransition();
    void removeFadeItems();
    [[nodiscard]] QVector<qreal> sampledValues(const QVector<qreal> &from,
                                               const QVector<qreal> &to,
                                               qreal progress) const;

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
    QGraphicsPathItem *m_dataPath = nullptr;
    QGraphicsPathItem *m_markers = nullptr;
    QGraphicsPathItem *m_fadePath = nullptr;
    QGraphicsPathItem *m_fadeMarkers = nullptr;
    QVector<qreal> m_drawnValues;
    QVector<qreal> m_fromValues;
    QVariantAnimation *m_transition = nullptr;
    TransitionKind m_transitionKind = TransitionKind::None;
    qreal m_progress = 1.0;
    int m_lastDurationMs = 0;
    bool m_hasDisplayedValid = false;
};

} // namespace darkeye
