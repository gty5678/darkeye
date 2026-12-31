#include "darkeye_ui/theme/ThemeService.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ChamferStyle.h"
#include "darkeye_ui/UiResources.h"

#include <QApplication>
#include <QColor>
#include <QColorTransform>
#include <QFile>
#include <QFontDatabase>
#include <QPalette>
#include <QPainter>
#include <QProxyStyle>
#include <QRegularExpression>
#include <QStringView>
#include <QStackedWidget>
#include <QTabWidget>
#include <QStyleOption>
#include <QSurfaceFormat>

#include <algorithm>
#include <cmath>
#include <utility>

namespace darkeye {
namespace {

bool plexLoaded = false;
auto themeColorMode = ThemeTokens::defaultColorSpace;

struct ThemeInfo {
    ThemeId id;
    QStringView settingsKey;
    QStringView displayName;
};

constexpr ThemeInfo themes[] = {
    {ThemeId::Light, u"LIGHT", u"亮色"},
    {ThemeId::Dark, u"DARK", u"暗色"},
    {ThemeId::Red, u"RED", u"红色"},
    {ThemeId::Green, u"GREEN", u"绿色"},
    {ThemeId::Yellow, u"YELLOW", u"黄色"},
    {ThemeId::Blue, u"BLUE", u"蓝色"},
    {ThemeId::Purple, u"PURPLE", u"紫色"},
};

const ThemeInfo &themeInfo(ThemeId id)
{
    for (const auto &theme : themes)
        if (theme.id == id) return theme;
    return themes[0];
}

ThemeTokens lightTokens()
{
    return {"#00aaff", "#0099ee", "#ffffff", "#ffffff", "#f4f4f4",
            "#cccccc", "#00aaff", "#333333", "#ffffff", "#bbbbbb",
            "#999999", "#2e7d32", "#ed6c02", "#c62828", "#0288d1",
            "#333333", "#999999"};
}

ThemeTokens darkTokens()
{
    ThemeTokens tokens{"#65baff", "#94cfff", "#1c2128", "#262d37", "#13171d",
                       "#69798b", "#65baff", "#eef2f7", "#10151c", "#a9b5c4",
                       "#818d9d", "#78d49b", "#ffc478", "#ff8d93", "#7fc4ff",
                       "#d2dbe7", "#818d9d"};
    tokens.progressFill = QStringLiteral("#276890");
    return tokens;
}

ThemeTokens baseTokens(ThemeId theme)
{
    switch (theme) {
    case ThemeId::Red:
        return {"#c62828", "#b71c1c", "#fff5f5", "#ffebee", "#fce4ec",
                "#ef9a9a", "#c62828", "#4a1515", "#ffffff", "#c62828",
                "#8d6e63", "#1b5e20", "#e65100", "#b71c1c", "#01579b",
                "#4a1515", "#8d6e63"};
    case ThemeId::Green:
        return {"#2e7d32", "#1b5e20", "#f1f8e9", "#e8f5e9", "#e0f2e9",
                "#a5d6a7", "#2e7d32", "#1b3d1f", "#ffffff", "#388e3c",
                "#6b7c6d", "#1b5e20", "#e65100", "#c62828", "#1565c0",
                "#1b3d1f", "#6b7c6d"};
    case ThemeId::Yellow:
        return {"#f9a825", "#f57f17", "#fffde7", "#fff8e1", "#ffecb3",
                "#ffe082", "#f9a825", "#3e2723", "#ffffff", "#ff8f00",
                "#8d6e63", "#2e7d32", "#e65100", "#c62828", "#0277bd",
                "#3e2723", "#8d6e63"};
    case ThemeId::Blue:
        return {"#1976d2", "#1565c0", "#f8fbff", "#e8f4fc", "#e1f0fa",
                "#90caf9", "#1976d2", "#1e3a5f", "#ffffff", "#5c9fd6",
                "#78909c", "#2e7d32", "#e65100", "#c62828", "#0288d1",
                "#1e3a5f", "#78909c"};
    case ThemeId::Purple:
        return {"#8e24aa", "#7b1fa2", "#faf8fc", "#f3e5f5", "#ede7f6",
                "#d1c4e9", "#8e24aa", "#3e2a4a", "#ffffff", "#9575cd",
                "#78909c", "#2e7d32", "#e65100", "#c62828", "#7e57c2",
                "#3e2a4a", "#78909c"};
    case ThemeId::Dark:
        return darkTokens();
    case ThemeId::Light:
        return lightTokens();
    }
    return lightTokens();
}

double luminance(const QColor &color, const QColorSpace &space)
{
    const auto linear = [](double channel) {
        return channel <= 0.04045 ? channel / 12.92
                                  : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    const bool p3 = space.primaries() == QColorSpace::Primaries::DciP3D65;
    return (p3 ? 0.228975 : 0.2126) * linear(color.redF())
        + (p3 ? 0.691739 : 0.7152) * linear(color.greenF())
        + (p3 ? 0.079287 : 0.0722) * linear(color.blueF());
}

QString blendColors(const QString &base, const QString &edge, float weight)
{
    const QColor from(base);
    const QColor to(edge);
    return QColor::fromRgbF(from.redF() * (1 - weight) + to.redF() * weight,
                            from.greenF() * (1 - weight) + to.greenF() * weight,
                            from.blueF() * (1 - weight) + to.blueF() * weight).name();
}

QString accentBorder(const ThemeTokens &tokens, double minimumContrast)
{
    const double surfaces[] = {luminance(QColor(tokens.pageBackground), tokens.colorSpace),
                               luminance(QColor(tokens.background), tokens.colorSpace),
                               luminance(QColor(tokens.inputBackground), tokens.colorSpace)};
    const auto contrast = [&](const QColor &color) {
        const double edge = luminance(color, tokens.colorSpace);
        double minimum = 21.0;
        for (const double surface : surfaces)
            minimum = std::min(minimum, (std::max(edge, surface) + 0.05)
                                           / (std::min(edge, surface) + 0.05));
        return minimum;
    };

    const QColor primary(tokens.primary);
    if (contrast(primary) >= minimumContrast) return tokens.primary;

    const QColor black(Qt::black);
    const QColor white(Qt::white);
    const QColor target = contrast(black) >= contrast(white) ? black : white;
    // Keep the smallest change towards black or white that makes the edge visible.
    const int endpoint = target.red();
    const auto blend = [&](int step) {
        const auto mix = [&](int channel) {
            return (channel * (255 - step) + endpoint * step + 127) / 255;
        };
        return QColor(mix(primary.red()), mix(primary.green()), mix(primary.blue()));
    };
    int low = 0;
    int high = 255;
    while (high - low > 1) {
        const int middle = (low + high) / 2;
        if (contrast(blend(middle)) >= minimumContrast)
            high = middle;
        else
            low = middle;
    }
    return blend(high).name();
}

} // namespace

class SelectionIndicatorStyle final : public QProxyStyle
{
public:
    SelectionIndicatorStyle() : QProxyStyle(QStringLiteral("Fusion")) {}

    int pixelMetric(PixelMetric metric, const QStyleOption *option,
                    const QWidget *widget) const override
    {
        switch (metric) {
        case PM_LayoutLeftMargin:
        case PM_LayoutRightMargin:
        case PM_LayoutTopMargin:
        case PM_LayoutBottomMargin:
            if (widget && widget->inherits("QDialog")) return Spacing::DialogMargin;
            if (widget && widget->isWindow()) return Spacing::PageMargin;
            if (widget) {
                auto *stack = qobject_cast<QStackedWidget *>(widget->parentWidget());
                if (stack && (stack->property("tabPageStack").toBool()
                              || qobject_cast<QTabWidget *>(stack->parentWidget())))
                    return Spacing::PageMargin;
            }
            return Spacing::PanelMargin;
        case PM_LayoutHorizontalSpacing:
        case PM_LayoutVerticalSpacing:
            return Spacing::ControlGap;
        case PM_ToolBarItemSpacing:
        case PM_ToolBarItemMargin:
            return Spacing::ToolbarGap;
        default:
            return QProxyStyle::pixelMetric(metric, option, widget);
        }
    }

    void setColors(const ThemeTokens &tokens)
    {
        m_primary = QColor(tokens.primary);
        const int gray = qGray(QColor(tokens.border).rgb());
        m_outline = QColor(gray, gray, gray);
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                       QPainter *painter, const QWidget *widget) const override
    {
        if (element != PE_IndicatorCheckBox && element != PE_IndicatorRadioButton
            && element != PE_IndicatorItemViewItemCheck) {
            QProxyStyle::drawPrimitive(element, option, painter, widget);
            return;
        }

        const bool checked = option->state.testFlag(State_On);
        const bool partial = option->state.testFlag(State_NoChange);
        const QRectF bounds(option->rect);
        const QPointF center = bounds.center();
        const qreal radius = qMin(bounds.width(), bounds.height()) / 2 - 0.75;
        const QPolygonF diamond{center + QPointF(0, -radius), center + QPointF(radius, 0),
                                center + QPointF(0, radius), center + QPointF(-radius, 0)};

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (!option->state.testFlag(State_Enabled))
            painter->setOpacity(painter->opacity() * 0.5);
        painter->setPen(checked ? QPen(Qt::NoPen) : QPen(m_outline, 1.5));
        painter->setBrush(checked ? QBrush(m_primary) : QBrush(Qt::NoBrush));
        painter->drawPolygon(diamond);
        if (partial) {
            painter->setPen(QPen(m_primary, 1.5));
            painter->drawLine(center - QPointF(radius / 2, 0),
                              center + QPointF(radius / 2, 0));
        }
        painter->restore();
    }

private:
    QColor m_primary;
    QColor m_outline;
};

bool ThemeService::plexFontsLoaded()
{
    return plexLoaded;
}

void ThemeService::setPlexFontsLoaded(bool loaded)
{
    plexLoaded = loaded;
}

QString ThemeTokens::defaultUiFamily()
{
    if (plexLoaded) return QStringLiteral("IBM Plex Sans");
    return QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
}

QString ThemeTokens::defaultMonoFamily()
{
    if (plexLoaded) return QStringLiteral("IBM Plex Mono");
    return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
}

QStringList ThemeTokens::uiFontFamilies() const
{
    if (fontFamilyBase != QStringLiteral("IBM Plex Sans")) return {fontFamilyBase};
    QStringList families{fontFamilyBase, QStringLiteral("IBM Plex Sans SC"),
                         QStringLiteral("IBM Plex Sans TC"), QStringLiteral("IBM Plex Sans JP"),
                         QStringLiteral("IBM Plex Sans KR")};
    // Shared Han characters should use the interface language's glyphs.
    const QString locale = qApp ? qApp->property("darkeyeInterfaceLocale").toString() : QString{};
    if (locale == QStringLiteral("zh_TW")) families.move(2, 1);
    else if (locale == QStringLiteral("ja")) families.move(3, 1);
    else if (locale == QStringLiteral("ko")) families.move(4, 1);
    return families;
}

QString ThemeTokens::fontFamilyUi() const
{
    return QStringLiteral("\"%1\"").arg(uiFontFamilies().join(QStringLiteral("\", \"")));
}

QMap<QString, QString> ThemeTokens::toMap() const
{
    return {
        {QStringLiteral("color_primary"), primary},
        {QStringLiteral("color_primary_hover"), primaryHover},
        {QStringLiteral("color_bg"), background},
        {QStringLiteral("color_bg_input"), inputBackground},
        {QStringLiteral("color_bg_page"), pageBackground},
        {QStringLiteral("color_border"), border},
        {QStringLiteral("color_border_divider"), borderDivider},
        {QStringLiteral("color_border_control"), borderControl},
        {QStringLiteral("color_border_hover"), borderHover},
        {QStringLiteral("color_border_focus"), borderFocus},
        {QStringLiteral("color_border_drop"), borderDrop},
        {QStringLiteral("color_text"), text},
        {QStringLiteral("color_progress_fill"), progressFill.isEmpty() ? primary : progressFill},
        {QStringLiteral("color_text_inverse"), textInverse},
        {QStringLiteral("color_text_on_primary_hover"), textOnPrimaryHover.isEmpty() ? textInverse : textOnPrimaryHover},
        {QStringLiteral("color_text_on_status"), textOnStatus.isEmpty() ? textInverse : textOnStatus},
        {QStringLiteral("color_text_on_image"), textOnImage.isEmpty() ? textInverse : textOnImage},
        {QStringLiteral("color_text_placeholder"), textPlaceholder},
        {QStringLiteral("color_text_disabled"), textDisabled},
        {QStringLiteral("color_success"), success},
        {QStringLiteral("color_success_hover"), blendColors(success, text, 0.18f)},
        {QStringLiteral("color_warning"), warning},
        {QStringLiteral("color_warning_hover"), blendColors(warning, text, 0.18f)},
        {QStringLiteral("color_error"), error},
        {QStringLiteral("color_info"), info},
        {QStringLiteral("color_icon"), icon},
        {QStringLiteral("color_icon_disabled"), iconDisabled},
        {QStringLiteral("radius_md"), radiusMd},
        {QStringLiteral("font_family_base"), fontFamilyBase},
        {QStringLiteral("font_family_mono"), fontFamilyMono},
        {QStringLiteral("font_family_ui"), fontFamilyUi()},
        {QStringLiteral("font_size_base"), fontSizeBase},
        {QStringLiteral("font_size_middle"), fontSizeMiddle},
        {QStringLiteral("font_size_workspace_tab"), fontSizeWorkspaceTab},
        {QStringLiteral("border_width"), borderWidth},
        {QStringLiteral("border_width_selected"), QString::number(selectedBorderWidth) + QStringLiteral("px")},
        {QStringLiteral("color_modified"), modified},
        {QStringLiteral("border_width_indicator"), QStringLiteral("3px")},
        {QStringLiteral("border_width_thin"), QStringLiteral("1px")},
        {QStringLiteral("field_action_width"), QStringLiteral("20px")},
        {QStringLiteral("field_content_height"), QStringLiteral("20px")},
        {QStringLiteral("font_size_empty_state_icon"), QStringLiteral("36px")},
        {QStringLiteral("font_size_heading"), QStringLiteral("18px")},
        {QStringLiteral("font_size_rating_icon"), QStringLiteral("28px")},
        {QStringLiteral("font_size_search_input"), QStringLiteral("20px")},
        {QStringLiteral("font_size_search_result"), QStringLiteral("17px")},
        {QStringLiteral("font_size_statistic"), QStringLiteral("30pt")},
        {QStringLiteral("icon_size_md"), QStringLiteral("16px")},
        {QStringLiteral("icon_size_sm"), QStringLiteral("12px")},
        {QStringLiteral("radius_chip"), QStringLiteral("12px")},
        {QStringLiteral("radius_color_picker"), QStringLiteral("3px")},
        {QStringLiteral("radius_compact"), QStringLiteral("4px")},
        {QStringLiteral("radius_progress_chunk"), QStringLiteral("5px")},
        {QStringLiteral("radius_scrollbar"), QStringLiteral("5px")},
        {QStringLiteral("radius_slider_handle"), QStringLiteral("7px")},
        {QStringLiteral("radius_sm"), QStringLiteral("6px")},
        {QStringLiteral("radius_xs"), QStringLiteral("2px")},
        {QStringLiteral("scrollbar_compact_handle_min"), QStringLiteral("28px")},
        {QStringLiteral("scrollbar_compact_width"), QStringLiteral("8px")},
        {QStringLiteral("scrollbar_handle_min"), QStringLiteral("30px")},
        {QStringLiteral("scrollbar_width"), QStringLiteral("10px")},
        {QStringLiteral("slider_handle_margin"), QStringLiteral("-5px")},
        {QStringLiteral("slider_handle_size"), QStringLiteral("14px")},
        {QStringLiteral("slider_track_size"), QStringLiteral("4px")},
        {QStringLiteral("space_1"), QStringLiteral("1px")},
        {QStringLiteral("space_2"), QString::number(Spacing::XS) + QStringLiteral("px")},
        {QStringLiteral("space_3"), QStringLiteral("3px")},
        {QStringLiteral("space_4"), QString::number(Spacing::S) + QStringLiteral("px")},
        {QStringLiteral("space_5"), QStringLiteral("5px")},
        {QStringLiteral("space_6"), QString::number(Spacing::M) + QStringLiteral("px")},
        {QStringLiteral("space_8"), QString::number(Spacing::L) + QStringLiteral("px")},
        {QStringLiteral("space_10"), QStringLiteral("10px")},
        {QStringLiteral("space_11"), QStringLiteral("11px")},
        {QStringLiteral("space_12"), QString::number(Spacing::XL) + QStringLiteral("px")},
        {QStringLiteral("space_14"), QStringLiteral("14px")},
        {QStringLiteral("space_15"), QStringLiteral("15px")},
        {QStringLiteral("space_18"), QStringLiteral("18px")},
        {QStringLiteral("space_24"), QStringLiteral("24px")},
        {QStringLiteral("widget_size_max"), QStringLiteral("16777215px")},
        {QStringLiteral("workspace_search_input_height"), QStringLiteral("24px")},
    };
}

ThemeTokens ThemeTokens::convertedTo(const QColorSpace &target) const
{
    if (!target.isValid() || colorSpace == target) return *this;

    const auto transform = colorSpace.transformationToColorSpace(target);
    ThemeTokens result = *this;
    result.colorSpace = target;
    constexpr QString ThemeTokens::*colors[] = {
        &ThemeTokens::primary, &ThemeTokens::primaryHover, &ThemeTokens::background,
        &ThemeTokens::inputBackground, &ThemeTokens::pageBackground, &ThemeTokens::border,
        &ThemeTokens::borderFocus, &ThemeTokens::borderDivider, &ThemeTokens::borderControl,
        &ThemeTokens::borderHover, &ThemeTokens::borderDrop,
        &ThemeTokens::text, &ThemeTokens::textInverse,
        &ThemeTokens::textOnPrimaryHover, &ThemeTokens::textOnStatus,
        &ThemeTokens::textOnImage, &ThemeTokens::progressFill, &ThemeTokens::textPlaceholder, &ThemeTokens::textDisabled, &ThemeTokens::success,
        &ThemeTokens::warning, &ThemeTokens::error, &ThemeTokens::info, &ThemeTokens::icon,
        &ThemeTokens::iconDisabled, &ThemeTokens::modified,
    };
    for (const auto member : colors) {
        const QColor color(this->*member);
        if (color.isValid()) {
            result.*member = QColor::fromRgba(transform.map(color.rgba())).name(
                color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb);
        }
    }
    return result;
}

ThemeService::ThemeService(QApplication &application)
    : QObject(&application), m_application(application)
{
    // Use the same base widget style for every application using our theme.
    m_indicatorStyle = new SelectionIndicatorStyle;
    m_indicatorStyle->setColors(currentTokens());
    m_application.setStyle(m_indicatorStyle);
    new ChamferStyle(this);
}

ThemeId ThemeService::current() const
{
    return m_current;
}

QString ThemeService::customPrimary() const
{
    return m_customPrimary;
}

ThemeTokens ThemeService::currentTokens() const
{
    return tokens(m_current, m_customPrimary);
}

namespace {

QString loadStyleSheetTemplate()
{
    initializeUiResources();
    QFile styleFile(QStringLiteral(":/styles/theme.qss"));
    if (!styleFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Cannot load theme resource";
        return {};
    }

    return QString::fromUtf8(styleFile.readAll());
}

QString prepareStyleSheet(QString styleSheet)
{
    // Business widgets may change objectName for lookup/testing. Keep the original
    // ID selectors (and their priority), and add stable component selectors.
    const QRegularExpression componentId(QStringLiteral(
        "#(DesignButton|DesignInput|DesignTextEdit|DesignPlainTextEdit|DesignComboBox|DesignLabel)(?![A-Za-z0-9_])"));
    const QRegularExpression comments(QStringLiteral("/\\*.*?\\*/"),
                                     QRegularExpression::DotMatchesEverythingOption);
    QStringList rules = styleSheet.split(QLatin1Char('}'));
    for (QString &rule : rules) {
        const qsizetype brace = rule.indexOf(QLatin1Char('{'));
        if (brace < 0) continue;
        QString selectors = rule.left(brace);
        selectors.remove(comments);
        QStringList aliases;
        for (QString selector : selectors.split(QLatin1Char(','))) {
            if (!selector.contains(componentId)) continue;
            selector.replace(componentId, QStringLiteral("[darkeyeStyle=\"\\1\"]"));
            aliases.append(selector);
        }
        if (!aliases.isEmpty()) {
            rule.insert(brace, QLatin1Char(',') + aliases.join(QLatin1Char(',')));
        }
    }
    return ChamferStyle::flattenCorners(rules.join(QLatin1Char('}')));
}

} // namespace

bool ThemeService::setTheme(ThemeId theme, const QString &customPrimary)
{
    static const QString styleSheetTemplate = loadStyleSheetTemplate();
    if (styleSheetTemplate.isEmpty()) return false;

    const QColor requested(customPrimary.trimmed());
    const QString nextPrimary = requested.isValid()
                                    && (theme == ThemeId::Light || theme == ThemeId::Dark)
                                ? requested.name()
                                : QString();
    const ThemeTokens values = tokens(theme, nextPrimary);
    const auto tokensByName = values.toMap();
    QString styleSheet = styleSheetTemplate;
    for (auto token = tokensByName.cbegin(); token != tokensByName.cend(); ++token)
        styleSheet.replace(QStringLiteral("{{%1}}").arg(token.key()), token.value());
    if (styleSheet.contains(QStringLiteral("{{"))) {
        qWarning() << "Unresolved token in theme stylesheet";
        return false;
    }
    styleSheet = prepareStyleSheet(std::move(styleSheet));
    if (m_indicatorStyle) m_indicatorStyle->setColors(values);
    QPalette palette = m_application.palette();
    if (theme == ThemeId::Dark) {
        if (m_current != ThemeId::Dark) m_paletteBeforeDark = palette;
        palette.setColor(QPalette::WindowText, QColor(values.text));
        palette.setColor(QPalette::Base, QColor(values.inputBackground));
        palette.setColor(QPalette::AlternateBase, QColor(values.background));
        palette.setColor(QPalette::Text, QColor(values.text));
        palette.setColor(QPalette::Button, QColor(values.background));
        palette.setColor(QPalette::ButtonText, QColor(values.text));
        palette.setColor(QPalette::ToolTipBase, QColor(values.inputBackground));
        palette.setColor(QPalette::ToolTipText, QColor(values.text));
        palette.setColor(QPalette::PlaceholderText, QColor(values.textPlaceholder));
        palette.setColor(QPalette::Highlight, QColor(values.primary));
        palette.setColor(QPalette::HighlightedText, QColor(values.textInverse));
        palette.setColor(QPalette::Link, QColor(values.borderFocus));
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
            palette.setColor(QPalette::Disabled, role, QColor(values.textDisabled));
    } else if (m_current == ThemeId::Dark) {
        palette = m_paletteBeforeDark;
    }
    palette.setColor(QPalette::Window, QColor(values.pageBackground));
    if (m_application.palette() != palette) m_application.setPalette(palette);
    const bool styleChanged = m_application.styleSheet() != styleSheet;
    if (styleChanged) m_application.setStyleSheet(styleSheet);
    const bool changed = styleChanged || m_current != theme || m_customPrimary != nextPrimary;
    m_current = theme;
    m_customPrimary = nextPrimary;
    if (changed) emit themeChanged(theme);
    return true;
}

ThemeId ThemeService::fromSettings(const QString &value)
{
    const QString normalized = value.trimmed().toUpper();
    for (const auto &theme : themes)
        if (theme.settingsKey == normalized) return theme.id;
    return themes[0].id;
}

QString ThemeService::toSettings(ThemeId theme)
{
    return themeInfo(theme).settingsKey.toString();
}

QString ThemeService::displayName(ThemeId theme)
{
    return themeInfo(theme).displayName.toString();
}

QVector<ThemeId> ThemeService::availableThemes()
{
    QVector<ThemeId> ids;
    for (const auto &theme : themes)
        ids.append(theme.id);
    return ids;
}

QColorSpace ThemeService::outputColorSpace()
{
    const QColorSpace formatSpace = QSurfaceFormat::defaultFormat().colorSpace();
    return formatSpace.isValid() ? formatSpace : QColorSpace(QColorSpace::SRgb);
}

QColorSpace::NamedColorSpace ThemeService::colorMode()
{
    return themeColorMode;
}

void ThemeService::setColorMode(QColorSpace::NamedColorSpace mode)
{
    themeColorMode = mode;
}

ThemeTokens ThemeService::sourceTokens(ThemeId theme, const QString &customPrimary)
{
    ThemeTokens result = baseTokens(theme).convertedTo(QColorSpace(colorMode()));
    if (theme == ThemeId::Blue)
    {
        result.fontSizeWorkspaceTab = QStringLiteral("16px");
    }
    if (theme != ThemeId::Light && theme != ThemeId::Dark) {
        return result;
    }

    const QColor primary(customPrimary.trimmed());
    if (!primary.isValid()) {
        return result;
    }

    float hue = 0.0F;
    float saturation = 0.0F;
    float lightness = 0.0F;
    float alpha = 0.0F;
    primary.getHslF(&hue, &saturation, &lightness, &alpha);
    result.primary = primary.name();
    const float hoverLightness =
        theme == ThemeId::Dark ? lightness + 0.15F : lightness * 0.9F;
    result.primaryHover =
        QColor::fromHslF(hue, saturation, qBound(0.0F, hoverLightness, 1.0F), alpha)
            .name();
    result.info =
        QColor::fromHslF(hue, qBound(0.0F, saturation * 0.95F, 1.0F),
                         qBound(0.0F,
                                lightness
                                    + (theme == ThemeId::Dark ? 0.08F : -0.05F),
                                1.0F),
                         alpha)
            .name();
    return result;
}

ThemeTokens ThemeService::tokens(ThemeId theme, const QString &customPrimary)
{
    auto result = sourceTokens(theme, customPrimary).convertedTo(outputColorSpace());
    const bool dark = theme == ThemeId::Dark;
    result.borderDivider = blendColors(result.pageBackground, result.border, dark ? 0.26f : 0.45f);
    result.borderControl = dark ? blendColors(result.pageBackground, result.border, 0.53f)
                                : result.border;
    result.borderHover = dark ? blendColors(result.pageBackground, result.border, 0.78f)
                              : blendColors(result.borderControl, result.text, 0.25f);
    result.borderFocus = accentBorder(result, 3.0);
    result.borderDrop = blendColors(accentBorder(result, 4.5),
                                    dark ? QStringLiteral("#ffffff") : QStringLiteral("#000000"),
                                    0.16f);
    if (theme == ThemeId::Dark) {
        const auto foreground = [&](const QString &background) {
            // At this luminance black and white provide equal contrast.
            constexpr double crossover = 0.1791288;
            return luminance(QColor(background), result.colorSpace) >= crossover
                ? QStringLiteral("#000000") : QStringLiteral("#ffffff");
        };
        result.textOnStatus = result.textInverse;
        result.textOnImage = QStringLiteral("#ffffff");
        result.textInverse = foreground(result.primary);
        result.textOnPrimaryHover = foreground(result.primaryHover);
    }
    return result;
}

} // namespace darkeye
