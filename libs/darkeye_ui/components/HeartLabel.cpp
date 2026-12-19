#include "darkeye_ui/components/HeartLabel.h"
#include "motion/Motion.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>

namespace darkeye {

HeartLabel::HeartLabel(QWidget *parent) : QLabel(parent)
{
    setObjectName(QStringLiteral("DesignHeartLabel"));
    setFixedSize(32, 32);
    setAttribute(Qt::WA_TranslucentBackground);
    setCursor(Qt::PointingHandCursor);
    m_animation = new QPropertyAnimation(this, "scale", this);
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel) { handleMotionLevelChanged(); });
}

bool HeartLabel::isChecked() const { return m_checked; }
bool HeartLabel::state() const { return m_checked; }
qreal HeartLabel::scale() const { return m_scale; }
void HeartLabel::setScale(qreal scale) { m_scale = scale; update(); }
void HeartLabel::setState(bool state) { m_checked = state; update(); }

void HeartLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(width() / 2.0, height() / 2.0);
    painter.scale(m_scale, m_scale);
    QPainterPath heart;
    heart.moveTo(0, 12);
    heart.cubicTo(-2, 9, -13, 2, -13, -5);
    heart.cubicTo(-13, -13, -3, -15, 0, -8);
    heart.cubicTo(3, -15, 13, -13, 13, -5);
    heart.cubicTo(13, 2, 2, 9, 0, 12);
    painter.setPen(QPen(m_checked ? QColor("#ff2a2a") : QColor("#cccccc"), 2));
    // Keep the unselected heart hollow, matching the Python component's
    // transparent SVG rendering.  Mixing QColor and Qt::NoBrush in a ternary
    // expression coerces NoBrush into a black QColor before setBrush sees it.
    painter.setBrush(m_checked ? QBrush(QColor("#ff2a2a")) : QBrush(Qt::NoBrush));
    painter.drawPath(heart);
}

void HeartLabel::handleMotionLevelChanged()
{
    m_animation->stop();
    m_animation->setKeyValues({});
    setScale(1.0);
}

void HeartLabel::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_checked = !m_checked;
        m_animation->stop();
        if (!motion::Motion::isFull()) {
            setScale(1.0);
        } else if (m_checked) {
            // Favorite: 280 ms bounce, continuing from the current scale so a
            // rapid second press never jumps.
            m_animation->setDuration(280);
            m_animation->setKeyValues({});
            m_animation->setStartValue(m_scale);
            m_animation->setKeyValueAt(0.3, 0.86);
            m_animation->setKeyValueAt(0.6, 1.06);
            m_animation->setEndValue(1.0);
            m_animation->start();
        } else {
            // Cancel favorite: 160 ms settle without amplifying the scale.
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
