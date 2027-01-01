#include "darkeye_ui/components/HeartLabel.h"
#include "darkeye_ui/components/HeartSplash.h"
#include "motion/Motion.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>

namespace darkeye {

HeartLabel::HeartLabel(QWidget *parent) : QLabel(parent)
{
    setObjectName(QStringLiteral("DesignHeartLabel"));
    // Extra padding around the 32px heart leaves room for the splash droplets
    // without changing the painted heart size.
    setFixedSize(40, 40);
    setAttribute(Qt::WA_TranslucentBackground);
    setCursor(Qt::PointingHandCursor);
    m_animation = new QPropertyAnimation(this, "scale", this);
    m_animation->setObjectName(QStringLiteral("heartScaleAnimation"));
    m_splashAnimation = new QPropertyAnimation(this, "splashProgress", this);
    m_splashAnimation->setObjectName(QStringLiteral("heartSplashAnimation"));
    connect(m_splashAnimation, &QPropertyAnimation::finished, this,
            [this] { setSplashProgress(0.0); });
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel) { handleMotionLevelChanged(); });
}

bool HeartLabel::isChecked() const { return m_checked; }
bool HeartLabel::state() const { return m_checked; }
qreal HeartLabel::scale() const { return m_scale; }
void HeartLabel::setScale(qreal scale) { m_scale = scale; update(); }
qreal HeartLabel::splashProgress() const { return m_splashProgress; }
void HeartLabel::setSplashProgress(qreal progress)
{
    m_splashProgress = qBound(0.0, progress, 1.0);
    update();
}
void HeartLabel::setState(bool state) { m_checked = state; update(); }

void HeartLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(width() / 2.0, height() / 2.0);
    const QRectF heartBounds(-13.0, -15.0, 26.0, 27.0);
    const QPainterPath heart = HeartSplash::heartPath(heartBounds);
    if (m_checked) {
        HeartSplash::paint(painter, heartBounds,
                           QRectF(-width() / 2.0, -height() / 2.0, width(), height()),
                           m_splashProgress);
    }
    painter.save();
    painter.scale(m_scale, m_scale);
    painter.setPen(QPen(m_checked ? QColor("#ff2a2a") : QColor("#cccccc"), 2));
    // Keep the unselected heart hollow, matching the Python component's
    // transparent SVG rendering.  Mixing QColor and Qt::NoBrush in a ternary
    // expression coerces NoBrush into a black QColor before setBrush sees it.
    painter.setBrush(m_checked ? QBrush(QColor("#ff2a2a")) : QBrush(Qt::NoBrush));
    painter.drawPath(heart);
    painter.restore();
}

void HeartLabel::handleMotionLevelChanged()
{
    m_animation->stop();
    m_animation->setKeyValues({});
    setScale(1.0);
    m_splashAnimation->stop();
    setSplashProgress(0.0);
}

void HeartLabel::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_checked = !m_checked;
        m_animation->stop();
        m_splashAnimation->stop();
        if (!motion::Motion::isFull()) {
            setScale(1.0);
            setSplashProgress(0.0);
        } else if (m_checked) {
            // Favorite: 280 ms bounce, continuing from the current scale so a
            // rapid second press never jumps.  The splash runs slightly longer
            // so droplets drift clear of the heart as it settles.
            m_animation->setDuration(280);
            m_animation->setKeyValues({});
            m_animation->setStartValue(m_scale);
            m_animation->setKeyValueAt(0.3, 0.86);
            m_animation->setKeyValueAt(0.6, 1.06);
            m_animation->setEndValue(1.0);
            m_animation->start();
            setSplashProgress(0.0);
            m_splashAnimation->setDuration(460);
            m_splashAnimation->setStartValue(0.0);
            m_splashAnimation->setEndValue(1.0);
            m_splashAnimation->start();
        } else {
            // Cancel favorite: 160 ms settle without amplifying the scale.
            setSplashProgress(0.0);
            m_animation->setDuration(160);
            m_animation->setKeyValues({});
            m_animation->setStartValue(m_scale);
            m_animation->setEndValue(1.0);
            m_animation->start();
        }
        emit clicked(m_checked);
    }
    QLabel::mousePressEvent(event);
}

} // namespace darkeye
