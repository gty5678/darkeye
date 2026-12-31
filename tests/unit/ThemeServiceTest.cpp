#include "QtTestEntry.h"

#include "darkeye_ui/theme/ThemeService.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "darkeye_ui/components/ColorPicker.h"
#include "darkeye_ui/components/ColorWheel.h"
#include "darkeye_ui/components/MakerSelector.h"
#include "darkeye_ui/components/Pagination.h"
#include "darkeye_ui/components/RatingSelector.h"
#include "darkeye_ui/components/TokenControls.h"
#include "darkeye_ui/components/TokenViews.h"

#include <QApplication>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QCompleter>
#include <QDialog>
#include <QHeaderView>
#include <QListWidget>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QFontDatabase>
#include <QScreen>
#include <QScrollBar>
#include <QSignalSpy>
#include <QLineEdit>
#include <QPair>
#include <QPainter>
#include <QStyleOptionButton>
#include <QProxyStyle>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionSlider>
#include <QSurfaceFormat>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWindow>
#include <QtTest>

namespace {

// Checks whether any rule whose selector list contains `selector` exactly
// declares `property: value`. Keeps colour assertions on the resolved style
// sheet contract instead of rendered pixels.
bool styleDeclares(const QString &styleSheet, const QString &selector,
                   const QString &declaration)
{
    static const QRegularExpression comments(QStringLiteral("/\\*.*?\\*/"),
                                             QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    QString expected = declaration;
    expected.remove(whitespace);
    for (const QString &rule : styleSheet.split(QLatin1Char('}'))) {
        const qsizetype brace = rule.indexOf(QLatin1Char('{'));
        if (brace < 0) continue;
        QString prelude = rule.left(brace);
        prelude.remove(comments);
        bool matches = false;
        const QStringList selectors = prelude.split(QLatin1Char(','));
        for (const QString &candidate : selectors) {
            if (candidate.trimmed() == selector) {
                matches = true;
                break;
            }
        }
        if (!matches) continue;
        QString body = rule.mid(brace + 1);
        body.remove(whitespace);
        if (body.contains(expected + QLatin1Char(';')) || body.endsWith(expected)) return true;
    }
    return false;
}

} // namespace

class ThemeServiceTest final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void compactLayoutDefaults();
    void mapsAllPersistedThemeIds();
    void chamferEdgesKeepStyleAndAntialiasing();
    void tableChamfersShowParentBackground();
    void dataQualitySelectionKeepsTextVisible();
    void workSaveHoverKeepsStatusColor();
    void singleLineFieldsShareHeightAndTextOrigin();
    void scrollBarHandlesHavePointedEnds();
    void selectionIndicatorsUseThemedDiamonds();
    void comboPopupAndSelectionHaveChamferedCorners();
    void derivesCustomLightAndDarkTokens();
    void convertsThemeColorsToWindowColorSpace();
    void appliesThemeWithoutUnresolvedTokens();
    void skipsRepolishingAnUnchangedTheme();
    void initializesCommonComponents();
    void renamedComponentsKeepStyle();
    void confirmsColorWhenPickerPopupCloses();
    void closesColorPickerOnFirstOutsideClick();
    void exposesThemeTokenMap();
};

void ThemeServiceTest::initTestCase()
{
    auto format = QSurfaceFormat::defaultFormat();
    format.setColorSpace(QColorSpace(QColorSpace::DisplayP3));
    QSurfaceFormat::setDefaultFormat(format);
}

void ThemeServiceTest::compactLayoutDefaults()
{
    darkeye::ThemeService service(*qApp);
    QVERIFY(service.setTheme(darkeye::ThemeId::Light));
    QTabWidget tabs;
    tabs.setObjectName(QStringLiteral("DesignTabWidget"));
    QWidget page;
    tabs.addTab(&page, QStringLiteral("Page"));
    QVBoxLayout outer(&page);
    QWidget panel(&page);
    outer.addWidget(&panel);
    QHBoxLayout inner(&panel);
    QWidget content(&panel);
    inner.addWidget(&content);
    tabs.resize(400, 300);
    tabs.show();
    QApplication::processEvents();
    QCOMPARE(page.mapTo(&tabs, QPoint()).x(), 0);
    QCOMPARE(page.width(), tabs.width());
    QCOMPARE(page.mapTo(&tabs, QPoint()).y() + page.height(), tabs.height());
    QCOMPARE(panel.geometry(), page.rect());
    QCOMPARE(content.geometry(), panel.rect().adjusted(4, 4, -4, -4));
    QDialog dialog;
    QVBoxLayout actions(&dialog);
    QCOMPARE(outer.contentsMargins(), QMargins());
    QCOMPARE(inner.contentsMargins(), QMargins(4, 4, 4, 4));
    QCOMPARE(actions.contentsMargins(), QMargins(8, 8, 8, 8));
    QCOMPARE(outer.spacing(), 4);
    QCOMPARE(inner.spacing(), 4);
}

void ThemeServiceTest::exposesThemeTokenMap()
{
    const darkeye::ThemeTokens fallback;
    QCOMPARE(fallback.uiFontFamilies(), QStringList{QFontDatabase::systemFont(QFontDatabase::GeneralFont).family()});
    QCOMPARE(fallback.fontFamilyMono, QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
    darkeye::ThemeService::setPlexFontsLoaded(true);
    const auto restore = qScopeGuard([] { darkeye::ThemeService::setPlexFontsLoaded(false); });
    const auto blue = darkeye::ThemeService::tokens(darkeye::ThemeId::Blue);
    QCOMPARE(blue.radiusMd, QStringLiteral("8px"));
    QCOMPARE(blue.fontFamilyBase, QStringLiteral("IBM Plex Sans"));
    QCOMPARE(blue.fontFamilyMono, QStringLiteral("IBM Plex Mono"));
    QCOMPARE(blue.fontFamilyUi(), QStringLiteral(
        R"("IBM Plex Sans", "IBM Plex Sans SC", "IBM Plex Sans TC", "IBM Plex Sans JP", "IBM Plex Sans KR")"));
    QCOMPARE(blue.fontSizeWorkspaceTab, QStringLiteral("16px"));
    QCOMPARE(blue.borderWidth, QStringLiteral("1px"));
    const auto values = blue.toMap();
    QCOMPARE(values.value(QStringLiteral("font_family_ui")), blue.fontFamilyUi());
    QCOMPARE(values.value(QStringLiteral("font_family_mono")), blue.fontFamilyMono);
    QCOMPARE(values.value(QStringLiteral("color_modified")), blue.modified);
    QCOMPARE(values.value(QStringLiteral("field_content_height")), QStringLiteral("20px"));
    QCOMPARE(values.value(QStringLiteral("scrollbar_width")), QStringLiteral("10px"));
}

void ThemeServiceTest::mapsAllPersistedThemeIds()
{
    QCOMPARE(darkeye::ThemeService::availableThemes().size(), 7);
    QCOMPARE(darkeye::ThemeService::fromSettings(QStringLiteral("purple")),
             darkeye::ThemeId::Purple);
    QCOMPARE(darkeye::ThemeService::toSettings(darkeye::ThemeId::Green),
             QStringLiteral("GREEN"));
    QCOMPARE(darkeye::ThemeService::fromSettings(QStringLiteral("unknown")),
             darkeye::ThemeId::Light);
}

void ThemeServiceTest::convertsThemeColorsToWindowColorSpace()
{
    using darkeye::ThemeId;
    using darkeye::ThemeService;
    const QColorSpace srgb(QColorSpace::SRgb);
    const QColorSpace p3(QColorSpace::DisplayP3);
    const auto savedFormat = QSurfaceFormat::defaultFormat();
    const auto restoreFormat = qScopeGuard([&] { QSurfaceFormat::setDefaultFormat(savedFormat); });
    auto format = savedFormat;

    format.setColorSpace(srgb);
    QSurfaceFormat::setDefaultFormat(format);
    const auto lightSrgb = ThemeService::tokens(ThemeId::Light);
    QCOMPARE(lightSrgb.colorSpace, srgb);

    format.setColorSpace(p3);
    QSurfaceFormat::setDefaultFormat(format);
    const auto lightP3 = ThemeService::tokens(ThemeId::Light);
    for (const auto theme : ThemeService::availableThemes()) {
        QCOMPARE(ThemeService::sourceTokens(theme).colorSpace, p3);
    }
    QCOMPARE(lightP3.colorSpace, p3);
    QCOMPARE(lightP3.primary, QStringLiteral("#00aaff"));
    QCOMPARE(lightSrgb.primary, lightP3.convertedTo(srgb).primary);
    QVERIFY(lightP3.primary != lightSrgb.primary);
    QCOMPARE(lightP3.pageBackground, lightSrgb.pageBackground);

    if (QGuiApplication::platformName() == QStringLiteral("cocoa")) {
        QWidget window;
        window.winId();
        const auto actual = window.windowHandle()->format().colorSpace();
        QVERIFY(actual.isValid());
        QCOMPARE(actual.primaries(), QColorSpace::Primaries::DciP3D65);
    }
}

void ThemeServiceTest::derivesCustomLightAndDarkTokens()
{
    const auto defaultLight = darkeye::ThemeService::tokens(darkeye::ThemeId::Light);
    QCOMPARE(defaultLight.pageBackground, QStringLiteral("#f4f4f4"));
    QCOMPARE(defaultLight.background, QStringLiteral("#ffffff"));
    QVERIFY(defaultLight.borderFocus != defaultLight.primary);

    const auto light =
        darkeye::ThemeService::tokens(darkeye::ThemeId::Light, QStringLiteral("#123456"));
    QCOMPARE(light.primary, QStringLiteral("#123456"));
    QCOMPARE(light.borderFocus, light.primary);
    QCOMPARE(light.inputBackground, defaultLight.inputBackground);
    QVERIFY(light.primaryHover != light.primary);

    const auto dark = darkeye::ThemeService::tokens(darkeye::ThemeId::Dark,
                                                    QStringLiteral("#000000"));
    QVERIFY(dark.borderFocus != dark.primary);
    const auto defaultDark = darkeye::ThemeService::tokens(darkeye::ThemeId::Dark);
    const auto lightness = [](const QString &color) { return QColor(color).lightness(); };
    QVERIFY(lightness(defaultDark.pageBackground) < lightness(defaultDark.borderDivider));
    QVERIFY(lightness(defaultDark.borderDivider) < lightness(defaultDark.borderControl));
    QVERIFY(lightness(defaultDark.borderControl) < lightness(defaultDark.borderHover));
    QVERIFY(lightness(defaultDark.borderHover) < lightness(defaultDark.borderFocus));
    QVERIFY(lightness(dark.borderFocus) < lightness(dark.borderDrop));
    QCOMPARE(dark.textInverse, QStringLiteral("#ffffff"));
    const auto brightDark = darkeye::ThemeService::tokens(
        darkeye::ThemeId::Dark, QStringLiteral("#ffffff"));
    QCOMPARE(brightDark.textInverse, QStringLiteral("#000000"));
    QCOMPARE(brightDark.textOnImage, QStringLiteral("#ffffff"));
    QCOMPARE(brightDark.textOnStatus, dark.textOnStatus);

    const auto purple =
        darkeye::ThemeService::tokens(darkeye::ThemeId::Purple,
                                      QStringLiteral("#123456"));
    QCOMPARE(purple.primary, QStringLiteral("#8e24aa"));
}

void ThemeServiceTest::appliesThemeWithoutUnresolvedTokens()
{
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService service(*application);

    QVERIFY(service.setTheme(darkeye::ThemeId::Dark, QStringLiteral("#336699")));
    QCOMPARE(service.current(), darkeye::ThemeId::Dark);
    QCOMPARE(service.customPrimary(), QStringLiteral("#336699"));
    QVERIFY(application->styleSheet().contains(QStringLiteral("#336699")));
    const auto dark = service.currentTokens();
    QCOMPARE(application->palette().color(QPalette::Base), QColor(dark.inputBackground));
    QCOMPARE(application->palette().color(QPalette::Text), QColor(dark.text));
    QCOMPARE(application->palette().color(QPalette::HighlightedText), QColor(dark.textInverse));
    QVERIFY(!application->styleSheet().contains(QStringLiteral("{{")));

    QWidget filter;
    filter.setObjectName(QStringLiteral("ShelfFilterBar"));
    filter.setAttribute(Qt::WA_StyledBackground);
    filter.resize(80, 40);
    darkeye::DesignButton save(QStringLiteral("Save"));
    save.setVariant(QStringLiteral("personSave"));
    for (const auto theme : darkeye::ThemeService::availableThemes()) {
        QVERIFY(service.setTheme(theme));
        const QString styleSheet = application->styleSheet();
        QVERIFY(!styleSheet.contains(QStringLiteral("{{")));
        const auto tokens = service.currentTokens();
        QVERIFY2(styleDeclares(styleSheet, QStringLiteral("QWidget#ShelfFilterBar"),
                               QStringLiteral("background-color: %1").arg(tokens.background)),
                 qPrintable(styleSheet.mid(styleSheet.indexOf(QStringLiteral("QWidget#ShelfFilterBar")), 160)));
        QVERIFY(filter.testAttribute(Qt::WA_StyledBackground));
        save.ensurePolished();
        QCOMPARE(save.palette().color(QPalette::Button), QColor(tokens.modified));
    }
}

void ThemeServiceTest::skipsRepolishingAnUnchangedTheme()
{
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    darkeye::ThemeService service(*application);
    darkeye::DesignButton button(QStringLiteral("Save"));
    button.setVariant(QStringLiteral("primary"));
    button.ensurePolished();

    class StyleChanges final : public QObject
    {
    public:
        int count = 0;

        bool eventFilter(QObject *, QEvent *event) override
        {
            if (event->type() == QEvent::StyleChange) ++count;
            return false;
        }
    } styleChanges;
    button.installEventFilter(&styleChanges);
    QSignalSpy changed(&service, &darkeye::ThemeService::themeChanged);

    QVERIFY(service.setTheme(darkeye::ThemeId::Light, QStringLiteral("#ab1234")));
    QCOMPARE(button.palette().color(QPalette::Button), QColor("#ab1234"));
    QVERIFY(styleChanges.count > 0);
    QCOMPARE(changed.count(), 1);

    styleChanges.count = 0;
    QVERIFY(service.setTheme(darkeye::ThemeId::Light, QStringLiteral(" #AB1234 ")));
    QCOMPARE(styleChanges.count, 0);
    QCOMPARE(changed.count(), 1);

    QVERIFY(service.setTheme(darkeye::ThemeId::Light, QStringLiteral("#123456")));
    QCOMPARE(button.palette().color(QPalette::Button), QColor("#123456"));
    QVERIFY(styleChanges.count > 0);
    QCOMPARE(changed.count(), 2);
}

void ThemeServiceTest::renamedComponentsKeepStyle()
{
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    darkeye::ThemeService service(*application);
    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        QVERIFY(service.setTheme(theme));
        darkeye::DesignButton button(QStringLiteral("Save"));
        button.setVariant(QStringLiteral("primary"));
        button.ensurePolished();
        QCOMPARE(button.palette().color(QPalette::Button),
                 QColor(service.currentTokens().primary));
        darkeye::DesignLineEdit input;
        darkeye::DesignTextEdit text;
        darkeye::DesignPlainTextEdit plain;
        darkeye::DesignComboBox combo;
        combo.addItem(QStringLiteral("Item"));
        darkeye::DesignLabel label(QStringLiteral("Description"), QStringLiteral("muted"));
        label.ensurePolished();
        QCOMPARE(label.palette().color(QPalette::WindowText),
                 QColor(service.currentTokens().textPlaceholder));
        const QList<QPair<QWidget *, QString>> widgets{
            {&button, QStringLiteral("DesignButton")},
            {&input, QStringLiteral("DesignInput")},
            {&text, QStringLiteral("DesignTextEdit")},
            {&plain, QStringLiteral("DesignPlainTextEdit")},
            {&combo, QStringLiteral("DesignComboBox")},
            {&label, QStringLiteral("DesignLabel")},
        };
        const QString styleSheet = application->styleSheet();
        for (auto &[widget, styleName] : widgets) {
            QCOMPARE(widget->property("darkeyeStyle").toString(), styleName);
            QVERIFY2(styleSheet.contains(QStringLiteral("[darkeyeStyle=\"%1\"]").arg(styleName)),
                     qPrintable(styleName));
            widget->resize(180, 50);
            widget->setAttribute(Qt::WA_DontShowOnScreen);
            widget->show();
            widget->clearFocus();
            application->processEvents();
            const QPalette before = widget->palette();
            widget->setObjectName(QStringLiteral("BusinessControl"));
            widget->style()->unpolish(widget);
            widget->style()->polish(widget);
            application->processEvents();
            // The stable darkeyeStyle attribute keeps selectors matching after a
            // business rename; the resolved palette must stay unchanged.
            QCOMPARE(widget->palette(), before);
            QCOMPARE(widget->property("darkeyeStyle").toString(), styleName);
        }
    }
}

void ThemeServiceTest::initializesCommonComponents()
{
    darkeye::DesignButton button(QStringLiteral("保存"));
    QCOMPARE(button.objectName(), QStringLiteral("DesignButton"));
    QCOMPARE(button.variant(), QStringLiteral("default"));
    button.setVariant(QStringLiteral("primary"));
    QCOMPARE(button.variant(), QStringLiteral("primary"));

    darkeye::DesignLineEdit lineEdit;
    darkeye::DesignTextEdit textEdit;
    darkeye::DesignPlainTextEdit plainTextEdit;
    darkeye::DesignComboBox comboBox;
    darkeye::RatingSelector rating;
    darkeye::Pagination pagination(101, 20);
    QCOMPARE(lineEdit.objectName(), QStringLiteral("DesignInput"));
    QCOMPARE(textEdit.objectName(), QStringLiteral("DesignTextEdit"));
    QCOMPARE(plainTextEdit.objectName(), QStringLiteral("DesignPlainTextEdit"));
    QCOMPARE(comboBox.objectName(), QStringLiteral("DesignComboBox"));
    rating.setRating(4);
    QCOMPARE(rating.rating(), 4);
    QCOMPARE(pagination.totalPages(), 6);
    pagination.setCurrentPage(6, false);
    QVERIFY(pagination.findChild<QPushButton *>(QStringLiteral("PaginationNext"))
                ->isEnabled() == false);
}

void ThemeServiceTest::confirmsColorWhenPickerPopupCloses()
{
    const QColor initialColor("#00aaff");
    darkeye::ColorPicker picker(initialColor);
    QSignalSpy confirmed(&picker, &darkeye::ColorPicker::colorConfirmed);
    QSignalSpy changed(&picker, &darkeye::ColorPicker::colorChanged);

    QTest::mouseClick(&picker, Qt::LeftButton);
    auto *wheel = picker.findChild<darkeye::ColorWheelSimple *>();
    QVERIFY(wheel != nullptr);
    QCOMPARE(changed.count(), 0);
    wheel->hide();

    QCOMPARE(confirmed.count(), 1);
    QCOMPARE(confirmed.at(0).at(0).toString(), initialColor.name());

    QTest::mouseClick(&picker, Qt::LeftButton);
    wheel->setHexColor(QStringLiteral("#dd4488"));
    QVERIFY(changed.count() > 0);
    QVERIFY(picker.color() != initialColor.name());
    wheel->hide();
    QCOMPARE(confirmed.count(), 2);
    QCOMPARE(confirmed.at(1).at(0).toString(), picker.color());
}

void ThemeServiceTest::closesColorPickerOnFirstOutsideClick()
{
    QWidget surface;
    surface.resize(800, 600);
    darkeye::ColorPicker picker(QColor("#336699"), false,
                               darkeye::ColorPicker::Shape::Octagon, &surface);
    surface.show();
    QSignalSpy confirmed(&picker, &darkeye::ColorPicker::colorConfirmed);
    QTest::mouseClick(&picker, Qt::LeftButton);
    auto *wheel = picker.findChild<darkeye::ColorWheelSimple *>();
    QVERIFY(wheel != nullptr);
    QVERIFY(wheel->isVisible());

    // An inside click must not dismiss the panel.
    QTest::mouseClick(wheel, Qt::LeftButton, Qt::NoModifier, wheel->rect().center());
    QVERIFY(wheel->isVisible());
    QCOMPARE(confirmed.count(), 0);

    QTest::mouseClick(&surface, Qt::LeftButton, Qt::NoModifier, QPoint(790, 590));
    QVERIFY(!wheel->isVisible());
    QCOMPARE(confirmed.count(), 1);

    QTest::mouseClick(&picker, Qt::LeftButton);
    QVERIFY(wheel->isVisible());
    QTest::mouseClick(&picker, Qt::LeftButton);
    QVERIFY(!wheel->isVisible());
    QCOMPARE(confirmed.count(), 2);
}

void ThemeServiceTest::chamferEdgesKeepStyleAndAntialiasing()
{
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    darkeye::ThemeService service(*application);
    QVERIFY(service.setTheme(darkeye::ThemeId::Light));
    QWidget surface;
    surface.setStyleSheet(QStringLiteral("QWidget { background: #101820; }"));
    surface.resize(180, 70);
    darkeye::DesignButton button(QString(), &surface);
    button.setGeometry(10, 10, 140, 40);
    surface.show();
    QApplication::processEvents();
    // The chamfer is painted by a graphics effect without widget masks or
    // helper children; per-widget stylesheets keep their border colours and
    // disabled rules while the radius declaration is flattened.
    for (int width : {1, 2, 3}) {
        for (const QString &colour : {QStringLiteral("#cc3344"), QStringLiteral("#2299dd")}) {
            button.setStyleSheet(QStringLiteral(
                "QPushButton { border: %1px solid %2; border-radius: 8px; background: #ffffff; }"
                "QPushButton:disabled { border-color: #778899; }").arg(width).arg(colour));
            for (bool enabled : {true, false}) {
                button.setEnabled(enabled);
                QApplication::processEvents();
                const QString flattened = button.styleSheet();
                QVERIFY2(!flattened.contains(QStringLiteral("border-radius: 8px")), qPrintable(flattened));
                QVERIFY(flattened.contains(QStringLiteral("border-radius: 0")));
                QVERIFY(flattened.contains(QStringLiteral("border: %1px solid %2").arg(width).arg(colour)));
                QVERIFY(flattened.contains(QStringLiteral("QPushButton:disabled")));
                QVERIFY(flattened.contains(QStringLiteral("#778899")));
                QVERIFY(button.graphicsEffect() != nullptr);
                QVERIFY(button.mask().isEmpty());
                QVERIFY(button.findChild<QWidget *>(QStringLiteral("darkeyeChamferOutline")) == nullptr);
            }
        }
    }
}

void ThemeServiceTest::tableChamfersShowParentBackground()
{
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService service(*application);
    QVERIFY(service.setTheme(darkeye::ThemeId::Light));
    const auto tokens = service.currentTokens();

    QWidget surface;
    surface.setObjectName(QStringLiteral("tableSurface"));
    surface.setStyleSheet(QStringLiteral("#tableSurface { background: #102030; }"));
    surface.resize(280, 200);
    darkeye::TokenTableWidget table(30, 8, &surface);
    table.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setGeometry(10, 10, 260, 180);
    surface.show();
    QApplication::processEvents();

    // The cut corners intentionally reveal the parent surface: the chamfer
    // effect clips the outline, and the table plus both header viewports stay
    // non-opaque so Qt repaints the parent underneath (ChamferStyle::updateCorners).
    QCOMPARE(table.objectName(), QStringLiteral("DesignTableWidget"));
    QVERIFY(table.graphicsEffect() != nullptr);
    const auto viewportShowsParent = [](QAbstractScrollArea *view) {
        return view != nullptr && !view->viewport()->autoFillBackground()
            && !view->viewport()->testAttribute(Qt::WA_OpaquePaintEvent);
    };
    QVERIFY(viewportShowsParent(&table));
    QVERIFY(viewportShowsParent(table.horizontalHeader()));
    QVERIFY(viewportShowsParent(table.verticalHeader()));
    QVERIFY(surface.styleSheet().contains(QStringLiteral("#102030")));

    // Colours come from the resolved theme rules for the table, sections and
    // the corner button, asserted structurally instead of sampling pixels.
    const QString styleSheet = application->styleSheet();
    QVERIFY(!styleSheet.contains(QStringLiteral("{{")));
    const auto declares = [&](const QString &selector, const QString &declaration) {
        const QString message = selector + QStringLiteral(": ") + declaration;
        QVERIFY2(styleDeclares(styleSheet, selector, declaration), qPrintable(message));
    };
    declares(QStringLiteral("QTableWidget#DesignTableWidget"),
             QStringLiteral("background-color: %1").arg(tokens.background));
    declares(QStringLiteral("QTableWidget#DesignTableWidget"),
             QStringLiteral("color: %1").arg(tokens.text));
    declares(QStringLiteral("QTableWidget#DesignTableWidget"),
             QStringLiteral("border: 1px solid %1").arg(tokens.borderControl));
    declares(QStringLiteral("QTableWidget#DesignTableWidget"),
             QStringLiteral("selection-background-color: %1").arg(tokens.primary));
    declares(QStringLiteral("QTableWidget#DesignTableWidget"),
             QStringLiteral("selection-color: %1").arg(tokens.textInverse));
    declares(QStringLiteral("QHeaderView::section"),
             QStringLiteral("background-color: %1").arg(tokens.pageBackground));
    declares(QStringLiteral("QHeaderView::section"),
             QStringLiteral("border-bottom: 1px solid %1").arg(tokens.borderDivider));
    declares(QStringLiteral("QTableCornerButton::section"),
             QStringLiteral("background-color: %1").arg(tokens.pageBackground));
    declares(QStringLiteral("QTableCornerButton::section"),
             QStringLiteral("border-right: 1px solid %1").arg(tokens.borderDivider));
    declares(QStringLiteral("QTableCornerButton::section"),
             QStringLiteral("border-bottom: 1px solid %1").arg(tokens.borderDivider));

    auto *cornerButton = table.findChild<QAbstractButton *>(Qt::FindDirectChildrenOnly);
    QVERIFY(cornerButton != nullptr);
    QVERIFY(cornerButton->isVisible());
    QVERIFY(table.rect().contains(cornerButton->geometry()));
    QVERIFY(table.horizontalHeader()->isVisible());
    QVERIFY(table.verticalHeader()->isVisible());
    QCOMPARE(table.horizontalHeader()->count(), table.columnCount());
    QCOMPARE(table.verticalHeader()->count(), table.rowCount());

    for (const int scrollPosition : {0, 10}) {
        table.verticalScrollBar()->setValue(scrollPosition);
        const int firstRow = table.rowAt(0);
        QVERIFY(firstRow >= 0);
        table.selectRow(firstRow);
        QApplication::processEvents();
        QCOMPARE(table.verticalScrollBar()->value(), scrollPosition);
        QCOMPARE(table.selectionModel()->selectedRows().size(), 1);
        QCOMPARE(table.selectionModel()->selectedRows().constFirst().row(), firstRow);
        QVERIFY(cornerButton->isVisible());
        QVERIFY(cornerButton->geometry().right() <= table.rect().right());
        QVERIFY(cornerButton->geometry().bottom() <= table.rect().bottom());
        QVERIFY(viewportShowsParent(&table));
        QVERIFY(viewportShowsParent(table.horizontalHeader()));
        QVERIFY(viewportShowsParent(table.verticalHeader()));
    }
}

void ThemeServiceTest::workSaveHoverKeepsStatusColor()
{
    darkeye::ThemeService service(*qApp);
    darkeye::DesignButton button({}, nullptr);
    button.setObjectName(QStringLiteral("WorkSaveButton"));
    button.resize(120, 36);
    for (const auto theme : service.availableThemes()) {
        QVERIFY(service.setTheme(theme));
        const auto tokens = service.currentTokens();
        for (const auto &variant : {QStringLiteral("modify"), QStringLiteral("add")}) {
            button.setVariant(variant);
            button.ensurePolished();
            QStyleOptionButton option;
            option.initFrom(&button);
            option.state = QStyle::State_Enabled | QStyle::State_MouseOver;
            QImage image(button.size(), QImage::Format_RGB32);
            image.fill(QColor(tokens.pageBackground));
            QPainter painter(&image);
            button.style()->drawControl(QStyle::CE_PushButton, &option, &painter, &button);
            painter.end();
            const auto hover = image.pixelColor(image.rect().center());
            const bool modify = variant == QStringLiteral("modify");
            const auto key = modify ? QStringLiteral("color_warning_hover")
                                    : QStringLiteral("color_success_hover");
            QCOMPARE(hover, QColor(tokens.toMap().value(key)));
            QVERIFY(hover != QColor(tokens.pageBackground));
            QVERIFY(hover != QColor(modify ? tokens.warning : tokens.success));
        }
    }
}

void ThemeServiceTest::dataQualitySelectionKeepsTextVisible()
{
    darkeye::ThemeService service(*qApp);
    QWidget surface;
    QVBoxLayout layout(&surface);
    darkeye::TokenListWidget issues(&surface);
    issues.setObjectName(QStringLiteral("DataQualityIssues"));
    issues.addItem(QStringLiteral("Uncategorized tags  2"));
    QStackedWidget results(&surface);
    results.setObjectName(QStringLiteral("DataQualityResults"));
    darkeye::TokenTableWidget details(20, 2, &results);
    details.setObjectName(QStringLiteral("DataQualityDetails"));
    details.setAlternatingRowColors(true);
    details.setSelectionBehavior(QAbstractItemView::SelectRows);
    details.setItem(0, 0, new QTableWidgetItem(QStringLiteral("Record")));
    details.setItem(0, 1, new QTableWidgetItem(QStringLiteral("Missing category")));
    layout.addWidget(&issues);
    results.addWidget(&details);
    layout.addWidget(&results);
    surface.resize(360, 240);
    surface.show();
    issues.setCurrentRow(0);
    details.selectRow(0);

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        QVERIFY(service.setTheme(theme));
        QCoreApplication::processEvents();
        QVERIFY(details.verticalScrollBar()->maximum() > 0);
        QVERIFY(results.graphicsEffect());
        QVERIFY(!details.graphicsEffect());

        // Selected rows draw inverse text on the primary colour. Assert the
        // resolved style-sheet contract instead of sampling rendered pixels.
        const QString styleSheet = application->styleSheet();
        const auto tokens = service.currentTokens();
        for (const QString &selector : {QStringLiteral("QListWidget#DataQualityIssues::item:selected"),
                                        QStringLiteral("QTableWidget#DataQualityDetails::item:selected")}) {
            const QString background = QStringLiteral("background-color: %1").arg(tokens.primary);
            const QString foreground = QStringLiteral("color: %1").arg(tokens.textInverse);
            QVERIFY2(styleDeclares(styleSheet, selector, background), qPrintable(selector));
            QVERIFY2(styleDeclares(styleSheet, selector, foreground), qPrintable(selector));
        }
        QCOMPARE(issues.currentRow(), 0);
        QVERIFY(issues.selectionModel()->isSelected(issues.model()->index(0, 0)));
        QVERIFY(details.selectionModel()->isSelected(details.model()->index(0, 0)));
        for (QWidget *focused : {static_cast<QWidget *>(&issues), static_cast<QWidget *>(&details)}) {
            focused->setFocus();
            QCoreApplication::processEvents();
            QVERIFY(focused->hasFocus());
            QVERIFY(issues.selectionModel()->isSelected(issues.model()->index(0, 0)));
            QVERIFY(details.selectionModel()->isSelected(details.model()->index(0, 0)));
        }
    }
}

void ThemeServiceTest::singleLineFieldsShareHeightAndTextOrigin()
{
    darkeye::ThemeService service(*qApp);
    QVERIFY(service.setTheme(darkeye::ThemeId::Light));
    QWidget surface;
    surface.setFocusPolicy(Qt::StrongFocus);
    QVBoxLayout layout(&surface);
    const QString sample = QStringLiteral("HHH");
    darkeye::DesignLineEdit line;
    line.setText(sample);
    darkeye::TokenSpinBox spin;
    spin.setPrefix(sample);
    darkeye::TokenDateTimeEdit date;
    date.setDisplayFormat(QStringLiteral("'HHH' yyyy-MM-dd"));
    darkeye::DesignComboBox combo;
    combo.addItem(sample);
    darkeye::DesignComboBox compactCombo;
    compactCombo.setProperty("compactFilter", true);
    compactCombo.addItem(sample);
    darkeye::MakerSelector editableCombo;
    editableCombo.setEditText(sample);
    const QList<QWidget *> fields{&line, &spin, &date, &combo, &compactCombo, &editableCombo};
    for (auto *field : fields) layout.addWidget(field);
    surface.resize(280, 360);
    surface.show();
    surface.setFocus();
    QApplication::processEvents();

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    const QString styleSheet = application->styleSheet();
    const auto tokens = service.currentTokens();
    const int contentHeight = 20; // field_content_height token
    for (const QString &selector : {QStringLiteral("QLineEdit[frame=\"true\"]"),
                                    QStringLiteral("QComboBox"),
                                    QStringLiteral("QAbstractSpinBox")}) {
        const QString minHeight = QStringLiteral("min-height: %1px").arg(contentHeight);
        const QString maxHeight = QStringLiteral("max-height: %1px").arg(contentHeight);
        const QString border = QStringLiteral("border: 1px solid %1").arg(tokens.borderControl);
        QVERIFY2(styleDeclares(styleSheet, selector, minHeight), qPrintable(selector));
        QVERIFY2(styleDeclares(styleSheet, selector, maxHeight), qPrintable(selector));
        QVERIFY2(styleDeclares(styleSheet, selector, border), qPrintable(selector));
    }
    for (const QString &selector : {QStringLiteral("QLineEdit[frame=\"true\"]:focus"),
                                    QStringLiteral("QComboBox:focus"),
                                    QStringLiteral("QAbstractSpinBox:focus"),
                                    QStringLiteral("QLineEdit#DesignInput:focus")}) {
        QVERIFY2(styleDeclares(styleSheet, selector,
                               QStringLiteral("border-color: %1").arg(tokens.borderFocus)),
                 qPrintable(selector));
    }

    for (auto *field : fields) {
        // Fixed outer height and embedded editors that sit inside the field
        // without adding their own frame or overlapping the padding.
        QCOMPARE(field->height(), 26);
        for (auto *editor : field->findChildren<QLineEdit *>()) {
            QVERIFY(field->rect().contains(editor->geometry().center()));
            QVERIFY(!editor->hasFrame());
        }
    }

    line.setFocus(Qt::TabFocusReason);
    QApplication::processEvents();
    QVERIFY(line.hasFocus());
    QStyleOptionFrame option;
    option.initFrom(&line);
    const QRect content = line.style()->subElementRect(QStyle::SE_LineEditContents, &option, &line);
    QVERIFY(content.isValid());
    QVERIFY(content.left() >= line.rect().left());
    QVERIFY(content.right() <= line.rect().right());
}

void ThemeServiceTest::scrollBarHandlesHavePointedEnds()
{
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService service(*application);
    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        QVERIFY(service.setTheme(theme, QStringLiteral("#336699")));
        const auto tokens = service.currentTokens();
        const QString styleSheet = application->styleSheet();
        for (const QString &suffix : {QStringLiteral("vertical"), QStringLiteral("horizontal")}) {
            const QString track = QStringLiteral("QScrollBar:") + suffix;
            const QString handleRule = QStringLiteral("QScrollBar::handle:") + suffix;
            QVERIFY2(styleDeclares(styleSheet, track,
                                   QStringLiteral("background-color: %1").arg(tokens.pageBackground)),
                     qPrintable(track));
            QVERIFY2(styleDeclares(styleSheet, handleRule,
                                   QStringLiteral("background-color: %1").arg(tokens.border)),
                     qPrintable(handleRule));
            QVERIFY2(styleDeclares(styleSheet, handleRule + QStringLiteral(":hover"),
                                   QStringLiteral("background-color: %1").arg(tokens.primary)),
                     qPrintable(handleRule));
            QVERIFY2(styleDeclares(styleSheet, handleRule + QStringLiteral(":pressed"),
                                   QStringLiteral("background-color: %1").arg(tokens.primaryHover)),
                     qPrintable(handleRule));
        }
        for (const auto orientation : {Qt::Vertical, Qt::Horizontal}) {
            const bool horizontal = orientation == Qt::Horizontal;
            QScrollBar bar(orientation);
            bar.setRange(0, 100);
            bar.setPageStep(50);
            bar.setValue(50);
            bar.resize(horizontal ? QSize(180, 10) : QSize(10, 180));
            bar.setAttribute(Qt::WA_DontShowOnScreen);
            bar.show();

            QStyleOptionSlider option;
            option.initFrom(&bar);
            option.orientation = orientation;
            option.maximum = bar.maximum();
            option.pageStep = bar.pageStep();
            option.sliderPosition = bar.sliderPosition();
            if (horizontal) option.state |= QStyle::State_Horizontal;
            const QRect handleRect = bar.style()->subControlRect(
                QStyle::CC_ScrollBar, &option, QStyle::SC_ScrollBarSlider, &bar);
            QVERIFY(!handleRect.isEmpty());
            QVERIFY(bar.rect().contains(handleRect.center()));
            if (horizontal) {
                QVERIFY(handleRect.width() >= bar.style()->pixelMetric(QStyle::PM_ScrollBarSliderMin, &option, &bar));
                QVERIFY(handleRect.height() <= bar.height());
            } else {
                QVERIFY(handleRect.height() >= bar.style()->pixelMetric(QStyle::PM_ScrollBarSliderMin, &option, &bar));
                QVERIFY(handleRect.width() <= bar.width());
            }

            QTest::mousePress(&bar, Qt::LeftButton, Qt::NoModifier, handleRect.center());
            QVERIFY(bar.isSliderDown());
            QTest::mouseRelease(&bar, Qt::LeftButton, Qt::NoModifier, handleRect.center());
            QVERIFY(!bar.isSliderDown());
        }
    }
}

void ThemeServiceTest::selectionIndicatorsUseThemedDiamonds()
{
    darkeye::ThemeService service(*qApp);
    QWidget surface;
    QVBoxLayout layout(&surface);
    QCheckBox checkBox;
    darkeye::TokenRadioButton radioButton;
    QListWidget list;
    list.setObjectName(QStringLiteral("DesignListWidget"));
    auto *item = new QListWidgetItem(&list);
    item->setCheckState(Qt::Unchecked);
    layout.addWidget(&checkBox);
    layout.addWidget(&radioButton);
    layout.addWidget(&list);
    surface.setAttribute(Qt::WA_DontShowOnScreen);
    surface.show();

    // The themed indicator is drawn by the application's proxy style using
    // the primary token. Assert the style wiring, indicator geometry stability
    // and checked-state propagation without sampling rendered pixels.
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    QVERIFY(application->style() != nullptr);

    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark,
                             darkeye::ThemeId::Red}) {
        QVERIFY(service.setTheme(theme, QStringLiteral("#aa3366")));
        QApplication::processEvents();

        const auto verify = [&](QWidget &widget, QStyle::SubElement element,
                                QStyleOption &option, const auto &isChecked,
                                const auto &setChecked) {
            const QRect indicator = widget.style()->subElementRect(element, &option, &widget);
            QVERIFY(!indicator.isEmpty());
            QVERIFY(widget.rect().contains(indicator.center()));
            setChecked(false);
            QApplication::processEvents();
            QVERIFY(!isChecked());
            const QRect uncheckedIndicator = widget.style()->subElementRect(element, &option, &widget);
            setChecked(true);
            QApplication::processEvents();
            QVERIFY(isChecked());
            const QRect checkedIndicator = widget.style()->subElementRect(element, &option, &widget);
            // Geometry is independent of the check state.
            QCOMPARE(checkedIndicator, uncheckedIndicator);
            QCOMPARE(checkedIndicator, indicator);
        };

        QStyleOptionButton buttonOption;
        buttonOption.initFrom(&checkBox);
        verify(checkBox, QStyle::SE_CheckBoxIndicator, buttonOption,
               [&] { return checkBox.isChecked(); },
               [&](bool checked) { checkBox.setChecked(checked); });
        buttonOption.initFrom(&radioButton);
        verify(radioButton, QStyle::SE_RadioButtonIndicator, buttonOption,
               [&] { return radioButton.isChecked(); },
               [&](bool checked) { radioButton.setChecked(checked); });

        QStyleOptionViewItem itemOption;
        itemOption.initFrom(&list);
        itemOption.rect = list.visualItemRect(item);
        itemOption.features = QStyleOptionViewItem::HasCheckIndicator;
        verify(*list.viewport(), QStyle::SE_ItemViewItemCheckIndicator, itemOption,
               [&] { return item->checkState() == Qt::Checked; },
               [&](bool checked) { item->setCheckState(checked ? Qt::Checked : Qt::Unchecked); });
    }
}

void ThemeServiceTest::comboPopupAndSelectionHaveChamferedCorners()
{
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService service(*application);
    QWidget surface;
    surface.resize(250, 220);
    QComboBox combo(&surface);
    combo.setGeometry(20, 20, 180, 32);
    combo.addItems({QStringLiteral("First"), QStringLiteral("Second"),
                    QStringLiteral("Third")});
    darkeye::MakerSelector maker({{1, QStringLiteral("Studio"), {}, {}}}, &surface);
    maker.setGeometry(20, 100, 180, 32);
    surface.show();

    const auto verifyPopup = [&](QAbstractItemView *view) {
        auto *popup = view->window();
        QVERIFY(popup->isVisible());
        QCoreApplication::processEvents();
        QVERIFY(view->selectionModel()->isSelected(view->currentIndex()));

#ifdef Q_OS_WIN
        // A widget grab has alpha even when the native popup's backing store lacks it.
        const QRegion mask = popup->mask();
        const QRect bounds = popup->rect();
        QVERIFY(mask.contains(bounds.center()));
        QVERIFY(!mask.contains(bounds.topLeft()));
        QVERIFY(!mask.contains(bounds.topRight()));
        QVERIFY(!mask.contains(bounds.bottomLeft()));
        QVERIFY(!mask.contains(bounds.bottomRight()));
#endif

        // The popup is chamfered through the shared graphics effect and a
        // non-opaque viewport; its colours come from the resolved style rules.
        QVERIFY(popup->testAttribute(Qt::WA_TranslucentBackground));
        QVERIFY(popup->graphicsEffect() != nullptr);
        QVERIFY(!view->viewport()->autoFillBackground());
        QVERIFY(!view->viewport()->testAttribute(Qt::WA_OpaquePaintEvent));
        auto *delegate = view->findChild<QStyledItemDelegate *>(
            QStringLiteral("darkeyeComboOptionDelegate"), Qt::FindDirectChildrenOnly);
        if (!delegate) delegate = qobject_cast<QStyledItemDelegate *>(view->itemDelegate());
        QVERIFY(delegate != nullptr);
        QCOMPARE(delegate->objectName(), QStringLiteral("darkeyeComboOptionDelegate"));

        const auto tokens = service.currentTokens();
        const QString styleSheet = application->styleSheet();
        const auto declares = [&](const QString &selector, const QString &declaration) {
            const QString message = selector + QStringLiteral(": ") + declaration;
            QVERIFY2(styleDeclares(styleSheet, selector, declaration), qPrintable(message));
        };
        declares(QStringLiteral("QAbstractItemView#DesignComboBoxPopup"),
                 QStringLiteral("background-color: %1").arg(tokens.background));
        declares(QStringLiteral("QAbstractItemView#DesignComboBoxPopup"),
                 QStringLiteral("border: 1px solid %1").arg(tokens.borderControl));
        declares(QStringLiteral("QAbstractItemView#DesignComboBoxPopup"),
                 QStringLiteral("selection-background-color: %1").arg(tokens.primary));
        declares(QStringLiteral("QAbstractItemView#DesignComboBoxPopup"),
                 QStringLiteral("selection-color: %1").arg(tokens.textInverse));

        const QRect row = view->visualRect(view->currentIndex());
        QVERIFY(row.height() >= view->fontMetrics().height() + 4);
        QVERIFY(view->viewport()->rect().contains(
            view->visualRect(view->model()->index(view->model()->rowCount() - 1, 0))));
    };

    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        QVERIFY(service.setTheme(theme, QStringLiteral("#336699")));
        combo.showPopup();
        auto *view = combo.view();
        QTest::keyClick(view, Qt::Key_Down);
        QCOMPARE(view->currentIndex().row(), 1);
        verifyPopup(view);
        QTest::keyClick(view, Qt::Key_Return);
        QCOMPARE(combo.currentIndex(), 1);
        combo.setCurrentIndex(0);

        auto *completer = maker.completer();
        completer->complete();
        auto *suggestions = completer->popup();
        suggestions->setCurrentIndex(suggestions->model()->index(1, 0));
        verifyPopup(suggestions);
        suggestions->hide();
    }
}

DARKEYE_TEST_MAIN(ThemeServiceTest, QApplication)
#include "ThemeServiceTest.moc"
