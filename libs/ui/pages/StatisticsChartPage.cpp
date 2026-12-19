#include "ui/pages/StatisticsChartPage.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ui/pages/ActressBirthplacePage.h"

#include "ui/pages/PageScrollArea.h"
#include "app/Resources.h"
#include "ui/components/WorkFilter.h"
#include "services/collection/WorkQueryService.h"
#include "settings/Settings.h"
#include "motion/Motion.h"

#include "database/repositories/StatisticsRepository.h"
#include "database/repositories/PersonRepository.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/TokenViews.h"
#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/ThemeService.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDate>
#include <QFile>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QLocale>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QVariantAnimation>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QScrollBar>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>

namespace darkeye
{
namespace
{

constexpr int chartHeaderBottom = 56;
constexpr int pieLabelRowHeight = 22;

struct Prefecture
{
    QString code;
    QString name;
    QPainterPath boundary;
    QPointF labelAnchor;
    QList<qint64> actressIds;
};

QList<Prefecture> loadPrefectures()
{
    initializeResources();
    QFile file(QStringLiteral(":/maps/japan-prefectures.geojson"));
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QList<Prefecture> prefectures;
    const auto features = QJsonDocument::fromJson(file.readAll()).object()
                              .value(QStringLiteral("features")).toArray();
    for (const auto &value : features) {
        const auto feature = value.toObject();
        const auto properties = feature.value(QStringLiteral("properties")).toObject();
        Prefecture prefecture;
        prefecture.code = properties.value(QStringLiteral("code")).toString();
        prefecture.name = properties.value(QStringLiteral("name")).toString();
        const auto polygons = feature.value(QStringLiteral("geometry")).toObject()
                                  .value(QStringLiteral("coordinates")).toArray();
        prefecture.boundary.setFillRule(Qt::OddEvenFill);
        qreal largestIsland = 0;
        for (const auto &polygon : polygons) {
            const auto rings = polygon.toArray();
            for (qsizetype index = 0; index < rings.size(); ++index) {
                const auto points = rings[index].toArray();
                QPolygonF path;
                path.reserve(points.size());
                for (const auto &point : points) {
                    const auto coordinate = point.toArray();
                    if (coordinate.size() != 2)
                        return {};
                    path.append(QPointF(coordinate[0].toDouble() * .8, -coordinate[1].toDouble()));
                }
                if (path.size() < 4 || path.first() != path.last())
                    return {};
                prefecture.boundary.addPolygon(path);
                prefecture.boundary.closeSubpath();
                if (index == 0) {
                    const QRectF bounds = path.boundingRect();
                    const qreal area = bounds.width() * bounds.height();
                    if (area > largestIsland) {
                        largestIsland = area;
                        prefecture.labelAnchor = bounds.center();
                        if (!path.containsPoint(prefecture.labelAnchor, Qt::OddEvenFill)) {
                            prefecture.labelAnchor = path.first();
                            qreal nearest = std::numeric_limits<qreal>::max();
                            for (int x = 1; x < 8; ++x) {
                                for (int y = 1; y < 8; ++y) {
                                    const QPointF point(bounds.left() + bounds.width() * x / 8,
                                                        bounds.top() + bounds.height() * y / 8);
                                    const qreal distance = (point - bounds.center()).manhattanLength();
                                    if (distance < nearest && path.containsPoint(point, Qt::OddEvenFill)) {
                                        nearest = distance;
                                        prefecture.labelAnchor = point;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        if (prefecture.code != QStringLiteral("%1").arg(prefectures.size() + 1, 2, 10, QLatin1Char('0'))
            || prefecture.name.isEmpty() || prefecture.boundary.isEmpty())
            return {};
        prefectures.append(std::move(prefecture));
    }
    return prefectures.size() == 47 ? prefectures : QList<Prefecture>{};
}

QString normalizedBirthplace(QString place)
{
    place = place.normalized(QString::NormalizationForm_KC).simplified();
    const QString simplified = QStringLiteral("东广冈岛县滨爱长库鸟德黑枥冲绳贺马泽宫叶戶");
    const QString japanese = QStringLiteral("東広岡島県浜愛長庫鳥徳黒栃沖縄賀馬沢宮葉戸");
    for (qsizetype index = 0; index < simplified.size(); ++index)
        place.replace(simplified[index], japanese[index]);
    place.replace(QStringLiteral("廣"), QStringLiteral("広"));
    place.replace(QStringLiteral("縣"), QStringLiteral("県"));
    place.replace(QStringLiteral("繩"), QStringLiteral("縄"));
    place.replace(QStringLiteral("琦玉"), QStringLiteral("埼玉"));
    if (place.size() > 2 && place.startsWith(QStringLiteral("日本"))) {
        place = place.mid(2).trimmed();
        if (place.startsWith(u':') || place.startsWith(u',') || place.startsWith(u'、'))
            place = place.mid(1).trimmed();
    }
    return place;
}

QString prefectureCodeForPlace(const QString &place, const QList<Prefecture> &prefectures)
{
    // Keep ambiguous standalone city names out of the prefecture totals.
    static const QHash<QString, QString> cityCodes{
        {QStringLiteral("札幌"), QStringLiteral("01")}, {QStringLiteral("札幌市"), QStringLiteral("01")},
        {QStringLiteral("仙台"), QStringLiteral("04")}, {QStringLiteral("仙台市"), QStringLiteral("04")},
        {QStringLiteral("横浜"), QStringLiteral("14")}, {QStringLiteral("横浜市"), QStringLiteral("14")},
        {QStringLiteral("名古屋"), QStringLiteral("23")}, {QStringLiteral("名古屋市"), QStringLiteral("23")},
        {QStringLiteral("神戸"), QStringLiteral("28")}, {QStringLiteral("神戸市"), QStringLiteral("28")},
        {QStringLiteral("北九州市"), QStringLiteral("40")}, {QStringLiteral("那覇市"), QStringLiteral("47")},
    };
    if (place.contains(u'/') || place.contains(u'、') || place.contains(u',') || place.contains(u'・'))
        return {};

    for (const auto &prefecture : prefectures) {
        if (place.startsWith(prefecture.name)
            || (prefecture.code != QStringLiteral("01") && place == prefecture.name.chopped(1)))
            return prefecture.code;
    }
    return cityCodes.value(place);
}

class AnimatedRankingList final : public QListWidget
{
public:
    explicit AnimatedRankingList(QWidget *parent = nullptr) : QListWidget(parent)
    {
        setObjectName(QStringLiteral("DesignListWidget"));
        setProperty("rankingAnimationActive", false);
        setProperty("rankingAnimationProgress", 1.0);
        setProperty("rankingAnimationDurationMs", 0);
        connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
                [this](motion::MotionLevel level) {
            if (level != motion::MotionLevel::Full && m_active)
                finishAnimation();
        });
        connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] {
            if (m_active) finishAnimation();
        });
        connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
            if (m_active) finishAnimation();
        });
    }

    QHash<int, QRectF> currentRowRects() const
    {
        QHash<int, QRectF> result;
        for (int row = 0; row < count(); ++row) {
            QListWidgetItem *entry = item(row);
            const int stableId = entry->data(Qt::UserRole).toInt();
            if (m_active && m_endRects.contains(stableId))
                result.insert(stableId, rectAt(stableId));
            else
                result.insert(stableId, finalRowRect(row));
        }
        return result;
    }

    void beginRowTransition(const QHash<int, QRectF> &oldRects, const QList<int> &oldOrder)
    {
        if (m_animation) m_animation->stop();
        m_active = false;
        m_lastDurationMs = 0;
        m_startRects.clear();
        m_endRects.clear();
        QList<int> newOrder;
        QHash<int, QRectF> finals;
        for (int row = 0; row < count(); ++row) {
            QListWidgetItem *entry = item(row);
            const int stableId = entry->data(Qt::UserRole).toInt();
            newOrder.append(stableId);
            finals.insert(stableId, finalRowRect(row));
        }
        const bool hasBaseline = !oldOrder.isEmpty() && !newOrder.isEmpty();
        if (!hasBaseline || !motion::Motion::enabled() || (oldOrder == newOrder && oldRects == finals)) {
            publishState();
            viewport()->update();
            return;
        }
        bool moved = false;
        for (int stableId : newOrder) {
            const QRectF start = oldRects.value(stableId, finals.value(stableId));
            const QRectF end = finals.value(stableId);
            m_startRects.insert(stableId, start);
            m_endRects.insert(stableId, end);
            if (start != end) moved = true;
        }
        if (!moved) {
            m_startRects.clear();
            m_endRects.clear();
            publishState();
            viewport()->update();
            return;
        }
        const int duration = motion::Motion::isFull()
            ? 180 : motion::Motion::feedbackDuration(180);
        m_lastDurationMs = duration;
        if (duration <= 0) {
            finishAnimation();
            return;
        }
        if (m_animation == nullptr) {
            m_animation = new QVariantAnimation(this);
            m_animation->setStartValue(0.0);
            m_animation->setEndValue(1.0);
            m_animation->setEasingCurve(QEasingCurve::OutCubic);
            connect(m_animation, &QVariantAnimation::valueChanged, this,
                    [this](const QVariant &value) {
                if (!isVisible()) {
                    finishAnimation();
                    return;
                }
                m_progress = std::clamp(value.toReal(), 0.0, 1.0);
                publishState();
                viewport()->update();
            });
            connect(m_animation, &QVariantAnimation::finished, this,
                    [this] { finishAnimation(); });
        }
        m_progress = 0.0;
        m_active = true;
        m_animation->stop();
        m_animation->setDuration(duration);
        m_animation->start();
        publishState();
        viewport()->update();
    }

    void finishAnimation()
    {
        if (m_animation && m_animation->state() == QAbstractAnimation::Running)
            m_animation->stop();
        m_active = false;
        m_progress = 1.0;
        m_startRects.clear();
        m_endRects.clear();
        publishState();
        viewport()->update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (!m_active) {
            QListWidget::paintEvent(event);
            return;
        }
        QPainter painter(viewport());
        painter.fillRect(viewport()->rect(), palette().color(QPalette::Base));
        QStyleOptionViewItem baseOption;
        initViewItemOption(&baseOption);
        for (int row = 0; row < count(); ++row) {
            QListWidgetItem *entry = item(row);
            const int stableId = entry->data(Qt::UserRole).toInt();
            const QRectF current = rectAt(stableId);
            if (current.bottom() < viewport()->rect().top() - current.height()
                || current.top() > viewport()->rect().bottom() + current.height())
                continue;
            QStyleOptionViewItem option = baseOption;
            option.rect = current.toAlignedRect();
            option.text = entry->text();
            option.font = font();
            option.fontMetrics = fontMetrics();
            option.displayAlignment = Qt::AlignLeft | Qt::AlignVCenter;
            option.state = QStyle::State_Enabled;
            if (entry->isSelected()) option.state |= QStyle::State_Selected;
            option.features |= QStyleOptionViewItem::HasDisplay;
            if (alternatingRowColors() && (row % 2) != 0)
                option.features |= QStyleOptionViewItem::Alternate;
            else
                option.features &= ~QStyleOptionViewItem::Alternate;
            itemDelegate()->paint(&painter, option, model()->index(row, 0));
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_active) finishAnimation();
        QListWidget::mousePressEvent(event);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        if (m_active) finishAnimation();
        QListWidget::wheelEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (m_active) finishAnimation();
        QListWidget::keyPressEvent(event);
    }

private:
    QRectF finalRowRect(int row) const
    {
        const QRect rect = visualItemRect(item(row));
        if (!rect.isEmpty())
            return QRectF(rect);
        const QSize hint = item(row)->sizeHint();
        return QRectF(0, row * hint.height(), viewport()->width(),
                      hint.height() > 0 ? hint.height() : fontMetrics().height() + 12);
    }

    QRectF rectAt(int stableId) const
    {
        const QRectF start = m_startRects.value(stableId);
        const QRectF end = m_endRects.value(stableId, start);
        return QRectF(start.x() + (end.x() - start.x()) * m_progress,
                      start.y() + (end.y() - start.y()) * m_progress,
                      start.width() + (end.width() - start.width()) * m_progress,
                      start.height() + (end.height() - start.height()) * m_progress);
    }

    void publishState()
    {
        setProperty("rankingAnimationActive", m_active);
        setProperty("rankingAnimationProgress", m_progress);
        setProperty("rankingAnimationDurationMs", m_lastDurationMs);
        QVariantMap rects;
        for (int row = 0; row < count(); ++row) {
            const int stableId = item(row)->data(Qt::UserRole).toInt();
            const QRectF current = m_active && m_endRects.contains(stableId)
                ? rectAt(stableId) : finalRowRect(row);
            rects.insert(QString::number(stableId), current);
        }
        setProperty("rankingRowRects", rects);
    }

    QVariantAnimation *m_animation = nullptr;
    QHash<int, QRectF> m_startRects;
    QHash<int, QRectF> m_endRects;
    qreal m_progress = 1.0;
    int m_lastDurationMs = 0;
    bool m_active = false;
};

class StatisticsChart final : public QWidget
{
public:
    enum class Type { Message, Bars, Histogram, Pie, Bubbles, Line, BirthplaceMap };
    explicit StatisticsChart(ThemeService &themes, QWidget *parent = nullptr,
                             std::function<void(qint64)> openActress = {})
        : QWidget(parent), m_themes(themes), m_openActress(std::move(openActress))
    {
        setMinimumSize(340, 336);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        connect(&m_themes, &ThemeService::themeChanged, this, [this] { update(); });
        connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
                [this](motion::MotionLevel level) {
            if (level == motion::MotionLevel::Full) return;
            if (m_barAnimating || (m_barAnimation != nullptr
                && m_barAnimation->state() == QAbstractAnimation::Running))
                finishBarAnimation();
            if (m_mapAnimating || (m_mapAnimation != nullptr
                && m_mapAnimation->state() == QAbstractAnimation::Running))
                finishMapAnimation();
        });
    }

    void setHeading(const QString &title, const QString &description, bool visible = true)
    {
        m_title = title;
        m_description = description;
        m_headingVisible = visible;
        setAccessibleName(title);
        setAccessibleDescription(description);
    }

    void message(const QString &text)
    {
        m_message = text;
        showChart(Type::Message);
    }

    void bars(QVector<ChartValue> values, bool horizontal = false)
    {
        const bool wasBars = m_type == Type::Bars;
        const bool sameLayout = wasBars && horizontal == m_horizontal
            && values.size() == m_values.size()
            && std::equal(values.cbegin(), values.cend(), m_values.cbegin(),
                          [](const ChartValue &a, const ChartValue &b) { return a.label == b.label; });
        QVector<qreal> current;
        if (wasBars) {
            current = m_barAnimating ? m_barDrawnValues : targetBarValues();
            if (current.size() != m_values.size())
                current = targetBarValues();
        }
        const bool hadData = wasBars && !m_values.isEmpty();
        const qreal oldMaximum = !m_values.isEmpty()
            ? std::max_element(m_values.cbegin(), m_values.cend(),
                               [](const auto &a, const auto &b) { return a.value < b.value; })->value
            : 0.0;
        m_values = std::move(values);
        m_horizontal = horizontal;
        if (wasBars && m_barAnimation != nullptr
            && m_barAnimation->state() == QAbstractAnimation::Running)
            m_barAnimation->stop();
        m_barAnimating = false;
        m_barFade = false;
        m_barProgress = 1.0;
        m_lastBarDuration = 0;
        m_barDrawnValues = targetBarValues();
        if (m_values.isEmpty()) {
            m_barFromValues.clear();
            showChart(Type::Bars, 336);
            return;
        }
        const QVector<qreal> newTargets = targetBarValues();
        bool unchanged = hadData && sameLayout && current.size() == newTargets.size();
        if (unchanged) {
            for (qsizetype i = 0; i < newTargets.size(); ++i) {
                if (std::abs(current.at(i) - newTargets.at(i)) > 1e-9) {
                    unchanged = false;
                    break;
                }
            }
        }
        bool animateInterpolate = false;
        bool animateFade = false;
        if (!unchanged && hadData && motion::Motion::isFull()) {
            const qreal newMaximum = std::max_element(m_values.cbegin(), m_values.cend(),
                [](const auto &a, const auto &b) { return a.value < b.value; })->value;
            const bool sameScale = qFuzzyCompare(countScale(oldMaximum), countScale(newMaximum));
            if (sameLayout && sameScale) animateInterpolate = true;
            else animateFade = true;
        } else if (!unchanged && hadData && motion::Motion::isReduced()) {
            animateFade = true;
        }
        if (animateInterpolate) {
            m_barFromValues = current;
            m_barDrawnValues = sampledBarValues(0.0);
            m_barProgress = 0.0;
            m_lastBarDuration = 180;
            m_barAnimating = true;
        } else if (animateFade) {
            m_barFromValues = targetBarValues();
            m_barFade = true;
            m_barDrawnValues = targetBarValues();
            m_barProgress = 0.0;
            m_lastBarDuration = motion::Motion::isFull() ? 180 : motion::Motion::feedbackDuration(180);
            m_barAnimating = true;
        }
        showChart(Type::Bars, horizontal ? chartHeaderBottom + 34 + 26 * m_values.size() : 336);
        if (m_barAnimating) {
            if (m_lastBarDuration <= 0) {
                applyBarProgress(1.0);
                finishBarAnimation();
            } else {
                ensureBarAnimation();
                m_barAnimation->stop();
                m_barAnimation->setDuration(m_lastBarDuration);
                m_barAnimation->start();
                publishState();
            }
        }
    }

    void histogram(QVector<WeightedChartValue> values, QString unit,
                   int bins, qreal bandwidth, qreal minimum = 0, qreal maximum = 0)
    {
        m_histogramMinimum = minimum;
        m_histogramMaximum = maximum;
        values.erase(std::remove_if(values.begin(), values.end(),
                                    [=](const auto &value) {
                                        return !std::isfinite(value.value)
                                               || (maximum > minimum
                                                   && (value.value < minimum || value.value > maximum));
                                    }), values.end());
        m_weighted = std::move(values);
        m_unit = std::move(unit);
        m_bins = bins;
        m_bandwidth = bandwidth;
        showChart(Type::Histogram);
    }

    void pie(QVector<ChartValue> values)
    {
        m_values = std::move(values);
        showChart(Type::Pie, chartHeaderBottom + 42 + pieLabelRowHeight * m_values.size());
    }

    void bubbles(QVector<WaistHipChartValue> values)
    {
        m_bubbles = std::move(values);
        showChart(Type::Bubbles);
    }

    void line(const QVector<QDate> &dates)
    {
        m_dates.clear();
        for (const auto &date : dates)
            ++m_dates[date];
        m_dateCount = dates.size();
        showChart(Type::Line);
    }

    void setupBirthplaceSidebar(QWidget *sidebar, std::function<void()> prefectureChanged)
    {
        m_prefectureChanged = std::move(prefectureChanged);
        auto *layout = new QVBoxLayout(sidebar);
        layout->setContentsMargins(Spacing::inset(Spacing::M));
        layout->setSpacing(Spacing::ControlGap);

        m_resetMap = new DesignButton(QCoreApplication::translate("Darkeye", "复位地图视角"), sidebar);
        connect(m_resetMap, &QPushButton::clicked, this, [this] {
            m_mapView = {};
            updateMapHover(mapFromGlobal(QCursor::pos()));
            publishState();
            update();
        });
        layout->addWidget(m_resetMap);

        m_mapSummary = new DesignLabel({}, sidebar);
        m_mapSummary->setWordWrap(true);
        layout->addWidget(m_mapSummary);

        const auto addList = [layout, sidebar](const QString &name) {
            auto *list = new TokenListWidget(sidebar);
            list->setAccessibleName(name);
            list->setAlternatingRowColors(true);
            list->setUniformItemSizes(true);
            list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            list->setMinimumSize(0, 0);
            layout->addWidget(list, 1);
            return list;
        };
        const auto rankingTitle = QCoreApplication::translate("Darkeye", "地区排名");
        layout->addWidget(new DesignLabel(rankingTitle, sidebar));
        auto *rankingList = new AnimatedRankingList(sidebar);
        rankingList->setAccessibleName(rankingTitle);
        rankingList->setAlternatingRowColors(true);
        rankingList->setUniformItemSizes(true);
        rankingList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        rankingList->setMinimumSize(0, 0);
        layout->addWidget(rankingList, 1);
        m_ranking = rankingList;
        m_detailHeading = new DesignLabel({}, sidebar);
        layout->addWidget(m_detailHeading);
        m_detailStatus = new DesignLabel({}, sidebar);
        m_detailStatus->setWordWrap(true);
        layout->addWidget(m_detailStatus);
        m_people = addList({});
        m_people->viewport()->setCursor(Qt::PointingHandCursor);

        connect(m_ranking, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
            if (item)
                selectPrefecture(item->data(Qt::UserRole).toInt());
        });
        const auto openPerson = [this](const QListWidgetItem *item) {
            if (item && m_openActress)
                m_openActress(item->data(Qt::UserRole).toLongLong());
        };
        connect(m_people, &QListWidget::itemClicked, this, openPerson);
        auto *openShortcut = new QShortcut(m_people);
        openShortcut->setKeys({QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)});
        openShortcut->setContext(Qt::WidgetShortcut);
        connect(openShortcut, &QShortcut::activated, this, [this, openPerson] {
            openPerson(m_people->currentItem());
        });
    }

    [[nodiscard]] QSet<qint64> selectedActressIds() const
    {
        if (m_selectedPrefecture < 0)
            return {};
        const auto &ids = m_prefectures.at(m_selectedPrefecture).actressIds;
        return QSet<qint64>(ids.cbegin(), ids.cend());
    }

    void birthplaceError(const QString &error)
    {
        m_resetMap->setEnabled(false);
        m_mapSummary->clear();
        m_ranking->clear();
        static_cast<AnimatedRankingList *>(m_ranking)->finishAnimation();
        m_hoveredPrefecture = -1;
        m_selectedPrefecture = -1;
        unsetCursor();
        updatePrefectureDetails();
        message(error);
    }

    void birthplaceMap(const QVector<ActressBirthplace> &birthplaces, QSqlDatabase database)
    {
        if (m_prefectures.isEmpty()) {
            m_prefectures = loadPrefectures();
            if (m_prefectures.isEmpty()) {
                birthplaceError(QCoreApplication::translate("Darkeye", "地图资源加载失败"));
                return;
            }
            for (const auto &prefecture : std::as_const(m_prefectures)) {
                m_mapBounds = m_mapBounds.united(prefecture.boundary.boundingRect());
            }
        }
        for (auto &prefecture : m_prefectures)
            prefecture.actressIds.clear();
        m_birthplaceDatabase = std::move(database);
        int missing = 0;
        int unassigned = 0;
        int mapped = 0;
        m_largestPrefecture = 0;
        static const QSet<QString> unknownPlaces{
            QStringLiteral("不明"), QStringLiteral("未知"), QStringLiteral("不详"),
            QStringLiteral("不詳"), QStringLiteral("非公開"), QStringLiteral("非公开"),
            QStringLiteral("未公開"), QStringLiteral("未公开"),
            QStringLiteral("未填写"), QStringLiteral("未填寫"), QStringLiteral("-"),
        };
        for (const auto &birthplace : birthplaces) {
            const QString place = normalizedBirthplace(birthplace.birthplace);
            if (place.isEmpty() || unknownPlaces.contains(place)) {
                ++missing;
                continue;
            }
            const QString code = prefectureCodeForPlace(place, m_prefectures);
            if (code.isEmpty()) {
                ++unassigned;
                continue;
            }
            auto &ids = m_prefectures[code.toInt() - 1].actressIds;
            ids.append(birthplace.actressId);
            m_largestPrefecture = qMax(m_largestPrefecture, ids.size());
            ++mapped;
        }
        const QVector<qreal> targetCounts = [this] {
            QVector<qreal> counts;
            counts.reserve(m_prefectures.size());
            for (const auto &prefecture : std::as_const(m_prefectures))
                counts.append(prefecture.actressIds.size());
            return counts;
        }();
        const bool hadColorBaseline = m_mapTargetCounts.size() == targetCounts.size();
        QVector<qreal> previousCounts;
        if (hadColorBaseline)
            previousCounts = m_mapAnimating ? m_mapDisplayCounts : m_mapTargetCounts;
        else
            previousCounts = targetCounts;
        if (previousCounts.size() != targetCounts.size())
            previousCounts = targetCounts;
        m_mapFromCounts = previousCounts;
        m_mapTargetCounts = targetCounts;
        m_mapDisplayCounts = previousCounts;
        m_mapProgress = 0.0;
        m_mapAnimating = false;
        m_lastMapDuration = 0;
        const bool mapColorsChanged = hadColorBaseline && previousCounts != targetCounts;
        if (mapColorsChanged && motion::Motion::isFull()) {
            m_lastMapDuration = 200;
            m_mapAnimating = true;
        } else if (mapColorsChanged && motion::Motion::isReduced()) {
            m_lastMapDuration = motion::Motion::feedbackDuration(200);
            m_mapAnimating = true;
        } else {
            m_mapProgress = 1.0;
            m_mapDisplayCounts = targetCounts;
        }
        const QLocale locale;
        const QString summary = QCoreApplication::translate("Darkeye", "已定位 %1 / %2 人 · 未知或未公开 %3 · 其他或未识别 %4")
            .arg(locale.toString(mapped), locale.toString(birthplaces.size()),
                 locale.toString(missing), locale.toString(unassigned));
        setAccessibleDescription(m_description + QStringLiteral(" · ") + summary);
        QString displaySummary = summary;
        m_mapSummary->setText(displaySummary.replace(QStringLiteral(" · "), QStringLiteral("\n")));
        m_resetMap->setEnabled(true);

        QList<int> ranked;
        for (int index = 0; index < m_prefectures.size(); ++index) {
            if (!m_prefectures[index].actressIds.isEmpty())
                ranked.append(index);
        }
        std::stable_sort(ranked.begin(), ranked.end(), [this](int left, int right) {
            return m_prefectures[left].actressIds.size() > m_prefectures[right].actressIds.size();
        });
        auto *rankingList = static_cast<AnimatedRankingList *>(m_ranking);
        const QHash<int, QRectF> oldRects = rankingList->currentRowRects();
        QList<int> oldOrder;
        for (int row = 0; row < m_ranking->count(); ++row)
            oldOrder.append(m_ranking->item(row)->data(Qt::UserRole).toInt());
        {
            const QSignalBlocker blocker(m_ranking);
            m_ranking->clear();
            for (int index : ranked) {
                const QString label = prefectureLabel(m_prefectures[index]);
                auto *item = new QListWidgetItem(label, m_ranking);
                item->setToolTip(label);
                item->setData(Qt::UserRole, index);
                if (index == m_selectedPrefecture)
                    m_ranking->setCurrentItem(item);
            }
        }
        rankingList->beginRowTransition(oldRects, oldOrder);
        setMouseTracking(true);
        updatePrefectureDetails();
        showChart(Type::BirthplaceMap);
        if (m_mapAnimating) {
            if (m_lastMapDuration <= 0) {
                finishMapAnimation();
            } else {
                ensureMapAnimation();
                m_mapAnimation->stop();
                m_mapAnimation->setDuration(m_lastMapDuration);
                m_mapAnimation->start();
                publishState();
            }
        }
    }

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip && m_type == Type::BirthplaceMap && !m_panPress) {
            const auto &help = *static_cast<QHelpEvent *>(event);
            if (const auto *prefecture = prefectureAt(help.pos())) {
                QToolTip::showText(help.globalPos(), prefectureLabel(*prefecture), this);
            } else {
                QToolTip::hideText();
                event->ignore();
            }
            return true;
        }
        if (event->type() == QEvent::ToolTip && m_type == Type::Bars && !m_values.isEmpty()) {
            const auto &help = *static_cast<QHelpEvent *>(event);
            const QRectF area = barPlot();
            const qreal step = m_horizontal ? qMin<qreal>(36, area.height() / m_values.size())
                                            : area.width() / m_values.size();
            const qreal offset = m_horizontal ? help.pos().y() - area.top()
                                              : help.pos().x() - area.left();
            if (offset >= 0 && offset < step * m_values.size()
                && (m_horizontal || area.contains(help.pos()))) {
                const auto &value = m_values.at(static_cast<qsizetype>(offset / step));
                QToolTip::showText(help.globalPos(), QStringLiteral("%1 · %2").arg(
                                       value.label, QLocale().toString(qRound64(value.value))), this);
            } else {
                QToolTip::hideText();
                event->ignore();
            }
            return true;
        }
        return QWidget::event(event);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        const qreal steps = !event->pixelDelta().isNull()
            ? event->pixelDelta().y() / 60.0 : event->angleDelta().y() / 120.0;
        if (!isInsideMap(event->position()) || steps == 0) {
            QWidget::wheelEvent(event);
            return;
        }
        auto &view = m_mapView;
        const qreal zoom = qBound(qreal(1), view.zoom * std::pow(1.25, steps), qreal(16));
        const QPointF anchor = event->position() - mapViewport().center();
        view.offset = anchor + (view.offset - anchor) * (zoom / view.zoom);
        view.zoom = zoom;
        constrainMapView();
        updateMapHover(event->position());
        publishState();
        QToolTip::hideText();
        update();
        event->accept();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && isInsideMap(event->position())) {
            m_panPress = PanPress{event->position(), m_mapView.offset};
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_panPress) {
            if (m_type == Type::BirthplaceMap)
                updateMapHover(event->position());
            QWidget::mouseMoveEvent(event);
            return;
        }
        auto &pan = *m_panPress;
        const QPointF delta = event->position() - pan.position;
        if (pan.dragging || delta.manhattanLength() >= QApplication::startDragDistance()) {
            pan.dragging = true;
            m_hoveredPrefecture = -1;
            setCursor(Qt::ClosedHandCursor);
            m_mapView.offset = pan.offset + delta;
            constrainMapView();
            publishState();
            QToolTip::hideText();
            update();
        }
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_panPress && event->button() == Qt::LeftButton) {
            const auto pan = *m_panPress;
            m_panPress.reset();
            updateMapHover(event->position());
            if (!pan.dragging && isInsideMap(event->position()))
                selectPrefecture(m_hoveredPrefecture);
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        if (!m_panPress) {
            m_hoveredPrefecture = -1;
            unsetCursor();
            publishState();
            update();
        }
        QWidget::leaveEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const ThemeTokens tokens = m_themes.currentTokens();
        if (m_type == Type::BirthplaceMap) {
            p.fillRect(rect(), QColor(tokens.pageBackground));
        } else {
            p.setPen(QColor(tokens.border));
            p.setBrush(QColor(tokens.background));
            p.drawPath(chamferPath(QRectF(rect()).adjusted(.5, .5, -.5, -.5)));
        }

        if (m_headingVisible)
            paintHeading(p);
        if (m_type == Type::Message || isEmpty()) {
            p.setPen(secondaryTextColor());
            p.drawText(rect().adjusted(20, m_headingVisible ? chartHeaderBottom + 2 : 20, -20, -20),
                       Qt::AlignCenter,
                       m_type == Type::Message ? m_message : QCoreApplication::translate("Darkeye", "当前范围暂无数据"));
            return;
        }
        switch (m_type) {
        case Type::Bars: paintBars(p); break;
        case Type::Histogram: paintHistogram(p); break;
        case Type::Pie: paintPie(p); break;
        case Type::Bubbles: paintBubbles(p); break;
        case Type::Line: paintLine(p); break;
        case Type::BirthplaceMap: paintBirthplaceMap(p); break;
        case Type::Message: break;
        }
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (m_type == Type::BirthplaceMap && !event->size().isEmpty()) {
            constrainMapView();
            updateMapHover(mapFromGlobal(QCursor::pos()));
        }
    }

private:
    void paintHeading(QPainter &p)
    {
        p.save();
        const auto tokens = m_themes.currentTokens();
        p.setPen(QColor(tokens.text));
        QFont heading = font();
        heading.setPixelSize(21);
        heading.setWeight(QFont::DemiBold);
        p.setFont(heading);
        constexpr int inset = 20;
        const QFontMetrics titleMetrics = p.fontMetrics();
        const int baseline = (chartHeaderBottom + titleMetrics.ascent() - titleMetrics.descent()) / 2;
        p.drawText(inset, baseline, m_title);

        const int descriptionX = inset + titleMetrics.horizontalAdvance(m_title) + 14;
        const int descriptionWidth = width() - inset - descriptionX;
        if (descriptionWidth > 0) {
            p.setFont(font());
            p.setPen(secondaryTextColor());
            p.drawText(descriptionX, baseline,
                       p.fontMetrics().elidedText(m_description, Qt::ElideRight, descriptionWidth));
        }
        p.setPen(QColor(tokens.border));
        p.drawLine(inset, chartHeaderBottom, width() - inset, chartHeaderBottom);
        p.restore();
    }

    void showChart(Type type, qsizetype minimumHeight = 336)
    {
        if (m_type == Type::BirthplaceMap && type != Type::BirthplaceMap)
            stopMapAnimation();
        if (m_type == Type::Bars && type != Type::Bars)
            stopBarAnimation();
        m_type = type;
        setMinimumHeight(qMax<qsizetype>(336, minimumHeight));
        publishState();
        update();
    }

    // Stable view-model state for accessibility, tests and automation. It
    // mirrors the data the paint routines consume instead of sampling pixels.
    void publishState()
    {
        qsizetype points = 0;
        switch (m_type) {
        case Type::Bars:
        case Type::Pie: points = m_values.size(); break;
        case Type::Histogram: points = m_weighted.size(); break;
        case Type::Bubbles: points = m_bubbles.size(); break;
        case Type::Line: points = m_dateCount; break;
        case Type::BirthplaceMap:
            for (const auto &prefecture : std::as_const(m_prefectures))
                if (!prefecture.actressIds.isEmpty()) ++points;
            break;
        case Type::Message: break;
        }
        setProperty("chartType", static_cast<int>(m_type));
        setProperty("chartPoints", points);
        setProperty("chartEmpty", isEmpty());
        setProperty("chartMessage", m_type == Type::Message ? m_message : QString());
        setProperty("mapZoom", m_mapView.zoom);
        setProperty("mapOffset", m_mapView.offset);
        setProperty("mapHoveredPrefecture", m_hoveredPrefecture);
        setProperty("mapSelectedPrefecture", m_selectedPrefecture);
        setProperty("histogramBins", m_type == Type::Histogram ? m_bins : 0);
        qreal percentileLow = qQNaN();
        qreal percentileHigh = qQNaN();
        if (m_type == Type::Histogram && !m_weighted.isEmpty()) {
            // Matches the weighted percentile interpolation used for the
            // painted dashed 5% / 95% reference lines.
            auto sortedValues = m_weighted;
            std::stable_sort(sortedValues.begin(), sortedValues.end(),
                             [](const auto &a, const auto &b) { return a.value < b.value; });
            qreal totalWeight = 0;
            for (const auto &value : std::as_const(sortedValues)) totalWeight += value.weight;
            const auto percentile = [&](qreal fraction) {
                const qreal target = fraction * totalWeight;
                qreal cumulativeWeight = 0;
                for (qsizetype i = 0; i < sortedValues.size(); ++i) {
                    const qreal previousWeight = cumulativeWeight;
                    cumulativeWeight += sortedValues[i].weight;
                    if (cumulativeWeight >= target) {
                        if (i == 0 || cumulativeWeight == previousWeight)
                            return sortedValues[i].value;
                        return sortedValues[i - 1].value
                            + (target - previousWeight) / (cumulativeWeight - previousWeight)
                                  * (sortedValues[i].value - sortedValues[i - 1].value);
                    }
                }
                return sortedValues.last().value;
            };
            percentileLow = percentile(0.05);
            percentileHigh = percentile(0.95);
        }
        setProperty("histogramPercentileLow", percentileLow);
        setProperty("histogramPercentileHigh", percentileHigh);
        setProperty("chartBarProgress", m_barProgress);
        setProperty("chartBarAnimating", m_barAnimating);
        setProperty("chartBarFade", m_barFade);
        setProperty("chartBarDurationMs", m_lastBarDuration);
        QVariantList barDrawn;
        for (const qreal value : m_barDrawnValues)
            barDrawn.append(value);
        setProperty("chartBarDrawnValues", barDrawn);
        setProperty("mapColorProgress", m_mapProgress);
        setProperty("mapColorAnimating", m_mapAnimating);
        setProperty("mapColorDurationMs", m_lastMapDuration);
        QVariantList displayCounts;
        for (const qreal value : m_mapDisplayCounts)
            displayCounts.append(value);
        setProperty("mapDisplayCounts", displayCounts);
    }

    bool isEmpty() const
    {
        switch (m_type) {
        case Type::Bars:
        case Type::Pie: return m_values.isEmpty();
        case Type::Histogram: return m_weighted.isEmpty();
        case Type::Bubbles: return m_bubbles.isEmpty();
        case Type::Line: return m_dates.isEmpty();
        case Type::BirthplaceMap: return m_prefectures.isEmpty();
        case Type::Message: return true;
        }
        return true;
    }

    QColor tint(const QString &foreground, qreal strength) const
    {
        const QColor source(foreground);
        const QColor background(m_themes.currentTokens().background);
        return QColor::fromRgbF(
            background.redF() + (source.redF() - background.redF()) * strength,
            background.greenF() + (source.greenF() - background.greenF()) * strength,
            background.blueF() + (source.blueF() - background.blueF()) * strength);
    }

    QColor primaryTint(qreal strength) const
    {
        return tint(m_themes.currentTokens().primary, strength);
    }

    QColor secondaryTextColor() const
    {
        return tint(m_themes.currentTokens().text, .72);
    }

    struct MapView {
        qreal zoom = 1;
        QPointF offset;
    };

    struct PanPress {
        QPointF position;
        QPointF offset;
        bool dragging = false;
    };

    QRectF mapViewport() const
    {
        return QRectF(rect());
    }

    bool isInsideMap(const QPointF &point) const
    {
        return m_type == Type::BirthplaceMap && mapViewport().contains(point);
    }

    qreal mapFitScale() const
    {
        const auto viewport = mapViewport();
        const qreal inset = std::min({qreal(8), viewport.width() / 4, viewport.height() / 4});
        return qMin((viewport.width() - 2 * inset) / m_mapBounds.width(),
                    (viewport.height() - 2 * inset) / m_mapBounds.height());
    }

    QTransform mapTransform(const QPointF &offset) const
    {
        const auto viewport = mapViewport();
        const auto center = viewport.center() + offset;
        const qreal scale = mapFitScale() * m_mapView.zoom;
        QTransform transform;
        transform.translate(center.x(), center.y());
        transform.scale(scale, scale);
        transform.translate(-m_mapBounds.center().x(), -m_mapBounds.center().y());
        return transform;
    }

    void constrainMapView()
    {
        const auto viewport = mapViewport();
        const auto bounds = mapTransform({}).mapRect(m_mapBounds);
        const qreal horizontalTravel = qMax<qreal>(0, (bounds.width() - viewport.width()) / 2);
        const qreal verticalTravel = qMax<qreal>(0, (bounds.height() - viewport.height()) / 2);
        auto &offset = m_mapView.offset;
        offset.setX(qBound(-horizontalTravel, offset.x(), horizontalTravel));
        offset.setY(qBound(-verticalTravel, offset.y(), verticalTravel));
    }

    const Prefecture *prefectureAt(const QPointF &point) const
    {
        if (!isInsideMap(point)) return nullptr;
        const QPointF mapPoint = mapTransform(m_mapView.offset).inverted().map(point);
        for (const auto &prefecture : m_prefectures) {
            if (prefecture.boundary.boundingRect().contains(mapPoint)
                && prefecture.boundary.contains(mapPoint))
                return &prefecture;
        }
        return nullptr;
    }

    QString prefectureLabel(const Prefecture &prefecture) const
    {
        return QCoreApplication::translate("Darkeye", "%1 · %2 人")
            .arg(prefecture.name, QLocale().toString(prefecture.actressIds.size()));
    }

    void updateMapHover(const QPointF &point)
    {
        const auto *prefecture = prefectureAt(point);
        const int index = prefecture ? prefecture->code.toInt() - 1 : -1;
        if (index >= 0)
            setCursor(Qt::PointingHandCursor);
        else
            unsetCursor();
        if (m_hoveredPrefecture != index) {
            m_hoveredPrefecture = index;
            publishState();
            update();
        }
    }

    void selectPrefecture(int index)
    {
        if (m_selectedPrefecture == index)
            return;
        m_selectedPrefecture = index;
        {
            const QSignalBlocker blocker(m_ranking);
            m_ranking->setCurrentRow(-1);
            for (int row = 0; row < m_ranking->count(); ++row) {
                if (m_ranking->item(row)->data(Qt::UserRole).toInt() == index) {
                    m_ranking->setCurrentRow(row);
                    break;
                }
            }
        }
        updatePrefectureDetails();
        publishState();
        update();
        m_prefectureChanged();
    }

    void updatePrefectureDetails()
    {
        m_people->clear();
        m_people->hide();
        m_detailStatus->show();
        if (m_selectedPrefecture < 0) {
            m_detailHeading->setText(QCoreApplication::translate("Darkeye", "地区详情"));
            m_detailStatus->setText(QCoreApplication::translate("Darkeye", "在地图或排名中选择地区"));
            return;
        }

        const auto &prefecture = m_prefectures[m_selectedPrefecture];
        const QString heading = prefectureLabel(prefecture);
        m_detailHeading->setText(heading);
        m_people->setAccessibleName(heading);

        PersonSearch search;
        search.includedIds = prefecture.actressIds;
        search.restrictToIncludedIds = true;
        search.limit = static_cast<int>(prefecture.actressIds.size());
        search.interfaceLocale = settings::activeInterfaceLocale();
        QString error;
        const auto people = prefecture.actressIds.isEmpty() ? QList<PersonSummary>{}
            : PersonRepository(m_birthplaceDatabase).search(search, &error);
        if (people.isEmpty()) {
            m_detailStatus->setText(error.isEmpty()
                ? QCoreApplication::translate("Darkeye", "当前范围暂无数据")
                : QCoreApplication::translate("Darkeye", "图表数据加载失败"));
            return;
        }

        m_detailStatus->hide();
        m_people->show();
        const int rowHeight = m_people->fontMetrics().height() + 12;
        for (const auto &person : people) {
            auto *item = new QListWidgetItem(person.name, m_people);
            item->setToolTip(person.name);
            item->setData(Qt::UserRole, person.id);
            item->setSizeHint(QSize(0, rowHeight));
        }
        m_people->sortItems();
        m_people->setCurrentRow(0);
    }

    void paintBirthplaceMap(QPainter &p)
    {
        const auto tokens = m_themes.currentTokens();
        const auto colorFor = [this, &tokens](qreal count) {
            return count <= 0 ? tint(tokens.text, .09)
                              : primaryTint(.26 + .74 * std::sqrt(count / qMax<qsizetype>(1, m_largestPrefecture)));
        };
        p.setPen(QPen(QColor(tokens.text), .55));
        const auto transform = mapTransform(m_mapView.offset);
        for (qsizetype index = 0; index < m_prefectures.size(); ++index) {
            const auto &prefecture = m_prefectures.at(index);
            const qreal count = m_mapDisplayCounts.size() == m_prefectures.size()
                ? m_mapDisplayCounts.at(index) : qreal(prefecture.actressIds.size());
            p.setBrush(colorFor(count));
            p.drawPath(transform.map(prefecture.boundary));
        }

        const auto outline = [&](int index, const QColor &color, qreal width) {
            if (index >= 0)
                p.strokePath(transform.map(m_prefectures[index].boundary),
                             QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        };
        outline(m_hoveredPrefecture, QColor(tokens.text), 2);
        outline(m_selectedPrefecture, QColor(tokens.background), 5);
        outline(m_selectedPrefecture, QColor(tokens.primary), 3);

        constexpr int inset = 12;
        constexpr int padding = 10;
        constexpr int rowGap = 6;
        const QFontMetrics metrics = p.fontMetrics();
        const QString attribution = QStringLiteral("© MLIT N03 (2026) · CC BY 4.0");
        const QString maximumLabel = QCoreApplication::translate("Darkeye", "%1 人")
                                         .arg(QLocale().toString(m_largestPrefecture));
        const int legendWidth = m_largestPrefecture > 0
            ? 129 + metrics.horizontalAdvance(maximumLabel) : 30;
        const int textWidth = qMax(1, qMin(width() - 2 * (inset + padding),
            qMax(legendWidth, metrics.horizontalAdvance(attribution))));
        const int legendHeight = qMax(12, metrics.height());
        const int panelHeight = 2 * padding + legendHeight + metrics.height() + rowGap;
        const int panelWidth = textWidth + 2 * padding;
        const QRect panel(width() - inset - panelWidth, height() - inset - panelHeight,
                          panelWidth, panelHeight);
        QColor panelBackground(tokens.background);
        panelBackground.setAlphaF(.94);
        p.setPen(QColor(tokens.border));
        p.setBrush(panelBackground);
        p.drawPath(chamferPath(QRectF(panel)));

        const int x = panel.left() + padding;
        const int legendTop = panel.top() + padding;
        const int legendY = legendTop + (legendHeight - 12) / 2;
        p.setPen(secondaryTextColor());
        p.drawText(QRect(x, legendTop, 14, legendHeight), Qt::AlignVCenter, QStringLiteral("0"));
        p.fillRect(QRect(x + 14, legendY, 16, 12), colorFor(0));
        if (m_largestPrefecture > 0) {
            for (int i = 1; i <= 5; ++i) {
                const qreal fraction = i / 5.0;
                p.fillRect(QRect(x + 25 + i * 16, legendY, 16, 12),
                           colorFor(m_largestPrefecture * fraction * fraction));
            }
            p.drawText(QRect(x + 129, legendTop, qMax(0, textWidth - 129), legendHeight),
                       Qt::AlignVCenter, maximumLabel);
        }
        p.drawText(QRect(x, legendTop + legendHeight + rowGap, textWidth, metrics.height()),
                   Qt::AlignVCenter, attribution);

        QVector<QRectF> occupied{QRectF(panel).adjusted(-4, -4, 4, 4)};
        const auto drawLabel = [&](int index) {
            if (index < 0)
                return;
            const auto &prefecture = m_prefectures[index];
            const QPointF anchor = transform.map(prefecture.labelAnchor);
            QRectF label(QPointF(), QSizeF(metrics.horizontalAdvance(prefecture.name) + 8,
                                           metrics.height() + 2));
            label.moveCenter(anchor);
            if (!mapViewport().contains(label)
                || std::any_of(occupied.cbegin(), occupied.cend(),
                               [&](const QRectF &other) { return other.intersects(label); }))
                return;
            occupied.append(label.adjusted(-2, -2, 2, 2));
            p.fillRect(label, panelBackground);
            p.setPen(QColor(tokens.text));
            p.drawText(label, Qt::AlignCenter, prefecture.name);
        };
        drawLabel(m_selectedPrefecture);
        if (m_hoveredPrefecture != m_selectedPrefecture)
            drawLabel(m_hoveredPrefecture);
    }

    QVector<qreal> targetBarValues() const
    {
        QVector<qreal> result;
        result.reserve(m_values.size());
        for (const auto &value : m_values)
            result.append(value.value);
        return result;
    }

    QVector<qreal> sampledBarValues(qreal progress) const
    {
        QVector<qreal> result;
        result.reserve(m_values.size());
        for (qsizetype i = 0; i < m_values.size(); ++i) {
            const qreal from = m_barFromValues.value(i, m_values.at(i).value);
            const qreal target = m_values.at(i).value;
            result.append(from + (target - from) * progress);
        }
        return result;
    }

    void ensureBarAnimation()
    {
        if (m_barAnimation != nullptr)
            return;
        m_barAnimation = new QVariantAnimation(this);
        m_barAnimation->setStartValue(0.0);
        m_barAnimation->setEndValue(1.0);
        m_barAnimation->setEasingCurve(QEasingCurve::Linear);
        connect(m_barAnimation, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
            if (!isVisible()) {
                m_barAnimation->stop();
                m_barProgress = 1.0;
                m_barDrawnValues = targetBarValues();
                m_barFade = false;
                m_barAnimating = false;
                publishState();
                update();
                return;
            }
            applyBarProgress(value.toReal());
        });
        connect(m_barAnimation, &QVariantAnimation::finished, this,
                [this] { finishBarAnimation(); });
    }

    void applyBarProgress(qreal progress)
    {
        m_barProgress = std::clamp(progress, 0.0, 1.0);
        if (!m_barFade)
            m_barDrawnValues = sampledBarValues(m_barProgress);
        publishState();
        update();
    }

    void finishBarAnimation()
    {
        if (m_barAnimation != nullptr
            && m_barAnimation->state() == QAbstractAnimation::Running)
            m_barAnimation->stop();
        m_barProgress = 1.0;
        m_barDrawnValues = targetBarValues();
        m_barFade = false;
        m_barAnimating = false;
        publishState();
        update();
    }

    void stopBarAnimation()
    {
        if (m_barAnimation != nullptr
            && m_barAnimation->state() == QAbstractAnimation::Running)
            m_barAnimation->stop();
        m_barAnimating = false;
        m_barFade = false;
        m_barProgress = 1.0;
        m_barDrawnValues = targetBarValues();
    }

    void ensureMapAnimation()
    {
        if (m_mapAnimation != nullptr)
            return;
        m_mapAnimation = new QVariantAnimation(this);
        m_mapAnimation->setStartValue(0.0);
        m_mapAnimation->setEndValue(1.0);
        m_mapAnimation->setEasingCurve(QEasingCurve::Linear);
        connect(m_mapAnimation, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
            if (!isVisible()) {
                m_mapAnimation->stop();
                m_mapProgress = 1.0;
                m_mapDisplayCounts = m_mapTargetCounts;
                m_mapAnimating = false;
                publishState();
                update();
                return;
            }
            applyMapProgress(value.toReal());
        });
        connect(m_mapAnimation, &QVariantAnimation::finished, this,
                [this] { finishMapAnimation(); });
    }

    void applyMapProgress(qreal progress)
    {
        m_mapProgress = std::clamp(progress, 0.0, 1.0);
        m_mapDisplayCounts.resize(m_mapTargetCounts.size());
        for (qsizetype i = 0; i < m_mapTargetCounts.size(); ++i) {
            const qreal from = m_mapFromCounts.value(i, m_mapTargetCounts.at(i));
            const qreal target = m_mapTargetCounts.at(i);
            m_mapDisplayCounts[i] = from + (target - from) * m_mapProgress;
        }
        publishState();
        update();
    }

    void finishMapAnimation()
    {
        if (m_mapAnimation != nullptr
            && m_mapAnimation->state() == QAbstractAnimation::Running)
            m_mapAnimation->stop();
        m_mapProgress = 1.0;
        m_mapDisplayCounts = m_mapTargetCounts;
        m_mapAnimating = false;
        publishState();
        update();
    }

    void stopMapAnimation()
    {
        if (m_mapAnimation != nullptr
            && m_mapAnimation->state() == QAbstractAnimation::Running)
            m_mapAnimation->stop();
        m_mapAnimating = false;
        m_mapProgress = 1.0;
        m_mapDisplayCounts = m_mapTargetCounts;
    }

    ThemeService &m_themes;
    std::function<void(qint64)> m_openActress;
    std::function<void()> m_prefectureChanged;
    QList<Prefecture> m_prefectures;
    QRectF m_mapBounds;
    MapView m_mapView;
    std::optional<PanPress> m_panPress;
    bool m_headingVisible = true;
    DesignButton *m_resetMap = nullptr;
    DesignLabel *m_mapSummary = nullptr;
    QListWidget *m_ranking = nullptr;
    DesignLabel *m_detailHeading = nullptr;
    DesignLabel *m_detailStatus = nullptr;
    QListWidget *m_people = nullptr;
    int m_hoveredPrefecture = -1;
    int m_selectedPrefecture = -1;
    QSqlDatabase m_birthplaceDatabase;
    qsizetype m_largestPrefecture = 0;
    QVariantAnimation *m_barAnimation = nullptr;
    QVector<qreal> m_barFromValues;
    QVector<qreal> m_barDrawnValues;
    qreal m_barProgress = 1.0;
    int m_lastBarDuration = 0;
    bool m_barAnimating = false;
    bool m_barFade = false;
    QVariantAnimation *m_mapAnimation = nullptr;
    QVector<qreal> m_mapFromCounts;
    QVector<qreal> m_mapDisplayCounts;
    QVector<qreal> m_mapTargetCounts;
    qreal m_mapProgress = 1.0;
    int m_lastMapDuration = 0;
    bool m_mapAnimating = false;

    void paintBubbles(QPainter &p)
    {
        const QRect canvas = rect();
        const QRect plot = canvas.adjusted(66, chartHeaderBottom + 44, -86, -66);
        const QRect colorBar(canvas.right() - 64, plot.top(), 12, plot.height());
        constexpr qreal colorMin = 0.55F;
        constexpr qreal colorMax = 0.85F;
        const QList<QColor> colors{QColor("#313695"), QColor("#4575B4"),
                                   QColor("#74ADD1"), QColor("#ABD9E9"),
                                   QColor("#E0F3F8"), QColor("#FFFFBF"),
                                   QColor("#FEE090"), QColor("#FDAE61"),
                                   QColor("#F46D43"), QColor("#D73027"),
                                   QColor("#A50026")};
        const auto colorFor = [&colors](qreal value)
        {
            const qreal ratio = qBound(0.0F, (value - colorMin) / (colorMax - colorMin), 1.0F);
            const qreal location = ratio * 10;
            const int index = qBound(0, static_cast<int>(std::floor(location)), 9);
            const qreal local = location - index;
            const QColor left = colors.at(index);
            const QColor right = colors.at(index + 1);
            return QColor(qRound(left.red() + (right.red() - left.red()) * local),
                          qRound(left.green() + (right.green() - left.green()) * local),
                          qRound(left.blue() + (right.blue() - left.blue()) * local));
        };
        qreal minWaist = m_bubbles.first().waist;
        qreal maxWaist = minWaist;
        qreal minHip = m_bubbles.first().hip;
        qreal maxHip = minHip;
        qreal maxWeight = 1;
        for (const auto &point : m_bubbles) {
            minWaist = qMin(minWaist, point.waist); maxWaist = qMax(maxWaist, point.waist);
            minHip = qMin(minHip, point.hip); maxHip = qMax(maxHip, point.hip);
            maxWeight = qMax(maxWeight, point.weight);
        }
        constexpr qreal gridSpacing = 5.0F;
        const qreal minWaistGrid = std::floor(minWaist / gridSpacing) * gridSpacing;
        const qreal maxWaistGrid = qMax(
            minWaistGrid + gridSpacing,
            std::ceil(maxWaist / gridSpacing) * gridSpacing);
        const qreal minHipGrid = std::floor(minHip / gridSpacing) * gridSpacing;
        const qreal maxHipGrid = qMax(
            minHipGrid + gridSpacing,
            std::ceil(maxHip / gridSpacing) * gridSpacing);
        const qreal waistSpan = maxWaistGrid - minWaistGrid;
        const qreal hipSpan = maxHipGrid - minHipGrid;
        axes(p, plot, QCoreApplication::translate("Darkeye", "腰围 (cm)"), QCoreApplication::translate("Darkeye", "臀围 (cm)"));
        p.setPen(QPen(QColor(m_themes.currentTokens().border), 1));
        for (qreal waist = minWaistGrid; waist <= maxWaistGrid; waist += gridSpacing) {
            const qreal x = plot.left() + (waist - minWaistGrid) / waistSpan * plot.width();
            p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        }
        for (qreal hip = minHipGrid; hip <= maxHipGrid; hip += gridSpacing) {
            const qreal y = plot.bottom() - (hip - minHipGrid) / hipSpan * plot.height();
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
        p.setFont(QFont(p.font().family(), 8)); p.setPen(QColor(m_themes.currentTokens().text));
        for (qreal waist = minWaistGrid; waist <= maxWaistGrid; waist += gridSpacing) {
            const qreal x = plot.left() + (waist - minWaistGrid) / waistSpan * plot.width();
            p.drawText(QRectF(x - 28, plot.bottom() + 6, 56, 18), Qt::AlignCenter,
                       QString::number(waist, 'f', 0));
        }
        for (qreal hip = minHipGrid; hip <= maxHipGrid; hip += gridSpacing) {
            const qreal y = plot.bottom() - (hip - minHipGrid) / hipSpan * plot.height();
            p.drawText(QRectF(8, y - 9, plot.left() - 14, 18),
                       Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(hip, 'f', 0));
        }
        p.setPen(QColor(m_themes.currentTokens().background));
        for (const auto &point : m_bubbles) {
            const QPointF center(plot.left() + (point.waist - minWaistGrid) / waistSpan * plot.width(),
                                 plot.bottom() - (point.hip - minHipGrid) / hipSpan * plot.height());
            const qreal radius = 4 + 16 * point.weight / maxWeight;
            p.setBrush(colorFor(point.ratio));
            p.drawEllipse(center, radius, radius);
        }
        for (int y = 0; y < colorBar.height(); ++y) {
            const qreal value = colorMax - (colorMax - colorMin) * y / qMax(1, colorBar.height() - 1);
            p.fillRect(colorBar.left(), colorBar.top() + y, colorBar.width(), 1, colorFor(value));
        }
        p.setPen(QColor(m_themes.currentTokens().text)); p.setBrush(Qt::NoBrush); p.drawRect(colorBar);
        p.drawText(QRectF(colorBar.left() - 18, colorBar.top() - 24, 60, 18), Qt::AlignCenter, QCoreApplication::translate("Darkeye", "腰臀比"));
        for (int i = 0; i <= 5; ++i) {
            const qreal y = colorBar.top() + colorBar.height() * i / 5.0F;
            const qreal value = colorMax - (colorMax - colorMin) * i / 5.0F;
            p.drawLine(QPointF(colorBar.left() - 4, y), QPointF(colorBar.left(), y));
            p.drawText(QRectF(colorBar.right() + 5, y - 9, 48, 18), Qt::AlignLeft | Qt::AlignVCenter,
                       QString::number(value, 'f', 2));
        }
    }

    QRect plot() const { return rect().adjusted(88, chartHeaderBottom + 29, -48, -68); }

    void axes(QPainter &p, const QRect &r, const QString &xLabel,
              const QString &yLabel)
    {
        p.setPen(QPen(QColor(m_themes.currentTokens().border), 1));
        p.drawLine(r.bottomLeft(), r.bottomRight());
        p.drawLine(r.bottomLeft(), r.topLeft());

        p.setPen(secondaryTextColor());
        p.setFont(QFont(p.font().family(), 9));
        p.drawText(QRect(r.left(), r.bottom() + 38, r.width(), 24),
                   Qt::AlignCenter, xLabel);
        p.save();
        p.translate(2, r.center().y());
        p.rotate(-90);
        p.drawText(QRectF(-r.height() / 2, 0, r.height(), 24), Qt::AlignCenter,
                   yLabel);
        p.restore();
    }

    void drawYTicks(QPainter &p, const QRect &r, qreal maximum, bool counts = false)
    {
        const auto tokens = m_themes.currentTokens();
        const qreal scale = maximum > 0 ? maximum : 1;
        const int intervals = counts && scale < 4 ? static_cast<int>(scale) : 4;
        p.setFont(QFont(p.font().family(), 9));
        const QColor tickColor = secondaryTextColor();
        for (int tick = 0; tick <= intervals; ++tick) {
            const qreal value = scale * tick / intervals;
            const qreal y = r.bottom() - r.height() * tick / qreal(intervals);
            p.setPen(QColor(tokens.border));
            p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
            p.setPen(tickColor);
            p.drawText(QRectF(25, y - 9, r.left() - 33, 18),
                       Qt::AlignRight | Qt::AlignVCenter,
                       counts ? QLocale().toString(qRound64(value))
                              : QString::number(value, 'g', 3));
        }
    }

    qreal countScale(qreal maximum) const
    {
        return maximum >= 4 ? std::ceil(maximum / 4) * 4 : qMax<qreal>(1, maximum);
    }

    QRectF barPlot() const
    {
        if (!m_horizontal)
            return plot().adjusted(0, 12, 0, 0);
        const qreal labelWidth = qBound<qreal>(96, width() * .28, 228);
        const int top = chartHeaderBottom + 18;
        return QRectF(34 + labelWidth, top, width() - labelWidth - 108, height() - top - 16);
    }

    void paintBars(QPainter &p)
    {
        const auto tokens = m_themes.currentTokens();
        const auto maximum = std::max_element(m_values.cbegin(), m_values.cend(),
                                              [](const auto &a, const auto &b) {
                                                  return a.value < b.value;
                                              })->value;
        const QVector<qreal> drawn = m_barDrawnValues.size() == m_values.size()
            ? m_barDrawnValues : targetBarValues();
        const auto drawnValue = [&](qsizetype index) {
            return drawn.value(index, m_values.at(index).value);
        };
        if (m_barAnimating && m_barFade)
            p.setOpacity(std::clamp(m_barProgress, 0.0, 1.0));
        const QRectF r = barPlot();
        const auto count = m_values.size();
        const QColor labelColor = secondaryTextColor();
        const QColor highlight = primaryTint(.95);
        const QColor bar = primaryTint(.66);
        if (m_horizontal) {
            const qreal rowHeight = qMin<qreal>(36, r.height() / count);
            p.setFont(QFont(p.font().family(), 10));
            const QColor track = primaryTint(.13);
            for (qsizetype i = 0; i < count; ++i) {
                const auto &value = m_values.at(i);
                const qreal y = r.top() + i * rowHeight;
                const qreal barWidth = r.width() * drawnValue(i) / qMax<qreal>(1, maximum);
                const qreal barY = y + (rowHeight - 8) / 2;
                p.setPen(Qt::NoPen);
                p.setBrush(track);
                p.drawRoundedRect(QRectF(r.left(), barY, r.width(), 8), 4, 4);
                p.setBrush(value.value == maximum ? highlight : bar);
                p.drawRoundedRect(QRectF(r.left(), barY, barWidth, 8), 4, 4);

                p.setPen(labelColor);
                p.drawText(QRectF(20, y, 27, rowHeight), Qt::AlignVCenter, QString::number(i + 1));
                p.setPen(QColor(tokens.text));
                const QRectF label(48, y, r.left() - 60, rowHeight);
                p.drawText(label, Qt::AlignVCenter,
                           p.fontMetrics().elidedText(value.label, Qt::ElideRight, int(label.width())));
                p.drawText(QRectF(r.right() + 8, y, 48, rowHeight),
                           Qt::AlignRight | Qt::AlignVCenter, QLocale().toString(qRound64(value.value)));
            }
            return;
        }

        const qreal scale = countScale(maximum);
        drawYTicks(p, r.toRect(), scale, true);
        axes(p, r.toRect(), QCoreApplication::translate("Darkeye", "年份"), QCoreApplication::translate("Darkeye", "数量"));
        const qreal step = r.width() / count;
        const qreal barWidth = qMin<qreal>(38, step * .72);
        p.setFont(QFont(p.font().family(), 9));
        const int labelWidth = p.fontMetrics().horizontalAdvance(QStringLiteral("0000")) + 12;
        const int labelStep = qMax(1, qCeil(labelWidth / step));

        const QLocale locale;
        const QFont yearFont = p.font();
        QFont countFont = yearFont;
        countFont.setPixelSize(11);
        const bool rotateCount = QFontMetrics(countFont).horizontalAdvance(
                                     locale.toString(qRound64(maximum))) + 4 > step;
        if (rotateCount)
            countFont.setPixelSize(qBound(8, qFloor(step), 11));
        const QFontMetrics countMetrics(countFont);
        const int countLabelStep = rotateCount
            ? qMax(1, qCeil((countMetrics.tightBoundingRect(QStringLiteral("0123456789")).height() + 1) / step))
            : 1;

        for (qsizetype i = 0; i < count; ++i) {
            const auto &value = m_values.at(i);
            const qreal center = r.left() + (i + .5) * step;
            const qreal barHeight = r.height() * drawnValue(i) / scale;
            const qreal barTop = r.bottom() - barHeight;
            p.setPen(Qt::NoPen);
            p.setBrush(value.value == maximum ? highlight : bar);
            p.drawRoundedRect(QRectF(center - barWidth / 2, barTop, barWidth, barHeight), 2, 2);
            if (value.value > 0 && i % countLabelStep == 0) {
                p.save();
                p.setFont(countFont);
                p.setPen(QColor(tokens.text));
                const QString text = locale.toString(qRound64(value.value));
                const qreal textWidth = countMetrics.horizontalAdvance(text) + 2;
                const qreal textHeight = countMetrics.height();
                p.translate(center, barTop - 3);
                if (rotateCount) {
                    p.rotate(-90);
                    p.drawText(QRectF(0, -textHeight / 2, textWidth, textHeight),
                               Qt::AlignCenter, text);
                } else {
                    p.drawText(QRectF(-textWidth / 2, -textHeight, textWidth, textHeight),
                               Qt::AlignCenter, text);
                }
                p.restore();
            }
            if (i % labelStep == 0) {
                p.setFont(yearFont);
                p.setPen(labelColor);
                p.drawText(QRectF(center - labelWidth / 2.0, r.bottom() + 7, labelWidth, 18),
                           Qt::AlignCenter, value.label);
            }
        }
    }

    void paintHistogram(QPainter &p)
    {
        const bool integerBins = m_bins == 0;
        const bool fixedRange = m_histogramMaximum > m_histogramMinimum;
        qreal lo = m_weighted.first().value;
        qreal hi = lo;
        qreal totalWeight = 0;
        for (const auto &value : m_weighted) {
            const qreal sample = integerBins ? qRound(value.value) : value.value;
            lo = std::min(lo, sample);
            hi = std::max(hi, sample);
            totalWeight += value.weight;
        }
        int bins = m_bins;
        if (fixedRange) {
            lo = m_histogramMinimum;
            hi = m_histogramMaximum;
        } else if (integerBins) {
            // One bin per integer centimetre, centred on that height.
            lo = qRound(lo) - 0.5;
            hi = qRound(hi) + 0.5;
            bins = qMax(1, qRound(hi - lo));
        } else if (qFuzzyCompare(lo, hi)) {
            lo -= 0.5;
            hi += 0.5;
        }
        const qreal binWidth = (hi - lo) / bins;
        QVector<qreal> density(bins);
        for (const auto &value : m_weighted) {
            const qreal sample = integerBins ? qRound(value.value) : value.value;
            const int index = qBound(0, int((sample - lo) / binWidth), bins - 1);
            density[index] += value.weight;
        }
        if (totalWeight > 0) {
            for (auto &value : density)
                value /= totalWeight * binWidth;
        }

        QVector<qreal> kde(160);
        for (int i = 0; i < kde.size(); ++i) {
            const qreal x = lo + (hi - lo) * i / (kde.size() - 1);
            for (const auto &value : m_weighted) {
                const qreal sample = integerBins ? qRound(value.value) : value.value;
                const qreal z = (x - sample) / m_bandwidth;
                kde[i] += value.weight * std::exp(-0.5 * z * z);
            }
            kde[i] /= qMax<qreal>(1, totalWeight * m_bandwidth
                                       * std::sqrt(2.0 * std::numbers::pi_v<qreal>));
        }
        const qreal maximum = qMax(*std::max_element(density.cbegin(), density.cend()),
                                   *std::max_element(kde.cbegin(), kde.cend()));
        const qreal scale = maximum == 0 ? 1 : maximum;
        const QRect r = plot();
        drawYTicks(p, r, maximum);
        axes(p, r, m_unit, QCoreApplication::translate("Darkeye", "概率密度"));
        const qreal w = static_cast<qreal>(r.width()) / bins;
        const qreal gap = qMin<qreal>(2, w * 0.2);
        const QColor barColor = primaryTint(0.42);
        for (int i = 0; i < bins; ++i) {
            const qreal h = r.height() * density[i] / scale;
            p.fillRect(QRectF(r.left() + i * w + gap / 2, r.bottom() - h,
                             w - gap, h), barColor);
        }
        QPainterPath path;
        for (int i = 0; i < kde.size(); ++i) {
            const qreal x = r.left() + static_cast<qreal>(r.width()) * i / (kde.size() - 1);
            const qreal y = r.bottom() - r.height() * kde[i] / scale;
            if (i == 0) path.moveTo(x, y);
            else path.lineTo(x, y);
        }
        p.strokePath(path, QPen(primaryTint(0.95), 2));

        // Match Python weighted_percentile(): interpolate between adjacent
        // samples at the cumulative-weight threshold, using the original
        // values even when the height histogram uses integer-centred bins.
        auto sortedValues = m_weighted;
        std::stable_sort(sortedValues.begin(), sortedValues.end(),
                         [](const auto &a, const auto &b) { return a.value < b.value; });
        const auto percentile = [&](qreal fraction) {
            const qreal target = fraction * totalWeight;
            qreal cumulativeWeight = 0;
            for (qsizetype i = 0; i < sortedValues.size(); ++i) {
                const qreal previousWeight = cumulativeWeight;
                cumulativeWeight += sortedValues[i].weight;
                if (cumulativeWeight >= target) {
                    if (i == 0 || cumulativeWeight == previousWeight)
                        return sortedValues[i].value;
                    const qreal ratio = (target - previousWeight)
                                        / (cumulativeWeight - previousWeight);
                    return sortedValues[i - 1].value
                           + ratio * (sortedValues[i].value - sortedValues[i - 1].value);
                }
            }
            return sortedValues.last().value;
        };
        const qreal low = percentile(0.05);
        const qreal high = percentile(0.95);
        p.save();
        p.setFont(QFont(p.font().family(), 9));
        const auto drawPercentile = [&](qreal value, const QString &label) {
            const qreal x = r.left() + (value - lo) / (hi - lo) * r.width();
            p.setPen(QPen(QColor(m_themes.currentTokens().error), 1, Qt::DashLine));
            p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
            p.setPen(QColor(m_themes.currentTokens().error));
            p.drawText(QRectF(x - 48, r.top() + 4, 96, 18), Qt::AlignCenter, label);
        };
        if (qFuzzyCompare(low, high))
            drawPercentile(low, QStringLiteral("5% / 95%"));
        else {
            drawPercentile(low, QStringLiteral("5%"));
            drawPercentile(high, QStringLiteral("95%"));
        }
        p.restore();
        p.setPen(QColor(m_themes.currentTokens().text));
        p.setFont(QFont(p.font().family(), 8));
        const auto drawTick = [&](qreal x, const QString &label) {
            p.drawLine(QPointF(x, r.bottom()), QPointF(x, r.bottom() + 5));
            p.drawText(QRectF(x - 28, r.bottom() + 8, 56, 18), Qt::AlignCenter, label);
        };
        if (integerBins || fixedRange) {
            const qreal pixelsPerUnit = r.width() / (hi - lo);
            const int labelWidth = p.fontMetrics().horizontalAdvance(QString::number(qFloor(hi))) + 10;
            const int tickStep = qMax(1, qCeil(labelWidth / pixelsPerUnit));
            for (int tick = qCeil(lo); tick <= qFloor(hi); tick += tickStep)
                drawTick(r.left() + (tick - lo) * pixelsPerUnit, QString::number(tick));
        } else {
            for (int tick = 0; tick <= 4; ++tick)
                drawTick(r.left() + r.width() * tick / 4.0,
                         QString::number(lo + (hi - lo) * tick / 4.0, 'g', 3));
        }
    }
    void paintPie(QPainter &p)
    {
        qreal total = 0;
        for (const auto &value : m_values)
            total += value.value;

        const auto tokens = m_themes.currentTokens();
        if (total <= 0)
            return;

        const QList<QColor> colors{
            QColor(tokens.primary), QColor("#5d91cb"), QColor("#56a58c"),
            QColor("#d89b51"), QColor("#ca7672"), QColor("#a08ac7"),
            QColor("#70a9b9"), QColor("#bc9564")};
        constexpr qreal leaderWidth = 22;
        constexpr qreal rowHeight = pieLabelRowHeight;
        const qreal labelWidth = qBound<qreal>(76, width() * .22, 144);
        const int top = chartHeaderBottom + 16;
        const QRectF pieArea(0, top, width(), height() - top - 18);
        const qreal diameter = std::min({width() - 2 * (labelWidth + leaderWidth + 14),
                                         pieArea.height(), qreal(320)});
        const qreal radius = diameter / 2;
        const QPointF center = pieArea.center();
        const QRectF circle(center.x() - radius, center.y() - radius, diameter, diameter);
        struct SliceLabel {
            QPointF direction;
            qsizetype index;
        };
        QList<SliceLabel> leftLabels;
        QList<SliceLabel> rightLabels;
        int start = 90 * 16;
        qreal cumulative = 0;
        for (qsizetype i = 0; i < m_values.size(); ++i) {
            const qreal value = m_values.at(i).value;
            const qreal angle = (90 - (cumulative + value / 2) * 360 / total)
                                * std::numbers::pi_v<qreal> / 180;
            const QPointF direction(std::cos(angle), -std::sin(angle));
            auto &labels = direction.x() < 0 ? leftLabels : rightLabels;
            labels.append({direction, i});

            cumulative += value;
            const int end = 90 * 16 - qRound(cumulative * 5760 / total);
            p.setBrush(colors.at(i % colors.size()));
            p.setPen(QPen(QColor(tokens.background), 1.5));
            p.drawPie(circle, start, end - start);
            start = end;
        }

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(tokens.background));
        const qreal innerRadius = diameter * .33;
        p.drawEllipse(circle.center(), innerRadius, innerRadius);
        QFont numberFont = font();
        numberFont.setPixelSize(diameter < 160 ? 17 : 24);
        numberFont.setBold(true);
        p.setFont(numberFont);
        p.setPen(QColor(tokens.text));
        p.drawText(QRectF(circle.center().x() - innerRadius, circle.center().y() - 23,
                          innerRadius * 2, 28),
                   Qt::AlignCenter, QLocale().toString(qRound64(total)));
        p.setFont(QFont(font().family(), 9));
        p.setPen(secondaryTextColor());
        p.drawText(QRectF(circle.center().x() - innerRadius, circle.center().y() + 7,
                          innerRadius * 2, 20), Qt::AlignCenter, QCoreApplication::translate("Darkeye", "合计"));

        QFont labelFont = font();
        labelFont.setPixelSize(16);
        p.setFont(labelFont);
        const auto drawLabels = [&](QList<SliceLabel> &labels, int side) {
            std::sort(labels.begin(), labels.end(), [](const auto &a, const auto &b) {
                return a.direction.y() < b.direction.y();
            });
            const qreal textEdge = center.x() + side * (radius + leaderWidth);
            const qreal topY = pieArea.top() + rowHeight / 2;
            const qreal bottomY = pieArea.bottom() - rowHeight / 2;
            qreal nextY = topY;
            for (qsizetype i = 0; i < labels.size(); ++i) {
                const auto &label = labels.at(i);
                const auto &value = m_values.at(label.index);
                const qreal latestY = bottomY - (labels.size() - 1 - i) * rowHeight;
                const QPointF anchor = center + label.direction * radius;
                const qreal y = qBound(nextY, anchor.y(), latestY);
                const QPolygonF leader{anchor, center + label.direction * (radius + 5),
                                       QPointF(textEdge - side * 10, y), QPointF(textEdge - side * 4, y)};
                p.setPen(QPen(colors.at(label.index % colors.size()), 1));
                p.drawPolyline(leader);

                const QString ratio = QStringLiteral("%1%").arg(value.value * 100 / total, 0, 'f', 1);
                const QString separator = QStringLiteral("  ");
                const int typeWidth = int(labelWidth) - p.fontMetrics().horizontalAdvance(separator + ratio);
                const QString type = p.fontMetrics().elidedText(value.label, Qt::ElideRight, typeWidth);
                const QRectF textArea(side > 0 ? textEdge : textEdge - labelWidth,
                                      y - rowHeight / 2, labelWidth, rowHeight);
                p.setPen(QColor(tokens.text));
                p.drawText(textArea, Qt::AlignVCenter | (side > 0 ? Qt::AlignLeft : Qt::AlignRight),
                           type + separator + ratio);
                nextY = y + rowHeight;
            }
        };
        drawLabels(leftLabels, -1);
        drawLabels(rightLabels, 1);
    }

    void paintLine(QPainter &p)
    {
        const auto tokens = m_themes.currentTokens();
        const QRect r = plot();
        const QDate first = m_dates.firstKey();
        const qint64 days = first.daysTo(m_dates.lastKey());
        const auto xAt = [&](qint64 offset) {
            return days > 0 ? r.left() + r.width() * qreal(offset) / days : r.center().x();
        };
        const qreal scale = countScale(m_dateCount);
        drawYTicks(p, r, scale, true);
        axes(p, r, QCoreApplication::translate("Darkeye", "入库日期"), QCoreApplication::translate("Darkeye", "累计作品数"));

        QPainterPath trend;
        trend.moveTo(r.left(), r.bottom());
        qsizetype runningTotal = 0;
        for (auto it = m_dates.cbegin(); it != m_dates.cend(); ++it) {
            const qreal x = xAt(first.daysTo(it.key()));
            trend.lineTo(x, trend.currentPosition().y());
            runningTotal += it.value();
            trend.lineTo(x, r.bottom() - r.height() * runningTotal / scale);
        }
        QPainterPath fill = trend;
        fill.lineTo(trend.currentPosition().x(), r.bottom());
        fill.closeSubpath();
        p.fillPath(fill, primaryTint(.16));
        const QPen trendPen(QColor(tokens.primary), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.strokePath(trend, trendPen);
        p.setPen(trendPen);
        p.setBrush(QColor(tokens.primary));
        p.drawEllipse(trend.currentPosition(), 3, 3);

        p.setFont(QFont(p.font().family(), 9));
        p.setPen(secondaryTextColor());
        const int labelWidth = p.fontMetrics().horizontalAdvance(QStringLiteral("0000-00-00")) + 18;
        const int intervals = qBound(1, r.width() / labelWidth, 7);
        const auto drawDate = [&](qint64 offset) {
            const qreal x = xAt(offset);
            p.drawText(QRectF(x - labelWidth / 2.0, r.bottom() + 7, labelWidth, 18),
                       Qt::AlignCenter, first.addDays(offset).toString(Qt::ISODate));
        };
        if (days == 0) {
            drawDate(0);
        } else {
            const int steps = qMin<qint64>(days, intervals);
            for (int i = 0; i <= steps; ++i)
                drawDate(qRound64(days * qreal(i) / steps));
        }
    }

    Type m_type = Type::Message;
    QString m_title;
    QString m_description;
    QString m_message;
    QString m_unit;
    QVector<ChartValue> m_values;
    QVector<WeightedChartValue> m_weighted;
    QVector<WaistHipChartValue> m_bubbles;
    QMap<QDate, int> m_dates;
    qsizetype m_dateCount = 0;
    int m_bins = 30;
    qreal m_bandwidth = 1;
    qreal m_histogramMinimum = 0;
    qreal m_histogramMaximum = 0;
    bool m_horizontal = false;
};
}

StatisticsChartPage::StatisticsChartPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                                         ThemeService &themeService, QWidget *parent, WorkFilter *workFilter)
    : LazyWidget(parent), m_publicDatabase(std::move(publicDatabase)),
      m_privateDatabase(std::move(privateDatabase)), m_themeService(themeService),
      m_workFilter(workFilter)
{
}

void StatisticsChartPage::refreshWorkQuery()
{
    if (m_refreshWorkQuery) m_refreshWorkQuery();
}

void StatisticsChartPage::lazyLoad()
{
    constexpr int currentWorkQuery = 3;
    enum class Metric {
        ReleaseYears, WorkAge, AddedDates, DebutYears, DebutAge, Height, WaistHip,
        Cup, Directors, Makers, RecordedActresses
    };
    struct ChartOption {
        Metric metric;
        QString title;
        QString description;
        bool scoped = true;
    };
    const QList<QList<ChartOption>> categories{
        {
            {Metric::ReleaseYears, QCoreApplication::translate("Darkeye", "作品发行趋势"), QCoreApplication::translate("Darkeye", "按发行年份统计作品")},
            {Metric::WorkAge, QCoreApplication::translate("Darkeye", "拍摄年龄分布"), QCoreApplication::translate("Darkeye", "按作品统计出演女优的平均拍摄年龄，每柱 4 个月")},
            {Metric::AddedDates, QCoreApplication::translate("Darkeye", "作品入库趋势"), QCoreApplication::translate("Darkeye", "公共数据库 · 按入库日期累计作品数量"), false},
        },
        {
            {Metric::DebutYears, QCoreApplication::translate("Darkeye", "出道年份"), QCoreApplication::translate("Darkeye", "按出道年份统计女优")},
            {Metric::DebutAge, QCoreApplication::translate("Darkeye", "出道年龄分布"), QCoreApplication::translate("Darkeye", "公共数据库 · 按出道日期减去半年估算年龄"), false},
            {Metric::Height, QCoreApplication::translate("Darkeye", "身高分布"), QCoreApplication::translate("Darkeye", "按身高统计女优")},
            {Metric::WaistHip, QCoreApplication::translate("Darkeye", "腰臀比分布"), QCoreApplication::translate("Darkeye", "颜色表示腰臀比，气泡大小表示数量")},
            {Metric::Cup, QCoreApplication::translate("Darkeye", "罩杯分布"), QCoreApplication::translate("Darkeye", "按资料中记录的罩杯统计占比")},
        },
        {
            {Metric::Directors, QCoreApplication::translate("Darkeye", "导演排名"), QCoreApplication::translate("Darkeye", "按作品统计导演")},
            {Metric::Makers, QCoreApplication::translate("Darkeye", "片商排名"), QCoreApplication::translate("Darkeye", "按作品统计片商")},
            {Metric::RecordedActresses, QCoreApplication::translate("Darkeye", "女优记录排名"), QCoreApplication::translate("Darkeye", "按关联作品的个人记录次数取前 20 名"), false},
        },
    };

    auto *content = addPageScrollArea(this);
    content->setObjectName(QStringLiteral("StatisticsContent"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(Spacing::ControlGap);

    auto *fields = new QHBoxLayout;
    fields->setSpacing(Spacing::ControlGap);
    auto addField = [content, fields](const QString &title) {
        auto *field = new QWidget(content);
        QSizePolicy policy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        policy.setRetainSizeWhenHidden(true);
        field->setSizePolicy(policy);
        auto *column = new QVBoxLayout(field);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(Spacing::ControlGap);
        auto *label = new DesignLabel(title, field);
        auto *selector = new DesignComboBox(field);
        selector->setAccessibleName(title);
        label->setBuddy(selector);
        column->addWidget(label);
        column->addWidget(selector);
        fields->addWidget(field, 1);
        return selector;
    };
    auto *category = addField(QCoreApplication::translate("Darkeye", "分类"));
    category->addItems({QCoreApplication::translate("Darkeye", "作品"), QCoreApplication::translate("Darkeye", "女优"), QCoreApplication::translate("Darkeye", "排名")});
    auto *metric = addField(QCoreApplication::translate("Darkeye", "统计项"));
    auto *scope = addField(QCoreApplication::translate("Darkeye", "统计范围"));
    scope->addItem(QCoreApplication::translate("Darkeye", "公共数据库"), -1);
    scope->addItem(QCoreApplication::translate("Darkeye", "收藏库内"), 0);
    scope->addItem(QCoreApplication::translate("Darkeye", "撸过"), 1);
    scope->addItem(QCoreApplication::translate("Darkeye", "撸过加权"), 2);
    layout->addLayout(fields);

    auto *canvas = new StatisticsChart(m_themeService, content);
    m_chart = canvas;
    layout->addWidget(canvas, 1);

    const auto refresh = [this, categories, category, metric, scope, canvas] {
        const ChartOption &option = categories.at(category->currentIndex()).at(metric->currentIndex());
        scope->parentWidget()->setVisible(option.scoped);
        {
            const QSignalBlocker blocker(scope);
            const int queryOption = scope->findData(currentWorkQuery);
            if (m_workFilter && (option.metric == Metric::ReleaseYears || option.metric == Metric::WorkAge)) {
                if (queryOption < 0)
                    scope->addItem(QCoreApplication::translate("Darkeye", "当前作品筛选"), currentWorkQuery);
            } else if (queryOption >= 0) {
                if (scope->currentIndex() == queryOption) scope->setCurrentIndex(0);
                scope->removeItem(queryOption);
            }
        }

        const int filter = scope->currentData().toInt();
        QString description = option.description;
        if (option.scoped) {
            description = QStringLiteral("%1 · %2").arg(scope->currentText(), description);
        }
        canvas->setHeading(option.title, description);

        StatisticsRepository repository(m_publicDatabase, m_privateDatabase);
        QString error;
        std::optional<QSet<qint64>> workIds;
        if (filter == currentWorkQuery && m_workFilter) {
            m_workFilter->initialize();
            const WorkQueryService queries(m_publicDatabase);
            const auto search = queries.resolve(m_workFilter->searchRequest(), m_workFilter->queryContext(), error);
            if (search) workIds = queries.matchingIds(*search, &error);
            if (!workIds) {
                canvas->message(QCoreApplication::translate("Darkeye", "图表数据加载失败"));
                return;
            }
        }
        switch (option.metric) {
        case Metric::ReleaseYears:
            canvas->bars(workIds ? repository.workReleaseYears(*workIds, &error)
                                 : repository.workReleaseYears(filter, &error));
            break;
        case Metric::WorkAge:
            canvas->histogram(workIds ? repository.workActressAges(*workIds, &error)
                                      : repository.workActressAges(filter, &error),
                              QCoreApplication::translate("Darkeye", "平均拍摄年龄（岁）"), 72, 1, 16.5, 40.5);
            break;
        case Metric::AddedDates:
            canvas->line(repository.workAddedDates(&error));
            break;
        case Metric::DebutYears:
            canvas->bars(repository.actressDebutYears(filter, &error));
            break;
        case Metric::DebutAge:
            canvas->histogram(repository.actressDebutAges(&error),
                              QCoreApplication::translate("Darkeye", "出道年龄（岁）"), 40, 1);
            break;
        case Metric::Height:
            canvas->histogram(repository.actressHeights(filter, &error),
                              QCoreApplication::translate("Darkeye", "身高（cm）"), 0, 2);
            break;
        case Metric::WaistHip:
            canvas->bubbles(repository.waistHipDistribution(filter, &error));
            break;
        case Metric::Cup:
            canvas->pie(repository.cupDistribution(filter, &error));
            break;
        case Metric::Directors:
            canvas->bars(repository.topDirectors(filter, &error), true);
            break;
        case Metric::Makers:
            canvas->bars(repository.topMakers(filter, &error), true);
            break;
        case Metric::RecordedActresses:
            canvas->bars(repository.mostRecordedActresses(&error, settings::activeInterfaceLocale()), true);
            break;
        }
        if (!error.isEmpty())
            canvas->message(QCoreApplication::translate("Darkeye", "图表数据加载失败"));
    };
    const auto selectCategory = [categories, metric, refresh](int index) {
        {
            const QSignalBlocker blocker(metric);
            metric->clear();
            for (const auto &option : categories.at(index))
                metric->addItem(option.title);
        }
        refresh();
    };
    connect(category, &QComboBox::currentIndexChanged, canvas, selectCategory);
    connect(metric, &QComboBox::currentIndexChanged, canvas, refresh);
    connect(scope, &QComboBox::currentIndexChanged, canvas, refresh);
    m_refreshWorkQuery = [scope, refresh] {
        if (scope->currentData().toInt() == currentWorkQuery) refresh();
    };
    if (m_workFilter)
        connect(m_workFilter, &WorkFilter::changed, this, &StatisticsChartPage::refreshWorkQuery);
    selectCategory(category->currentIndex());
}

QWidget *StatisticsChartPage::captureContent()
{
    initialize();
    return m_chart;
}

ActressBirthplacePage::ActressBirthplacePage(QSqlDatabase publicDatabase, ThemeService &themeService,
                                           QWidget *parent)
    : LazyWidget(parent), m_publicDatabase(std::move(publicDatabase)), m_themeService(themeService)
{
}

void ActressBirthplacePage::lazyLoad()
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *chart = new StatisticsChart(m_themeService, this,
                                     [this](qint64 id) { emit actressDetailRequested(id); });
    m_chart = chart;
    auto *sidebar = new QWidget(this);
    sidebar->setObjectName(QStringLiteral("BirthplaceSidebar"));
    sidebar->setMinimumWidth(180);
    chart->setupBirthplaceSidebar(sidebar, [this] { emit selectedActressIdsChanged(); });
    layout->addWidget(chart, 7);
    layout->addWidget(sidebar, 3);
    refresh();
}

void ActressBirthplacePage::refresh()
{
    if (!m_chart) return;
    const auto previousIds = selectedActressIds();
    auto *canvas = static_cast<StatisticsChart *>(m_chart);
    canvas->setHeading(QCoreApplication::translate("Darkeye", "出身地分布"),
                       QCoreApplication::translate("Darkeye", "公共数据库 · 按日本都道府县统计女优"), false);
    QString error;
    const auto birthplaces = StatisticsRepository(m_publicDatabase, {}).actressBirthplaces(&error);
    if (error.isEmpty())
        canvas->birthplaceMap(birthplaces, m_publicDatabase);
    else
        canvas->birthplaceError(QCoreApplication::translate("Darkeye", "图表数据加载失败"));
    canvas->setMinimumSize(0, 0);
    if (previousIds != selectedActressIds())
        emit selectedActressIdsChanged();
}

QSet<qint64> ActressBirthplacePage::selectedActressIds() const
{
    return m_chart ? static_cast<const StatisticsChart *>(m_chart)->selectedActressIds() : QSet<qint64>{};
}

QWidget *ActressBirthplacePage::captureContent()
{
    initialize();
    return m_chart;
}

} // namespace darkeye
