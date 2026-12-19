#include "darkeye_ui/components/InteractionEffects.h"
#include "motion/Motion.h"

#include <QEasingCurve>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QStyle>
#include <QStyleOptionButton>
#include <QWheelEvent>
#include <cmath>

namespace darkeye {
namespace {

void paintButtonBase(IconButton *button, QPainter &painter)
{
    QStyleOptionButton option;
    option.initFrom(button);
    option.text = button->text();
    button->style()->drawControl(QStyle::CE_PushButton, &option, &painter, button);
}

void paintIcon(IconButton *button, QPainter &painter, qreal angle, qreal offset)
{
    const QPixmap pixmap = button->icon().pixmap(button->iconSize());
    if (pixmap.isNull()) return;
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.translate(button->width() / 2.0 + offset, button->height() / 2.0);
    painter.rotate(angle);
    const QSize size = button->iconSize();
    const QRectF target(-size.width() / 2.0, -size.height() / 2.0,
                        size.width(), size.height());
    painter.drawPixmap(target, pixmap, QRectF(pixmap.rect()));
}

bool hasHalfTurnSymmetry(const QIcon &icon, const QSize &size)
{
    if (icon.isNull() || size.isEmpty()) return false;
    const QPixmap pixmap = icon.pixmap(size);
    if (pixmap.isNull()) return false;
    const QImage image =
        pixmap.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int width = image.width();
    const int height = image.height();
    if (width < 2 || height < 2) return false;
    constexpr int colorTolerance = 20;
    constexpr int alphaTolerance = 32;
    for (int y = 0; y < height; ++y) {
        const auto *top = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        const auto *bottom =
            reinterpret_cast<const QRgb *>(image.constScanLine(height - 1 - y));
        for (int x = 0; x < width; ++x) {
            const QRgb a = top[x];
            const QRgb b = bottom[width - 1 - x];
            // Compare alpha-weighted color channels so tiny antialiasing
            // differences in nearly transparent edge pixels do not reject an
            // otherwise symmetric glyph.
            const int ar = qRed(a) * qAlpha(a) / 255;
            const int ag = qGreen(a) * qAlpha(a) / 255;
            const int ab = qBlue(a) * qAlpha(a) / 255;
            const int br = qRed(b) * qAlpha(b) / 255;
            const int bg = qGreen(b) * qAlpha(b) / 255;
            const int bb = qBlue(b) * qAlpha(b) / 255;
            if (std::abs(ar - br) > colorTolerance ||
                std::abs(ag - bg) > colorTolerance ||
                std::abs(ab - bb) > colorTolerance ||
                std::abs(qAlpha(a) - qAlpha(b)) > alphaTolerance)
                return false;
        }
    }
    return true;
}

} // namespace

RotateButton::RotateButton(const QString &iconName, ThemeService *themes,
                           QWidget *parent)
    : IconButton(iconName, themes, parent)
{
    setObjectName(QStringLiteral("DesignRotateButton"));
    configureAnimation();
}

RotateButton::RotateButton(const QString &iconName, const QString &iconPath,
                           int iconSize, int outerSize, bool hoverable,
                           ThemeService *themes, QWidget *parent)
    : IconButton(iconName, iconPath, iconSize, outerSize, hoverable, false,
                 themes, parent)
{
    setObjectName(QStringLiteral("DesignRotateButton"));
    configureAnimation();
}

void RotateButton::configureAnimation()
{
    m_animation = new QPropertyAnimation(this, "angle", this);
    connect(m_animation, &QPropertyAnimation::finished, this, [this] { finishRotation(); });
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel) { handleMotionLevelChanged(); });
}

void RotateButton::finishRotation()
{
    if (!m_rotating) return;
    // Normalize only after reaching the legal endpoint, where equivalent full
    // turns are visually indistinguishable; interrupted frames keep their exact
    // angle for retargeting.
    if (std::abs(m_angle - m_targetAngle) > 1e-6) return;
    m_rotating = false;
    qreal normalized = std::fmod(m_angle, 360.0);
    if (normalized < 0.0) normalized += 360.0;
    if (std::abs(normalized) < 1e-9 || std::abs(normalized - 360.0) < 1e-9)
        normalized = 0.0;
    setAngle(normalized);
}

void RotateButton::handleMotionLevelChanged()
{
    if (!m_rotating) return;
    m_animation->stop();
    m_rotating = false;
    qreal normalized = std::fmod(m_targetAngle, 360.0);
    if (normalized < 0.0) normalized += 360.0;
    if (std::abs(normalized) < 1e-9 || std::abs(normalized - 360.0) < 1e-9)
        normalized = 0.0;
    setAngle(normalized);
}

qreal RotateButton::angle() const { return m_angle; }
void RotateButton::setAngle(qreal angle) { m_angle = angle; update(); }

void RotateButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    paintButtonBase(this, painter);
    paintIcon(this, painter, m_angle, 0.0);
}

qreal RotateButton::rotationStep() const
{
    // Icons such as refresh_cw are visually identical after a half turn, so
    // every 180-degree orientation is legal. Other icons need full turns.
    return hasHalfTurnSymmetry(icon(), iconSize()) ? 180.0 : 360.0;
}

void RotateButton::startRotation()
{
    const qreal step = rotationStep();
    m_animation->stop();
    const qreal current = m_angle;
    const qreal target = (std::floor(current / step) + 1.0) * step;
    m_targetAngle = target;
    if (!motion::Motion::isFull()) {
        m_rotating = false;
        qreal normalized = std::fmod(target, 360.0);
        if (normalized < 0.0) normalized += 360.0;
        if (std::abs(normalized) < 1e-9 || std::abs(normalized - 360.0) < 1e-9)
            normalized = 0.0;
        setAngle(normalized);
        return;
    }
    m_rotating = true;
    m_animation->setDuration(280);
    m_animation->setKeyValues({});
    m_animation->setStartValue(current);
    m_animation->setEndValue(target);
    m_animation->start();
}

void RotateButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) startRotation();
    IconButton::mousePressEvent(event);
}

void RotateButton::keyPressEvent(QKeyEvent *event)
{
    if (!event->isAutoRepeat() &&
        (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return ||
         event->key() == Qt::Key_Enter))
        startRotation();
    IconButton::keyPressEvent(event);
}

ShakeButton::ShakeButton(const QString &iconName, ThemeService *themes,
                         QWidget *parent)
    : IconButton(iconName, themes, parent)
{
    setObjectName(QStringLiteral("DesignShakeButton"));
    m_animation = new QPropertyAnimation(this, "iconOffset", this);
    m_animation->setEasingCurve(QEasingCurve::OutQuad);
    connect(m_animation, &QPropertyAnimation::finished, this, [this] { setIconOffset(0.0); });
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel) { handleMotionLevelChanged(); });
}

ShakeButton::ShakeButton(const QString &iconName, const QString &iconPath,
                         int iconSize, int outerSize, bool hoverable,
                         ThemeService *themes, QWidget *parent)
    : IconButton(iconName, iconPath, iconSize, outerSize, hoverable, false,
                 themes, parent)
{
    setObjectName(QStringLiteral("DesignShakeButton"));
    m_animation = new QPropertyAnimation(this, "iconOffset", this);
    m_animation->setEasingCurve(QEasingCurve::OutQuad);
    connect(m_animation, &QPropertyAnimation::finished, this, [this] { setIconOffset(0.0); });
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel) { handleMotionLevelChanged(); });
}

qreal ShakeButton::iconOffset() const { return m_offset; }
void ShakeButton::setIconOffset(qreal offset) { m_offset = offset; update(); }

void ShakeButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    paintButtonBase(this, painter);
    paintIcon(this, painter, 0.0, m_offset);
}

void ShakeButton::handleMotionLevelChanged()
{
    m_animation->stop();
    setIconOffset(0.0);
}

void ShakeButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_animation->stop();
        if (!motion::Motion::isFull()) {
            setIconOffset(0.0);
        } else {
            // 220 ms with a reduced amplitude compared with the legacy shake.
            m_animation->setDuration(220);
            m_animation->setKeyValues({});
            m_animation->setStartValue(0.0);
            m_animation->setKeyValueAt(0.25, -4.0);
            m_animation->setKeyValueAt(0.50, 3.0);
            m_animation->setKeyValueAt(0.75, -2.0);
            m_animation->setEndValue(0.0);
            m_animation->start();
        }
    }
    IconButton::mousePressEvent(event);
}

ClickableSlider::ClickableSlider(Qt::Orientation orientation,
                                 ThemeService *, QWidget *parent)
    : QSlider(orientation, parent)
{
    setObjectName(QStringLiteral("DesignClickableSlider"));
    if (orientation == Qt::Horizontal) setMinimumHeight(22);
    else setMinimumWidth(22);
}

void ClickableSlider::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const qreal ratio = orientation() == Qt::Horizontal
                                ? event->position().x() / qMax(1, width())
                                : 1.0 - event->position().y() / qMax(1, height());
        const qreal bounded = qBound(0.0, ratio, 1.0);
        setValue(minimum() + qRound(bounded * (maximum() - minimum())));
    }
    QSlider::mousePressEvent(event);
}

void ClickableSlider::wheelEvent(QWheelEvent *event) { event->ignore(); }

} // namespace darkeye
