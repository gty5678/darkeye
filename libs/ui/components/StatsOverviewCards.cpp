#include "ui/components/StatsOverviewCards.h"
#include "darkeye_ui/theme/Spacing.h"

#include "database/repositories/StatisticsRepository.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "motion/Motion.h"

#include <QCoreApplication>
#include <QHideEvent>
#include <QPainter>
#include <QVBoxLayout>
#include <QVariantAnimation>

namespace darkeye
{

namespace
{
class AnimatedStatisticLabel final : public DesignLabel
{
public:
    explicit AnimatedStatisticLabel(QWidget *parent) : DesignLabel(QStringLiteral("--"), parent)
    {
        publishProperties();
        connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
                [this](motion::MotionLevel level) {
            if (level != motion::MotionLevel::Full && m_animating)
                finishAnimation();
        });
    }

    void setValueText(const QString &value)
    {
        bool okNew = false;
        bool okOld = false;
        const qint64 newValue = value.toLongLong(&okNew);
        const qint64 oldValue = m_realText.toLongLong(&okOld);
        const bool sameUnit = okNew && okOld
            && m_realText == QString::number(oldValue)
            && value == QString::number(newValue);
        const qint64 delta = newValue - oldValue;
        const bool smallChange = sameUnit && delta != 0
            && qAbs(delta) <= qMax<qint64>(1, qAbs(oldValue) / 5);
        m_realText = value;
        if (!smallChange) {
            stopAnimation();
            QLabel::setText(value);
            m_animating = false;
            m_progress = 1.0;
            m_lastDuration = 0;
            m_from = m_to = okNew ? double(newValue) : 0.0;
            publishProperties();
            return;
        }
        const double current = m_animating
            ? m_from + (m_to - m_from) * m_progress : double(oldValue);
        m_from = current;
        m_to = double(newValue);
        // Keep the true target text on the widget for copy/accessibility and
        // exports; only paint substitutes the intermediate rounded number.
        QLabel::setText(value);
        m_progress = 0.0;
        m_animating = true;
        m_lastDuration = motion::Motion::feedbackDuration(150);
        if (m_lastDuration <= 0) {
            finishAnimation();
            return;
        }
        ensureAnimation();
        m_animation->stop();
        m_animation->setDuration(m_lastDuration);
        m_animation->start();
        publishProperties();
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (!m_animating) {
            DesignLabel::paintEvent(event);
            return;
        }
        // Draw only the transient rounded number in the paint layer; the
        // widget's text() remains the formal target for accessibility/copy/export.
        QPainter painter(this);
        painter.setRenderHint(QPainter::TextAntialiasing);
        painter.setFont(font());
        painter.setPen(palette().color(foregroundRole()));
        painter.drawText(contentsRect(), int(alignment()),
                         QString::number(qRound64(m_from + (m_to - m_from) * m_progress)));
    }

    void hideEvent(QHideEvent *event) override
    {
        if (m_animating)
            finishAnimation();
        DesignLabel::hideEvent(event);
    }

private:
    void ensureAnimation()
    {
        if (m_animation != nullptr)
            return;
        m_animation = new QVariantAnimation(this);
        m_animation->setStartValue(0.0);
        m_animation->setEndValue(1.0);
        m_animation->setEasingCurve(QEasingCurve::Linear);
        connect(m_animation, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
            if (!isVisible()) {
                finishAnimation();
                return;
            }
            m_progress = std::clamp(value.toReal(), 0.0, 1.0);
            publishProperties();
            update();
        });
        connect(m_animation, &QVariantAnimation::finished, this,
                [this] { finishAnimation(); });
    }

    void finishAnimation()
    {
        if (m_animation != nullptr
            && m_animation->state() == QAbstractAnimation::Running)
            m_animation->stop();
        m_progress = 1.0;
        m_animating = false;
        QLabel::setText(m_realText);
        publishProperties();
        update();
    }

    void stopAnimation()
    {
        if (m_animation != nullptr
            && m_animation->state() == QAbstractAnimation::Running)
            m_animation->stop();
        m_animating = false;
    }

    void publishProperties()
    {
        setProperty("statisticProgress", m_progress);
        setProperty("statisticAnimating", m_animating);
        setProperty("statisticDurationMs", m_lastDuration);
        const qreal displayed = m_animating
            ? std::round(m_from + (m_to - m_from) * m_progress) : m_to;
        setProperty("statisticDisplayedValue", displayed);
    }

    QVariantAnimation *m_animation = nullptr;
    QString m_realText = QStringLiteral("--");
    double m_from = 0.0;
    double m_to = 0.0;
    qreal m_progress = 1.0;
    int m_lastDuration = 0;
    bool m_animating = false;
};

class StatisticCard final : public QWidget
{
public:
    StatisticCard(ThemeService &themeService, QWidget *parent)
        : QWidget(parent), m_themeService(themeService)
    {
        setObjectName(QStringLiteral("StatisticsOverviewCard"));
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        setMaximumWidth(148);
        connect(&m_themeService, &ThemeService::themeChanged, this, [this] { update(); });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto tokens = m_themeService.currentTokens();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(tokens.borderDivider), 1));
        painter.setBrush(QColor(tokens.background));
        painter.drawPath(chamferPath(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10));
    }

private:
    ThemeService &m_themeService;
};
} // namespace

StatsOverviewCards::StatsOverviewCards(QSqlDatabase publicDatabase,
                                       QSqlDatabase privateDatabase, ThemeService &themeService,
                                       QWidget *parent)
    : QWidget(parent), m_publicDatabase(std::move(publicDatabase)),
      m_privateDatabase(std::move(privateDatabase))
{
    setObjectName(QStringLiteral("StatsOverviewCards"));
    auto *cards = new QVBoxLayout(this);
    cards->setContentsMargins(0, 0, 0, 0);
    cards->setSpacing(Spacing::GroupGap);

    const QStringList labels{QCoreApplication::translate("Darkeye", "作品总数"), QCoreApplication::translate("Darkeye", "女优总数"),
                             QCoreApplication::translate("Darkeye", "男优总数"), QCoreApplication::translate("Darkeye", "Tag总数"),
                             QCoreApplication::translate("Darkeye", "近30天新增作品"), QCoreApplication::translate("Darkeye", "收藏作品总数"),
                             QCoreApplication::translate("Darkeye", "收藏女优总数")};
    for (qsizetype index = 0; index < labels.size(); ++index)
    {
        auto *card = new StatisticCard(themeService, this);
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(Spacing::Panel);
        cardLayout->setSpacing(Spacing::XS);
        auto *value = new AnimatedStatisticLabel(card);
        value->setObjectName(QStringLiteral("StatisticValue_%1").arg(index));
        value->setProperty("statisticValue", true);
        auto *description = new DesignLabel(labels.at(index), card);
        cardLayout->addWidget(value);
        cardLayout->addWidget(description);
        cards->addWidget(card);
        m_valueLabels.append(value);
    }
    refresh();
}

void StatsOverviewCards::refresh()
{
    StatisticsRepository repository(m_publicDatabase, m_privateDatabase);
    const std::optional<OverviewStatistics> statistics = repository.overview();
    if (!statistics.has_value())
    {
        return;
    }
    const QList<int> values{statistics->workCount,
                            statistics->actressCount,
                            statistics->actorCount,
                            statistics->tagCount,
                            statistics->recentThirtyDays,
                            statistics->favoriteWorkCount,
                            statistics->favoriteActressCount};
    for (qsizetype index = 0; index < m_valueLabels.size(); ++index)
    {
        static_cast<AnimatedStatisticLabel *>(m_valueLabels.at(index))
            ->setValueText(QString::number(values.at(index)));
    }
}

} // namespace darkeye
