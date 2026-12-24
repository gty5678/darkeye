#include "darkeye_ui/components/VerticalText.h"

#include "darkeye_ui/theme/ThemeService.h"
#include "darkeye_ui/layouts/VerticalTextLayout.h"
#include "darkeye_ui/theme/ChamferPath.h"

#include <QDateTime>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionTab>
#include <QTimer>

namespace darkeye {
namespace {

ThemeTokens tokensFor(ThemeService *themes)
{
    return ThemeService::tokens(themes == nullptr ? ThemeId::Light
                                                   : themes->current(),
                                themes == nullptr ? QString()
                                                   : themes->customPrimary());
}

void drawVerticalText(QPainter &painter, const QRect &area, const QString &source)
{
    const QFontMetrics metrics(painter.font());
    const qreal lineSpacing = metrics.height() * 0.05;
    const qreal columnSpacing = metrics.height() * 0.1;
    const VerticalTextLayout layout(metrics, lineSpacing, columnSpacing);
    painter.save();
    painter.translate(area.topLeft());
    for (const VerticalTextBlock &block :
         layout.calculateLayout(source, area.width(), area.height())) {
        if (block.english) {
            painter.save();
            painter.translate(block.rect.center());
            painter.rotate(block.rotation);
            const qreal textWidth = metrics.horizontalAdvance(block.text);
            const qreal baselineOffset = (metrics.ascent() - metrics.descent()) / 2.0;
            painter.drawText(QPointF(-textWidth / 2.0, baselineOffset), block.text);
            painter.restore();
        } else {
            painter.drawText(block.rect, Qt::AlignCenter, block.text);
        }
    }
    painter.restore();
}

} // namespace

VerticalTextLabel::VerticalTextLabel(const QString &text, const QString &tone,
                                     ThemeService *themes, QWidget *parent)
    : QWidget(parent), m_text(VerticalTextLayout::replaceEllipsis(text)),
      m_tone(tone), m_themes(themes)
{
    setObjectName(QStringLiteral("DesignVerticalTextLabel"));
    setProperty("tone", tone);
    QFont value = font();
    value.setPointSize(value.pointSize() + 2);
    setFont(value);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    if (m_themes != nullptr) connect(m_themes, &ThemeService::themeChanged,
                                    this, [this] { update(); });
}
QString VerticalTextLabel::text() const { return m_text; }
void VerticalTextLabel::setText(const QString &text)
{
    m_text = VerticalTextLayout::replaceEllipsis(text);
    updateGeometry();
    update();
}
void VerticalTextLabel::setTextColor(const QColor &color) { m_overrideColor = color; update(); }
void VerticalTextLabel::setTone(const QString &tone)
{
    m_tone = tone; setProperty("tone", tone); update();
}
QSize VerticalTextLabel::minimumSizeHint() const
{
    const QFontMetrics metrics(font());
    const VerticalTextLayout layout(metrics, metrics.height() * 0.05,
                                    metrics.height() * 0.1);
    return layout.calculateSize(m_text, height());
}
QSize VerticalTextLabel::sizeHint() const { return minimumSizeHint(); }
void VerticalTextLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setFont(font());
    painter.setPen(effectiveColor());
    drawVerticalText(painter, rect(), m_text);
}
QColor VerticalTextLabel::effectiveColor() const
{
    if (m_overrideColor.isValid()) return m_overrideColor;
    const ThemeTokens tokens = tokensFor(m_themes);
    return QColor(m_tone == QStringLiteral("inverse") ? tokens.textInverse : tokens.text);
}

TokenVLabel::TokenVLabel(const QString &text, ThemeService *themes, QWidget *parent)
    : QLabel(text, parent), m_themes(themes)
{
    setObjectName(QStringLiteral("DesignTokenVLabel"));
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    const ThemeTokens tokens = tokensFor(themes);
    m_background = QColor(tokens.pageBackground);
    m_textColor = QColor(tokens.text);
    m_border = QColor(tokens.borderControl);
    m_hoverColor = QColor(tokens.primary);
    if (m_themes != nullptr) connect(m_themes, &ThemeService::themeChanged,
                                    this, [this] {
        const ThemeTokens values = tokensFor(m_themes);
        if (!m_explicitBackground) m_background = QColor(values.pageBackground);
        if (!m_explicitTextColor) m_textColor = QColor(values.text);
        if (!m_explicitBorder) m_border = QColor(values.borderControl);
        if (!m_explicitHoverColor) m_hoverColor = QColor(values.primary);
        update();
    });
    updateSize();
}

TokenVLabel::TokenVLabel(const QString &text, const QColor &background,
                         const QColor &textColor, int fixedWidth,
                         int fixedHeight, const QColor &border,
                         const QColor &hover, ThemeService *themes,
                         QWidget *parent)
    : TokenVLabel(text, themes, parent)
{
    if (background.isValid()) {
        m_background = background;
        m_explicitBackground = true;
    }
    if (textColor.isValid()) {
        m_textColor = textColor;
        m_explicitTextColor = true;
    }
    if (border.isValid()) {
        m_border = border;
        m_explicitBorder = true;
    }
    if (hover.isValid()) {
        m_hoverColor = hover;
        m_explicitHoverColor = true;
    }
    if (fixedWidth > 0 && fixedHeight > 0) setFixedSize(fixedWidth, fixedHeight);
    update();
}

void TokenVLabel::setTextDynamic(const QString &text) { setText(text); updateSize(); update(); }
void TokenVLabel::setColors(const QColor &background, const QColor &text,
                            const QColor &hover)
{
    m_background = background;
    m_textColor = text;
    m_explicitBackground = true;
    m_explicitTextColor = true;
    if (hover.isValid()) {
        m_hoverColor = hover;
        m_explicitHoverColor = true;
    }
    update();
}
void TokenVLabel::setBorderColor(const QColor &border)
{
    m_border = border;
    m_explicitBorder = border.isValid();
    update();
}
void TokenVLabel::setHoverColor(const QColor &hover)
{
    m_hoverColor = hover;
    m_explicitHoverColor = hover.isValid();
    update();
}
void TokenVLabel::flashInvert(int duration, int interval)
{
    if (!m_flashTimer) {
        m_flashTimer = new QTimer(this);
        connect(m_flashTimer, &QTimer::timeout, this, [this] {
            if (QDateTime::currentMSecsSinceEpoch() >= m_flashEnd) {
                m_flashTimer->stop(); m_inverted = false; update(); return;
            }
            m_inverted = !m_inverted; update();
        });
    }
    m_flashEnd = QDateTime::currentMSecsSinceEpoch() + qMax(0, duration);
    m_flashTimer->start(qMax(16, interval));
}
QSize TokenVLabel::sizeHint() const { return size(); }
void TokenVLabel::updateSize()
{
    const QFontMetrics metrics(font());
    const int width = qRound(metrics.horizontalAdvance(QStringLiteral("中")) * 1.7);
    setFixedSize(width, qMax(width * 2, metrics.height() * text().size() + width));
}
void TokenVLabel::paintEvent(QPaintEvent *)
{
    const qreal cut = width() * 0.2;
    QPainterPath outer;
    outer.moveTo(cut, 0); outer.lineTo(width() - cut, 0);
    outer.lineTo(width(), cut); outer.lineTo(width(), height() - cut);
    outer.lineTo(width() - cut, height()); outer.lineTo(cut, height());
    outer.lineTo(0, height() - cut); outer.lineTo(0, cut); outer.closeSubpath();
    QPainterPath hole;
    const qreal radius = width() * 0.1;
    hole.addEllipse(QPointF(width() / 2.0, cut + radius), radius, radius);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor background = m_inverted ? m_textColor : m_background;
    QColor textColor = m_inverted ? m_background : (m_hovered ? m_hoverColor : m_textColor);
    painter.setPen(m_border); painter.setBrush(background); painter.drawPath(outer);
    painter.setBrush(Qt::NoBrush); painter.drawPath(hole);
    painter.setPen(textColor);
    drawVerticalText(painter, rect().adjusted(2, qRound(cut + radius * 2), -2, -2), text());
}
void TokenVLabel::enterEvent(QEnterEvent *event) { m_hovered = true; update(); QLabel::enterEvent(event); }
void TokenVLabel::leaveEvent(QEvent *event) { m_hovered = false; update(); QLabel::leaveEvent(event); }

TokenVerticalTabBar::TokenVerticalTabBar(ThemeService *themes, QWidget *parent)
    : QTabBar(parent), m_themes(themes)
{
    setObjectName(QStringLiteral("VerticalTabBar"));
    setShape(QTabBar::RoundedWest);
    setDrawBase(false);
    const auto applyTokenFont = [this] {
        const ThemeTokens tokens = tokensFor(m_themes);
        QFont tokenFont;
        tokenFont.setFamilies({tokens.fontFamilyMono, tokens.fontFamilyBase});
        QString pixelSize = tokens.fontSizeMiddle;
        pixelSize.remove(QStringLiteral("px"), Qt::CaseInsensitive);
        tokenFont.setPixelSize(qMax(1, pixelSize.toInt()));
        setFont(tokenFont);
        // Stable theme observability: the rail and active tab colours come
        // from the theme tokens rather than widget stylesheets.
        setProperty("tabRailBackground", tokens.pageBackground);
        setProperty("selectedTabFill", tokens.text);
        updateGeometry();
        update();
    };
    applyTokenFont();
    if (m_themes != nullptr) connect(m_themes, &ThemeService::themeChanged,
                                    this, applyTokenFont);
}
QSize TokenVerticalTabBar::tabSizeHint(int index) const
{
    const QString text = VerticalTextLayout::replaceEllipsis(tabText(index));
    const QFontMetrics metrics(font());
    QFont selectedFont = font();
    selectedFont.setBold(true);
    const QFontMetrics selectedMetrics(selectedFont);
    const qreal lineSpacing = metrics.height() * 0.05;
    const int characterHeight = metrics.height();
    const int verticalPadding = int(characterHeight * 0.2);
    constexpr int horizontalPadding = 4;
    constexpr int minimumTabWidth = 20;
    int labelWidth = 0;
    qreal totalHeight = qMax(16, verticalPadding * 2);
    for (const VerticalTextLayout::TextRun &run :
         VerticalTextLayout::splitTextBlocks(text)) {
        if (run.english) {
            const QRect textBounds = metrics.boundingRect(run.text);
            totalHeight += textBounds.width() + lineSpacing;
            labelWidth = qMax(labelWidth, qMax(textBounds.height(), selectedMetrics.boundingRect(run.text).height()));
        } else {
            totalHeight += (characterHeight + lineSpacing) * run.text.size();
            for (const QChar character : run.text) {
                const int width = qMax(metrics.horizontalAdvance(character), selectedMetrics.horizontalAdvance(character));
                labelWidth = qMax(labelWidth, width);
            }
        }
    }
    return {qMax(minimumTabWidth, labelWidth + 2 * horizontalPadding), int(totalHeight)};
}
void TokenVerticalTabBar::paintEvent(QPaintEvent *)
{
    const ThemeTokens tokens = tokensFor(m_themes);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor page(tokens.pageBackground);
    const QColor border(tokens.borderDivider);
    painter.fillRect(rect(), page);
    painter.fillRect(QRect(width() - 1, 0, 1, height()), border);
    for (int index = 0; index < count(); ++index) {
        const QString text = tabText(index);
        const bool selected = index == currentIndex();
        const bool enabled = isTabEnabled(index);
        QRect bounds = tabRect(index);
        bounds.setWidth(width());
        QStyleOptionTab option;
        initStyleOption(&option, index);
        const bool hovered = enabled && option.state.testFlag(QStyle::State_MouseOver);
        if (selected || hovered) {
            QColor fill(selected ? tokens.text : tokens.borderHover);
            if (!selected)
                fill.setAlphaF(.16f);
            const QRectF surface = QRectF(bounds).adjusted(1, 1, -2, -1);
            painter.fillPath(chamferPath(surface, 4), fill);
            if (selected && option.state.testFlag(QStyle::State_HasFocus))
                painter.strokePath(chamferPath(surface.adjusted(2, 2, -2, -2), 3),
                                   QPen(QColor(tokens.textInverse), 1, Qt::DotLine));
        }
        // Short dividers keep the inactive tabs on one continuous rail.
        if (index > 0 && !selected && index - 1 != currentIndex()) {
            painter.setPen(border);
            painter.drawLine(QPointF(bounds.center().x() - 4, bounds.top()),
                             QPointF(bounds.center().x() + 4, bounds.top()));
        }
        const QColor labelColor(selected ? tokens.textInverse : enabled ? tokens.text : tokens.textDisabled);
        painter.setPen(labelColor);
        QFont labelFont = font();
        labelFont.setBold(selected);
        painter.setFont(labelFont);
        painter.setRenderHint(QPainter::TextAntialiasing);
        const QFontMetrics metrics(painter.font());
        const qreal lineSpacing = metrics.height() * .05;
        const qreal charHeight = metrics.height() + lineSpacing;
        qreal y = bounds.top() + int(metrics.height() * .3);
        for (const auto &run : VerticalTextLayout::splitTextBlocks(VerticalTextLayout::replaceEllipsis(text))) {
            if (run.english) {
                const QRect textBounds = metrics.boundingRect(run.text);
                const qreal width = textBounds.width();
                painter.save();
                painter.translate(QRectF(bounds).center().x(), y + width / 2.0);
                painter.rotate(90);
                painter.drawText(QPointF(-width / 2.0, metrics.ascent() - textBounds.height() / 2.0), run.text);
                painter.restore();
                y += width + lineSpacing;
            } else {
                for (QChar character : run.text) {
                    painter.drawText(QRect(bounds.left(), int(y), bounds.width(), int(charHeight)),
                                     Qt::AlignCenter, QString(character));
                    y += charHeight;
                }
            }
        }
    }
}

} // namespace darkeye
