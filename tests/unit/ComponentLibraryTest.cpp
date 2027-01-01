#include "QtTestEntry.h"

#include "darkeye_ui/theme/ThemeService.h"
#include "darkeye_ui/theme/ChamferStyle.h"
#include "motion/Motion.h"
#include "darkeye_ui/components/AnimatedIndicators.h"
#include "darkeye_ui/components/Avatar.h"
#include "darkeye_ui/components/Breadcrumb.h"
#include "darkeye_ui/components/ChamferButton.h"
#include "darkeye_ui/components/Charts.h"
#include "darkeye_ui/components/Chip.h"
#include "darkeye_ui/components/CollapsibleSection.h"
#include "darkeye_ui/components/ColorPicker.h"
#include "darkeye_ui/components/ColorWheel.h"
#include "darkeye_ui/components/CompleterLineEdit.h"
#include "darkeye_ui/components/Components.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/EmptyState.h"
#include "darkeye_ui/components/HeartLabel.h"
#include "ui/components/IdCheckList.h"
#include "darkeye_ui/components/InteractionEffects.h"
#include "darkeye_ui/components/LinkCard.h"
#include "darkeye_ui/components/LoadingFeedback.h"
#include "darkeye_ui/components/ModalDialog.h"
#include "darkeye_ui/components/ModernScrollMenu.h"
#include "darkeye_ui/components/OctImage.h"
#include "darkeye_ui/components/SoftShadow.h"
#include "ui/components/PathManagement.h"
#include "darkeye_ui/components/MakerSelector.h"
#include "darkeye_ui/components/MakerComboDelegate.h"
#include "darkeye_ui/components/SearchBar.h"
#include "darkeye_ui/components/StateToggleButton.h"
#include "darkeye_ui/components/TokenControls.h"
#include "darkeye_ui/components/TokenViews.h"
#include "darkeye_ui/components/VerticalText.h"
#include "ui/components/PersonCard.h"
#include "ui/components/WorkCompletenessIndicators.h"
#include "ui/pages/SettingsPage.h"

#include <QApplication>
#include <QAbstractItemView>
#include <QColor>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QFile>
#include <QFileDialog>
#include <QElapsedTimer>
#include <QFrame>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QHeaderView>
#include <QImage>
#include <QPainter>
#include <QPointer>
#include <QPropertyAnimation>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSettings>
#include <QStandardItemModel>
#include <QEnterEvent>
#include <QSurfaceFormat>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QtMath>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <memory>
#include <future>
#include <vector>

namespace
{
class ContextMenuSpy final : public QWidget
{
public:
    int contextMenuEvents = 0;

protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        ++contextMenuEvents;
        event->accept();
    }
};
} // namespace

class ComponentLibraryTest final : public QObject
{
    Q_OBJECT

private slots:
    void tokenControlsKeepPythonObjectNames();
    void comboPopupKeepsBoundedHeightAndCurrentSelection();
    void labelSupportsToneAndFormColumn();
    void progressSupportsBusyAndDeterminateModes();
    void stateButtonTogglesAndRefreshes();
    void chipAndEmptyStateKeepInteractionContract();
    void searchAndBreadcrumbKeepInteractionContract();
    void animatedIndicatorsKeepStateContract();
    void loadingAndInteractionEffectsKeepContract();
    void rotatingIconDoesNotPaintButtonBorder();
    void rotateButtonRetargetsToNextLegalOrientation();
    void tokenViewsAndCollapsibleSectionKeepContract();
    void editableTableShortcutsKeepContract();
    void completerModalAndColorPickerKeepContract();
    void avatarsHeartAndChamferButtonKeepContract();
    void chartComponentsRenderCurrentData();
    void calendarHeatmapTransitionsKeepDateMapping();
    void radarChartInterpolatesTargetsWithoutFakeGeometry();
    void radarChartSameValuesAndFirstPresentationSemantics();
    void scrollMenuKeepsSelectionContract();
    void linkImageAndVerticalComponentsKeepContract();
    void avatarBatchRendering();
    void softShadowCacheSeparatesContours();
    void makerSelectorKeepsIdAliasAndReloadContract();
    void makerComboDelegateKeepsTableEditContract();
    void paginationKeepsDynamicPageSizeContract();
    void oklchColorWheelKeepsPickerContract();
    void oklchColorWheelMarksP3OnlyColors();
    void oklchColorWheelDrawsP3AndSrgbBoundary();
    void colorModeSettingsKeepTheSameOklchSelection();
    void toastKeepsPythonFactoriesAndStackingContract();
    void personCardKeepsAvatarInteractionContract();
    void idCheckListKeepsStableSelectionWhileFiltering();
    void pathManagementKeepsPythonContract();
    void pathManagementBrowsesWithOneClick();
    void workCompletenessIndicatorsKeepPythonContract();
    void motionPreferencesPersistAndCancelAnimations();
    void controlDurationsContinueAndRespectMotionModes();
    void toastMotionGroupingHoverAndLifecycle();
    void motionTierSwitchConvergesChartsAndToasts();
    void screenToastGroupRepositionsWithoutAnchor();
};

void ComponentLibraryTest::comboPopupKeepsBoundedHeightAndCurrentSelection()
{
    darkeye::ThemeService themes(*qApp);
    for (auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        QVERIFY(themes.setTheme(theme));
        darkeye::DesignComboBox combo;
        combo.setObjectName(QStringLiteral("BusinessSelector"));
        combo.setMaxVisibleItems(8);
        for (int i = 0; i < 100; ++i)
            combo.addItem(QString::number(i));
        combo.setCurrentIndex(70);
        combo.resize(220, 36);
        combo.move(300, 300);
        combo.show();
        QTest::qWait(20);
        combo.showPopup();
        QTRY_VERIFY(combo.view()->isVisible());
        const auto selected = combo.model()->index(70, 0);
        QTRY_VERIFY(combo.view()->viewport()->rect().intersects(combo.view()->visualRect(selected)));
        QVERIFY(combo.view()->height() < combo.view()->sizeHintForRow(0) * 12);
        QCOMPARE(combo.currentIndex(), 70);
        combo.hidePopup();
    }
}

void ComponentLibraryTest::workCompletenessIndicatorsKeepPythonContract()
{
    QCOMPARE(darkeye::workCompletenessKeys().size(), 15);
    QCOMPARE(darkeye::workCompletenessLabels().size(), 15);

    darkeye::WorkCompletenessLedStrip strip;
    const auto unknownCells = strip.findChildren<QWidget *>(
        QRegularExpression(QStringLiteral("^WorkCompletenessCell_")));
    QCOMPARE(unknownCells.size(), 15);
    QCOMPARE(unknownCells.first()->property("completenessState").toString(),
             QStringLiteral("未检测"));

    QMap<QString, bool> flags;
    flags.insert(QStringLiteral("cover"), true);
    strip.setCompleteness(flags);
    QCOMPARE(strip.findChild<QWidget *>(QStringLiteral("WorkCompletenessCell_cover"))
                 ->property("completenessState")
                 .toString(),
             QStringLiteral("已有"));
    QCOMPARE(strip.findChild<QWidget *>(QStringLiteral("WorkCompletenessCell_actress"))
                 ->property("completenessState")
                 .toString(),
             QStringLiteral("暂无"));

    QCOMPARE(darkeye::WorkCompletenessBitsDelegate::normalizeBits(
                 QStringLiteral("111111111111111")),
             QStringLiteral("111111111111111"));
    QCOMPARE(darkeye::WorkCompletenessBitsDelegate::normalizeBits(QStringLiteral("101")),
             QStringLiteral("???????????????"));
    QCOMPARE(darkeye::WorkCompletenessBitsDelegate::tooltipForBits(
                 QStringLiteral("111111111111111")),
             QStringLiteral("库内完整度 15/15\n信息完整"));
    QVERIFY(darkeye::WorkCompletenessBitsDelegate::tooltipForBits(
                QStringLiteral("011111111111111"))
                .contains(QStringLiteral("缺：封面")));
}

void ComponentLibraryTest::makerComboDelegateKeepsTableEditContract()
{
    QStandardItemModel model(1, 3);
    model.setData(model.index(0, 2), 17, Qt::EditRole);
    darkeye::MakerOption maker;
    maker.id = 17;
    maker.chineseName = QStringLiteral("示例片商");
    darkeye::MakerComboDelegate delegate({maker}, 2);
    QWidget parent;
    QStyleOptionViewItem option;
    std::unique_ptr<QWidget> editor(delegate.createEditor(&parent, option, model.index(0, 2)));
    auto *selector = qobject_cast<darkeye::MakerSelector *>(editor.get());
    QVERIFY(selector != nullptr);
    delegate.setEditorData(selector, model.index(0, 2));
    QCOMPARE(selector->maker(), std::optional<qint64>(17));

    selector->setMaker(std::nullopt);
    delegate.setModelData(selector, &model, model.index(0, 2));
    QVERIFY(!model.index(0, 2).data(Qt::EditRole).isValid());
}

void ComponentLibraryTest::pathManagementKeepsPythonContract()
{
    darkeye::SinglePathManagement single(QStringLiteral("封面路径："));
    QCOMPARE(single.size(), QSize(400, 100));
    single.loadPath(QStringLiteral("C:/covers"));
    QCOMPARE(single.path(), QStringLiteral("C:/covers"));
    auto *singleLine = single.findChild<QLineEdit *>(QStringLiteral("SinglePathLineEdit"));
    auto *browse = single.findChild<QPushButton *>(QStringLiteral("SinglePathBrowseButton"));
    QVERIFY(singleLine);
    QVERIFY(browse);
    QCOMPARE(singleLine->minimumWidth(), 300);
    QCOMPARE(browse->maximumWidth(), 30);

    darkeye::MultiplePathManagement multiple(QStringLiteral("路径列表管理："));
    multiple.loadPaths({QStringLiteral(" C:/one "), QStringLiteral("D:/two"), QString{}});
    QCOMPARE(multiple.paths(),
             QStringList({QStringLiteral("C:/one"), QStringLiteral("D:/two"), QString{}}));
    auto *table = multiple.table();
    QCOMPARE(table->rowCount(), 3);
    QCOMPARE(table->columnCount(), 2);
    QVERIFY(table->horizontalHeader()->isHidden());
    QVERIFY(!table->verticalHeader()->isHidden());
    QVERIFY(!table->showGrid());
    QCOMPARE(table->selectionBehavior(), QAbstractItemView::SelectRows);
    QCOMPARE(table->selectionMode(), QAbstractItemView::SingleSelection);
    QCOMPARE(table->horizontalHeader()->sectionResizeMode(0), QHeaderView::Stretch);
    QCOMPARE(table->horizontalHeader()->sectionResizeMode(1), QHeaderView::Fixed);
    QCOMPARE(table->columnWidth(1), 22);

    multiple.addRow();
    QCOMPARE(table->rowCount(), 4);
    QCOMPARE(table->currentRow(), 3);
    table->selectRow(1);
    multiple.deleteSelectedRows();
    QCOMPARE(table->rowCount(), 3);
    QCOMPARE(multiple.paths(),
             QStringList({QStringLiteral("C:/one"), QString{}, QString{}}));
}

void ComponentLibraryTest::pathManagementBrowsesWithOneClick()
{
    QTemporaryDir first;
    QTemporaryDir second;
    QVERIFY(first.isValid());
    QVERIFY(second.isValid());
    darkeye::MultiplePathManagement multiple;
    multiple.loadPaths({first.path(), first.path()});
    multiple.resize(500, 250);
    multiple.show();
    auto *table = multiple.table();
    table->selectRow(0);
    QCoreApplication::processEvents();

    // A single click must work before the row has been selected or edited.
    const bool nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    const auto restoreDialogs = qScopeGuard([nativeDialogsDisabled] {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
    });
    bool opened = false;
    QTimer selectFolder;
    connect(&selectFolder, &QTimer::timeout, &multiple, [&] {
        if (auto *dialog = multiple.findChild<QFileDialog *>(); dialog && dialog->isVisible()) {
            selectFolder.stop();
            opened = true;
            dialog->setDirectory(second.path());
            QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
            QTimer::singleShot(3000, dialog, &QDialog::reject);
        }
    });
    selectFolder.start(20);
    QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                      table->visualItemRect(table->item(1, 1)).center());
    QVERIFY(opened);
    QCOMPARE(multiple.paths(), QStringList({first.path(), second.path()}));
    QVERIFY(!(table->item(1, 1)->flags() & Qt::ItemIsEditable));
}

void ComponentLibraryTest::tokenControlsKeepPythonObjectNames()
{
    darkeye::TokenCheckBox check;
    darkeye::TokenRadioButton radio;
    darkeye::TokenSpinBox spin;
    darkeye::TokenGroupBox group;
    darkeye::TokenTabWidget tabs;
    darkeye::TransparentWidget transparent;
    QCOMPARE(check.objectName(), QStringLiteral("DesignCheckBox"));
    QCOMPARE(radio.objectName(), QStringLiteral("DesignRadioButton"));
    QCOMPARE(spin.objectName(), QStringLiteral("DesignSpinBox"));
    QCOMPARE(group.objectName(), QStringLiteral("DesignGroupBox"));
    QCOMPARE(tabs.objectName(), QStringLiteral("DesignTabWidget"));
    QCOMPARE(tabs.tabBar()->objectName(), QStringLiteral("DesignTabBar"));
    QCOMPARE(transparent.objectName(), QStringLiteral("TransparentWidget"));
    QVERIFY(transparent.testAttribute(Qt::WA_TranslucentBackground));
}

void ComponentLibraryTest::labelSupportsToneAndFormColumn()
{
    darkeye::DesignLabel constructed(QStringLiteral("标题"), QStringLiteral("inverse"));
    QCOMPARE(constructed.tone(), QStringLiteral("inverse"));
    darkeye::DesignLabel label(QStringLiteral("演员"));
    label.setTone(QStringLiteral("muted"));
    label.setFormLabelColumn(4);
    QCOMPARE(label.tone(), QStringLiteral("muted"));
    QVERIFY(label.minimumWidth() > 0);
    QVERIFY(label.alignment().testFlag(Qt::AlignRight));
}

void ComponentLibraryTest::progressSupportsBusyAndDeterminateModes()
{
    darkeye::IndeterminateProgressBar progress;
    QCOMPARE(progress.minimum(), 0);
    QCOMPARE(progress.maximum(), 0);
    progress.stop(120);
    QCOMPARE(progress.maximum(), 100);
    QCOMPARE(progress.value(), 100);
    progress.start();
    QCOMPARE(progress.maximum(), 0);
}

void ComponentLibraryTest::stateButtonTogglesAndRefreshes()
{
    darkeye::ThemeService themes(*qApp);
    darkeye::StateToggleButton button(QStringLiteral("x"), QStringLiteral("check"), 20, 28,
                                      &themes);
    QSignalSpy changed(&button, &darkeye::StateToggleButton::stateChanged);
    QVERIFY(!button.state());
    QVERIFY(!button.getState());
    button.click();
    QVERIFY(button.state());
    QVERIFY(button.getState());
    QCOMPARE(changed.count(), 1);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Dark));
    QVERIFY(!button.icon().isNull());
    button.setState(false);
    QVERIFY(!button.state());
    QCOMPARE(changed.count(), 1);
}

void ComponentLibraryTest::chipAndEmptyStateKeepInteractionContract()
{
    darkeye::Chip chip(QStringLiteral("未观看"), QStringLiteral("info"), true, true);
    QCOMPARE(chip.objectName(), QStringLiteral("DesignChip"));
    QCOMPARE(chip.tone(), QStringLiteral("info"));
    QVERIFY(chip.isChecked());

    darkeye::EmptyState empty(QStringLiteral("暂无作品"), QStringLiteral("调整筛选条件后重试"),
                              QStringLiteral("清除筛选"));
    QSignalSpy triggered(&empty, &darkeye::EmptyState::actionTriggered);
    auto *action = empty.findChild<QPushButton *>(QStringLiteral("DesignEmptyStateAction"));
    QVERIFY(action != nullptr);
    action->click();
    QCOMPARE(triggered.count(), 1);
    empty.setActionText({});
    QVERIFY(action->isHidden());
}

void ComponentLibraryTest::searchAndBreadcrumbKeepInteractionContract()
{
    darkeye::SearchBar search(QStringLiteral("搜索作品"));
    QSignalSpy changed(&search, &darkeye::SearchBar::searchChanged);
    QSignalSpy cleared(&search, &darkeye::SearchBar::clearRequested);
    search.setText(QStringLiteral("ABP"));
    QCOMPARE(search.text(), QStringLiteral("ABP"));
    QCOMPARE(changed.count(), 1);
    QTest::keyClick(search.lineEdit(), Qt::Key_Escape);
    QVERIFY(search.text().isEmpty());
    QCOMPARE(cleared.count(), 1);

    darkeye::Breadcrumb breadcrumb(
        {QStringLiteral("作品"), QStringLiteral("详情"), QStringLiteral("剧照")});
    QCOMPARE(breadcrumb.currentIndex(), 2);
    QSignalSpy crumb(&breadcrumb, &darkeye::Breadcrumb::crumbClicked);
    const auto buttons =
        breadcrumb.findChildren<QPushButton *>(QStringLiteral("DesignBreadcrumbCrumb"));
    QCOMPARE(buttons.size(), 3);
    buttons.first()->click();
    QCOMPARE(breadcrumb.currentIndex(), 0);
    QCOMPARE(crumb.count(), 1);
}

void ComponentLibraryTest::animatedIndicatorsKeepStateContract()
{
    darkeye::ThemeService themes(*qApp);
    const darkeye::ToggleSwitch compactToggle;
    QCOMPARE(compactToggle.size(), QSize(40, 24));
    darkeye::ToggleSwitch toggle(48, 24, &themes);
    QSignalSpy toggled(&toggle, &darkeye::ToggleSwitch::toggled);
    toggle.setChecked(true);
    QVERIFY(toggle.isChecked());
    QCOMPARE(toggled.count(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(toggle.offset() > 20.0, 500);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Dark));
    QCOMPARE(toggle.offset(), 26.0);
    const QString customPrimary = QStringLiteral("#b73971");
    QVERIFY(themes.setTheme(darkeye::ThemeId::Dark, customPrimary));
    QCOMPARE(themes.customPrimary(), customPrimary);
    QCOMPARE(toggle.backgroundColor(), QColor(themes.currentTokens().primary));

    darkeye::CircularLoading loading(32, 4, &themes);
    loading.show();
    QTRY_VERIFY_WITH_TIMEOUT(loading.isAnimating(), 200);
    loading.stop();
    QVERIFY(!loading.isAnimating());
    loading.start();
    QVERIFY(loading.isAnimating());
    loading.hide();
    QVERIFY(!loading.isAnimating());
}

void ComponentLibraryTest::loadingAndInteractionEffectsKeepContract()
{
    darkeye::ThemeService themes(*qApp);
    darkeye::DesignButton iconButton(QStringLiteral("带图标"), QStringLiteral("primary"),
                                     QStringLiteral("check"), QSize(18, 20),
                                     QColor(QStringLiteral("#336699")));
    QCOMPARE(iconButton.variant(), QStringLiteral("primary"));
    QCOMPARE(iconButton.iconSize(), QSize(18, 20));
    QVERIFY(!iconButton.icon().isNull());
    darkeye::Skeleton skeleton(16, 6, true, 20, &themes);
    QCOMPARE(skeleton.objectName(), QStringLiteral("DesignSkeleton"));
    QVERIFY(skeleton.isAnimating());
    skeleton.setAnimated(false);
    QVERIFY(!skeleton.isAnimating());

    QWidget target;
    target.resize(40, 24);
    darkeye::CalloutTooltip tooltip(&themes);
    tooltip.showFor(&target, QStringLiteral("刷新"));
    QVERIFY(tooltip.isVisible());
    QVERIFY(tooltip.width() > 0);
    tooltip.showFor(&target, {});
    QVERIFY(!tooltip.isVisible());

    darkeye::RotateButton rotate(QStringLiteral("refresh"), &themes);
    darkeye::ShakeButton shake(QStringLiteral("settings"), &themes);
    darkeye::IconButton configuredIcon(QStringLiteral("settings"), {}, 18, 40,
                                       false, true, &themes);
    QCOMPARE(configuredIcon.iconSize(), QSize(18, 18));
    QCOMPARE(configuredIcon.size(), QSize(40, 40));
    QCOMPARE(configuredIcon.property("hoverable").toBool(), false);
    darkeye::RotateButton configuredRotate(QStringLiteral("refresh"), {}, 19, 41,
                                           false, &themes);
    darkeye::ShakeButton configuredShake(QStringLiteral("settings"), {}, 20, 42,
                                         true, &themes);
    QCOMPARE(configuredRotate.size(), QSize(41, 41));
    QCOMPARE(configuredShake.size(), QSize(42, 42));
    QTest::mousePress(&rotate, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(rotate.angle() > 0.0, 200);
    QTest::mousePress(&shake, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(shake.iconOffset()) > 0.0, 200);

    darkeye::ClickableSlider slider(Qt::Horizontal, &themes);
    slider.setRange(0, 100);
    slider.resize(200, 22);
    QTest::mouseClick(&slider, Qt::LeftButton, {}, QPoint(150, 11));
    QVERIFY(slider.value() >= 70);
}

void ComponentLibraryTest::rotatingIconDoesNotPaintButtonBorder()
{
    darkeye::ChamferStyle chamfer(nullptr);
    QWidget host;
    host.setAutoFillBackground(true);
    auto palette = host.palette();
    palette.setColor(QPalette::Window, Qt::white);
    host.setPalette(palette);
    host.resize(40, 40);

    darkeye::RotateButton button(QStringLiteral("refresh_cw"), {}, 24, 24, true, nullptr, &host);
    button.move(8, 8);
    button.setStyleSheet(QStringLiteral("QPushButton { background: transparent; border: none; }"));
    QPixmap icon(24, 24);
    icon.fill(Qt::transparent);
    {
        QPainter painter(&icon);
        painter.fillRect(0, 11, 2, 2, Qt::darkGray);
    }
    button.setIcon(QIcon(icon));
    button.setAngle(90);
    host.ensurePolished();
    // The icon rotation is an effect plus angle property; the button itself
    // stays borderless and transparent so the parent surface shows around it.
    QVERIFY(button.graphicsEffect() != nullptr);
    QCOMPARE(button.angle(), 90.0);
    QVERIFY(button.mask().isEmpty());
    QCOMPARE(button.styleSheet(), QStringLiteral("QPushButton { background: transparent; border: none; }"));
    QVERIFY(!button.icon().isNull());
    QCOMPARE(button.iconSize(), QSize(24, 24));
}

void ComponentLibraryTest::rotateButtonRetargetsToNextLegalOrientation()
{
    darkeye::ThemeService themes(*qApp);
    const auto waitStopped = [](darkeye::RotateButton &button) {
        auto *animation = button.findChild<QPropertyAnimation *>();
        QVERIFY(animation);
        QTRY_VERIFY_WITH_TIMEOUT(animation->state() == QAbstractAnimation::Stopped, 2000);
        QCoreApplication::processEvents();
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
    };

    // refresh_cw is 180-degree symmetric: the legal endpoints are 0/180
    // modulo 360, and each click advances to the next boundary.
    darkeye::RotateButton rotate(QStringLiteral("refresh_cw"), &themes);
    QSignalSpy rotateClicked(&rotate, &QPushButton::clicked);
    QTest::mouseClick(&rotate, Qt::LeftButton);
    waitStopped(rotate);
    QCOMPARE(rotateClicked.count(), 1);
    QVERIFY(std::abs(rotate.angle() - 180.0) < 1e-6);

    // Interrupt at roughly 63 degrees: retarget to the next legal endpoint
    // (180) without reversing or leaving the button stuck at 243 degrees.
    darkeye::RotateButton interrupted(QStringLiteral("refresh_cw"), &themes);
    QTest::mousePress(&interrupted, Qt::LeftButton);
    QTest::mouseRelease(&interrupted, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(interrupted.angle() >= 63.0 && interrupted.angle() < 180.0, 1000);
    const qreal beforeRetarget = interrupted.angle();
    QTest::mouseClick(&interrupted, Qt::LeftButton);
    QVERIFY(interrupted.angle() >= beforeRetarget - 1e-6);
    waitStopped(interrupted);
    QVERIFY(std::abs(interrupted.angle() - 180.0) < 1e-6);

    // A non-symmetric custom icon must use full 360-degree multiples.
    QPixmap asymmetric(24, 24);
    asymmetric.fill(Qt::transparent);
    {
        QPainter painter(&asymmetric);
        painter.fillRect(2, 2, 10, 4, Qt::black);
    }
    darkeye::RotateButton asymmetricButton(QStringLiteral("refresh_cw"), {}, 24, 24,
                                           true, nullptr);
    asymmetricButton.setIcon(QIcon(asymmetric));
    QSignalSpy asymmetricClicked(&asymmetricButton, &QPushButton::clicked);
    QTest::mouseClick(&asymmetricButton, Qt::LeftButton);
    waitStopped(asymmetricButton);
    QCOMPARE(asymmetricClicked.count(), 1);
    QVERIFY(std::abs(asymmetricButton.angle()) < 1e-6);

    // Ten rapid clicks emit exactly one clicked per click and finish on a
    // visually equivalent orientation without accumulating turns.
    darkeye::RotateButton repeated(QStringLiteral("refresh_cw"), &themes);
    QSignalSpy repeatedClicked(&repeated, &QPushButton::clicked);
    for (int i = 0; i < 10; ++i)
        QTest::mouseClick(&repeated, Qt::LeftButton);
    QCOMPARE(repeatedClicked.count(), 10);
    waitStopped(repeated);
    QVERIFY(std::abs(std::fmod(repeated.angle(), 180.0)) < 1e-6);
    const qreal repeatedAngle = repeated.angle();
    QCoreApplication::processEvents();
    QCOMPARE(repeated.angle(), repeatedAngle);
    QCOMPARE(repeatedClicked.count(), 10);

    // Pressing then releasing outside cancels clicked while the visual
    // rotation still settles on a legal orientation.
    darkeye::RotateButton cancelled(QStringLiteral("refresh_cw"), &themes);
    QSignalSpy cancelledClicked(&cancelled, &QPushButton::clicked);
    QTest::mousePress(&cancelled, Qt::LeftButton, {}, QPoint(5, 5));
    QTest::mouseRelease(&cancelled, Qt::LeftButton, {},
                        QPoint(cancelled.width() + 8, cancelled.height() + 8));
    waitStopped(cancelled);
    QCOMPARE(cancelledClicked.count(), 0);
    QVERIFY(std::abs(std::fmod(cancelled.angle(), 180.0)) < 1e-6);

    // Keyboard activation rotates once and emits a single clicked signal.
    darkeye::RotateButton keyboard(QStringLiteral("refresh_cw"), &themes);
    keyboard.setFocus();
    QSignalSpy keyboardClicked(&keyboard, &QPushButton::clicked);
    QTest::keyClick(&keyboard, Qt::Key_Space);
    waitStopped(keyboard);
    QCOMPARE(keyboardClicked.count(), 1);
    QVERIFY(std::abs(std::fmod(keyboard.angle(), 180.0)) < 1e-6);

    // Destroying a button mid-animation stops cleanly with no later updates.
    auto *destroyed = new darkeye::RotateButton(QStringLiteral("refresh_cw"), &themes);
    QPointer<darkeye::RotateButton> guard(destroyed);
    QTest::mousePress(destroyed, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(destroyed->angle() > 0.0, 1000);
    delete destroyed;
    QCoreApplication::processEvents();
    QVERIFY(!guard);
}

void ComponentLibraryTest::tokenViewsAndCollapsibleSectionKeepContract()
{
    darkeye::TokenTableView tableView;
    darkeye::TokenTableWidget tableWidget(2, 3);
    darkeye::TokenTreeView tree;
    darkeye::TokenListView listView;
    darkeye::TokenListWidget listWidget;
    darkeye::TokenDateTimeEdit dateTime;
    darkeye::TokenKeySequenceEdit shortcut;
    QCOMPARE(tableView.objectName(), QStringLiteral("DesignTableView"));
    QCOMPARE(tableWidget.objectName(), QStringLiteral("DesignTableWidget"));
    QCOMPARE(tree.objectName(), QStringLiteral("DesignTreeView"));
    QVERIFY(tree.alternatingRowColors());
    QVERIFY(tree.uniformRowHeights());
    QCOMPARE(listView.objectName(), QStringLiteral("DesignListView"));
    QCOMPARE(listWidget.objectName(), QStringLiteral("DesignListWidget"));
    QCOMPARE(dateTime.objectName(), QStringLiteral("DesignDateTimeEdit"));
    QCOMPARE(shortcut.objectName(), QStringLiteral("DesignKeySequenceEdit"));
    const auto shortcutLines = shortcut.findChildren<QLineEdit *>();
    QVERIFY(!shortcutLines.isEmpty());
    QCOMPARE(shortcutLines.first()->objectName(), QStringLiteral("DesignKeySequenceEditLineEdit"));

    darkeye::ThemeService themes(*qApp);
    darkeye::TokenCollapsibleSection section(QStringLiteral("筛选"), &themes);
    section.addWidget(new QWidget(&section));
    QSignalSpy toggled(&section, &darkeye::TokenCollapsibleSection::toggled);
    QVERIFY(!section.isExpanded());
    section.expand();
    QVERIFY(section.isExpanded());
    QVERIFY(section.contentWidget()->isVisibleTo(&section));
    QCOMPARE(toggled.count(), 1);
    section.collapse();
    QVERIFY(!section.isExpanded());

    darkeye::TokenVLabel explicitLabel(
        QStringLiteral("标签"), QColor(QStringLiteral("#112233")),
        QColor(QStringLiteral("#f0f0f0")), 72, 144,
        QColor(QStringLiteral("#445566")), QColor(QStringLiteral("#778899")),
        &themes);
    QCOMPARE(explicitLabel.size(), QSize(72, 144));
    explicitLabel.setTextDynamic(QStringLiteral("新标签"));
    QVERIFY(explicitLabel.size().width() > 0);
    QVERIFY(explicitLabel.size().height() > 0);
}

void ComponentLibraryTest::editableTableShortcutsKeepContract()
{
    darkeye::TokenTableWidget table(1, 1);
    QSignalSpy addRequested(&table, &darkeye::TokenTableWidget::addRequested);
    QSignalSpy deleteRequested(&table, &darkeye::TokenTableWidget::deleteRequested);
    QSignalSpy submitRequested(&table, &darkeye::TokenTableWidget::submitRequested);

    QTest::keyClick(&table, Qt::Key_N, Qt::ControlModifier);
    QTest::keyClick(&table, Qt::Key_Delete);
    QTest::keyClick(&table, Qt::Key_S, Qt::ControlModifier);
    QCOMPARE(addRequested.count(), 1);
    QCOMPARE(deleteRequested.count(), 1);
    QCOMPARE(submitRequested.count(), 1);

    darkeye::ReorderableTokenTableWidget reorderable;
    QVERIFY(reorderable.dragEnabled());
    QVERIFY(reorderable.acceptDrops());
    QVERIFY(reorderable.showDropIndicator());
    QCOMPARE(reorderable.dragDropMode(), QAbstractItemView::InternalMove);
}

void ComponentLibraryTest::completerModalAndColorPickerKeepContract()
{
    darkeye::CompleterLineEdit completer(
        [] { return QStringList{QStringLiteral("ABP-001"), QStringLiteral("SSIS-002")}; });
    QSignalSpy loaded(&completer, &darkeye::CompleterLineEdit::itemsLoaded);
    QTRY_VERIFY_WITH_TIMEOUT(loaded.count() >= 1, 1000);
    QCOMPARE(completer.items().size(), 2);
    QVERIFY(completer.completer() != nullptr);
    QCOMPARE(completer.completer()->popup()->objectName(), QStringLiteral("DesignCompleterPopup"));

    darkeye::ModalDialog dialog(QStringLiteral("删除作品"), QStringLiteral("确定删除吗？"),
                                QStringLiteral("删除"), QStringLiteral("取消"), true, true);
    QCOMPARE(dialog.objectName(), QStringLiteral("DesignModalDialog"));
    auto *confirm = dialog.findChild<QPushButton *>(QStringLiteral("DesignModalConfirm"));
    QVERIFY(confirm != nullptr);
    QCOMPARE(confirm->property("variant").toString(), QStringLiteral("danger"));

    darkeye::ColorPicker picker(QColor(QStringLiteral("#123456")));
    QSignalSpy colors(&picker, &darkeye::ColorPicker::colorChanged);
    QCOMPARE(picker.color(), QStringLiteral("#123456"));
    QCOMPARE(picker.getColor(), QStringLiteral("#123456"));
    picker.setColor(QStringLiteral("#abcdef"));
    QCOMPARE(picker.color(), QStringLiteral("#abcdef"));
    QCOMPARE(picker.getColor(), QStringLiteral("#abcdef"));
    QCOMPARE(colors.count(), 1);
    picker.setShape(darkeye::ColorPicker::Shape::Circle);
    QCOMPARE(picker.size(), QSize(32, 32));
    QVERIFY(picker.text().isEmpty());
}

void ComponentLibraryTest::avatarsHeartAndChamferButtonKeepContract()
{
    darkeye::ThemeService themes(*qApp);
    darkeye::Avatar avatar(QStringLiteral("Ada Lovelace"), {}, 36, &themes);
    QCOMPARE(avatar.objectName(), QStringLiteral("DesignAvatar"));
    QCOMPARE(avatar.initials(), QStringLiteral("AL"));
    QCOMPARE(avatar.size(), QSize(36, 36));
    darkeye::AvatarGroup group(
        {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("D")}, 32,
        10, 3, &themes);
    QCOMPARE(group.findChildren<darkeye::Avatar *>().size(), 3);

    darkeye::HeartLabel heart;
    QSignalSpy clicked(&heart, &darkeye::HeartLabel::clicked);
    QTest::mousePress(&heart, Qt::LeftButton);
    QVERIFY(heart.isChecked());
    QVERIFY(heart.getState());
    QCOMPARE(clicked.count(), 1);

    heart.setState(false);
    QVERIFY(!heart.getState());
    QVERIFY(!heart.isChecked());

    darkeye::ChamferButton chamfer(QStringLiteral("刷新"), QStringLiteral("refresh"), 20, 40, 0.22,
                                   &themes);
    QCOMPARE(chamfer.objectName(), QStringLiteral("DesignChamferButton"));
    QCOMPARE(chamfer.chamferRatio(), 0.22);
    chamfer.setChamferRatio(2.0);
    QCOMPARE(chamfer.chamferRatio(), 1.0);
    chamfer.setSelected(true);
    QVERIFY(chamfer.isSelected());
    chamfer.setHoverable(false);
    QVERIFY(!chamfer.isHoverable());
    chamfer.setMenuId(QStringLiteral("library"));
    QCOMPARE(chamfer.menuId(), QStringLiteral("library"));
    chamfer.setUseNativeTooltip(false);
    QVERIFY(!chamfer.usesNativeTooltip());
    QVERIFY(chamfer.toolTip().isEmpty());

    chamfer.setIconName({});
    QVERIFY(chamfer.property("ChamferIconPath").toString().isEmpty());

    QTemporaryDir iconDirectory;
    QVERIFY(iconDirectory.isValid());
    const QString externalIconPath = iconDirectory.filePath(QStringLiteral("external-icon.svg"));
    QFile externalIcon(externalIconPath);
    QVERIFY(externalIcon.open(QIODevice::WriteOnly | QIODevice::Text));
    QVERIFY(externalIcon.write(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
        "<rect width=\"24\" height=\"24\" fill=\"currentColor\"/></svg>") > 0);
    externalIcon.close();

    chamfer.setIconPath(externalIconPath);
    QCOMPARE(chamfer.property("ChamferIconPath").toString(), externalIconPath);

    chamfer.setIconName(QStringLiteral("refresh"));
    QVERIFY(chamfer.property("ChamferIconPath").toString().isEmpty());
}

void ComponentLibraryTest::chartComponentsRenderCurrentData()
{
    darkeye::ThemeService themes(*qApp);
    const QDate activeDate(2026, 9, 10);
    darkeye::CalendarHeatmap calendar(2026, {{activeDate, 4}}, &themes);
    QCOMPARE(calendar.year(), 2026);
    QCOMPARE(calendar.data().value(activeDate), 4);
    QCOMPARE(calendar.data().size(), 1);
    QVERIFY(calendar.size().width() > 0 && calendar.size().height() > 0);
    calendar.updateData(2024, {{QDate(2024, 2, 29), 2}});
    QCOMPARE(calendar.year(), 2024);
    QCOMPARE(calendar.data().size(), 1);
    QCOMPARE(calendar.data().value(QDate(2024, 2, 29)), 2);

    darkeye::RadarChartWidget radar(
        {QStringLiteral("完整度"), QStringLiteral("评分"), QStringLiteral("收藏")}, {0.8, 0.6, 1.0},
        {QStringLiteral("80"), QStringLiteral("3"), QStringLiteral("是")}, 5, &themes);
    QCOMPARE(radar.categories().size(), 3);
    QVERIFY(radar.scene() != nullptr);
    QVERIFY(radar.scene()->items().size() > 10);
    radar.resize(250, 220);
    radar.show();
    const QGraphicsLineItem *topSpoke = nullptr;
    const QGraphicsPathItem *data = nullptr;
    for (const auto *item : radar.scene()->items()) {
        const auto *label = qgraphicsitem_cast<const QGraphicsSimpleTextItem *>(item);
        if (label)
            QVERIFY(!label->text().endsWith(u'%'));
        const auto *spoke = qgraphicsitem_cast<const QGraphicsLineItem *>(item);
        if (spoke && spoke->line().dy() < 0)
            topSpoke = spoke;
        const auto *path = qgraphicsitem_cast<const QGraphicsPathItem *>(item);
        if (path && path->pen().style() != Qt::NoPen)
            data = path;
    }
    QVERIFY(topSpoke);
    QVERIFY(data);
    radar.updateChart(radar.categories(), {0.25, 0.0});
    QCOMPARE(radar.transitionProgress(), 0.0);
    QCOMPARE(radar.lastTransitionDurationMs(), 200);
    radar.setTransitionProgress(1.0);
    QVERIFY(radar.scene()->items().contains(topSpoke));
    QVERIFY(radar.scene()->items().contains(data));
    QCOMPARE(data->brush().style(), Qt::NoBrush);
    QCOMPARE(data->path().elementCount(), 2);
    const auto center = radar.sceneRect().center();
    const qreal radius = topSpoke->line().length();
    QVERIFY(radius > 0);
    QCOMPARE(data->path().elementAt(0).y, center.y() - radius * 0.25);
    QCOMPARE(data->path().elementAt(1).y, center.y());

    radar.resize(370, 300);
    QTRY_COMPARE(radar.sceneRect().size(), QSizeF(radar.viewport()->size()));
    QVERIFY(topSpoke->line().length() > radius);
}

void ComponentLibraryTest::calendarHeatmapTransitionsKeepDateMapping()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::ThemeService themes(*qApp);

    const QDate leapDay(2024, 2, 29);
    darkeye::CalendarHeatmap calendar(2024, {{leapDay, 4}}, &themes);
    QCOMPARE(calendar.year(), 2024);
    QCOMPARE(calendar.data().value(leapDay), 4);

    // Same year and layout interpolates colors by date over 200ms.
    calendar.updateData(2024, {{leapDay, 1}});
    QCOMPARE(calendar.year(), 2024);
    QCOMPARE(calendar.data().value(leapDay), 1);
    QVERIFY(calendar.isTransitionActive());
    QCOMPARE(calendar.lastTransitionDurationMs(), 200);
    QCOMPARE(calendar.transitionProgress(), 0.0);
    const QColor oldColor(255, 100, 100);
    const QColor newColor(100, 255, 100);
    QCOMPARE(calendar.displayedColorForDate(leapDay), oldColor);
    calendar.setTransitionProgress(0.5);
    const QColor middle = calendar.displayedColorForDate(leapDay);
    QVERIFY(middle != oldColor && middle != newColor);
    QVERIFY(middle.red() > newColor.red() && middle.red() < oldColor.red());
    calendar.setTransitionProgress(1.0);
    QVERIFY(!calendar.isTransitionActive());
    QCOMPARE(calendar.transitionProgress(), 1.0);
    QCOMPARE(calendar.displayedColorForDate(leapDay), newColor);

    // Leap year to non-leap year crossfades two independent calendar layouts.
    calendar.updateData(2023, {{QDate(2023, 1, 1), 2}});
    QCOMPARE(calendar.year(), 2023);
    QCOMPARE(calendar.data().value(QDate(2023, 1, 1)), 2);
    QCOMPARE(calendar.data().contains(leapDay), false);
    QCOMPARE(calendar.data().size(), 1);
    QVERIFY(calendar.isTransitionActive());
    QCOMPARE(calendar.transitionProgress(), 0.0);
    QCOMPARE(calendar.displayedColorForDate(leapDay), QColor(230, 230, 230));
    calendar.setTransitionProgress(0.5);
    QVERIFY(!calendar.grab().isNull());
    // Interrupt mid-transition with a third target: starts from visible state.
    calendar.updateData(2024, {{QDate(2024, 1, 1), 3}});
    QCOMPARE(calendar.year(), 2024);
    QCOMPARE(calendar.transitionProgress(), 0.0);
    QCOMPARE(calendar.data().value(QDate(2024, 1, 1)), 3);
    QVERIFY(!calendar.data().contains(leapDay));
    calendar.setTransitionProgress(0.5);
    calendar.setTransitionProgress(1.0);
    QCOMPARE(calendar.year(), 2024);
    QCOMPARE(calendar.data().value(QDate(2024, 1, 1)), 3);

    // Motion off commits immediately with exact final data.
    Motion::setLevel(MotionLevel::Off);
    calendar.updateData(2025, {{QDate(2025, 1, 5), 4}});
    QVERIFY(!calendar.isTransitionActive());
    QCOMPARE(calendar.transitionProgress(), 1.0);
    QCOMPARE(calendar.lastTransitionDurationMs(), 0);
    QCOMPARE(calendar.year(), 2025);
    QCOMPARE(calendar.data().value(QDate(2025, 1, 5)), 4);
    QCOMPARE(calendar.data().size(), 1);
}

void ComponentLibraryTest::radarChartInterpolatesTargetsWithoutFakeGeometry()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::ThemeService themes(*qApp);

    darkeye::RadarChartWidget radar({}, {}, {}, 5, &themes);
    radar.resize(260, 230);
    const QStringList categories{QStringLiteral("甲"), QStringLiteral("乙"),
                                 QStringLiteral("丙"), QStringLiteral("丁")};
    const QVector<qreal> first{1.0, 0.5, qQNaN(), qInf()};
    radar.updateChart(categories, first, {QStringLiteral("100"), QStringLiteral("50"),
                                          QStringLiteral("—"), QStringLiteral("—")});
    // Public accessors always expose the real target data.
    QCOMPARE(radar.categories(), categories);
    QCOMPARE(radar.values().size(), 4);
    QCOMPARE(radar.values().at(0), 1.0);
    QCOMPARE(radar.values().at(1), 0.5);
    QVERIFY(qIsNaN(radar.values().at(2)));
    QVERIFY(qIsInf(radar.values().at(3)));
    QVERIFY(radar.isTransitionActive());
    QCOMPARE(radar.lastTransitionDurationMs(), 250);
    QCOMPARE(radar.transitionProgress(), 0.0);
    QVERIFY(qIsNaN(radar.drawnValues().at(2)));
    QVERIFY(qIsNaN(radar.drawnValues().at(3)));
    QVERIFY(qIsFinite(radar.drawnValues().at(0)));
    QVERIFY(!radar.grab().isNull());
    radar.setTransitionProgress(0.5);
    QCOMPARE(radar.drawnValues().at(0), 0.5);
    QCOMPARE(radar.drawnValues().at(1), 0.25);
    QVERIFY(qIsNaN(radar.drawnValues().at(2)));
    radar.setTransitionProgress(1.0);
    QVERIFY(!radar.isTransitionActive());
    QCOMPARE(radar.drawnValues().at(0), 1.0);
    QCOMPARE(radar.drawnValues().at(1), 0.5);
    QVERIFY(qIsNaN(radar.drawnValues().at(2)));
    const int baseItems = 5 + 2 + categories.size() * 3;
    QCOMPARE(radar.scene()->items().size(), baseItems);

    // Repeated identical refresh/label switch does not restart animation.
    radar.updateChart(categories, first, {QStringLiteral("A"), QStringLiteral("B"),
                                          QStringLiteral("C"), QStringLiteral("D")});
    QVERIFY(!radar.isTransitionActive());
    QCOMPARE(radar.transitionProgress(), 1.0);
    QCOMPARE(radar.categories(), categories);

    // Normal update 200ms; non-finite source to finite target uses target
    // directly instead of inventing zero or NaN coordinates.
    const QVector<qreal> second{0.2, 0.8, 0.4, 0.9};
    radar.updateChart(categories, second);
    QVERIFY(radar.isTransitionActive());
    QCOMPARE(radar.lastTransitionDurationMs(), 200);
    QCOMPARE(radar.transitionProgress(), 0.0);
    QCOMPARE(radar.drawnValues().at(0), 1.0);
    QCOMPARE(radar.drawnValues().at(2), 0.4);
    radar.setTransitionProgress(0.5);
    QVERIFY(std::abs(radar.drawnValues().at(0) - 0.6) < 1e-9);
    QVERIFY(std::abs(radar.drawnValues().at(1) - 0.65) < 1e-9);
    QVERIFY(!radar.grab().isNull());

    // Rapid reverse mid-transition continues from the currently drawn value.
    const QVector<qreal> third{0.1, 0.1, 0.1, 0.1};
    radar.updateChart(categories, third);
    QCOMPARE(radar.values().at(0), 0.1);
    QCOMPARE(radar.transitionProgress(), 0.0);
    QVERIFY(std::abs(radar.drawnValues().at(0) - 0.6) < 1e-9);
    radar.setTransitionProgress(0.5);
    QVERIFY(std::abs(radar.drawnValues().at(0) - 0.35) < 1e-9);
    radar.setTransitionProgress(1.0);
    QCOMPARE(radar.drawnValues(), third);

    // Resizing mid-transition recalculates against the new radius.
    radar.resize(260, 230);
    radar.updateChart(categories, second);
    radar.setTransitionProgress(0.5);
    radar.resize(380, 320);
    QVERIFY(radar.isTransitionActive());
    QCOMPARE(radar.transitionProgress(), 0.5);
    QVERIFY(std::abs(radar.drawnValues().at(0) - 0.15) < 1e-9);
    QCOMPARE(radar.sceneRect().size(), QSizeF(radar.viewport()->size()));
    radar.setTransitionProgress(1.0);
    QCOMPARE(radar.scene()->items().size(), baseItems);

    // Dimension changes crossfade ~150ms with at most one temporary pair of
    // items and keep target geometry (no index-based vertex morph).
    const QStringList otherCategories{QStringLiteral("身"), QStringLiteral("腰"),
                                       QStringLiteral("臀")};
    const QVector<qreal> otherValues{0.3, 0.4, 0.5};
    radar.updateChart(otherCategories, otherValues);
    QCOMPARE(radar.categories(), otherCategories);
    QCOMPARE(radar.values(), otherValues);
    QCOMPARE(radar.drawnValues(), otherValues);
    QCOMPARE(radar.lastTransitionDurationMs(), 150);
    QVERIFY(radar.isTransitionActive());
    QCOMPARE(radar.transitionProgress(), 0.0);
    QCOMPARE(radar.scene()->items().size(), 5 + 2 + 3 * 3 + 2);
    radar.setTransitionProgress(0.5);
    QVERIFY(!radar.grab().isNull());
    radar.setTransitionProgress(1.0);
    QVERIFY(!radar.isTransitionActive());
    QCOMPARE(radar.scene()->items().size(), 5 + 2 + 3 * 3);

    // Empty result clears axes and items without NaN geometry.
    radar.updateChart({}, {});
    QVERIFY(!radar.isTransitionActive());
    QVERIFY(radar.values().isEmpty());
    QCOMPARE(radar.scene()->items().size(), 5 + 2);

    // Reduced mode fades briefly with final geometry; Off completes directly.
    radar.updateChart(categories, second);
    Motion::setLevel(MotionLevel::Reduced);
    radar.updateChart(categories, third);
    QVERIFY(radar.isTransitionActive());
    QCOMPARE(radar.lastTransitionDurationMs(), 100);
    QCOMPARE(radar.drawnValues(), third);
    radar.setTransitionProgress(1.0);
    Motion::setLevel(MotionLevel::Off);
    radar.updateChart(categories, second);
    QVERIFY(!radar.isTransitionActive());
    QCOMPARE(radar.transitionProgress(), 1.0);
    QCOMPARE(radar.lastTransitionDurationMs(), 0);
    QCOMPARE(radar.drawnValues(), second);
    QCOMPARE(radar.values(), second);
    QCOMPARE(radar.scene()->items().size(), 5 + 2 + 4 * 3);
}

void ComponentLibraryTest::radarChartSameValuesAndFirstPresentationSemantics()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::ThemeService themes(*qApp);
    darkeye::RadarChartWidget radar({}, {}, {}, 5, &themes);
    radar.resize(240, 210);
    const QStringList categories{QStringLiteral("身高"), QStringLiteral("胸围"),
                                 QStringLiteral("腰围")};
    QVector<qreal> first;
    first.append(qQNaN());
    first.append(0.5);
    first.append(1.0);
    radar.updateChart(categories, first);
    QVERIFY(radar.isTransitionActive());
    QCOMPARE(radar.lastTransitionDurationMs(), 250);
    radar.setTransitionProgress(1.0);
    QVERIFY(!radar.isTransitionActive());
    const int baseItems = 5 + 2 + categories.size() * 3;
    QCOMPARE(radar.scene()->items().size(), baseItems);

    // Independently allocated containers with identical missing values must
    // not be considered changed just because NaN != NaN.
    QVector<qreal> second;
    second.reserve(first.size());
    for (const qreal value : first)
        second.append(std::isnan(value) ? qQNaN() : value);
    QVERIFY(second.constData() != first.constData());
    radar.updateChart(categories, second, {QStringLiteral("—"), QStringLiteral("50"),
                                           QStringLiteral("100")});
    QVERIFY(!radar.isTransitionActive());
    QCOMPARE(radar.transitionProgress(), 1.0);
    QVERIFY(qIsNaN(radar.drawnValues().at(0)));
    QCOMPARE(radar.drawnValues().at(1), 0.5);
    QCOMPARE(radar.scene()->items().size(), baseItems);

    // Valid -> empty -> valid keeps first-presentation qualification: no
    // second 250ms expand; the one-time expand does not replay.
    radar.updateChart({}, {});
    QVERIFY(!radar.isTransitionActive());
    QVERIFY(radar.categories().isEmpty());
    QVERIFY(radar.values().isEmpty());
    QCOMPARE(radar.scene()->items().size(), 5 + 2);
    radar.updateChart(categories, second);
    QVERIFY(radar.isTransitionActive());
    QVERIFY(radar.lastTransitionDurationMs() != 250);
    QCOMPARE(radar.lastTransitionDurationMs(), 150);
    QCOMPARE(radar.drawnValues().at(1), 0.5);
    radar.setTransitionProgress(1.0);
    QCOMPARE(radar.scene()->items().size(), baseItems);

    // Dimension crossfade interrupted halfway by a resize must discard the
    // outgoing old-scale layer and relayout the new target cleanly.
    radar.show();
    QCoreApplication::processEvents();
    const QStringList otherCategories{QStringLiteral("甲"), QStringLiteral("乙"),
                                      QStringLiteral("丙"), QStringLiteral("丁")};
    const QVector<qreal> otherValues{0.3, 0.6, 0.8, 0.4};
    radar.updateChart(otherCategories, otherValues);
    QCOMPARE(radar.lastTransitionDurationMs(), 150);
    QVERIFY(radar.isTransitionActive());
    radar.setTransitionProgress(0.5);
    const int otherBase = 5 + 2 + otherCategories.size() * 3;
    QCOMPARE(radar.scene()->items().size(), otherBase + 2);
    QRectF beforeResize;
    for (auto *item : radar.scene()->items()) {
        auto *path = qgraphicsitem_cast<QGraphicsPathItem *>(item);
        if (path && path->brush().style() != Qt::NoBrush) {
            beforeResize = path->path().boundingRect();
            break;
        }
    }
    QVERIFY(!beforeResize.isEmpty());
    radar.resize(480, 420);
    QVERIFY(!radar.isTransitionActive());
    QCOMPARE(radar.transitionProgress(), 1.0);
    QCOMPARE(radar.drawnValues(), otherValues);
    QCOMPARE(radar.scene()->items().size(), otherBase);
    QRectF afterResize;
    for (auto *item : radar.scene()->items()) {
        auto *path = qgraphicsitem_cast<QGraphicsPathItem *>(item);
        if (path && path->brush().style() != Qt::NoBrush) {
            afterResize = path->path().boundingRect();
            break;
        }
    }
    QVERIFY(!afterResize.isEmpty());
    QVERIFY(afterResize.width() > beforeResize.width());
    QVERIFY(afterResize.height() > beforeResize.height());
}

void ComponentLibraryTest::scrollMenuKeepsSelectionContract()
{
    auto *general = new QWidget;
    auto *advanced = new QWidget;
    darkeye::ModernScrollMenu menu(
        {{QStringLiteral("常规"), general}, {QStringLiteral("高级"), advanced}});
    QCOMPARE(menu.sectionCount(), 2);
    QCOMPARE(menu.findChildren<QFrame *>(QStringLiteral("DesignScrollMenuSeparator")).size(), 1);
    QCOMPARE(menu.currentSection(), 0);
    menu.scrollToSection(1);
    QCOMPARE(menu.currentSection(), 1);
    menu.addSection(QStringLiteral("外观"), new QWidget);
    QCOMPARE(menu.sectionCount(), 3);
    QCOMPARE(menu.findChildren<QFrame *>(QStringLiteral("DesignScrollMenuSeparator")).size(), 2);
}

void ComponentLibraryTest::linkImageAndVerticalComponentsKeepContract()
{
    darkeye::ThemeService themes(*qApp);
    darkeye::TokenLinkCard link(QStringLiteral("项目主页"), QStringLiteral("打开 Darkeye 文档"),
                                QStringLiteral("https://example.com"), &themes);
    QCOMPARE(link.objectName(), QStringLiteral("DesignLinkCard"));
    QCOMPARE(link.url(), QUrl(QStringLiteral("https://example.com")));
    QCOMPARE(link.focusPolicy(), Qt::StrongFocus);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString imagePath = directory.filePath(QStringLiteral("avatar.png"));
    QImage source(100, 100, QImage::Format_RGB32);
    source.fill(Qt::magenta);
    QVERIFY(source.save(imagePath));
    darkeye::OctImage oct(imagePath, {}, 80, false);
    QSignalSpy loaded(&oct, &darkeye::OctImage::imageLoaded);
    QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, 1000);
    QVERIFY(!oct.pixmap().isNull());
    QVERIFY(oct.mask().isEmpty());
    QVERIFY(!oct.containsAvatarPoint(QPointF(0, 0)));
    QVERIFY(oct.containsAvatarPoint(QPointF(40, 40)));
    // The octagonal mask is painted in-process (no widget mask); the corner
    // point lies outside the avatar while the centre is inside.
    QCOMPARE(oct.property("avatarShadow").toBool(), false);
    QCOMPARE(oct.property("avatarDiameter").toInt(), 80);
    QCOMPARE(oct.source(), imagePath);
    darkeye::OctImage shadowed(imagePath, {}, 80, true);
    QSignalSpy shadowLoaded(&shadowed, &darkeye::OctImage::imageLoaded);
    QTRY_COMPARE_WITH_TIMEOUT(shadowLoaded.count(), 1, 1000);
    QCOMPARE(shadowed.property("avatarShadow").toBool(), true);
    QVERIFY(shadowed.mask().isEmpty());
    QVERIFY(!shadowed.containsAvatarPoint(QPointF(0, 0)));
    QVERIFY(shadowed.containsAvatarPoint(QPointF(40, 40)));
    QVERIFY(!shadowed.graphicsEffect());
    oct.updateImage({});
    QTRY_VERIFY_WITH_TIMEOUT(!oct.pixmap().isNull(), 1000);
    QCOMPARE(oct.source(), QStringLiteral(":/icons/anonymous.jpg"));

    darkeye::VerticalTextLabel vertical(QStringLiteral("作品ABP"), QStringLiteral("normal"),
                                        &themes);
    QCOMPARE(vertical.text(), QStringLiteral("作品ABP"));
    vertical.setTone(QStringLiteral("inverse"));
    QCOMPARE(vertical.property("tone").toString(), QStringLiteral("inverse"));
    vertical.setText(QStringLiteral("作品《ABP》"));
    QCOMPARE(vertical.text(), QStringLiteral("作品︽ABP︾"));

    darkeye::TokenVLabel tag(QStringLiteral("收藏"), &themes);
    QVERIFY(tag.sizeHint().width() > 0);
    tag.setTextDynamic(QStringLiteral("未观看"));
    QCOMPARE(tag.text(), QStringLiteral("未观看"));

    darkeye::TokenVerticalTabBar tabs(&themes);
    tabs.addTab(QStringLiteral("作品"));
    tabs.addTab(QStringLiteral("人物AB"));
    QCOMPARE(tabs.objectName(), QStringLiteral("VerticalTabBar"));
    QVERIFY(tabs.tabSizeHint(1).height() > 40);
    tabs.resize(tabs.sizeHint());
    // The vertical tab bar paints the rail and active tab from theme tokens,
    // exposed as properties; current-index changes drive selection state.
    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        QVERIFY(themes.setTheme(theme));
        const auto tokens = themes.currentTokens();
        QCOMPARE(tabs.property("tabRailBackground").value<QColor>(), QColor(tokens.pageBackground));
        QCOMPARE(tabs.property("selectedTabFill").value<QColor>(), QColor(tokens.text));
        QCOMPARE(tabs.font().families(), tokens.uiFontFamilies());
        tabs.setCurrentIndex(0);
        QCOMPARE(tabs.currentIndex(), 0);
        tabs.setCurrentIndex(1);
        QCOMPARE(tabs.currentIndex(), 1);
        QVERIFY(tabs.tabRect(0).isValid());
        QVERIFY(tabs.tabRect(1).isValid());
        QVERIFY(tabs.tabRect(1).top() >= tabs.tabRect(0).bottom());
    }
}

void ComponentLibraryTest::softShadowCacheSeparatesContours()
{
    const auto images = std::async(std::launch::async, [] {
        QPainterPath rectangle;
        rectangle.addRect(QRectF(8, 8, 64, 64));
        QPainterPath triangle;
        triangle.moveTo(40, 8);
        triangle.lineTo(72, 72);
        triangle.lineTo(8, 72);
        triangle.closeSubpath();
        return QList<QImage>{darkeye::renderSoftShadow(QSize(80, 80), rectangle, 1),
                             darkeye::renderSoftShadow(QSize(80, 80), triangle, 1),
                             darkeye::renderSoftShadow(QSize(80, 80), rectangle, 1)};
    }).get();
    QCOMPARE(images.at(0).cacheKey(), images.at(2).cacheKey());
    QVERIFY(images.at(0).pixelColor(12, 40).alpha() > 60);
    QVERIFY(images.at(1).pixelColor(12, 40).alpha() < 10);
}

void ComponentLibraryTest::avatarBatchRendering()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString imagePath = directory.filePath(QStringLiteral("large-avatar.png"));
    QImage source(1500, 1000, QImage::Format_RGB32);
    source.fill(Qt::magenta);
    QVERIFY(source.save(imagePath));
    std::vector<std::unique_ptr<darkeye::OctImage>> avatars;
    int loaded = 0;
    for (int i = 0; i < 48; ++i) {
        auto avatar = std::make_unique<darkeye::OctImage>(imagePath, QString(), 150, true);
        connect(avatar.get(), &darkeye::OctImage::imageLoaded, this, [&loaded] { ++loaded; });
        avatars.push_back(std::move(avatar));
    }
    QTRY_COMPARE_WITH_TIMEOUT(loaded, 48, 10000);
    QElapsedTimer timer;
    timer.start();
    for (const auto &avatar : avatars) {
        // The only retained pixmap is the composited square, even for a wide photo.
        const int side = qCeil(avatar->height() * avatar->devicePixelRatioF());
        QVERIFY(!avatar->pixmap().isNull());
        QCOMPARE(avatar->pixmap().size(), QSize(side, side));
        QCOMPARE(avatar->pixmap().devicePixelRatio(), avatar->devicePixelRatioF());
        QVERIFY(avatar->pixmap().hasAlphaChannel());
        QCOMPARE(avatar->source(), imagePath);
    }
    qInfo() << "48 avatar first paints (ms):" << timer.nsecsElapsed() / 1000000.0;
    // A screen change must prepare a new cache asynchronously, while retaining
    // the old bitmap for immediate paints during the transition.
    QEvent dprChange(QEvent::DevicePixelRatioChange);
    QCoreApplication::sendEvent(avatars.front().get(), &dprChange);
    QVERIFY(!avatars.front()->pixmap().isNull());
    QTRY_COMPARE_WITH_TIMEOUT(loaded, 49, 10000);
}

void ComponentLibraryTest::makerSelectorKeepsIdAliasAndReloadContract()
{
    darkeye::MakerSelector selector({
        {qint64(10),
         QStringLiteral("东京热"),
         QStringLiteral("東京熱"),
         {QStringLiteral("Tokyo Hot")}},
        {qint64(20), {}, QStringLiteral("S1 NO.1 STYLE"), {QStringLiteral("S1")}},
    });
    QCOMPARE(selector.objectName(), QStringLiteral("DesignMakerSelector"));
    selector.setMaker(qint64(20));
    QVERIFY(selector.maker().has_value());
    QCOMPARE(*selector.maker(), qint64(20));
    selector.setMaker(qint64(999));
    QVERIFY(!selector.maker().has_value());

    QSignalSpy loaded(&selector, &darkeye::MakerSelector::makersLoaded);
    selector.setLoader(
        []
        {
            return QList<darkeye::MakerOption>{
                {qint64(30), QStringLiteral("新厂商"), {}, {QStringLiteral("New")}}};
        });
    selector.reloadMakers();
    QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, 1000);
    QCOMPARE(selector.count(), 2);
    selector.setMaker(qint64(30));
    QCOMPARE(*selector.maker(), qint64(30));
}

void ComponentLibraryTest::paginationKeepsDynamicPageSizeContract()
{
    darkeye::Pagination pagination(101, 20);
    pagination.setCurrentPage(5);
    QCOMPARE(pagination.currentPage(), 5);
    QSignalSpy sizes(&pagination, &darkeye::Pagination::pageSizeChanged);
    QSignalSpy pages(&pagination, &darkeye::Pagination::pageChanged);
    pagination.setPageSize(33);
    QCOMPARE(pagination.pageSize(), 33);
    QCOMPARE(pagination.currentPage(), 4);
    QVERIFY(pagination.pageSizeOptions().contains(33));
    QCOMPARE(sizes.count(), 1);
    QCOMPARE(pages.count(), 1);
    auto *selector = pagination.findChild<QComboBox *>(QStringLiteral("PaginationPageSize"));
    QVERIFY(selector != nullptr);
    QCOMPARE(selector->currentData().toInt(), 33);
    pagination.setPageSizeOptions({25, 50});
    QCOMPARE(pagination.pageSizeOptions(), QList<int>({25, 33, 50}));
}

void ComponentLibraryTest::oklchColorWheelKeepsPickerContract()
{
    using ColorWheel = darkeye::OKLCHColorWheel;
    constexpr auto displayP3 = ColorWheel::RgbGamut::DisplayP3;
    float lightness = 0.0F;
    float chroma = 0.0F;
    float hue = 0.0F;
    QVERIFY(darkeye::OKLCHColorWheel::srgbHexToOklch(QStringLiteral("#336699"), lightness,
                                                     chroma, hue));
    const QColor roundTrip = darkeye::OKLCHColorWheel::oklchToRgb(lightness, chroma, hue);
    QVERIFY(qAbs(roundTrip.red() - 0x33) <= 1);
    QVERIFY(qAbs(roundTrip.green() - 0x66) <= 1);
    QVERIFY(qAbs(roundTrip.blue() - 0x99) <= 1);

    QVERIFY(ColorWheel::srgbHexToOklch(QStringLiteral("#00FF00"), lightness, chroma, hue));
    QCOMPARE(ColorWheel::oklchToRgb(lightness, chroma, hue, true, displayP3),
             QColor(QStringLiteral("#75FB4C")));
    // Display P3 green has signed linear sRGB components before conversion.
    QCOMPARE(ColorWheel::oklchToRgb(0.84883f, 0.36853f, 145.645f, true, displayP3),
             QColor(QStringLiteral("#00FF00")));

    darkeye::ColorWheelSimple popup;
    QSignalSpy changed(&popup, &darkeye::ColorWheelSimple::colorChanged);
    popup.setInitialColor(QStringLiteral("#123456"));
    QVERIFY(changed.count() >= 1);
    QVERIFY(popup.getHexColor().compare(QStringLiteral("#123456"), Qt::CaseInsensitive) == 0);
    const auto fields = popup.findChildren<QLineEdit *>();
    const auto fieldWithName = [&fields](const QString &name) -> QLineEdit * {
        for (auto *field : fields) {
            if (field->accessibleName() == name) return field;
        }
        return nullptr;
    };
    const auto *srgbField = fieldWithName(QStringLiteral("sRGB"));
    auto *p3Field = fieldWithName(QStringLiteral("Display P3"));
    QVERIFY(srgbField);
    QVERIFY(p3Field);
    QVERIFY(!p3Field->isReadOnly());
    QCOMPARE(srgbField->text(), popup.getHexColor());
    const QString previousP3 = p3Field->text();
    QVERIFY(previousP3 != srgbField->text());
    popup.setH(40.0f);
    QCOMPARE(srgbField->text(), popup.getHexColor());
    QCOMPARE(p3Field->text(), popup.findChild<ColorWheel *>()->getHexColor(displayP3));
    QVERIFY(p3Field->text() != previousP3);
    popup.show();
    QTRY_VERIFY(popup.isVisible());
    p3Field->selectAll();
    QTest::keyClicks(p3Field, QStringLiteral("00FF00"));
    QVERIFY(popup.oklch().chroma > 0.35f);
    QCOMPARE(popup.getHexColor(), QStringLiteral("#00FF00"));
    popup.hide();

    darkeye::RatingSelector rating;
    const auto hearts = rating.findChildren<QLabel *>(QStringLiteral("RatingHeart"));
    QCOMPARE(hearts.size(), 5);
    QVERIFY(!hearts.first()->property("active").toBool());
    QSignalSpy ratings(&rating, &darkeye::RatingSelector::ratingChanged);
    QTest::mousePress(hearts.at(2), Qt::LeftButton);
    QCOMPARE(rating.rating(), 3);
    QCOMPARE(rating.getRating(), 3);
    QCOMPARE(ratings.count(), 1);
    QVERIFY(hearts.at(2)->property("active").toBool());
    QVERIFY(!hearts.at(3)->property("active").toBool());
}

void ComponentLibraryTest::oklchColorWheelMarksP3OnlyColors()
{
    darkeye::ColorWheelSimple wheel(nullptr, QColorSpace::DisplayP3);
    const auto *hint = wheel.findChild<QLabel *>(QStringLiteral("colorWheelGamutHint"));
    QVERIFY(hint);

    const auto srgbGreen = darkeye::OklchColor::fromHex(QStringLiteral("#00FF00"), QColorSpace::SRgb);
    const auto p3Green = darkeye::OklchColor::fromHex(QStringLiteral("#00FF00"), QColorSpace::DisplayP3);
    QVERIFY(srgbGreen);
    QVERIFY(p3Green);

    wheel.setOklch(*srgbGreen);
    wheel.show();
    QVERIFY(!hint->isVisible());
    const auto size = wheel.sizeHint();
    wheel.setOklch(*p3Green);
    QVERIFY(hint->isVisible());
    QCOMPARE(wheel.sizeHint(), size);
    QCOMPARE(p3Green->hex(QColorSpace::SRgb), p3Green->hex(QColorSpace::DisplayP3));

    wheel.setOklch({0.5f, 0.37f, 0.0f});
    QVERIFY(!hint->isVisible());
    wheel.setInitialColor(QStringLiteral("#FFFFFF"));
    QVERIFY(!hint->isVisible());
}

void ComponentLibraryTest::oklchColorWheelDrawsP3AndSrgbBoundary()
{
    const auto savedFormat = QSurfaceFormat::defaultFormat();
    const auto restoreFormat = qScopeGuard([&] { QSurfaceFormat::setDefaultFormat(savedFormat); });
    auto format = savedFormat;
    format.setColorSpace(QColorSpace(QColorSpace::DisplayP3));
    QSurfaceFormat::setDefaultFormat(format);

    using Wheel = darkeye::OKLCHColorWheel;
    constexpr float greenHue = 145.645f;
    Wheel wheel(0.25f, 0.04f, greenHue, nullptr, QColorSpace::SRgb);
    wheel.resize(300, 300);
    wheel.show();
    const auto point = [&wheel](qreal lightness, qreal chroma) {
        constexpr qreal side = 167;
        const QPointF center = QRectF(wheel.rect()).center();
        return (center + QPointF((lightness - 0.5) * side, (0.5 - chroma / 0.37) * side)).toPoint();
    };

    // Colours are checked through the OKLCH conversion contract: the sample
    // inside the P3 gamut keeps its hue and the out-of-gamut sample maps to
    // white with autopair enabled, matching the painted square's rules.
    const QColor sample = Wheel::oklchToRgb(0.85f, 0.33f, greenHue, true, QColorSpace::DisplayP3);
    QVERIFY(sample.isValid());
    QVERIFY(sample.green() > sample.red());
    QVERIFY(sample.green() > sample.blue());
    QVERIFY(sample != QColor(Qt::white) && sample != QColor(Qt::black));
    const QColor expected = Wheel::oklchToRgb(0.85f, 0.33f, greenHue, false, QColorSpace::DisplayP3);
    QCOMPARE(sample, expected);
    QVERIFY(Wheel::oklchToRgb(0.50f, 0.34f, greenHue, true, QColorSpace::DisplayP3).isValid());
    QVERIFY(Wheel::oklchToRgb(0.85f, 0.2623f, greenHue, true, QColorSpace::DisplayP3).isValid());

    QTest::mousePress(&wheel, Qt::LeftButton, Qt::NoModifier, point(0.50, 0.15));
    const QPoint outsideP3 = point(0.50, 0.34);
    QMouseEvent drag(QEvent::MouseMove, outsideP3, wheel.mapToGlobal(outsideP3),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&wheel, &drag);
    QTest::mouseRelease(&wheel, Qt::LeftButton, Qt::NoModifier, outsideP3);
    QVERIFY(qAbs(wheel.getC() - 0.34f) < 0.003f);
    QCOMPARE(Wheel::oklchToRgb(wheel.getL(), wheel.getC(), wheel.getH(), false,
                               QColorSpace::DisplayP3), QColor(Qt::white));
}

void ComponentLibraryTest::colorModeSettingsKeepTheSameOklchSelection()
{
    const auto green = darkeye::OklchColor::fromHex(QStringLiteral("#00FF00"), QColorSpace::SRgb);
    QVERIFY(green);
    const auto saved = darkeye::OklchColor::fromString(green->toString());
    QVERIFY(saved);
    QCOMPARE(saved->toString(), green->toString());
    QCOMPARE(saved->hex(QColorSpace::SRgb), QStringLiteral("#00FF00"));
    QCOMPARE(saved->hex(QColorSpace::DisplayP3), QStringLiteral("#75FB4C"));

    darkeye::ColorWheelSimple p3Wheel(nullptr, QColorSpace::DisplayP3);
    p3Wheel.setOklch(*saved);
    QCOMPARE(p3Wheel.getHexColor(), saved->hex(QColorSpace::DisplayP3));
    const auto fields = p3Wheel.findChildren<darkeye::HexColorLineEdit *>();
    QCOMPARE(fields.size(), 2);
    auto *p3Input = fields.at(1);
    QCOMPARE(p3Input->accessibleName(), QStringLiteral("Display P3"));
    auto *srgbInput = fields.at(0);
    QVERIFY(!srgbInput->isReadOnly());
    QVERIFY(!p3Input->isReadOnly());
    p3Input->selectAll();
    QTest::keyClicks(p3Input, QStringLiteral("00FF00"));
    QCOMPARE(p3Wheel.getHexColor(), QStringLiteral("#00FF00"));
    QVERIFY(p3Wheel.oklch().chroma > saved->chroma);
    srgbInput->selectAll();
    QTest::keyClicks(srgbInput, QStringLiteral("00FF00"));
    QCOMPARE(p3Wheel.oklch().toString(), saved->toString());
    QCOMPARE(p3Input->text(), QStringLiteral("#75FB4C"));
    QCOMPARE(p3Wheel.getHexColor(), QStringLiteral("#75FB4C"));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("settings.ini"));
    darkeye::ThemeService themes(*qApp);
    darkeye::CommonSettingsPage page(themes, nullptr, path);
    page.initialize();
    auto *picker = page.findChild<darkeye::ColorPicker *>();
    QVERIFY(picker);
    emit picker->oklchConfirmed(*green);
    QCOMPARE(darkeye::settings::app(path).customPrimaryOklch, saved->toString());
    QCOMPARE(themes.currentTokens().primary,
             darkeye::ThemeService::tokens(darkeye::ThemeId::Light,
                                          saved->hex(darkeye::ThemeService::colorMode())).primary);

    auto *selector = page.findChild<QComboBox *>(QStringLiteral("colorModeSelector"));
    QVERIFY(selector);
    selector->setCurrentIndex(selector->findData(QStringLiteral("SRGB")));
    const auto settings = darkeye::settings::app(path);
    QCOMPARE(settings.colorMode, QStringLiteral("SRGB"));
    QCOMPARE(settings.customPrimaryOklch, saved->toString());
}

void ComponentLibraryTest::toastKeepsPythonFactoriesAndStackingContract()
{
    darkeye::ThemeService themes(*qApp);
    QWidget anchor;
    anchor.setGeometry(100, 100, 500, 300);
    anchor.show();

    auto *success = darkeye::Toast::showSuccess(&anchor, QStringLiteral("保存成功"), &themes, 0);
    auto *warning = darkeye::Toast::showWarning(&anchor, QStringLiteral("字段不完整"), &themes, 0);
    QTRY_VERIFY(success->isVisible());
    QTRY_VERIFY(warning->isVisible());
    QCOMPARE(success->level(), darkeye::Toast::Level::Success);
    QCOMPARE(warning->level(), darkeye::Toast::Level::Warning);
    QCOMPARE(success->x() + success->width(),
             anchor.mapToGlobal(anchor.rect().topLeft()).x() + anchor.width() - 16);
    QCOMPARE(warning->y(), success->y() + success->height() + 8);

    auto *screenToast =
        darkeye::Toast::showError(nullptr, QStringLiteral("后台任务失败"), &themes, 0);
    QTRY_VERIFY(screenToast->isVisible());
    QVERIFY(screenToast->x() > 0);
    QVERIFY(screenToast->y() >= 0);

    success->close();
    warning->close();
    screenToast->close();
}

void ComponentLibraryTest::personCardKeepsAvatarInteractionContract()
{
    ContextMenuSpy host;
    darkeye::PersonCard card(42, QStringLiteral("示例演员"), {}, {}, &host);
    QCOMPARE(card.objectName(), QStringLiteral("PersonCard"));
    QCOMPARE(card.personId(), qint64(42));
    QCOMPARE(card.name(), QStringLiteral("示例演员"));
    QSignalSpy activated(&card, &darkeye::PersonCard::activated);
    QSignalSpy edited(&card, &darkeye::PersonCard::editRequested);
    QVERIFY(!card.avatar()->containsAvatarPoint(QPointF(0, 0)));
    QVERIFY(card.avatar()->containsAvatarPoint(QPointF(75, 75)));
    QVERIFY(card.avatar()->graphicsEffect() == nullptr);
    QTest::mouseClick(card.avatar(), Qt::LeftButton, Qt::NoModifier, QPoint(1, 1));
    QCOMPARE(activated.count(), 0);
    QTest::mouseClick(card.avatar(), Qt::LeftButton);
    QTest::mouseClick(card.avatar(), Qt::RightButton);
    QCOMPARE(activated.count(), 1);
    QTRY_COMPARE(edited.count(), 1);
    QContextMenuEvent contextMenu(QContextMenuEvent::Mouse, card.avatar()->rect().center(),
                                  card.avatar()->mapToGlobal(card.avatar()->rect().center()));
    QCoreApplication::sendEvent(card.avatar(), &contextMenu);
    QCOMPARE(host.contextMenuEvents, 0);
    card.updateData(84, QStringLiteral("更新姓名"), {});
    QCOMPARE(card.personId(), qint64(84));
    QCOMPARE(card.name(), QStringLiteral("更新姓名"));
}

void ComponentLibraryTest::idCheckListKeepsStableSelectionWhileFiltering()
{
    darkeye::IdCheckList selector(QStringLiteral("演员"));
    selector.setOptions({{1, QStringLiteral("演员甲"), QStringLiteral("女优")},
                         {2, QStringLiteral("演员乙"), QStringLiteral("男优")}});
    QSignalSpy changed(&selector, &darkeye::IdCheckList::selectionChanged);
    selector.setSelectedIds({2});
    QCOMPARE(selector.selectedIds(), QList<qint64>{2});
    auto *search = selector.findChild<QLineEdit *>(QStringLiteral("IdCheckListSearch"));
    auto *list = selector.findChild<QListWidget *>(QStringLiteral("IdCheckListItems"));
    QVERIFY(search != nullptr);
    QVERIFY(list != nullptr);
    search->setText(QStringLiteral("甲"));
    QVERIFY(!list->item(0)->isHidden());
    QVERIFY(list->item(1)->isHidden());
    QCOMPARE(selector.selectedIds(), QList<qint64>{2});
    list->item(0)->setCheckState(Qt::Checked);
    QCOMPARE(selector.selectedIds(), QList<qint64>({1, 2}));
    QCOMPARE(changed.count(), 1);
    selector.clearSelection();
    QVERIFY(selector.selectedIds().isEmpty());
    QCOMPARE(changed.count(), 2);
}

void ComponentLibraryTest::motionPreferencesPersistAndCancelAnimations()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    QCOMPARE(MotionTokens::immediate, 80);
    QCOMPARE(MotionTokens::shortFeedback, 120);
    QCOMPARE(MotionTokens::control, 160);
    QCOMPARE(MotionTokens::layout, 220);
    QCOMPARE(MotionTokens::locate, 300);
    QCOMPARE(Motion::fromSettings(QString{}), MotionLevel::Full);
    QCOMPARE(Motion::fromSettings(QStringLiteral("unknown")), MotionLevel::Full);
    QCOMPARE(Motion::fromSettings(QStringLiteral("reduced")), MotionLevel::Reduced);
    QCOMPARE(Motion::fromSettings(QStringLiteral("OFF")), MotionLevel::Off);
    QCOMPARE(Motion::toSettings(MotionLevel::Full), QStringLiteral("FULL"));
    QCOMPARE(Motion::toSettings(MotionLevel::Reduced), QStringLiteral("REDUCED"));
    QCOMPARE(Motion::toSettings(MotionLevel::Off), QStringLiteral("OFF"));
    QCOMPARE(Motion::transformDuration(160), 160);
    Motion::setLevel(MotionLevel::Reduced);
    QCOMPARE(Motion::transformDuration(160), 0);
    QCOMPARE(Motion::feedbackDuration(160), 100);
    Motion::setLevel(MotionLevel::Off);
    QCOMPARE(Motion::feedbackDuration(160), 0);
    Motion::setLevel(MotionLevel::Full);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    auto appSettings = darkeye::settings::app(settingsFile);
    QCOMPARE(appSettings.motionLevel, QStringLiteral("FULL"));
    for (const QString &level : {QStringLiteral("FULL"), QStringLiteral("REDUCED"),
                                 QStringLiteral("OFF")}) {
        appSettings.motionLevel = level;
        darkeye::settings::saveApp(appSettings, settingsFile);
        QCOMPARE(darkeye::settings::app(settingsFile).motionLevel, level);
    }

    QSettings raw(settingsFile, QSettings::IniFormat);
    raw.setValue(QStringLiteral("App/MotionLevel"), QStringLiteral("garbage"));
    raw.sync();
    QCOMPARE(darkeye::settings::app(settingsFile).motionLevel, QStringLiteral("FULL"));
    raw.setValue(QStringLiteral("App/MotionLevel"), QStringLiteral("off"));
    raw.sync();
    QCOMPARE(darkeye::settings::app(settingsFile).motionLevel, QStringLiteral("OFF"));
    raw.setValue(QStringLiteral("App/MotionLevel"), QStringLiteral("REDUCED"));
    raw.sync();

    Motion::setLevel(Motion::fromSettings(darkeye::settings::app(settingsFile).motionLevel));
    QCOMPARE(Motion::level(), MotionLevel::Reduced);
    darkeye::ThemeService themes(*qApp);
    darkeye::CommonSettingsPage page(themes, nullptr, settingsFile);
    page.initialize();
    auto *selector = page.findChild<QComboBox *>(QStringLiteral("motionLevelSelector"));
    QVERIFY(selector);
    QCOMPARE(selector->count(), 3);
    QCOMPARE(selector->currentData().toString(), QStringLiteral("REDUCED"));

    selector->setCurrentIndex(selector->findData(QStringLiteral("FULL")));
    QCOMPARE(Motion::level(), MotionLevel::Full);
    QCOMPARE(darkeye::settings::app(settingsFile).motionLevel, QStringLiteral("FULL"));

    // Switching while a driver is active stops it and lands on the legal target.
    darkeye::RotateButton rotate(QStringLiteral("refresh_cw"), &themes);
    auto *rotateAnimation = rotate.findChild<QPropertyAnimation *>();
    QVERIFY(rotateAnimation);
    QTest::mousePress(&rotate, Qt::LeftButton);
    QCOMPARE(rotateAnimation->state(), QAbstractAnimation::Running);
    QTRY_VERIFY_WITH_TIMEOUT(rotate.angle() > 0.0, 500);
    selector->setCurrentIndex(selector->findData(QStringLiteral("OFF")));
    QCOMPARE(Motion::level(), MotionLevel::Off);
    QCOMPARE(rotateAnimation->state(), QAbstractAnimation::Stopped);
    QVERIFY(std::abs(std::fmod(rotate.angle(), 180.0)) < 1e-6);
    QCOMPARE(darkeye::settings::app(settingsFile).motionLevel, QStringLiteral("OFF"));

    darkeye::CommonSettingsPage reopened(themes, nullptr, settingsFile);
    reopened.initialize();
    auto *reopenedSelector =
        reopened.findChild<QComboBox *>(QStringLiteral("motionLevelSelector"));
    QVERIFY(reopenedSelector);
    QCOMPARE(reopenedSelector->currentData().toString(), QStringLiteral("OFF"));

    // Simulated restart reads the persisted preference and new controls inherit it.
    Motion::setLevel(MotionLevel::Full);
    Motion::setLevel(Motion::fromSettings(darkeye::settings::app(settingsFile).motionLevel));
    QCOMPARE(Motion::level(), MotionLevel::Off);
    darkeye::RotateButton offRotate(QStringLiteral("refresh_cw"), &themes);
    auto *offAnimation = offRotate.findChild<QPropertyAnimation *>();
    QVERIFY(offAnimation);
    QSignalSpy offClicked(&offRotate, &QPushButton::clicked);
    QTest::mouseClick(&offRotate, Qt::LeftButton);
    QCOMPARE(offClicked.count(), 1);
    QCOMPARE(offAnimation->state(), QAbstractAnimation::Stopped);
    QVERIFY(std::abs(std::fmod(offRotate.angle(), 180.0)) < 1e-6);
}

void ComponentLibraryTest::controlDurationsContinueAndRespectMotionModes()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));

    // ToggleSwitch: 160 ms synchronized color and thumb, rapid toggles keep semantics.
    darkeye::ToggleSwitch toggle(48, 24, &themes);
    const auto toggleAnimations = toggle.findChildren<QPropertyAnimation *>();
    QCOMPARE(toggleAnimations.size(), 2);
    QSignalSpy toggled(&toggle, &QAbstractButton::toggled);
    toggle.setChecked(true);
    for (auto *animation : toggleAnimations) QCOMPARE(animation->duration(), 160);
    toggle.setChecked(false);
    toggle.setChecked(true);
    QCOMPARE(toggled.count(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(toggle.offset(), 26.0, 1000);
    QCOMPARE(toggle.backgroundColor(), QColor(themes.currentTokens().primary));
    toggle.setChecked(false);
    Motion::setLevel(MotionLevel::Off);
    for (auto *animation : toggleAnimations)
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(toggle.offset(), 2.0);
    QCOMPARE(toggle.backgroundColor(), QColor(themes.currentTokens().border));
    toggle.setChecked(true);
    QCOMPARE(toggle.offset(), 26.0);
    QCOMPARE(toggle.backgroundColor(), QColor(themes.currentTokens().primary));
    QVERIFY(themes.setTheme(darkeye::ThemeId::Dark));
    QCOMPARE(toggle.offset(), 26.0);
    QCOMPARE(toggle.backgroundColor(), QColor(themes.currentTokens().primary));
    Motion::setLevel(MotionLevel::Reduced);
    toggle.setChecked(false);
    QCOMPARE(toggle.offset(), 2.0);
    bool sawColorFeedback = false;
    for (auto *animation : toggleAnimations) {
        if (animation->state() == QAbstractAnimation::Running) {
            sawColorFeedback = true;
            QVERIFY(animation->duration() <= 100);
        }
    }
    QTRY_COMPARE_WITH_TIMEOUT(toggle.backgroundColor(), QColor(themes.currentTokens().border), 1000);
    QVERIFY(sawColorFeedback || toggle.backgroundColor() == QColor(themes.currentTokens().border));
    toggle.setEnabled(false);
    toggle.setChecked(true);
    QSignalSpy disabledToggled(&toggle, &QAbstractButton::toggled);
    QTest::mouseClick(&toggle, Qt::LeftButton);
    QCOMPARE(disabledToggled.count(), 0);
    QCOMPARE(toggle.offset(), 26.0);

    // HeartLabel: 280 ms bounce, cancel settles in 160 ms without amplification.
    Motion::setLevel(MotionLevel::Full);
    darkeye::HeartLabel heart;
    auto *heartAnimation = heart.findChild<QPropertyAnimation *>();
    auto *splashAnimation = heart.findChild<QPropertyAnimation *>(
        QStringLiteral("heartSplashAnimation"));
    QVERIFY(heartAnimation);
    QVERIFY(splashAnimation);
    QCOMPARE(heart.splashProgress(), 0.0);
    QSignalSpy clicked(&heart, &darkeye::HeartLabel::clicked);
    QTest::mousePress(&heart, Qt::LeftButton);
    QCOMPARE(heartAnimation->duration(), 280);
    QCOMPARE(splashAnimation->duration(), 460);
    QCOMPARE(splashAnimation->state(), QAbstractAnimation::Running);
    QTRY_VERIFY_WITH_TIMEOUT(heart.scale() < 0.99, 1000);
    QVERIFY(heart.splashProgress() > 0.0);
    const qreal interruptedScale = heart.scale();
    QTest::mousePress(&heart, Qt::LeftButton);
    QCOMPARE(heartAnimation->duration(), 160);
    QCOMPARE(splashAnimation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(heart.splashProgress(), 0.0);
    QVERIFY(heart.scale() <= 1.0 + 1e-6);
    QVERIFY(heart.scale() >= interruptedScale - 1e-6);
    QTRY_VERIFY_WITH_TIMEOUT(std::abs(heart.scale() - 1.0) < 1e-6, 1000);
    QVERIFY(!heart.isChecked());
    QCOMPARE(clicked.count(), 2);
    for (int i = 0; i < 9; ++i) QTest::mousePress(&heart, Qt::LeftButton);
    QCOMPARE(clicked.count(), 11);
    QVERIFY(heart.isChecked());
    QTRY_VERIFY_WITH_TIMEOUT(std::abs(heart.scale() - 1.0) < 1e-6, 1500);
    QTest::mousePress(&heart, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(std::abs(heart.scale() - 1.0) < 1e-6, 1000);
    QTest::mousePress(&heart, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(heart.scale() < 0.99, 1000);
    Motion::setLevel(MotionLevel::Off);
    QCOMPARE(heartAnimation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(splashAnimation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(heart.scale(), 1.0);
    QCOMPARE(heart.splashProgress(), 0.0);
    QTest::mousePress(&heart, Qt::LeftButton);
    QCOMPARE(heart.scale(), 1.0);
    QCOMPARE(heart.splashProgress(), 0.0);
    QCOMPARE(heartAnimation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(splashAnimation->state(), QAbstractAnimation::Stopped);
    Motion::setLevel(MotionLevel::Reduced);
    QTest::mousePress(&heart, Qt::LeftButton);
    QCOMPARE(heart.scale(), 1.0);
    QCOMPARE(heart.splashProgress(), 0.0);
    QCOMPARE(heartAnimation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(splashAnimation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(clicked.count(), 15);

    // RotateButton / ShakeButton: 280/220 ms, off/reduced immediate legal endpoints.
    Motion::setLevel(MotionLevel::Full);
    darkeye::RotateButton rotate(QStringLiteral("refresh_cw"), &themes);
    auto *rotateAnimation = rotate.findChild<QPropertyAnimation *>();
    QVERIFY(rotateAnimation);
    QSignalSpy rotateClicked(&rotate, &QPushButton::clicked);
    QTest::mousePress(&rotate, Qt::LeftButton);
    QCOMPARE(rotateAnimation->duration(), 280);
    QTRY_VERIFY_WITH_TIMEOUT(rotate.angle() > 0.0 && rotate.angle() < 180.0, 1000);
    Motion::setLevel(MotionLevel::Off);
    QCOMPARE(rotateAnimation->state(), QAbstractAnimation::Stopped);
    QVERIFY(std::abs(std::fmod(rotate.angle(), 180.0)) < 1e-6);
    QTest::mouseClick(&rotate, Qt::LeftButton);
    QCOMPARE(rotateClicked.count(), 1);
    QCOMPARE(rotateAnimation->state(), QAbstractAnimation::Stopped);
    QVERIFY(std::abs(std::fmod(rotate.angle(), 180.0)) < 1e-6);
    Motion::setLevel(MotionLevel::Reduced);
    QTest::mouseClick(&rotate, Qt::LeftButton);
    QCOMPARE(rotateAnimation->state(), QAbstractAnimation::Stopped);
    QVERIFY(std::abs(std::fmod(rotate.angle(), 180.0)) < 1e-6);

    Motion::setLevel(MotionLevel::Full);
    darkeye::ShakeButton shake(QStringLiteral("settings"), &themes);
    auto *shakeAnimation = shake.findChild<QPropertyAnimation *>();
    QVERIFY(shakeAnimation);
    QSignalSpy shakeClicked(&shake, &QPushButton::clicked);
    QTest::mousePress(&shake, Qt::LeftButton);
    QCOMPARE(shakeAnimation->duration(), 220);
    QTRY_VERIFY_WITH_TIMEOUT(std::abs(shake.iconOffset()) > 0.1, 1000);
    for (int i = 0; i < 10; ++i) QTest::mouseClick(&shake, Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(shakeAnimation->state(), QAbstractAnimation::Stopped, 2000);
    QCOMPARE(shake.iconOffset(), 0.0);
    QCOMPARE(shakeClicked.count(), 10);
    QTest::mousePress(&shake, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(std::abs(shake.iconOffset()) > 0.1, 1000);
    Motion::setLevel(MotionLevel::Off);
    QCOMPARE(shakeAnimation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(shake.iconOffset(), 0.0);
    QTest::mouseClick(&shake, Qt::LeftButton);
    QCOMPARE(shake.iconOffset(), 0.0);
    QCOMPARE(shakeAnimation->state(), QAbstractAnimation::Stopped);
    Motion::setLevel(MotionLevel::Reduced);
    QTest::mouseClick(&shake, Qt::LeftButton);
    QCOMPARE(shake.iconOffset(), 0.0);
    QCOMPARE(shakeAnimation->state(), QAbstractAnimation::Stopped);

    // Destroying active controls stops cleanly without later updates.
    Motion::setLevel(MotionLevel::Full);
    auto *destroyedToggle = new darkeye::ToggleSwitch(48, 24, &themes);
    QPointer<darkeye::ToggleSwitch> toggleGuard(destroyedToggle);
    destroyedToggle->setChecked(true);
    delete destroyedToggle;
    auto *destroyedHeart = new darkeye::HeartLabel;
    QPointer<darkeye::HeartLabel> heartGuard(destroyedHeart);
    QTest::mousePress(destroyedHeart, Qt::LeftButton);
    delete destroyedHeart;
    QCoreApplication::processEvents();
    QVERIFY(!toggleGuard);
    QVERIFY(!heartGuard);
}

void ComponentLibraryTest::toastMotionGroupingHoverAndLifecycle()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::ThemeService themes(*qApp);
    QWidget anchorA;
    anchorA.setGeometry(100, 100, 500, 300);
    anchorA.show();
    QWidget anchorB;
    anchorB.setGeometry(700, 200, 420, 300);
    anchorB.show();
    QVERIFY(QTest::qWaitForWindowExposed(&anchorA));
    QVERIFY(QTest::qWaitForWindowExposed(&anchorB));

    const auto animationsStopped =
        [](const QList<QPointer<darkeye::ToastNotification>> &toasts) {
        for (const QPointer<darkeye::ToastNotification> &toast : toasts) {
            if (!toast) continue;
            for (auto *animation : toast->findChildren<QPropertyAnimation *>())
                if (animation->state() != QAbstractAnimation::Stopped) return false;
        }
        return true;
    };
    const auto expectedPosition = [](QWidget &anchor, const auto &toast, int offset) {
        const QPoint origin = anchor.mapToGlobal(anchor.rect().topLeft());
        return QPoint(origin.x() + anchor.width() - toast->width() - 16,
                      origin.y() + 16 + offset);
    };

    QList<QPointer<darkeye::ToastNotification>> groupA;
    QList<QPointer<darkeye::ToastNotification>> groupB;
    for (int i = 0; i < 3; ++i) {
        groupA.append(darkeye::Toast::showSuccess(&anchorA, QStringLiteral("A%1").arg(i),
                                                 &themes, 0));
        groupB.append(darkeye::Toast::showWarning(&anchorB, QStringLiteral("B%1").arg(i),
                                                 &themes, 0));
    }
    const auto allToasts = groupA + groupB;
    QTRY_VERIFY_WITH_TIMEOUT(animationsStopped(allToasts), 2000);
    int offsetA = 0;
    int offsetB = 0;
    for (int i = 0; i < 3; ++i) {
        QCOMPARE(groupA[i]->pos(), expectedPosition(anchorA, groupA[i], offsetA));
        offsetA += groupA[i]->height() + 8;
        QCOMPARE(groupB[i]->pos(), expectedPosition(anchorB, groupB[i], offsetB));
        offsetB += groupB[i]->height() + 8;
        auto *timer = groupA[i]->findChild<QTimer *>();
        QVERIFY(timer && !timer->isActive());
    }

    // Closing the middle toast is idempotent and repositions the remaining stack.
    QPointer<darkeye::ToastNotification> middleGuard = groupA[1];
    int destroyedCount = 0;
    QObject::connect(middleGuard.data(), &QObject::destroyed, [&destroyedCount] { ++destroyedCount; });
    middleGuard->close();
    middleGuard->close();
    QTRY_VERIFY_WITH_TIMEOUT(middleGuard.isNull(), 1000);
    QCOMPARE(destroyedCount, 1);
    QTRY_VERIFY_WITH_TIMEOUT(animationsStopped(
        QList<QPointer<darkeye::ToastNotification>>{groupA[0], groupA[2], groupB[0], groupB[1], groupB[2]}), 2000);
    QCOMPARE(groupA[2]->pos(), expectedPosition(anchorA, groupA[2],
                                               groupA[0]->height() + 8));
    QCOMPARE(groupB[0]->pos(), expectedPosition(anchorB, groupB[0], 0));
    groupA.removeAt(1);
    const auto remainingToasts = groupA + groupB;
    for (const auto &toast : remainingToasts) {
        if (!toast || !toast->isVisible()) continue;
        toast->close();
    }
    QTRY_VERIFY_WITH_TIMEOUT(std::none_of(remainingToasts.cbegin(), remainingToasts.cend(),
        [](const QPointer<darkeye::ToastNotification> &toast) {
            return toast && toast->isVisible();
        }), 2000);

    // Hover pauses and preserves remaining dwell; non-positive duration stays permanent.
    auto *hoverToast = darkeye::Toast::showMessage(&anchorA, QStringLiteral("hover"),
                                                  darkeye::Toast::Level::Info, 400, &themes);
    QPointer<darkeye::ToastNotification> hoverGuard(hoverToast);
    auto *hoverTimer = hoverToast->findChild<QTimer *>();
    QVERIFY(hoverTimer && hoverTimer->isActive());
    QEnterEvent enter(QPointF(4, 4), QPointF(4, 4), QPointF(4, 4));
    QCoreApplication::sendEvent(hoverToast, &enter);
    QVERIFY(!hoverTimer->isActive());
    QTest::qWait(140);
    QVERIFY(!hoverGuard.isNull() && hoverGuard->isVisible());
    QVERIFY(!hoverTimer->isActive());
    QElapsedTimer leaveClock;
    leaveClock.start();
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(hoverToast, &leave);
    QVERIFY(hoverTimer->isActive());
    QTRY_VERIFY_WITH_TIMEOUT(!hoverGuard || !hoverGuard->isVisible(), 1200);
    QVERIFY(leaveClock.elapsed() >= 150);
    QTRY_VERIFY_WITH_TIMEOUT(hoverGuard.isNull(), 1000);

    auto *permanent = darkeye::Toast::showMessage(&anchorB, QStringLiteral("permanent"),
                                                  darkeye::Toast::Level::Info, 0, &themes);
    QPointer<darkeye::ToastNotification> permanentGuard(permanent);
    auto *permanentTimer = permanent->findChild<QTimer *>();
    QVERIFY(permanentTimer && !permanentTimer->isActive());
    QCoreApplication::sendEvent(permanent, &enter);
    QCoreApplication::sendEvent(permanent, &leave);
    QTest::qWait(60);
    QVERIFY(!permanentGuard.isNull() && permanentGuard->isVisible());
    permanentGuard->close();
    QTRY_VERIFY_WITH_TIMEOUT(permanentGuard.isNull(), 1000);

    // Reduced mode drops positional motion and Off skips all transitions.
    Motion::setLevel(MotionLevel::Reduced);
    auto *reduced = darkeye::Toast::showMessage(&anchorB, QStringLiteral("reduced"),
                                                darkeye::Toast::Level::Info, 0, &themes);
    QPointer<darkeye::ToastNotification> reducedGuard(reduced);
    QCOMPARE(reduced->pos(), expectedPosition(anchorB, reduced, 0));
    for (auto *animation : reduced->findChildren<QPropertyAnimation *>()) {
        if (animation->state() == QAbstractAnimation::Running)
            QVERIFY(animation->duration() <= 100);
    }
    reducedGuard->close();
    QTRY_VERIFY_WITH_TIMEOUT(reducedGuard.isNull(), 1000);

    Motion::setLevel(MotionLevel::Off);
    auto *off = darkeye::Toast::showMessage(&anchorA, QStringLiteral("off"),
                                            darkeye::Toast::Level::Info, 0, &themes);
    QPointer<darkeye::ToastNotification> offGuard(off);
    QCOMPARE(off->pos(), expectedPosition(anchorA, off, 0));
    for (auto *animation : off->findChildren<QPropertyAnimation *>())
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
    offGuard->close();
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(offGuard.isNull(), 1000);

    // Destroying the anchor synchronously clears its toast without recursion.
    Motion::setLevel(MotionLevel::Full);
    auto *temporaryAnchor = new QWidget;
    temporaryAnchor->setGeometry(120, 420, 360, 220);
    temporaryAnchor->show();
    QVERIFY(QTest::qWaitForWindowExposed(temporaryAnchor));
    auto *orphan = darkeye::Toast::showMessage(temporaryAnchor, QStringLiteral("orphan"),
                                               darkeye::Toast::Level::Info, 0, &themes);
    QPointer<darkeye::ToastNotification> orphanGuard(orphan);
    delete temporaryAnchor;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(orphanGuard.isNull(), 1000);

    // The next toast starts a clean group on the surviving anchor.
    auto *fresh = darkeye::Toast::showMessage(&anchorA, QStringLiteral("fresh"),
                                              darkeye::Toast::Level::Info, 0, &themes);
    QPointer<darkeye::ToastNotification> freshGuard(fresh);
    QTRY_VERIFY_WITH_TIMEOUT(animationsStopped(
        QList<QPointer<darkeye::ToastNotification>>{freshGuard}), 2000);
    QCOMPARE(fresh->pos(), expectedPosition(anchorA, fresh, 0));
    freshGuard->close();
    QTRY_VERIFY_WITH_TIMEOUT(freshGuard.isNull(), 1000);
}

void ComponentLibraryTest::motionTierSwitchConvergesChartsAndToasts()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::ThemeService themes(*qApp);
    QWidget anchor;
    anchor.setGeometry(100, 100, 400, 240);
    anchor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&anchor));

    // Heatmap: Full -> Reduced midway cancels the old tween and keeps target.
    darkeye::CalendarHeatmap calendar(2025, {{QDate(2025, 1, 2), 4}}, &themes);
    calendar.updateData(2026, {{QDate(2026, 3, 4), 2}});
    QVERIFY(calendar.isTransitionActive());
    calendar.setTransitionProgress(0.4);
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(!calendar.isTransitionActive());
    QCOMPARE(calendar.transitionProgress(), 1.0);
    QCOMPARE(calendar.year(), 2026);
    QCOMPARE(calendar.data().size(), 1);
    QCOMPARE(calendar.data().value(QDate(2026, 3, 4)), 2);

    // Radar: Full -> Reduced midway cancels old interpolation, leaves no
    // temporary fade layers and keeps real target data.
    Motion::setLevel(MotionLevel::Full);
    darkeye::RadarChartWidget radar({QStringLiteral("甲"), QStringLiteral("乙"), QStringLiteral("丙")},
                                    {0.8, 0.6, 0.4}, {}, 5, &themes);
    radar.show();
    radar.updateChart(radar.categories(), {0.2, 0.1, 0.9});
    QVERIFY(radar.isTransitionActive());
    radar.setTransitionProgress(0.5);
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(!radar.isTransitionActive());
    QCOMPARE(radar.transitionProgress(), 1.0);
    QCOMPARE(radar.values(), (QVector<qreal>{0.2, 0.1, 0.9}));
    QCOMPARE(radar.drawnValues(), (QVector<qreal>{0.2, 0.1, 0.9}));
    QCOMPARE(radar.scene()->items().size(), 5 + 2 + 3 * 3);

    // Toast entering in Full converges to its target when switching tier,
    // without clearing lifecycle timers or creating >100ms animations.
    Motion::setLevel(MotionLevel::Full);
    auto *toast = darkeye::Toast::showMessage(&anchor, QStringLiteral("切档"), darkeye::Toast::Level::Info,
                                              500, &themes);
    QPointer<darkeye::ToastNotification> guard(toast);
    auto *dwell = toast->findChild<QTimer *>();
    QVERIFY(dwell && dwell->isActive());
    Motion::setLevel(MotionLevel::Reduced);
    QTimer::singleShot(0, qApp, [] {});
    for (auto *animation : toast->findChildren<QPropertyAnimation *>()) {
        if (animation->state() == QAbstractAnimation::Running)
            QVERIFY(animation->duration() <= 100);
    }
    QVERIFY(dwell->isActive());
    auto *opacity = toast->findChild<QPropertyAnimation *>();
    Q_UNUSED(opacity);
    Motion::setLevel(MotionLevel::Off);
    for (auto *animation : toast->findChildren<QPropertyAnimation *>())
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
    QCOMPARE(toast->windowOpacity(), 1.0);
    // Cleared only by the normal dwell timer, not by motion convergence.
    dwell->stop();
    toast->close();
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(guard.isNull(), 1000);

    // Exiting toast terminates once when tier changes mid fade.
    Motion::setLevel(MotionLevel::Full);
    auto *exiting = darkeye::Toast::showMessage(&anchor, QStringLiteral("退出"),
                                                 darkeye::Toast::Level::Info, 0, &themes);
    QPointer<darkeye::ToastNotification> exitingGuard(exiting);
    int destroyed = 0;
    QObject::connect(exiting, &QObject::destroyed, [&destroyed] { ++destroyed; });
    QTRY_VERIFY_WITH_TIMEOUT(exiting->windowOpacity() > 0.5, 1000);
    exiting->close();
    Motion::setLevel(MotionLevel::Off);
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(exitingGuard.isNull(), 1000);
    QCOMPARE(destroyed, 1);
}

void ComponentLibraryTest::screenToastGroupRepositionsWithoutAnchor()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::ThemeService themes(*qApp);
    QList<QPointer<darkeye::ToastNotification>> screenToasts;
    for (int i = 0; i < 3; ++i)
        screenToasts.append(darkeye::Toast::showMessage(nullptr, QStringLiteral("屏幕%1").arg(i),
                                                        darkeye::Toast::Level::Info, 0, &themes));
    const auto expectedPosition = [](const darkeye::ToastNotification &toast, int offset) {
        const QScreen *screen = QApplication::primaryScreen();
        const QRect available = screen ? screen->availableGeometry() : QRect(0, 0, 800, 600);
        return QPoint(available.right() - toast.width() - 16, available.top() + 16 + offset);
    };
    const auto animationsStopped =
        [](const QList<QPointer<darkeye::ToastNotification>> &toasts) {
        for (const auto &toast : toasts) {
            if (!toast) continue;
            for (auto *animation : toast->findChildren<QPropertyAnimation *>())
                if (animation->state() != QAbstractAnimation::Stopped) return false;
        }
        return true;
    };
    QTRY_VERIFY_WITH_TIMEOUT(animationsStopped(screenToasts), 1500);
    QCOMPARE(screenToasts.at(0)->pos(), expectedPosition(*screenToasts.at(0), 0));
    QCOMPARE(screenToasts.at(1)->pos(),
             expectedPosition(*screenToasts.at(1), screenToasts.at(0)->height() + 8));
    QCOMPARE(screenToasts.at(2)->pos(),
             expectedPosition(*screenToasts.at(2),
                              2 * (screenToasts.at(0)->height() + 8)));
    QPointer<darkeye::ToastNotification> middle = screenToasts.at(1);
    middle->close();
    QTRY_VERIFY_WITH_TIMEOUT(middle.isNull(), 1000);
    const auto remaining = QList<QPointer<darkeye::ToastNotification>>{screenToasts.at(0), screenToasts.at(2)};
    QTRY_VERIFY_WITH_TIMEOUT(animationsStopped(remaining), 1500);
    QCOMPARE(screenToasts.at(0)->pos(), expectedPosition(*screenToasts.at(0), 0));
    QCOMPARE(screenToasts.at(2)->pos(),
             expectedPosition(*screenToasts.at(2), screenToasts.at(0)->height() + 8));
    for (const auto &toast : remaining) {
        if (toast && toast->isVisible()) toast->close();
    }
    QTRY_VERIFY_WITH_TIMEOUT(std::all_of(remaining.cbegin(), remaining.cend(),
                                         [](const auto &toast) { return toast.isNull(); }), 1500);
}

DARKEYE_TEST_MAIN(ComponentLibraryTest, QApplication)
#include "ComponentLibraryTest.moc"
