#include "ui/layouts/myads/PaneWidget.h"

#include <QCoreApplication>
#include <QApplication>
#include <QCloseEvent>
#include <QCursor>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QHash>
#include <QHoverEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QProxyStyle>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopeGuard>
#include <QSet>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyleOptionTab>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTabBar>
#include <QHBoxLayout>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <QAbstractAnimation>
#include <QResizeEvent>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <functional>
#include "motion/Motion.h"
#include <optional>

namespace darkeye::myads {
namespace {

constexpr int TabBevel = 8;
constexpr qreal TabOutlineWidth = 1;
constexpr qreal TabHighlightWidth = 2;
constexpr int PreferredTabWidth = 168;
constexpr int MinimumTabWidth = 120;
// Tab switches follow the shared motion spec: 120-160 ms colour cross-fades
// plus an optional slight content fade, never a sliding page transition.
constexpr int TabSwitchDurationMs = 140;
// Releasing a dragged tab eases the remaining travel into the slot in 80-140 ms.
constexpr int TabSettleDurationMs = 120;
constexpr int TabReorderDurationMs = 200;
// P0 tab add/close motion: 140 ms width expand + label fade-in for new tabs,
// 120 ms width collapse + label fade-out for an accepted close, 160 ms smooth
// reclaim of held tab widths when the pointer leaves the strip, and a 90 ms
// opacity fade for appearing close buttons.
constexpr int TabAddDurationMs = 140;
constexpr int TabCloseDurationMs = 120;
constexpr int TabReclaimDurationMs = 160;
constexpr int CloseButtonFadeDurationMs = 90;
constexpr qreal TabContentFadeStrength = 0.45;

// Reorder stacked pages to follow a tab move while keeping the current page
// current. Removing the current page would make QStackedLayout pick another
// page, emit currentChanged and move keyboard focus for a frame.
void moveStackedPage(QStackedWidget *stack, int from, int to)
{
    if (!stack || from == to || from < 0 || to < 0 || from >= stack->count() ||
        to >= stack->count())
        return;
    if (stack->widget(from) != stack->currentWidget()) {
        QWidget *page = stack->widget(from);
        stack->removeWidget(page);
        stack->insertWidget(to, page);
        return;
    }
    // The moved page is visible: rotate the hidden pages around it instead.
    if (from < to) {
        for (int index = from + 1; index <= to; ++index) {
            QWidget *page = stack->widget(index);
            stack->removeWidget(page);
            stack->insertWidget(index - 1, page);
        }
    } else {
        for (int index = from - 1; index >= to; --index) {
            QWidget *page = stack->widget(index);
            stack->removeWidget(page);
            stack->insertWidget(index + 1, page);
        }
    }
}

void drawTabStrip(QPainter &painter, int width, const QColor &strip,
                  const QColor &border, const QColor &gap)
{
    painter.fillRect(0, 0, width, DockTabBarHeight - 1, strip);
    painter.fillRect(0, DockTabBarHeight - 1, width, 1, border);
    painter.fillRect(0, DockTabBarHeight, width, DockGap, gap);
}

void drawBeveledTab(QPainter *painter, const QRectF &bounds, const QColor &color, qreal detached)
{
    const qreal top = bounds.top();
    const qreal bottom = bounds.bottom();
    const qreal bevel = qMin<qreal>(TabBevel, bounds.width() / 4);
    const qreal shoulderInset = bevel * (1 - detached);
    const qreal left = bounds.left() + shoulderInset;
    const qreal right = bounds.right() - shoulderInset;
    const qreal footInset = bevel * (2 * detached - 1);
    const QPolygonF outline{
        {left + footInset, bottom}, {left, bottom - bevel},
        {left, top + bevel}, {left + bevel, top},
        {right - bevel, top}, {right, top + bevel},
        {right, bottom - bevel}, {right - footInset, bottom},
    };
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawPolygon(outline);
    painter->restore();
}

QPolygonF attachedTabContour(const QRectF &bounds, qreal inset, qreal extension = 0)
{
    constexpr qreal diagonal = 1.4142135623730951; // sqrt(2) for the 45-degree bevels
    const qreal bevel = qMin<qreal>(TabBevel, bounds.width() / 4);
    const qreal left = bounds.left() + bevel;
    const qreal right = bounds.right() - bevel;
    const qreal top = bounds.top();
    const qreal bottom = bounds.bottom();
    // Intersect the inset diagonal with the inset horizontal and vertical edges.
    const qreal shoulderOffset = (diagonal - 1) * inset;
    const qreal leftFoot = bounds.left() + diagonal * inset;
    const qreal rightFoot = bounds.right() - diagonal * inset;
    QPolygonF contour{
        {leftFoot, bottom}, {left + inset, bottom - bevel + shoulderOffset},
        {left + inset, top + bevel + shoulderOffset}, {left + bevel + shoulderOffset, top + inset},
        {right - bevel - shoulderOffset, top + inset}, {right - inset, top + bevel + shoulderOffset},
        {right - inset, bottom - bevel + shoulderOffset}, {rightFoot, bottom},
    };
    if (extension > 0) {
        contour.append({rightFoot, bottom + extension});
        contour.append({leftFoot, bottom + extension});
    }
    return contour;
}

QIcon closeIcon(const QColor &color)
{
    QPixmap pixmap(24, 24);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(6, 6), QPointF(18, 18));
    painter.drawLine(QPointF(18, 6), QPointF(6, 18));
    return QIcon(pixmap);
}

class FadeToolButton final : public QToolButton
{
public:
    explicit FadeToolButton(QWidget *parent) : QToolButton(parent)
    {
        setProperty("closeButtonFadeDurationMs", CloseButtonFadeDurationMs);
        setProperty("fadeDurationMs", CloseButtonFadeDurationMs);
        setProperty("closeButtonOpacity", 0.0);
        setProperty("fadeProgress", 0.0);
        setProperty("fadeActive", false);
        setProperty("closeButtonFadeActive", false);
        m_fade.setDuration(CloseButtonFadeDurationMs);
        m_fade.setEasingCurve(QEasingCurve::OutCubic);
        m_fade.setStartValue(0.0);
        m_fade.setEndValue(1.0);
        connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            setOpacityValue(value.toReal());
        });
        connect(&m_fade, &QVariantAnimation::finished, this, [this] {
            setProperty("fadeActive", false);
            setProperty("closeButtonFadeActive", false);
            m_fade.stop();
            setOpacityValue(1.0);
        });
        hide();
    }

    [[nodiscard]] qreal opacity() const noexcept { return m_opacity; }

    // Only appearing buttons fade in (90 ms); hiding stays immediate so tab
    // changes never leave a ghost button under the pointer.
    void setShownFaded(bool shown)
    {
        if (shown) {
            if (m_targetVisible) return;
            m_targetVisible = true;
            m_fade.stop();
            setOpacityValue(0.0);
            show();
            setProperty("fadeActive", true);
            setProperty("closeButtonFadeActive", true);
            m_fade.start();
            return;
        }
        if (!m_targetVisible && !isVisible()) return;
        m_targetVisible = false;
        m_fade.stop();
        setProperty("fadeActive", false);
        setProperty("closeButtonFadeActive", false);
        setOpacityValue(0.0);
        hide();
    }

    [[nodiscard]] QPixmap renderPixmapFullOpacity() const
    {
        const qreal dpr = devicePixelRatioF();
        QPixmap pixmap(size() * dpr);
        pixmap.setDevicePixelRatio(dpr);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        QStyleOptionToolButton option;
        const_cast<FadeToolButton *>(this)->initStyleOption(&option);
        style()->drawComplexControl(QStyle::CC_ToolButton, &option, &painter, this);
        return pixmap;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (m_opacity <= 0.001) return;
        QStylePainter painter(this);
        painter.setOpacity(m_opacity);
        QStyleOptionToolButton option;
        initStyleOption(&option);
        painter.drawComplexControl(QStyle::CC_ToolButton, option);
    }

private:
    void setOpacityValue(qreal opacity)
    {
        m_opacity = qBound<qreal>(0.0, opacity, 1.0);
        setProperty("closeButtonOpacity", m_opacity);
        setProperty("fadeProgress", m_opacity);
        update();
    }

    QVariantAnimation m_fade;
    qreal m_opacity = 0.0;
    bool m_targetVisible = false;
};

class DockTabStyle final : public QProxyStyle
{
public:
    DockTabStyle() : QProxyStyle(QStringLiteral("Fusion")) {}

    void setColors(const DockTheme &theme)
    {
        m_strip = theme.tabBarBackground;
        m_selected = theme.tabSelected;
        m_border = theme.border;
        m_gap = theme.background;
        m_primary = theme.primary;
    }

    bool setActivePane(bool active)
    {
        if (m_activePane == active) return false;
        m_activePane = active;
        return true;
    }

    void drawStrip(QPainter &painter, int width) const
    {
        drawTabStrip(painter, width, m_strip, m_border, m_gap);
    }

    void setDragPosition(QStyleOptionTab::TabPosition position)
    {
        m_dragPosition = position;
    }

    int pixelMetric(PixelMetric metric, const QStyleOption *option,
                    const QWidget *widget) const override
    {
        // The drag pixmap needs room for the lower bevel on both sides.
        if (metric == PM_TabBarTabOverlap) return TabBevel;
        if (metric == PM_TabBarTabHSpace) return 20;
        if (metric == PM_TabBarTabShiftVertical) return 0;
        return QProxyStyle::pixelMetric(metric, option, widget);
    }

    QRect subElementRect(SubElement element, const QStyleOption *option,
                         const QWidget *widget) const override
    {
        const QRect bounds = QProxyStyle::subElementRect(element, option, widget);
        const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option);
        if (element == SE_TabBarTabText && tab && !tab->text.isEmpty()) {
            const auto position = tab->position == QStyleOptionTab::Moving ? m_dragPosition : tab->position;
            if (position == QStyleOptionTab::Beginning || position == QStyleOptionTab::OnlyOneTab) {
                // The outer shoulder sits one bevel inside the tab's layout rect.
                QRect title = visualRect(tab->direction, tab->rect, bounds);
                title.setLeft(title.left() + qBound(0, title.width(), TabBevel));
                return visualRect(tab->direction, tab->rect, title);
            }
        }
        if (element != SE_TabBarTabRightButton || !tab || tab->rightButtonSize.isEmpty())
            return bounds;

        const QRect title = QProxyStyle::subElementRect(SE_TabBarTabText, tab, widget);
        // Use the same inset for every tab so the button keeps its position
        // when a reorder moves the tab between the middle and end of the bar.
        const int trailingInset = TabBevel / 2;
        QRect logicalButton = visualRect(tab->direction, tab->rect, bounds);
        const QRect logicalTitle = visualRect(tab->direction, tab->rect, title);
        const int titleEnd = logicalTitle.right() + 1;
        const int edge = tab->rect.right() + 1 - trailingInset;
        logicalButton.moveLeft((titleEnd + edge - logicalButton.width()) / 2);
        return visualRect(tab->direction, tab->rect, logicalButton);
    }

    QRectF selectedTabBounds(const QStyleOptionTab &tab) const
    {
        const QRectF bounds(tab.rect);
        const qreal bevel = qMin<qreal>(TabBevel, bounds.width() / 4);
        const bool rtl = tab.direction == Qt::RightToLeft;
        const auto position = tab.position == QStyleOptionTab::Moving ? m_dragPosition : tab.position;
        const bool single = position == QStyleOptionTab::OnlyOneTab;
        const bool first = position == QStyleOptionTab::Beginning;
        const bool last = position == QStyleOptionTab::End;
        // Internal shoulders meet at the tab boundary, with the feet overlapping below.
        const qreal leftOverlap = single || (rtl ? last : first) ? 0 : bevel;
        const qreal rightOverlap = single || (rtl ? first : last) ? 0 : bevel;
        return bounds.adjusted(-leftOverlap, 0, rightOverlap, 0);
    }

    QColor selectedColor() const { return m_selected; }

    void setLabelOpacityProvider(std::function<qreal(const QStyleOptionTab &)> provider)
    {
        m_labelOpacityProvider = std::move(provider);
    }

    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                     const QWidget *widget) const override
    {
        const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option);
        if (element == CE_TabBarTabLabel && tab) {
            const qreal opacity = m_labelOpacityProvider ? m_labelOpacityProvider(*tab) : 1.0;
            if (opacity <= 0.001) return;
            painter->save();
            if (opacity < 0.999) painter->setOpacity(painter->opacity() * opacity);
            if (m_activePane && tab->state.testFlag(State_Selected)) {
                QFont titleFont = painter->font();
                titleFont.setBold(true);
                painter->setFont(titleFont);

                QStyleOptionTab label = *tab;
                label.palette.setColor(QPalette::WindowText, m_primary);
                label.palette.setColor(QPalette::ButtonText, m_primary);
                label.fontMetrics = painter->fontMetrics();
                const int textWidth = subElementRect(SE_TabBarTabText, &label, widget).width();
                label.text = label.fontMetrics.elidedText(label.text, Qt::ElideRight, textWidth, Qt::TextShowMnemonic);
                QProxyStyle::drawControl(element, &label, painter, widget);
            } else {
                QProxyStyle::drawControl(element, option, painter, widget);
            }
            painter->restore();
            return;
        }

        if (element != CE_TabBarTabShape || !tab) {
            QProxyStyle::drawControl(element, option, painter, widget);
            return;
        }

        if (tab->state.testFlag(State_Selected)) {
            const QRectF bounds = selectedTabBounds(*tab);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(m_border);
            painter->drawPolygon(attachedTabContour(bounds, 0));
            painter->setBrush(m_gap);
            painter->drawPolygon(attachedTabContour(bounds, TabOutlineWidth));
            painter->setBrush(m_selected);
            painter->drawPolygon(attachedTabContour(bounds, TabOutlineWidth + TabHighlightWidth,
                                                     DockGap));
            painter->restore();
        } else if (tab->position != QStyleOptionTab::Beginning
                   && tab->position != QStyleOptionTab::OnlyOneTab
                   && tab->selectedPosition != QStyleOptionTab::PreviousIsSelected) {
            const int x = tab->direction == Qt::RightToLeft ? tab->rect.right() : tab->rect.left();
            const int inset = tab->rect.height() / 3;
            painter->fillRect(QRect(x, tab->rect.top() + inset, 1,
                                    tab->rect.height() - 2 * inset), m_border);
        }
    }

private:
    QColor m_strip;
    QColor m_selected;
    QColor m_border;
    QColor m_gap;
    QColor m_primary;
    bool m_activePane = false;
    QStyleOptionTab::TabPosition m_dragPosition = QStyleOptionTab::OnlyOneTab;
    std::function<qreal(const QStyleOptionTab &)> m_labelOpacityProvider;
};

class TabContentFade final : public QWidget
{
public:
    explicit TabContentFade(QWidget *parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("MyAdsTabContentFade"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
        m_animation.setDuration(TabSwitchDurationMs);
        m_animation.setEasingCurve(QEasingCurve::InOutCubic);
        m_animation.setStartValue(0.0);
        m_animation.setEndValue(1.0);
        setProperty("fadeDurationMs", TabSwitchDurationMs);
        setProperty("fadeActive", false);
        setProperty("fadeProgress", 1.0);
        connect(&m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_progress = value.toReal();
            setProperty("fadeProgress", m_progress);
            update();
        });
        connect(&m_animation, &QVariantAnimation::finished, this, [this] {
            m_progress = 1.0;
            setProperty("fadeProgress", 1.0);
            setProperty("fadeActive", false);
            hide();
        });
        hide();
    }

    void setBaseColor(const QColor &color)
    {
        m_color = color;
        update();
    }

    void play(const QRect &area)
    {
        setGeometry(area);
        m_progress = 0.0;
        setProperty("fadeProgress", 0.0);
        setProperty("fadeActive", true);
        m_animation.stop();
        show();
        raise();
        m_animation.start();
        update();
    }

    void cancel()
    {
        m_animation.stop();
        m_progress = 1.0;
        setProperty("fadeProgress", 1.0);
        setProperty("fadeActive", false);
        hide();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (m_progress >= 1.0) return;
        QColor tint = m_color;
        tint.setAlphaF((1.0 - m_progress) * TabContentFadeStrength);
        QPainter painter(this);
        painter.fillRect(rect(), tint);
    }

private:
    QColor m_color = Qt::white;
    qreal m_progress = 1.0;
    QVariantAnimation m_animation;
};

class DetachedTabPreview final : public QWidget
{
public:
    DetachedTabPreview(QPixmap label, const QRectF &startBounds, const QRect &tabBounds,
                       const QColor &color, const QPoint &hotSpot)
        : QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput |
                               Qt::WindowDoesNotAcceptFocus),
          m_label(std::move(label)), m_startBounds(startBounds), m_tabBounds(tabBounds),
          m_color(color), m_hotSpot(hotSpot), m_morph(this)
    {
        setObjectName(QStringLiteral("MyAdsDetachedTabPreview"));
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        resize(m_label.deviceIndependentSize().toSize());
        m_morph.setDuration(160);
        m_morph.setStartValue(0.0);
        m_morph.setEndValue(1.0);
        m_morph.setEasingCurve(QEasingCurve::OutCubic);
        connect(&m_morph, &QVariantAnimation::valueChanged, this, [this] { update(); });
        connect(&m_followCursor, &QTimer::timeout, this, [this] {
            const QPoint position = QCursor::pos() - m_hotSpot;
            if (pos() != position) move(position);
        });
    }

    // Hide the floating preview right when the drag ends. On macOS a rejected
    // drop (for example dragging a tab back onto its own pane) keeps
    // QDrag::exec() blocked while AppKit plays its slide-back animation, so
    // waiting for exec() to return would leave the tab label hovering ~1s.
    void stop()
    {
        m_followCursor.stop();
        hide();
    }

    void start(const QPoint &cursorPosition)
    {
        move(cursorPosition - m_hotSpot);
        show();
        if (motion::Motion::isOff()) {
            m_morph.stop();
            m_morphActive = false;
        } else {
            m_morph.stop();
            m_morph.setDuration(motion::Motion::isReduced()
                ? motion::Motion::feedbackDuration(160) : 160);
            m_morphActive = true;
            m_morph.start();
        }
        m_followCursor.start(16);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const qreal progress = m_morphActive ? m_morph.currentValue().toReal() : 1.0;
        const QPointF topLeft = m_startBounds.topLeft()
            + (m_tabBounds.topLeft() - m_startBounds.topLeft()) * progress;
        const QSizeF size = m_startBounds.size()
            + (m_tabBounds.size() - m_startBounds.size()) * progress;
        drawBeveledTab(&painter, QRectF(topLeft, size), m_color, progress);
        painter.drawPixmap(0, 0, m_label);
    }

private:
    QPixmap m_label;
    QRectF m_startBounds;
    QRectF m_tabBounds;
    QColor m_color;
    QPoint m_hotSpot;
    QVariantAnimation m_morph;
    bool m_morphActive = false;
    QTimer m_followCursor;
};

class TabReorderAnimation final : public QWidget
{
public:
    struct Tab
    {
        QString id;
        QPixmap pixmap;
        QPoint start;
        QPoint end;
    };

    enum class State { Idle, Dragging, Settling };

    TabReorderAnimation(const DockTabStyle &tabStyle, QWidget *parent)
        : QWidget(parent), m_tabStyle(tabStyle)
    {
        setObjectName(QStringLiteral("MyAdsTabReorderAnimation"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        m_animation.setDuration(TabReorderDurationMs);
        m_animation.setStartValue(0.0);
        m_animation.setEndValue(1.0);
        connect(&m_animation, &QVariantAnimation::valueChanged, this, [this] { update(); });
        connect(&m_animation, &QVariantAnimation::finished, this, [this] {
            if (m_state == State::Settling) finish();
        });
        setState(State::Idle);
        hide();
    }

    void start(QList<Tab> tabs, QPixmap draggedTab, const QString &draggedId,
               const QPoint &draggedEnd)
    {
        m_animation.stop();
        if (motion::Motion::isOff()) {
            m_tabs.clear();
            m_draggedTab = {};
            m_draggedId.clear();
            setState(State::Idle);
            hide();
            return;
        }
        m_tabs = std::move(tabs);
        m_draggedTab = std::move(draggedTab);
        m_draggedId = draggedId;
        m_draggedEnd = draggedEnd;
        m_animation.setDuration(motion::Motion::isReduced()
            ? motion::Motion::feedbackDuration(TabReorderDurationMs)
            : TabReorderDurationMs);
        setGeometry(parentWidget()->rect());
        raise();
        show();
        setState(State::Dragging);
        m_animation.start();
    }

    // Pointer released: keep the overlay alive so the dragged tab and any tabs
    // still travelling between slots finish their remaining displacement
    // instead of snapping there. Completed tabs only have zero distance left.
    void settle()
    {
        if (m_state != State::Dragging) return;
        const qreal eased = m_slideCurve.valueForProgress(m_animation.currentValue().toReal());
        QList<Tab> tabs;
        tabs.reserve(m_tabs.size() + (m_draggedTab.isNull() ? 0 : 1));
        for (Tab tab : m_tabs) {
            tab.start = tab.start + (tab.end - tab.start) * eased;
            tabs.append(tab);
        }
        if (!m_draggedTab.isNull()) {
            tabs.append({m_draggedId, m_draggedTab, m_draggedPosition, m_draggedEnd});
            m_draggedTab = {};
            m_draggedId.clear();
        }
        m_animation.stop();
        if (motion::Motion::isOff()) {
            finish();
            return;
        }
        m_tabs = std::move(tabs);
        m_animation.setDuration(motion::Motion::isReduced()
            ? motion::Motion::feedbackDuration(TabSettleDurationMs)
            : TabSettleDurationMs);
        setState(State::Settling);
        m_animation.start();
        update();
    }

    void finish()
    {
        // Reset the state before stopping so a late finished() is ignored.
        setState(State::Idle);
        m_animation.stop();
        hide();
        m_tabs.clear();
        m_draggedTab = {};
        m_draggedId.clear();
    }

    bool isDragging() const { return m_state == State::Dragging; }

    QHash<QString, QPoint> positions() const
    {
        QHash<QString, QPoint> result;
        for (const auto &tab : m_tabs) result.insert(tab.id, position(tab));
        return result;
    }

    void moveDraggedTab(const QPoint &position)
    {
        if (m_state == State::Settling) return;
        m_draggedPosition = position;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        m_tabStyle.drawStrip(painter, width());
        for (const auto &tab : m_tabs)
            painter.drawPixmap(position(tab), tab.pixmap);
        if (!m_draggedTab.isNull()) painter.drawPixmap(m_draggedPosition, m_draggedTab);
    }

private:
    void setState(State state)
    {
        m_state = state;
        const char *name = state == State::Dragging ? "dragging"
            : state == State::Settling               ? "settling"
                                                     : "idle";
        setProperty("reorderState", QString::fromLatin1(name));
    }

    QPoint position(const Tab &tab) const
    {
        const qreal progress = m_animation.currentValue().toReal();
        return tab.start + (tab.end - tab.start) * m_slideCurve.valueForProgress(progress);
    }

    const DockTabStyle &m_tabStyle;
    QVariantAnimation m_animation;
    QList<Tab> m_tabs;
    QPixmap m_draggedTab;
    QString m_draggedId;
    QPoint m_draggedPosition;
    QPoint m_draggedEnd;
    State m_state = State::Idle;
    const QEasingCurve m_slideCurve{QEasingCurve::OutCubic};
};

// Pixel overlay reused for tab close transitions: the tab bar removes the tab
// immediately (so page lifetime, content counts and held widths stay stable),
// while this overlay paints the closing tab collapsing and the remaining tabs
// sliding from their pre-close rects to the settled layout.
class TabTransitionOverlay final : public QWidget
{
public:
    struct Tab
    {
        QString id;
        QStyleOptionTab option;
        QRectF start;
        QRectF end;
        qreal labelStart = 1.0;
        qreal labelEnd = 1.0;
        bool removed = false;
        QPixmap buttonPixmap;
        bool hasButton = false;
        qreal buttonOpacity = 1.0;
        QPointer<QWidget> liveButton;
    };

    TabTransitionOverlay(QTabBar *bar, DockTabStyle *style)
        : QWidget(bar), m_bar(bar), m_tabStyle(style)
    {
        setObjectName(QStringLiteral("MyAdsTabAnimationOverlay"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
        setProperty("animationKind", QStringLiteral("none"));
        setProperty("animationActive", false);
        setProperty("animationProgress", 1.0);
        setProperty("tabCloseProgress", 1.0);
        setProperty("animationDurationMs", 0);
        m_animation.setStartValue(0.0);
        m_animation.setEndValue(1.0);
        m_animation.setEasingCurve(QEasingCurve::Linear);
        connect(&m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_progress = value.toReal();
            setProperty("animationProgress", m_progress);
            setProperty("tabCloseProgress", m_progress);
            if (m_progressCallback) m_progressCallback(m_progress);
            update();
        });
        connect(&m_animation, &QVariantAnimation::finished, this, [this] { finish(); });
        hide();
    }

    void setProgressCallback(std::function<void(qreal)> callback)
    {
        m_progressCallback = std::move(callback);
    }

    void setFinishedCallback(std::function<void()> callback)
    {
        m_finishedCallback = std::move(callback);
    }

    void startClose(QList<Tab> tabs, int durationMs)
    {
        m_animation.stop();
        m_tabs = std::move(tabs);
        m_kind = QStringLiteral("close");
        m_progress = 0.0;
        m_curve = QEasingCurve(QEasingCurve::OutCubic);
        setGeometry(m_bar->rect());
        setProperty("animationKind", m_kind);
        setProperty("animationActive", true);
        setProperty("animationProgress", 0.0);
        setProperty("tabCloseProgress", 0.0);
        setProperty("animationDurationMs", durationMs);
        m_animation.setDuration(durationMs);
        show();
        raise();
        update();
        if (m_progressCallback) m_progressCallback(0.0);
        m_animation.start();
    }

    void finish()
    {
        const bool wasActive = !m_kind.isEmpty();
        m_animation.stop();
        m_tabs.clear();
        m_kind.clear();
        m_progress = 1.0;
        setProperty("animationKind", QStringLiteral("none"));
        setProperty("animationActive", false);
        setProperty("animationProgress", 1.0);
        setProperty("tabCloseProgress", 1.0);
        hide();
        if (wasActive && m_finishedCallback) m_finishedCallback();
    }

    [[nodiscard]] bool isActive() const noexcept { return !m_kind.isEmpty(); }
    [[nodiscard]] qreal progress() const noexcept { return m_progress; }
    void syncGeometry() { setGeometry(m_bar->rect()); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        m_tabStyle->drawStrip(painter, width());
        const qreal eased = m_curve.valueForProgress(m_progress);
        QStyle *style = m_bar->style();
        for (const Tab &tab : m_tabs) {
            const QRectF rect(tab.start.x() + (tab.end.x() - tab.start.x()) * eased,
                              tab.start.y() + (tab.end.y() - tab.start.y()) * eased,
                              tab.start.width() + (tab.end.width() - tab.start.width()) * eased,
                              tab.start.height() + (tab.end.height() - tab.start.height()) * eased);
            if (rect.width() < 0.5) continue;
            const QRect drawRect(qRound(rect.x()), qRound(rect.y()),
                                 qMax(1, qRound(rect.width())), qMax(1, qRound(rect.height())));
            QStyleOptionTab shapeOption = tab.option;
            shapeOption.rect = drawRect;
            painter.save();
            style->drawControl(QStyle::CE_TabBarTabShape, &shapeOption, &painter, m_bar);
            painter.restore();

            const qreal labelAlpha = tab.labelStart + (tab.labelEnd - tab.labelStart) * eased;
            if (labelAlpha > 0.001) {
                QStyleOptionTab labelOption = tab.option;
                labelOption.rect = tab.removed ? tab.start.toAlignedRect() : drawRect;
                painter.save();
                painter.setOpacity(labelAlpha);
                if (tab.removed)
                    painter.setClipRect(QRect(qRound(rect.x()), qRound(rect.y()),
                                              qMax(1, qRound(rect.width())),
                                              qMax(1, qRound(rect.height()))));
                style->drawControl(QStyle::CE_TabBarTabLabel, &labelOption, &painter, m_bar);
                painter.restore();
            }

            if (tab.hasButton && !tab.buttonPixmap.isNull()) {
                qreal buttonOpacity = tab.buttonOpacity;
                bool drawButton = true;
                if (!tab.removed && tab.liveButton) {
                    drawButton = tab.liveButton->isVisible();
                    buttonOpacity = tab.liveButton->property("closeButtonOpacity").toReal();
                }
                const qreal buttonAlpha = tab.removed ? labelAlpha * buttonOpacity : buttonOpacity;
                if (drawButton && buttonAlpha > 0.001) {
                    QStyleOptionTab buttonOption = tab.option;
                    buttonOption.rect = drawRect;
                    const QRect buttonRect =
                        style->subElementRect(QStyle::SE_TabBarTabRightButton, &buttonOption, m_bar);
                    painter.save();
                    painter.setOpacity(buttonAlpha);
                    painter.setClipRect(QRect(qRound(rect.x()), qRound(rect.y()),
                                              qMax(1, qRound(rect.width())),
                                              qMax(1, qRound(rect.height()))));
                    painter.drawPixmap(buttonRect.topLeft(), tab.buttonPixmap);
                    painter.restore();
                }
            }
        }
    }

private:
    QTabBar *m_bar;
    DockTabStyle *m_tabStyle;
    QVariantAnimation m_animation;
    QList<Tab> m_tabs;
    QString m_kind;
    qreal m_progress = 1.0;
    QEasingCurve m_curve{QEasingCurve::OutCubic};
    std::function<void(qreal)> m_progressCallback;
    std::function<void()> m_finishedCallback;
};

class DraggableTabBar final : public QTabBar
{
public:
    DraggableTabBar(PaneWidget *pane, QScrollArea *scrollArea, const DockTheme &theme)
        : QTabBar(scrollArea), m_pane(pane), m_scrollArea(scrollArea), m_tabStyle(new DockTabStyle),
          m_reorderAnimation(new TabReorderAnimation(*m_tabStyle, this))
    {
        m_tabStyle->setParent(this);
        m_tabStyle->setColors(theme);
        m_tabStyle->setLabelOpacityProvider(
            [this](const QStyleOptionTab &option) { return labelOpacityFor(option); });
        setStyle(m_tabStyle);
        setObjectName(QStringLiteral("MyAdsTabBar"));
        setFocusPolicy(Qt::TabFocus);
        setDrawBase(false);
        setTabsClosable(true);
        setExpanding(false);
        setElideMode(Qt::ElideRight);
        setUsesScrollButtons(false);
        setFixedHeight(DockTabBarHeight + DockGap);
        setAttribute(Qt::WA_Hover);
        setProperty("tabAddDurationMs", TabAddDurationMs);
        setProperty("tabCloseDurationMs", TabCloseDurationMs);
        setProperty("tabReclaimDurationMs", TabReclaimDurationMs);
        setProperty("closeButtonFadeDurationMs", CloseButtonFadeDurationMs);
        connect(this, &QTabBar::currentChanged, this, [this](int index) {
            revealTab(index);
            updateCloseButtons();
            update();
        });
        m_colorAnimation = new QVariantAnimation(this);
        m_colorAnimation->setDuration(TabSwitchDurationMs);
        m_colorAnimation->setEasingCurve(QEasingCurve::InOutCubic);
        m_colorAnimation->setStartValue(0.0);
        m_colorAnimation->setEndValue(1.0);
        setProperty("tabColorTransitionActive", false);
        setProperty("tabColorProgress", 1.0);
        setProperty("tabTransitionDurationMs", TabSwitchDurationMs);
        connect(m_colorAnimation, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
                    m_colorProgress = value.toReal();
                    setProperty("tabColorProgress", m_colorProgress);
                    update();
                });
        connect(m_colorAnimation, &QVariantAnimation::finished, this, [this] {
            m_colorProgress = 1.0;
            m_beforePixmap = {};
            setProperty("tabColorProgress", 1.0);
            setProperty("tabColorTransitionActive", false);
            update();
        });

        m_transitionOverlay = new TabTransitionOverlay(this, m_tabStyle);
        m_transitionOverlay->setProgressCallback([this](qreal) { updateTabAnimationProperties(); });
        m_transitionOverlay->setFinishedCallback([this] { updateTabAnimationProperties(); });

        m_widthAnimation = new QVariantAnimation(this);
        m_widthAnimation->setStartValue(0.0);
        m_widthAnimation->setEndValue(1.0);
        m_widthAnimation->setEasingCurve(QEasingCurve::Linear);
        connect(m_widthAnimation, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
                    m_widthProgress = value.toReal();
                    const qreal eased = m_widthCurve.valueForProgress(m_widthProgress);
                    if (m_widthKind == WidthAnimationKind::Add) {
                        const qreal start = m_widthStarts.value(m_addTabId, 0.0);
                        const qreal end = m_widthEnds.value(m_addTabId, start);
                        m_animatedWidths.insert(m_addTabId, start + (end - start) * eased);
                        m_addLabelAlpha = eased;
                    } else if (m_widthKind == WidthAnimationKind::Reclaim) {
                        for (auto it = m_widthStarts.cbegin(); it != m_widthStarts.cend(); ++it) {
                            const qreal end = m_widthEnds.value(it.key(), it.value());
                            m_animatedWidths.insert(it.key(), it.value() + (end - it.value()) * eased);
                        }
                    }
                    refreshTabLayout();
                    updateTabAnimationProperties();
                    update();
                });
        connect(m_widthAnimation, &QVariantAnimation::finished, this, [this] {
            if (m_widthKind != WidthAnimationKind::None) finishWidthAnimation();
        });
        updateTabAnimationProperties();
    }

    bool isReorderingTab() const noexcept { return m_reorderingTab; }

    // Ends the floating preview of an in-flight tab drag immediately, without
    // waiting for the native drag loop (and its cancel animation) to finish.
    void hideDetachedPreview()
    {
        if (m_detachedPreview) m_detachedPreview->stop();
    }

    // QTabBar::moveTab shifts the current index when the moved tab spans the
    // selected one. Reordering must not be mistaken for a content switch.
    void reorderTab(int from, int to)
    {
        if (from == to) return;
        m_reorderingTab = true;
        const auto restore = qScopeGuard([this] { m_reorderingTab = false; });
        moveTab(from, to);
    }

    // Snapshot the current tab strip so the selection colours can cross-fade
    // instead of snapping when the current index changes.
    void prepareSelectionTransition()
    {
        m_pendingTransition = false;
        m_pendingPixmap = {};
        if (!isVisible()) return;
        m_pendingPixmap = grab();
        m_pendingTransition = !m_pendingPixmap.isNull();
    }

    void startSelectionTransition()
    {
        if (!m_pendingTransition || m_pendingPixmap.isNull()) return;
        m_pendingTransition = false;
        m_beforePixmap = std::move(m_pendingPixmap);
        m_pendingPixmap = {};
        m_colorProgress = 0.0;
        setProperty("tabColorProgress", 0.0);
        setProperty("tabColorTransitionActive", true);
        m_colorAnimation->stop();
        m_colorAnimation->start();
        update();
    }

    void discardSelectionTransition()
    {
        m_pendingTransition = false;
        m_pendingPixmap = {};
    }

    void finishColorTransition()
    {
        m_colorAnimation->stop();
        m_pendingTransition = false;
        m_pendingPixmap = {};
        m_beforePixmap = {};
        m_colorProgress = 1.0;
        setProperty("tabColorProgress", 1.0);
        setProperty("tabColorTransitionActive", false);
        update();
    }

    void revealTab(int index)
    {
        if (index < 0 || m_pressedIndex >= 0) return;
        const QRect tab = tabRect(index);
        m_scrollArea->ensureVisible(tab.left() + tab.width() / 2, tab.center().y(),
                                    (tab.width() + 1) / 2, 0);
    }

    void updateCloseButtons()
    {
        int hovered = -1;
        const QWidget *viewport = m_scrollArea->viewport();
        if (m_hoverPosition && viewport->rect().contains(viewport->mapFromGlobal(*m_hoverPosition)))
            hovered = tabAt(mapFromGlobal(*m_hoverPosition));

        for (int i = 0; i < count(); ++i) {
            if (FadeToolButton *button = fadeButtonAt(i)) {
                // Keep the button's size reserved so hovering never shifts the tab contents.
                button->setShownFaded(button->isEnabledTo(this) && (i == currentIndex() || i == hovered));
            }
        }
    }

    void applyTheme(const DockTheme &theme)
    {
        finishWidthAnimation();
        finishCloseAnimation();
        m_reorderAnimation->finish();
        finishColorTransition();
        m_tabStyle->setColors(theme);
        update();
    }

    void setActivePane(bool active)
    {
        if (!m_tabStyle->setActivePane(active)) return;
        m_reorderAnimation->finish();
        update();
    }

    void stopAnimations()
    {
        finishWidthAnimation();
        finishCloseAnimation();
        m_reorderAnimation->finish();
    }

    void settleForMotionLevel(motion::MotionLevel level)
    {
        if (level == motion::MotionLevel::Full) return;
        finishWidthAnimation();
        finishCloseAnimation();
        m_reorderAnimation->finish();
        finishColorTransition();
    }

    void snapWidthAnimation() { finishWidthAnimation(); }

    void holdTabWidthsForClose()
    {
        const QWidget *viewport = m_scrollArea->viewport();
        if (m_pane->iconOnly() || !m_heldTabWidths.isEmpty() || count() < 2 ||
            !m_hoverPosition || !viewport->rect().contains(viewport->mapFromGlobal(*m_hoverPosition)))
            return;

        for (int i = 0; i < count(); ++i) {
            if (isTabVisible(i))
                m_heldTabWidths.insert(tabData(i).toString(), tabRect(i).width());
        }
    }

    [[nodiscard]] bool hasHeldTabWidths() const noexcept { return !m_heldTabWidths.isEmpty(); }

    void forgetTabWidth(const QString &contentId)
    {
        m_heldTabWidths.remove(contentId);
    }

    // Expanding the newly inserted tab keeps QTabBar's real layout in sync, so
    // tabRect() itself animates while the label fades in through DockTabStyle.
    void startAddAnimation(const QString &contentId)
    {
        if (contentId.isEmpty() || !m_pane->isVisible() || !isVisible()) return;
        if (indexOfId(contentId) < 0) return;
        finishWidthAnimation();
        finishCloseAnimation();
        if (m_reorderAnimation) m_reorderAnimation->finish();
        refreshTabLayout();
        const int index = indexOfId(contentId);
        if (index < 0) return;
        const int target = tabRect(index).width();
        if (target <= 0) return;

        m_widthKind = WidthAnimationKind::Add;
        m_addTabId = contentId;
        m_lastViewportWidth = m_scrollArea->viewport()->width();
        m_widthStarts.clear();
        m_widthEnds.clear();
        m_animatedWidths.clear();
        m_widthStarts.insert(contentId, 1.0);
        m_widthEnds.insert(contentId, target);
        m_animatedWidths.insert(contentId, 1.0);
        m_addLabelAlpha = 0.0;
        m_widthProgress = 0.0;
        refreshTabLayout();
        m_widthAnimation->stop();
        m_widthAnimation->setDuration(TabAddDurationMs);
        updateTabAnimationProperties();
        update();
        m_widthAnimation->start();
    }

    // Releasing the held widths eases each remaining tab back to its natural
    // width over 160 ms instead of snapping the strip on hover leave.
    void startReclaimAnimation()
    {
        if (m_heldTabWidths.isEmpty()) return;
        finishWidthAnimation();
        finishCloseAnimation();

        QStringList order;
        QHash<QString, qreal> oldWidths;
        for (int i = 0; i < count(); ++i) {
            const QString id = tabData(i).toString();
            order.append(id);
            oldWidths.insert(id, tabRect(i).width());
        }
        m_heldTabWidths.clear();
        refreshTabLayout();

        QHash<QString, qreal> naturalWidths;
        for (int i = 0; i < count(); ++i)
            naturalWidths.insert(tabData(i).toString(), tabRect(i).width());

        if (!m_pane->isVisible() || !isVisible()) {
            finishWidthAnimation();
            return;
        }

        m_widthStarts.clear();
        m_widthEnds.clear();
        m_animatedWidths.clear();
        for (const QString &id : order) {
            const qreal oldWidth = oldWidths.value(id);
            const qreal newWidth = naturalWidths.value(id, oldWidth);
            if (qAbs(oldWidth - newWidth) < 0.5) continue;
            m_widthStarts.insert(id, oldWidth);
            m_widthEnds.insert(id, newWidth);
            m_animatedWidths.insert(id, oldWidth);
        }
        if (m_animatedWidths.isEmpty()) {
            finishWidthAnimation();
            return;
        }

        m_widthKind = WidthAnimationKind::Reclaim;
        m_widthProgress = 0.0;
        m_lastViewportWidth = m_scrollArea->viewport()->width();
        refreshTabLayout();
        m_widthAnimation->stop();
        m_widthAnimation->setDuration(TabReclaimDurationMs);
        updateTabAnimationProperties();
        update();
        m_widthAnimation->start();
    }

    // Captures the pre-close strip before the tab is removed. The close
    // animation only starts after the page accepted QCloseEvent and removal
    // succeeded; consecutive closes keep the held widths and skip the overlay.
    bool prepareCloseAnimation(const QString &contentId, bool allowAnimation)
    {
        finishCloseAnimation();
        if (!allowAnimation || !m_pane->isVisible() || !isVisible() || contentId.isEmpty())
            return false;
        const int closingIndex = indexOfId(contentId);
        if (closingIndex < 0) return false;

        m_preCloseTabs.clear();
        for (int i = 0; i < count(); ++i)
            m_preCloseTabs.append({tabData(i).toString(), tabRect(i)});
        m_preCloseDirection = layoutDirection();
        initStyleOption(&m_preClosingOption, closingIndex);
        m_preClosingButtonPixmap = {};
        m_preClosingHasButton = false;
        m_preClosingButtonOpacity = 0.0;
        if (FadeToolButton *button = fadeButtonAt(closingIndex); button && button->isVisible()) {
            m_preClosingHasButton = true;
            m_preClosingButtonPixmap = button->renderPixmapFullOpacity();
            m_preClosingButtonOpacity = button->opacity();
        }
        m_preparedCloseId = contentId;
        m_lastViewportWidth = m_scrollArea->viewport()->width();
        return true;
    }

    void handleTabTaken(const QString &contentId)
    {
        finishWidthAnimation();
        if (m_preparedCloseId != contentId) finishCloseAnimation();
    }

    void startPreparedCloseAnimation()
    {
        if (m_preparedCloseId.isEmpty() || !m_transitionOverlay) return;
        const QString closingId = m_preparedCloseId;
        const QStyleOptionTab closingOption = m_preClosingOption;
        const QPixmap closingButton = m_preClosingButtonPixmap;
        const bool closingHasButton = m_preClosingHasButton;
        const qreal closingButtonOpacity = m_preClosingButtonOpacity;
        const Qt::LayoutDirection direction = m_preCloseDirection;
        const QList<PreCloseTab> preTabs = m_preCloseTabs;
        m_preparedCloseId.clear();
        m_preCloseTabs.clear();
        m_preClosingButtonPixmap = {};
        m_preClosingHasButton = false;
        refreshTabLayout();

        QList<TabTransitionOverlay::Tab> tabs;
        tabs.reserve(preTabs.size());
        for (const PreCloseTab &pre : preTabs) {
            TabTransitionOverlay::Tab tab;
            tab.id = pre.id;
            tab.start = QRectF(pre.rect);
            if (pre.id == closingId) {
                tab.removed = true;
                tab.option = closingOption;
                QRectF end(pre.rect);
                if (direction == Qt::RightToLeft) end.moveLeft(end.right() + 1);
                end.setWidth(0.0);
                tab.end = end;
                tab.labelStart = 1.0;
                tab.labelEnd = 0.0;
                tab.hasButton = closingHasButton;
                tab.buttonPixmap = closingButton;
                tab.buttonOpacity = closingButtonOpacity;
                tabs.append(tab);
                continue;
            }
            const int index = indexOfId(pre.id);
            if (index < 0) continue;
            initStyleOption(&tab.option, index);
            tab.end = QRectF(tabRect(index));
            tab.labelStart = 1.0;
            tab.labelEnd = 1.0;
            if (FadeToolButton *button = fadeButtonAt(index); button && button->isVisible()) {
                tab.hasButton = true;
                tab.buttonPixmap = button->renderPixmapFullOpacity();
                tab.buttonOpacity = button->opacity();
                tab.liveButton = button;
            }
            tabs.append(tab);
        }
        if (tabs.isEmpty()) {
            updateTabAnimationProperties();
            return;
        }
        m_transitionOverlay->startClose(std::move(tabs), TabCloseDurationMs);
        updateTabAnimationProperties();
    }

    void finishCloseAnimation()
    {
        m_preparedCloseId.clear();
        m_preCloseTabs.clear();
        m_preClosingButtonPixmap = {};
        m_preClosingHasButton = false;
        if (m_transitionOverlay && m_transitionOverlay->isActive())
            m_transitionOverlay->finish();
        updateTabAnimationProperties();
    }

    QSize tabSizeHint(int index) const override
    {
        const QString id = tabData(index).toString();
        if (m_animatedWidths.contains(id))
            return QSize(qRound(m_animatedWidths.value(id)), DockTabBarHeight);
        if (!m_pane->iconOnly())
            return QSize(m_heldTabWidths.value(id, PreferredTabWidth), DockTabBarHeight);
        if (!m_pane->isContentCloseable(id)) return QSize(30, DockTabBarHeight);
        return QSize(QTabBar::tabSizeHint(index).width(), DockTabBarHeight);
    }

protected:
    void initStyleOption(QStyleOptionTab *option, int tabIndex) const override
    {
        QTabBar::initStyleOption(option, tabIndex);
        option->state &= ~QStyle::State_HasFocus;
    }

    void paintEvent(QPaintEvent *event) override
    {
        QPainter painter(this);
        m_tabStyle->drawStrip(painter, width());
        painter.end();
        QTabBar::paintEvent(event);
        if (!m_beforePixmap.isNull() && m_colorProgress < 1.0) {
            QPainter overlay(this);
            overlay.setOpacity(1.0 - m_colorProgress);
            overlay.drawPixmap(0, 0, m_beforePixmap);
        }
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QTabBar::resizeEvent(event);
        const int viewportWidth = m_scrollArea->viewport()->width();
        const bool viewportChanged = m_lastViewportWidth >= 0 && m_lastViewportWidth != viewportWidth;
        m_lastViewportWidth = viewportWidth;
        if (viewportChanged) {
            // A pane resize changes the natural tab widths; settle instead of
            // animating against stale targets. Scroll-range growth only widens
            // the tab bar widget and leaves the viewport untouched.
            if (m_widthKind != WidthAnimationKind::None) finishWidthAnimation();
            if (m_transitionOverlay && m_transitionOverlay->isActive()) finishCloseAnimation();
        }
        if (m_transitionOverlay && m_transitionOverlay->isActive())
            m_transitionOverlay->syncGeometry();
    }

    bool event(QEvent *event) override
    {
        const bool handled = QTabBar::event(event);
        switch (event->type()) {
        case QEvent::HoverEnter:
        case QEvent::HoverMove:
            m_hoverPosition = static_cast<QHoverEvent *>(event)->globalPosition().toPoint();
            updateCloseButtons();
            break;
        case QEvent::HoverLeave:
            m_hoverPosition.reset();
            if (!m_heldTabWidths.isEmpty()) startReclaimAnimation();
            updateCloseButtons();
            break;
        case QEvent::Hide:
            m_hoverPosition.reset();
            finishWidthAnimation();
            finishCloseAnimation();
            if (!m_heldTabWidths.isEmpty()) {
                m_heldTabWidths.clear();
                // Refresh QTabBar's cached layout with the normal size hints.
                refreshTabLayout();
            }
            updateCloseButtons();
            break;
        case QEvent::Show:
            updateCloseButtons();
            break;
        case QEvent::Move:
            if (m_hoverPosition) updateCloseButtons();
            break;
        default:
            break;
        }
        return handled;
    }

    QSize minimumTabSizeHint(int index) const override
    {
        if (!m_pane->iconOnly())
            return QSize(m_heldTabWidths.value(tabData(index).toString(), MinimumTabWidth),
                         DockTabBarHeight);
        return QTabBar::minimumTabSizeHint(index);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        auto *scrollBar = m_scrollArea->horizontalScrollBar();
        if (scrollBar->maximum() == 0 || m_pressedIndex >= 0) {
            event->ignore();
            return;
        }

        const QPoint pixels = event->pixelDelta();
        const QPoint angle = event->angleDelta();
        const int delta = pixels.isNull()
            ? (angle.x() != 0 ? angle.x() : angle.y()) * MinimumTabWidth / 120
            : (pixels.x() != 0 ? pixels.x() : pixels.y());
        const int direction = layoutDirection() == Qt::RightToLeft ? -1 : 1;
        scrollBar->setValue(scrollBar->value() - direction * delta);
        event->accept();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const int previousIndex = currentIndex();
        prepareSelectionTransition();
        QTabBar::keyPressEvent(event);
        if (currentIndex() != previousIndex)
            startSelectionTransition();
        else
            discardSelectionTransition();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        finishWidthAnimation();
        finishCloseAnimation();
        m_reorderAnimation->finish();
        m_pressPosition = event->position().toPoint();
        m_pressedIndex = tabAt(m_pressPosition);
        m_pressedContentId = m_pressedIndex < 0 ? QString() : tabData(m_pressedIndex).toString();
        if (m_pressedIndex >= 0) {
            QStyleOptionTab tab;
            initStyleOption(&tab, m_pressedIndex);
            m_tabStyle->setDragPosition(tab.position);
            m_pressOffset = m_pressPosition - tab.rect.topLeft();
            m_pressTabCenter = tab.rect.center().x();
        }
        const int previousIndex = currentIndex();
        const bool selectsTab = event->button() == Qt::LeftButton && isTabEnabled(m_pressedIndex) &&
            !qobject_cast<QToolButton *>(childAt(m_pressPosition));
        if (selectsTab && m_pressedIndex != previousIndex)
            prepareSelectionTransition();
        QTabBar::mousePressEvent(event);
        // Some styles select on release, which loses clicks that end just outside the tab.
        if (selectsTab) setCurrentIndex(m_pressedIndex);
        if (currentIndex() != previousIndex)
            startSelectionTransition();
        else if (selectsTab && m_pressedIndex == previousIndex)
            discardSelectionTransition();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        // Let tabs that are still travelling between slots settle into place
        // instead of jumping to their final positions.
        m_reorderAnimation->settle();
        m_pressedIndex = -1;
        m_pressedContentId.clear();
        QTabBar::mouseReleaseEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const QPoint position = event->position().toPoint();
        if (m_pressedIndex < 0 || !(event->buttons() & Qt::LeftButton) ||
            (!m_reorderAnimation->isVisible() && (position - m_pressPosition).manhattanLength() < 8)) {
            QTabBar::mouseMoveEvent(event);
            return;
        }
        const QString contentId = m_pressedContentId;
        if (contentId.isEmpty()) return;
        int currentIndex = -1;
        for (int i = 0; i < count(); ++i)
            if (tabData(i).toString() == contentId) { currentIndex = i; break; }
        if (currentIndex < 0) return;

        const QRect visibleTabs(mapFromParent(QPoint()),
                                QSize(parentWidget()->width(), DockTabBarHeight));
        if (visibleTabs.contains(position)) {
            const int draggedCenter = m_pressTabCenter + position.x() - m_pressPosition.x();
            const QRect currentTab = tabRect(currentIndex);
            const int centerOffset = currentTab.center().x() - currentTab.left();
            int destination = currentIndex;
            int distance = qAbs(currentTab.center().x() - draggedCenter);
            for (int i = 0; i < count(); ++i) {
                const QRect bounds = tabRect(i);
                if (bounds.isEmpty() || !visibleTabs.contains(bounds.center())) continue;
                // Use the dragged tab's center after insertion, including for unequal widths.
                const int candidateLeft = bounds.left() < currentTab.left()
                    ? bounds.left() : bounds.right() + 1 - currentTab.width();
                const int candidateDistance = qAbs(candidateLeft + centerOffset - draggedCenter);
                if (candidateDistance < distance) {
                    destination = i;
                    distance = candidateDistance;
                }
            }
            updateTabDrag(currentIndex, destination, position.x() - m_pressOffset.x());
            return;
        }

        const int originalIndex = m_pressedIndex;
        const int overlap = style()->pixelMetric(QStyle::PM_TabBarTabOverlap, nullptr, this);
        QStyleOptionTab tab = tabPixmapOption(currentIndex, overlap, true);
        const QPoint hotSpot = m_pressOffset + QPoint(overlap, 0);
        DetachedTabPreview preview(tabPixmap(currentIndex, tab, overlap, QStyle::CE_TabBarTabLabel),
                                   m_tabStyle->selectedTabBounds(tab), tab.rect,
                                   m_tabStyle->selectedColor(), hotSpot);
        // QDrag consumes the real release. Clear the pressed state first.
        const QPoint releasePosition = tabRect(currentIndex).center();
        QMouseEvent release(QEvent::MouseButtonRelease, releasePosition,
                            mapToGlobal(releasePosition), Qt::LeftButton,
                            Qt::NoButton, event->modifiers());
        mouseReleaseEvent(&release);
        // Tearing the tab out hands it to the detached preview, so drop the
        // reorder overlay immediately instead of settling back into the strip.
        m_reorderAnimation->finish();

        QJsonObject payload{{QStringLiteral("pane_id"), m_pane->paneId()},
                            {QStringLiteral("content_id"), contentId}};
        auto *mime = new QMimeData;
        mime->setData(MyAdsTabMimeType, QJsonDocument(payload).toJson(QJsonDocument::Compact));
        auto *drag = new QDrag(this);
        drag->setMimeData(mime);
        // Keep the platform drag cursor while the preview window paints the morph.
        QPixmap transparent(1, 1);
        transparent.fill(Qt::transparent);
        drag->setPixmap(transparent);
        drag->setHotSpot(QPoint(0, 0));
        const QPointer<DraggableTabBar> guard(this);
        m_detachedPreview = &preview;
        preview.start(event->globalPosition().toPoint());
        const Qt::DropAction action = drag->exec(Qt::MoveAction);
        preview.stop();
        if (guard) guard->m_detachedPreview = nullptr;
        if (!guard) return;
        if (action == Qt::IgnoreAction) {
            for (int i = 0; i < count(); ++i) {
                if (tabData(i).toString() == contentId) {
                    reorderTab(i, qBound(0, originalIndex, count() - 1));
                    break;
                }
            }
        }
        emit m_pane->dragFinished();
    }

    void tabLayoutChange() override
    {
        if (m_reorderAnimation && !m_reorderingTab) m_reorderAnimation->finish();
        QTabBar::tabLayoutChange();
        updateCloseButtons();
    }

private:
    enum class WidthAnimationKind { None, Add, Reclaim };

    struct PreCloseTab
    {
        QString id;
        QRect rect;
    };

    [[nodiscard]] int indexOfId(const QString &contentId) const
    {
        for (int i = 0; i < count(); ++i)
            if (tabData(i).toString() == contentId) return i;
        return -1;
    }

    [[nodiscard]] FadeToolButton *fadeButtonAt(int index) const
    {
        QWidget *widget = tabButton(index, QTabBar::RightSide);
        if (!widget || widget->objectName() != QStringLiteral("MyAdsCloseButton")) return nullptr;
        return static_cast<FadeToolButton *>(widget);
    }

    void refreshTabLayout() { setElideMode(elideMode()); }

    [[nodiscard]] qreal labelOpacityFor(const QStyleOptionTab &option) const
    {
        if (m_addLabelAlpha >= 0.999 || m_addTabId.isEmpty()) return 1.0;
        for (int i = 0; i < count(); ++i) {
            if (tabRect(i) == option.rect) {
                return tabData(i).toString() == m_addTabId ? m_addLabelAlpha : 1.0;
            }
        }
        return 1.0;
    }

    void finishWidthAnimation()
    {
        const bool hadState = m_widthKind != WidthAnimationKind::None ||
                              !m_animatedWidths.isEmpty() || !m_addTabId.isEmpty();
        m_widthKind = WidthAnimationKind::None;
        if (m_widthAnimation && m_widthAnimation->state() != QAbstractAnimation::Stopped)
            m_widthAnimation->stop();
        m_animatedWidths.clear();
        m_widthStarts.clear();
        m_widthEnds.clear();
        m_addTabId.clear();
        m_addLabelAlpha = 1.0;
        m_widthProgress = 1.0;
        if (hadState) {
            refreshTabLayout();
            update();
        }
        updateTabAnimationProperties();
    }

    void updateTabAnimationProperties()
    {
        const bool add = m_widthKind == WidthAnimationKind::Add;
        const bool reclaim = m_widthKind == WidthAnimationKind::Reclaim;
        const bool close = m_transitionOverlay && m_transitionOverlay->isActive();
        const qreal closeProgress = close ? m_transitionOverlay->progress() : 1.0;
        const qreal widthProgress = (add || reclaim) ? m_widthProgress : 1.0;
        setProperty("tabAddAnimationActive", add);
        setProperty("tabCloseAnimationActive", close);
        setProperty("tabReclaimAnimationActive", reclaim);
        setProperty("tabAddProgress", add ? m_widthProgress : 1.0);
        setProperty("tabCloseProgress", closeProgress);
        setProperty("tabReclaimProgress", reclaim ? m_widthProgress : 1.0);
        setProperty("tabWidthAnimationActive", add || reclaim);
        setProperty("tabWidthAnimationKind",
                    add ? QStringLiteral("add")
                        : reclaim ? QStringLiteral("reclaim")
                                  : QStringLiteral("none"));
        setProperty("tabWidthAnimationProgress", widthProgress);
        const QString kind = close ? QStringLiteral("close")
            : add ? QStringLiteral("add")
            : reclaim ? QStringLiteral("reclaim")
            : QStringLiteral("none");
        setProperty("tabStripAnimationActive", add || reclaim || close);
        setProperty("tabAnimationActive", add || reclaim || close);
        setProperty("tabStripAnimationKind", kind);
        setProperty("tabAnimationKind", kind);
        setProperty("tabStripAnimationProgress", close ? closeProgress : widthProgress);
    }

    void updateTabDrag(int from, int to, int left)
    {
        const int overlap = style()->pixelMetric(QStyle::PM_TabBarTabOverlap, nullptr, this);
        const QPoint inset(overlap, 0);
        const QPoint draggedPosition(left - overlap, tabRect(from).top());
        if (from == to && m_reorderAnimation->isDragging()) {
            m_reorderAnimation->moveDraggedTab(draggedPosition);
            return;
        }

        auto positions = m_reorderAnimation->positions();
        for (int i = 0; i < count(); ++i) {
            const QString id = tabData(i).toString();
            if (!positions.contains(id)) positions.insert(id, tabRect(i).topLeft() - inset);
        }
        if (from != to) reorderTab(from, to);

        QList<TabReorderAnimation::Tab> tabs;
        for (int i = 0; i < count(); ++i) {
            if (i == to) continue;
            const QRect bounds = tabRect(i);
            if (!bounds.isValid()) continue;
            const QString id = tabData(i).toString();
            const QPoint end = bounds.topLeft() - inset;
            const QPoint start = positions.value(id, end);
            if (!rect().intersects(bounds.united(QRect(start + inset, bounds.size())))) continue;
            tabs.append({id, tabPixmap(i, overlap, false), start, end});
        }
        m_reorderAnimation->moveDraggedTab(draggedPosition);
        m_reorderAnimation->start(std::move(tabs), tabPixmap(to, overlap, true),
                                  tabData(to).toString(), tabRect(to).topLeft() - inset);
    }

    QStyleOptionTab tabPixmapOption(int index, int overlap, bool moving) const
    {
        QStyleOptionTab tab;
        initStyleOption(&tab, index);
        if (moving) tab.position = QStyleOptionTab::Moving;
        tab.rect.moveTopLeft(QPoint(overlap, 0));
        return tab;
    }

    QPixmap tabPixmap(int index, int overlap, bool moving)
    {
        return tabPixmap(index, tabPixmapOption(index, overlap, moving), overlap, QStyle::CE_TabBarTab);
    }

    QPixmap tabPixmap(int index, const QStyleOptionTab &tab, int overlap,
                      QStyle::ControlElement element)
    {
        const int gap = element == QStyle::CE_TabBarTab ? DockGap : 0;
        const QSize size = tab.rect.size() + QSize(2 * overlap, gap);
        QPixmap pixmap(size * devicePixelRatioF());
        pixmap.setDevicePixelRatio(devicePixelRatioF());
        pixmap.fill(Qt::transparent);
        QStylePainter painter(&pixmap, this);
        painter.setFont(font());
        painter.drawControl(element, tab);
        if (QWidget *button = tabButton(index, QTabBar::RightSide); button && button->isVisible()) {
            const QRect buttonRect = style()->subElementRect(QStyle::SE_TabBarTabRightButton, &tab, this);
            button->render(&painter, buttonRect.topLeft(), QRegion(), QWidget::DrawChildren);
        }
        painter.end();
        return pixmap;
    }

    PaneWidget *m_pane;
    QScrollArea *m_scrollArea;
    DockTabStyle *m_tabStyle;
    TabReorderAnimation *m_reorderAnimation;
    DetachedTabPreview *m_detachedPreview = nullptr;
    TabTransitionOverlay *m_transitionOverlay = nullptr;
    QVariantAnimation *m_widthAnimation = nullptr;
    WidthAnimationKind m_widthKind = WidthAnimationKind::None;
    const QEasingCurve m_widthCurve{QEasingCurve::OutCubic};
    QHash<QString, qreal> m_animatedWidths;
    QHash<QString, qreal> m_widthStarts;
    QHash<QString, qreal> m_widthEnds;
    QString m_addTabId;
    qreal m_addLabelAlpha = 1.0;
    qreal m_widthProgress = 1.0;
    QHash<QString, int> m_heldTabWidths;
    QString m_preparedCloseId;
    QList<PreCloseTab> m_preCloseTabs;
    QStyleOptionTab m_preClosingOption;
    QPixmap m_preClosingButtonPixmap;
    bool m_preClosingHasButton = false;
    qreal m_preClosingButtonOpacity = 0.0;
    Qt::LayoutDirection m_preCloseDirection = Qt::LeftToRight;
    int m_lastViewportWidth = -1;
    std::optional<QPoint> m_hoverPosition;
    QPoint m_pressPosition;
    QPoint m_pressOffset;
    int m_pressTabCenter = 0;
    int m_pressedIndex = -1;
    QString m_pressedContentId;
    QVariantAnimation *m_colorAnimation = nullptr;
    QPixmap m_beforePixmap;
    QPixmap m_pendingPixmap;
    bool m_pendingTransition = false;
    qreal m_colorProgress = 1.0;
    bool m_reorderingTab = false;
};

bool decodeTab(const QMimeData *mime, QString *paneId, QString *contentId)
{
    if (!mime || !mime->hasFormat(MyAdsTabMimeType)) return false;
    const QJsonDocument document = QJsonDocument::fromJson(mime->data(MyAdsTabMimeType));
    if (!document.isObject()) return false;
    *paneId = document.object().value(QStringLiteral("pane_id")).toString();
    *contentId = document.object().value(QStringLiteral("content_id")).toString();
    return !paneId->isEmpty() && !contentId->isEmpty();
}

} // namespace

PaneWidget::PaneWidget(const QString &paneId, QWidget *parent, bool retainFocusOnTabChange)
    : QWidget(parent), m_paneId(paneId), m_retainFocusOnTabChange(retainFocusOnTabChange)
{
    setProperty("myadsPane", true);
    setAcceptDrops(true);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *tabScrollArea = new QScrollArea(this);
    tabScrollArea->setFrameShape(QFrame::NoFrame);
    tabScrollArea->setFocusPolicy(Qt::NoFocus);
    tabScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tabScrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tabScrollArea->setWidgetResizable(true);
    m_tabBar = new DraggableTabBar(this, tabScrollArea, m_theme);
    tabScrollArea->setWidget(m_tabBar);
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
            [this](motion::MotionLevel level) {
        if (level == motion::MotionLevel::Full) return;
        if (m_tabBar) static_cast<DraggableTabBar *>(m_tabBar)->settleForMotionLevel(level);
        if (m_contentFade) static_cast<TabContentFade *>(m_contentFade)->cancel();
    });
    tabScrollArea->setFixedHeight(m_tabBar->height());
    m_tabBar->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabBar, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        const int index = m_tabBar->tabAt(position);
        if (index < 0) return;
        QMenu *menu = createTabContextMenu(m_tabBar->tabData(index).toString());
        if (!menu) return;
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(m_tabBar->mapToGlobal(position));
    });
    m_stack = new QStackedWidget(this);
    m_stack->setProperty("tabPageStack", true);
    m_stack->setObjectName(QStringLiteral("MyAdsPageStack"));
    m_stack->installEventFilter(this);
    auto *contentFade = new TabContentFade(this);
    contentFade->setBaseColor(m_theme.background);
    m_contentFade = contentFade;
    m_tabRow = new QHBoxLayout;
    m_tabRow->setContentsMargins(0, 0, 0, 0);
    m_tabRow->setSpacing(0);
    m_tabRow->addWidget(tabScrollArea, 1);
    layout->addLayout(m_tabRow);
    layout->addWidget(m_stack, 1);
    connect(m_tabBar, &QTabBar::currentChanged, this, [this](int index) {
        // QTabBar::moveTab shifts the current index while keeping the same tab
        // selected. That is a reorder, not a content switch.
        if (static_cast<DraggableTabBar *>(m_tabBar)->isReorderingTab()) return;
        switchContent(index);
        emit currentContentChanged();
    });
    connect(m_tabBar, &QTabBar::tabCloseRequested, this, [this](int index) {
        const QString id = m_tabBar->tabData(index).toString();
        if (m_closeable.value(id, true)) removeContent(id);
    });
    connect(m_tabBar, &QTabBar::tabMoved, this, [this](int from, int to) {
        moveStackedPage(m_stack, from, to);
        // Reordering never changes the selected content or its focus.
        if (m_stack->currentIndex() != m_tabBar->currentIndex())
            m_stack->setCurrentIndex(m_tabBar->currentIndex());
        emit layoutPreferencesChanged();
    });
}

QString PaneWidget::paneId() const { return m_paneId; }

int PaneWidget::tabInsertionIndex(const QPoint &globalPosition) const
{
    const QWidget *viewport = m_tabBar->parentWidget();
    const QRect strip(0, 0, viewport->width(), DockTabBarHeight);
    if (!strip.contains(viewport->mapFromGlobal(globalPosition))) return -1;
    const QPoint local = m_tabBar->mapFromGlobal(globalPosition);
    const bool rtl = m_tabBar->layoutDirection() == Qt::RightToLeft;
    for (int i = 0; i < m_tabBar->count(); ++i) {
        const int center = m_tabBar->tabRect(i).center().x();
        if (rtl ? local.x() >= center : local.x() <= center) return i;
    }
    return m_tabBar->count();
}

QRect PaneWidget::tabInsertionRect(int index) const
{
    if (index < 0 || index > m_tabBar->count()) return {};
    const bool rtl = m_tabBar->layoutDirection() == Qt::RightToLeft;
    int x = rtl ? m_tabBar->width() - 1 : 0;
    if (index < m_tabBar->count()) {
        const QRect tab = m_tabBar->tabRect(index);
        x = rtl ? tab.right() + 1 : tab.left();
    } else if (index > 0) {
        const QRect tab = m_tabBar->tabRect(index - 1);
        x = rtl ? tab.left() : tab.right() + 1;
    }
    const QWidget *viewport = m_tabBar->parentWidget();
    x = qBound(1, m_tabBar->mapToParent(QPoint(x, 0)).x(), qMax(1, viewport->width() - 2));
    return QRect(viewport->mapTo(this, QPoint(x - 1, 2)),
                 QSize(m_theme.previewBorderWidth, DockTabBarHeight - 4));
}

QRect PaneWidget::contentRect() const { return m_stack->geometry(); }

QMenu *PaneWidget::createTabContextMenu(const QString &contentId)
{
    const int index = indexOf(contentId);
    if (index < 0) return nullptr;
    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("MyAdsTabContextMenu"));
    const QStringList ids = contentIds();
    const auto addCloseAction = [this, menu](const QString &text, const QString &name,
                                            const QStringList &candidates) {
        QStringList closeableIds;
        for (const QString &id : candidates)
            if (isContentCloseable(id)) closeableIds.append(id);
        QAction *action = menu->addAction(text);
        action->setObjectName(name);
        action->setEnabled(!closeableIds.isEmpty());
        connect(action, &QAction::triggered, this, [this, closeableIds] {
            for (const QString &id : closeableIds)
                if (contentWidget(id) && isContentCloseable(id) && !removeContent(id)) break;
        });
    };
    QStringList others = ids;
    others.removeAll(contentId);
    addCloseAction(QCoreApplication::translate("Darkeye", "关闭其他"), QStringLiteral("closeOtherTabs"), others);
    addCloseAction(QCoreApplication::translate("Darkeye", "关闭右侧"), QStringLiteral("closeTabsToRight"), ids.mid(index + 1));
    emit tabContextMenuCreated(menu, contentId);
    return menu;
}

void PaneWidget::applyTheme(const DockTheme &theme)
{
    m_theme = theme;
    for (int i = 0; i < m_tabBar->count(); ++i) {
        if (auto *button = qobject_cast<QToolButton *>(
                m_tabBar->tabButton(i, QTabBar::RightSide)))
            button->setIcon(closeIcon(theme.closeIcon));
    }
    static_cast<DraggableTabBar *>(m_tabBar)->applyTheme(theme);
    static_cast<TabContentFade *>(m_contentFade)->setBaseColor(theme.background);
    update();
}

void PaneWidget::setActiveTabEmphasis(bool active)
{
    static_cast<DraggableTabBar *>(m_tabBar)->setActivePane(active);
}

bool PaneWidget::iconOnly() const noexcept { return m_iconOnly; }

void PaneWidget::setIconOnly(bool iconOnly)
{
    if (m_iconOnly == iconOnly) return;
    static_cast<DraggableTabBar *>(m_tabBar)->stopAnimations();
    m_iconOnly = iconOnly;
    for (int i = 0; i < m_tabBar->count(); ++i) {
        const QString id = m_tabBar->tabData(i).toString();
        m_tabBar->setTabText(i, iconOnly ? QString() : m_titles.value(id));
    }
    m_tabBar->updateGeometry();
    emit layoutPreferencesChanged();
}

int PaneWidget::indexOf(const QString &contentId) const
{
    for (int i = 0; i < m_tabBar->count(); ++i)
        if (m_tabBar->tabData(i).toString() == contentId) return i;
    return -1;
}

void PaneWidget::updateCloseButton(int index)
{
    const QString id = m_tabBar->tabData(index).toString();
    QWidget *oldButton = m_tabBar->tabButton(index, QTabBar::RightSide);
    auto *button = qobject_cast<QToolButton *>(oldButton);
    if (!button || button->objectName() != QStringLiteral("MyAdsCloseButton")) {
        button = new FadeToolButton(m_tabBar);
        button->setObjectName(QStringLiteral("MyAdsCloseButton"));
        button->setCursor(Qt::PointingHandCursor);
        button->setIconSize(QSize(16, 16));
        connect(button, &QToolButton::clicked, this, [this, button] {
            for (int i = 0; i < m_tabBar->count(); ++i) {
                if (m_tabBar->tabButton(i, QTabBar::RightSide) == button) {
                    const QString contentId = m_tabBar->tabData(i).toString();
                    if (m_closeable.value(contentId, true)) removeContent(contentId);
                    return;
                }
            }
        });
        m_tabBar->setTabButton(index, QTabBar::RightSide, button);
        if (oldButton) oldButton->deleteLater();
    }
    const bool closeable = m_closeable.value(id, true);
    button->setIcon(closeIcon(m_theme.closeIcon));
    button->setFixedSize(closeable ? QSize(20, 20) : QSize(0, 0));
    button->setEnabled(closeable);
    static_cast<DraggableTabBar *>(m_tabBar)->updateCloseButtons();
}

bool PaneWidget::addContent(const QString &contentId, const QString &title, QWidget *widget,
                            const QIcon &icon, bool closeable, int index, ClosePolicy closePolicy)
{
    if (contentId.trimmed().isEmpty() || !widget || indexOf(contentId) >= 0) return false;
    const int target = index < 0 || index > m_tabBar->count() ? m_tabBar->count() : index;
    if (m_stack->count() == 0) clearWindowFocus();
    m_stack->insertWidget(target, widget);
    const int inserted = icon.isNull()
        ? m_tabBar->insertTab(target, m_iconOnly ? QString() : title)
        : m_tabBar->insertTab(target, icon, m_iconOnly ? QString() : title);
    m_tabBar->setTabData(inserted, contentId);
    m_titles.insert(contentId, title);
    m_closeable.insert(contentId, closeable);
    m_closePolicies.insert(contentId, closePolicy);
    updateCloseButton(inserted);
    const bool willEmitCurrentChanged = m_tabBar->currentIndex() != inserted;
    m_tabBar->setCurrentIndex(inserted);
    // Inserting a tab can extend the scroll range on the next layout pass.
    auto *tabBar = static_cast<DraggableTabBar *>(m_tabBar);
    QTimer::singleShot(0, tabBar, [tabBar, contentId] {
        const int current = tabBar->currentIndex();
        if (tabBar->tabData(current).toString() == contentId)
            tabBar->revealTab(current);
    });
    switchContent(inserted);
    if (!willEmitCurrentChanged) emit currentContentChanged();
    tabBar->startAddAnimation(contentId);
    return true;
}

PaneContent PaneWidget::takeContent(const QString &contentId)
{
    PaneContent content;
    const int index = indexOf(contentId);
    if (index < 0) return content;
    content.contentId = contentId;
    content.title = m_titles.value(contentId);
    content.widget = m_stack->widget(index);
    content.icon = m_tabBar->tabIcon(index);
    content.closeable = m_closeable.value(contentId, true);
    content.closePolicy = contentClosePolicy(contentId);
    content.index = index;
    content.currentContentId = currentContentId();
    if (content.widget == m_stack->currentWidget()) clearWindowFocus();
    const QSignalBlocker blocker(m_tabBar);
    auto *tabBar = static_cast<DraggableTabBar *>(m_tabBar);
    tabBar->handleTabTaken(contentId);
    tabBar->forgetTabWidth(contentId);
    m_tabBar->removeTab(index);
    m_stack->removeWidget(content.widget);
    m_titles.remove(contentId);
    m_closeable.remove(contentId);
    m_closePolicies.remove(contentId);
    tabBar->updateCloseButtons();
    switchContent(m_tabBar->currentIndex());
    if (content.currentContentId != currentContentId()) emit currentContentChanged();
    return content;
}

bool PaneWidget::restoreContent(const PaneContent &content)
{
    if (!addContent(content.contentId, content.title, content.widget, content.icon,
                    content.closeable, content.index, content.closePolicy)) return false;
    if (!content.currentContentId.isEmpty()) setCurrentContentId(content.currentContentId);
    return true;
}

bool PaneWidget::requestContentClose(const QString &contentId)
{
    static QSet<QWidget *> pendingRequests;
    QWidget *page = contentWidget(contentId);
    if (!page || pendingRequests.contains(page)) return false;

    // Dispatch the event without QWidget::close(): the docking layer owns tab
    // removal, visibility and page lifetime (including WA_DeleteOnClose pages).
    // A modal save prompt can process events, so guard against re-entry and
    // revalidate ownership before touching the tab again.
    const QPointer<PaneWidget> paneGuard(this);
    const QPointer<QWidget> pageGuard(page);
    pendingRequests.insert(page);
    const auto finish = qScopeGuard([page] { pendingRequests.remove(page); });
    QCloseEvent request;
    QApplication::sendEvent(page, &request);
    return request.isAccepted() && paneGuard && pageGuard && contentWidget(contentId) == pageGuard.data();
}

bool PaneWidget::disposeContent(const QString &contentId)
{
    const QPointer<QWidget> page(contentWidget(contentId));
    if (!page) return false;
    const PaneContent content = takeContent(contentId);
    if (!page) return true;
    page->hide();
    if (!page) return true;
    if (content.closePolicy == ClosePolicy::DeleteLater) {
        // Release heavy pages after the current UI event has completed.
        page->deleteLater();
    } else {
        // Retained pages belong to the caller and survive an empty pane being
        // removed. The caller must reuse or destroy the detached widget.
        page->setParent(nullptr);
    }
    return true;
}

bool PaneWidget::removeContent(const QString &contentId)
{
    if (!isContentCloseable(contentId) || !requestContentClose(contentId) ||
        !isContentCloseable(contentId)) return false;

    const QPointer<PaneWidget> paneGuard(this);
    auto *tabBar = static_cast<DraggableTabBar *>(m_tabBar);
    tabBar->snapWidthAnimation();
    tabBar->finishCloseAnimation();
    // Only the first close in a hover session animates; consecutive closes keep
    // the held widths so the close button stays under the pointer.
    const bool consecutive = tabBar->hasHeldTabWidths();
    tabBar->holdTabWidthsForClose();
    const bool animateClose = tabBar->prepareCloseAnimation(contentId, !consecutive);
    if (!disposeContent(contentId)) {
        if (animateClose) tabBar->finishCloseAnimation();
        return false;
    }
    if (!paneGuard) return true;
    if (animateClose) tabBar->startPreparedCloseAnimation();
    emit contentClosed(contentId);
    if (paneGuard && m_tabBar->count() == 0) emit paneEmpty(this);
    return true;
}

QStringList PaneWidget::contentIds() const
{
    QStringList result;
    for (int i = 0; i < m_tabBar->count(); ++i)
        result.append(m_tabBar->tabData(i).toString());
    return result;
}

int PaneWidget::contentCount() const { return m_tabBar->count(); }
QString PaneWidget::currentContentId() const
{
    return m_tabBar->currentIndex() < 0 ? QString()
        : m_tabBar->tabData(m_tabBar->currentIndex()).toString();
}

bool PaneWidget::setCurrentContentId(const QString &contentId)
{
    const int index = indexOf(contentId);
    if (index < 0) return false;
    clearWindowFocus();
    auto *tabBar = static_cast<DraggableTabBar *>(m_tabBar);
    const bool switchingTab = m_tabBar->currentIndex() != index;
    if (switchingTab) tabBar->prepareSelectionTransition();
    m_tabBar->setCurrentIndex(index);
    if (switchingTab) tabBar->startSelectionTransition();
    switchContent(index);
    if (isVisible()) emit activationRequested();
    return true;
}

void PaneWidget::setContentTitle(const QString &contentId, const QString &title)
{
    const int index = indexOf(contentId);
    if (index < 0 || m_titles.value(contentId) == title) return;
    m_titles.insert(contentId, title);
    m_tabBar->setTabText(index, m_iconOnly ? QString{} : title);
    m_tabBar->setTabToolTip(index, title);
}

void PaneWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    drawTabStrip(painter, width(), m_theme.tabBarBackground, m_theme.border, m_theme.background);
}

void PaneWidget::addTabBarButton(QWidget *button, Qt::Edge edge)
{
    if (m_tabRow->indexOf(button) >= 0) return;
    m_tabRow->insertWidget(edge == Qt::LeftEdge ? 0 : m_tabRow->count(), button, 0, Qt::AlignVCenter);
}

void PaneWidget::focusTabBar()
{
    m_tabBar->setFocus(Qt::ShortcutFocusReason);
}

void PaneWidget::hideDetachedTabPreview()
{
    static_cast<DraggableTabBar *>(m_tabBar)->hideDetachedPreview();
}

void PaneWidget::clearWindowFocus()
{
    if (!isVisible()) return;
    auto *focused = window()->focusWidget();
    if (!focused) return;
    if (m_retainFocusOnTabChange) {
        if (isAncestorOf(focused)) focusTabBar();
        return;
    }
    focused->clearFocus();
}

void PaneWidget::switchContent(int index)
{
    if (m_stack->currentIndex() == index) return;
    // Clear the outgoing focus before Qt can transfer it to the incoming page.
    clearWindowFocus();
    const bool hadContent = m_stack->currentIndex() >= 0;
    m_stack->setCurrentIndex(index);
    auto *fade = static_cast<TabContentFade *>(m_contentFade);
    if (fade == nullptr) return;
    if (hadContent && index >= 0 && isVisible() && m_stack->isVisible()) {
        fade->play(m_stack->geometry());
    } else {
        fade->cancel();
    }
}

bool PaneWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_stack && event->type() == QEvent::Resize && m_contentFade != nullptr)
        m_contentFade->setGeometry(m_stack->geometry());
    return QWidget::eventFilter(watched, event);
}

QString PaneWidget::contentTitle(const QString &id) const { return m_titles.value(id); }

QWidget *PaneWidget::contentWidget(const QString &id) const
{
    const int index = indexOf(id);
    return index < 0 ? nullptr : m_stack->widget(index);
}
bool PaneWidget::isContentCloseable(const QString &id) const
{
    return m_closeable.value(id, true);
}

ClosePolicy PaneWidget::contentClosePolicy(const QString &id) const
{
    return m_closePolicies.value(id, ClosePolicy::DeleteLater);
}

void PaneWidget::dragEnterEvent(QDragEnterEvent *event)
{
    QString paneId, contentId;
    if (decodeTab(event->mimeData(), &paneId, &contentId)) event->acceptProposedAction();
}

void PaneWidget::dragMoveEvent(QDragMoveEvent *event)
{
    QString paneId, contentId;
    if (!decodeTab(event->mimeData(), &paneId, &contentId)) return;
    emit dragMoved(this, mapToGlobal(event->position().toPoint()));
    event->acceptProposedAction();
}

void PaneWidget::dropEvent(QDropEvent *event)
{
    QString paneId, contentId;
    if (!decodeTab(event->mimeData(), &paneId, &contentId)) return;
    static_cast<DraggableTabBar *>(m_tabBar)->hideDetachedPreview();
    emit tabDropped(this, mapToGlobal(event->position().toPoint()), paneId, contentId);
    event->acceptProposedAction();
    emit dragFinished();
}

void PaneWidget::dragLeaveEvent(QDragLeaveEvent *event)
{
    emit dragFinished();
    QWidget::dragLeaveEvent(event);
}

} // namespace darkeye::myads

