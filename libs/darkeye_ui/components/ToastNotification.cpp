#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/Spacing.h"
#include "darkeye_ui/components/ToastNotification.h"

#include "darkeye_ui/theme/ThemeService.h"
#include "motion/Motion.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QEnterEvent>
#include <QEvent>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScreen>
#include <QTimer>

namespace darkeye {
namespace {
constexpr int groupSpacing = 8;
constexpr int anchorMargin = 16;
constexpr int enterOffset = 6;
constexpr int enterDuration = 140;
constexpr int exitDuration = 120;
constexpr int repositionDuration = 160;

QList<QPointer<ToastNotification>> activeToasts;
}

ToastNotification *ToastNotification::showMessage(QWidget *anchor, const QString &message,
                                                  Level level, int durationMilliseconds,
                                                  ThemeService *themeService)
{
    auto *toast = new ToastNotification(anchor, message, level,
                                        durationMilliseconds, themeService);
    activeToasts.append(toast);
    toast->prepareShow();
    repositionGroup(anchor);
    toast->show();
    toast->startEnterAnimation();
    if (durationMilliseconds > 0) {
        toast->m_remainingMilliseconds = durationMilliseconds;
        toast->m_timer->start(durationMilliseconds);
    }
    return toast;
}

ToastNotification *ToastNotification::showSuccess(
    QWidget *anchor, const QString &message, ThemeService *themeService,
    int durationMilliseconds)
{
    return showMessage(anchor, message, Level::Success, durationMilliseconds,
                       themeService);
}

ToastNotification *ToastNotification::showWarning(
    QWidget *anchor, const QString &message, ThemeService *themeService,
    int durationMilliseconds)
{
    return showMessage(anchor, message, Level::Warning, durationMilliseconds,
                       themeService);
}

ToastNotification *ToastNotification::showError(
    QWidget *anchor, const QString &message, ThemeService *themeService,
    int durationMilliseconds)
{
    return showMessage(anchor, message, Level::Error, durationMilliseconds,
                       themeService);
}

ToastNotification::ToastNotification(QWidget *anchor, const QString &message, Level level,
                                     int durationMilliseconds, ThemeService *themeService)
    : QWidget(nullptr), m_anchor(anchor), m_anchorIdentity(anchor),
      m_themeService(themeService), m_durationMilliseconds(durationMilliseconds),
      m_remainingMilliseconds(durationMilliseconds), m_level(level)
{
    setObjectName(QStringLiteral("DesignToast"));
    setProperty("level", static_cast<int>(level));
    setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setMouseTracking(true);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(Spacing::ControlPadding);
    layout->setSpacing(Spacing::ControlGap);
    m_label = new QLabel(message, this);
    m_label->setObjectName(QStringLiteral("DesignToastLabel"));
    m_label->setWordWrap(true);
    layout->addWidget(m_label);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this] { close(); });
    m_positionAnimation = new QPropertyAnimation(this, "pos", this);
    m_positionAnimation->setEasingCurve(QEasingCurve::OutCubic);
    m_opacityAnimation = new QPropertyAnimation(this, "windowOpacity", this);
    m_opacityAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_opacityAnimation, &QPropertyAnimation::finished, this, [this] {
        if (m_closing) completeExit();
    });
    if (m_anchor) {
        m_anchor->installEventFilter(this);
        connect(m_anchor, &QObject::destroyed, this,
                [this, identity = m_anchorIdentity](QObject *) {
            dismissForDestroyedAnchor(identity);
        });
    }
    if (qApp) {
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
            dismissForDestroyedAnchor(m_anchorIdentity);
        });
    }
    if (m_themeService) {
        connect(m_themeService, &ThemeService::themeChanged, this,
                [this] { update(); });
    }
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel level) { settleForMotionLevel(level); });
    adjustSize();
}

ToastNotification::~ToastNotification()
{
    if (m_positionAnimation) m_positionAnimation->stop();
    if (m_opacityAnimation) m_opacityAnimation->stop();
    if (m_anchor) m_anchor->removeEventFilter(this);
    activeToasts.removeAll(this);
}

ToastNotification::Level ToastNotification::level() const noexcept
{
    return m_level;
}

void ToastNotification::prepareShow()
{
    m_entering = true;
    if (motion::Motion::isFull()) {
        setWindowOpacity(0.0);
    } else if (motion::Motion::isReduced()) {
        setWindowOpacity(0.0);
    } else {
        setWindowOpacity(1.0);
    }
}

void ToastNotification::startEnterAnimation()
{
    m_shownOnce = true;
    if (!isVisible()) return;
    if (motion::Motion::isFull()) {
        setWindowOpacity(0.0);
        m_opacityAnimation->stop();
        m_opacityAnimation->setDuration(enterDuration);
        m_opacityAnimation->setStartValue(0.0);
        m_opacityAnimation->setEndValue(1.0);
        m_opacityAnimation->start();
        m_positionAnimation->stop();
        m_positionAnimation->setDuration(enterDuration);
        m_positionAnimation->setStartValue(m_targetPosition + QPoint(0, enterOffset));
        m_positionAnimation->setEndValue(m_targetPosition);
        m_positionAnimation->start();
    } else if (motion::Motion::isReduced()) {
        // Reduced mode keeps a brief opacity cue without positional motion.
        setWindowOpacity(0.0);
        m_opacityAnimation->stop();
        m_opacityAnimation->setDuration(
            motion::Motion::feedbackDuration(enterDuration));
        m_opacityAnimation->setStartValue(0.0);
        m_opacityAnimation->setEndValue(1.0);
        m_opacityAnimation->start();
    } else {
        m_opacityAnimation->stop();
        m_positionAnimation->stop();
        setWindowOpacity(1.0);
        move(m_targetPosition);
    }
    m_entering = false;
}

void ToastNotification::setTargetPosition(const QPoint &target)
{
    if (m_hasTargetPosition && m_targetPosition == target) return;
    m_targetPosition = target;
    m_hasTargetPosition = true;
    if (!m_shownOnce) {
        // First placement happens before show(): the first exposed frame is
        // already anchored in the group's computed stack.
        if (motion::Motion::isFull())
            move(target + QPoint(0, enterOffset));
        else
            move(target);
        return;
    }
    if (m_closing || m_closed) return;
    if (!motion::Motion::isFull()) {
        m_positionAnimation->stop();
        move(target);
        return;
    }
    if (pos() == target) {
        m_positionAnimation->stop();
        return;
    }
    const QPoint from = pos();
    m_positionAnimation->stop();
    m_positionAnimation->setDuration(repositionDuration);
    m_positionAnimation->setStartValue(from);
    m_positionAnimation->setEndValue(target);
    m_positionAnimation->start();
}

QPoint ToastNotification::groupTargetPosition(int offset) const
{
    if (m_anchor) {
        const QPoint topLeft = m_anchor->mapToGlobal(m_anchor->rect().topLeft());
        return QPoint(topLeft.x() + m_anchor->width() - width() - anchorMargin,
                      topLeft.y() + anchorMargin + offset);
    }
    const QScreen *screen = QApplication::primaryScreen();
    const QRect available = screen != nullptr
        ? screen->availableGeometry() : QRect(0, 0, 800, 600);
    return QPoint(available.right() - width() - anchorMargin,
                  available.top() + anchorMargin + offset);
}

void ToastNotification::repositionGroup(QWidget *anchor)
{
    int yOffset = 0;
    for (const QPointer<ToastNotification> &toast : std::as_const(activeToasts)) {
        if (!toast || toast->m_closed || toast->m_closing) continue;
        if (!anchor) {
            if (toast->m_anchor) continue;
        } else if (toast->m_anchor != anchor || toast->m_anchorIdentity != anchor) {
            continue;
        }
        toast->setTargetPosition(toast->groupTargetPosition(yOffset));
        yOffset += toast->height() + groupSpacing;
    }
}

bool ToastNotification::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_anchor && (event->type() == QEvent::Resize
                                || event->type() == QEvent::Move)) {
        repositionGroup(m_anchor);
    }
    return QWidget::eventFilter(watched, event);
}

void ToastNotification::pauseDwell()
{
    if (m_durationMilliseconds <= 0 || m_closing || m_closed) return;
    if (m_timer->isActive()) {
        m_remainingMilliseconds = qMax(0, m_timer->remainingTime());
        m_timer->stop();
    }
    m_hovered = true;
}

void ToastNotification::resumeDwell()
{
    if (!m_hovered) return;
    m_hovered = false;
    if (m_durationMilliseconds <= 0 || m_closing || m_closed) return;
    if (m_remainingMilliseconds <= 0) {
        close();
        return;
    }
    m_timer->start(m_remainingMilliseconds);
}

void ToastNotification::enterEvent(QEnterEvent *event)
{
    pauseDwell();
    QWidget::enterEvent(event);
}

void ToastNotification::leaveEvent(QEvent *event)
{
    resumeDwell();
    QWidget::leaveEvent(event);
}

void ToastNotification::startExitTransition()
{
    m_closing = true;
    m_timer->stop();
    m_positionAnimation->stop();
    m_opacityAnimation->stop();
    m_opacityAnimation->setDuration(
        motion::Motion::isReduced() ? motion::Motion::feedbackDuration(exitDuration)
                                    : exitDuration);
    m_opacityAnimation->setStartValue(windowOpacity());
    m_opacityAnimation->setEndValue(0.0);
    m_opacityAnimation->start();
}

void ToastNotification::settleForMotionLevel(motion::MotionLevel level)
{
    if (level == motion::MotionLevel::Full || m_closed || m_cleaned)
        return;
    if (m_closing) {
        // An exit already in progress completes exactly once on a tier switch.
        m_positionAnimation->stop();
        m_opacityAnimation->stop();
        completeExit();
        return;
    }
    // Entering or repositioning finishes at its final anchor position. Reduced
    // mode may keep only a short opacity feedback; Off snaps to full opacity.
    m_positionAnimation->stop();
    if (m_hasTargetPosition)
        move(m_targetPosition);
    if (level == motion::MotionLevel::Reduced) {
        const qreal current = windowOpacity();
        m_opacityAnimation->stop();
        if (isVisible() && current < 1.0 - 1e-4) {
            const int duration = motion::Motion::feedbackDuration(enterDuration);
            if (duration > 0) {
                m_opacityAnimation->setDuration(duration);
                m_opacityAnimation->setStartValue(current);
                m_opacityAnimation->setEndValue(1.0);
                m_opacityAnimation->start();
            } else {
                setWindowOpacity(1.0);
            }
        } else {
            setWindowOpacity(1.0);
        }
    } else {
        m_opacityAnimation->stop();
        setWindowOpacity(1.0);
    }
    m_entering = false;
}

void ToastNotification::cleanupOnce(bool repositionRemaining)
{
    if (m_cleaned) return;
    m_cleaned = true;
    m_closed = true;
    m_timer->stop();
    m_positionAnimation->stop();
    m_opacityAnimation->stop();
    const bool screenGroup = m_anchor == nullptr && m_anchorIdentity == nullptr;
    if (m_anchor) m_anchor->removeEventFilter(this);
    activeToasts.removeAll(this);
    QPointer<QWidget> anchor = m_anchor;
    m_anchor = nullptr;
    m_anchorIdentity = nullptr;
    if (repositionRemaining) {
        if (anchor)
            repositionGroup(anchor);
        else if (screenGroup)
            repositionGroup(nullptr);
    }
}

void ToastNotification::completeExit()
{
    if (m_closed || m_cleaned) return;
    cleanupOnce(true);
    QWidget::close();
}

void ToastNotification::closeEvent(QCloseEvent *event)
{
    if (m_closed || m_cleaned) {
        event->accept();
        return;
    }
    if (m_closing) {
        event->ignore();
        return;
    }
    m_closing = true;
    m_timer->stop();
    if (isVisible() && motion::Motion::enabled()) {
        startExitTransition();
        event->ignore();
        return;
    }
    cleanupOnce(true);
    event->accept();
}

void ToastNotification::dismissForDestroyedAnchor(const QObject *anchor)
{
    if (m_cleaned) return;
    m_closing = true;
    m_timer->stop();
    if (m_positionAnimation) m_positionAnimation->stop();
    if (m_opacityAnimation) m_opacityAnimation->stop();
    if (anchor == nullptr || m_anchorIdentity == anchor) {
        // Anchor is being destroyed; clear QPointer before cleanup so it never
        // calls removeEventFilter through a partially destroyed widget.
        m_anchor = nullptr;
        cleanupOnce(false);
    }
    m_anchor = nullptr;
    m_anchorIdentity = nullptr;
    hide();
    deleteLater();
}

void ToastNotification::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    ThemeTokens tokens = m_themeService
                             ? ThemeService::tokens(m_themeService->current(),
                                                    m_themeService->customPrimary())
                             : ThemeService::tokens(ThemeId::Light);
    QColor edge(tokens.info);
    if (m_level == Level::Success) edge = QColor(tokens.success);
    if (m_level == Level::Warning) edge = QColor(tokens.warning);
    if (m_level == Level::Error) edge = QColor(tokens.error);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path = chamferPath(rect().adjusted(1, 1, -1, -1), 8);
    painter.fillPath(path, QColor(tokens.background));
    painter.setPen(QPen(edge, 2));
    painter.drawPath(path);
}

} // namespace darkeye
