#include "CaptureCoordinator.h"
#include "McpTagController.h"
#include "McpTagMergeDialog.h"
#include "PageRegistry.h"
#include "mcp/LocalMcpClient.h"
#include "services/capture/ActressSyncService.h"
#include "services/capture/CrawlerPersistenceService.h"
#include "../support/TestWindowFocus.h"
#include "../support/TemporaryDatabases.h"

#include "ui/components/ActressWorkTimeline.h"
#include "ui/components/AsyncImageLabel.h"
#include "ui/components/ImageDropWidget.h"
#include "ui/components/WorkCard.h"
#include "ui/components/WorkspaceSearch.h"
#include "ui/components/WorkMaintenanceActions.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "ui/components/DvdShelfView.h"
#include "app/Resources.h"
#include <QListWidget>
#include <QCheckBox>
#include <QMessageBox>
#include <QTabBar>
#include <QTextBrowser>
#include <QTreeView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "settings/Paths.h"
#include "settings/Settings.h"
#include "utils/Documentation.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "motion/Motion.h"
#include "darkeye_ui/base/LazyWidget.h"
#include "darkeye_ui/components/AnimatedIndicators.h"
#include "darkeye_ui/components/ColorPicker.h"
#include "darkeye_ui/components/OctImage.h"
#include "database/SchemaManager.h"
#include "database/SqliteConnection.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/PrivateRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/WorkRepository.h"
#include "dvd_scene/DvdSceneWidget.h"
#include "MainWindow.h"
#include "WorkspaceContext.h"
#include "http/LocalApiServer.h"
#include "ui/pages/HomePage.h"
#include "ui/components/ShopSceneWidget.h"
#include "ui/pages/PersonDetailPage.h"
#include "ui/pages/PersonEditorPage.h"
#include "ui/pages/ForceDirectPage.h"
#include "graph_view/ForceViewRhiWidget.h"
#include "ui/pages/PersonPage.h"
#include "ui/pages/PersonalDataPanels.h"
#include <QScrollArea>
#include <QScrollBar>
#include <QScopeGuard>
#include <QSplitter>
#include "ui/pages/StatisticsChartPage.h"
#include "ui/pages/ActressBirthplacePage.h"
#include "ui/pages/SettingsPage.h"
#include "ui/pages/ShelfPage.h"
#include "ui/pages/WorkPage.h"
#include "ui/components/WorkFilter.h"
#include "ui/components/IdCheckList.h"
#include "ui/components/WorkTagSelector.h"
#include "ui/components/PersonTransferSelector.h"
#include "ui/components/ModelSearchBar.h"
#include "ui/pages/MakerManagementWidget.h"
#include "ui/dialogs/ReferenceRedirectDialog.h"
#include "ui/pages/LabelManagementWidget.h"
#include "darkeye_ui/components/LinkCard.h"
#include "ui/components/PathManagement.h"
#include "ui/pages/TagManagementWidget.h"
#include "darkeye_ui/components/TokenViews.h"
#include "ui/pages/WorkBatchStateWidget.h"
#include "ui/pages/AddWorkTabPage3.h"
#include "crawler/CrawlerScheduler.h"
#include "ui/pages/SummaryQueryWidget.h"
#include "ui/pages/DataQualityWidget.h"
#include "ui/components/WorkCompletenessIndicators.h"
#include "ui/pages/PersonalRecordManagementWidget.h"

#include <QApplication>
#include <QBuffer>
#include <QHttpServer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QAction>
#include <QComboBox>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QActionGroup>
#include <QFileSystemModel>
#include <QDialog>
#include <QDesktopServices>
#include <QDir>
#include <QEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QLayout>
#include <QLineEdit>
#include <QLabel>
#include <QHeaderView>
#include <QProgressBar>
#include <QToolButton>
#include <QMenu>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPainter>
#include <QPointer>
#include <QKeySequenceEdit>
#include <QKeyEvent>
#include <QPushButton>
#include <QRadioButton>
#include <QImage>
#include <QImageReader>
#include <QInputDialog>
#include <QVector3D>
#include <QRegularExpression>
#include <QResource>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QSqlQuery>
#include <QSqlTableModel>
#include "services/media/WorkCoverStorage.h"
#include <QSqlError>
#include <QStackedWidget>
#include <QStyleOptionButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTranslator>
#include <QWheelEvent>
#include <QtTest/qtestwheel.h>
#include <QInputMethodEvent>
#include <QWindow>
#include <QtTest>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

#ifdef Q_OS_MACOS
void postMacShortcut(QWidget &window, unsigned short keyCode, const char *characters,
                     Qt::KeyboardModifiers modifiers);
#endif

namespace
{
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
        for (const QString &candidate : prelude.split(QLatin1Char(','))) {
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

bool saveEmptyWorkspace(const darkeye::settings::Paths &paths)
{
    darkeye::myads::WorkspaceWidget workspace;
    return workspace.saveLayout(QDir(paths.dataDirectory()).filePath(QStringLiteral("workspace-v2.json")));
}

QPushButton *findSettingsButton(QObject *root, const QString &text)
{
    if (!root)
        return nullptr;
    for (auto *button : root->findChildren<QPushButton *>())
        if (button->text() == text && button->objectName() == QStringLiteral("DesignButton"))
            return button;
    return nullptr;
}

QComboBox *findThemeSelector(QObject *root)
{
    for (auto *combo : root->findChildren<QComboBox *>())
        if (combo->accessibleName() == QStringLiteral("主题"))
            return combo;
    return nullptr;
}

template <typename T>
T *findWorkControl(QObject *root, const QString &controlId)
{
    if (root == nullptr) return nullptr;
    for (T *child : root->findChildren<T *>())
        if (child->property("workControlId").toString() == controlId)
            return child;
    return nullptr;
}

std::shared_ptr<darkeye::LocalMcpToolResult> callMcpTool(
    const QString &endpointFile, const QString &tool, const QJsonObject &arguments,
    int timeoutMs = 8000)
{
    auto result = std::make_shared<darkeye::LocalMcpToolResult>();
    auto done = std::make_shared<std::atomic_bool>(false);
    std::thread worker([endpointFile, tool, arguments, result, done, timeoutMs] {
        darkeye::LocalMcpClient client(endpointFile);
        *result = client.callTool(tool, arguments, timeoutMs);
        done->store(true);
    });
    QElapsedTimer timer;
    timer.start();
    while (!done->load() && timer.elapsed() < timeoutMs + 2000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QTest::qWait(5);
    }
    if (done->load())
        worker.join();
    else
        worker.detach();
    return result;
}
}

class MainWindowSmokeTest final : public QObject
{
    Q_OBJECT

private slots:
    void referenceManagementMatchesPython_data();
    void referenceManagementMatchesPython();
    void referenceRedirectSearchSelectsExistingIds();
    void makerManagementAddsAndSavesDraftRows();
    void makerManagementSearchMatchesPythonBehavior();
    void histogramShowsPercentileLines();
    void histogramThresholdLinesFollowWeightedData();
    void histogramThresholdLinesHandleDuplicatesAndNaN();
    void homeAdaptsRandomRowsToHeight();
    void workDetailNavigationResetsFiltersOnlyWhenExcluded_data();
    void workDetailNavigationResetsFiltersOnlyWhenExcluded();
    void wikiLinksOpenWorksAndPeople();
    void exposesAllPrimaryNavigationPages();
    void titleTracksExternalServiceConnections();
    void navigationBarOpensPages();
    void navigationBarMotionSyncAndPersistence();
    void navigationBarSettingsRememberVisibility();
    void settingsDialogClosesWithoutTitleBar();
    void interfaceLanguageIsPackagedAndSaved();
    void workFilterUsesSavedStartupOptions();
    void workFilterUsesOriginalCoverDimensions();
    void settingsThemeSwitchPreservesCustomPrimary();
    void workspaceSearchShortcutsOpenBothModes();
    void settingsCommandsOpenExistingOperations();
    void commandLocksAllActressAvatars();
    void batchCoverUpscaleSavesOldestEligibleWork();
    void restoresBrowsingWorkspacePreset();
    void savesLoadsAndDeletesNamedWorkspaces();
    void fallsBackWhenWorkspaceRestoreFails_data();
    void fallsBackWhenWorkspaceRestoreFails();
    void sidebarButtonsAndVisibilitySettings();
    void sidebarShortcutsAndAutoCollapseSetting();
#ifdef Q_OS_MACOS
    void nativeCommandShortcuts();
#endif
    void singleKeyClosesActiveTabOutsideTextInput();
    void paneTabShortcutsCanBeCustomized();
    void paneShortcutsFollowLayoutOrder();
    void vimNavigationShortcutsRespectTextInput();
    void previousActiveTabShortcutFollowsActivationHistory();
    void browseScrollShortcutsMoveActivePage();
    void dvdCoverRoutesWheelAndRightDragToScene();
    void restoredTabsDeferInitialization();
    void workspaceRecoversWithoutWindowClose();
    void workspaceSearchAndSessionLifecycle();
    void actressDetailOpenModes();
    void manualActressCaptureReturnsToSourceEditor();
    void actressListScrollsOverAvatar();
    void localRelationshipGraphFollowsActiveContent();
    void localRelationshipGraphFollowsBirthplaceSelection();
    void dynamicRelationshipGraphSettingsPersist();
    void timelineFollowsActressAndFilteredWorks();
    void openingPagesLeavesFocusUnset();
    void statisticsPagesOpenIndependentlyAndScroll();
    void managementWorkFormScrollsInShortWindow();
    void editsCoverSourcesAndDownloadsOriginalCover();
    void savesAndPreviewsProcessedWorkCover();
    void backgroundChangesRefreshOpenPages();
    void registryChecksRoutesBeforeCreatingEditors();
    void workspaceChangesRefreshAllShelvesAndGraph();
    void openWorkEditorKeepsMergedAssociations();
    void mcpTagMergeRefreshesTagManagementAndPreservesDrafts();
    void mcpTagMergeDialogRequiresExplicitConfirmation();
    void mcpTagMergeAsyncDialogPendingCancelDisconnectAndDowngrade();
    void tagManagementWorkspaceRestoresDockedPanels();
    void tagManagementSwitchesBetweenEditingAndBatchColor();
    void summarySearchKeyboardNavigation_data();
    void summarySearchKeyboardNavigation();
    void summarySearchModesAndSorting();
    void dataQualityScansActiveDatabase();
    void dataQualityFieldMetadataDrivesHintsAndRoutes();
    void captureOpenedUrl(const QUrl &url) { m_openedUrl = url; }

private:
    QUrl m_openedUrl;
};

void MainWindowSmokeTest::referenceRedirectSearchSelectsExistingIds()
{
    const QList<darkeye::ReferenceRecord> records{
        {darkeye::ReferenceKind::Maker, 101, {}, QStringLiteral("First Studio"), {}, {}, {}},
        {darkeye::ReferenceKind::Maker, 202, {}, QStringLiteral("Second Studio"), {}, {}, {}},
    };
    darkeye::ReferenceRedirectDialog dialog(QStringLiteral("片商"), records, 101, nullptr);
    const auto pickers = dialog.findChildren<QComboBox *>();
    QCOMPARE(pickers.size(), 2);
    auto *source = pickers.at(0);
    auto *target = pickers.at(1);
    QVERIFY(source->isEditable() && target->isEditable());
    QCOMPARE(dialog.sourceId(), 101);
    QCOMPARE(dialog.targetId(), 0);

    QPushButton *confirm = nullptr;
    for (auto *button : dialog.findChildren<QPushButton *>())
        if (button->text() == QStringLiteral("确定")) confirm = button;
    QVERIFY(confirm != nullptr);
    QVERIFY(!confirm->isEnabled());

    dialog.show();
    target->setFocus();
    QTest::keyClicks(target->lineEdit(), QStringLiteral("COND"));
    auto *popup = target->completer()->popup();
    QTRY_VERIFY(popup->isVisible());
    const auto match = popup->model()->index(0, 0);
    QCOMPARE(match.data().toString(), QStringLiteral("Second Studio (#202)"));
    QTest::mouseClick(popup->viewport(), Qt::LeftButton, Qt::NoModifier,
                      popup->visualRect(match).center());
    QCOMPARE(dialog.targetId(), 202);
    QVERIFY(confirm->isEnabled());

    source->setFocus();
    source->lineEdit()->selectAll();
    QTest::keyClicks(source->lineEdit(), QStringLiteral("202"));
    QCOMPARE(dialog.sourceId(), 0);
    QVERIFY(!confirm->isEnabled());
    auto *sourcePopup = source->completer()->popup();
    QTRY_VERIFY(sourcePopup->isVisible());
    QTest::keyClick(sourcePopup, Qt::Key_Down);
    QTest::keyClick(sourcePopup, Qt::Key_Return);
    QCOMPARE(dialog.sourceId(), 202);
    QVERIFY(!confirm->isEnabled());
    QVERIFY(dialog.isVisible());
}

void MainWindowSmokeTest::referenceManagementMatchesPython_data()
{
    QTest::addColumn<bool>("series");
    QTest::newRow("label") << false;
    QTest::newRow("series") << true;
}

void MainWindowSmokeTest::referenceManagementMatchesPython()
{
    QFETCH(bool, series);
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    const auto kind = series ? darkeye::ReferenceKind::Series : darkeye::ReferenceKind::Label;
    QSqlQuery clear(connection.database());
    QVERIFY(clear.exec(series ? QStringLiteral("DELETE FROM series") : QStringLiteral("DELETE FROM label")));
    darkeye::ReferenceRepository repository(connection.database());
    const QString firstName = QStringLiteral("Alpha一");
    QVERIFY(repository.create({kind, 0, series ? firstName : QString(), series ? QString() : firstName,
                               {}, QStringLiteral("详情"),
                               series ? QStringLiteral("相关") : QString()}, &error).has_value());
    QVERIFY(repository.create(
        {.kind = kind, .chineseName = QStringLiteral("Alpha二"), .japaneseName = QStringLiteral("Alpha二")},
        &error).has_value());
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::LabelManagementWidget widget(kind, connection.database(), themes);
    widget.initialize();
    auto *table = widget.findChild<QTableWidget *>();
    QLineEdit *search = nullptr;
    for (auto *edit : widget.findChildren<QLineEdit *>())
        if (edit->property("referenceControlId").toString() == QStringLiteral("search")) search = edit;
    const auto iconButton = [&widget](const QString &label) -> QPushButton * {
        for (auto *button : widget.findChildren<QPushButton *>())
            if (button->accessibleName() == label && button->toolTip() == label &&
                button->text().isEmpty() && !button->icon().isNull())
                return button;
        return nullptr;
    };
    auto *add = iconButton(QStringLiteral("新增行"));
    auto *remove = iconButton(QStringLiteral("删除行"));
    auto *save = iconButton(QStringLiteral("保存修改"));
    auto *revert = iconButton(QStringLiteral("撤销修改"));
    QVERIFY(table && search && add && remove && save && revert);
    QCOMPARE(table->columnCount(), series ? 6 : 4);
    QVERIFY(table->isColumnHidden(series ? 5 : 3));
    QVERIFY(table->editTriggers().testFlag(QAbstractItemView::DoubleClicked));
    QCOMPARE(table->columnWidth(0), 180);
    const int aliasColumn = series ? 2 : 1;
    QCOMPARE(table->columnWidth(aliasColumn), 220);
    QCOMPARE(table->horizontalHeaderItem(0)->text(), series ? QStringLiteral("中文名") : QStringLiteral("日文名"));
    QVERIFY(iconButton(series ? QStringLiteral("重定向系列") : QStringLiteral("重定向厂牌")));
    QCOMPARE(search->width(), 200);
    QCOMPARE(widget.findChildren<QPlainTextEdit *>().size(), 0);
    const QString previewDirectory = qEnvironmentVariable("DARKEYE_REFERENCE_PREVIEW_DIR");
    if (!previewDirectory.isEmpty())
    {
        widget.resize(1200, 700);
        widget.show();
        QCoreApplication::processEvents();
        QVERIFY(widget.grab().save(QDir(previewDirectory).filePath(
            series ? QStringLiteral("series.png") : QStringLiteral("label.png"))));
    }
    QCOMPARE(search->objectName(), QStringLiteral("DesignInput"));
    QList<QLineEdit *> formEdits;
    for (auto *edit : search->parentWidget()->findChildren<QLineEdit *>(Qt::FindDirectChildrenOnly))
        if (edit != search) formEdits.append(edit);
    QCOMPARE(formEdits.size(), series ? 3 : 2);
    table->setCurrentCell(0, 0);
    formEdits.at(aliasColumn)->setText(QStringLiteral("表单别名"));
    QCOMPARE(table->item(0, aliasColumn)->text(), QStringLiteral("表单别名"));
    search->setText(QStringLiteral("alpha"));
    QCOMPARE(table->currentRow(), 0);
    QTest::keyClick(search, Qt::Key_Return);
    QCOMPARE(table->currentRow(), 1);
    QTest::keyClick(search, Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(table->currentRow(), 0);
    for (int row = 0; row < table->rowCount(); ++row) QVERIFY(!table->isRowHidden(row));
    search->clear();
    table->item(0, aliasColumn + 1)->setText(QStringLiteral("新详情"));
    if (series) table->item(0, 4)->setText(QStringLiteral("新相关系列"));
    table->item(0, 0)->setText(QStringLiteral("Alpha修改"));
    table->setCurrentCell(1, 0);
    table->item(1, aliasColumn)->setText(QStringLiteral("修改别名"));
    add->click();
    QCOMPARE(table->rowCount(), 3);
    table->item(2, 0)->setText(QStringLiteral("草稿"));
    QCOMPARE(repository.list(kind).size(), 2);
    save->click();
    const auto records = repository.list(kind);
    QCOMPARE(records.size(), 3);
    auto modified = std::find_if(records.cbegin(), records.cend(), [series](const auto &r) {
        return (series ? r.chineseName : r.japaneseName) == QStringLiteral("Alpha修改");
    });
    QVERIFY(modified != records.cend());
    QCOMPARE(modified->detail, QStringLiteral("新详情"));
    if (series) QCOMPARE(modified->extra, QStringLiteral("新相关系列"));
    table->selectRow(0);
    remove->click();
    QCOMPARE(table->rowCount(), 2);
    QCOMPARE(repository.list(kind).size(), 3);
    revert->click();
    QCOMPARE(table->rowCount(), 3);
    table->selectRow(0);
    remove->click();
    save->click();
    QCOMPARE(repository.list(kind).size(), 2);
    // A bad draft must roll back earlier updates in the same save operation.
    table->item(0, 0)->setText(QStringLiteral("不应提交"));
    add->click();
    save->click();
    QCOMPARE(repository.list(kind).size(), 2);
    for (const auto &record : repository.list(kind))
        QVERIFY((series ? record.chineseName : record.japaneseName) != QStringLiteral("不应提交"));
    revert->click();
    QCOMPARE(table->rowCount(), 2);
}

void MainWindowSmokeTest::makerManagementAddsAndSavesDraftRows()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery clear(connection.database());
    QVERIFY(clear.exec(QStringLiteral("DELETE FROM prefix_maker_relation")));
    QVERIFY(clear.exec(QStringLiteral("DELETE FROM maker")));
    darkeye::ReferenceRepository repository(connection.database());
    const auto makerId = repository.create(
        {.kind = darkeye::ReferenceKind::Maker, .japaneseName = QStringLiteral("原片商")}, &error);
    QVERIFY(makerId.has_value());
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::MakerManagementWidget widget(connection.database(), themes);
    widget.initialize();
    QTableWidget *prefixes = nullptr;
    QTableWidget *makers = nullptr;
    for (auto *table : widget.findChildren<QTableWidget *>())
        if (table->horizontalHeaderItem(0)->text() == QStringLiteral("番号前缀")) prefixes = table;
        else makers = table;
    QVERIFY(prefixes && makers);
    const auto button = [&](const QString &tooltip) -> QPushButton * {
        for (auto *candidate : widget.findChildren<QPushButton *>())
            if (candidate->toolTip() == tooltip) return candidate;
        return nullptr;
    };
    auto *add = button(QStringLiteral("新增行"));
    auto *save = button(QStringLiteral("保存修改"));
    auto *remove = button(QStringLiteral("删除行"));
    auto *revert = button(QStringLiteral("撤销修改"));
    QVERIFY(add && save && remove && revert);
    auto edits = widget.findChildren<QLineEdit *>();
    edits.removeIf([](QLineEdit *edit) {
        return edit->property("makerControlId").toString() == QStringLiteral("MakerManagementSearch");
    });
    QCOMPARE(edits.size(), 3);
    auto *makerChoice = widget.findChild<QComboBox *>();
    QVERIFY(makerChoice);
    QCOMPARE(prefixes->rowCount(), 0);
    QCOMPARE(makers->rowCount(), 1);
    add->click();
    QCOMPARE(prefixes->rowCount(), 1);
    QCOMPARE(prefixes->currentRow(), 0);
    QCOMPARE(prefixes->item(0, 0)->text(), QStringLiteral("番号前缀"));
    QCOMPARE(prefixes->item(0, 1)->data(Qt::UserRole).toLongLong(), 1);
    QVERIFY(prefixes->isColumnHidden(2));
    QVERIFY(makers->isColumnHidden(2));
    QVERIFY(prefixes->editTriggers().testFlag(QAbstractItemView::DoubleClicked));
    edits[0]->setText(QStringLiteral("AAA"));
    makerChoice->setCurrentIndex(makerChoice->findData(*makerId));
    QCOMPARE(prefixes->item(0, 0)->text(), QStringLiteral("AAA"));
    add->click();
    QCOMPARE(prefixes->rowCount(), 2);
    edits[0]->setText(QStringLiteral("BBB"));
    makerChoice->setCurrentIndex(0);
    // An invalid second draft must roll back the first insertion and keep both drafts.
    save->click();
    QCOMPARE(repository.listMakerPrefixes().size(), 0);
    QCOMPARE(prefixes->rowCount(), 2);
    makerChoice->setCurrentIndex(makerChoice->findData(*makerId));
    prefixes->setCurrentCell(0, 0);
    QCOMPARE(edits[0]->text(), QStringLiteral("AAA"));
    makers->setCurrentCell(0, 0);
    add->click();
    QCOMPARE(makers->rowCount(), 2);
    makers->item(1, 0)->setText(QStringLiteral("新片商"));
    QCOMPARE(edits[1]->text(), QStringLiteral("新片商"));
    add->click();
    QCOMPARE(makers->rowCount(), 3);
    remove->click();
    QCOMPARE(makers->rowCount(), 2);
    QCOMPARE(repository.list(darkeye::ReferenceKind::Maker).size(), 1);
    save->click();
    QCOMPARE(repository.listMakerPrefixes().size(), 0);
    QCOMPARE(prefixes->item(0, 0)->text(), QStringLiteral("AAA"));
    QCOMPARE(repository.list(darkeye::ReferenceKind::Maker).size(), 2);
    QCOMPARE(makers->item(0, 0)->text(), QStringLiteral("原片商"));
    QCOMPARE(makers->item(1, 0)->text(), QStringLiteral("新片商"));
    prefixes->setCurrentCell(1, 0);
    save->click();
    QCOMPARE(repository.listMakerPrefixes().size(), 2);
    makers->setCurrentCell(0, 0);
    QCOMPARE(prefixes->rowCount(), 2);
    QCOMPARE(makers->rowCount(), 2);
    add->click();
    QCOMPARE(makers->rowCount(), 3);
    revert->click();
    QCOMPARE(makers->rowCount(), 2);
    QCOMPARE(prefixes->rowCount(), 2);
    // Deletion is staged and can be reverted in the active table.
    makers->setCurrentCell(0, 0);
    remove->click();
    QCOMPARE(makers->rowCount(), 1);
    QCOMPARE(repository.list(darkeye::ReferenceKind::Maker).size(), 2);
    revert->click();
    QCOMPARE(makers->rowCount(), 2);
    // Reverting one table must leave the other table's draft intact.
    prefixes->setCurrentCell(0, 0);
    add->click();
    QCOMPARE(prefixes->rowCount(), 3);
    makers->setCurrentCell(0, 0);
    revert->click();
    QCOMPARE(prefixes->rowCount(), 3);
    prefixes->setCurrentCell(0, 0);
    revert->click();
    QCOMPARE(prefixes->rowCount(), 2);
    prefixes->setCurrentCell(0, 0);
    remove->click();
    QCOMPARE(repository.listMakerPrefixes().size(), 2);
    save->click();
    QCOMPARE(repository.listMakerPrefixes().size(), 1);
}

void MainWindowSmokeTest::makerManagementSearchMatchesPythonBehavior()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery clear(connection.database());
    QVERIFY(clear.exec(QStringLiteral("DELETE FROM prefix_maker_relation")));
    QVERIFY(clear.exec(QStringLiteral("DELETE FROM maker")));
    darkeye::ReferenceRepository repository(connection.database());
    const auto makerId = repository.create(
        {.kind = darkeye::ReferenceKind::Maker, .japaneseName = QStringLiteral("Alpha片商")}, &error);
    QVERIFY(makerId.has_value());
    QVERIFY(repository.createMakerPrefix(QStringLiteral("ALPHA-1"), *makerId, &error).has_value());
    QVERIFY(repository.createMakerPrefix(QStringLiteral("ALPHA-2"), *makerId, &error).has_value());
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::MakerManagementWidget widget(connection.database(), themes);
    widget.initialize();
    QLineEdit *search = nullptr;
    QLabel *result = nullptr;
    for (auto *edit : widget.findChildren<QLineEdit *>())
        if (edit->property("makerControlId").toString() == QStringLiteral("MakerManagementSearch"))
            search = edit;
    for (auto *label : widget.findChildren<QLabel *>())
        if (label->property("makerControlId").toString() == QStringLiteral("MakerManagementSearchResult"))
            result = label;
    QPushButton *previous = nullptr;
    QPushButton *next = nullptr;
    for (auto *button : widget.findChildren<QPushButton *>())
    {
        if (button->accessibleName() == QStringLiteral("上一个搜索结果")) previous = button;
        if (button->accessibleName() == QStringLiteral("下一个搜索结果")) next = button;
    }
    QTableWidget *prefixes = nullptr;
    QTableWidget *makers = nullptr;
    for (auto *table : widget.findChildren<QTableWidget *>())
        if (table->horizontalHeaderItem(0)->text() == QStringLiteral("番号前缀")) prefixes = table;
        else makers = table;
    QVERIFY(search && result && previous && next && prefixes && makers);
    QVERIFY(search->isClearButtonEnabled());
    QVERIFY(!previous->isEnabled() && !next->isEnabled());
    // Search all columns, ignoring case and counting each matching row only once.
    search->setText(QStringLiteral(" aLpHa "));
    QCOMPARE(result->text(), QStringLiteral("结果 1/2"));
    QCOMPARE(prefixes->currentRow(), 0);
    QCOMPARE(prefixes->rowCount(), 2);
    QTest::keyClick(search, Qt::Key_Return);
    QCOMPARE(prefixes->currentRow(), 1);
    QCOMPARE(result->text(), QStringLiteral("结果 2/2"));
    QTest::keyClick(search, Qt::Key_Return);
    QCOMPARE(prefixes->currentRow(), 0);
    QTest::keyClick(search, Qt::Key_Enter, Qt::ShiftModifier);
    QCOMPARE(prefixes->currentRow(), 1);
    previous->click();
    QCOMPARE(prefixes->currentRow(), 0);
    next->click();
    QCOMPARE(prefixes->currentRow(), 1);
    // Maker names displayed in the prefix relation are searchable too.
    search->setText(QStringLiteral("片商"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/2"));
    makers->setCurrentCell(0, 0);
    QCOMPARE(result->text(), QStringLiteral("结果 1/1"));
    next->click();
    QCOMPARE(makers->currentRow(), 0);
    makers->item(0, 0)->setText(QStringLiteral("改名"));
    makers->item(0, 1)->setText(QStringLiteral("别名"));
    QTRY_COMPARE(result->text(), QStringLiteral("无匹配结果"));
    QVERIFY(!next->isEnabled() && !previous->isEnabled());
    search->clear();
    QCOMPARE(result->text(), QStringLiteral("无搜索结果"));
    // Search does not submit edits and includes unsaved new rows.
    for (auto *button : widget.findChildren<QPushButton *>())
        if (button->toolTip() == QStringLiteral("新增行")) button->click();
    makers->item(1, 0)->setText(QStringLiteral("草稿片商"));
    search->setText(QStringLiteral("草稿"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/1"));
    QCOMPARE(makers->currentRow(), 1);
    QCOMPARE(repository.list(darkeye::ReferenceKind::Maker).size(), 1);
    for (auto *button : widget.findChildren<QPushButton *>())
        if (button->toolTip() == QStringLiteral("撤销修改")) button->click();
    QTRY_COMPARE(result->text(), QStringLiteral("无匹配结果"));
    prefixes->setCurrentCell(1, 0);
    search->setText(QStringLiteral("ALPHA"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/2"));
    for (auto *button : widget.findChildren<QPushButton *>())
        if (button->toolTip() == QStringLiteral("删除行")) button->click();
    QTRY_COMPARE(result->text(), QStringLiteral("找到 1 个结果"));
    next->click();
    QCOMPARE(result->text(), QStringLiteral("结果 1/1"));
    QCOMPARE(prefixes->currentRow(), 0);
}

void MainWindowSmokeTest::histogramShowsPercentileLines()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral("INSERT INTO actress(height) VALUES (150), (160), (170)")));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::StatisticsChartPage page(connection.database(), {}, themes);
    page.resize(1200, 700);
    page.initialize();
    const auto findSelector = [&page](const QString &name) -> QComboBox * {
        for (auto *selector : page.findChildren<QComboBox *>())
            if (selector->accessibleName() == name) return selector;
        return nullptr;
    };
    auto *category = findSelector(QStringLiteral("分类"));
    auto *metric = findSelector(QStringLiteral("统计项"));
    auto *scope = findSelector(QStringLiteral("统计范围"));
    QVERIFY(category && metric && scope);
    category->setCurrentText(QStringLiteral("女优"));
    const int heightMetric = metric->findText(QStringLiteral("身高分布"));
    QVERIFY(heightMetric >= 0);
    metric->setCurrentIndex(heightMetric);
    scope->setCurrentText(QStringLiteral("公共数据库"));
    page.show();
    QTest::qWait(50);
    QWidget *canvas = page.captureContent();
    QVERIFY(canvas != nullptr);
    // Python's cumulative-weight interpolation for equal weights:
    // 5% is the first sample (150); 95% is 85% of the way from 160 to 170 (168.5).
    QCOMPARE(canvas->property("chartPoints").toLongLong(), 3);
    QVERIFY(!canvas->property("chartEmpty").toBool());
    QVERIFY(qAbs(canvas->property("histogramPercentileLow").toDouble() - 150.0) < 0.01);
    QVERIFY(qAbs(canvas->property("histogramPercentileHigh").toDouble() - 168.5) < 0.01);
    QVERIFY(canvas->property("histogramPercentileHigh").toDouble() < 170.0);
    const auto drawnLines = canvas->property("histogramThresholdLines").toList();
    QCOMPARE(drawnLines.size(), 2);
    QVERIFY(qAbs(drawnLines.at(0).toMap().value(QStringLiteral("value")).toDouble() - 150.0) < 0.01);
    QVERIFY(qAbs(drawnLines.at(1).toMap().value(QStringLiteral("value")).toDouble() - 168.5) < 0.01);
    QCOMPARE(drawnLines.at(0).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("5%"));
    QCOMPARE(drawnLines.at(1).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("95%"));
}

void MainWindowSmokeTest::histogramThresholdLinesFollowWeightedData()
{
    darkeye::test::TemporaryDatabases databases;
    QString error;
    QVERIFY2(databases.initialize(&error), qPrintable(error));
    QSqlQuery sql(databases.publicConnection.database());
    QVERIFY2(sql.exec(QStringLiteral(
        "INSERT INTO actress(actress_id, height, birthday, debut_date) VALUES "
        "(1, 160.5, '2000-01-01', '2020-01-01'), "
        "(2, 170, '2000-01-01', '2020-01-01'), "
        "(3, 150, '2000-01-01', '2020-01-01')")), qPrintable(sql.lastError().text()));
    QVERIFY(sql.exec(QStringLiteral(
        "INSERT INTO work(work_id, serial_number, release_date) VALUES "
        "(1, 'H-1', '2020-01-01'), (2, 'H-2', '2021-01-01')")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_actress_relation(work_id, actress_id) VALUES (1,1),(2,2)")));
    QSqlQuery privateSql(databases.privateConnection.database());
    QVERIFY(privateSql.exec(QStringLiteral(
        "INSERT INTO masturbation(work_id, serial_number, start_time, rating) VALUES "
        "(1, 'H-1', '2025-01-01 10:00', 5), (1, 'H-1', '2025-01-02 10:00', 5), "
        "(1, 'H-1', '2025-01-03 10:00', 5), (2, 'H-2', '2025-01-04 10:00', 5)")));

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::StatisticsChartPage page(databases.publicConnection.database(),
                                      databases.privateConnection.database(), themes);
    page.resize(1200, 700);
    page.initialize();
    const auto findSelector = [&page](const QString &name) -> QComboBox * {
        for (auto *selector : page.findChildren<QComboBox *>())
            if (selector->accessibleName() == name) return selector;
        return nullptr;
    };
    auto *category = findSelector(QStringLiteral("分类"));
    auto *metric = findSelector(QStringLiteral("统计项"));
    auto *scope = findSelector(QStringLiteral("统计范围"));
    QVERIFY(category && metric && scope);
    category->setCurrentText(QStringLiteral("女优"));
    const int heightMetric = metric->findText(QStringLiteral("身高分布"));
    QVERIFY(heightMetric >= 0);
    metric->setCurrentIndex(heightMetric);
    scope->setCurrentText(QStringLiteral("撸过加权"));
    page.show();
    QTest::qWait(50);
    QWidget *canvas = page.captureContent();
    QVERIFY(canvas);

    const auto approx = [](qreal lhs, qreal rhs) { return qAbs(lhs - rhs) < 0.01; };
    const auto drawnLines = [canvas] {
        QList<QPair<qreal, QString>> result;
        for (const auto &entry : canvas->property("histogramThresholdLines").toList()) {
            const auto line = entry.toMap();
            result.append({line.value(QStringLiteral("value")).toDouble(),
                           line.value(QStringLiteral("label")).toString()});
        }
        return result;
    };

    // Unequal weights with a fractional sample: 160.5 x3, 170 x1.
    // P05 = 160.5; P95 = 160.5 + (3.8 - 3) / (4 - 3) * (170 - 160.5) = 168.1.
    QCOMPARE(canvas->property("chartPoints").toLongLong(), 2);
    QVERIFY(approx(canvas->property("histogramPercentileLow").toDouble(), 160.5));
    QVERIFY(approx(canvas->property("histogramPercentileHigh").toDouble(), 168.1));
    auto lines = drawnLines();
    QCOMPARE(lines.size(), 2);
    QVERIFY(approx(lines.at(0).first, 160.5));
    QVERIFY(approx(lines.at(1).first, 168.1));
    QCOMPARE(lines.at(0).second, QStringLiteral("5%"));
    QCOMPARE(lines.at(1).second, QStringLiteral("95%"));
    QVERIFY(approx(lines.at(0).first, canvas->property("histogramPercentileLow").toDouble()));
    QVERIFY(approx(lines.at(1).first, canvas->property("histogramPercentileHigh").toDouble()));
    // Repainting consumes the cached percentiles without changing them.
    canvas->repaint();
    QVERIFY(approx(canvas->property("histogramPercentileHigh").toDouble(), 168.1));
    QVERIFY(approx(drawnLines().at(1).first, 168.1));

    // Scope switch recomputes with equal weights: 160.5, 170 -> 160.5 / 169.05.
    scope->setCurrentText(QStringLiteral("撸过"));
    QCOMPARE(canvas->property("chartPoints").toLongLong(), 2);
    QVERIFY(approx(canvas->property("histogramPercentileLow").toDouble(), 160.5));
    QVERIFY(approx(canvas->property("histogramPercentileHigh").toDouble(), 169.05));
    lines = drawnLines();
    QCOMPARE(lines.size(), 2);
    QVERIFY(approx(lines.at(1).first, 169.05));
    QVERIFY(!approx(lines.at(1).first, 168.1));

    // Public scope includes the unrecorded third actress: 150, 160.5, 170.
    // P95 = 160.5 + (2.85 - 2) * (170 - 160.5) = 168.575.
    scope->setCurrentText(QStringLiteral("公共数据库"));
    QCOMPARE(canvas->property("chartPoints").toLongLong(), 3);
    QVERIFY(approx(canvas->property("histogramPercentileLow").toDouble(), 150.0));
    QVERIFY(approx(canvas->property("histogramPercentileHigh").toDouble(), 168.575));
    lines = drawnLines();
    QCOMPARE(lines.size(), 2);
    QVERIFY(approx(lines.at(0).first, 150.0));
    QVERIFY(approx(lines.at(1).first, 168.575));

    // Switching to a non-histogram metric clears thresholds and lines.
    const int cupMetric = metric->findText(QStringLiteral("罩杯分布"));
    QVERIFY(cupMetric >= 0);
    metric->setCurrentIndex(cupMetric);
    QVERIFY(qIsNaN(canvas->property("histogramPercentileLow").toDouble()));
    QVERIFY(qIsNaN(canvas->property("histogramPercentileHigh").toDouble()));
    QVERIFY(drawnLines().isEmpty());

    // Switching to another histogram metric computes a new pair; all three
    // actresses share 19.5 years so P05 == P95 paints a single combined line.
    const int debutAgeMetric = metric->findText(QStringLiteral("出道年龄分布"));
    QVERIFY(debutAgeMetric >= 0);
    metric->setCurrentIndex(debutAgeMetric);
    QCOMPARE(canvas->property("chartPoints").toLongLong(), 3);
    QVERIFY(approx(canvas->property("histogramPercentileLow").toDouble(), 19.5));
    QVERIFY(approx(canvas->property("histogramPercentileHigh").toDouble(), 19.5));
    lines = drawnLines();
    QCOMPARE(lines.size(), 1);
    QVERIFY(approx(lines.at(0).first, 19.5));
    QCOMPARE(lines.at(0).second, QStringLiteral("5% / 95%"));
}

void MainWindowSmokeTest::histogramThresholdLinesHandleDuplicatesAndNaN()
{
    darkeye::test::TemporaryDatabases databases;
    QString error;
    QVERIFY2(databases.initialize(&error), qPrintable(error));
    QSqlQuery sql(databases.publicConnection.database());
    QVERIFY2(sql.exec(QStringLiteral(
        "INSERT INTO actress(actress_id, height) VALUES (1, 160), (2, 160), (3, 170), (4, 'NaN')")),
        qPrintable(sql.lastError().text()));
    QSqlQuery privateSql(databases.privateConnection.database());
    QVERIFY(privateSql.exec(QStringLiteral(
        "INSERT INTO favorite_actress(actress_id, jp_name) VALUES (1, 'One')")));

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::StatisticsChartPage page(databases.publicConnection.database(),
                                      databases.privateConnection.database(), themes);
    page.resize(1200, 700);
    page.initialize();
    const auto findSelector = [&page](const QString &name) -> QComboBox * {
        for (auto *selector : page.findChildren<QComboBox *>())
            if (selector->accessibleName() == name) return selector;
        return nullptr;
    };
    auto *category = findSelector(QStringLiteral("分类"));
    auto *metric = findSelector(QStringLiteral("统计项"));
    auto *scope = findSelector(QStringLiteral("统计范围"));
    QVERIFY(category && metric && scope);
    category->setCurrentText(QStringLiteral("女优"));
    const int heightMetric = metric->findText(QStringLiteral("身高分布"));
    QVERIFY(heightMetric >= 0);
    metric->setCurrentIndex(heightMetric);
    scope->setCurrentText(QStringLiteral("公共数据库"));
    page.show();
    QTest::qWait(50);
    QWidget *canvas = page.captureContent();
    QVERIFY(canvas);

    const auto approx = [](qreal lhs, qreal rhs) { return qAbs(lhs - rhs) < 0.01; };
    const auto drawnLines = [canvas] {
        QList<QPair<qreal, QString>> result;
        for (const auto &entry : canvas->property("histogramThresholdLines").toList()) {
            const auto line = entry.toMap();
            result.append({line.value(QStringLiteral("value")).toDouble(),
                           line.value(QStringLiteral("label")).toString()});
        }
        return result;
    };

    // Duplicate samples (160, 160, 170) plus a NaN row that histogram() filters
    // out: P05 = 160; P95 = 160 + (2.85 - 2) * (170 - 160) = 168.5.
    QCOMPARE(canvas->property("chartPoints").toLongLong(), 3);
    QVERIFY(approx(canvas->property("histogramPercentileLow").toDouble(), 160.0));
    QVERIFY(approx(canvas->property("histogramPercentileHigh").toDouble(), 168.5));
    auto lines = drawnLines();
    QCOMPARE(lines.size(), 2);
    QVERIFY(approx(lines.at(0).first, 160.0));
    QVERIFY(approx(lines.at(1).first, 168.5));
    QCOMPARE(lines.at(0).second, QStringLiteral("5%"));
    QCOMPARE(lines.at(1).second, QStringLiteral("95%"));

    // A single favorite sample collapses both percentiles into one line.
    scope->setCurrentText(QStringLiteral("收藏库内"));
    QCOMPARE(canvas->property("chartPoints").toLongLong(), 1);
    QVERIFY(approx(canvas->property("histogramPercentileLow").toDouble(), 160.0));
    QVERIFY(approx(canvas->property("histogramPercentileHigh").toDouble(), 160.0));
    lines = drawnLines();
    QCOMPARE(lines.size(), 1);
    QVERIFY(approx(lines.at(0).first, 160.0));
    QCOMPARE(lines.at(0).second, QStringLiteral("5% / 95%"));
}

void MainWindowSmokeTest::homeAdaptsRandomRowsToHeight()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    darkeye::WorkRepository repository(connection.database());
    for (int i = 0; i < 24; ++i)
    {
        darkeye::Work work;
        work.serialNumber = QStringLiteral("HOME-%1").arg(i);
        work.imageUrl = QStringLiteral("%1.png").arg(i);
        QImage cover(3200, 2200, QImage::Format_RGB32);
        cover.fill(QColor::fromHsv((i * 30) % 360, 150, 200));
        QVERIFY(cover.save(directory.filePath(work.imageUrl)));
        QVERIFY(repository.insertComplete(work, {}, {}, {}, &error).has_value());
    }
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::HomePage page(connection.database(), directory.path(), themes);
    page.initialize();
    auto *view = page.findChild<darkeye::ShopSceneWidget *>();
    QVERIFY(view);
    for (const auto *widget : page.findChildren<QWidget *>())
        QVERIFY(!widget->inherits("QQuickWidget"));
    auto *canvas = view->canvas();
    QVERIFY(canvas->property("modelError").toString().isEmpty());
    const auto shopLighting = canvas->lighting();
    QVERIFY(shopLighting.environmentBackground && shopLighting.imageBasedLighting
        && shopLighting.toneMapping);
    QVERIFY(!shopLighting.shadows && !shopLighting.ambientOcclusion);
    QCOMPARE(shopLighting.environmentRotation, 155.0f);
    QCOMPARE(shopLighting.keyLightIntensity, 1.8f);
    page.resize(1100, 250);
    page.show();
    QTRY_COMPARE(view->coverPaths().size(), 6);
    const auto firstRow = view->coverPaths();
    const auto scene = canvas->scene();
    for (const auto &[height, rows] : {std::pair{450, 2}, {650, 3}, {850, 4}, {250, 1}, {650, 3}}) {
        page.resize(1100, height);
        QTRY_COMPARE(view->coverPaths().size(), rows * 6);
        QCOMPARE(view->coverPaths().mid(0, 6), firstRow);
        int visibleCovers = 0;
        for (const auto &item : scene->renderItems()) {
            if (!item.material || item.material->name != QStringLiteral("pic")) continue;
            const auto center = canvas->camera().project(item.world.map(QVector3D()), canvas->size());
            QVERIFY(center);
            QVERIFY(QRectF(canvas->rect()).contains(*center));
            ++visibleCovers;
        }
        QCOMPARE(visibleCovers, rows * 6);
    }
    QCOMPARE(canvas->sampleCount(), 4);
    QTRY_COMPARE(canvas->statistics().samples, 4);
    const auto initial = view->coverPaths();
    const auto size = scene->size();
    const auto firstMesh = scene->renderItems().back().mesh;
    auto *refresh = page.findChild<QPushButton *>(QStringLiteral("HomeRefreshButton"));
    QVERIFY(refresh);
    bool changed = false;
    for (int i=0; i<5 && !changed; ++i) {
        refresh->click();
        changed = view->coverPaths()!=initial;
    }
    QVERIFY(changed);
    QCOMPARE(scene->size(), size);
    QCOMPARE(scene->renderItems().back().mesh, firstMesh);
    QTRY_VERIFY(canvas->statistics().submittedFrames>0);
    QTRY_VERIFY([&] {
        int ready = 0;
        for (const auto &item : scene->renderItems())
            if (item.material && item.material->name==QStringLiteral("pic")
                && item.material->baseColorTexture
                && view->coverPaths().contains(item.material->baseColorTexture->source)
                && item.material->baseColorTexture->image.width()>=256
                && item.material->baseColorTexture->image.width()<=1024
                && item.material->baseColorTexture->maxAnisotropy==8) ++ready;
        return ready==18;
    }());
    // Small home covers should stay inexpensive, including their mip chains.
    quint64 textureBytes = 0;
    for (const auto &item : scene->renderItems()) {
        if (!item.material || item.material->name!=QStringLiteral("pic")) continue;
        QSize mip = item.material->baseColorTexture->image.size();
        while (true) {
            textureBytes += quint64(mip.width())*mip.height()*4;
            if (mip==QSize(1,1)) break;
            mip = QSize(std::max(1,mip.width()/2),std::max(1,mip.height()/2));
        }
    }
    canvas->update();
    QTRY_VERIFY(canvas->statistics().sourceTextureBytes>=textureBytes);
    QVERIFY(textureBytes<64ULL*1024*1024);
    QSignalSpy selected(&page, &darkeye::HomePage::detailRequested);
    const auto center = canvas->camera().project({-0.394006f,1.115f,-0.043f},canvas->size());
    QVERIFY(center);
    QMouseEvent hover(QEvent::MouseMove, *center, canvas->mapToGlobal(center->toPoint()),
                      Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &hover);
    QCOMPARE(canvas->cursor().shape(), Qt::PointingHandCursor);
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, center->toPoint());
    QCOMPARE(selected.size(), 1);
    QVERIFY(selected.first().first().toLongLong()>0);
    QSignalSpy edited(&page, &darkeye::HomePage::editRequested);
    QTest::mouseClick(canvas, Qt::RightButton, Qt::NoModifier, center->toPoint());
    auto *coverMenu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    QVERIFY(coverMenu);
    auto *editAction = coverMenu->actions().first();
    QCOMPARE(editAction->text(), QStringLiteral("编辑"));
    QVERIFY(editAction->isVisible());
    QTest::mouseClick(coverMenu, Qt::LeftButton, Qt::NoModifier,
                      coverMenu->actionGeometry(editAction).center());
    QCOMPARE(edited.size(), 1);
    QCOMPARE(edited.first().first(), selected.first().first());
    const auto before = canvas->camera();
    QTest::mousePress(canvas, Qt::RightButton, Qt::NoModifier, QPoint(400,300));
    QTest::mouseMove(canvas,QPoint(440,320));
    QTest::mouseRelease(canvas, Qt::RightButton, Qt::NoModifier, QPoint(440,320));
    QVERIFY(canvas->camera().yaw!=before.yaw);
    QCOMPARE(canvas->camera().position(),before.position());
    const QPoint clickPosition(1,1);
    const auto sendContextMenu = [&](QContextMenuEvent::Reason reason) {
        QContextMenuEvent context(reason, clickPosition, canvas->mapToGlobal(clickPosition));
        QApplication::sendEvent(canvas, &context);
    };
    QVERIFY(!QApplication::activePopupWidget());
    // Simulate the platform context-menu event arriving at both possible times.
    QTest::mousePress(canvas, Qt::RightButton, Qt::NoModifier, clickPosition);
    sendContextMenu(QContextMenuEvent::Mouse);
    QVERIFY(!QApplication::activePopupWidget());
    QTest::mouseRelease(canvas, Qt::RightButton, Qt::NoModifier, clickPosition);
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    QVERIFY(menu);
    sendContextMenu(QContextMenuEvent::Mouse);
    QCOMPARE(QApplication::activePopupWidget(), menu);
    auto *statisticsAction = canvas->statisticsAction();
    QVERIFY(!editAction->isVisible());
    QVERIFY(menu->actions().contains(statisticsAction));
    QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier,
                      menu->actionGeometry(statisticsAction).center());
    QVERIFY(canvas->statisticsVisible());
    canvas->setStatisticsVisible(false);
    // Moving back to the press position still counts as a camera drag.
    QTest::mousePress(canvas, Qt::RightButton, Qt::NoModifier, QPoint(440,320));
    for (const QPoint position : {QPoint(441,320), QPoint(440,320)}) {
        QMouseEvent move(QEvent::MouseMove, position, canvas->mapToGlobal(position),
                         Qt::NoButton, Qt::RightButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
    }
    QTest::mouseRelease(canvas, Qt::RightButton, Qt::NoModifier, QPoint(440,320));
    sendContextMenu(QContextMenuEvent::Mouse);
    QVERIFY(!QApplication::activePopupWidget());
    bool keyboardMenuAppeared = false;
    QTimer::singleShot(0, canvas, [&] {
        if (auto *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            keyboardMenuAppeared = true;
            popup->close();
        }
    });
    sendContextMenu(QContextMenuEvent::Keyboard);
    QVERIFY(keyboardMenuAppeared);
    const auto frame = canvas->grabFramebuffer();
    QVERIFY(!frame.isNull());
    QVERIFY(canvas->lastError().isEmpty());
    const QString snapshot = qEnvironmentVariable("DARKEYE_HOME_SNAPSHOT");
    if (!snapshot.isEmpty()) QVERIFY(page.grab().save(snapshot));
}

void MainWindowSmokeTest::backgroundChangesRefreshOpenPages()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), QDir(directory.path()).filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection publicConnection, privateConnection;
    QString error;
    QVERIFY(publicConnection.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateConnection.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        publicConnection, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        privateConnection, darkeye::DatabaseKind::Private, &error));
    darkeye::PersonRepository people(publicConnection.database());
    const auto actressId = people.create(darkeye::PersonKind::Actress,
                                         QStringLiteral("Before"), QStringLiteral("Name"), &error);
    QVERIFY(actressId.has_value());
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(publicConnection.database(), privateConnection.database(), paths);
    darkeye::MainWindow window(themes, publicConnection.database(), privateConnection.database(), paths, windowRuntime);
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    QVERIFY(search);
    search->openRequested(QStringLiteral("mutiwork"));
    search->openRequested(QStringLiteral("actress"));
    auto *list = window.findChild<darkeye::PersonPage *>(QStringLiteral("ActressPage"));
    QVERIFY(list);
    list->detailRequested(darkeye::PersonKind::Actress, *actressId);
    auto *detail = window.findChild<darkeye::PersonDetailPage *>();
    QVERIFY(detail);
    auto updated = people.findDetails(darkeye::PersonKind::Actress, *actressId, &error);
    QVERIFY(updated && !updated->names.isEmpty());
    updated->names.first().chinese = QStringLiteral("After");
    QVERIFY(people.updateDetails(*updated, &error));
    const auto displaysUpdatedName = [detail] {
        const auto labels = detail->findChildren<QLabel *>();
        return std::any_of(labels.cbegin(), labels.cend(), [](const QLabel *label) {
            return label->text().contains(QStringLiteral("After"));
        });
    };
    QTRY_VERIFY(displaysUpdatedName());
    auto *persistence = &windowRuntime.capture.persistence();
    QVERIFY(persistence);
    auto *works = window.findChild<darkeye::WorkPage *>();
    QVERIFY(works);
    works->initialize();
    auto *tags = window.findChild<darkeye::WorkFilter *>()->findChild<darkeye::WorkTagSelector *>();
    QVERIFY(tags);
    tags->setSelectedIds({});
    const QString tagName = QStringLiteral("New crawler tag");
    const QJsonObject payload{{QStringLiteral("tag_list"), QJsonArray{tagName}}};
    persistence->persist(QStringLiteral("REFRESH-001"), payload, {QStringLiteral("tag")});
    QTRY_COMPARE(works->filteredWorks().size(), 1);
    const auto tagOptions = darkeye::WorkRepository(publicConnection.database()).tagOptions();
    const auto newTag = std::find_if(tagOptions.cbegin(), tagOptions.cend(), [&tagName](const auto &tag) {
        return tag.name == tagName;
    });
    QVERIFY(newTag != tagOptions.cend());
    tags->setSelectedIds({newTag->id});
    QCOMPARE(tags->selectedIds(), QList<qint64>{newTag->id});

    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>();
    const QString detailRoute = QStringLiteral("actress_detail/%1").arg(*actressId);
    QVERIFY(workspace && workspace->findPaneByContentId(detailRoute));
    const auto actorId = people.create(darkeye::PersonKind::Actor, QStringLiteral("Actor"), {}, &error);
    QVERIFY(actorId.has_value());
    for (const auto &[kind, id] : {std::pair{darkeye::PersonKind::Actress, *actressId},
                                   std::pair{darkeye::PersonKind::Actor, *actorId}})
    {
        const QString editorRoute = (kind == darkeye::PersonKind::Actress ? QStringLiteral("modify_actress/%1")
                                                                          : QStringLiteral("modify_actor/%1")).arg(id);
        search->openRequested(editorRoute);
        auto *pane = workspace->findPaneByContentId(editorRoute);
        QVERIFY(pane);
        auto *editor = qobject_cast<darkeye::PersonEditorPage *>(pane->contentWidget(editorRoute));
        QVERIFY(editor);
        QVERIFY(people.deletePerson(kind, id, &error));
        editor->personDeleted(kind, id);
        QVERIFY(!workspace->findPaneByContentId(editorRoute));
    }
    QVERIFY(!workspace->findPaneByContentId(detailRoute));
}

void MainWindowSmokeTest::openWorkEditorKeepsMergedAssociations()
{
    using namespace darkeye;
    QTemporaryDir directory;
    settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(SchemaManager::initializeEmptyDatabase(database, DatabaseKind::Public, &error));
    QVERIFY(SchemaManager::initializeEmptyDatabase(privateDatabase, DatabaseKind::Private, &error));

    ReferenceRepository references(database.database());
    ReferenceRecord maker;
    maker.kind = ReferenceKind::Maker;
    maker.japaneseName = QStringLiteral("Source maker");
    const auto sourceMaker = references.create(maker, &error);
    maker.japaneseName = QStringLiteral("Target maker");
    const auto targetMaker = references.create(maker, &error);
    const auto sourceTag = references.createTag({.name = QStringLiteral("Source tag")}, &error);
    const auto targetTag = references.createTag({.name = QStringLiteral("Target tag")}, &error);
    QVERIFY(sourceMaker && targetMaker && sourceTag && targetTag);

    ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    auto *search = window.findChild<WorkspaceSearch *>();
    auto *workspace = window.findChild<myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);
    const auto newRoute = QStringLiteral("new_work");
    search->openRequested(newRoute);
    auto *pane = workspace->findPaneByContentId(newRoute);
    QVERIFY(pane);
    auto *creation = qobject_cast<AddWorkTabPage3 *>(pane->contentWidget(newRoute));
    QVERIFY(creation);
    creation->initialize();
    auto *serial = findWorkControl<QLineEdit>(creation, QStringLiteral("WorkSerialInput"));
    auto *makerInput = findWorkControl<QComboBox>(creation, QStringLiteral("WorkMakerInput"));
    auto *tags = creation->findChild<WorkTagSelector *>();
    auto *save = creation->findChild<QPushButton *>(QStringLiteral("WorkSaveButton"));
    QVERIFY(serial && makerInput && tags && save);
    QTRY_VERIFY(makerInput->findData(*sourceMaker) >= 0);
    serial->setText(QStringLiteral("MANUAL-001"));
    makerInput->setCurrentIndex(makerInput->findData(*sourceMaker));
    tags->setSelectedIds({*sourceTag});
    QVERIFY(save->isEnabled());
    save->click();

    WorkRepository works(database.database());
    const auto id = works.findIdBySerial(QStringLiteral("MANUAL-001"), &error);
    QVERIFY2(id, qPrintable(error));
    const auto editorRoute = QStringLiteral("work_edit/%1").arg(*id);
    QTRY_VERIFY(workspace->findPaneByContentId(editorRoute));
    QVERIFY(!workspace->findPaneByContentId(newRoute));
    pane = workspace->findPaneByContentId(editorRoute);
    auto *editor = qobject_cast<AddWorkTabPage3 *>(pane->contentWidget(editorRoute));
    QVERIFY(editor);
    auto *title = findWorkControl<QPlainTextEdit>(editor, QStringLiteral("WorkChineseTitleInput"));
    makerInput = findWorkControl<QComboBox>(editor, QStringLiteral("WorkMakerInput"));
    tags = editor->findChild<WorkTagSelector *>();
    save = editor->findChild<QPushButton *>(QStringLiteral("WorkSaveButton"));
    QVERIFY(title && makerInput && tags && save);
    QTRY_COMPARE(makerInput->currentData().toLongLong(), *sourceMaker);
    QCOMPARE(tags->selectedIds(), QList<qint64>{*sourceTag});
    title->setPlainText(QStringLiteral("Draft title"));

    search->openRequested(QStringLiteral("manage_makers"));
    search->openRequested(QStringLiteral("manage_tags"));
    auto *makers = window.findChild<MakerManagementWidget *>();
    auto *tagPage = window.findChild<TagManagementWidget *>();
    QVERIFY(makers && tagPage);
    QVERIFY(references.redirect(ReferenceKind::Maker, *sourceMaker, *targetMaker, &error));
    makers->referenceRedirected(ReferenceKind::Maker, *sourceMaker, *targetMaker);
    QVERIFY(references.redirectTag(*sourceTag, *targetTag, &error));
    QTRY_COMPARE(tags->selectedIds(), QList<qint64>{*targetTag});
    QCOMPARE(makerInput->currentData().toLongLong(), *targetMaker);
    QVERIFY(save->isEnabled());
    save->click();
    const auto details = works.findDetailsById(*id, &error);
    QVERIFY(details);
    QCOMPARE(details->work.chineseTitle, QStringLiteral("Draft title"));
    QCOMPARE(details->work.makerId, targetMaker);
    QCOMPARE(details->tags.size(), 1);
    QCOMPARE(details->tags.first().id, *targetTag);

    search->openRequested(QStringLiteral("maker/%1").arg(*sourceMaker));
    auto *shelf = window.findChild<ShelfPage *>();
    QVERIFY(shelf);
    QTRY_COMPARE(shelf->filteredWorkIds(), QSet<qint64>{*id});
}

void MainWindowSmokeTest::mcpTagMergeRefreshesTagManagementAndPreservesDrafts()
{
    using namespace darkeye;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(SchemaManager::initializeEmptyDatabase(publicDatabase, DatabaseKind::Public, &error));
    QVERIFY(SchemaManager::initializeEmptyDatabase(privateDatabase, DatabaseKind::Private, &error));

    ReferenceRepository references(publicDatabase.database());
    const auto target = references.createTag(
        {.name = QStringLiteral("UI合并目标"),
         .color = QStringLiteral("#123456"),
         .detail = QStringLiteral("目标详情UI"),
         .aliases = {QStringLiteral("UI目标已有别名")},
         .nameLanguage = QStringLiteral("ja"),
         .aliasLanguages = {{QStringLiteral("UI目标已有别名"), QStringLiteral("zh_CN")}}},
        &error);
    const auto sourceOne = references.createTag(
        {.name = QStringLiteral("UI合并源一"),
         .color = QStringLiteral("#654321"),
         .detail = QStringLiteral("源一详情"),
         .aliases = {QStringLiteral("UI源一别名")},
         .nameLanguage = QStringLiteral("zh_CN"),
         .aliasLanguages = {{QStringLiteral("UI源一别名"), QStringLiteral("ja")}}},
        &error);
    const auto sourceTwo = references.createTag(
        {.name = QStringLiteral("UI合并源二"),
         .color = QStringLiteral("#abcdef"),
         .detail = QStringLiteral("源二详情"),
         .aliases = {QStringLiteral("UI源二别名")},
         .nameLanguage = QStringLiteral("ko"),
         .aliasLanguages = {{QStringLiteral("UI源二别名"), QStringLiteral("ko")}}},
        &error);
    const auto delayedTarget =
        references.createTag({.name = QStringLiteral("UI延迟目标")}, &error);
    const auto delayedSource =
        references.createTag({.name = QStringLiteral("UI延迟源")}, &error);
    QVERIFY2(target && sourceOne && sourceTwo && delayedTarget && delayedSource, qPrintable(error));

    WorkRepository works(publicDatabase.database());
    Work work;
    work.serialNumber = QStringLiteral("UITAG-W01");
    work.chineseTitle = QStringLiteral("初始标题UI");
    const auto workId = works.insertComplete(work, {}, {}, {*sourceOne}, &error);
    QVERIFY2(workId, qPrintable(error));

    McpTagController controller(publicDatabase.database(), paths);
    int confirmationCount = 0;
    controller.setMergeConfirmationHandler([&](const QJsonObject &summary) {
        ++confirmationCount;
        return summary.value(QStringLiteral("plan_hash")).toString().isEmpty()
            ? McpMergeDecision::Denied : McpMergeDecision::Approved;
    });
    QVERIFY2(controller.setAccessTier(mcp::McpAccessTier::MergeRequest, &error), qPrintable(error));
    const QString endpoint = controller.endpointFilePath();
    const auto mcpApply = [&](qint64 sourceId, qint64 tagTargetId,
                              const QString &requestId) -> bool {
        const QJsonObject entry{
            {QStringLiteral("source_ids"), QJsonArray{QString::number(sourceId)}},
            {QStringLiteral("target_id"), QString::number(tagTargetId)},
            {QStringLiteral("reason"), QStringLiteral("UI实际入口")},
            {QStringLiteral("relation"), QStringLiteral("equivalent")},
        };
        const auto preview = callMcpTool(
            endpoint, QStringLiteral("tag_merge_preview"),
            QJsonObject{{QStringLiteral("merges"), QJsonArray{entry}}});
        if (!preview->ok) {
            qWarning().noquote() << "UI MCP preview failed:" << preview->errorCode
                                 << preview->errorMessage;
            return false;
        }
        const QString planId = preview->result.value(QStringLiteral("plan_id")).toString();
        const auto applied = callMcpTool(
            endpoint, QStringLiteral("tag_merge_apply"),
            QJsonObject{{QStringLiteral("plan_id"), planId},
                        {QStringLiteral("request_id"), requestId}});
        if (!applied->ok) {
            qWarning().noquote() << "UI MCP apply failed:" << applied->errorCode
                                 << applied->errorMessage;
            return false;
        }
        return applied->result.value(QStringLiteral("status")).toString()
            == QStringLiteral("committed");
    };

    ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    DesktopRuntime runtime(publicDatabase.database(), privateDatabase.database(), paths);
    MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths,
                      runtime, nullptr, &controller);
    auto *search = window.findChild<WorkspaceSearch *>();
    auto *workspace = window.findChild<myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);

    // Open the work editor and create an unsaved draft before the external merge.
    const QString editorRoute = QStringLiteral("work_edit/%1").arg(*workId);
    search->openRequested(editorRoute);
    QTRY_VERIFY(workspace->findPaneByContentId(editorRoute) != nullptr);
    auto *editorPane = workspace->findPaneByContentId(editorRoute);
    auto *editor = qobject_cast<AddWorkTabPage3 *>(editorPane->contentWidget(editorRoute));
    QVERIFY(editor);
    auto *serial = findWorkControl<QLineEdit>(editor, QStringLiteral("WorkSerialInput"));
    auto *title = findWorkControl<QPlainTextEdit>(editor, QStringLiteral("WorkChineseTitleInput"));
    auto *tags = editor->findChild<WorkTagSelector *>();
    auto *save = editor->findChild<QPushButton *>(QStringLiteral("WorkSaveButton"));
    QVERIFY(serial && title && tags && save);
    QTRY_COMPARE(serial->text(), QStringLiteral("UITAG-W01"));
    QTRY_COMPARE(title->toPlainText(), QStringLiteral("初始标题UI"));
    title->setPlainText(QStringLiteral("未保存草稿标题UI"));
    QCoreApplication::processEvents();
    QVERIFY(save->isEnabled());

    // Filter selection and tag shelf route are open before the merge.
    auto *filter = window.findChild<WorkFilter *>();
    QVERIFY(filter);
    filter->initialize();
    auto *filterTags = filter->findChild<WorkTagSelector *>();
    QVERIFY(filterTags);
    filterTags->setSelectedIds({*sourceOne});
    QCOMPARE(filterTags->selectedIds(), QList<qint64>{*sourceOne});
    const QString categoryRoute = QStringLiteral("tag/%1").arg(*sourceOne);
    search->openRequested(categoryRoute);
    QTRY_VERIFY(workspace->findPaneByContentId(categoryRoute) != nullptr);
    auto *categoryPane = workspace->findPaneByContentId(categoryRoute);
    auto *category = qobject_cast<ShelfPage *>(categoryPane->contentWidget(categoryRoute));
    QVERIFY(category);
    category->initialize();
    QTRY_VERIFY(category->filteredWorkIds().contains(*workId));

    // Delayed initialization: merge before Tag management is created, then open it.
    QVERIFY(window.findChild<TagManagementWidget *>() == nullptr);
    QVERIFY2(mcpApply(*delayedSource, *delayedTarget, QStringLiteral("ui-req-delayed")),
             "delayed MCP merge failed");
    search->openRequested(QStringLiteral("manage_tags"));
    QTRY_VERIFY(workspace->findPaneByContentId(QStringLiteral("manage_tags")) != nullptr);
    auto *tagPane = workspace->findPaneByContentId(QStringLiteral("manage_tags"));
    auto *tagPage = qobject_cast<TagManagementWidget *>(
        tagPane->contentWidget(QStringLiteral("manage_tags")));
    QVERIFY(tagPage);
    tagPage->openTag(*delayedTarget);
    auto *detail = tagPage->findChild<QLineEdit *>(QStringLiteral("TagDetailInput"));
    auto *aliasTable = tagPage->findChild<QTableWidget *>(QStringLiteral("TagAliasTable"));
    auto *saveTag = tagPage->findChild<QPushButton *>(QStringLiteral("TagSaveButton"));
    auto *reloadTag = tagPage->findChild<QPushButton *>(
        QStringLiteral("TagReloadConflictedButton"));
    QVERIFY(detail && aliasTable && saveTag && reloadTag);
    const auto aliasNames = [aliasTable]() {
        QStringList names;
        for (int row = 0; row < aliasTable->rowCount(); ++row)
            if (const auto *item = aliasTable->item(row, 0))
                names.append(item->text());
        return names;
    };
    QVERIFY(aliasNames().contains(QStringLiteral("UI延迟源")));

    // Clean target editor receives aliases through real MCP apply while the work
    // editor keeps its unsaved draft and filter/shelf resolve to the new root.
    tagPage->openTag(*target);
    QCoreApplication::processEvents();
    QVERIFY(!tagPage->hasEditConflict());
    QVERIFY2(mcpApply(*sourceOne, *target, QStringLiteral("ui-req-clean")),
             "clean MCP merge failed");
    QTRY_VERIFY(aliasNames().contains(QStringLiteral("UI合并源一")));
    QVERIFY(aliasNames().contains(QStringLiteral("UI源一别名")));
    QVERIFY(!tagPage->hasEditConflict());
    QTRY_COMPARE(tags->selectedIds(), QList<qint64>{*target});
    QCOMPARE(title->toPlainText(), QStringLiteral("未保存草稿标题UI"));
    QVERIFY(save->isEnabled());
    QTRY_COMPARE(filterTags->selectedIds(), QList<qint64>{*target});
    QTRY_VERIFY(category->filteredWorkIds().contains(*workId));
    save->click();
    QCoreApplication::processEvents();
    const auto savedDetails = works.findDetailsById(*workId, &error);
    QVERIFY2(savedDetails, qPrintable(error));
    QCOMPARE(savedDetails->work.chineseTitle, QStringLiteral("未保存草稿标题UI"));
    QCOMPARE(savedDetails->tags.size(), 1);
    QCOMPARE(savedDetails->tags.first().id, *target);

    // Dirty target form must not be overwritten by an external business merge;
    // saving is disabled until explicit reload, and saveTagAliases preserves
    // the newly merged aliases after reload/save.
    QCoreApplication::processEvents();
    detail->setText(QStringLiteral("冲突草稿详情UI"));
    QCoreApplication::processEvents();
    QVERIFY2(references.redirectTag(*sourceTwo, *target, &error), qPrintable(error));
    QTRY_VERIFY(tagPage->hasEditConflict());
    QCOMPARE(tagPage->conflictTargetId(), *target);
    QCOMPARE(detail->text(), QStringLiteral("冲突草稿详情UI"));
    QVERIFY(!saveTag->isEnabled());
    QVERIFY(!reloadTag->isHidden());
    reloadTag->click();
    QTRY_VERIFY(!tagPage->hasEditConflict());
    QCOMPARE(detail->text(), QStringLiteral("目标详情UI"));
    QVERIFY(aliasNames().contains(QStringLiteral("UI合并源二")));
    QVERIFY(aliasNames().contains(QStringLiteral("UI源二别名")));
    QVERIFY(saveTag->isEnabled());
    saveTag->click();
    QCoreApplication::processEvents();
    const auto tagsAfterSave = references.listTags(&error);
    const auto targetAfterSave = std::find_if(tagsAfterSave.cbegin(), tagsAfterSave.cend(),
                                              [target](const TagRecord &record) {
                                                  return record.id == *target;
                                              });
    QVERIFY(targetAfterSave != tagsAfterSave.cend());
    QVERIFY(targetAfterSave->aliases.contains(QStringLiteral("UI合并源一")));
    QVERIFY(targetAfterSave->aliases.contains(QStringLiteral("UI合并源二")));
    QVERIFY(targetAfterSave->aliases.contains(QStringLiteral("UI源二别名")));
    QCOMPARE(targetAfterSave->detail, QStringLiteral("目标详情UI"));
    QCOMPARE(confirmationCount, 2);
    controller.stop();
}

void MainWindowSmokeTest::mcpTagMergeDialogRequiresExplicitConfirmation()
{
    using namespace darkeye;
    QJsonObject target{
        {QStringLiteral("id"), QStringLiteral("2")},
        {QStringLiteral("name"), QStringLiteral("Target")},
        {QStringLiteral("name_language"), QStringLiteral("zh_CN")},
        {QStringLiteral("type_name"), QStringLiteral("Type")},
        {QStringLiteral("detail"), QStringLiteral("target detail")},
        {QStringLiteral("aliases"), QJsonArray{}},
    };
    QJsonObject sourceEntry{
        {QStringLiteral("id"), QStringLiteral("1")},
        {QStringLiteral("name"), QStringLiteral("Source")},
        {QStringLiteral("name_language"), QStringLiteral("zh_CN")},
        {QStringLiteral("type_name"), QStringLiteral("Type")},
        {QStringLiteral("reason"), QStringLiteral("same")},
        {QStringLiteral("relation"), QStringLiteral("equivalent")},
        {QStringLiteral("detail"), QStringLiteral("source detail")},
        {QStringLiteral("aliases"), QJsonArray{}},
        {QStringLiteral("source_relation_rows"), 2},
        {QStringLiteral("migrated_relation_rows"), 1},
        {QStringLiteral("target_existing_duplicate_rows"), 1},
        {QStringLiteral("cross_source_duplicate_rows"), 0},
        {QStringLiteral("affected_work_id_count"), 2},
        {QStringLiteral("warnings"), QJsonArray{}},
    };
    QJsonObject group{
        {QStringLiteral("target"), target},
        {QStringLiteral("sources"), QJsonArray{sourceEntry}},
    };
    QJsonObject stats{
        {QStringLiteral("source_count"), 1},
        {QStringLiteral("target_count"), 1},
        {QStringLiteral("affected_work_ids"), 2},
        {QStringLiteral("source_relation_rows"), 2},
        {QStringLiteral("migrated_relation_rows"), 1},
        {QStringLiteral("target_existing_duplicate_rows"), 1},
        {QStringLiteral("cross_source_duplicate_rows"), 0},
        {QStringLiteral("aliases_migrated"), 1},
        {QStringLiteral("root_count_after"), 1},
        {QStringLiteral("root_count_before"), 2},
    };
    const QJsonObject summary{
        {QStringLiteral("plan_hash"), QStringLiteral("planhash-ui")},
        {QStringLiteral("operation_id"), QStringLiteral("op-ui-dialog")},
        {QStringLiteral("database_path"), QStringLiteral("/tmp/public.db")},
        {QStringLiteral("summary"), stats},
        {QStringLiteral("groups"), QJsonArray{group}},
        {QStringLiteral("warnings"), QJsonArray{}},
    };
    {
        McpTagMergeDialog dialog(summary);
        auto *confirm = dialog.findChild<QPushButton *>(QStringLiteral("McpTagMergeConfirm"));
        auto *cancel = dialog.findChild<QPushButton *>(QStringLiteral("McpTagMergeCancel"));
        auto *openTags = dialog.findChild<QPushButton *>(QStringLiteral("McpTagMergeOpenTags"));
        auto *text = dialog.findChild<QTextEdit *>(QStringLiteral("McpTagMergeSummary"));
        auto *binding = dialog.findChild<QLabel *>(QStringLiteral("McpTagMergeBinding"));
        QVERIFY(confirm && cancel && openTags && text && binding);
        QVERIFY(!confirm->isDefault());
        QVERIFY(!cancel->isDefault());
        QVERIFY(binding->text().contains(QStringLiteral("planhash-ui")));
        QVERIFY(binding->text().contains(QStringLiteral("/tmp/public.db")));
        QVERIFY(text->toPlainText().contains(QStringLiteral("Source")));
        QVERIFY(text->toPlainText().contains(QStringLiteral("Target")));
        QVERIFY(text->toPlainText().contains(QStringLiteral("source detail")));
        cancel->click();
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
        QVERIFY(!dialog.userConfirmed());
    }
    {
        McpTagMergeDialog dialog(summary);
        dialog.close();
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
        QVERIFY(!dialog.userConfirmed());
    }
    {
        McpTagMergeDialog dialog(summary);
        auto *confirm = dialog.findChild<QPushButton *>(QStringLiteral("McpTagMergeConfirm"));
        QVERIFY(confirm);
        confirm->click();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY(dialog.userConfirmed());
    }
}

void MainWindowSmokeTest::mcpTagMergeAsyncDialogPendingCancelDisconnectAndDowngrade()
{
    using namespace darkeye;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    SqliteConnection publicDatabase;
    SqliteConnection privateDatabase;
    QString error;
    QVERIFY2(publicDatabase.open(paths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(privateDatabase.open(paths.privateDatabase(), false, &error), qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(publicDatabase, DatabaseKind::Public, &error),
             qPrintable(error));
    QVERIFY2(SchemaManager::initializeEmptyDatabase(privateDatabase, DatabaseKind::Private, &error),
             qPrintable(error));
    ReferenceRepository references(publicDatabase.database());
    const auto target = references.createTag({.name = QStringLiteral("AsyncTarget")}, &error);
    TagRecord sourceTag;
    sourceTag.name = QStringLiteral("AsyncSource");
    sourceTag.aliases = {QStringLiteral("AsyncAlias")};
    const auto source = references.createTag(sourceTag, &error);
    const auto target2 = references.createTag({.name = QStringLiteral("AsyncTarget2")}, &error);
    const auto source2 = references.createTag({.name = QStringLiteral("AsyncSource2")}, &error);
    QVERIFY2(target && source && target2 && source2, qPrintable(error));
    McpTagController controller(publicDatabase.database(), paths);
    QVERIFY2(controller.setAccessTier(mcp::McpAccessTier::MergeRequest, &error), qPrintable(error));
    ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    DesktopRuntime runtime(publicDatabase.database(), privateDatabase.database(), paths);
    MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, runtime,
                      nullptr, &controller);
    const QString endpoint = controller.endpointFilePath();
    QString selfCheckError;
    const QString selfCheck = controller.testConnection(&selfCheckError);
    QVERIFY2(!selfCheck.isEmpty(), qPrintable(selfCheckError));
    QVERIFY(selfCheck.contains(QStringLiteral("连接正常")));
    const auto previewPlan = [&](qint64 sourceId, qint64 targetId) {
        const QJsonObject entry{
            {QStringLiteral("source_ids"), QJsonArray{QString::number(sourceId)}},
            {QStringLiteral("target_id"), QString::number(targetId)},
            {QStringLiteral("reason"), QStringLiteral("异步审核测试")},
            {QStringLiteral("relation"), QStringLiteral("equivalent")},
        };
        const auto preview = callMcpTool(
            endpoint, QStringLiteral("tag_merge_preview"),
            QJsonObject{{QStringLiteral("merges"), QJsonArray{entry}}});
        return preview->ok ? preview->result.value(QStringLiteral("plan_id")).toString()
                           : QString();
    };
    const auto statusOf = [&](const QString &requestId) -> QJsonObject {
        const auto status = callMcpTool(
            endpoint, QStringLiteral("tag_merge_status"),
            QJsonObject{{QStringLiteral("request_id"), requestId}});
        if (!status->ok) {
            qWarning().noquote() << "status failed" << status->errorCode << status->errorMessage;
            return {};
        }
        return status->result;
    };
    const auto statusValue = [&](qint64 tagId) {
        QSqlQuery query(publicDatabase.database());
        query.prepare(QStringLiteral("SELECT COALESCE(redirect_tag_id, 0) FROM tag WHERE tag_id=?"));
        query.addBindValue(tagId);
        return query.exec() && query.next() ? query.value(0).toLongLong() : 0;
    };

    // 1) Async pending review can be queried after the client connection is gone,
    // then cancelled without touching the database.
    QString planId = previewPlan(*source, *target);
    QVERIFY(!planId.isEmpty());
    auto applied = callMcpTool(
        endpoint, QStringLiteral("tag_merge_apply"),
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("async-cancel")}});
    QVERIFY2(applied->ok, qPrintable(applied->errorMessage));
    QCOMPARE(applied->result.value(QStringLiteral("status")).toString(), QStringLiteral("pending"));
    QVERIFY(applied->result.value(QStringLiteral("pending")).toBool());
    const QString operationId = applied->result.value(QStringLiteral("operation_id")).toString();
    const QString requestId = QStringLiteral("async-cancel");
    // LocalMcpClient in callMcpTool already disconnected after returning pending.
    QPointer<McpTagMergeDialog> dialog = window.findChild<McpTagMergeDialog *>();
    QTRY_VERIFY(dialog && dialog->isVisible());
    QJsonObject pendingStatus = statusOf(requestId);
    QCOMPARE(pendingStatus.value(QStringLiteral("status")).toString(), QStringLiteral("pending"));
    QCOMPARE(pendingStatus.value(QStringLiteral("operation_id")).toString(), operationId);
    QCOMPARE(statusValue(*source), 0);
    auto *cancel = dialog->findChild<QPushButton *>(QStringLiteral("McpTagMergeCancel"));
    QVERIFY(cancel);
    cancel->click();
    QTRY_VERIFY(!dialog || !dialog->isVisible());
    const QJsonObject cancelledStatus = statusOf(requestId);
    QCOMPARE(cancelledStatus.value(QStringLiteral("status")).toString(), QStringLiteral("rejected"));
    QCOMPARE(cancelledStatus.value(QStringLiteral("failure_code")).toString(),
             QStringLiteral("CANCELLED"));
    QCOMPARE(statusValue(*source), 0);

    // 2) A second pending request approved explicitly commits once with a backup.
    planId = previewPlan(*source, *target);
    QVERIFY(!planId.isEmpty());
    applied = callMcpTool(
        endpoint, QStringLiteral("tag_merge_apply"),
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("async-confirm")}});
    QVERIFY2(applied->ok, qPrintable(applied->errorMessage));
    QCOMPARE(applied->result.value(QStringLiteral("status")).toString(), QStringLiteral("pending"));
    dialog = window.findChild<McpTagMergeDialog *>();
    QTRY_VERIFY(dialog && dialog->isVisible());
    QCOMPARE(statusOf(QStringLiteral("async-confirm")).value(QStringLiteral("status")).toString(),
             QStringLiteral("pending"));
    auto *confirm = dialog->findChild<QPushButton *>(QStringLiteral("McpTagMergeConfirm"));
    QVERIFY(confirm);
    confirm->click();
    QTRY_VERIFY(!dialog || !dialog->isVisible());
    QJsonObject committedStatus;
    for (int attempt = 0; attempt < 100; ++attempt) {
        committedStatus = statusOf(QStringLiteral("async-confirm"));
        if (committedStatus.value(QStringLiteral("status")).toString() == QStringLiteral("committed"))
            break;
        QTest::qWait(10);
    }
    QCOMPARE(committedStatus.value(QStringLiteral("status")).toString(), QStringLiteral("committed"));
    QVERIFY(committedStatus.value(QStringLiteral("committed")).toBool());
    QCOMPARE(statusValue(*source), *target);

    // 3) Downgrading to read-only while pending cancels the unapproved request
    // immediately and keeps read-only query available.
    planId = previewPlan(*source2, *target2);
    QVERIFY(!planId.isEmpty());
    applied = callMcpTool(
        endpoint, QStringLiteral("tag_merge_apply"),
        QJsonObject{{QStringLiteral("plan_id"), planId},
                    {QStringLiteral("request_id"), QStringLiteral("async-downgrade")}});
    QVERIFY2(applied->ok, qPrintable(applied->errorMessage));
    QCOMPARE(applied->result.value(QStringLiteral("status")).toString(), QStringLiteral("pending"));
    dialog = window.findChild<McpTagMergeDialog *>();
    QTRY_VERIFY(dialog && dialog->isVisible());
    QVERIFY2(controller.setAccessTier(mcp::McpAccessTier::ReadOnly, &error), qPrintable(error));
    QTRY_VERIFY(!dialog || !dialog->isVisible());
    QCOMPARE(statusValue(*source2), 0);
    const auto readList = callMcpTool(controller.endpointFilePath(), QStringLiteral("tag_list"),
                                      QJsonObject{{QStringLiteral("limit"), 1}});
    QVERIFY2(readList->ok, qPrintable(readList->errorMessage));
    const QJsonArray downgradedHistory = controller.localTagMergeHistory();
    QJsonObject downgradedRecord;
    for (const QJsonValue &value : downgradedHistory) {
        if (value.toObject().value(QStringLiteral("request_id")).toString()
            == QStringLiteral("async-downgrade"))
            downgradedRecord = value.toObject();
    }
    QCOMPARE(downgradedRecord.value(QStringLiteral("status")).toString(), QStringLiteral("rejected"));
    QCOMPARE(downgradedRecord.value(QStringLiteral("failure_code")).toString(),
             QStringLiteral("DENIED"));
    // Upgrading again opens a fresh session where status remains queryable from
    // the persisted terminal journal, still without any write.
    QVERIFY2(controller.setAccessTier(mcp::McpAccessTier::MergeRequest, &error), qPrintable(error));
    const QJsonObject downgradedStatus = statusOf(QStringLiteral("async-downgrade"));
    QCOMPARE(downgradedStatus.value(QStringLiteral("status")).toString(), QStringLiteral("rejected"));
    QCOMPARE(downgradedStatus.value(QStringLiteral("failure_code")).toString(),
             QStringLiteral("DENIED"));
    QCOMPARE(statusValue(*source2), 0);
    controller.stop();
}

void MainWindowSmokeTest::registryChecksRoutesBeforeCreatingEditors()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        privateDatabase, darkeye::DatabaseKind::Private, &error));

    darkeye::WorkRepository works(publicDatabase.database());
    const auto deleted = works.insertSerial("REMOVED-001");
    const auto existing = works.insertSerial("EXISTS-001");
    QVERIFY(deleted && existing);
    QVERIFY(works.setDeleted(*deleted, true, &error));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(publicDatabase.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, windowRuntime);
    auto *registry = window.findChild<darkeye::PageRegistry *>();
    QVERIFY(registry);
    const auto pages = registry->workspaceCommandPages();
    QVERIFY(pages.contains("home"));
    QCOMPARE(pages.value("home"), registry->title("home"));
    QVERIFY(!pages.contains("help"));
    QVERIFY(!pages.contains("new_work"));
    QVERIFY(!pages.contains("work_edit"));
    QVERIFY(!registry->canRestore("new_work"));
    QVERIFY(!registry->canRestore("work_cover/1"));
    QVERIFY(registry->canRestore("work_edit/1"));
    QVERIFY(registry->canRestore("actress_detail/switch"));
    QVERIFY(registry->canRestore("actress_detail/1/tab"));
    QCOMPARE(registry->resolve("search/a%2Fb").query, QStringLiteral("a/b"));
    for (const auto route : {"unknown", "home/", "work_edit/0", "work_edit/-1", "work_edit/1/x",
                             "actress_detail/switch/x", "tag/no", "search/", "director/test"}) {
        QVERIFY2(!registry->canRestore(route), route);
        QVERIFY2(!registry->create(route, 0), route);
    }
    QVERIFY(!registry->create("work_edit", 0));
    QVERIFY(!registry->create("unknown_page", 0));
    QVERIFY(!registry->create(QStringLiteral("work_edit/%1").arg(*deleted), 0));
    const auto base = QStringLiteral("actress_detail");
    registry->rememberWorkspaceRedirect(base, 81, 82);
    QCOMPARE(registry->resolve("actress_detail/81/tab").name, QStringLiteral("actress_detail/82/tab"));

    // Lookup failure must not be mistaken for a confirmed missing source ID.
    QSqlQuery sql(publicDatabase.database());
    QVERIFY(sql.exec("ALTER TABLE actress RENAME TO unavailable_actress"));
    QCOMPARE(registry->resolve("actress_detail/81/tab").name, QStringLiteral("actress_detail/81/tab"));
    QVERIFY(sql.exec("ALTER TABLE work_fanart RENAME TO unavailable_fanart"));
    QVERIFY(!registry->create(QStringLiteral("work_edit/%1").arg(*existing), 0));
}

void MainWindowSmokeTest::workspaceChangesRefreshAllShelvesAndGraph()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        privateDatabase, darkeye::DatabaseKind::Private, &error));

    darkeye::ReferenceRepository references(publicDatabase.database());
    const auto sourceTag = references.createTag({.name = QStringLiteral("Source")}, &error);
    const auto targetTag = references.createTag({.name = QStringLiteral("Target")}, &error);
    QVERIFY(sourceTag && targetTag);
    darkeye::WorkRepository works(publicDatabase.database());
    darkeye::Work first, second, untagged;
    first.serialNumber = QStringLiteral("REFRESH-101");
    second.serialNumber = QStringLiteral("REFRESH-102");
    untagged.serialNumber = QStringLiteral("REFRESH-103");
    const auto firstId = works.insertComplete(first, {}, {}, {*sourceTag}, &error);
    const auto secondId = works.insertComplete(second, {}, {}, {*targetTag}, &error);
    const auto untaggedId = works.insertComplete(untagged, {}, {}, {}, &error);
    QVERIFY(firstId && secondId && untaggedId);

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime runtime(publicDatabase.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, runtime);
    QVERIFY(!window.findChild<darkeye::graph::GraphManager *>());
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>();
    auto *graph = &runtime.graph;
    QVERIFY(search && workspace && graph);
    QVERIFY(graph->initialize(&error));
    auto *pane = workspace->rootPane();
    search->openRequested(QStringLiteral("shelf"));
    auto *shelf = qobject_cast<darkeye::ShelfPage *>(pane->contentWidget(QStringLiteral("shelf")));
    const QString categoryRoute = QStringLiteral("tag/%1").arg(*sourceTag);
    search->openRequested(categoryRoute);
    auto *category = qobject_cast<darkeye::ShelfPage *>(pane->contentWidget(categoryRoute));
    QVERIFY(shelf && category);
    shelf->initialize();
    auto *shelfTags = window.findChild<darkeye::WorkFilter *>()->findChild<darkeye::WorkTagSelector *>();
    QVERIFY(shelfTags);
    shelfTags->clearSelection();
    QTRY_COMPARE(shelf->filteredWorkIds(), (QSet<qint64>{*firstId, *secondId, *untaggedId}));
    QCOMPARE(category->filteredWorkIds(), QSet<qint64>{*firstId});

    window.setFixedSize(1280, 800);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *view = category->findChild<darkeye::DvdShelfView *>();
    QVERIFY(view);
    auto *scene = view->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    auto *heart = view->findChild<QToolButton *>(QStringLiteral("ShelfCoverFavorite"));
    QVERIFY(scene && heart);
    QVERIFY(view->openWork(*firstId));
    QTRY_VERIFY(scene->isFullyExpanded());
    QSignalSpy stateChanges(scene, &darkeye::dvd_scene::DvdSceneWidget::stateChanged);
    QSignalSpy favoriteUpdates(graph, &darkeye::graph::GraphManager::presentationChanged);
    darkeye::PrivateRepository favorites(privateDatabase.database());
    for (const bool favorite : {true, false}) {
        heart->click();
        QTRY_VERIFY(!favoriteUpdates.isEmpty());
        favoriteUpdates.clear();
        QCOMPARE(favorites.isFavoriteWork(*firstId, &error), favorite);
        QCOMPARE(view->expandedWorkFavorited(), favorite);
        QCOMPARE(view->currentWorkId(), *firstId);
        QVERIFY(scene->isFullyExpanded());
        QVERIFY(stateChanges.isEmpty());
    }

    search->openRequested(QStringLiteral("manage_tags"));
    auto *tags = qobject_cast<darkeye::TagManagementWidget *>(pane->contentWidget(QStringLiteral("manage_tags")));
    QVERIFY(tags);
    QSignalSpy graphUpdates(graph, &darkeye::graph::GraphManager::graphChanged);
    QVERIFY(references.redirectTag(*sourceTag, *targetTag, &error));
    QTRY_COMPARE(category->filteredWorkIds(), (QSet<qint64>{*firstId, *secondId}));
    QCOMPARE(graphUpdates.size(), 0); // Tag filters change the selection, not the topology.

    const auto coverName = QStringLiteral("alternate.jpg");
    const auto coverPath = QDir(paths.workCoverDirectory()).filePath(coverName);
    auto current = works.findById(*firstId);
    QVERIFY(current);
    QImage replacement(100, 120, QImage::Format_RGB32);
    replacement.fill(Qt::red);
    QVERIFY(darkeye::saveAlternateCover(paths.publicDatabase(), paths.workCoverDirectory(),
                                        *current, coverName, replacement, &error));
    QTRY_COMPARE(favoriteUpdates.size(), 1);
    const auto sceneHasCover = [&] {
        for (const auto &item : scene->items())
            if (item.stableId == QString::number(*firstId)) return item.alternateCoverPath == coverPath;
        return false;
    };
    QTRY_VERIFY(sceneHasCover());
    QTRY_VERIFY(scene->cachedCoverBytes() > 0);
    const auto previousBytes = scene->cachedCoverBytes();
    current->image2Url = coverName;
    replacement = QImage(180, 210, QImage::Format_RGB32);
    replacement.fill(Qt::blue);
    QVERIFY(darkeye::saveAlternateCover(paths.publicDatabase(), paths.workCoverDirectory(),
                                        *current, coverName, replacement, &error));
    QTRY_COMPARE(favoriteUpdates.size(), 2);
    QTRY_VERIFY(scene->cachedCoverBytes() > previousBytes);
    QCOMPARE(graphUpdates.size(), 0);
    QVERIFY(!graph->isStale());

    search->openRequested(QStringLiteral("manage_records"));
    auto *management = pane->contentWidget(QStringLiteral("manage_records"));
    QVERIFY(management);
    auto *records = management->findChild<QSqlTableModel *>();
    QVERIFY(records);
    QVERIFY(favorites.addLoveMakingRecord("2026-01-01", 3, {}));
    QTRY_COMPARE(records->rowCount(), 1);
    const auto draft = records->index(0, records->fieldIndex("rating"));
    QVERIFY(records->setData(draft, 4));
    QVERIFY(favorites.addLoveMakingRecord("2026-01-02", 2, {}));
    QCoreApplication::processEvents();
    QVERIFY(records->isDirty(draft));
    QCOMPARE(draft.data().toInt(), 4);
    records->revertAll();

    // A committed deletion reaches both shelves and the graph without a page signal.
    QVERIFY(works.setDeleted(*firstId, true, &error));
    QTRY_COMPARE(category->filteredWorkIds(), QSet<qint64>{*secondId});
    QCOMPARE(shelf->filteredWorkIds(), (QSet<qint64>{*secondId, *untaggedId}));
    QTRY_VERIFY(!graph->store().containsNode(QStringLiteral("w%1").arg(*firstId)));
}

void MainWindowSmokeTest::tagManagementWorkspaceRestoresDockedPanels()
{
    using namespace darkeye;
    using namespace darkeye::myads;

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    SqliteConnection database;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(SchemaManager::initializeEmptyDatabase(database, DatabaseKind::Public, &error));
    ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    const QString tagsId = QStringLiteral("tags");
    const QString detailsId = QStringLiteral("details");
    const QString aliasesId = QStringLiteral("aliases");
    {
        TagManagementWidget page(database.database(), themes, paths);
        page.initialize();
        auto *workspace = page.findChild<WorkspaceWidget *>();
        QVERIFY(workspace);
        for (const QString &id : {tagsId, detailsId, aliasesId, QStringLiteral("preview"),
                                  QStringLiteral("batch"), QStringLiteral("types")})
        {
            const auto *pane = workspace->findPaneByContentId(id);
            QVERIFY(pane);
            QVERIFY(!pane->isContentCloseable(id));
        }
        auto *details = workspace->findPaneByContentId(detailsId);
        auto *tags = workspace->findPaneByContentId(tagsId);
        auto *input = page.findChild<QLineEdit *>(QStringLiteral("TagDetailInput"));
        QVERIFY(input);
        input->setText(QStringLiteral("Unsaved edit"));
        QVERIFY(workspace->moveContent(details->paneId(), detailsId, tags->paneId(), DropZone::Center));
        QCOMPARE(tags->contentWidget(detailsId)->findChild<QLineEdit *>(QStringLiteral("TagDetailInput")), input);
        QCOMPARE(input->text(), QStringLiteral("Unsaved edit"));
        QVERIFY(workspace->moveContent(tags->paneId(), detailsId, tags->paneId(), DropZone::Bottom));
        QVERIFY(workspace->findPaneByContentId(detailsId) != tags);
    }
    QVERIFY(QFileInfo::exists(paths.tagManagementWorkspaceLayoutFile()));

    TagManagementWidget reopened(database.database(), themes, paths);
    reopened.initialize();
    const auto *workspace = reopened.findChild<WorkspaceWidget *>();
    QVERIFY(workspace);
    const auto *details = workspace->findPaneByContentId(detailsId);
    QVERIFY(details);
    QVERIFY(details != workspace->findPaneByContentId(tagsId));
    QVERIFY(details != workspace->findPaneByContentId(aliasesId));
    QCOMPARE(details->contentIds(), QStringList{detailsId});
}

void MainWindowSmokeTest::tagManagementSwitchesBetweenEditingAndBatchColor()
{
    using namespace darkeye;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    SqliteConnection database;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(SchemaManager::initializeEmptyDatabase(database, DatabaseKind::Public, &error));
    ReferenceRepository repository(database.database());
    const auto first = repository.createTag({.name = QStringLiteral("First")}, &error);
    const auto second = repository.createTag({.name = QStringLiteral("Second")}, &error);
    const auto third = repository.createTag({.name = QStringLiteral("Third")}, &error);
    QVERIFY(first && second && third);
    QHash<qint64, TagRecord> originalTags;
    for (const auto &record : repository.listTags(&error))
        originalTags.insert(record.id, record);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    TagManagementWidget page(database.database(), themes, paths);
    page.initialize();
    auto *selector = page.findChild<WorkTagSelector *>();
    auto *detail = page.findChild<QLineEdit *>(QStringLiteral("TagDetailInput"));
    auto *aliases = page.findChild<QTableWidget *>(QStringLiteral("TagAliasTable"));
    auto *save = page.findChild<QPushButton *>(QStringLiteral("TagSaveButton"));
    auto *batch = page.findChild<QPushButton *>(QStringLiteral("TagBatchColorButton"));
    auto *picker = page.findChild<ColorPicker *>(QStringLiteral("TagBatchColorPicker"));
    QVERIFY(selector && detail && aliases && save && batch && picker);
    QVERIFY(!save->isEnabled());
    QVERIFY(!batch->isEnabled());

    selector->setSelectedIds({*first});
    QVERIFY(save->isEnabled());
    QVERIFY(!batch->isEnabled());
    detail->setText(QStringLiteral("Pending edit"));
    const QList<qint64> selected{*first, *second};
    selector->setSelectedIds(selected);
    QVERIFY(!detail->isEnabled());
    QVERIFY(!aliases->isEnabled());
    QVERIFY(!save->isEnabled());
    QVERIFY(batch->isEnabled());
    picker->setColor(QStringLiteral("#2468ac"));
    const QString color = picker->color();
    batch->click();
    QCOMPARE(selector->selectedIds(), selected);
    QVERIFY(batch->isEnabled());

    auto records = repository.listTags(&error);
    QCOMPARE(records.size(), originalTags.size());
    for (const auto &record : records)
    {
        const auto original = originalTags.value(record.id);
        QCOMPARE(record.color, selected.contains(record.id) ? color : original.color);
        QCOMPARE(record.detail, original.detail);
    }

    selector->setSelectedIds({*first});
    QVERIFY(save->isEnabled());
    QVERIFY(aliases->isEnabled());
    QVERIFY(!batch->isEnabled());
    QCOMPARE(detail->text(), QStringLiteral("Pending edit"));
    save->click();
    records = repository.listTags(&error);
    QCOMPARE(records.size(), originalTags.size());
    for (const auto &record : records)
    {
        const auto original = originalTags.value(record.id);
        QCOMPARE(record.color, selected.contains(record.id) ? color : original.color);
        QCOMPARE(record.detail, record.id == *first ? QStringLiteral("Pending edit") : original.detail);
    }

    selector->setSelectedIds(selected);
    selector->clearSelection();
    QVERIFY(detail->text().isEmpty());
    QVERIFY(!save->isEnabled());
    QVERIFY(!batch->isEnabled());
}

void MainWindowSmokeTest::summarySearchKeyboardNavigation_data()
{
    QTest::addColumn<int>("key");
    QTest::newRow("return") << int(Qt::Key_Return);
    QTest::newRow("enter") << int(Qt::Key_Enter);
}

void MainWindowSmokeTest::summarySearchKeyboardNavigation()
{
    QFETCH(int, key);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &errorMessage),
             qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &errorMessage), qPrintable(errorMessage));
    darkeye::WorkRepository repository(connection.database());
    for (int i = 1; i <= 3; ++i)
    {
        darkeye::Work work;
        work.serialNumber = QStringLiteral("SEARCH-00%1").arg(i);
        QVERIFY2(repository.insertComplete(work, {}, {}, {}, &errorMessage).has_value(),
                 qPrintable(errorMessage));
    }

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::SummaryQueryWidget widget(connection.database(), themes);
    widget.initialize();
    auto *search = widget.findChild<QLineEdit *>();
    auto *table = widget.findChild<QTableView *>();
    QVERIFY(search != nullptr);
    QVERIFY(table != nullptr);
    QCOMPARE(table->selectionMode(), QAbstractItemView::SingleSelection);
    QPushButton *previous = nullptr;
    QPushButton *next = nullptr;
    for (auto *button : widget.findChildren<QPushButton *>())
    {
        if (button->accessibleName() == QStringLiteral("上一个搜索结果")) previous = button;
        if (button->accessibleName() == QStringLiteral("下一个搜索结果")) next = button;
    }
    QVERIFY(previous != nullptr);
    QVERIFY(next != nullptr);
    search->setText(QStringLiteral("SEARCH"));
    QCOMPARE(table->currentIndex().row(), 0);
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    QTest::keyClick(search, Qt::Key(key));
    QCOMPARE(table->currentIndex().row(), 1);
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    QTest::keyClick(search, Qt::Key(key), Qt::ShiftModifier);
    QCOMPARE(table->currentIndex().row(), 0);
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    QTest::keyClick(search, Qt::Key(key), Qt::ShiftModifier);
    QCOMPARE(table->currentIndex().row(), 2);
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    QTest::keyClick(search, Qt::Key(key));
    QCOMPARE(table->currentIndex().row(), 0);
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    previous->click();
    QCOMPARE(table->currentIndex().row(), 2);
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    next->click();
    QCOMPARE(table->currentIndex().row(), 0);
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    QTest::keyClick(search, Qt::Key(key), Qt::ControlModifier);
    QCOMPARE(table->currentIndex().row(), 0);
    search->setText(QStringLiteral("missing"));
    QVERIFY(!previous->isEnabled());
    QVERIFY(!next->isEnabled());
    QTest::keyClick(search, Qt::Key(key));
    QTest::keyClick(search, Qt::Key(key), Qt::ShiftModifier);
    search->clear();
    QVERIFY(!previous->isEnabled());
    QVERIFY(!next->isEnabled());
}

void MainWindowSmokeTest::summarySearchModesAndSorting()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &errorMessage),
             qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Public, &errorMessage), qPrintable(errorMessage));
    darkeye::WorkRepository works(connection.database());
    for (const QString &serial : {QStringLiteral("ALPHA-001"), QStringLiteral("ALPHA-002"),
                                  QStringLiteral("BETA-003")})
    {
        darkeye::Work work;
        work.serialNumber = serial;
        QVERIFY2(works.insertComplete(work, {}, {}, {}, &errorMessage).has_value(),
                 qPrintable(errorMessage));
    }
    darkeye::PersonRepository people(connection.database());
    QVERIFY2(people.create(darkeye::PersonKind::Actress, QStringLiteral("ACT-ONE"),
                           QStringLiteral("ACT-ONE"), &errorMessage).has_value(), qPrintable(errorMessage));
    QVERIFY2(people.create(darkeye::PersonKind::Actress, QStringLiteral("ACT-TWO"),
                           QStringLiteral("ACT-TWO"), &errorMessage).has_value(), qPrintable(errorMessage));
    QVERIFY2(people.create(darkeye::PersonKind::Actor, QStringLiteral("ACTOR-ONE"),
                           QStringLiteral("ACTOR-ONE"), &errorMessage).has_value(), qPrintable(errorMessage));
    QVERIFY2(people.create(darkeye::PersonKind::Actor, QStringLiteral("ACTOR-TWO"),
                           QStringLiteral("ACTOR-TWO"), &errorMessage).has_value(), qPrintable(errorMessage));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::SummaryQueryWidget widget(connection.database(), themes);
    widget.initialize();
    auto *queryType = widget.findChild<QComboBox *>();
    auto *table = widget.findChild<QTableView *>();
    auto *bar = widget.findChild<darkeye::ModelSearchBar *>();
    QVERIFY(queryType && table && bar);
    auto *search = bar->input();
    auto *result = bar->findChild<QLabel *>();
    QVERIFY(search && result);
    const auto currentRowMatches = [table](const QString &needle) {
        const int row = table->currentIndex().row();
        if (row < 0) return false;
        for (int column = 0; column < table->model()->columnCount(); ++column)
            if (table->model()->index(row, column).data().toString()
                    .contains(needle, Qt::CaseInsensitive))
                return true;
        return false;
    };

    QCOMPARE(table->model()->rowCount(), 3);
    search->setText(QStringLiteral("alpha"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/2"));
    QVERIFY(currentRowMatches(QStringLiteral("ALPHA")));
    search->setText(QStringLiteral("absent"));
    QCOMPARE(result->text(), QStringLiteral("无搜索结果"));
    search->clear();
    QCOMPARE(result->text(), QStringLiteral("无搜索结果"));

    search->setText(QStringLiteral("ALPHA"));
    table->sortByColumn(2, Qt::DescendingOrder);
    QCOMPARE(result->text(), QStringLiteral("结果 1/2"));
    QVERIFY(currentRowMatches(QStringLiteral("ALPHA")));
    const int firstRow = table->currentIndex().row();
    QTest::keyClick(search, Qt::Key_Return);
    QVERIFY(table->currentIndex().row() != firstRow);
    QVERIFY(currentRowMatches(QStringLiteral("ALPHA")));
    search->setText(QStringLiteral("BETA"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/1"));
    QVERIFY(currentRowMatches(QStringLiteral("BETA")));

    search->clear();
    queryType->setCurrentIndex(1);
    QCOMPARE(table->model()->rowCount(), 2);
    search->setText(QStringLiteral("ACT-ONE"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/1"));
    QVERIFY(currentRowMatches(QStringLiteral("ACT-ONE")));
    queryType->setCurrentIndex(2);
    QCOMPARE(table->model()->rowCount(), 2);
    QCOMPARE(result->text(), QStringLiteral("无搜索结果"));
    search->setText(QStringLiteral("ACTOR-TWO"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/1"));
    QVERIFY(currentRowMatches(QStringLiteral("ACTOR-TWO")));

    queryType->setCurrentIndex(0);
    search->setText(QStringLiteral("ALPHA"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/2"));
    QSqlQuery update(connection.database());
    QVERIFY(update.exec(QStringLiteral(
        "UPDATE work SET serial_number='GAMMA-009' WHERE serial_number='ALPHA-002'")));
    widget.refresh();
    QCOMPARE(result->text(), QStringLiteral("结果 1/1"));
    QVERIFY(currentRowMatches(QStringLiteral("ALPHA")));
}

void MainWindowSmokeTest::dataQualityScansActiveDatabase()
{
    QTemporaryDir directory;
    const darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(paths.publicDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery sql(connection.database());
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO maker(jp_name) VALUES ('QualityFixtureMaker')")));
    const auto makerId = sql.lastInsertId();
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO label(jp_name) VALUES ('QualityFixtureLabel')")));
    const auto labelId = sql.lastInsertId();
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO series(jp_name) VALUES ('QualityFixtureSeries')")));
    const auto seriesId = sql.lastInsertId();
    QVERIFY2(sql.exec(QStringLiteral(
        "INSERT INTO work(work_id, serial_number, jp_title, release_date, runtime, image_url, image2_url, is_deleted) VALUES "
        "(1,'COMPLETE-001','Title','2024-02-29',120,'cover.jpg','cover-directory.jpg',0), "
        "(2,'MISSING-002',NULL,'2024-02-30',0,'https://example.test/cover.jpg','missing.jpg',0), "
        "(3,'TRASH-003',NULL,NULL,0,NULL,NULL,1)")), qPrintable(sql.lastError().text()));
    QVERIFY(sql.prepare(QStringLiteral(
        "UPDATE work SET director='Director', jp_story='Story', maker_id=?, label_id=?, series_id=? WHERE work_id=1")));
    sql.addBindValue(makerId);
    sql.addBindValue(labelId);
    sql.addBindValue(seriesId);
    QVERIFY2(sql.exec(), qPrintable(sql.lastError().text()));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_fanart(work_id, position, local_file) VALUES (1,0,'first.jpg')")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES('QualityFixtureUncategorized')")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES (1,last_insert_rowid())")));
    QVERIFY(sql.exec(QStringLiteral(
        "INSERT INTO tag(tag_name, redirect_tag_id) "
        "SELECT 'QualityFixtureAlias', tag_id FROM tag WHERE tag_name='QualityFixtureUncategorized'")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO actress(actress_id) VALUES(1),(2)")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO actress_name(actress_id, jp) VALUES(1,'Same'),(2,'same')")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_actress_relation(work_id, actress_id) VALUES(1,1),(3,2)")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO actor(actor_id) VALUES(1)")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_actor_relation(work_id, actor_id) VALUES(1,1)")));
    QVERIFY(QDir(paths.workCoverDirectory()).mkdir(QStringLiteral("cover-directory.jpg")));
    QFile cover(QDir(paths.workCoverDirectory()).filePath(QStringLiteral("cover.jpg")));
    QVERIFY(cover.open(QIODevice::WriteOnly));
    cover.close();

    darkeye::DataQualityWidget widget(connection.database(), paths.workCoverDirectory(), paths.fanartDirectory());
    widget.resize(850, 600);
    widget.show();
    auto *issues = widget.findChild<QListWidget *>(QStringLiteral("DataQualityIssues"));
    auto *details = widget.findChild<QTableWidget *>(QStringLiteral("DataQualityDetails"));
    QVERIFY(issues && details);
    const auto metric = [&widget](const QString &name) {
        for (auto *value : widget.findChildren<QLabel *>())
            if (value->accessibleName() == name)
                return value->text();
        return QString();
    };
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("50.0%"));
    QCOMPARE(metric(QStringLiteral("封面完整度")), QStringLiteral("50.0%"));
    QCOMPARE(metric(QStringLiteral("待确认实体")), QStringLiteral("2"));
    QCOMPARE(widget.findChildren<QFrame *>(QStringLiteral("DataQualityMetric")).size(), 3);
    QVERIFY(issues->findItems(QStringLiteral("作品发行日期冲突"), Qt::MatchStartsWith).isEmpty());
    for (const auto *removed : {"发行日期缺失或无效", "作品标题缺失", "作品时长缺失", "图片资源缺失"})
        QVERIFY(issues->findItems(QString::fromUtf8(removed), Qt::MatchStartsWith).isEmpty());

    const auto fieldCell = [&widget](const QString &key) {
        return widget.findChild<QWidget *>(QStringLiteral("DataQualityField_%1").arg(key));
    };
    const auto fieldValue = [&fieldCell](const QString &key) {
        auto *cell = fieldCell(key);
        auto *value = cell ? cell->findChild<QLabel *>(QStringLiteral("DataQualityFieldValue")) : nullptr;
        return value ? value->text() : QString();
    };
    QVERIFY(fieldCell(QStringLiteral("cover")));
    QCOMPARE(fieldCell(QStringLiteral("cover"))->property("filledCount").toLongLong(), 1);
    QCOMPARE(fieldCell(QStringLiteral("cover"))->property("totalCount").toLongLong(), 2);
    QVERIFY(fieldCell(QStringLiteral("cover"))->toolTip().contains(QStringLiteral("1 / 2")));
    auto *coverBar = fieldCell(QStringLiteral("cover"))->findChild<QProgressBar *>(QStringLiteral("DesignProgressBar"));
    QVERIFY(coverBar);
    QCOMPARE(coverBar->value(), 500);
    QCOMPARE(fieldValue(QStringLiteral("cover")), QStringLiteral("50.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cn_title")), QStringLiteral("0.0%"));
    QCOMPARE(fieldValue(QStringLiteral("jp_title")), QStringLiteral("50.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cn_story")), QStringLiteral("0.0%"));
    QCOMPARE(fieldValue(QStringLiteral("fanart")), QStringLiteral("50.0%"));
    QCOMPARE(fieldValue(QStringLiteral("runtime")), QStringLiteral("50.0%"));

    const auto showIssue = [issues](const QString &title) {
        const auto matching = issues->findItems(title, Qt::MatchStartsWith);
        QCOMPARE(matching.size(), 1);
        issues->setCurrentItem(matching.first());
    };
    showIssue(QStringLiteral("未完整信息"));
    QCOMPARE(details->rowCount(), 1);
    QCOMPARE(details->horizontalHeaderItem(0)->text(), QStringLiteral("番号"));
    QCOMPARE(details->horizontalHeaderItem(1)->text(), QStringLiteral("完整度"));
    QCOMPARE(details->item(0, 0)->text(), QStringLiteral("MISSING-002"));
    QCOMPARE(details->item(0, 1)->text(), QStringLiteral("0000000000000"));
    QSignalSpy workRequested(&widget, &darkeye::DataQualityWidget::workRequested);
    details->cellActivated(0, 1);
    QCOMPARE(workRequested.size(), 1);
    QCOMPARE(workRequested.first().first().toLongLong(), 2);

    QPushButton *editButton = nullptr;
    for (auto *button : widget.findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("编辑所选记录"))
            editButton = button;
    }
    QVERIFY(editButton);
    auto *coverCard = qobject_cast<QPushButton *>(fieldCell(QStringLiteral("cover")));
    QVERIFY(coverCard);
    QVERIFY(coverCard->layout());
    QVERIFY(coverCard->sizeHint().height() >= coverCard->layout()->sizeHint().height());
    coverCard->click();
    QVERIFY(coverCard->isChecked());
    QCOMPARE(issues->currentRow(), -1);
    QCOMPARE(details->horizontalHeaderItem(0)->text(), QStringLiteral("番号"));
    QCOMPARE(details->horizontalHeaderItem(1)->text(), QStringLiteral("缺失情况"));
    QCOMPARE(details->rowCount(), 1);
    QCOMPARE(details->item(0, 0)->text(), QStringLiteral("MISSING-002"));
    QCOMPARE(details->item(0, 1)->text(), QStringLiteral("缺少本地封面"));
    QVERIFY(!details->isSortingEnabled());
    QVERIFY(!editButton->isEnabled());
    details->selectRow(0);
    QVERIFY(editButton->isEnabled());
    editButton->click();
    QCOMPARE(workRequested.size(), 2);
    QCOMPARE(workRequested.last().at(0).toLongLong(), 2);
    QCOMPARE(workRequested.last().at(1).toString(), QStringLiteral("cover"));

    showIssue(QStringLiteral("疑似重复人物"));
    QVERIFY(!coverCard->isChecked());
    QCOMPARE(issues->currentRow(), 0);
    QCOMPARE(details->horizontalHeaderItem(1)->text(), QStringLiteral("问题详情"));
    QVERIFY(!details->isSortingEnabled());
    QCOMPARE(details->rowCount(), 2);
    showIssue(QStringLiteral("未归类标签"));
    QCOMPARE(details->findItems(QStringLiteral("QualityFixtureUncategorized"), Qt::MatchExactly).size(), 1);
    QVERIFY(details->findItems(QStringLiteral("QualityFixtureAlias"), Qt::MatchExactly).isEmpty());
    showIssue(QStringLiteral("未关联作品的人物"));
    QCOMPARE(details->rowCount(), 1);
    QVERIFY(details->item(0, 0)->text().endsWith(QStringLiteral("(#2)")));
    QVERIFY(sql.exec(QStringLiteral("UPDATE work SET runtime=90 WHERE work_id=2")));
    QCOMPARE(sql.numRowsAffected(), 1);
    QTRY_VERIFY(details->isVisible());
    widget.invalidate();
    QCOMPARE(fieldValue(QStringLiteral("runtime")), QStringLiteral("100.0%"));
    QCOMPARE(details->rowCount(), 1);

    QVERIFY(sql.exec(QStringLiteral("UPDATE work SET jp_title='   ', cn_title='Translated title' WHERE work_id=1")));
    widget.invalidate();
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("0.0%"));
    QCOMPARE(metric(QStringLiteral("封面完整度")), QStringLiteral("50.0%"));
    QCOMPARE(fieldValue(QStringLiteral("jp_title")), QStringLiteral("0.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cn_title")), QStringLiteral("50.0%"));
    QCOMPARE(coverBar->value(), 500);
    auto *cnTitleCard = qobject_cast<QPushButton *>(fieldCell(QStringLiteral("cn_title")));
    QVERIFY(cnTitleCard);
    cnTitleCard->click();
    QCOMPARE(details->rowCount(), 1);
    QCOMPARE(details->item(0, 0)->text(), QStringLiteral("MISSING-002"));
    QCOMPARE(details->item(0, 1)->text(), QStringLiteral("未填写中文标题"));
    showIssue(QStringLiteral("未完整信息"));
    QCOMPARE(details->rowCount(), 2);
    QVERIFY(details->isSortingEnabled());
    QCOMPARE(details->horizontalHeader()->sortIndicatorSection(), 1);
    QCOMPARE(details->horizontalHeader()->sortIndicatorOrder(), Qt::DescendingOrder);
    QCOMPARE(details->item(0, 1)->text(), QStringLiteral("0000010000000"));
    QCOMPARE(details->item(1, 1)->text(), QStringLiteral("1111111011111"));
    details->cellActivated(0, 1);
    QCOMPARE(workRequested.size(), 3);
    QCOMPARE(workRequested.last().first().toLongLong(), 2);
    details->sortItems(1, Qt::AscendingOrder);
    QCOMPARE(details->horizontalHeader()->sortIndicatorOrder(), Qt::AscendingOrder);
    QCOMPARE(details->item(0, 1)->text(), QStringLiteral("1111111011111"));
    QCOMPARE(details->item(1, 1)->text(), QStringLiteral("0000010000000"));
    details->cellActivated(0, 1);
    QCOMPARE(workRequested.size(), 4);
    QCOMPARE(workRequested.last().first().toLongLong(), 1);

    QVERIFY(sql.exec(QStringLiteral("UPDATE work SET jp_title='Title' WHERE work_id=1")));
    QVERIFY(cover.remove());
    widget.invalidate();
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("0.0%"));
    QCOMPARE(metric(QStringLiteral("封面完整度")), QStringLiteral("0.0%"));
    QCOMPARE(fieldValue(QStringLiteral("jp_title")), QStringLiteral("50.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cover")), QStringLiteral("0.0%"));
    QCOMPARE(coverBar->value(), 0);
}

void MainWindowSmokeTest::dataQualityFieldMetadataDrivesHintsAndRoutes()
{
    struct ExpectedField {
        const char *key;
        const char *label;
        const char *detail;
        const char *focus;
        bool counted;
    };
    const std::array expected{
        ExpectedField{"cover", "封面", "缺少本地封面", "cover", true},
        ExpectedField{"actress", "女优", "未关联女优", "WorkActressSelector", true},
        ExpectedField{"actor", "男优", "未关联男优", "WorkActorSelector", true},
        ExpectedField{"director", "导演", "未填写导演", "WorkDirectorInput", true},
        ExpectedField{"release_date", "发售日", "发行日期缺失或无效", "WorkReleaseDateInput", true},
        ExpectedField{"runtime", "时长", "时长未填写或无效", "WorkRuntimeInput", true},
        ExpectedField{"tag", "标签", "未关联标签", "WorkTagSelector", true},
        ExpectedField{"cn_title", "中文标题", "未填写中文标题", "WorkChineseTitleInput", false},
        ExpectedField{"jp_title", "日文标题", "未填写日文标题", "WorkJapaneseTitleInput", true},
        ExpectedField{"cn_story", "中文简介", "未填写中文简介", "WorkChineseStoryInput", false},
        ExpectedField{"jp_story", "日文简介", "未填写日文简介", "WorkJapaneseStoryInput", true},
        ExpectedField{"maker", "片商", "未关联片商", "WorkMakerInput", true},
        ExpectedField{"label", "厂牌", "未关联厂牌", "WorkLabelInput", true},
        ExpectedField{"series", "系列", "未关联系列", "WorkSeriesInput", true},
        ExpectedField{"fanart", "剧照", "缺少剧照", "fanart", true},
    };
    const auto &metadata = darkeye::workCompletenessFields();
    QCOMPARE(metadata.size(), qsizetype(expected.size()));
    int countedFields = 0;
    for (qsizetype index = 0; index < metadata.size(); ++index) {
        const auto &field = metadata.at(index);
        QCOMPARE(field.key, QString::fromUtf8(expected[index].key));
        QCOMPARE(field.label, QString::fromUtf8(expected[index].label));
        QCOMPARE(field.missingDetail, QString::fromUtf8(expected[index].detail));
        QCOMPARE(field.editFocus, QString::fromUtf8(expected[index].focus));
        QCOMPARE(field.countedInSummary, expected[index].counted);
        if (field.countedInSummary)
            ++countedFields;
        QCOMPARE(darkeye::workCompletenessKeys().at(index), field.key);
        QCOMPARE(darkeye::workCompletenessLabels().at(index), field.label);
    }
    QCOMPARE(countedFields, 13);
    QCOMPARE(darkeye::workCompletenessKeys().size(), 15);
    QCOMPARE(darkeye::workCompletenessLabels().size(), 15);

    QTemporaryDir directory;
    const darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(paths.publicDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public, &error));
    QSqlQuery sql(connection.database());
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO maker(jp_name) VALUES ('MetaMaker')")));
    const auto makerId = sql.lastInsertId().toLongLong();
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO label(jp_name) VALUES ('MetaLabel')")));
    const auto labelId = sql.lastInsertId().toLongLong();
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO series(jp_name) VALUES ('MetaSeries')")));
    const auto seriesId = sql.lastInsertId().toLongLong();
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO tag(tag_name) VALUES ('MetaTag')")));
    const auto tagId = sql.lastInsertId().toLongLong();
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO actress(actress_id) VALUES (1)")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO actor(actor_id) VALUES (1)")));
    QVERIFY2(sql.exec(QStringLiteral(
                 "INSERT INTO work(work_id, serial_number, cn_title, jp_title, cn_story, jp_story, "
                 "director, release_date, runtime, image_url, image2_url, maker_id, label_id, series_id, is_deleted) "
                 "VALUES (1, 'META-001', '中文标题', 'Title', '中文简介', 'Story', "
                 "'Director', '2024-02-29', 120, 'cover.jpg', 'alt.jpg', %1, %2, %3, 0)")
                 .arg(makerId).arg(labelId).arg(seriesId)),
             qPrintable(sql.lastError().text()));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_actress_relation(work_id, actress_id) VALUES (1,1)")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_actor_relation(work_id, actor_id) VALUES (1,1)")));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES (1,%1)").arg(tagId)));
    QVERIFY(sql.exec(QStringLiteral("INSERT INTO work_fanart(work_id, position, local_file) VALUES (1,0,'first.jpg')")));
    const QDir coverDirectory(paths.workCoverDirectory());
    const auto writeCover = [&coverDirectory](const QString &name) {
        QFile file(coverDirectory.filePath(name));
        return file.open(QIODevice::WriteOnly);
    };
    QVERIFY(writeCover(QStringLiteral("cover.jpg")));
    QVERIFY(writeCover(QStringLiteral("alt.jpg")));

    darkeye::DataQualityWidget widget(connection.database(), paths.workCoverDirectory(), paths.fanartDirectory());
    widget.resize(850, 600);
    widget.show();
    auto *issues = widget.findChild<QListWidget *>(QStringLiteral("DataQualityIssues"));
    auto *details = widget.findChild<QTableWidget *>(QStringLiteral("DataQualityDetails"));
    QVERIFY(issues && details);
    const auto metric = [&widget](const QString &name) {
        for (auto *value : widget.findChildren<QLabel *>())
            if (value->accessibleName() == name)
                return value->text();
        return QString();
    };
    const auto fieldCell = [&widget](const QString &key) {
        return widget.findChild<QWidget *>(QStringLiteral("DataQualityField_%1").arg(key));
    };
    const auto fieldValue = [&fieldCell](const QString &key) {
        auto *cell = fieldCell(key);
        auto *value = cell ? cell->findChild<QLabel *>(QStringLiteral("DataQualityFieldValue")) : nullptr;
        return value ? value->text() : QString();
    };
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("100.0%"));
    QCOMPARE(metric(QStringLiteral("封面完整度")), QStringLiteral("100.0%"));
    for (const auto &field : metadata) {
        QVERIFY(fieldCell(field.key));
        QCOMPARE(fieldCell(field.key)->property("filledCount").toLongLong(), 1);
        QCOMPARE(fieldCell(field.key)->property("totalCount").toLongLong(), 1);
        QCOMPARE(fieldValue(field.key), QStringLiteral("100.0%"));
    }

    const auto setPresent = [&](const QString &key, bool present) {
        if (key == QStringLiteral("cover")) {
            const QString cover = coverDirectory.filePath(QStringLiteral("cover.jpg"));
            const QString alternate = coverDirectory.filePath(QStringLiteral("alt.jpg"));
            if (present)
                return writeCover(QStringLiteral("cover.jpg")) && writeCover(QStringLiteral("alt.jpg"));
            return (!QFile::exists(cover) || QFile::remove(cover))
                && (!QFile::exists(alternate) || QFile::remove(alternate));
        }
        QSqlQuery update(connection.database());
        const auto exec = [&update](const QString &statement) { return update.exec(statement); };
        if (key == QStringLiteral("actress"))
            return exec(present ? QStringLiteral("INSERT INTO work_actress_relation(work_id, actress_id) VALUES (1,1)")
                                : QStringLiteral("DELETE FROM work_actress_relation WHERE work_id=1"));
        if (key == QStringLiteral("actor"))
            return exec(present ? QStringLiteral("INSERT INTO work_actor_relation(work_id, actor_id) VALUES (1,1)")
                                : QStringLiteral("DELETE FROM work_actor_relation WHERE work_id=1"));
        if (key == QStringLiteral("director"))
            return exec(present ? QStringLiteral("UPDATE work SET director='Director' WHERE work_id=1")
                                : QStringLiteral("UPDATE work SET director=NULL WHERE work_id=1"));
        if (key == QStringLiteral("release_date"))
            return exec(present ? QStringLiteral("UPDATE work SET release_date='2024-02-29' WHERE work_id=1")
                                : QStringLiteral("UPDATE work SET release_date=NULL WHERE work_id=1"));
        if (key == QStringLiteral("runtime"))
            return exec(present ? QStringLiteral("UPDATE work SET runtime=120 WHERE work_id=1")
                                : QStringLiteral("UPDATE work SET runtime=0 WHERE work_id=1"));
        if (key == QStringLiteral("tag"))
            return exec(present ? QStringLiteral("INSERT INTO work_tag_relation(work_id, tag_id) VALUES (1,%1)").arg(tagId)
                                : QStringLiteral("DELETE FROM work_tag_relation WHERE work_id=1"));
        if (key == QStringLiteral("cn_title"))
            return exec(present ? QStringLiteral("UPDATE work SET cn_title='中文标题' WHERE work_id=1")
                                : QStringLiteral("UPDATE work SET cn_title=NULL WHERE work_id=1"));
        if (key == QStringLiteral("jp_title"))
            return exec(present ? QStringLiteral("UPDATE work SET jp_title='Title' WHERE work_id=1")
                                : QStringLiteral("UPDATE work SET jp_title=NULL WHERE work_id=1"));
        if (key == QStringLiteral("cn_story"))
            return exec(present ? QStringLiteral("UPDATE work SET cn_story='中文简介' WHERE work_id=1")
                                : QStringLiteral("UPDATE work SET cn_story=NULL WHERE work_id=1"));
        if (key == QStringLiteral("jp_story"))
            return exec(present ? QStringLiteral("UPDATE work SET jp_story='Story' WHERE work_id=1")
                                : QStringLiteral("UPDATE work SET jp_story=NULL WHERE work_id=1"));
        if (key == QStringLiteral("maker"))
            return exec(present ? QStringLiteral("UPDATE work SET maker_id=%1 WHERE work_id=1").arg(makerId)
                                : QStringLiteral("UPDATE work SET maker_id=NULL WHERE work_id=1"));
        if (key == QStringLiteral("label"))
            return exec(present ? QStringLiteral("UPDATE work SET label_id=%1 WHERE work_id=1").arg(labelId)
                                : QStringLiteral("UPDATE work SET label_id=NULL WHERE work_id=1"));
        if (key == QStringLiteral("series"))
            return exec(present ? QStringLiteral("UPDATE work SET series_id=%1 WHERE work_id=1").arg(seriesId)
                                : QStringLiteral("UPDATE work SET series_id=NULL WHERE work_id=1"));
        if (key == QStringLiteral("fanart"))
            return exec(present ? QStringLiteral("INSERT INTO work_fanart(work_id, position, local_file) VALUES (1,0,'first.jpg')")
                                : QStringLiteral("DELETE FROM work_fanart WHERE work_id=1"));
        return false;
    };

    QSignalSpy workRequested(&widget, &darkeye::DataQualityWidget::workRequested);
    int summaryIndex = -1;
    for (qsizetype fieldIndex = 0; fieldIndex < metadata.size(); ++fieldIndex) {
        const auto &field = metadata.at(fieldIndex);
        if (field.countedInSummary)
            ++summaryIndex;
        QVERIFY2(setPresent(field.key, false), qPrintable(field.key));
        widget.invalidate();

        QCOMPARE(fieldCell(field.key)->property("filledCount").toLongLong(), 0);
        QCOMPARE(fieldCell(field.key)->property("totalCount").toLongLong(), 1);
        QCOMPARE(fieldValue(field.key), QStringLiteral("0.0%"));
        for (qsizetype other = 0; other < metadata.size(); ++other) {
            if (other == fieldIndex)
                continue;
            QCOMPARE(fieldCell(metadata.at(other).key)->property("filledCount").toLongLong(), 1);
            QCOMPARE(fieldValue(metadata.at(other).key), QStringLiteral("100.0%"));
        }
        QCOMPARE(metric(QStringLiteral("作品信息完整度")),
                 field.countedInSummary ? QStringLiteral("0.0%") : QStringLiteral("100.0%"));

        const auto incomplete = issues->findItems(QStringLiteral("未完整信息"), Qt::MatchStartsWith);
        QCOMPARE(incomplete.size(), 1);
        QVERIFY(incomplete.first()->text().endsWith(
            QLocale().toString(field.countedInSummary ? 1 : 0)));
        issues->setCurrentItem(incomplete.first());
        if (field.countedInSummary) {
            QString bits(13, u'1');
            bits[summaryIndex] = u'0';
            QCOMPARE(details->rowCount(), 1);
            QCOMPARE(details->item(0, 0)->text(), QStringLiteral("META-001"));
            QCOMPARE(details->item(0, 1)->text(), bits);
        } else {
            QCOMPARE(details->rowCount(), 0);
        }

        // The field card reports the single missing hint and routes the edit
        // request to the matching focus control.
        auto *card = qobject_cast<QPushButton *>(fieldCell(field.key));
        QVERIFY(card);
        card->click();
        QVERIFY(card->isChecked());
        QCOMPARE(details->horizontalHeaderItem(1)->text(), QStringLiteral("缺失情况"));
        QCOMPARE(details->rowCount(), 1);
        QCOMPARE(details->item(0, 0)->text(), QStringLiteral("META-001"));
        QCOMPARE(details->item(0, 1)->text(), field.missingDetail);
        workRequested.clear();
        details->cellActivated(0, 1);
        QCOMPARE(workRequested.size(), 1);
        QCOMPARE(workRequested.last().at(0).toLongLong(), 1);
        QCOMPARE(workRequested.last().at(1).toString(), field.editFocus);

        QVERIFY2(setPresent(field.key, true), qPrintable(field.key));
        widget.invalidate();
        QCOMPARE(fieldCell(field.key)->property("filledCount").toLongLong(), 1);
        QCOMPARE(fieldValue(field.key), QStringLiteral("100.0%"));
        QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("100.0%"));
    }

    // Cover fallback keeps the existing local-file rules: alternate file wins
    // when the primary is missing, a directory never counts as a cover, and
    // the primary file still counts when the alternate is missing.
    const QString primaryCover = coverDirectory.filePath(QStringLiteral("cover.jpg"));
    const QString alternateCover = coverDirectory.filePath(QStringLiteral("alt.jpg"));
    QVERIFY(QFile::remove(primaryCover));
    widget.invalidate();
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("100.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cover")), QStringLiteral("100.0%"));
    QVERIFY(QFile::remove(alternateCover));
    widget.invalidate();
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("0.0%"));
    QCOMPARE(metric(QStringLiteral("封面完整度")), QStringLiteral("0.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cover")), QStringLiteral("0.0%"));
    auto *coverCard = qobject_cast<QPushButton *>(fieldCell(QStringLiteral("cover")));
    QVERIFY(coverCard);
    coverCard->click();
    QCOMPARE(details->rowCount(), 1);
    QCOMPARE(details->item(0, 1)->text(), QStringLiteral("缺少本地封面"));
    workRequested.clear();
    details->cellActivated(0, 1);
    QCOMPARE(workRequested.size(), 1);
    QCOMPARE(workRequested.last().at(1).toString(), QStringLiteral("cover"));

    QVERIFY(writeCover(QStringLiteral("cover.jpg")));
    widget.invalidate();
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("100.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cover")), QStringLiteral("100.0%"));

    QVERIFY(QFile::remove(primaryCover));
    QVERIFY(coverDirectory.mkdir(QStringLiteral("alt.jpg")));
    widget.invalidate();
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("0.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cover")), QStringLiteral("0.0%"));
    QVERIFY(coverDirectory.rmdir(QStringLiteral("alt.jpg")));
    QVERIFY(writeCover(QStringLiteral("alt.jpg")));
    widget.invalidate();
    QCOMPARE(metric(QStringLiteral("作品信息完整度")), QStringLiteral("100.0%"));
    QCOMPARE(fieldValue(QStringLiteral("cover")), QStringLiteral("100.0%"));
}

void MainWindowSmokeTest::settingsDialogClosesWithoutTitleBar()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const darkeye::settings::Paths paths(QCoreApplication::applicationDirPath(), directory.path());
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Dark));
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    auto *backdrop = window.findChild<QWidget *>(QStringLiteral("workspacePopupBackdrop"));
    QVERIFY(backdrop && backdrop->isHidden());
    auto *openSettings = window.findChild<QAction *>(QStringLiteral("open_settings"));
    QVERIFY(openSettings);
    openSettings->trigger();
    auto *settings = window.findChild<darkeye::SettingsDialog *>();
    QVERIFY(settings && settings->isVisible());
    QVERIFY(!backdrop->isHidden());
    auto &dialog = *settings;

    QVERIFY(dialog.windowFlags().testFlag(Qt::FramelessWindowHint));
    QVERIFY(dialog.testAttribute(Qt::WA_TranslucentBackground));
    QCOMPARE(dialog.objectName(), QStringLiteral("SettingsDialog"));
    QVERIFY(!dialog.mask().isEmpty());
    QCOMPARE(dialog.property("dialogBackground").value<QColor>(),
             QColor(themes.currentTokens().background));
    QCOMPARE(dialog.property("dialogBorder").value<QColor>(),
             QColor(themes.currentTokens().border));
    auto *closeButton = dialog.findChild<QPushButton *>(QStringLiteral("DesignIconPushButton"),
                                                      Qt::FindDirectChildrenOnly);
    QVERIFY(closeButton && closeButton->isVisible());
    QVERIFY(!closeButton->icon().isNull());
    QTest::mouseClick(closeButton, Qt::LeftButton);
    QVERIFY(dialog.isHidden());
    QVERIFY(backdrop->isHidden());

    openSettings->trigger();
    QVERIFY(dialog.isVisible());
    QVERIFY(!backdrop->isHidden());
    QTest::keyClick(&dialog, Qt::Key_Escape);
    QVERIFY(dialog.isHidden());
    QVERIFY(backdrop->isHidden());
}

void MainWindowSmokeTest::interfaceLanguageIsPackagedAndSaved()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString settingsFile = directory.filePath(QStringLiteral("settings.ini"));
    QCOMPARE(darkeye::settings::app(settingsFile).interfaceLanguage, QStringLiteral("zh_TW"));
    QSettings(settingsFile, QSettings::IniFormat)
        .setValue(QStringLiteral("App/InterfaceLanguage"), QStringLiteral("system"));
    QCOMPARE(darkeye::settings::app(settingsFile).interfaceLanguage, QStringLiteral("zh_TW"));
    darkeye::ThemeService themes(*qApp);
    darkeye::CommonSettingsPage page(themes, nullptr, settingsFile);
    page.initialize();
    auto *selector = page.findChild<QComboBox *>(QStringLiteral("interfaceLanguageSelector"));
    QVERIFY(selector);
    QCOMPARE(selector->currentData().toString(), QStringLiteral("zh_TW"));
    QCOMPARE(selector->findData(QStringLiteral("system")), -1);

    const QList<QPair<QString, QString>> languages{
        {QStringLiteral("zh_CN"), {}},
        {QStringLiteral("zh_TW"), QStringLiteral("介面語言")},
        {QStringLiteral("ja"), QStringLiteral("表示言語")},
        {QStringLiteral("ko"), QStringLiteral("인터페이스 언어")},
    };
    QCOMPARE(selector->count(), languages.size());
    for (const auto &[language, expectedLabel] : languages) {
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(":/i18n/darkeye_%1.qm").arg(language)));
        if (!expectedLabel.isEmpty())
            QCOMPARE(translator.translate("Darkeye", "界面语言"), expectedLabel);

        const int index = selector->findData(language);
        QVERIFY(index >= 0);
        selector->setCurrentIndex(index);
        QCOMPARE(darkeye::settings::app(settingsFile).interfaceLanguage, language);
    }

    darkeye::CommonSettingsPage reopened(themes, nullptr, settingsFile);
    reopened.initialize();
    auto *reopenedSelector = reopened.findChild<QComboBox *>(QStringLiteral("interfaceLanguageSelector"));
    QVERIFY(reopenedSelector);
    QCOMPARE(reopenedSelector->currentData().toString(), QStringLiteral("ko"));
}

void MainWindowSmokeTest::workFilterUsesSavedStartupOptions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")),
                                         directory.path());
    darkeye::SqliteConnection database;
    QString error;
    QVERIFY2(database.open(directory.filePath(QStringLiteral("works.db")), false, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
        database, darkeye::DatabaseKind::Public, &error), qPrintable(error));
    QList<qint64> greenCoverTags;
    for (const auto &tag : darkeye::WorkRepository(database.database()).tagOptions())
        if (tag.name == QStringLiteral("绿色封面")) greenCoverTags.append(tag.id);
    QVERIFY(!greenCoverTags.isEmpty());

    QSettings legacy(paths.settingsFile(), QSettings::IniFormat);
    legacy.setValue(QStringLiteral("WorkFilter/AddGreenCover"), true);
    legacy.sync();

    darkeye::ThemeService themes(*qApp);
    darkeye::WorkFilter initialFilter(database.database(), {}, themes, nullptr, paths.settingsFile());
    initialFilter.initialize();
    QCOMPARE(initialFilter.searchRequest().scope, darkeye::WorkFilter::Scope::Public);
    QCOMPARE(initialFilter.search().order, darkeye::WorkSortOrder::CreatedDescending);
    QCOMPARE(initialFilter.search().tagIds, greenCoverTags);

    QWidget parent;
    QActionGroup shortcuts(&parent);
    darkeye::SettingsDialog dialog(themes, shortcuts, database.database(), {}, paths, &parent);
    dialog.open();
    auto *menu = dialog.findChild<QListWidget *>();
    auto *search = dialog.findChild<QLineEdit *>();
    QVERIFY(menu && search);
    search->setText(QStringLiteral("初始排序"));
    QCOMPARE(menu->count(), 1);
    QCOMPARE(menu->item(0)->text(), QStringLiteral("初始排序 · 作品过滤器"));
    QTest::keyClick(search, Qt::Key_Return);

    auto *scope = dialog.findChild<QComboBox *>(QStringLiteral("workFilterInitialScope"));
    auto *sort = dialog.findChild<QComboBox *>(QStringLiteral("workFilterInitialSortOrder"));
    auto *greenCover = dialog.findChild<darkeye::ToggleSwitch *>(QStringLiteral("workFilterAddGreenCover"));
    QVERIFY(scope && sort && greenCover);
    QCOMPARE(scope->currentText(), QStringLiteral("公共库范围"));
    QCOMPARE(sort->currentText(), QStringLiteral("添加逆序"));
    QVERIFY(greenCover->isChecked());

    scope->setCurrentIndex(scope->findText(QStringLiteral("本地有视频")));
    sort->setCurrentIndex(sort->findText(QStringLiteral("番号顺序")));
    greenCover->setChecked(false);
    QCOMPARE(initialFilter.searchRequest().scope, darkeye::WorkFilter::Scope::Public);
    QCOMPARE(initialFilter.search().order, darkeye::WorkSortOrder::CreatedDescending);
    QCOMPARE(initialFilter.search().tagIds, greenCoverTags);

    darkeye::WorkFilter nextFilter(database.database(), {}, themes, nullptr, paths.settingsFile());
    nextFilter.initialize();
    QCOMPARE(nextFilter.searchRequest().scope, darkeye::WorkFilter::Scope::LocalVideo);
    QVERIFY(nextFilter.search().requireLocalVideo);
    QCOMPARE(nextFilter.search().order, darkeye::WorkSortOrder::SerialAscending);
    QVERIFY(nextFilter.search().tagIds.isEmpty());
}

void MainWindowSmokeTest::workFilterUsesOriginalCoverDimensions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection database;
    QString error;
    QVERIFY2(database.open(directory.filePath(QStringLiteral("works.db")), false, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
        database, darkeye::DatabaseKind::Public, &error), qPrintable(error));

    const QString smallCover = QStringLiteral("small.png");
    const QString boundaryCover = QStringLiteral("boundary.png");
    const QString largeCover = QStringLiteral("large.png");
    const auto saveCover = [&directory](const QString &name, const QSize &size) {
        QImage image(size, QImage::Format_RGB32);
        image.fill(Qt::black);
        return image.save(directory.filePath(name));
    };
    QVERIFY(saveCover(smallCover, QSize(1599, 20)));
    QVERIFY(saveCover(boundaryCover, QSize(20, 1600)));
    QVERIFY(saveCover(largeCover, QSize(1601, 20)));

    darkeye::WorkRepository repository(database.database());
    const auto insert = [&repository, &error](const QString &serial, const QString &original) {
        darkeye::Work work;
        work.serialNumber = serial;
        work.imageUrl = original;
        return repository.insertComplete(work, {}, {}, {}, &error);
    };
    const auto small = insert(QStringLiteral("TEST-001"), smallCover);
    const auto boundary = insert(QStringLiteral("TEST-002"), boundaryCover);
    const auto large = insert(QStringLiteral("TEST-003"), largeCover);
    QVERIFY(small && boundary && large);
    QVERIFY(insert(QStringLiteral("TEST-004"), QStringLiteral("missing.png")));
    QVERIFY(insert(QStringLiteral("TEST-005"), {}));
    const auto nullUpscale = insert(QStringLiteral("TEST-006"), smallCover);
    const auto emptyUpscale = insert(QStringLiteral("TEST-007"), smallCover);
    const auto blankUpscale = insert(QStringLiteral("TEST-008"), smallCover);
    QVERIFY(nullUpscale && emptyUpscale && blankUpscale);

    QSqlQuery alternate(database.database());
    QVERIFY(alternate.exec(QStringLiteral(
        "UPDATE work SET image2_url='missing-upscale.png' "
        "WHERE serial_number IN ('TEST-001','TEST-003','TEST-004','TEST-005')")));
    QVERIFY(alternate.exec(QStringLiteral("UPDATE work SET image2_url=NULL WHERE serial_number='TEST-006'")));
    QVERIFY(alternate.exec(QStringLiteral("UPDATE work SET image2_url='' WHERE serial_number='TEST-007'")));
    QVERIFY(alternate.exec(QStringLiteral("UPDATE work SET image2_url='  ' WHERE serial_number='TEST-008'")));

    darkeye::ThemeService themes(*qApp);
    darkeye::WorkFilter filter(database.database(), {}, themes, nullptr,
                              directory.filePath(QStringLiteral("settings.ini")), directory.path());
    darkeye::WorkPage page(database.database(), themes, directory.path(), {}, nullptr, &filter);
    page.resize(800, 600);
    page.show();
    page.initialize();
    filter.findChild<darkeye::WorkTagSelector *>()->clearSelection();
    auto *scope = findWorkControl<QComboBox>(&filter, QStringLiteral("WorkScopeSelector"));
    auto *serial = findWorkControl<QLineEdit>(&filter, QStringLiteral("WorkSerialFilter"));
    QVERIFY(scope && serial);

    scope->setCurrentIndex(scope->findText(QStringLiteral("原生小图，带超分")));
    QTRY_COMPARE(page.filteredWorkIds(), QSet<qint64>{*small});
    QCOMPARE(repository.count(filter.search()), std::optional<int>{1});

    scope->setCurrentIndex(scope->findText(QStringLiteral("原生小图，不带超分")));
    QTRY_COMPARE(page.filteredWorkIds(), (QSet<qint64>{*nullUpscale, *emptyUpscale, *blankUpscale}));
    QCOMPARE(repository.count(filter.search()), std::optional<int>{3});

    scope->setCurrentIndex(scope->findText(QStringLiteral("原生大图")));
    QTRY_COMPARE(page.filteredWorkIds(), (QSet<qint64>{*boundary, *large}));
    auto search = filter.search();
    QCOMPARE(repository.count(search), std::optional<int>{2});
    search.limit = 1;
    search.offset = 1;
    QCOMPARE(repository.search(search).size(), 1);
    serial->setText(QStringLiteral("TEST-002"));
    QTRY_COMPARE(page.filteredWorkIds(), QSet<qint64>{*boundary});
}

void MainWindowSmokeTest::exposesAllPrimaryNavigationPages()
{
    // The offscreen plugin needs explicit fonts for readable preview images.
    if (!qEnvironmentVariableIsEmpty("DARKEYE_SETTINGS_PREVIEW_DIR"))
    {
        const QDir fonts(QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts")));
        for (const QString &file : {QStringLiteral("msyh.ttc"), QStringLiteral("segoeui.ttf")})
            if (QFileInfo::exists(fonts.filePath(file)))
                QVERIFY(QFontDatabase::addApplicationFont(fonts.filePath(file)) >= 0);
    }
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    const QString applicationDirectory = temporaryDirectory.path();
    const darkeye::settings::Paths paths(applicationDirectory, QDir(applicationDirectory).filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themeService(*application);
    QVERIFY(themeService.setTheme(darkeye::ThemeId::Light));
    darkeye::SqliteConnection publicConnection;
    QString errorMessage;
    QVERIFY2(publicConnection.open(paths.publicDatabase(), false, &errorMessage),
             qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 publicConnection, darkeye::DatabaseKind::Public, &errorMessage),
             qPrintable(errorMessage));
    darkeye::SqliteConnection privateConnection;
    QVERIFY2(privateConnection.open(paths.privateDatabase(), false, &errorMessage),
             qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 privateConnection, darkeye::DatabaseKind::Private, &errorMessage),
             qPrintable(errorMessage));
    darkeye::WorkRepository repository(publicConnection.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("ROUTE-001");
    work.chineseTitle = QStringLiteral("详情路由测试");
    work.imageUrl = QStringLiteral("ROUTE-001.jpg");
    work.videoUrl = QStringLiteral("/videos/ROUTE-001.mp4");
    const auto workId = repository.insertComplete(work, {}, {}, {}, &errorMessage);
    QVERIFY2(workId.has_value(), qPrintable(errorMessage));
    darkeye::PersonRepository people(publicConnection.database());
    const auto actressId = people.create(darkeye::PersonKind::Actress, QStringLiteral("路由女演员"),
                                         QStringLiteral("ルート女優"), &errorMessage);
    QVERIFY2(actressId.has_value(), qPrintable(errorMessage));

    darkeye::DesktopRuntime windowRuntime(publicConnection.database(), privateConnection.database(), paths);
    darkeye::MainWindow window(themeService, publicConnection.database(), privateConnection.database(), paths, windowRuntime);
    window.show();
    window.raise();
    setActiveTestWindow(window);
    QVERIFY(window.isActiveWindow());
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search);
    QVERIFY(workspace);
    auto currentWidget = [workspace] { auto *pane = workspace->activePane(); return pane->contentWidget(pane->currentContentId()); };
    QCOMPARE(workspace->rootPane()->contentCount(), 0);
    search->openRequested(QStringLiteral("mutiwork"));
    QCOMPARE(currentWidget()->objectName(), QStringLiteral("WorkPage"));
    QCOMPARE(window.findChild<QAction *>(QStringLiteral("add_masturbation_record"))->shortcut(),
             QKeySequence(QStringLiteral("M")));
    QCOMPARE(window.findChild<QAction *>(QStringLiteral("add_quick_work"))->shortcut(),
             QKeySequence(QStringLiteral("W")));
    QCOMPARE(window.findChild<QAction *>(QStringLiteral("add_makelove_record"))->shortcut(),
             QKeySequence(QStringLiteral("L")));
    QCOMPARE(window.findChild<QAction *>(QStringLiteral("add_sexual_rousal_record"))->shortcut(),
             QKeySequence(QStringLiteral("A")));
    auto *captureAction = window.findChild<QAction *>(QStringLiteral("capture"));
    QVERIFY(captureAction);
    QCOMPARE(captureAction->shortcut(), QKeySequence(Qt::Key_C));
    QVERIFY(!captureAction->isEnabled());
    QVERIFY(window.findChild<QAction *>(QStringLiteral("allcapture")) == nullptr);
    QVERIFY(findThemeSelector(&window) == nullptr);

    search->openRequested(QStringLiteral("chart"));
    auto *statisticsPage = qobject_cast<darkeye::StatisticsChartPage *>(currentWidget());
    QVERIFY(statisticsPage != nullptr);
    QVERIFY(statisticsPage->isInitialized());

    search->openRequested(QStringLiteral("setting"));
    auto *themeSelector = findThemeSelector(&window);
    QVERIFY(themeSelector != nullptr);
    QCOMPARE(themeSelector->count(), 7);
    QCOMPARE(themeSelector->itemText(0), QStringLiteral("亮色主题"));
    QCOMPARE(themeSelector->itemText(1), QStringLiteral("暗色主题"));
    QCOMPARE(themeSelector->itemText(3), QStringLiteral("黄色"));
    QCOMPARE(themeSelector->itemText(4), QStringLiteral("绿色"));
    auto *settingsDialog = window.findChild<darkeye::SettingsDialog *>();
    QVERIFY(settingsDialog && settingsDialog->isVisible());
    auto *commonPage = settingsDialog->findChild<darkeye::CommonSettingsPage *>();
    QVERIFY(commonPage);
    auto *primaryColor = commonPage->findChild<darkeye::ColorPicker *>();
    QVERIFY(primaryColor);
    const auto rightEdge = [commonPage](const QWidget *widget) {
        return widget->mapTo(commonPage, widget->rect().topRight()).x();
    };
    QTRY_COMPARE(rightEdge(primaryColor), rightEdge(themeSelector));
    QVERIFY(commonPage->findChildren<darkeye::ToggleSwitch *>().isEmpty());
    QCOMPARE(settingsDialog->minimumWidth(), settingsDialog->maximumWidth());
    QVERIFY(!workspace->findPaneByContentId(QStringLiteral("setting")));
    QCOMPARE(currentWidget(), statisticsPage);
    auto *settingsMenu = settingsDialog->findChild<QListWidget *>();
    auto *settingsSearch = settingsDialog->findChild<QLineEdit *>();
    auto *settingsStack = settingsDialog->findChild<QStackedWidget *>();
    QVERIFY(settingsMenu && settingsSearch && settingsStack);
    QCOMPARE(settingsMenu->count(), 12);
    const int settingsWidth = settingsDialog->width();
    settingsDialog->setFixedWidth(qMin(settingsWidth, 560));
    const auto crawlerItems = settingsMenu->findItems(QStringLiteral("外部信息服务"), Qt::MatchExactly);
    QCOMPARE(crawlerItems.size(), 1);
    QTest::mouseClick(settingsMenu->viewport(), Qt::LeftButton, Qt::NoModifier,
                      settingsMenu->visualItemRect(crawlerItems.front()).center());
    auto *crawlerArea = qobject_cast<QScrollArea *>(settingsStack->currentWidget());
    QVERIFY(crawlerArea);
    auto *crawlerPage = crawlerArea->findChild<darkeye::CrawlerSettingsPage *>();
    QVERIFY(crawlerPage && crawlerPage->isVisible());
    QCOMPARE(crawlerArea->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
    QTRY_COMPARE(crawlerArea->horizontalScrollBar()->maximum(), 0);
    const auto crawlerLabels = crawlerArea->findChildren<QLabel *>();
    const auto explanation = std::ranges::find_if(crawlerLabels, [](const QLabel *label) {
        return label->text().startsWith(QStringLiteral("接口地址使用 HTTP 或 HTTPS"));
    });
    QVERIFY(explanation != crawlerLabels.end());
    QVERIFY((*explanation)->wordWrap());
    QTRY_VERIFY((*explanation)->height() > (*explanation)->fontMetrics().height());
    settingsDialog->setFixedWidth(settingsWidth);

    const auto videoItems = settingsMenu->findItems(QStringLiteral("视频"), Qt::MatchExactly);
    QCOMPARE(videoItems.size(), 1);
    QTest::mouseClick(settingsMenu->viewport(), Qt::LeftButton, Qt::NoModifier,
                      settingsMenu->visualItemRect(videoItems.front()).center());
    QVERIFY(window.findChild<darkeye::VideoSettingsPage *>()->isVisible());
    auto *translation = window.findChild<darkeye::TranslationSettingsPage *>();
    QVERIFY(translation && !translation->isInitialized());
    settingsSearch->setText(QStringLiteral("保存并检测连接"));
    QCOMPARE(settingsMenu->count(), 1);
    QCOMPARE(settingsMenu->item(0)->text(), QStringLiteral("保存并检测连接 · 外部超分服务"));
    QTest::keyClick(settingsSearch, Qt::Key_Return);
    const auto upscaleButtons = settingsStack->currentWidget()->findChildren<QPushButton *>();
    QVERIFY(std::ranges::any_of(upscaleButtons, [](const QPushButton *button) {
        return button->text() == QStringLiteral("保存并检测连接");
    }));
    settingsSearch->setText(QStringLiteral("不存在的设置"));
    QCOMPARE(settingsMenu->count(), 0);
    settingsSearch->setText(QStringLiteral("日志输出"));
    QCOMPARE(settingsMenu->count(), 1);
    QVERIFY(!translation->isInitialized());
    QTest::keyClick(settingsSearch, Qt::Key_Return);
    QVERIFY(translation->isVisible());
    auto *translationArea = qobject_cast<QScrollArea *>(settingsStack->currentWidget());
    QVERIFY(translationArea);
    QTRY_VERIFY(translationArea->verticalScrollBar()->value() > 0);
    settingsSearch->clear();
    QCOMPARE(settingsMenu->count(), 12);
    QCOMPARE(settingsMenu->currentItem()->text(), QStringLiteral("外部翻译服务"));
    QTest::keyClick(settingsSearch, Qt::Key_Escape);
    QVERIFY(settingsDialog->isHidden());
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());
    QCOMPARE(currentWidget(), statisticsPage);
    auto *aboutPage = window.findChild<darkeye::AboutSettingsPage *>();
    QVERIFY(aboutPage);
    aboutPage->initialize();
    const auto updateSwitches = aboutPage->findChildren<darkeye::ToggleSwitch *>();
    QCOMPARE(updateSwitches.size(), 1);
    auto *updateSwitch = updateSwitches.front();
    QCOMPARE(updateSwitch->accessibleName(), QStringLiteral("自动检查更新并提醒（每周一次）"));
    QVERIFY(!updateSwitch->isChecked());
    updateSwitch->click();
    QVERIFY(darkeye::settings::app(paths.settingsFile()).update.checkAndNotify);
    updateSwitch->click();
    QVERIFY(!darkeye::settings::app(paths.settingsFile()).update.checkAndNotify);
    QCOMPARE(aboutPage->findChildren<darkeye::TokenLinkCard *>().size(), 8);
    auto *checkUpdate = findSettingsButton(aboutPage, QStringLiteral("检查更新"));
    auto *feedback = findSettingsButton(aboutPage, QStringLiteral("意见反馈"));
    QVERIFY(checkUpdate);
    QVERIFY(feedback);
    QVERIFY(checkUpdate->isEnabled());
    QVERIFY(feedback->isEnabled());
    QVERIFY(window.findChild<QWidget *>(QStringLiteral("PrimaryColorRow")));
    auto *shortcutPage = window.findChild<darkeye::ShortcutSettingsPage *>();
    QVERIFY(shortcutPage);
    shortcutPage->initialize();
    const auto loadedShortcutRows =
        window.findChildren<QWidget *>(QRegularExpression(QStringLiteral("^ShortcutSettingRow_")));
    QCOMPARE(loadedShortcutRows.size(), 22);
    QVERIFY(!shortcutPage->findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_allcapture")));
    QVERIFY(shortcutPage->findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_capture")));
    QVERIFY(!shortcutPage->findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_toggle_shelf_filter_bar")));
    auto *helpEditor = window.findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_open_help"))
                           ->findChild<QKeySequenceEdit *>(QStringLiteral("DesignKeySequenceEdit"));
    auto *helpReset =
        findSettingsButton(window.findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_open_help")),
                           QStringLiteral("恢复"));
    QVERIFY(helpEditor);
    QVERIFY(helpReset);
    QCOMPARE(helpEditor->keySequence(), QKeySequence(QStringLiteral("H")));
    helpEditor->setKeySequence(QKeySequence(QStringLiteral("F1")));
    QVERIFY(QMetaObject::invokeMethod(helpEditor, "editingFinished", Qt::DirectConnection));
    QCOMPARE(window.findChild<QAction *>(QStringLiteral("open_help"))->shortcut(),
             QKeySequence(QStringLiteral("F1")));
    helpReset->click();
    QCOMPARE(helpEditor->keySequence(), QKeySequence(QStringLiteral("H")));
    QCOMPARE(window.findChild<QAction *>(QStringLiteral("open_help"))->shortcut(),
             QKeySequence(QStringLiteral("H")));
    auto *commandsRow = shortcutPage->findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_workspace_commands"));
    QVERIFY(commandsRow);
    auto *commandsEditor = commandsRow->findChild<QKeySequenceEdit *>();
    QVERIFY(commandsEditor);
    const auto defaultCommandsKey = commandsEditor->keySequence();
    commandsEditor->setKeySequence(QKeySequence(Qt::Key_F8));
    QVERIFY(QMetaObject::invokeMethod(commandsEditor, "editingFinished", Qt::DirectConnection));
    auto *commandsAction = window.findChild<QAction *>(QStringLiteral("workspace_commands"));
    QVERIFY(commandsAction);
    QCOMPARE(commandsAction->shortcut(), QKeySequence(Qt::Key_F8));
    commandsAction->trigger();
    QTRY_VERIFY(search->isVisible());
    QTest::keyClick(search->findChild<QLineEdit *>(), Qt::Key_Escape);
    auto *commandsReset = findSettingsButton(commandsRow, QStringLiteral("恢复"));
    QVERIFY(commandsReset);
    commandsReset->click();
    QCOMPARE(commandsEditor->keySequence(), defaultCommandsKey);
    auto *videoPage = window.findChild<darkeye::VideoSettingsPage *>();
    QVERIFY(videoPage);
    videoPage->initialize();
    auto *player = videoPage->findChild<QLineEdit *>(QStringLiteral("DesignInput"));
    auto *videoPaths =
        window.findChild<darkeye::MultiplePathManagement *>(QStringLiteral("VideoPathManagement"));
    QVERIFY(player);
    QVERIFY(videoPaths);
    QVERIFY(findSettingsButton(videoPage, QStringLiteral("扫描本地视频提取番号并录入数据库")));
    QVERIFY(findSettingsButton(videoPage, QStringLiteral("同步作品本地视频路径")));
    QVERIFY(findSettingsButton(videoPaths, QStringLiteral("添加地址")));
    QVERIFY(findSettingsButton(videoPaths, QStringLiteral("删除地址")));
    QCOMPARE(player->objectName(), QStringLiteral("DesignInput"));
    QCOMPARE(videoPaths->table()->objectName(), QStringLiteral("DesignTableWidget"));
    QCOMPARE(helpEditor->objectName(), QStringLiteral("DesignKeySequenceEdit"));
    QCOMPARE(themeSelector->objectName(), QStringLiteral("DesignComboBox"));
    auto *translationPage = window.findChild<darkeye::TranslationSettingsPage *>();
    QVERIFY(translationPage);
    translationPage->initialize();
    const auto translationSpins = translationPage->findChildren<QSpinBox *>();
    QCOMPARE(translationSpins.size(), 9);
    for (auto *spin : translationSpins)
        QCOMPARE(spin->objectName(), QStringLiteral("DesignSpinBox"));
    const auto translationTexts = translationPage->findChildren<QPlainTextEdit *>();
    QCOMPARE(translationTexts.size(), 4);
    for (auto *text : translationTexts)
        QCOMPARE(text->objectName(), QStringLiteral("DesignPlainTextEdit"));
    QCOMPARE(translationTexts.at(0)->height(), 96);
    QCOMPARE(translationTexts.at(1)->height(), 96);
    auto *databaseSettings = window.findChild<darkeye::DatabaseSettingsPage *>();
    QVERIFY(databaseSettings);
    databaseSettings->initialize();
    const auto webDavInputs = databaseSettings->findChildren<QLineEdit *>(Qt::FindDirectChildrenOnly);
    QCOMPARE(webDavInputs.size(), 3);
    for (auto *input : webDavInputs)
        QCOMPARE(input->objectName(), QStringLiteral("DesignInput"));
    for (auto *spin : databaseSettings->findChildren<QSpinBox *>())
        QCOMPARE(spin->objectName(), QStringLiteral("DesignSpinBox"));

    const QString previewDirectory = qEnvironmentVariable("DARKEYE_SETTINGS_PREVIEW_DIR");
    if (!previewDirectory.isEmpty())
    {
        const QList<QPair<QString, QWidget *>> previews = {
            {QStringLiteral("video"), videoPage}, {QStringLiteral("translation"), translationPage},
            {QStringLiteral("database"), databaseSettings}, {QStringLiteral("shortcuts"), shortcutPage}};
        for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark})
        {
            QVERIFY(themeService.setTheme(theme));
            for (const auto &preview : previews)
            {
                preview.second->resize(800, preview.second->sizeHint().height());
                preview.second->layout()->activate();
                const QString suffix = theme == darkeye::ThemeId::Light ? QStringLiteral("light")
                                                                        : QStringLiteral("dark");
                QVERIFY(preview.second->grab().save(QDir(previewDirectory).filePath(
                    preview.first + u'-' + suffix + QStringLiteral(".png"))));
            }
        }
        QVERIFY(themeService.setTheme(darkeye::ThemeId::Light));
    }
    settingsDialog->close();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());
    search->openRequested(QStringLiteral("mutiwork"));
    QCOMPARE(currentWidget()->objectName(), QStringLiteral("WorkPage"));
    auto *workPage = window.findChild<darkeye::WorkPage *>(QStringLiteral("WorkPage"));
    auto *shelfPage = window.findChild<darkeye::ShelfPage *>(QStringLiteral("ShelfPage"));
    auto *actressPage = window.findChild<darkeye::PersonPage *>(QStringLiteral("ActressPage"));
    auto *actressDetail =
        window.findChild<darkeye::PersonDetailPage *>(QStringLiteral("ActressDetailPage"));
    QVERIFY(workPage != nullptr);
    // Like Python's factory router, routes that have not been visited must not
    // construct their pages during MainWindow startup.
    QVERIFY(shelfPage == nullptr);
    QVERIFY(actressPage == nullptr);
    QVERIFY(actressDetail == nullptr);
    auto *workFilter = window.findChild<darkeye::WorkFilter *>();
    QVERIFY(workFilter);
    QVERIFY(!workPage->findChild<darkeye::WorkFilter *>());
    auto *viewButton = findWorkControl<QPushButton>(workPage, QStringLiteral("WorkCoverViewButton"));
    QVERIFY(viewButton && viewButton->isVisible());
    QVERIFY(viewButton->mapTo(workPage, QPoint()).x() > workPage->width() / 2);
    const QString originalViewTip = viewButton->toolTip();
    viewButton->click();
    QVERIFY(viewButton->toolTip() != originalViewTip);
    viewButton->click();
    workFilter->findChild<darkeye::WorkTagSelector *>()->clearSelection();
    emit workPage->detailRequested(*workId);
    shelfPage = window.findChild<darkeye::ShelfPage *>(QStringLiteral("ShelfPage"));
    QVERIFY(shelfPage != nullptr);
    QVERIFY(shelfPage->isInitialized());
    QCOMPARE(currentWidget(), shelfPage);
    auto *shelfView = shelfPage->findChild<darkeye::DvdShelfView *>();
    QVERIFY(shelfView);
    QTRY_COMPARE(shelfView->currentWorkId(), *workId);
    QVERIFY(!shelfPage->findChild<darkeye::WorkFilter *>());
    QTest::keyClick(window.windowHandle(), Qt::Key_F);
    QCOMPARE(currentWidget(), shelfPage);
    QVERIFY(!workspace->findPaneByContentId(QStringLiteral("work_filters")));

    commandsAction->trigger();
    auto *commandInput = search->findChild<QLineEdit *>();
    QVERIFY(commandInput && search->isVisible());
    commandInput->setText(QStringLiteral("作品过滤器"));
    QTest::keyClick(commandInput, Qt::Key_Return);
    QCOMPARE(currentWidget(), workFilter);
    QCOMPARE(workspace->activePane()->contentTitle(QStringLiteral("work_filters")),
             QStringLiteral("作品过滤器"));
    auto *tagSelector = workFilter->findChild<darkeye::WorkTagSelector *>();
    QVERIFY(tagSelector && tagSelector->isVisible());
    QVERIFY(!findWorkControl<QPushButton>(workFilter, QStringLiteral("WorkTagPanelButton")));
    QTest::keyClick(window.windowHandle(), Qt::Key_F);
    QCOMPARE(currentWidget(), workFilter);
    search->openRequested(QStringLiteral("actress"));
    actressPage = window.findChild<darkeye::PersonPage *>(QStringLiteral("ActressPage"));
    QVERIFY(actressPage != nullptr);
    QCOMPARE(currentWidget()->objectName(), QStringLiteral("ActressPage"));
    QVERIFY(captureAction->isEnabled());
    search->openRequested(QStringLiteral("actor"));
    QCOMPARE(currentWidget()->objectName(), QStringLiteral("ActorPage"));
    QVERIFY(captureAction->isEnabled());
    struct ManagementShortcut
    {
        QString title;
        QString route;
        const QMetaObject *pageType;
    };
    const QList<ManagementShortcut> managementShortcuts{
        {QStringLiteral("馆藏管理"), QStringLiteral("manage_collection"), &QWidget::staticMetaObject},
        {QStringLiteral("标签管理"), QStringLiteral("manage_tags"), &darkeye::TagManagementWidget::staticMetaObject},
        {QStringLiteral("片商管理"), QStringLiteral("manage_makers"), &darkeye::MakerManagementWidget::staticMetaObject},
        {QStringLiteral("厂牌管理"), QStringLiteral("manage_labels"), &darkeye::LabelManagementWidget::staticMetaObject},
        {QStringLiteral("系列管理"), QStringLiteral("manage_series"), &darkeye::LabelManagementWidget::staticMetaObject},
        {QStringLiteral("资料汇总"), QStringLiteral("manage_summary"), &darkeye::SummaryQueryWidget::staticMetaObject},
        {QStringLiteral("数据质量中心"), QStringLiteral("manage_quality"), &darkeye::DataQualityWidget::staticMetaObject},
        {QStringLiteral("个人记录"), QStringLiteral("manage_records"), &darkeye::PersonalRecordManagementWidget::staticMetaObject},
        {QStringLiteral("批量移入回收站"), QStringLiteral("manage_deleted"), &darkeye::WorkBatchStateWidget::staticMetaObject},
        {QStringLiteral("回收站"), QStringLiteral("manage_trash"), &darkeye::WorkBatchStateWidget::staticMetaObject},
    };
    for (const auto &[title, route, pageType] : managementShortcuts)
    {
        commandsAction->trigger();
        QTRY_VERIFY(search->isVisible());
        auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
        input->setText(title);
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(workspace->activePane()->currentContentId(), route);
        QCOMPARE(workspace->activePane()->contentTitle(route), title);
        QCOMPARE(currentWidget()->metaObject(), pageType);
        QVERIFY(currentWidget()->findChild<QScrollArea *>());
        QTRY_VERIFY(QApplication::focusWidget() == nullptr);
    }
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());
    commandsAction->trigger();
    QTRY_VERIFY(search->isVisible());
    auto *paletteInput = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    auto *paletteResults = search->findChild<QListWidget *>();
    QVERIFY(paletteInput->text().isEmpty());
    QVERIFY(paletteResults->count() > 9);
    const QStringList workspaceCommands{QStringLiteral("load_workspace"), QStringLiteral("save_workspace"),
                                        QStringLiteral("workspace_delete")};
    const auto firstPageIndex = workspaceCommands.size();
    const auto firstPageRoute = paletteResults->item(firstPageIndex)->data(Qt::UserRole).toString();

    QSet<QString> routes;
    bool reachedCommands = false;
    for (int index = 0; index < paletteResults->count(); ++index) {
        const auto *item = paletteResults->item(index);
        const auto route = item->data(Qt::UserRole).toString();
        QVERIFY(!item->text().contains(QStringLiteral("最近 · ")));
        QVERIFY(!route.contains(u'/'));
        if (index < firstPageIndex) {
            QCOMPARE(route, workspaceCommands.at(index));
            QVERIFY(item->text().startsWith(QStringLiteral("命令 · ")));
        } else if (item->text().startsWith(QStringLiteral("命令 · "))) {
            reachedCommands = true;
        } else {
            QVERIFY(item->text().startsWith(QStringLiteral("页面 · ")));
            QVERIFY(!reachedCommands);
        }
        routes.insert(route);
    }
    QCOMPARE(routes.size(), paletteResults->count());
    for (const auto &page : managementShortcuts)
        QVERIFY(routes.contains(page.route));
    for (const QString &route : {QStringLiteral("home"),
                                 QStringLiteral("mutiwork"),
                                 QStringLiteral("actress"), QStringLiteral("actor"),
                                 QStringLiteral("chart"), QStringLiteral("library_overview"),
                                 QStringLiteral("top_actresses"), QStringLiteral("record_heatmap"),
                                 QStringLiteral("local_graph"), QStringLiteral("shelf"),
                                 QStringLiteral("av"), QStringLiteral("inbox")})
        QVERIFY2(routes.contains(route), qPrintable(route));
    QVERIFY(routes.contains(QStringLiteral("setting")));
    QVERIFY(routes.contains(QStringLiteral("open_help")));
    QVERIFY(routes.contains(QStringLiteral("translate_overwrite")));
    QVERIFY(!routes.contains(QStringLiteral("information")));
    QVERIFY(!routes.contains(QStringLiteral("test_page")));
    QVERIFY(!routes.contains(QStringLiteral("graph")));
    QVERIFY(!routes.contains(QStringLiteral("fanart")));
    QVERIFY(!routes.contains(QStringLiteral("manage_work")));
    QVERIFY(!routes.contains(QStringLiteral("manage_batch")));

    paletteInput->setText(QStringLiteral("批量"));
    QCOMPARE(paletteResults->count(), 8);
    QCOMPARE(paletteResults->item(0)->data(Qt::UserRole).toString(), QStringLiteral("manage_deleted"));
    QCOMPARE(paletteResults->item(1)->data(Qt::UserRole).toString(),
             QStringLiteral("batch_cover_upscale_before_2019_10"));
    for (int index = 2; index < paletteResults->count(); ++index)
        QVERIFY(paletteResults->item(index)->text().startsWith(QStringLiteral("命令 · 批量操作 · ")));
    paletteInput->setText(QStringLiteral("添加作品与补全信息"));
    QCOMPARE(paletteResults->count(), 1);
    QCOMPARE(paletteResults->item(0)->data(Qt::UserRole).toString(), QStringLiteral("add_quick_work"));
    paletteInput->setText(QStringLiteral("覆盖已有中文"));
    QCOMPARE(paletteResults->count(), 1);
    QCOMPARE(paletteResults->item(0)->data(Qt::UserRole).toString(), QStringLiteral("translate_overwrite"));
    const auto pageBeforeBatch = workspace->activePane()->currentContentId();
    bool confirmationShown = false;
    QTimer::singleShot(0, &window, [&] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            confirmationShown = true;
            dialog->button(QMessageBox::No)->click();
        }
    });
    QTest::keyClick(paletteInput, Qt::Key_Return);
    QVERIFY(confirmationShown);
    QVERIFY(search->isHidden());
    QCOMPARE(workspace->activePane()->currentContentId(), pageBeforeBatch);
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());
    commandsAction->trigger();
    QTRY_VERIFY(search->isVisible());

    auto *maintenance = window.findChild<darkeye::WorkMaintenanceActions *>();
    QVERIFY(maintenance);
    QSignalSpy maintenanceCompleted(maintenance, &darkeye::WorkMaintenanceActions::worksChanged);
    paletteInput->setText(QStringLiteral("补译缺失"));
    QCOMPARE(paletteResults->count(), 1);
    QTest::keyClick(paletteInput, Qt::Key_Return);
    QTRY_COMPARE(maintenanceCompleted.size(), 1);
    QVERIFY(search->isHidden());
    QCOMPARE(workspace->activePane()->currentContentId(), pageBeforeBatch);
    commandsAction->trigger();
    QTRY_VERIFY(search->isVisible());

    paletteInput->setText(QStringLiteral("剧照浏览"));
    QCOMPARE(paletteResults->count(), 1);
    QVERIFY(paletteResults->item(0)->data(Qt::UserRole).toString().isEmpty());

    paletteInput->setText(QStringLiteral("管理"));
    QSet<QString> expectedManagementRoutes{QStringLiteral("restore_data_management_workspace_preset")};
    for (const auto &[title, route, pageType] : managementShortcuts)
        expectedManagementRoutes.insert(route);
    QCOMPARE(paletteResults->count(), expectedManagementRoutes.size());
    for (int index = 0; index < paletteResults->count(); ++index)
        QVERIFY(expectedManagementRoutes.remove(paletteResults->item(index)->data(Qt::UserRole).toString()));

    paletteInput->clear();
    QCOMPARE(paletteResults->count(), routes.size());
    for (qsizetype index = 0; index < firstPageIndex; ++index)
        QTest::keyClick(paletteInput, Qt::Key_Down);
    QTest::keyClick(paletteInput, Qt::Key_Return);
    QCOMPARE(workspace->activePane()->currentContentId(), firstPageRoute);
    commandsAction->trigger();
    QTRY_VERIFY(search->isVisible());
    QCOMPARE(paletteResults->count(), routes.size());
    QCOMPARE(paletteResults->item(firstPageIndex)->data(Qt::UserRole).toString(), firstPageRoute);
    paletteInput->setText(QStringLiteral("标签管理"));
    QTRY_COMPARE(paletteResults->item(0)->data(Qt::UserRole).toString(), QStringLiteral("manage_tags"));
    QTest::keyClick(paletteInput, Qt::Key_Escape);
    commandsAction->trigger();
    QTRY_VERIFY(search->isVisible());
    QVERIFY(paletteInput->text().isEmpty());
    QCOMPARE(paletteResults->count(), routes.size());
    QCOMPARE(paletteResults->item(firstPageIndex)->data(Qt::UserRole).toString(), firstPageRoute);
    QTest::keyClick(paletteInput, Qt::Key_Escape);

    QVERIFY(!workspace->findPaneByContentId(QStringLiteral("database")));
    search->openRequested(QStringLiteral("manage_records"));
    QVERIFY(qobject_cast<darkeye::PersonalRecordManagementWidget *>(currentWidget()));
    search->openRequested(QStringLiteral("manage_summary"));
    auto *summary = qobject_cast<darkeye::SummaryQueryWidget *>(currentWidget());
    QVERIFY(summary);
    emit summary->workRequested(*workId);
    QCOMPARE(workspace->activePane()->currentContentId(), QStringLiteral("work_edit/%1").arg(*workId));
    auto *workEditor = qobject_cast<darkeye::AddWorkTabPage3 *>(currentWidget());
    QVERIFY(workEditor);
    auto *serialInput = findWorkControl<QLineEdit>(workEditor, QStringLiteral("WorkSerialInput"));
    auto *titleInput = findWorkControl<QPlainTextEdit>(workEditor, QStringLiteral("WorkChineseTitleInput"));
    auto *saveButton = workEditor->findChild<QPushButton *>(QStringLiteral("WorkSaveButton"));
    QVERIFY(serialInput && titleInput && saveButton);
    QTRY_COMPARE(serialInput->text(), work.serialNumber);
    const auto editedTitle = QStringLiteral("界面修改作品");
    titleInput->setPlainText(editedTitle);
    QCOMPARE(saveButton->text(), QStringLiteral("修改"));
    QVERIFY(saveButton->isEnabled());
    saveButton->click();
    QTRY_COMPARE(repository.findById(*workId).value_or(darkeye::Work{}).chineseTitle, editedTitle);
    const auto savedWork = repository.findById(*workId);
    QVERIFY(savedWork);
    QCOMPARE(savedWork->imageUrl, work.imageUrl);
    QCOMPARE(savedWork->videoUrl, work.videoUrl);
    serialInput->setText(QStringLiteral("UI-ADD-001"));
    QTest::keyClick(serialInput, Qt::Key_Return);
    QVERIFY(saveButton->isEnabled());
    saveButton->click();
    QCOMPARE(repository.findIdBySerial(serialInput->text()), workId);
    search->openRequested(QStringLiteral("manage_summary"));
    QCOMPARE(currentWidget(), summary);
    QVERIFY(window.findChild<darkeye::MakerManagementWidget *>());
    QCOMPARE(window.findChildren<darkeye::LabelManagementWidget *>().size(), 2);
    const auto stateWidgets = window.findChildren<darkeye::WorkBatchStateWidget *>();
    QCOMPARE(stateWidgets.size(), 2);
    for (auto *stateWidget : stateWidgets)
    {
        auto *searchBar = stateWidget->findChild<darkeye::ModelSearchBar *>();
        QVERIFY(searchBar != nullptr);
        auto *table = stateWidget->findChild<QTableView *>();
        const int rows = table->model()->rowCount();
        searchBar->input()->setText(QStringLiteral("不存在的作品"));
        QCOMPARE(table->model()->rowCount(), rows);
        for (int row = 0; row < rows; ++row)
            QVERIFY(!table->isRowHidden(row));
        searchBar->input()->clear();
    }
    search->openRequested(QStringLiteral("manage_work"));
    QVERIFY(!workspace->findPaneByContentId(QStringLiteral("manage_work")));
    search->openRequested(QStringLiteral("manage_tags"));
    auto *tagWidget =
        window.findChild<darkeye::TagManagementWidget *>();
    QVERIFY(tagWidget != nullptr);
    auto *pageBeforeSettings = currentWidget();
    search->openRequested(QStringLiteral("setting"));
    QVERIFY(settingsDialog->isVisible());
    QCOMPARE(currentWidget(), pageBeforeSettings);
    themeSelector->setCurrentIndex(1);
    QCOMPARE(themeService.current(), darkeye::ThemeId::Dark);
    settingsDialog->close();
    emit actressPage->detailRequested(darkeye::PersonKind::Actress, *actressId);
    actressDetail = window.findChild<darkeye::PersonDetailPage *>(
        QStringLiteral("ActressDetailPage"));
    QVERIFY(actressDetail != nullptr);
    QCOMPARE(currentWidget(), actressDetail);
    QVERIFY(captureAction->isEnabled());
    auto *detailCard = actressDetail->findChild<QWidget *>(QStringLiteral("PersonInfoPanel"));
    QVERIFY(detailCard);
    {
        // Activation drains queued page refreshes. Measure the same layout the shortcut captures.
        setActiveTestWindow(window);
        QTRY_VERIFY(window.isActiveWindow());
        QCOMPARE(actressDetail->currentPersonId(), *actressId);
        const auto expectedSize = actressDetail->grabDetails().size();
        QVERIFY(!expectedSize.isEmpty());
        const bool previousNativeSetting = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([previousNativeSetting] {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previousNativeSetting);
        });
        const auto path = temporaryDirectory.filePath(QStringLiteral("detail.png"));
        bool openedSaveDialog = false;
        QTimer selectFile;
        connect(&selectFile, &QTimer::timeout, &window, [&] {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            selectFile.stop();
            openedSaveDialog = true;
            dialog->setDirectory(temporaryDirectory.path());
            if (auto *fileName = dialog->findChild<QLineEdit *>(QStringLiteral("fileNameEdit")))
                fileName->setText(QStringLiteral("detail.png"));
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            if (dialog->isVisible()) dialog->reject();
        });
        selectFile.start(20);
        QTest::keyClick(window.windowHandle(), Qt::Key_C);
        QVERIFY(openedSaveDialog);
        QCOMPARE(QImage(path).size(), expectedSize);
        QCOMPARE(actressDetail->grabDetails().deviceIndependentSize(), QSizeF(detailCard->size()));
    }
    QCOMPARE(actressDetail->currentPersonId(), *actressId);
    QVERIFY(!actressDetail->findChild<ForceViewRhiWidget *>());
    emit actressDetail->editRequested(darkeye::PersonKind::Actress, *actressId);
    QCOMPARE(currentWidget()->objectName(), QStringLiteral("ModifyActressPage"));
    const auto dialogs = window.findChildren<QDialog *>();
    QVERIFY(std::ranges::none_of(dialogs, [](const QDialog *dialog) { return dialog->isVisible(); }));
    QVERIFY(window.windowTitle().startsWith(QStringLiteral("DarkEye V%1   信息 ").arg(QStringLiteral(DARKEYE_VERSION))));
}


void MainWindowSmokeTest::titleTracksExternalServiceConnections()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const darkeye::settings::Paths paths(temporaryDirectory.path(),
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QString base = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    bool extensionConnected = false;
    bool degraded = false;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, &server, [&, socket, request = QByteArray{}]() mutable {
            request += socket->readAll();
            if (!request.contains("\r\n\r\n"))
                return;
            QByteArray status = "200 OK";
            QByteArray body;
            if (request.startsWith("GET /bridge/api/v1/exist ")) {
                body = extensionConnected ? R"({"ok":true,"extension_connected":true})"
                                          : R"({"ok":true,"extension_connected":false})";
            } else if (request.startsWith("GET /v1/models ")
                       && request.toLower().contains("\r\nauthorization: bearer test-token\r\n")) {
                status = degraded ? "401 Unauthorized" : "200 OK";
                body = R"({"data":[]})";
            } else if (request.startsWith("GET /health ")) {
                body = degraded ? R"({"status":"not_ready"})" : R"({"status":"ready"})";
            } else {
                status = "404 Not Found";
            }
            socket->write("HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });

    darkeye::CrawlerSettings crawler;
    crawler.workApiBaseUrl = QUrl(base + QStringLiteral("/bridge/api/v1/work"));
    darkeye::settings::saveCrawler(crawler, paths.settingsFile());
    darkeye::TranslationSettings translation;
    translation.baseUrl = base + QStringLiteral("/v1");
    translation.apiKey = QStringLiteral("test-token");
    darkeye::settings::saveTranslation(translation, paths.settingsFile());
    const auto previousUrl = qgetenv("DARKEYE_SR_URL");
    const auto restoreUrl = qScopeGuard([&] {
        if (previousUrl.isNull()) qunsetenv("DARKEYE_SR_URL");
        else qputenv("DARKEYE_SR_URL", previousUrl);
    });
    QVERIFY(qputenv("DARKEYE_SR_URL", (base + QStringLiteral("/v1/upscale")).toUtf8()));

    darkeye::ThemeService themeService(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QString error;
    QVERIFY2(publicConnection.open(paths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(privateConnection.open(paths.privateDatabase(), false, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(publicConnection, darkeye::DatabaseKind::Public, &error),
             qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private, &error),
             qPrintable(error));
    darkeye::DesktopRuntime windowRuntime(publicConnection.database(), privateConnection.database(), paths);
    darkeye::MainWindow window(themeService, publicConnection.database(), privateConnection.database(), paths, windowRuntime);
#ifdef Q_OS_WIN
    const auto bridgeOnly = QStringLiteral("信息 ×  翻译 ✓  超分 ✓");
    const auto connected = QStringLiteral("信息 ✓  翻译 ✓  超分 ✓");
    const auto disconnected = QStringLiteral("信息 ×  翻译 ×  超分 ×");
#else
    const auto bridgeOnly = QStringLiteral("信息 🔴  翻译 🟢  超分 🟢");
    const auto connected = QStringLiteral("信息 🟢  翻译 🟢  超分 🟢");
    const auto disconnected = QStringLiteral("信息 🔴  翻译 🔴  超分 🔴");
#endif
    QTRY_VERIFY(window.windowTitle().endsWith(bridgeOnly));
    extensionConnected = true;
    QTRY_VERIFY_WITH_TIMEOUT(window.windowTitle().endsWith(connected), 7500);
    extensionConnected = false;
    degraded = true;
    QTRY_VERIFY_WITH_TIMEOUT(window.windowTitle().endsWith(disconnected), 7500);
}

void MainWindowSmokeTest::workDetailNavigationResetsFiltersOnlyWhenExcluded_data()
{
    QTest::addColumn<QString>("entry");
    QTest::newRow("home") << QStringLiteral("home");
    QTest::newRow("editor-eye-button") << QStringLiteral("work_edit");
    QTest::newRow("actress-detail") << QStringLiteral("actress_detail");
    QTest::newRow("actress-editor") << QStringLiteral("modify_actress");
}

void MainWindowSmokeTest::workDetailNavigationResetsFiltersOnlyWhenExcluded()
{
    QFETCH(QString, entry);
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::Work work;
    work.serialNumber = QStringLiteral("HOME-001");
    const auto actressId = darkeye::PersonRepository(publicDatabase.database()).create(
        darkeye::PersonKind::Actress, QStringLiteral("导航演员"), QStringLiteral("Navigation test"), &error);
    QVERIFY(actressId);
    const auto workId = darkeye::WorkRepository(publicDatabase.database()).insertComplete(work, {*actressId}, {}, {}, &error);
    QVERIFY(workId);

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(publicDatabase.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, windowRuntime);
    window.setFixedSize(1400, 700);
    window.show();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    auto *filter = window.findChild<darkeye::WorkFilter *>();
    QVERIFY(search && workspace && filter);
    filter->initialize();
    auto *serial = findWorkControl<QLineEdit>(filter, QStringLiteral("WorkSerialFilter"));
    auto *scope = findWorkControl<QComboBox>(filter, QStringLiteral("WorkScopeSelector"));
    auto *sort = findWorkControl<QComboBox>(filter, QStringLiteral("WorkSortSelector"));
    QVERIFY(serial && scope && sort);
    serial->setText(QStringLiteral("OTHER-001"));
    scope->setCurrentIndex(scope->findData(static_cast<int>(darkeye::WorkFilter::Scope::Favorites)));
    sort->setCurrentIndex(sort->findData(static_cast<int>(darkeye::WorkSortOrder::SerialAscending)));

    const QString sourceRoute = entry == QStringLiteral("home") ? entry
        : entry + u'/' + QString::number(entry == QStringLiteral("work_edit") ? *workId : *actressId);
    search->openRequested(sourceRoute);
    auto *pane = workspace->rootPane();
    auto *source = pane->contentWidget(sourceRoute);
    QVERIFY(source);
    QPushButton *eyeButton = nullptr;
    if (entry == QStringLiteral("work_edit")) {
        for (auto *button : source->findChildren<QPushButton *>()) {
            if (button->toolTip() == QStringLiteral("查看作品详情")) {
                eyeButton = button;
                break;
            }
        }
        QVERIFY(eyeButton);
        QTRY_VERIFY(eyeButton->isEnabled());
    }
    auto *home = qobject_cast<darkeye::HomePage *>(source);
    auto *personDetail = qobject_cast<darkeye::PersonDetailPage *>(source);
    auto *personEditor = qobject_cast<darkeye::PersonEditorPage *>(source);
    QVERIFY(eyeButton || home || personDetail || personEditor);
    const auto openDetail = [&] {
        if (eyeButton)
            QTest::mouseClick(eyeButton, Qt::LeftButton);
        else if (home)
            emit home->detailRequested(*workId);
        else if (personDetail)
            emit personDetail->workRequested(*workId);
        else
            emit personEditor->workLinkRequested(*workId);
    };
    openDetail();

    QCOMPARE(pane->currentContentId(), QStringLiteral("shelf"));
    QVERIFY(serial->text().isEmpty());
    QCOMPARE(scope->currentData().toInt(), static_cast<int>(darkeye::WorkFilter::Scope::Public));
    QCOMPARE(sort->currentData().toInt(), static_cast<int>(darkeye::WorkSortOrder::Random));
    auto *shelf = qobject_cast<darkeye::ShelfPage *>(pane->contentWidget(QStringLiteral("shelf")));
    QVERIFY(shelf);
    QCOMPARE(shelf->filteredWorkIds(), QSet<qint64>{*workId});
    QCOMPARE(shelf->currentWorkId(), *workId);
    QTRY_COMPARE(shelf->expandedWorkId(), *workId);

    serial->setText(work.serialNumber);
    sort->setCurrentIndex(sort->findData(static_cast<int>(darkeye::WorkSortOrder::SerialAscending)));
    QVERIFY(pane->setCurrentContentId(sourceRoute));
    openDetail();
    QCOMPARE(pane->currentContentId(), QStringLiteral("shelf"));
    QCOMPARE(serial->text(), work.serialNumber);
    QCOMPARE(sort->currentData().toInt(), static_cast<int>(darkeye::WorkSortOrder::SerialAscending));
    QTRY_COMPARE(shelf->expandedWorkId(), *workId);
}

void MainWindowSmokeTest::wikiLinksOpenWorksAndPeople()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    QFile document(QDir(paths.wikiDirectory()).filePath(QStringLiteral("wiki.md")));
    QVERIFY(document.open(QIODevice::WriteOnly));
    QVERIFY(document.write("作品链接处\n\n女优链接处\n\n男优链接处\n\n"
                           "[[WIKI-001|旧作品链接]]\n\n[[相泽南]]\n\n"
                           "[[可搜索的男优|男优姓名链接]]\n\n[[同名测试]]\n\n正文\n") > 0);
    document.close();

    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::PersonRepository people(publicDatabase.database());
    const QString actressName = QStringLiteral("可搜索的女优");
    const QString actorName = QStringLiteral("可搜索的男优");
    const auto actressId = people.create(darkeye::PersonKind::Actress, actressName, QStringLiteral("相泽南"), &error);
    const auto actorId = people.create(darkeye::PersonKind::Actor, actorName, QStringLiteral("同名测试"), &error);
    const auto namesake = people.create(darkeye::PersonKind::Actress, QStringLiteral("另一位女优"), QStringLiteral("同名测试"), &error);
    QVERIFY2(actressId && actorId && namesake, qPrintable(error));
    darkeye::WorkRepository works(publicDatabase.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("WIKI-001");
    const auto legacyId = works.insertComplete(work, {}, {}, {}, &error);
    QVERIFY2(legacyId, qPrintable(error));
    work.serialNumber = QStringLiteral("WIKI-002");
    work.chineseTitle = QStringLiteral("可搜索的作品");
    const auto insertedId = works.insertComplete(work, {*actressId}, {*actorId}, {}, &error);
    QVERIFY2(insertedId, qPrintable(error));

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(publicDatabase.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, windowRuntime);
    window.setFixedSize(1400, 800);
    window.show();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);
    search->openRequested(QStringLiteral("av"));
    auto *pane = workspace->rootPane();
    auto *wiki = pane->contentWidget(QStringLiteral("av"));
    QVERIFY(wiki);
    auto *tree = wiki->findChild<QTreeView *>(QStringLiteral("projectFileTree"));
    auto *browser = wiki->findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    auto *insertLink = wiki->findChild<QAction *>(QStringLiteral("insertWikiLinkAction"));
    QVERIFY(tree && browser && insertLink);
    auto *files = qobject_cast<QFileSystemModel *>(tree->model());
    QVERIFY(files);
    const auto documentIndex = [&] { return files->index(document.fileName()); };
    QTRY_VERIFY(tree->rootIndex().isValid() && documentIndex().isValid()
                && documentIndex().parent() == tree->rootIndex());
    tree->clicked(documentIndex());

    const auto clickLink = [browser](const QString &label) {
        const auto cursor = browser->document()->find(label);
        if (!cursor.charFormat().isAnchor()) return false;
        browser->anchorClicked(QUrl(cursor.charFormat().anchorHref()));
        return true;
    };
    const auto legacyLinkLabel = QStringLiteral("旧作品链接");
    QVERIFY2(clickLink(legacyLinkLabel), qPrintable(browser->toPlainText()));
    QTRY_COMPARE(pane->currentContentId(), QStringLiteral("shelf"));
    auto *shelf = qobject_cast<darkeye::ShelfPage *>(pane->contentWidget(QStringLiteral("shelf")));
    QVERIFY(shelf);
    QTRY_COMPARE(shelf->expandedWorkId(), *legacyId);

    const auto clickText = [browser](const QString &text) {
        auto cursor = browser->document()->find(text);
        if (cursor.isNull()) return false;
        cursor.setPosition(cursor.selectionStart() + 1);
        QTest::mouseClick(browser->viewport(), Qt::LeftButton, Qt::NoModifier, browser->cursorRect(cursor).center());
        return true;
    };
    const auto insertAndClick = [&](const QString &location, const QString &name, const QString &candidateText) {
        QVERIFY(pane->setCurrentContentId(QStringLiteral("av")));
        QVERIFY(clickText(location));
        insertLink->trigger();
        QDialog *picker = nullptr;
        for (auto *dialog : wiki->findChildren<QDialog *>(QStringLiteral("wikiLinkPicker"))) {
            if (dialog->isVisible()) picker = dialog;
        }
        QVERIFY(picker);
        auto *input = picker->findChild<QLineEdit *>();
        auto *results = picker->findChild<QListWidget *>();
        QVERIFY(input && results);
        input->setText(name);
        QCOMPARE(results->count(), 1);
        QVERIFY(results->item(0)->text().contains(candidateText));
        picker->accept();
        QTRY_VERIFY(browser->toPlainText().contains(name));
        QVERIFY(clickText(QStringLiteral("正文")));
        QVERIFY(clickLink(name));
    };
    insertAndClick(QStringLiteral("作品链接处"), work.chineseTitle, work.serialNumber);
    QTRY_COMPARE(pane->currentContentId(), QStringLiteral("shelf"));
    QTRY_COMPARE(shelf->expandedWorkId(), *insertedId);

    insertAndClick(QStringLiteral("女优链接处"), actressName, QCoreApplication::translate("Darkeye", "女演员"));
    const QString actressRoute = QStringLiteral("actress_detail/%1").arg(*actressId);
    QTRY_COMPARE(pane->currentContentId(), actressRoute);
    auto *detail = qobject_cast<darkeye::PersonDetailPage *>(pane->contentWidget(actressRoute));
    QVERIFY(detail);
    QCOMPARE(detail->currentPersonId(), *actressId);

    insertAndClick(QStringLiteral("男优链接处"), actorName, QCoreApplication::translate("Darkeye", "男演员"));
    QTRY_COMPARE(pane->currentContentId(), QStringLiteral("shelf"));
    QTRY_COMPARE(shelf->filteredWorkIds(), QSet<qint64>{*insertedId});

    QVERIFY(pane->setCurrentContentId(QStringLiteral("av")));
    QVERIFY(clickLink(QStringLiteral("相泽南")));
    QTRY_VERIFY(pane->currentContentId().startsWith(actressRoute));
    auto *detailByName = qobject_cast<darkeye::PersonDetailPage *>(pane->contentWidget(pane->currentContentId()));
    QVERIFY(detailByName);
    QCOMPARE(detailByName->currentPersonId(), *actressId);

    QVERIFY(pane->setCurrentContentId(QStringLiteral("av")));
    QVERIFY(clickLink(QStringLiteral("男优姓名链接")));
    QTRY_COMPARE(pane->currentContentId(), QStringLiteral("shelf"));

    QVERIFY(pane->setCurrentContentId(QStringLiteral("av")));
    QVERIFY(clickLink(QStringLiteral("同名测试")));
    const auto visiblePicker = [wiki]() -> QDialog * {
        for (auto *dialog : wiki->findChildren<QDialog *>(QStringLiteral("wikiLinkPicker"))) {
            if (dialog->isVisible()) return dialog;
        }
        return nullptr;
    };
    QTRY_VERIFY(visiblePicker());
    auto *results = visiblePicker()->findChild<QListWidget *>();
    QVERIFY(results);
    QCOMPARE(results->count(), 2);
    const auto actorResults = results->findItems(QCoreApplication::translate("Darkeye", "男演员"), Qt::MatchContains);
    QCOMPARE(actorResults.size(), 1);
    results->setCurrentItem(actorResults.first());
    visiblePicker()->accept();
    QTRY_COMPARE(pane->currentContentId(), QStringLiteral("shelf"));
    QTRY_COMPARE(shelf->filteredWorkIds(), QSet<qint64>{*insertedId});
}

void MainWindowSmokeTest::timelineFollowsActressAndFilteredWorks()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::PersonRepository people(publicDatabase.database());
    const auto actress = people.create(darkeye::PersonKind::Actress, QStringLiteral("人物甲"), QStringLiteral("Test A"), &error);
    const auto coStar = people.create(darkeye::PersonKind::Actress, QStringLiteral("人物乙"), {}, &error);
    QVERIFY(actress && coStar);
    auto actressDetails = people.findDetails(darkeye::PersonKind::Actress, *actress);
    QVERIFY(actressDetails);
    actressDetails->imagePath = QStringLiteral("timeline-actress.png");
    const auto portraitPath = QDir(paths.actressImageDirectory()).filePath(actressDetails->imagePath);
    QImage portrait(64, 64, QImage::Format_RGB32);
    portrait.fill(Qt::magenta);
    QVERIFY(portrait.save(portraitPath));
    QVERIFY(people.updateDetails(*actressDetails, &error));
    darkeye::WorkRepository works(publicDatabase.database());
    darkeye::Work linked, unrelated, shared;
    linked.serialNumber = QStringLiteral("TIME-001");
    linked.releaseDate = QStringLiteral("2020-01-01");
    unrelated.serialNumber = QStringLiteral("TIME-002");
    unrelated.releaseDate = QStringLiteral("2021-01-01");
    shared.serialNumber = QStringLiteral("TIME-003");
    shared.releaseDate = QStringLiteral("2022-01-01");
    const auto sharedId = works.insertComplete(shared, {*actress, *coStar}, {}, {}, &error);
    const auto linkedId = works.insertComplete(linked, {*actress}, {}, {}, &error);
    const auto unrelatedId = works.insertComplete(unrelated, {}, {}, {}, &error);
    QVERIFY(linkedId && unrelatedId && sharedId);
    const auto sharedDetails = works.findDetailsById(*sharedId);
    QVERIFY(sharedDetails && sharedDetails->actresses.size() == 2);

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(publicDatabase.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, windowRuntime);
    window.setFixedSize(1400, 500);
    window.show();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);

    auto *sourcePane = workspace->rootPane();
    const auto detailRoute = QStringLiteral("actress_detail/%1").arg(*actress);
    search->openRequested(detailRoute);
    auto *detail = sourcePane->contentWidget(detailRoute);
    QVERIFY(detail);
    QVERIFY(!detail->findChild<darkeye::ActressWorkTimeline *>());

    const auto switchRoute = QStringLiteral("actress_detail/switch");
    search->openRequested(QStringLiteral("actress_detail"));
    auto *switchDetail = qobject_cast<darkeye::PersonDetailPage *>(sourcePane->contentWidget(switchRoute));
    QVERIFY(switchDetail);
    QVERIFY(switchDetail->showPerson(sharedDetails->actresses.last().id));
    QVERIFY(sourcePane->setCurrentContentId(detailRoute));

    const auto timelineRoute = QStringLiteral("timeline");
    search->openRequested(timelineRoute);
    auto *timeline = qobject_cast<darkeye::ActressWorkTimeline *>(sourcePane->contentWidget(timelineRoute));
    QVERIFY(timeline);
    const auto thumbnails = [timeline] {
        return timeline->findChildren<darkeye::OctImage *>(QStringLiteral("TimelineActressThumbnail"));
    };
    auto *thumbnail = thumbnails().value(0);
    QVERIFY(thumbnail);
    QTRY_VERIFY(thumbnail->isVisible());
    QCOMPARE(thumbnail->source(), portraitPath);
    QTRY_VERIFY(!thumbnail->pixmap().isNull());
    QCOMPARE(thumbnail->pixmap().toImage().pixelColor(0, 0), QColor(Qt::magenta));
    const auto timelineIds = [timeline] {
        QSet<qint64> ids;
        for (const auto &work : timeline->works()) ids.insert(work.id);
        return ids;
    };
    const QSet<qint64> actressWorks{*linkedId, *sharedId};
    const QSet<qint64> unrelatedOnly{*unrelatedId};
    const QSet<qint64> allWorks{*linkedId, *unrelatedId, *sharedId};
    QCOMPARE(timelineIds(), actressWorks);
    QVERIFY(workspace->moveContent(sourcePane->paneId(), timelineRoute, sourcePane->paneId(),
                                   darkeye::myads::DropZone::Right));
    auto *timelinePane = workspace->findPaneByContentId(timelineRoute);
    QVERIFY(timelinePane && timelinePane != sourcePane);
    QCOMPARE(timelinePane->contentWidget(timelineRoute), timeline);

    workspace->setActivePane(sourcePane);
    search->openRequested(QStringLiteral("mutiwork"));
    auto *workList = qobject_cast<darkeye::WorkPage *>(sourcePane->contentWidget(QStringLiteral("mutiwork")));
    QVERIFY(workList);
    auto *serial = findWorkControl<QLineEdit>(window.findChild<darkeye::WorkFilter *>(), QStringLiteral("WorkSerialFilter"));
    QVERIFY(serial);
    auto *tags = window.findChild<darkeye::WorkFilter *>()->findChild<darkeye::WorkTagSelector *>();
    QVERIFY(tags);
    tags->clearSelection();
    QTRY_COMPARE(timelineIds(), allWorks);
    serial->setText(unrelated.serialNumber);
    QTRY_COMPARE(timelineIds(), unrelatedOnly);
    QVERIFY(thumbnails().isEmpty());
    workspace->setActivePane(timelinePane);
    QCOMPARE(timelineIds(), unrelatedOnly);

    workspace->setActivePane(sourcePane);
    search->openRequested(QStringLiteral("modify_actress/%1").arg(*actress));
    QCOMPARE(timelineIds(), actressWorks);
    QCOMPARE(thumbnails().size(), 1);
    search->openRequested(QStringLiteral("shelf"));
    auto *shelf = qobject_cast<darkeye::ShelfPage *>(sourcePane->contentWidget(QStringLiteral("shelf")));
    QVERIFY(shelf);
    auto *scene = shelf->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    QVERIFY(scene);
    QCOMPARE(shelf->filteredWorkIds(), unrelatedOnly);
    emit workList->detailRequested(*sharedId);
    QCOMPARE(shelf->filteredWorkIds(), unrelatedOnly);
    QCOMPARE(shelf->currentWorkId(), 0);
    serial->clear();
    QTRY_COMPARE(shelf->filteredWorkIds(), allWorks);
    scene->renderWidget()->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *splitter = qobject_cast<QSplitter *>(sourcePane->parentWidget());
    QVERIFY(splitter);
    splitter->setSizes({1050, 350});
    QTRY_VERIFY(scene->canExpand());
    QTRY_COMPARE(timelineIds(), allWorks);
    QVERIFY(scene->focusItem(QString::number(*sharedId)));
    QCOMPARE(scene->state(), darkeye::dvd_scene::DvdInteractionController::State::Focusing);
    QCOMPARE(shelf->focusedWorkId(), 0);
    QCOMPARE(timelineIds(), allWorks);
    QCOMPARE(switchDetail->currentPersonId(), sharedDetails->actresses.last().id);
    QTRY_COMPARE(shelf->focusedWorkId(), *sharedId);
    QCOMPARE(shelf->expandedWorkId(), 0);
    QTRY_COMPARE(switchDetail->currentPersonId(), sharedDetails->actresses.first().id);
    QCOMPARE(sourcePane->currentContentId(), QStringLiteral("shelf"));
    QTRY_COMPARE(thumbnails().size(), 2);
    QCOMPARE(timelineIds(), actressWorks);
    QCOMPARE(timeline->markerCount(), 3);
    QVERIFY(thumbnails().at(0)->y() < thumbnails().at(1)->y());

    search->openRequested(QStringLiteral("work_detail/%1").arg(*sharedId));
    QTRY_COMPARE(shelf->expandedWorkId(), *sharedId);
    QTRY_VERIFY(scene->isFullyExpanded());
    scene->toggleOpen();
    QTRY_COMPARE(shelf->expandedWorkId(), 0);
    QCOMPARE(shelf->focusedWorkId(), *sharedId);
    QCOMPARE(timelineIds(), actressWorks);
    scene->returnToShelf();
    QTRY_COMPARE(shelf->focusedWorkId(), 0);
    QTRY_VERIFY(thumbnails().isEmpty());
    QTRY_COMPARE(timelineIds(), allWorks);

    search->openRequested(QStringLiteral("work_detail/%1").arg(*unrelatedId));
    QTRY_COMPARE(shelf->expandedWorkId(), *unrelatedId);
    QTRY_COMPARE(switchDetail->currentPersonId(), 0);
    QTRY_VERIFY(timelineIds().isEmpty());
    QVERIFY(thumbnails().isEmpty());
    shelf->filterByTag(999);
    QTRY_VERIFY(timelineIds().isEmpty());

    search->openRequested(QStringLiteral("mutiwork"));
    serial->setText(unrelated.serialNumber);
    tags->clearSelection();
    QTRY_COMPARE(workList->filteredWorkIds(), unrelatedOnly);
    QTRY_COMPARE(shelf->filteredWorkIds(), unrelatedOnly);
    QCOMPARE(shelf->filteredWorks().first().id, workList->filteredWorks().first().id);
    emit workList->detailRequested(*unrelatedId);
    QCOMPARE(sourcePane->currentContentId(), QStringLiteral("shelf"));
    QCOMPARE(shelf->currentWorkId(), *unrelatedId);
    QCOMPARE(serial->text(), unrelated.serialNumber);

    const auto filterRoute = QStringLiteral("work_filters");
    search->openRequested(filterRoute);
    auto *filterPane = workspace->findPaneByContentId(filterRoute);
    QVERIFY(filterPane);
    auto *filter = filterPane->contentWidget(filterRoute);
    QVERIFY(filter && filter->isAncestorOf(tags));
    QVERIFY(workspace->moveContent(filterPane->paneId(), filterRoute, filterPane->paneId(),
                                   darkeye::myads::DropZone::Right));
    auto *movedPane = workspace->findPaneByContentId(filterRoute);
    QVERIFY(movedPane && movedPane != filterPane);
    QCOMPARE(movedPane->contentWidget(filterRoute), filter);
    QVERIFY(movedPane->removeContent(filterRoute));
    search->openRequested(filterRoute);
    QCOMPARE(workspace->findPaneByContentId(filterRoute)->contentWidget(filterRoute), filter);
    QCOMPARE(serial->text(), unrelated.serialNumber);
    QCOMPARE(shelf->filteredWorkIds(), unrelatedOnly);

    QVERIFY(workspace->findPaneByContentId(filterRoute)->removeContent(filterRoute));
    serial->clear();
    QTRY_COMPARE(shelf->filteredWorkIds(), allWorks);
    workspace->setActivePane(sourcePane);
    splitter = qobject_cast<QSplitter *>(sourcePane->parentWidget());
    QVERIFY(splitter);
    splitter->setSizes({1050, 350});
    QTRY_VERIFY(scene->canExpand());
    search->openRequested(QStringLiteral("work_detail/%1").arg(*sharedId));
    QTRY_COMPARE(shelf->expandedWorkId(), *sharedId);
    QTRY_VERIFY(scene->isFullyExpanded());

    QVERIFY(workspace->moveContent(sourcePane->paneId(), switchRoute, timelinePane->paneId(),
                                   darkeye::myads::DropZone::Center));
    workspace->setActivePane(sourcePane);
    QVERIFY(switchDetail->showPerson(*actress));
    QVERIFY(timelinePane->setCurrentContentId(switchRoute));
    QVERIFY(timelinePane->setCurrentContentId(timelineRoute));
    QTRY_COMPARE(thumbnails().size(), 1);
    QCOMPARE(timelineIds(), actressWorks);
    auto *actressButton = shelf->findChild<QToolButton *>(QStringLiteral("actress%1").arg(*coStar));
    QVERIFY(actressButton && actressButton->isVisible());
    QTest::mousePress(actressButton, Qt::LeftButton);
    QApplication::processEvents();
    QCOMPARE(thumbnails().size(), 1);
    QCOMPARE(timelineIds(), actressWorks);
    QTest::mouseRelease(actressButton, Qt::LeftButton, Qt::NoModifier, QPoint(-1, -1));
    QCOMPARE(switchDetail->currentPersonId(), *actress);
    QCOMPARE(timelineIds(), actressWorks);
    QTest::mouseClick(actressButton, Qt::LeftButton);
    QCOMPARE(switchDetail->currentPersonId(), *coStar);
    QCOMPARE(timelineIds(), QSet<qint64>{*sharedId});
    QCOMPARE(thumbnails().size(), 1);

    serial->setText(shared.serialNumber);
    QTRY_COMPARE(shelf->filteredWorkIds(), QSet<qint64>{*sharedId});
    search->openRequested(QStringLiteral("work_detail/%1").arg(*sharedId));
    QTRY_VERIFY(scene->isFullyExpanded());
    QTRY_COMPARE(timelineIds(), actressWorks);
    emit timeline->workRequested(*linkedId);
    QVERIFY(serial->text().isEmpty());
    QCOMPARE(shelf->filteredWorkIds(), allWorks);
    QTRY_COMPARE(shelf->expandedWorkId(), *linkedId);
}

void MainWindowSmokeTest::localRelationshipGraphFollowsActiveContent()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::PersonRepository people(publicDatabase.database());
    const auto actress = people.create(darkeye::PersonKind::Actress, QStringLiteral("人物甲"), QStringLiteral("Test A"), &error);
    const auto coStar = people.create(darkeye::PersonKind::Actress, QStringLiteral("人物乙"), QStringLiteral("Test B"), &error);
    QVERIFY(actress && coStar);
    QSqlQuery cupUpdate(publicDatabase.database());
    QVERIFY(cupUpdate.prepare(QStringLiteral("UPDATE actress SET cup='C' WHERE actress_id=?")));
    cupUpdate.addBindValue(*actress);
    QVERIFY(cupUpdate.exec());
    darkeye::PrivateRepository privateData(privateDatabase.database());
    QVERIFY(privateData.addFavoriteActress(*actress, QStringLiteral("Test A"), &error));
    darkeye::WorkRepository works(publicDatabase.database());
    darkeye::Work first, second;
    first.serialNumber = QStringLiteral("LOCAL-001");
    second.serialNumber = QStringLiteral("LOCAL-002");
    const auto firstActor = people.create(darkeye::PersonKind::Actor, QStringLiteral("男演员甲"), {}, &error);
    const auto secondActor = people.create(darkeye::PersonKind::Actor, QStringLiteral("男演员乙"), {}, &error);
    QVERIFY(firstActor && secondActor);
    const auto firstId = works.insertComplete(first, {*actress, *coStar}, {*firstActor}, {}, &error);
    const auto secondId = works.insertComplete(second, {}, {*secondActor}, {}, &error);
    QVERIFY(firstId && secondId);

    const QString actressNode = QStringLiteral("a%1").arg(*actress);
    const QString coStarNode = QStringLiteral("a%1").arg(*coStar);
    const QString firstNode = QStringLiteral("w%1").arg(*firstId);
    const QString secondNode = QStringLiteral("w%1").arg(*secondId);
    const QStringList linkedNodes{actressNode, firstNode};
    const QStringList sharedWorkNodes{actressNode, coStarNode, firstNode};
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(publicDatabase.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, windowRuntime);
    window.resize(1200, 800);
    window.show();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);
    auto *sourcePane = workspace->rootPane();
    QVERIFY(workspace->fillPane(sourcePane, {.contentId = QStringLiteral("placeholder")}));
    auto *graphPane = workspace->split(sourcePane, darkeye::myads::Placement::Right);
    QVERIFY(graphPane);
    const auto graphRoute = QStringLiteral("local_graph");
    workspace->setActivePane(sourcePane);
    search->openRequested(graphRoute);
    QVERIFY(workspace->moveContent(sourcePane->paneId(), graphRoute, graphPane->paneId(),
                                   darkeye::myads::DropZone::Center));
    auto *localPage = graphPane->contentWidget(graphRoute);
    QVERIFY(localPage);
    auto *localGraph = localPage->findChild<ForceViewRhiWidget *>();
    QVERIFY(localGraph);
    QCOMPARE(localGraph->getNodeIds().size(), 0);

    // A source unknown to the registry can drive the graph without route parsing.
    auto *context = window.findChild<darkeye::WorkspaceContext *>();
    QVERIFY(context);
    auto *mock = sourcePane->contentWidget(QStringLiteral("placeholder"));
    QVERIFY(mock);
    using Selection = darkeye::WorkspaceSelection;
    QSet<qint64> ids{*secondId};
    context->registerSource(mock, {[&ids] {
        return Selection::nodes(Selection::Kind::Work, ids, Selection::Scope::ExplicitSet);
    }, {}, {}});
    workspace->setActivePane(graphPane);
    workspace->setActivePane(sourcePane);
    QTRY_COMPARE(localGraph->getNodeIds(), QStringList{secondNode});
    workspace->setActivePane(graphPane);
    ids.clear();
    context->selectionChanged(mock);
    QTRY_VERIFY(localGraph->getNodeIds().isEmpty());
    ids.insert(*firstId);
    context->selectionChanged(mock);
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    QWidget observer;
    int deliveries = 0;
    context->registerConsumer(&observer, {darkeye::SelectionChannel::Graph,
        [&](const Selection &selection) {
            QCOMPARE(selection.scope, Selection::Scope::ExplicitSet);
            QCOMPARE(selection.ids, ids);
            ++deliveries;
        }, {}, {}});
    QCOMPARE(deliveries, 1);
    context->selectionChanged(mock, darkeye::SelectionChannel::Timeline);
    QCOMPARE(deliveries, 1);
    context->selectionChanged(mock);
    QCOMPARE(deliveries, 2);
    context->detach(&observer);
    context->selectionChanged(mock);
    QCOMPARE(deliveries, 2);
    context->detach(mock);
    context->selectionChanged(mock);
    QTRY_VERIFY(localGraph->getNodeIds().isEmpty());

    workspace->setActivePane(sourcePane);
    const QString actressRoute = QStringLiteral("actress_detail/%1").arg(*actress);
    search->openRequested(actressRoute);
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    search->openRequested(QStringLiteral("work_edit/%1").arg(*secondId));
    QTRY_COMPARE(localGraph->getNodeIds(), QStringList{secondNode});
    auto *editor = sourcePane->contentWidget(sourcePane->currentContentId());
    QVERIFY(editor);
    QVERIFY(!editor->findChild<ForceViewRhiWidget *>());
    search->openRequested(QStringLiteral("modify_actress/%1").arg(*actress));
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    search->openRequested(QStringLiteral("shelf"));
    auto *shelf = qobject_cast<darkeye::ShelfPage *>(sourcePane->contentWidget(QStringLiteral("shelf")));
    QVERIFY(shelf);
    auto *scene = shelf->findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    auto *splitter = qobject_cast<QSplitter *>(sourcePane->parentWidget());
    QVERIFY(scene && splitter);
    window.setFixedSize(1400, 650);
    splitter->setSizes({1050, 350});
    auto *filter = window.findChild<darkeye::WorkFilter *>();
    QVERIFY(filter);
    filter->findChild<darkeye::WorkTagSelector *>()->clearSelection();
    auto *serialFilter = findWorkControl<QLineEdit>(filter, QStringLiteral("WorkSerialFilter"));
    QVERIFY(serialFilter);
    serialFilter->setText(second.serialNumber);
    QTRY_COMPARE(shelf->filteredWorkIds(), QSet<qint64>{*secondId});
    QTRY_VERIFY(scene->canExpand());
    search->openRequested(QStringLiteral("work_detail/%1").arg(*secondId));
    QTRY_COMPARE(shelf->currentWorkId(), *secondId);
    QTRY_COMPARE(shelf->focusedWorkId(), *secondId);
    QTRY_COMPARE(shelf->expandedWorkId(), *secondId);
    QTRY_COMPARE(localGraph->getNodeIds(), QStringList{secondNode});

    // Switching tabs in the same pane updates the graph as well.
    QVERIFY(sourcePane->setCurrentContentId(actressRoute));
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    search->openRequested(QStringLiteral("mutiwork"));
    auto *serial = findWorkControl<QLineEdit>(window.findChild<darkeye::WorkFilter *>(), QStringLiteral("WorkSerialFilter"));
    QVERIFY(serial);
    auto *tags = window.findChild<darkeye::WorkFilter *>()->findChild<darkeye::WorkTagSelector *>();
    QVERIFY(tags);
    tags->clearSelection();
    serial->clear();
    QTRY_COMPARE(localGraph->getNodeIds().size(), 4);
    QVERIFY(sourcePane->setCurrentContentId(actressRoute));
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    serial->setText(second.serialNumber);
    QTRY_COMPARE(shelf->filteredWorkIds(), QSet<qint64>{*secondId});

    QList<QStringList> graphSnapshots;
    const auto recordGraph = connect(localGraph, &ForceViewRhiWidget::simulationStarted, &window,
                                     [&] { graphSnapshots.append(localGraph->getNodeIds()); });
    workspace->setActivePane(graphPane);
    emit localGraph->nodeLeftClicked(firstNode);
    QTRY_COMPARE(shelf->expandedWorkId(), *firstId);
    disconnect(recordGraph);
    QVERIFY(!graphSnapshots.isEmpty());
    for (const auto &nodes : graphSnapshots)
        QCOMPARE(nodes, sharedWorkNodes);
    QCOMPARE(workspace->activePane(), sourcePane);
    QCOMPARE(graphPane->currentContentId(), QStringLiteral("local_graph"));
    QVERIFY(sourcePane->setCurrentContentId(QStringLiteral("mutiwork")));
    serial->setText(first.serialNumber);
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    serial->setText(second.serialNumber);
    QTRY_COMPARE(localGraph->getNodeIds(), QStringList{secondNode});
    serial->setText(QStringLiteral("NO-MATCH"));
    QTRY_COMPARE(localGraph->getNodeIds().size(), 0);

    search->openRequested(QStringLiteral("actress"));
    auto *actressPage = sourcePane->contentWidget(QStringLiteral("actress"));
    QVERIFY(actressPage);
    auto *nameFilter = actressPage->findChild<QLineEdit *>();
    QVERIFY(nameFilter);
    QComboBox *scope = nullptr;
    QComboBox *cup = nullptr;
    for (auto *combo : actressPage->findChildren<QComboBox *>()) {
        if (combo->findText(QStringLiteral("收藏库范围")) >= 0) scope = combo;
        if (combo->findText(QStringLiteral("C")) >= 0) cup = combo;
    }
    QVERIFY(scope && cup);
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    cup->setCurrentIndex(cup->findText(QStringLiteral("C")));
    QTRY_COMPARE(localGraph->getNodeIds(), linkedNodes);
    cup->setCurrentIndex(0);
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    nameFilter->setText(QStringLiteral("人物乙"));
    const QStringList coStarNodes{coStarNode, firstNode};
    QTRY_COMPARE(localGraph->getNodeIds(), coStarNodes);
    scope->setCurrentIndex(scope->findText(QStringLiteral("收藏库范围")));
    QTRY_VERIFY(localGraph->getNodeIds().isEmpty());
    nameFilter->clear();
    QTRY_COMPARE(localGraph->getNodeIds(), linkedNodes);
    QVERIFY(sourcePane->setCurrentContentId(QStringLiteral("mutiwork")));
    QTRY_VERIFY(localGraph->getNodeIds().isEmpty());
    QVERIFY(sourcePane->setCurrentContentId(QStringLiteral("actress")));
    QTRY_COMPARE(localGraph->getNodeIds(), linkedNodes);

    workspace->setActivePane(graphPane);
    auto *editorPane = workspace->split(graphPane, darkeye::myads::Placement::Bottom);
    QVERIFY(editorPane);
    const auto editorRoute = QStringLiteral("work_edit/%1").arg(*secondId);
    QVERIFY(workspace->moveContent(sourcePane->paneId(), editorRoute, editorPane->paneId(),
                                   darkeye::myads::DropZone::Center));
    QVERIFY(sourcePane->setCurrentContentId(QStringLiteral("actress")));
    workspace->setActivePane(editorPane);
    QTRY_COMPARE(localGraph->getNodeIds(), QStringList{secondNode});

    auto *workScope = findWorkControl<QComboBox>(filter, QStringLiteral("WorkScopeSelector"));
    auto *actressFilter = findWorkControl<QLineEdit>(filter, QStringLiteral("WorkActressFilter"));
    QVERIFY(workScope && actressFilter);
    QVERIFY(privateData.addFavoriteWork(*firstId, first.serialNumber, &error));
    QVERIFY(privateData.addFavoriteWork(*secondId, second.serialNumber, &error));
    workScope->setCurrentIndex(workScope->findData(static_cast<int>(darkeye::WorkFilter::Scope::Favorites)));
    serial->setText(QStringLiteral("LOCAL-"));
    actressFilter->setText(QStringLiteral("旧演员"));
    QTRY_VERIFY(shelf->filteredWorkIds().isEmpty());

    darkeye::OctImage *avatar = nullptr;
    QTRY_VERIFY((avatar = actressPage->findChild<darkeye::OctImage *>(QStringLiteral("PersonCardAvatar")))
                && avatar->isVisible());
    const auto avatarCenter = avatar->rect().center();
    QTest::mousePress(avatar, Qt::LeftButton, Qt::NoModifier, avatarCenter);
    QCoreApplication::processEvents();
    QCOMPARE(workspace->activePane(), editorPane);
    QCOMPARE(localGraph->getNodeIds(), QStringList{secondNode});
    QCOMPARE(actressFilter->text(), QStringLiteral("旧演员"));

    QTest::mouseRelease(avatar, Qt::LeftButton, Qt::NoModifier, avatarCenter);
    QCOMPARE(workspace->activePane(), editorPane);
    QVERIFY(editorPane->currentContentId().startsWith(actressRoute));
    QTRY_COMPARE(localGraph->getNodeIds(), sharedWorkNodes);
    QCOMPARE(actressFilter->text(), QStringLiteral("人物甲"));
    QCOMPARE(serial->text(), QStringLiteral("LOCAL-"));
    QCOMPARE(filter->searchRequest().scope, darkeye::WorkFilter::Scope::Favorites);
    QCOMPARE(shelf->filteredWorkIds(), QSet<qint64>{*firstId});

    workspace->setActivePane(sourcePane);
    search->openRequested(QStringLiteral("actor"));
    auto *actorPage = qobject_cast<darkeye::PersonPage *>(sourcePane->contentWidget(QStringLiteral("actor")));
    QVERIFY(actorPage);
    auto *actorName = actorPage->findChild<QLineEdit *>();
    QVERIFY(actorName);
    QTRY_COMPARE(localGraph->getNodeIds().size(), 4);
    actorName->setText(QStringLiteral("男演员乙"));
    QTRY_COMPARE(actorPage->filteredPersonIds(), QSet<qint64>{*secondActor});
    QTRY_COMPARE(localGraph->getNodeIds(), QStringList{secondNode});
    actorName->setText(QStringLiteral("不存在的男演员"));
    QTRY_VERIFY(localGraph->getNodeIds().isEmpty());
    actorName->setText(QStringLiteral("男演员乙"));
    QTRY_COMPARE(localGraph->getNodeIds(), QStringList{secondNode});

    // Reopen before deferred deletion. Moving the original tab above kept
    // its subscription, but a real close must give the new tab a fresh one.
    const QPointer<QWidget> closedGraph(localPage);
    QVERIFY(graphPane->removeContent(graphRoute));
    workspace->setActivePane(sourcePane);
    search->openRequested(graphRoute);
    auto *reopened = sourcePane->contentWidget(graphRoute);
    QVERIFY(reopened && reopened != closedGraph);
    auto *replacement = reopened->findChild<ForceViewRhiWidget *>();
    QVERIFY(replacement);
    QTRY_COMPARE(replacement->getNodeIds(), QStringList{secondNode});
    search->openRequested(graphRoute);
    QCOMPARE(sourcePane->contentWidget(graphRoute), reopened);
    QTRY_VERIFY(!closedGraph);
    QVERIFY(sourcePane->setCurrentContentId(QStringLiteral("actor")));
    actorName->setText(QStringLiteral("不存在的男演员"));
    QTRY_VERIFY(actorPage->filteredPersonIds().isEmpty());
    // A hidden graph coalesces snapshot updates until its next show event.
    QVERIFY(sourcePane->setCurrentContentId(graphRoute));
    QTRY_VERIFY(replacement->isVisible());
    QTRY_VERIFY(replacement->getNodeIds().isEmpty());
}

void MainWindowSmokeTest::localRelationshipGraphFollowsBirthplaceSelection()
{
    QTemporaryDir directory;
    const darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));

    QSqlQuery query(publicDatabase.database());
    QVERIFY(query.exec(QStringLiteral("INSERT INTO actress(actress_id, birthplace) VALUES "
                                      "(1, '東京都'), (2, '大阪府'), (3, '東京都')")));
    darkeye::WorkRepository works(publicDatabase.database());
    darkeye::Work shared, tokyo;
    shared.serialNumber = QStringLiteral("REGION-001");
    tokyo.serialNumber = QStringLiteral("REGION-002");
    const auto sharedId = works.insertComplete(shared, {1, 2}, {}, {}, &error);
    const auto tokyoId = works.insertComplete(tokyo, {3}, {}, {}, &error);
    QVERIFY2(sharedId && tokyoId, qPrintable(error));
    const auto sharedNode = QStringLiteral("w%1").arg(*sharedId);
    const auto tokyoNode = QStringLiteral("w%1").arg(*tokyoId);

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(publicDatabase.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, windowRuntime);
    window.resize(1200, 800);
    window.show();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);
    const auto birthplaceRoute = QStringLiteral("actress_birthplace");
    search->openRequested(birthplaceRoute);
    auto *sourcePane = workspace->findPaneByContentId(birthplaceRoute);
    QVERIFY(sourcePane);
    auto *birthplace = qobject_cast<darkeye::ActressBirthplacePage *>(sourcePane->contentWidget(birthplaceRoute));
    QVERIFY(birthplace);
    auto *graphPane = workspace->split(sourcePane, darkeye::myads::Placement::Right);
    QVERIFY(graphPane);
    workspace->setActivePane(graphPane);
    const auto graphRoute = QStringLiteral("local_graph");
    search->openRequested(graphRoute);
    auto *localPage = graphPane->contentWidget(graphRoute);
    QVERIFY(localPage);
    auto *graph = localPage->findChild<ForceViewRhiWidget *>();
    QVERIFY(graph);
    QTRY_VERIFY(graph->getNodeIds().isEmpty());

    QListWidget *ranking = nullptr;
    for (auto *list : birthplace->findChildren<QListWidget *>()) {
        if (list->accessibleName() == QStringLiteral("地区排名"))
            ranking = list;
    }
    QVERIFY(ranking);
    QCOMPARE(ranking->count(), 2);
    workspace->setActivePane(sourcePane);
    ranking->setCurrentRow(0);
    QTRY_COMPARE(graph->getNodeIds(), (QStringList{QStringLiteral("a1"), QStringLiteral("a3"), sharedNode, tokyoNode}));
    ranking->setCurrentRow(1);
    QTRY_COMPARE(graph->getNodeIds(), (QStringList{QStringLiteral("a2"), sharedNode}));

    QVERIFY(query.exec(QStringLiteral("UPDATE actress SET birthplace='大阪府' WHERE actress_id=1")));
    birthplace->refresh();
    QTRY_COMPARE(graph->getNodeIds(), (QStringList{QStringLiteral("a1"), QStringLiteral("a2"), sharedNode}));
}

void MainWindowSmokeTest::dynamicRelationshipGraphSettingsPersist()
{
    QTemporaryDir directory;
    const darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::PersonRepository people(publicDatabase.database());
    const auto actress = people.create(darkeye::PersonKind::Actress, QStringLiteral("人物"), QStringLiteral("Test"), &error);
    QVERIFY(actress);
    darkeye::WorkRepository works(publicDatabase.database());
    darkeye::Work first, second;
    first.serialNumber = QStringLiteral("GRAPH-001");
    second.serialNumber = QStringLiteral("GRAPH-002");
    const auto firstId = works.insertComplete(first, {*actress}, {}, {}, &error);
    const auto secondId = works.insertComplete(second, {*actress}, {}, {}, &error);
    QVERIFY(firstId && secondId);

    const QString localRoute = QStringLiteral("local_graph");
    const QString firstRoute = QStringLiteral("work_edit/%1").arg(*firstId);
    const QString secondNode = QStringLiteral("w%1").arg(*secondId);
    const QString localColorValue = QStringLiteral("#654321");
    const auto control = [](QWidget *page, const QString &key) -> QWidget * {
        for (auto *child : page->findChildren<QWidget *>()) {
            if (child->property("graphSetting").toString() == key)
                return child;
        }
        return nullptr;
    };
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    for (bool reopening : {false, true}) {
        QVERIFY(saveEmptyWorkspace(paths));
        darkeye::DesktopRuntime windowRuntime(publicDatabase.database(), privateDatabase.database(), paths);
        darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, windowRuntime);
        window.resize(1200, 800);
        auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
        auto *search = window.findChild<darkeye::WorkspaceSearch *>();
        QVERIFY(workspace && search);
        auto *sourcePane = workspace->rootPane();
        auto *graphPane = workspace->split(sourcePane, darkeye::myads::Placement::Right);
        QVERIFY(graphPane);
        workspace->setActivePane(sourcePane);
        search->openRequested(firstRoute);
        search->openRequested(localRoute);
        QVERIFY(workspace->moveContent(sourcePane->paneId(), localRoute, graphPane->paneId(),
                                       darkeye::myads::DropZone::Center));
        auto *localPage = graphPane->contentWidget(localRoute);
        QVERIFY(localPage);
        auto *localGraph = localPage->findChild<ForceViewRhiWidget *>();
        auto *localSize = qobject_cast<QSlider *>(control(localPage, QStringLiteral("NodeSize")));
        auto *localDepth = qobject_cast<QSlider *>(control(localPage, QStringLiteral("GraphNeighborDepth")));
        auto *localColor = qobject_cast<darkeye::ColorPicker *>(control(localPage, QStringLiteral("NodeColor/work")));
        auto *localArrows = qobject_cast<QAbstractButton *>(control(localPage, QStringLiteral("ArrowEnabled")));
        QVERIFY(localGraph && localSize && localDepth && localColor && localArrows);
        window.show();
        if (!reopening) {
            QCOMPARE(localSize->value(), 100);
            QTRY_VERIFY(localGraph->getNodeIds().contains(secondNode));
            localSize->setValue(175);
            localDepth->setValue(1);
            localColor->setColor(localColorValue);
            localArrows->setChecked(false);
        }
        QCOMPARE(localSize->value(), 175);
        QCOMPARE(localDepth->value(), 1);
        QCOMPARE(localColor->color(), localColorValue);
        QVERIFY(!localArrows->isChecked());
        QTRY_COMPARE(localGraph->getNodeIds().size(), 2);
        QVERIFY(!localGraph->getNodeIds().contains(secondNode));
    }
}

namespace {
// Workspace tests need writable data, but do not need a copy of the bundled wiki and docs.
struct WorkspaceDirectories
{
    QTemporaryDir root{QDir::temp().filePath(QStringLiteral("workspace-XXXXXX"))};
    darkeye::settings::Paths paths{QCoreApplication::applicationDirPath(), root.path(), {},
                                   root.filePath(QStringLiteral("avwiki")),
                                   root.filePath(QStringLiteral("docs"))};
    QString error;

    bool initialize()
    {
        if (!root.isValid()) {
            error = root.errorString();
            return false;
        }
        if (!QDir().mkpath(paths.wikiDirectory()) || !QDir().mkpath(paths.documentationDirectory())) {
            error = QStringLiteral("Cannot create test folders in %1").arg(root.path());
            return false;
        }
        return paths.ensureRuntimeDirectories(&error);
    }

};
} // namespace

void MainWindowSmokeTest::workspaceSearchShortcutsOpenBothModes()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.resize(1200, 800);
    window.show();
    window.raise();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    setActiveTestWindow(window);
    QVERIFY(window.isActiveWindow());

#ifdef Q_OS_MACOS
    auto *menu = window.findChild<QMenu *>(QStringLiteral("workspaceMenu"));
    QVERIFY(menu);
    QCOMPARE(menu->actions(), (QList<QAction *>{
        window.findChild<QAction *>(QStringLiteral("workspace_search")),
        window.findChild<QAction *>(QStringLiteral("workspace_commands")),
        window.findChild<QAction *>(QStringLiteral("open_settings")),
        window.findChild<QAction *>(QStringLiteral("close_tab"))}));
    QVERIFY(menu->toNSMenu());
#endif
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    QVERIFY(search && !search->isVisible());
    auto *backdrop = window.findChild<QWidget *>(QStringLiteral("workspacePopupBackdrop"));
    QVERIFY(backdrop && !backdrop->isVisible());
    auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
    QVERIFY(input && results);

    QTest::keyClick(window.windowHandle(), Qt::Key_O, Qt::ControlModifier);
    QTRY_VERIFY(input->hasFocus());
    QVERIFY(backdrop->isVisible());
    QVERIFY(results->isHidden());
    QCOMPARE(search->y(), window.centralWidget()->height() / 6);
    QTest::keyClick(window.windowHandle(), Qt::Key_P, Qt::ControlModifier);
    QTRY_VERIFY(input->hasFocus() && results->isVisible());
    QVERIFY(backdrop->isVisible());
    QVERIFY(results->count() > 0);
    QCOMPARE(search->y(), window.centralWidget()->height() / 6);
    QVERIFY(search->y() + search->height() <= window.centralWidget()->height() - search->y());

    window.resize(1200, 600);
    QTRY_COMPARE(search->y(), window.centralWidget()->height() / 6);
    QCOMPARE(backdrop->geometry(), window.centralWidget()->rect());
    QCOMPARE(search->y() + search->height(), window.centralWidget()->height() - search->y());
    QTRY_VERIFY(results->verticalScrollBar()->maximum() > 0);

    auto *viewport = results->viewport();
    const auto rowPoint = [results](int row) {
        const QRect rect = results->visualItemRect(results->item(row));
        return QPoint(rect.left() + rect.width() * 3 / 4, rect.center().y());
    };
    const int selectedRow = results->currentRow();
    QVERIFY(results->count() >= 3);
    const int firstHoverRow = selectedRow == 1 ? 0 : 1;
    const int secondHoverRow = selectedRow == 2 ? 0 : 2;
    const auto moveToResultRow = [&window, viewport, &rowPoint](int row) {
        const QPoint pos = rowPoint(row);
        const QPoint windowPos = viewport->mapTo(&window, pos);
        const QPoint globalPos = viewport->mapToGlobal(pos);
        QEnterEvent enter(pos, windowPos, globalPos);
        QApplication::sendEvent(viewport, &enter);
        QMouseEvent move(QEvent::MouseMove, pos, windowPos, globalPos,
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &move);
    };
    for (const auto theme : {darkeye::ThemeId::Dark, darkeye::ThemeId::Light}) {
        QVERIFY(themes.setTheme(theme));
        const auto palette = results->palette();
        QVERIFY(palette.color(QPalette::Base) != palette.color(QPalette::AlternateBase));
        const QString styleSheet = qApp->styleSheet();
        QVERIFY(styleDeclares(styleSheet, QStringLiteral("QFrame#WorkspaceSearch[searchPopup=\"true\"] QListWidget#workspaceSearchResults"),
                              QStringLiteral("background-color: %1").arg(themes.currentTokens().background)));
        QVERIFY(styleDeclares(styleSheet, QStringLiteral("QFrame#WorkspaceSearch[searchPopup=\"true\"] QListWidget#workspaceSearchResults"),
                              QStringLiteral("selection-background-color: %1").arg(themes.currentTokens().primary)));
        QCOMPARE(results->currentRow(), selectedRow);
        moveToResultRow(firstHoverRow);
        // Hovering previews a row without stealing the keyboard selection.
        QCOMPARE(results->currentRow(), selectedRow);
        moveToResultRow(secondHoverRow);
        QCOMPARE(results->currentRow(), selectedRow);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(viewport, &leave);
        QCOMPARE(results->currentRow(), selectedRow);
    }

    input->setText(QStringLiteral("帮助"));
    QTRY_COMPARE(results->count(), 2);
    input->setText(QStringLiteral("在线帮助"));
    QTRY_VERIFY(results->count() == 1 &&
                results->item(0)->text() == QStringLiteral("命令 · 在线帮助"));
    QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "captureOpenedUrl");
    QTest::keyClick(input, Qt::Key_Return);
    QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
    QCOMPARE(m_openedUrl, darkeye::utils::documentationUrl());
    QVERIFY(search->isHidden());

    QTest::keyClick(window.windowHandle(), Qt::Key_P, Qt::ControlModifier);
    QTRY_VERIFY(input->hasFocus() && results->isVisible());
    input->setText(QStringLiteral("github"));
    QTRY_VERIFY(results->count() == 1 &&
                results->item(0)->text() == QStringLiteral("命令 · GitHub 项目仓库"));
    QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "captureOpenedUrl");
    QTest::mouseClick(results->viewport(), Qt::LeftButton, Qt::NoModifier,
                      results->visualItemRect(results->item(0)).center());
    QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
    QCOMPARE(m_openedUrl, QUrl(QStringLiteral("https://github.com/gty5678/darkeye")));
    QVERIFY(search->isHidden());
    QVERIFY(backdrop->isHidden());
}

void MainWindowSmokeTest::settingsThemeSwitchPreservesCustomPrimary()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    auto *openSettings = window.findChild<QAction *>(QStringLiteral("open_settings"));
    QVERIFY(openSettings);
    openSettings->trigger();
    auto *selector = findThemeSelector(&window);
    auto *picker = window.findChild<darkeye::ColorPicker *>();
    QVERIFY(selector && picker);

    const darkeye::OklchColor color{0.55f, 0.15f, 245.0f};
    const QString expected = color.hex(darkeye::ThemeService::colorMode()).toLower();
    emit picker->oklchConfirmed(color);
    QCOMPARE(themes.customPrimary(), expected);
    for (const auto theme : darkeye::ThemeService::availableThemes())
    {
        if (theme == darkeye::ThemeId::Light) continue;
        const int index = selector->findData(static_cast<int>(theme));
        QVERIFY(index >= 0);
        selector->setCurrentIndex(index);
        QCOMPARE(themes.current(), theme);
        selector->setCurrentIndex(selector->findData(static_cast<int>(darkeye::ThemeId::Light)));
        QCOMPARE(themes.current(), darkeye::ThemeId::Light);
        QCOMPARE(themes.customPrimary(), expected);
        QCOMPARE(picker->color(), expected);
    }
    const auto saved = darkeye::settings::app(paths.settingsFile());
    QCOMPARE(saved.customPrimaryOklch, color.toString());
    QCOMPARE(saved.customPrimary, color.hex(darkeye::ThemeTokens::defaultColorSpace));
}

void MainWindowSmokeTest::commandLocksAllActressAvatars()
{
    using namespace darkeye;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    SqliteConnection database, privateDatabase;
    QVERIFY(database.open(paths.publicDatabase(), false));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(database, DatabaseKind::Public));
    QVERIFY(SchemaManager::initializeEmptyDatabase(privateDatabase, DatabaseKind::Private));

    PersonRepository people(database.database());
    const auto first = people.create(PersonKind::Actress, QStringLiteral("甲"), {});
    const auto second = people.create(PersonKind::Actress, QStringLiteral("乙"), {});
    const auto actor = people.create(PersonKind::Actor, QStringLiteral("丙"), {});
    QVERIFY(first && second && actor);
    auto actress = people.findDetails(PersonKind::Actress, *first);
    QVERIFY(actress);
    actress->imagePath = QStringLiteral("portrait.jpg");
    QVERIFY(people.updateDetails(*actress));

    ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    window.show();
    auto *commands = window.findChild<QAction *>(QStringLiteral("workspace_commands"));
    auto *search = window.findChild<WorkspaceSearch *>();
    QVERIFY(commands && search);
    auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
    QVERIFY(input && results);

    search->openRequested(QStringLiteral("modify_actress/%1").arg(*first));
    auto *editor = window.findChild<QWidget *>(QStringLiteral("ModifyActressPage"));
    QVERIFY(editor);
    QCheckBox *avatarLock = nullptr;
    for (auto *box : editor->findChildren<QCheckBox *>())
        if (box->property("testId") == QStringLiteral("PersonAvatarLockInput"))
            avatarLock = box;
    QVERIFY(avatarLock && !avatarLock->isChecked());
    QLineEdit *birthday = nullptr;
    for (auto *field : editor->findChildren<QLineEdit *>())
        if (field->property("testId") == QStringLiteral("PersonBirthdayInput"))
            birthday = field;
    QVERIFY(birthday);
    birthday->setText(QStringLiteral("2000-01-01"));

    commands->trigger();
    input->setText(QStringLiteral("锁定所有女优头像"));
    QTRY_COMPARE(results->count(), 1);
    QTest::keyClick(input, Qt::Key_Return);

    QVERIFY(avatarLock->isChecked());
    QCOMPARE(birthday->text(), QStringLiteral("2000-01-01"));
    QVERIFY(!people.allowsCrawledAvatar(PersonKind::Actress, *first));
    QVERIFY(!people.allowsCrawledAvatar(PersonKind::Actress, *second));
    QVERIFY(people.allowsCrawledAvatar(PersonKind::Actor, *actor));
    const auto saved = people.findDetails(PersonKind::Actress, *first);
    QVERIFY(saved);
    QCOMPARE(saved->imagePath, actress->imagePath);
    QVERIFY(saved->birthday.isEmpty());
    QCOMPARE(people.lockAllActressAvatars(), std::optional<qint64>(0));
}

void MainWindowSmokeTest::settingsCommandsOpenExistingOperations()
{
    const bool usedQtDialogs = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogPreference = qScopeGuard([usedQtDialogs] {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, usedQtDialogs);
    });
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.resize(1200, 800);
    window.show();

    auto *commands = window.findChild<QAction *>(QStringLiteral("workspace_commands"));
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    QVERIFY(commands && search);
    auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
    QVERIFY(input && results);
    commands->trigger();
    QTRY_VERIFY(results->isVisible());
    input->setText(QStringLiteral("数据库运维"));
    QTRY_COMPARE(results->count(), 13);
    const auto cleanup = results->findItems(
        QStringLiteral("命令 · 数据库运维 · 数据库清理碎片"), Qt::MatchExactly);
    QCOMPARE(cleanup.size(), 1);
    results->scrollToItem(cleanup.first());
    class ConfirmationObserver final : public QObject
    {
    public:
        bool shown = false;
        QWidget *parent = nullptr;

    protected:
        bool eventFilter(QObject *object, QEvent *event) override
        {
            if (event->type() != QEvent::Show) return false;
            auto *message = qobject_cast<QMessageBox *>(object);
            if (!message || !message->text().contains(QStringLiteral("先创建本地备份"))) return false;
            shown = true;
            parent = message->parentWidget();
            QTimer::singleShot(0, message, [message] { message->done(QMessageBox::No); });
            return false;
        }
    } confirmation;
    qApp->installEventFilter(&confirmation);

    QTest::mouseClick(results->viewport(), Qt::LeftButton, Qt::NoModifier,
                      results->visualItemRect(cleanup.first()).center());
    auto *settings = window.findChild<darkeye::SettingsDialog *>();
    QVERIFY(settings && settings->isHidden());
    QTRY_VERIFY_WITH_TIMEOUT(confirmation.shown, 2000);
    QCOMPARE(confirmation.parent, &window);
    QVERIFY(settings->isHidden());
    QVERIFY(search->isHidden());

    auto *openSettings = window.findChild<QAction *>(QStringLiteral("open_settings"));
    QVERIFY(openSettings);
    openSettings->trigger();
    QVERIFY(settings->isVisible());
    auto *themeSelector = findThemeSelector(settings);
    QVERIFY(themeSelector && themeSelector->isVisible());
}

void MainWindowSmokeTest::batchCoverUpscaleSavesOldestEligibleWork()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const darkeye::settings::Paths paths(temp.path(), temp.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    darkeye::SqliteConnection database;
    QString error;
    QVERIFY2(database.open(paths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 database, darkeye::DatabaseKind::Public, &error), qPrintable(error));

    const QDir covers(paths.workCoverDirectory());
    QImage original(16, 12, QImage::Format_RGB32);
    original.fill(Qt::green);
    darkeye::WorkRepository repository(database.database());
    const auto insert = [&](const QString &serial, const QString &date, bool deleted = false) {
        darkeye::Work work;
        work.serialNumber = serial;
        work.releaseDate = date;
        work.imageUrl = serial + QStringLiteral(".png");
        work.deleted = deleted;
        if (!original.save(covers.filePath(work.imageUrl)))
            return std::optional<qint64>{};
        return repository.insertComplete(work, {}, {}, {}, &error);
    };
    const auto september = insert(QStringLiteral("BATCH-002"), QStringLiteral("2019-09-30"));
    const auto oldest = insert(QStringLiteral("BATCH-001"), QStringLiteral("2017-05-20"));
    const auto october = insert(QStringLiteral("BATCH-003"), QStringLiteral("2019-10-01"));
    const auto existing = insert(QStringLiteral("BATCH-004"), QStringLiteral("2016-01-01"));
    const auto deleted = insert(QStringLiteral("BATCH-005"), QStringLiteral("2015-01-01"), true);
    const auto undated = insert(QStringLiteral("BATCH-006"), QString{});
    QVERIFY2(september && oldest && october && existing && deleted && undated, qPrintable(error));
    const auto customPath = QStringLiteral("custom.jpg");
    const auto existingWork = repository.findById(*existing);
    QVERIFY(existingWork);
    QVERIFY(repository.updateCustomCover(*existingWork, customPath, &error));
    QCOMPARE(repository.workIdsWithoutAlternateCoverBefore(QStringLiteral("2019-10-01"), &error),
             (QList<qint64>{*oldest, *september}));
    QVERIFY2(error.isEmpty(), qPrintable(error));

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QImage enhanced(original.size() * 2, QImage::Format_RGB32);
    enhanced.fill(Qt::blue);
    QByteArray png;
    QBuffer output(&png);
    QVERIFY(output.open(QIODevice::WriteOnly));
    QVERIFY(enhanced.save(&output, "PNG"));
    int requests = 0;
    connect(&server, &QTcpServer::newConnection, this, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, &server,
                [&, socket, request = QByteArray{}]() mutable {
            request += socket->readAll();
            const qsizetype headersEnd = request.indexOf("\r\n\r\n");
            if (headersEnd < 0)
                return;
            qsizetype length = -1;
            for (const auto &header : request.left(headersEnd).split('\n'))
                if (header.toLower().startsWith("content-length:"))
                    length = header.mid(15).trimmed().toLongLong();
            if (length < 0 || request.size() < headersEnd + 4 + length)
                return;
            ++requests;
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: "
                          + QByteArray::number(png.size()) + "\r\nConnection: close\r\n\r\n" + png);
            socket->disconnectFromHost();
        });
    });
    const auto previousUrl = qgetenv("DARKEYE_SR_URL");
    const auto restoreUrl = qScopeGuard([&] {
        if (previousUrl.isNull()) qunsetenv("DARKEYE_SR_URL");
        else qputenv("DARKEYE_SR_URL", previousUrl);
    });
    QVERIFY(qputenv("DARKEYE_SR_URL", "http://127.0.0.1:"
                    + QByteArray::number(server.serverPort()) + "/v1/upscale"));

    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime(database.database(), {}, paths);
    darkeye::MainWindow window(themes, database.database(), {}, paths, windowRuntime);
    window.resize(1200, 800);
    window.show();
    auto *commands = window.findChild<QAction *>(QStringLiteral("workspace_commands"));
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    QVERIFY(commands && search);
    auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
    QVERIFY(input && results);
    commands->trigger();
    input->setText(QStringLiteral("批量超分"));
    QTRY_COMPARE(results->count(), 1);
    results->setCurrentRow(0);
    QTest::keyClick(input, Qt::Key_Return);

    const auto savedPath = QStringLiteral("BATCH-001-upscale.jpg");
    QTRY_COMPARE(repository.findById(*oldest).value_or(darkeye::Work{}).image2Url, savedPath);
    QCOMPARE(QImage(covers.filePath(savedPath)).size(), enhanced.size());
    QCOMPARE(QImage(covers.filePath(QStringLiteral("BATCH-001.png")))
                 .convertToFormat(original.format()), original);
    QCOMPARE(repository.findById(*existing)->image2Url, customPath);
    QVERIFY(repository.findById(*october)->image2Url.isEmpty());

    search->openRequested(QStringLiteral("batch_cover_upscale_before_2019_10"));
    QTest::qWait(200);
    QCOMPARE(requests, 1);
    QVERIFY(repository.findById(*september)->image2Url.isEmpty());
}

void MainWindowSmokeTest::savesLoadsAndDeletesNamedWorkspaces()
{
    using darkeye::myads::SidebarSide;
    using darkeye::myads::WorkspaceWidget;
    using darkeye::WorkspaceSearch;

    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    darkeye::ThemeService themes(*qApp);
    const auto runCommand = [](darkeye::MainWindow &window, const QString &query) {
        auto *commands = window.findChild<QAction *>(QStringLiteral("workspace_commands"));
        auto *input = window.findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
        auto *results = window.findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
        QVERIFY(commands && input && results);
        commands->trigger();
        input->setText(query);
        QCOMPARE(results->count(), 1);
        QTest::keyClick(input, Qt::Key_Return);
    };

    const auto navigationButton = [](darkeye::MainWindow &window, const QString &id) -> QPushButton * {
        const auto *bar = window.findChild<QWidget *>(QStringLiteral("pageNavigationBar"));
        if (!bar) return nullptr;
        for (auto *button : bar->findChildren<QPushButton *>()) {
            if (button->property("navigationId").toString() == id) return button;
        }
        return nullptr;
    };
    const auto savedBrowsingId = QStringLiteral("saved_workspace/浏览");
    const auto savedResearchId = QStringLiteral("saved_workspace/研究 / 收藏");

    {
        darkeye::DesktopRuntime windowRuntime({}, {}, temp.paths);
        darkeye::MainWindow window(themes, {}, {}, temp.paths, windowRuntime);
        window.show();
        setActiveTestWindow(window);
        auto *workspace = window.findChild<WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
        auto *search = window.findChild<WorkspaceSearch *>();
        auto *results = window.findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
        QVERIFY(workspace && search && results);
        runCommand(window, QStringLiteral("加载工作区"));
        QCOMPARE(results->count(), 1);
        QCOMPARE(results->item(0)->text(), QStringLiteral("还没有保存的工作区"));

        const auto save = [&](const QString &name) {
            bool enteredName = false;
            QTimer nameEntry;
            nameEntry.setSingleShot(true);
            connect(&nameEntry, &QTimer::timeout, &window, [&] {
                if (auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                    dialog->setTextValue(name);
                    enteredName = true;
                    dialog->accept();
                }
            });
            nameEntry.start(0);
            auto *button = navigationButton(window, QStringLiteral("save_workspace"));
            QVERIFY(button);
            button->click();
            QVERIFY(enteredName);
            QVERIFY(navigationButton(window, QStringLiteral("saved_workspace/") + name));
        };
        workspace->setSidebarOpen(SidebarSide::Right, false);
        save(QStringLiteral("研究 / 收藏"));
        runCommand(window, QStringLiteral("恢复预设工作区布局 · 纯浏览"));
        QCOMPARE(workspace->panes().size(), 1);
        save(QStringLiteral("浏览"));
        QVERIFY(window.close());
    }

    darkeye::DesktopRuntime windowRuntime({}, {}, temp.paths);
    darkeye::MainWindow window(themes, {}, {}, temp.paths, windowRuntime);
    window.show();
    setActiveTestWindow(window);
    auto *workspace = window.findChild<WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    auto *search = window.findChild<WorkspaceSearch *>();
    auto *input = window.findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    auto *results = window.findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
    QVERIFY(workspace && search && input && results);
    QCOMPARE(workspace->panes().size(), 1);
    runCommand(window, QStringLiteral("加载工作区"));
    QVERIFY(search->isVisible());
    QCOMPARE(results->count(), 2);
    input->setText(QStringLiteral("收藏"));
    QCOMPARE(results->count(), 1);
    QCOMPARE(results->item(0)->text(), QStringLiteral("研究 / 收藏"));
    QTest::keyClick(input, Qt::Key_Return);
    QVERIFY(!search->isVisible());
    QCOMPARE(workspace->panes().size(), 2);
    QCOMPARE(workspace->activePane()->currentContentId(), QStringLiteral("shelf"));
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));

    auto *savedBrowsing = navigationButton(window, savedBrowsingId);
    auto *savedResearch = navigationButton(window, savedResearchId);
    auto *statistics = navigationButton(window, QStringLiteral("restore_statistics_workspace_preset"));
    QVERIFY(savedBrowsing && savedResearch && statistics);
    QVERIFY(statistics->mapTo(&window, QPoint()).y() < savedBrowsing->mapTo(&window, QPoint()).y());
    QVERIFY(statistics->mapTo(&window, QPoint()).y() < savedResearch->mapTo(&window, QPoint()).y());
    savedBrowsing->click();
    QCOMPARE(workspace->panes().size(), 1);
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));

    const auto deleteBrowsing = [&](QMessageBox::StandardButton answer) {
        runCommand(window, QStringLiteral("删除工作区"));
        QVERIFY(search->isVisible());
        input->setText(QStringLiteral("浏览"));
        QCOMPARE(results->count(), 1);
        QCOMPARE(results->item(0)->text(), QStringLiteral("浏览"));
        bool confirmed = false;
        QTimer confirmation;
        confirmation.setSingleShot(true);
        connect(&confirmation, &QTimer::timeout, &window, [&] {
            if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                confirmed = dialog->text().contains(QStringLiteral("浏览")) &&
                    dialog->defaultButton() == dialog->button(QMessageBox::No);
                dialog->button(answer)->click();
            }
        });
        confirmation.start(0);
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(confirmed);
    };
    deleteBrowsing(QMessageBox::No);
    runCommand(window, QStringLiteral("加载工作区"));
    QCOMPARE(results->count(), 2);

    deleteBrowsing(QMessageBox::Yes);
    QVERIFY(!navigationButton(window, savedBrowsingId));
    QVERIFY(navigationButton(window, savedResearchId));
    QCOMPARE(workspace->panes().size(), 1);
    QCOMPARE(workspace->activePane()->currentContentId(), QStringLiteral("shelf"));
    runCommand(window, QStringLiteral("加载工作区"));
    QCOMPARE(results->count(), 1);
    QCOMPARE(results->item(0)->text(), QStringLiteral("研究 / 收藏"));
}

void MainWindowSmokeTest::restoresBrowsingWorkspacePreset()
{
    using darkeye::myads::SidebarSide;
    using darkeye::myads::WorkspaceWidget;

    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    darkeye::SqliteConnection publicDatabase, privateDatabase;
    QString error;
    QVERIFY(publicDatabase.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicDatabase, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    const auto actressId = darkeye::PersonRepository(publicDatabase.database()).create(
        darkeye::PersonKind::Actress, QStringLiteral("图谱测试"), {}, &error);
    QVERIFY(actressId);
    darkeye::Work work;
    work.serialNumber = QStringLiteral("GRAPH-001");
    const auto workId = darkeye::WorkRepository(publicDatabase.database()).insertComplete(
        work, {*actressId}, {}, {}, &error);
    QVERIFY(workId);
    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime(publicDatabase.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, publicDatabase.database(), privateDatabase.database(), paths, windowRuntime);
    window.setFixedSize(1500, 950);
    window.show();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());

    auto *workspace = window.findChild<WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    auto *commands = window.findChild<QAction *>(QStringLiteral("workspace_commands"));
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    QVERIFY(workspace && commands && search);
    auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
    QVERIFY(input && results);
    const auto runCommand = [&](const QString &query) {
        commands->trigger();
        input->setText(query);
        QTRY_COMPARE(results->count(), 1);
        results->setCurrentRow(0);
        QTest::keyClick(input, Qt::Key_Return);
    };
    QCOMPARE(workspace->panes().size(), 2);
    QCOMPARE(workspace->activePane()->currentContentId(), QStringLiteral("shelf"));
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    auto *shelf = workspace->rootPane()->contentWidget(QStringLiteral("shelf"));
    QVERIFY(shelf);
    runCommand(QStringLiteral("作品展厅"));
    QVERIFY(workspace->findPaneByContentId(QStringLiteral("home")));

    runCommand(QStringLiteral("恢复预设工作区布局 · 纯浏览"));
    const auto browsingPanes = workspace->panes();
    QCOMPARE(browsingPanes.size(), 1);
    QCOMPARE(browsingPanes.first()->contentIds(), (QStringList{
        QStringLiteral("shelf"), QStringLiteral("actor"), QStringLiteral("actress")}));
    QCOMPARE(browsingPanes.first()->currentContentId(), QStringLiteral("shelf"));
    QCOMPARE(browsingPanes.first()->contentWidget(QStringLiteral("shelf")), shelf);
    QCOMPARE(workspace->activePane(), browsingPanes.first());
    QVERIFY(!workspace->findPaneByContentId(QStringLiteral("home")));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
    QCOMPARE(workspace->sidebarPane(SidebarSide::Left)->contentIds(), QStringList{QStringLiteral("work_filters")});
    auto *browsingGraph = workspace->sidebarPane(SidebarSide::Right);
    QCOMPARE(browsingGraph->contentIds(), QStringList{QStringLiteral("local_graph")});
    auto *browsingDetail = workspace->findPaneByContentId(QStringLiteral("actress_detail/switch"));
    QVERIFY(browsingDetail);
    QVERIFY(workspace->isSidebar(browsingDetail));
    QCOMPARE(browsingDetail->contentIds(), QStringList{QStringLiteral("actress_detail/switch")});
    QCOMPARE(browsingGraph->parentWidget(), browsingDetail->parentWidget());
    QVERIFY(!workspace->sidebarPane(SidebarSide::Left)->isVisible());
    QVERIFY(!browsingGraph->isVisible());
    QVERIFY(!browsingDetail->isVisible());
    workspace->setSidebarOpen(SidebarSide::Right, true);
    QTRY_VERIFY(browsingGraph->y() < browsingDetail->y());

    runCommand(QStringLiteral("档案研究工作区"));
    const auto archivePanes = workspace->panes();
    QCOMPARE(archivePanes.size(), 4);
    QCOMPARE(archivePanes.at(0)->contentIds(), QStringList{QStringLiteral("actress_detail/switch")});
    auto *archiveLibrary = archivePanes.at(1);
    QCOMPARE(archiveLibrary->contentIds(), (QStringList{
        QStringLiteral("shelf"), QStringLiteral("mutiwork"), QStringLiteral("actress"), QStringLiteral("actor")}));
    QCOMPARE(archiveLibrary->currentContentId(), QStringLiteral("shelf"));
    QCOMPARE(archiveLibrary->contentWidget(QStringLiteral("shelf")), shelf);
    QCOMPARE(workspace->activePane(), archiveLibrary);
    QCOMPARE(archivePanes.at(2)->contentIds(), QStringList{QStringLiteral("local_graph")});
    QCOMPARE(archivePanes.at(3)->contentIds(), QStringList{QStringLiteral("timeline")});
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
    QTRY_VERIFY(archivePanes.at(0)->x() < archiveLibrary->x());
    QTRY_VERIFY(archiveLibrary->x() < archivePanes.at(2)->x());
    QTRY_VERIFY(archivePanes.at(3)->width() > archiveLibrary->width());

    runCommand(QStringLiteral("恢复预设工作区布局 · 默认"));
    const auto panes = workspace->panes();
    QCOMPARE(panes.size(), 2);
    QCOMPARE(panes.first()->contentIds(), (QStringList{
        QStringLiteral("shelf"), QStringLiteral("mutiwork"), QStringLiteral("actress"), QStringLiteral("actor")}));
    QCOMPARE(panes.first()->currentContentId(), QStringLiteral("shelf"));
    QCOMPARE(panes.first()->contentWidget(QStringLiteral("shelf")), shelf);
    QCOMPARE(workspace->activePane(), panes.first());
    QCOMPARE(panes.last()->currentContentId(), QStringLiteral("timeline"));
    QVERIFY(!workspace->findPaneByContentId(QStringLiteral("home")));
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    QCOMPARE(workspace->sidebarPane(SidebarSide::Left)->contentIds(), QStringList{QStringLiteral("work_filters")});
    auto *graph = workspace->sidebarPane(SidebarSide::Right);
    QCOMPARE(graph->contentIds(),
             (QStringList{QStringLiteral("local_graph"), QStringLiteral("inbox")}));
    QCOMPARE(graph->currentContentId(), QStringLiteral("local_graph"));
    auto *detail = workspace->findPaneByContentId(QStringLiteral("actress_detail/switch"));
    QVERIFY(detail);
    QVERIFY(workspace->isSidebar(detail));
    QCOMPARE(graph->parentWidget(), detail->parentWidget());
    QVERIFY(graph->y() < detail->y());
    const auto lowerFraction = [](QWidget *upper, QWidget *lower) {
        return double(lower->height()) / (upper->height() + lower->height());
    };
    QTRY_VERIFY(std::abs(lowerFraction(panes.first(), panes.last()) - 0.2) < 0.03);
    QTRY_VERIFY(std::abs(lowerFraction(graph, detail) - 2.0 / 3) < 0.03);

    const auto filterRoute = QStringLiteral("work_filters");
    QPointer<QWidget> filter = workspace->sidebarPane(SidebarSide::Left)->contentWidget(filterRoute);
    QVERIFY(filter);
    QVERIFY(workspace->resetToSingleEmptyPane());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(filter);
    QCOMPARE(filter->parentWidget(), window.centralWidget());
    QVERIFY(!workspace->findPaneByContentId(filterRoute));
    search->openRequested(filterRoute);
    auto *filterPane = workspace->findPaneByContentId(filterRoute);
    QVERIFY(filterPane);
    QCOMPARE(filterPane->contentWidget(filterRoute), filter.data());

    runCommand(QStringLiteral("统计工作区"));
    const auto statisticsPanes = workspace->panes();
    QCOMPARE(statisticsPanes.size(), 5);
    auto *overview = statisticsPanes.at(0);
    auto *chart = statisticsPanes.at(1);
    auto *birthplace = statisticsPanes.at(2);
    auto *heatmap = statisticsPanes.at(3);
    auto *favorites = statisticsPanes.at(4);
    QCOMPARE(chart->contentIds(), QStringList{QStringLiteral("chart")});
    QCOMPARE(birthplace->contentIds(), QStringList{QStringLiteral("actress_birthplace")});
    QCOMPARE(heatmap->contentIds(), QStringList{QStringLiteral("record_heatmap")});
    QCOMPARE(favorites->contentIds(), QStringList{QStringLiteral("top_actresses")});
    QCOMPARE(workspace->activePane(), overview);
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
    QCOMPARE(overview->currentContentId(), QStringLiteral("library_overview"));
    QTRY_VERIFY(overview->mapTo(workspace, QPoint()).x() < chart->mapTo(workspace, QPoint()).x());
    QTRY_VERIFY(overview->mapTo(workspace, QPoint()).x() < heatmap->mapTo(workspace, QPoint()).x());
    QTRY_VERIFY(chart->x() < birthplace->x());
    QTRY_VERIFY(heatmap->x() < favorites->x());
    QTRY_VERIFY(chart->mapTo(workspace, QPoint()).y() < heatmap->mapTo(workspace, QPoint()).y());
    for (auto *pane : statisticsPanes) {
        auto *page = pane->contentWidget(pane->currentContentId());
        QVERIFY(page && page->isVisible());
    }

    runCommand(QStringLiteral("关系图工作区"));
    const auto graphPanes = workspace->panes();
    QCOMPARE(graphPanes.size(), 2);
    auto *graphLibrary = graphPanes.first();
    auto *graphDetailPane = graphPanes.last();
    QCOMPARE(graphDetailPane->contentIds(), QStringList{QStringLiteral("actress_detail/switch")});
    QTRY_VERIFY(graphLibrary->x() < graphDetailPane->x());
    QCOMPARE(graphLibrary->contentIds(), (QStringList{
        QStringLiteral("shelf"), QStringLiteral("local_graph"),
        QStringLiteral("actor"), QStringLiteral("actress")}));
    QCOMPARE(workspace->activePane(), graphLibrary);
    QCOMPARE(graphLibrary->currentContentId(), QStringLiteral("local_graph"));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
    auto *left = workspace->sidebarPane(SidebarSide::Left);
    QCOMPARE(left->contentIds(), QStringList{filterRoute});
    auto *right = workspace->sidebarPane(SidebarSide::Right);
    QCOMPARE(right->contentIds(), QStringList{QStringLiteral("inbox")});
    auto *graphPage = graphLibrary->contentWidget(QStringLiteral("local_graph"));
    QVERIFY(graphPage);
    auto *graphView = graphPage->findChild<ForceViewRhiWidget *>();
    workspace->setSidebarOpen(SidebarSide::Left, true);
    auto *serial = findWorkControl<QLineEdit>(left->contentWidget(filterRoute), QStringLiteral("WorkSerialFilter"));
    QVERIFY(graphView && serial);
    const auto workNode = QStringLiteral("w%1").arg(*workId);
    QTRY_VERIFY(graphView->getNodeIds().contains(workNode));
    serial->setText(QStringLiteral("NO-MATCH"));
    QTRY_VERIFY(graphView->getNodeIds().isEmpty());
    serial->clear();
    const auto actressNode = QStringLiteral("a%1").arg(*actressId);
    QTRY_VERIFY(graphView->getNodeIds().contains(actressNode));
    emit graphView->nodeLeftClicked(actressNode);
    auto *graphDetail = qobject_cast<darkeye::PersonDetailPage *>(
        graphDetailPane->contentWidget(QStringLiteral("actress_detail/switch")));
    QVERIFY(graphDetail);
    QTRY_COMPARE(graphDetail->currentPersonId(), *actressId);

    runCommand(QStringLiteral("数据管理工作区"));
    const auto managementPanes = workspace->panes();
    QCOMPARE(managementPanes.size(), 2);
    auto *managementTop = managementPanes.first();
    auto *managementBottom = managementPanes.last();
    const auto collectionRoute = QStringLiteral("manage_collection");
    const auto qualityRoute = QStringLiteral("manage_quality");
    const auto inboxRoute = QStringLiteral("inbox");
    QCOMPARE(managementTop->contentIds(), (QStringList{
        QStringLiteral("shelf"), QStringLiteral("mutiwork"),
        QStringLiteral("actress"), QStringLiteral("actor"), collectionRoute}));
    QCOMPARE(workspace->activePane(), managementTop);
    QCOMPARE(managementTop->currentContentId(), collectionRoute);
    QCOMPARE(managementBottom->contentIds(), QStringList{qualityRoute});
    QCOMPARE(managementBottom->currentContentId(), qualityRoute);
    QTRY_VERIFY(managementTop->y() < managementBottom->y());
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QCOMPARE(workspace->sidebarPane(SidebarSide::Left)->contentIds(), QStringList{filterRoute});
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    auto *managementRight = workspace->sidebarPane(SidebarSide::Right);
    QCOMPARE(managementRight->contentIds(), QStringList{inboxRoute});
    QCOMPARE(managementRight->currentContentId(), inboxRoute);
    QTRY_VERIFY(managementRight->height() > qMax(managementTop->height(), managementBottom->height()));

    auto *collection = managementTop->contentWidget(collectionRoute);
    QVERIFY(collection);
    QPushButton *inboxButton = nullptr;
    for (auto *button : collection->findChildren<QPushButton *>()) {
        if (button->property("managementRoute").toString() == inboxRoute) {
            inboxButton = button;
            break;
        }
    }
    QVERIFY(inboxButton);
    inboxButton->click();
    QCOMPARE(workspace->activePane(), managementRight);
    QCOMPARE(managementRight->contentIds(), QStringList{inboxRoute});
}

void MainWindowSmokeTest::fallsBackWhenWorkspaceRestoreFails_data()
{
    QTest::addColumn<QByteArray>("savedLayout");
    QTest::addColumn<bool>("presetUnavailable");
    QTest::newRow("invalid-json") << QByteArray("{") << false;
    QTest::newRow("unsupported-layout") << QByteArray(R"({"schema_version": -1})") << false;
    QTest::newRow("legacy-layout") << QByteArray(
        R"({"type":"split","orientation":"horizontal","children":[{"type":"pane","pane_id":"old"}]})") << false;
    QTest::newRow("preset-unavailable") << QByteArray("{") << true;
}

void MainWindowSmokeTest::fallsBackWhenWorkspaceRestoreFails()
{
    using darkeye::myads::SidebarSide;
    using darkeye::myads::WorkspaceWidget;
    QFETCH(QByteArray, savedLayout);
    QFETCH(bool, presetUnavailable);

    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QFile file(QDir(paths.dataDirectory()).filePath(QStringLiteral("workspace-v2.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(savedLayout), savedLayout.size());
    file.close();

    darkeye::ThemeService themes(*qApp);
    darkeye::initializeResources();
    const auto restoreResources = qScopeGuard([presetUnavailable] {
        if (presetUnavailable) Q_INIT_RESOURCE(resources);
    });
    if (presetUnavailable) {
        Q_CLEANUP_RESOURCE(resources);
        QVERIFY(!QFile::exists(QStringLiteral(":/workspace/browsing.json")));
    }

    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.show();
    auto *workspace = window.findChild<WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace && workspace->rootPane());
    if (presetUnavailable) {
        QCOMPARE(workspace->panes().size(), 1);
        QCOMPARE(workspace->rootPane()->contentCount(), 0);
        QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
        QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
        const auto *hint = window.findChild<QLabel *>(QStringLiteral("workspaceEmptyHint"));
        QVERIFY(hint && hint->isVisible());
    } else {
        QCOMPARE(workspace->panes().size(), 2);
        QCOMPARE(workspace->rootPane()->currentContentId(), QStringLiteral("shelf"));
        QVERIFY(workspace->isSidebarOpen(SidebarSide::Left));
        QVERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    }
}

#ifdef Q_OS_MACOS
void MainWindowSmokeTest::nativeCommandShortcuts()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.show();
    window.raise();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    setActiveTestWindow(window);
    QVERIFY(window.isActiveWindow());

    struct Shortcut {
        const char *action;
        unsigned short keyCode;
        const char *characters;
        Qt::KeyboardModifiers modifiers = Qt::NoModifier;
    };
    // macOS virtual key codes and characters emitted by a US keyboard.
    const Shortcut shortcuts[] = {
        {"workspace_search", 31, "o"},
        {"workspace_commands", 35, "p"},
        {"toggle_left_sidebar", 18, "!", Qt::ShiftModifier},
        {"toggle_right_sidebar", 19, "@", Qt::ShiftModifier},
        {"next_tab", 30, "}", Qt::ShiftModifier},
        {"previous_tab", 33, "{", Qt::ShiftModifier},
        {"next_pane", 124, "\uF703", Qt::AltModifier | Qt::KeypadModifier},
        {"previous_pane", 123, "\uF702", Qt::AltModifier | Qt::KeypadModifier},
        {"close_tab", 13, "w"},
        {"open_settings", 43, ","},
    };
    // Existing macOS bindings still work when selected as custom shortcuts.
    window.findChild<QAction *>(QStringLiteral("next_tab"))->setShortcut(
        QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketRight));
    window.findChild<QAction *>(QStringLiteral("previous_tab"))->setShortcut(
        QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketLeft));
    window.findChild<QAction *>(QStringLiteral("next_pane"))->setShortcut(
        QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Right));
    window.findChild<QAction *>(QStringLiteral("previous_pane"))->setShortcut(
        QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Left));
    for (const auto &shortcut : shortcuts) {
        auto *action = window.findChild<QAction *>(QString::fromLatin1(shortcut.action));
        QVERIFY(action);
        // Observe activation without opening or closing UI during the sequence.
        action->disconnect(&window);
        QSignalSpy triggered(action, &QAction::triggered);
        postMacShortcut(window, shortcut.keyCode, shortcut.characters, shortcut.modifiers);
        QTRY_VERIFY2_WITH_TIMEOUT(!triggered.isEmpty(), shortcut.action, 1500);
        QCOMPARE(triggered.size(), 1);
    }

    auto *sidebar = window.findChild<QAction *>(QStringLiteral("toggle_left_sidebar"));
    sidebar->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_7));
    QSignalSpy triggered(sidebar, &QAction::triggered);
    postMacShortcut(window, 18, "!", Qt::ShiftModifier);
    QVERIFY(!triggered.wait(150));
    postMacShortcut(window, 26, "&", Qt::ShiftModifier);
    QTRY_VERIFY_WITH_TIMEOUT(!triggered.isEmpty(), 1500);
    QCOMPARE(triggered.size(), 1);
}
#endif

void MainWindowSmokeTest::navigationBarOpensPages()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY2(database.open(paths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(privateDatabase.open(paths.privateDatabase(), false, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error), qPrintable(error));
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    window.resize(900, 700);
    window.show();

    const auto barName = QStringLiteral("pageNavigationBar");
    auto *bar = window.findChild<QWidget *>(barName);
    QVERIFY(bar && bar->isVisible());
    const auto tokens = themes.currentTokens();
    QVERIFY(bar->testAttribute(Qt::WA_StyledBackground));
    QVERIFY2(styleDeclares(qApp->styleSheet(), QStringLiteral("QWidget#pageNavigationBar"),
                           QStringLiteral("background-color: %1").arg(tokens.pageBackground)),
             "navigation bar page background rule");
    QCOMPARE(bar->property("dividerLine").value<QColor>(),
             darkeye::myads::dockThemeFromTokens(tokens).splitterLine());
    QMap<QString, QPushButton *> buttons;
    for (auto *button : bar->findChildren<QPushButton *>()) {
        QVERIFY(!button->icon().isNull());
        QVERIFY(!button->isCheckable());
        QVERIFY(!button->accessibleName().isEmpty());
        auto *label = button->findChild<QLabel *>(QStringLiteral("pageNavigationLabel"));
        QVERIFY(label && !label->isHidden());
        QCOMPARE(label->text(), button->accessibleName());
        buttons.insert(button->property("navigationId").toString(), button);
    }
    const auto managementRoute = QStringLiteral("manage_collection");
    const auto heatmapRoute = QStringLiteral("record_heatmap");
    const QStringList pageRoutes{
        QStringLiteral("home"), QStringLiteral("mutiwork"), QStringLiteral("shelf"),
        QStringLiteral("actress"), QStringLiteral("actor"), QStringLiteral("chart"), QStringLiteral("actress_birthplace"),
        QStringLiteral("av"), managementRoute,
        QStringLiteral("actress_detail"),
        QStringLiteral("library_overview"), QStringLiteral("top_actresses"), heatmapRoute,
        QStringLiteral("local_graph"), QStringLiteral("timeline"), QStringLiteral("work_filters")
    };
    const QStringList managementPages{
        QStringLiteral("inbox"),
        QStringLiteral("manage_tags"), QStringLiteral("manage_makers"), QStringLiteral("manage_labels"),
        QStringLiteral("manage_series"), QStringLiteral("manage_summary"), QStringLiteral("manage_quality"), QStringLiteral("manage_records"),
        QStringLiteral("manage_deleted"), QStringLiteral("manage_trash")
    };
    for (const auto &route : pageRoutes + managementPages)
        QVERIFY2(!buttons.contains(route), qPrintable(route));
    const QStringList presets{
        QStringLiteral("restore_workspace_preset"),
        QStringLiteral("restore_pure_browsing_workspace_preset"),
        QStringLiteral("restore_archive_research_workspace_preset"),
        QStringLiteral("restore_relationship_graph_workspace_preset"),
        QStringLiteral("restore_data_management_workspace_preset"),
        QStringLiteral("restore_statistics_workspace_preset")
    };
    auto *saveWorkspace = buttons.value(QStringLiteral("save_workspace"));
    QVERIFY(saveWorkspace);
    for (const auto &preset : presets) {
        QVERIFY2(buttons.contains(preset), qPrintable(preset));
        QVERIFY(buttons.value(preset)->mapTo(bar, QPoint()).y() < saveWorkspace->mapTo(bar, QPoint()).y());
    }

    auto *navigationToggle = buttons.value(QStringLiteral("toggle_navigation"));
    QVERIFY(navigationToggle && navigationToggle->isVisible());
    const int buttonLeft = navigationToggle->mapTo(bar, QPoint()).x();
    for (auto *button : std::as_const(buttons))
        QCOMPARE(button->mapTo(bar, QPoint()).x(), buttonLeft);
    auto *browse = buttons.value(QStringLiteral("restore_pure_browsing_workspace_preset"));
    const QRect iconArea(0, 0, 29, browse->height());
    const qint64 expandedIconKey = browse->icon().cacheKey();
    QVERIFY(!browse->icon().isNull());
    const QSize expandedIconSize = browse->iconSize();
    const auto expandedWidth = bar->width();
    constexpr int collapsedWidth = 56;
    QTest::mouseClick(navigationToggle, Qt::LeftButton);
    QCOMPARE(bar->width(), expandedWidth);
    QTRY_VERIFY(bar->width() > collapsedWidth && bar->width() < expandedWidth);
    for (auto *button : std::as_const(buttons))
        QCOMPARE(button->mapTo(bar, QPoint()).x(), buttonLeft);
    QTRY_COMPARE(bar->width(), collapsedWidth);
    for (auto *button : std::as_const(buttons)) {
        QTRY_VERIFY(button->findChild<QLabel *>(QStringLiteral("pageNavigationLabel"))->isHidden());
        QTRY_COMPARE(button->mapTo(bar, QPoint()).x(), buttonLeft);
        QTRY_COMPARE(button->mapTo(bar, QPoint()).x(), (bar->width() - button->width()) / 2);
    }
    QCOMPARE(browse->icon().cacheKey(), expandedIconKey);
    QCOMPARE(browse->iconSize(), expandedIconSize);
    QVERIFY(!browse->icon().isNull());
    {
        darkeye::DesktopRuntime reopenedRuntime({}, {}, paths);
        darkeye::MainWindow reopened(themes, {}, {}, paths, reopenedRuntime);
        auto *reopenedBar = reopened.findChild<QWidget *>(barName);
        QVERIFY(reopenedBar);
        QCOMPARE(reopenedBar->width(), bar->width());
    }
    QTest::mouseClick(navigationToggle, Qt::LeftButton);
    QCOMPARE(bar->width(), collapsedWidth);
    QTRY_VERIFY(bar->width() > collapsedWidth && bar->width() < expandedWidth);
    for (auto *button : std::as_const(buttons))
        QCOMPARE(button->mapTo(bar, QPoint()).x(), buttonLeft);
    QTRY_COMPARE(bar->width(), expandedWidth);
    for (auto *button : std::as_const(buttons))
        QTRY_COMPARE(button->mapTo(bar, QPoint()).x(), buttonLeft);
    QVERIFY(navigationToggle->isVisible());
    QVERIFY(!navigationToggle->icon().isNull());
    QVERIFY(navigationToggle->width() <= expandedWidth);
    QCOMPARE(navigationToggle->mapTo(bar, QPoint()).x(), buttonLeft);

    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>();
    auto *scroll = bar->findChild<QScrollArea *>();
    QVERIFY(workspace && scroll);
    const int initialScrollValue = scroll->verticalScrollBar()->value();
    QTest::mouseClick(browse, Qt::LeftButton);
    QCOMPARE(workspace->panes().size(), 1);
    QCOMPARE(workspace->rootPane()->currentContentId(), QStringLiteral("shelf"));
    QVERIFY(!workspace->isSidebarOpen(darkeye::myads::SidebarSide::Left));
    QVERIFY(!workspace->isSidebarOpen(darkeye::myads::SidebarSide::Right));
    auto *mainPane = workspace->rootPane();

    // Navigation buttons are styled by the theme sheet: transparent border
    // normally, input background on hover.
    const QString sheet = qApp->styleSheet();
    for (const QString &selector : {QStringLiteral("QWidget#pageNavigationBar QPushButton#DesignIconPushButton:hover:!pressed"),
                                    QStringLiteral("QWidget#pageNavigationBar QPushButton#navigationBarToggle:hover:!pressed")}) {
        QVERIFY2(styleDeclares(sheet, selector,
                               QStringLiteral("background-color: %1").arg(tokens.inputBackground)),
                 qPrintable(selector));
    }
    QVERIFY(styleDeclares(sheet, QStringLiteral("QWidget#pageNavigationBar QPushButton#DesignIconPushButton"),
                          QStringLiteral("border: 1px solid transparent")));

    workspace->setSidebarOpen(darkeye::myads::SidebarSide::Right, true);
    auto *sidebarSplitter = workspace->findChild<QSplitter *>(QStringLiteral("MyAdsSidebarSplitter"));
    QVERIFY(sidebarSplitter);
    auto *rightHandle = sidebarSplitter->handle(sidebarSplitter->count() - 1);
    QVERIFY(rightHandle);
    QTRY_VERIFY(rightHandle->isVisible());
    // Both the navigation bar-divider and the sidebar splitter handle derive
    // their accent line from the same splitterLine token in every theme.
    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        QVERIFY(themes.setTheme(theme));
        const auto expected = darkeye::myads::dockThemeFromTokens(themes.currentTokens()).splitterLine();
        QCOMPARE(bar->property("dividerLine").value<QColor>(), expected);
        QCOMPARE(workspace->theme().splitterLine(), expected);
        QCOMPARE(rightHandle->width(), 5);
        QTRY_VERIFY(sidebarSplitter->sizes().constLast() > 0);
    }
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));

    workspace->setSidebarOpen(darkeye::myads::SidebarSide::Right, false);
    auto *commands = window.findChild<QAction *>(QStringLiteral("workspace_commands"));
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    QVERIFY(commands && search);
    commands->trigger();
    QTRY_VERIFY(search->isVisible());
    auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    QVERIFY(input);
    input->setText(QStringLiteral("馆藏管理"));
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(workspace->findPaneByContentId(managementRoute), mainPane);
    QVERIFY(!workspace->isSidebarOpen(darkeye::myads::SidebarSide::Right));

    window.resize(900, 440);
    scroll->verticalScrollBar()->setValue(initialScrollValue);
    QTRY_VERIFY(scroll->verticalScrollBar()->maximum() > 0);
    QVERIFY(!scroll->verticalScrollBar()->isVisible());
    auto *searchButton = buttons.value(QStringLiteral("workspace_search"));
    auto *commandsButton = buttons.value(QStringLiteral("workspace_commands"));
    QVERIFY(searchButton && searchButton->isVisible());
    QVERIFY(commandsButton && commandsButton->isVisible());
    const auto searchPosition = searchButton->mapTo(bar, QPoint());
    const auto commandsPosition = commandsButton->mapTo(bar, QPoint());
    QVERIFY(searchPosition.y() + searchButton->height() <= scroll->mapTo(bar, QPoint()).y());
    QVERIFY(commandsPosition.y() >= scroll->mapTo(bar, QPoint(0, scroll->height())).y());
    const auto scrollPoint = scroll->viewport()->rect().center();
    QWheelEvent wheel(scrollPoint, scroll->viewport()->mapToGlobal(scrollPoint), {},
                      QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(scroll->viewport(), &wheel);
    QVERIFY(scroll->verticalScrollBar()->value() > 0);
    QCOMPARE(searchButton->mapTo(bar, QPoint()), searchPosition);
    QCOMPARE(commandsButton->mapTo(bar, QPoint()), commandsPosition);
    const auto filterRoute = QStringLiteral("work_filters");
    window.resize(900, 700);
    auto *filterPane = workspace->findPaneByContentId(filterRoute);
    QVERIFY(filterPane && filterPane->removeContent(filterRoute));
    auto *splitPane = workspace->split(mainPane, darkeye::myads::Placement::Right);
    QVERIFY(splitPane);
    QCOMPARE(workspace->activePane(), splitPane);
    search->openRequested(filterRoute);
    QCOMPARE(workspace->findPaneByContentId(filterRoute), splitPane);

    auto *managementPage = mainPane->contentWidget(managementRoute);
    QVERIFY(managementPage);
    QCOMPARE(managementPage->findChildren<QFrame *>(QStringLiteral("CollectionManagementCard")).size(), 7);
    auto *managementScroll = managementPage->findChild<QScrollArea *>();
    QVERIFY(managementScroll);
    const auto managementButton = [managementPage](const QString &id) -> QPushButton * {
        for (auto *button : managementPage->findChildren<QPushButton *>()) {
            if (button->property("managementRoute").toString() == id)
                return button;
        }
        return nullptr;
    };
    QVERIFY(!managementButton(heatmapRoute));
    for (const auto &route : managementPages) {
        mainPane->setCurrentContentId(managementRoute);
        workspace->setActivePane(mainPane);
        auto *button = managementButton(route);
        QVERIFY2(button && button->isVisible(), qPrintable(route));
        managementScroll->ensureWidgetVisible(button);
        const auto *viewport = managementScroll->viewport();
        QVERIFY2(viewport->rect().contains(button->mapTo(viewport, button->rect().center())), qPrintable(route));
        QTest::mouseClick(button, Qt::LeftButton);
        QCOMPARE(mainPane->currentContentId(), route);
    }

    mainPane->setCurrentContentId(managementRoute);
    const QList<QPair<QString, QString>> editors{
        {QStringLiteral("work_edit"), QStringLiteral("输入要编辑的作品番号或标题")},
        {QStringLiteral("modify_actress"), QStringLiteral("输入要编辑的女演员姓名")},
        {QStringLiteral("modify_actor"), QStringLiteral("输入要编辑的男演员姓名")},
    };
    for (const auto &[id, placeholder] : editors) {
        QVERIFY(!buttons.contains(id));
        auto *edit = managementButton(id);
        QVERIFY(edit);
        managementScroll->ensureWidgetVisible(edit);
        QTest::mouseClick(edit, Qt::LeftButton);
        QTRY_VERIFY(search->isVisible());
        QCOMPARE(input->placeholderText(), placeholder);
        search->hide();
    }

    auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
    QVERIFY(results);
    struct DialogEntry {
        QString id;
        QString query;
        QString windowTitle;
    };
    const DialogEntry dialogs[] = {
        {QStringLiteral("add_sexual_rousal_record"), QStringLiteral("晨勃"),
         QStringLiteral("添加无意识性器官唤醒记录")},
        {QStringLiteral("add_quick_work"), QStringLiteral("添加作品"),
         QStringLiteral("添加作品与补全信息")},
        {QStringLiteral("add_actress"), QStringLiteral("添加女优"), QStringLiteral("添加新女优")},
        {QStringLiteral("add_actor"), QStringLiteral("添加男优"), QStringLiteral("添加新男优")},
        {QStringLiteral("add_makelove_record"), QStringLiteral("做爱"), QStringLiteral("添加做爱记录")},
        {QStringLiteral("add_masturbation_record"), QStringLiteral("自慰"), QStringLiteral("添加自慰记录")},
    };
    const auto openedDialogTitle = [&window](auto activate) {
        QString title;
        QTimer timer;
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, &window, [&title] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                title = dialog->windowTitle();
                dialog->reject();
            }
        });
        timer.start(0);
        activate();
        return title;
    };
    for (const auto &[id, query, windowTitle] : dialogs) {
        QVERIFY(!buttons.contains(id));
        mainPane->setCurrentContentId(managementRoute);
        auto *button = managementButton(id);
        QVERIFY(button);
        managementScroll->ensureWidgetVisible(button);
        QCOMPARE(openedDialogTitle([button] { QTest::mouseClick(button, Qt::LeftButton); }), windowTitle);

        commands->trigger();
        QTRY_VERIFY(search->isVisible());
        input->setText(query);
        QTRY_VERIFY(results->count() == 1 && results->item(0)->data(Qt::UserRole).toString() == id);
        QCOMPARE(openedDialogTitle([input] { QTest::keyClick(input, Qt::Key_Return); }), windowTitle);
        QVERIFY(search->isHidden());
    }

    search->openRequested(heatmapRoute);
    QCOMPARE(workspace->activePane()->currentContentId(), heatmapRoute);
    QVERIFY(qobject_cast<darkeye::RecordHeatmapPage *>(workspace->activePane()->contentWidget(heatmapRoute)));

    auto *help = buttons.value(QStringLiteral("open_help"));
    auto *settingsButton = buttons.value(QStringLiteral("open_settings"));
    QVERIFY(help && settingsButton && help->isVisible() && settingsButton->isVisible());
    QVERIFY(help->mapTo(bar, QPoint()).y() < settingsButton->mapTo(bar, QPoint()).y());
    m_openedUrl.clear();
    QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "captureOpenedUrl");
    QTest::mouseClick(help, Qt::LeftButton);
    QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
    QCOMPARE(m_openedUrl, darkeye::utils::documentationUrl());
    QVERIFY(!workspace->findPaneByContentId(QStringLiteral("help")));

    commands->trigger();
    QTRY_VERIFY(search->isVisible());
    input->setText(QStringLiteral("离线帮助"));
    QTRY_VERIFY(results->count() == 1 &&
                results->item(0)->text() == QStringLiteral("命令 · 离线帮助"));
    QTest::keyClick(input, Qt::Key_Return);
    QTRY_COMPARE(workspace->activePane()->currentContentId(), QStringLiteral("help"));
    const auto birthplaceRoute = QStringLiteral("actress_birthplace");
    search->openRequested(birthplaceRoute);
    auto *birthplacePane = workspace->findPaneByContentId(birthplaceRoute);
    QVERIFY(birthplacePane);
    QCOMPARE(birthplacePane->currentContentId(), birthplaceRoute);
    QVERIFY(qobject_cast<darkeye::ActressBirthplacePage *>(birthplacePane->contentWidget(birthplaceRoute)));
}

void MainWindowSmokeTest::navigationBarMotionSyncAndPersistence()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY2(database.open(paths.publicDatabase(), false, &error), qPrintable(error));
    QVERIFY2(privateDatabase.open(paths.privateDatabase(), false, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error), qPrintable(error));
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    window.resize(900, 700);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto *bar = window.findChild<QWidget *>(QStringLiteral("pageNavigationBar"));
    auto *toggle = window.findChild<QPushButton *>(QStringLiteral("navigationBarToggle"));
    QVERIFY(bar && toggle && bar->isVisible());
    const auto labels = bar->findChildren<QLabel *>(QStringLiteral("pageNavigationLabel"));
    const auto headings = bar->findChildren<QLabel *>(QStringLiteral("pageNavigationHeading"));
    QVERIFY(!labels.isEmpty() && !headings.isEmpty());
    QCOMPARE(bar->width(), 208);
    for (auto *label : labels) QVERIFY(!label->isHidden());
    for (auto *heading : headings) QVERIFY(!heading->isHidden());

    // Long titles remain bounded by their button geometry.
    QLabel *longLabel = labels.first();
    QLabel *longHeading = headings.first();
    const QString longText = QStringLiteral("这是一个用于验证超长标题不会撑破导航栏宽度和布局的超长中文标题名称");
    longLabel->setText(longText);
    longHeading->setText(longText);
    QCoreApplication::processEvents();
    QVERIFY(longLabel->width() <= longLabel->parentWidget()->width());
    QVERIFY(longHeading->width() <= bar->width());

    // Ten rapid mid-animation reversals continue from the current progress.
    const auto waitForMidProgress = [bar](bool expanding) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 1000) {
            const qreal progress = bar->property("navigationProgress").toReal();
            if (expanding ? progress >= 0.62 : progress <= 0.38) return true;
            QTest::qWait(4);
        }
        return false;
    };
    for (int i = 0; i < 10; ++i) {
        const bool wasExpanded = bar->property("expanded").toBool();
        QTest::mouseClick(toggle, Qt::LeftButton);
        QCOMPARE(bar->property("expanded").toBool(), !wasExpanded);
        if (i < 9) {
            const bool expanding = bar->property("expanded").toBool();
            QVERIFY(waitForMidProgress(expanding));
            QVERIFY(bar->width() > 56 && bar->width() < 208);
        }
    }
    // Ten clicks from expanded finish expanded.
    QTRY_COMPARE_WITH_TIMEOUT(bar->width(), 208, 1000);
    QTRY_VERIFY_WITH_TIMEOUT(bar->property("navigationProgress").toReal() > 0.999, 1000);
    for (auto *label : labels) QVERIFY(!label->isHidden());
    for (auto *heading : headings) QVERIFY(!heading->isHidden());
    QVERIFY(longLabel->width() <= longLabel->parentWidget()->width());

    // Collapse reaches the exact width and hides labels; reopening inherits the state.
    QTest::mouseClick(toggle, Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(bar->width(), 56, 1000);
    QTRY_VERIFY_WITH_TIMEOUT(bar->property("navigationProgress").toReal() < 0.001, 1000);
    for (auto *label : labels) QVERIFY(label->isHidden());
    for (auto *heading : headings) QVERIFY(heading->isHidden());
    QVERIFY(!toggle->toolTip().isEmpty());
    QVERIFY(!toggle->accessibleName().isEmpty());
    {
        darkeye::DesktopRuntime reopenedRuntime({}, {}, paths);
        darkeye::MainWindow reopened(themes, {}, {}, paths, reopenedRuntime);
        auto *reopenedBar = reopened.findChild<QWidget *>(QStringLiteral("pageNavigationBar"));
        QVERIFY(reopenedBar);
        QCOMPARE(reopenedBar->width(), 56);
        const auto reopenedLabels =
            reopenedBar->findChildren<QLabel *>(QStringLiteral("pageNavigationLabel"));
        QVERIFY(!reopenedLabels.isEmpty());
        for (auto *label : reopenedLabels) QVERIFY(label->isHidden());
    }

    // Off/Reduced apply the final width and label visibility synchronously.
    Motion::setLevel(MotionLevel::Off);
    {
        // A window created after switching inherits the current Off preference.
        darkeye::DesktopRuntime offRuntime({}, {}, paths);
        darkeye::MainWindow offWindow(themes, {}, {}, paths, offRuntime);
        offWindow.resize(900, 700);
        offWindow.show();
        QVERIFY(QTest::qWaitForWindowExposed(&offWindow));
        auto *offBar = offWindow.findChild<QWidget *>(QStringLiteral("pageNavigationBar"));
        auto *offToggle =
            offWindow.findChild<QPushButton *>(QStringLiteral("navigationBarToggle"));
        QVERIFY(offBar && offToggle);
        QCOMPARE(offBar->width(), 56);
        QTest::mouseClick(offToggle, Qt::LeftButton);
        QCOMPARE(offBar->width(), 208);
        QCOMPARE(offBar->property("navigationProgress").toReal(), 1.0);
    }
    QTest::mouseClick(toggle, Qt::LeftButton);
    QCOMPARE(bar->width(), 208);
    for (auto *label : labels) QVERIFY(!label->isHidden());
    QTest::mouseClick(toggle, Qt::LeftButton);
    QCOMPARE(bar->width(), 56);
    for (auto *label : labels) QVERIFY(label->isHidden());
    Motion::setLevel(MotionLevel::Reduced);
    QTest::mouseClick(toggle, Qt::LeftButton);
    QCOMPARE(bar->width(), 208);
    for (auto *label : labels) QVERIFY(!label->isHidden());
    QTest::mouseClick(toggle, Qt::LeftButton);
    QCOMPARE(bar->width(), 56);
    for (auto *label : labels) QVERIFY(label->isHidden());
    Motion::setLevel(MotionLevel::Full);
    QTRY_COMPARE_WITH_TIMEOUT(bar->width(), 56, 1000);
}

void MainWindowSmokeTest::navigationBarSettingsRememberVisibility()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    auto oldSettings = darkeye::settings::app(paths.settingsFile());
    oldSettings.navigationItemOrder = {QStringLiteral("workspace_search"), QStringLiteral("home"),
                                       QStringLiteral("manage_tags"), QStringLiteral("av")};
    darkeye::settings::saveApp(oldSettings, paths.settingsFile());
    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.resize(900, 700);
    window.show();

    const auto barName = QStringLiteral("pageNavigationBar");
    auto *bar = window.findChild<QWidget *>(barName);
    QVERIFY(bar && bar->isVisible());
    QMap<QString, QPushButton *> buttons;
    for (auto *button : bar->findChildren<QPushButton *>())
        buttons.insert(button->property("navigationId").toString(), button);
    auto *help = buttons.value(QStringLiteral("open_help"));
    auto *settingsButton = buttons.value(QStringLiteral("open_settings"));
    QVERIFY(help && settingsButton && help->isVisible() && settingsButton->isVisible());
    QTest::mouseClick(settingsButton, Qt::LeftButton);
    auto *settings = window.findChild<darkeye::SettingsDialog *>();
    QVERIFY(settings && settings->isVisible());
    auto *settingsMenu = settings->findChild<QListWidget *>(QStringLiteral("DesignListWidget"));
    QVERIFY(settingsMenu);
    const auto navigationSections = settingsMenu->findItems(QStringLiteral("导航栏"), Qt::MatchExactly);
    QCOMPARE(navigationSections.size(), 1);
    QTest::mouseClick(settingsMenu->viewport(), Qt::LeftButton, Qt::NoModifier,
                      settingsMenu->visualItemRect(navigationSections.first()).center());
    auto *toggle = settings->findChild<darkeye::ToggleSwitch *>(QStringLiteral("navigationBarVisible"));
    QVERIFY(toggle && toggle->isChecked());

    auto *items = settings->findChild<QListWidget *>(QStringLiteral("navigationItems"));
    QVERIFY(items && items->count() > 3);
    QCOMPARE(items->item(1)->data(Qt::UserRole).toString(), QStringLiteral("workspace_commands"));
    QSet<QString> configurableItems;
    QListWidgetItem *helpItem = nullptr;
    for (int row = 0; row < items->count(); ++row) {
        auto *item = items->item(row);
        const auto id = item->data(Qt::UserRole).toString();
        QVERIFY(buttons.contains(id));
        QCOMPARE(item->text(), buttons.value(id)->accessibleName());
        QVERIFY2(!item->icon().isNull(), qPrintable(id));
        QCOMPARE(item->checkState(), Qt::Checked);
        configurableItems.insert(id);
        if (id == QStringLiteral("open_help"))
            helpItem = item;
    }
    QCOMPARE(configurableItems.size(), 4);
    QVERIFY(helpItem);
    auto *moveDown = settings->findChild<QPushButton *>(QStringLiteral("navigationMoveDown"));
    QVERIFY(moveDown);
    items->setCurrentItem(helpItem);
    QVERIFY(moveDown->isEnabled());
    moveDown->click();
    QCOMPARE(items->row(helpItem), items->count() - 1);
    QCOMPARE(items->currentItem(), helpItem);
    QVERIFY(!moveDown->isEnabled());
    const auto savedOrder = darkeye::settings::app(paths.settingsFile()).navigationItemOrder;
    QCOMPARE(savedOrder.size(), items->count());
    QCOMPARE(savedOrder.last(), QStringLiteral("open_help"));
    QTRY_VERIFY(help->mapTo(bar, QPoint()).y() > settingsButton->mapTo(bar, QPoint()).y());
    helpItem->setCheckState(Qt::Unchecked);
    QVERIFY(help->isHidden());
    QVERIFY(settingsButton->isVisible());
    QCOMPARE(darkeye::settings::app(paths.settingsFile()).hiddenNavigationItems,
             QStringList{QStringLiteral("open_help")});

    toggle->click();
    QVERIFY(bar->isHidden());
    QVERIFY(!darkeye::settings::app(paths.settingsFile()).navigationBarVisible);
    {
        darkeye::DesktopRuntime reopenedRuntime({}, {}, paths);
        darkeye::MainWindow reopened(themes, {}, {}, paths, reopenedRuntime);
        auto *reopenedBar = reopened.findChild<QWidget *>(barName);
        QVERIFY(reopenedBar && reopenedBar->isHidden());
        const auto reopenedButtons = reopenedBar->findChildren<QPushButton *>();
        const auto reopenedHelp = std::ranges::find_if(reopenedButtons, [](const auto *button) {
            return button->property("navigationId").toString() == QStringLiteral("open_help");
        });
        QVERIFY(reopenedHelp != reopenedButtons.end() && (*reopenedHelp)->isHidden());
        QCOMPARE(reopenedBar->layout()->itemAt(reopenedBar->layout()->count() - 1)->widget(), *reopenedHelp);
    }

    settings->hide();
    auto *settingsAction = window.findChild<QAction *>(QStringLiteral("open_settings"));
    QVERIFY(settingsAction);
    settingsAction->trigger();
    QVERIFY(settings->isVisible());
    toggle->click();
    QVERIFY(bar->isVisible());
    QVERIFY(darkeye::settings::app(paths.settingsFile()).navigationBarVisible);
    QVERIFY(help->isHidden());
    helpItem->setCheckState(Qt::Checked);
    QVERIFY(help->isVisible());
    QVERIFY(darkeye::settings::app(paths.settingsFile()).hiddenNavigationItems.isEmpty());
    QTRY_VERIFY(help->mapTo(bar, QPoint()).y() > settingsButton->mapTo(bar, QPoint()).y());
}

void MainWindowSmokeTest::sidebarButtonsAndVisibilitySettings()
{
    using darkeye::myads::Placement;
    using darkeye::myads::SidebarSide;
    using darkeye::myads::WorkspaceWidget;

    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    auto appSettings = darkeye::settings::app(paths.settingsFile());
    appSettings.leftSidebarAutoCollapse = false;
    darkeye::settings::saveApp(appSettings, paths.settingsFile());
    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.resize(1000, 700);
    window.show();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());

    const auto leftName = QStringLiteral("MyAdsLeftSidebarToggle");
    const auto rightName = QStringLiteral("MyAdsRightSidebarToggle");
    auto *workspace = window.findChild<WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace);
    auto *left = workspace->findChild<QToolButton *>(leftName);
    auto *right = workspace->findChild<QToolButton *>(rightName);
    QVERIFY(left && left->isVisible());
    QVERIFY(right && right->isVisible());

    QVERIFY(workspace->resetToSingleEmptyPane());
    auto *center = workspace->rootPane();
    QCOMPARE(left->parentWidget(), center);
    QCOMPARE(right->parentWidget(), center);
    QTRY_COMPARE(left->x(), 0);
    QTRY_COMPARE(right->geometry().right(), center->width() - 1);
    QCOMPARE(left->y(), right->y());

    auto *rightPane = workspace->split(center, Placement::Right);
    QVERIFY(rightPane);
    QCOMPARE(left->parentWidget(), center);
    QCOMPARE(right->parentWidget(), rightPane);

    const auto addTab = [workspace](darkeye::myads::PaneWidget *pane, const QString &title) {
        auto config = workspace->createContentConfig();
        config.title = title;
        QVERIFY(workspace->fillPane(pane, config));
    };
    addTab(center, QStringLiteral("Center left"));
    addTab(rightPane, QStringLiteral("Center right"));
    auto *leftSidebar = workspace->sidebarPane(SidebarSide::Left);
    auto *rightSidebar = workspace->sidebarPane(SidebarSide::Right);
    auto *leftEditor = new QLineEdit;
    auto *rightEditor = new QLineEdit;
    QVERIFY(workspace->fillPane(leftSidebar, {.widget = leftEditor}));
    QVERIFY(workspace->fillPane(rightSidebar, {.widget = rightEditor}));
    auto *leftTabs = leftSidebar->findChild<QTabBar *>();
    auto *rightTabs = rightSidebar->findChild<QTabBar *>();
    auto *centerTabs = center->findChild<QTabBar *>();
    QVERIFY(leftTabs && rightTabs && centerTabs);

    QCOMPARE(left->contentsRect().size(), QSize(26, 26));
    QCOMPARE(right->contentsRect().size(), QSize(26, 26));
    QCOMPARE(left->contentsMargins(), QMargins(6, 0, 0, 0));
    QCOMPARE(right->contentsMargins(), QMargins(0, 0, 6, 0));
    const auto verifyStripLine = [workspace, left, right] {
        // The tab strip rail shares one selected-fill token and paints the
        // same baseline across visible panes; verify the geometry of each
        // visible pane's tab bar instead of sampling workspace pixels.
        QVERIFY(qobject_cast<darkeye::myads::PaneWidget *>(left->parentWidget()));
        QVERIFY(qobject_cast<darkeye::myads::PaneWidget *>(right->parentWidget()));
        const auto &theme = workspace->theme();
        QVERIFY(theme.tabSelected.isValid());
        QVERIFY(theme.border.isValid());
        QVERIFY(theme.tabBarBackground.isValid());
        int visiblePanes = 0;
        for (const QString &id : workspace->visiblePaneIds()) {
            auto *pane = workspace->pane(id);
            QVERIFY(pane);
            auto *tabBar = pane->findChild<QTabBar *>();
            QVERIFY(tabBar);
            QVERIFY(tabBar->isVisible());
            QVERIFY(tabBar->count() > 0);
            QVERIFY(tabBar->tabRect(tabBar->currentIndex()).isValid());
            ++visiblePanes;
        }
        QVERIFY(visiblePanes >= 2);
        QCOMPARE(left->mapTo(workspace, QPoint()).y(), right->mapTo(workspace, QPoint()).y());
    };
    const auto clickAt = [&window](const QPoint &point) {
        QTest::mouseClick(window.windowHandle(), Qt::LeftButton, Qt::NoModifier, point);
    };
    const QPoint leftClick = left->mapTo(&window, left->contentsRect().center());
    const QPoint rightClick = right->mapTo(&window, right->contentsRect().center());
    verifyStripLine();
    clickAt(left->mapTo(&window, QPoint(2, left->height() / 2)));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    clickAt(right->mapTo(&window, QPoint(right->width() - 3, right->height() / 2)));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
    clickAt(leftClick);
    QTRY_VERIFY(workspace->isSidebarOpen(SidebarSide::Left));
    QCOMPARE(left->parentWidget(), workspace->sidebarPane(SidebarSide::Left));
    QTRY_COMPARE(left->mapTo(&window, left->contentsRect().center()), leftClick);
    verifyStripLine();
    QTRY_VERIFY(leftTabs->hasFocus());
    leftEditor->setFocus();
    QTRY_VERIFY(leftEditor->hasFocus());
    clickAt(rightClick);
    QTRY_VERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    QCOMPARE(right->parentWidget(), workspace->sidebarPane(SidebarSide::Right));
    QTRY_COMPARE(right->mapTo(&window, right->contentsRect().center()), rightClick);
    QCoreApplication::processEvents();
    QTRY_VERIFY(rightTabs->hasFocus());
    QCOMPARE(workspace->activePane(), rightSidebar);
    rightEditor->setFocus();
    QTRY_VERIFY(rightEditor->hasFocus());
    clickAt(rightClick);
    QTRY_VERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
    QTRY_VERIFY(centerTabs->hasFocus());
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Left));
    clickAt(rightClick);
    QTRY_VERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    QTRY_VERIFY(rightTabs->hasFocus());
    verifyStripLine();
    clickAt(leftClick);
    QTRY_VERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    clickAt(rightClick);
    QTRY_VERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
    clickAt(rightClick);
    QTRY_VERIFY(workspace->isSidebarOpen(SidebarSide::Right));

    auto *settingsAction = window.findChild<QAction *>(QStringLiteral("open_settings"));
    QVERIFY(settingsAction);
    settingsAction->trigger();
    auto *settings = window.findChild<darkeye::SettingsDialog *>();
    QVERIFY(settings && settings->isVisible());
    auto *sidebarSettings = settings->findChild<darkeye::SidebarSettingsPage *>();
    QVERIFY(sidebarSettings);
    sidebarSettings->initialize();
    auto *leftSetting = sidebarSettings->findChild<darkeye::ToggleSwitch *>(QStringLiteral("leftSidebarToggleVisible"));
    auto *rightSetting = sidebarSettings->findChild<darkeye::ToggleSwitch *>(QStringLiteral("rightSidebarToggleVisible"));
    QVERIFY(leftSetting && leftSetting->isChecked());
    QVERIFY(rightSetting && rightSetting->isChecked());
    leftSetting->click();
    QVERIFY(left->isHidden());
    QVERIFY(!right->isHidden());
    rightSetting->click();
    leftSetting->click();
    QVERIFY(!left->isHidden());
    QVERIFY(right->isHidden());
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Right));

    darkeye::DesktopRuntime reopenedRuntime({}, {}, paths);
    darkeye::MainWindow reopened(themes, {}, {}, paths, reopenedRuntime);
    auto *reopenedLeft = reopened.findChild<QToolButton *>(leftName);
    auto *reopenedRight = reopened.findChild<QToolButton *>(rightName);
    QVERIFY(reopenedLeft && !reopenedLeft->isHidden());
    QVERIFY(reopenedRight && reopenedRight->isHidden());
}

void MainWindowSmokeTest::sidebarShortcutsAndAutoCollapseSetting()
{
    using darkeye::myads::SidebarSide;
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.show();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());

    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace);
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QVERIFY(!workspace->isSidebarOpen(SidebarSide::Right));
    const auto modifiers = Qt::ControlModifier | Qt::ShiftModifier;
    QTest::keyClick(window.windowHandle(), Qt::Key_1, modifiers);
    QTRY_VERIFY(workspace->isSidebarOpen(SidebarSide::Left));
    QTest::keyClick(window.windowHandle(), Qt::Key_2, modifiers);
    QTRY_VERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    QTRY_VERIFY(!workspace->isSidebarOpen(SidebarSide::Left));
    QTest::keyClick(window.windowHandle(), Qt::Key_2, modifiers);
    QTRY_VERIFY(!workspace->isSidebarOpen(SidebarSide::Right));

    QTest::keyClick(window.windowHandle(), Qt::Key_Comma, Qt::ControlModifier);
    auto *settings = window.findChild<darkeye::SettingsDialog *>();
    QVERIFY(settings && settings->isVisible());
    auto *settingsMenu = settings->findChild<QListWidget *>(QStringLiteral("DesignListWidget"));
    QVERIFY(settingsMenu);
    const auto sidebarSections = settingsMenu->findItems(QStringLiteral("边栏"), Qt::MatchExactly);
    QCOMPARE(sidebarSections.size(), 1);
    QTest::mouseClick(settingsMenu->viewport(), Qt::LeftButton, Qt::NoModifier,
                      settingsMenu->visualItemRect(sidebarSections.first()).center());
    auto *sidebarSettings = settings->findChild<darkeye::SidebarSettingsPage *>();
    QVERIFY(sidebarSettings && sidebarSettings->isVisible());
    auto *leftAutoCollapse =
        sidebarSettings->findChild<darkeye::ToggleSwitch *>(QStringLiteral("leftSidebarAutoCollapse"));
    auto *rightAutoCollapse =
        sidebarSettings->findChild<darkeye::ToggleSwitch *>(QStringLiteral("rightSidebarAutoCollapse"));
    QVERIFY(leftAutoCollapse && leftAutoCollapse->isChecked());
    QVERIFY(rightAutoCollapse && !rightAutoCollapse->isChecked());
    leftAutoCollapse->click();
    QVERIFY(!darkeye::settings::app(paths.settingsFile()).leftSidebarAutoCollapse);
    QVERIFY(!darkeye::settings::app(paths.settingsFile()).rightSidebarAutoCollapse);
    settings->hide();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());

    QTest::keyClick(window.windowHandle(), Qt::Key_1, modifiers);
    QTRY_VERIFY(workspace->isSidebarOpen(SidebarSide::Left));
    workspace->rootPane()->focusTabBar();
    QCoreApplication::processEvents();
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Left));
    QTest::keyClick(window.windowHandle(), Qt::Key_2, modifiers);
    QTRY_VERIFY(workspace->isSidebarOpen(SidebarSide::Right));
    workspace->rootPane()->focusTabBar();
    QCoreApplication::processEvents();
    QVERIFY(workspace->isSidebarOpen(SidebarSide::Right));

    const auto legacyFile = temp.root.filePath(QStringLiteral("legacy.ini"));
    QSettings legacy(legacyFile, QSettings::IniFormat);
    legacy.setValue(QStringLiteral("Workspace/SidebarAutoCollapse"), true);
    legacy.sync();
    QVERIFY(darkeye::settings::ensureDefaults(legacyFile));
    legacy.sync();
    QVERIFY(!legacy.contains(QStringLiteral("Workspace/SidebarAutoCollapse")));
    auto migrated = darkeye::settings::app(legacyFile);
    QVERIFY(migrated.leftSidebarAutoCollapse);
    QVERIFY(migrated.rightSidebarAutoCollapse);
    migrated.rightSidebarAutoCollapse = false;
    darkeye::settings::saveApp(migrated, legacyFile);
    const auto saved = darkeye::settings::app(legacyFile);
    QVERIFY(saved.leftSidebarAutoCollapse);
    QVERIFY(!saved.rightSidebarAutoCollapse);
}

void MainWindowSmokeTest::singleKeyClosesActiveTabOutsideTextInput()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.show();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());

    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace);
    auto *pane = workspace->rootPane();
    const auto first = QStringLiteral("first");
    const auto second = QStringLiteral("second");
    auto *input = new QLineEdit;
    QVERIFY(pane->addContent(first, first, new QWidget));
    QVERIFY(pane->addContent(second, second, input));
    QVERIFY(pane->setCurrentContentId(second));
    input->setFocus();
    QTRY_VERIFY(input->hasFocus());

    QTest::keyClick(window.windowHandle(), Qt::Key_X);
    QCOMPARE(input->text(), QStringLiteral("x"));
    QCOMPARE(pane->currentContentId(), second);

    pane->focusTabBar();
    QTest::keyClick(window.windowHandle(), Qt::Key_X);
    QCOMPARE(pane->contentIds(), QStringList{first});
    QCOMPARE(pane->currentContentId(), first);
}

void MainWindowSmokeTest::paneTabShortcutsCanBeCustomized()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.show();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());

    const QKeySequence nextDefault(Qt::Key_G, Qt::Key_T);
    const QKeySequence previousDefault(QKeyCombination(Qt::Key_G), Qt::ShiftModifier | Qt::Key_T);
    const auto cycleTab = [&window](Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QTest::keyClick(window.windowHandle(), Qt::Key_G);
        QTest::keyClick(window.windowHandle(), Qt::Key_T, modifiers);
    };

    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace);
    auto *left = workspace->rootPane();
    auto *right = workspace->split(left, darkeye::myads::Placement::Right);
    QVERIFY(right);
    const auto first = QStringLiteral("first");
    const auto second = QStringLiteral("second");
    const auto third = QStringLiteral("third");
    const auto fourth = QStringLiteral("fourth");
    const auto fifth = QStringLiteral("fifth");
    auto *leftInput = new QLineEdit;
    auto *rightInput = new QLineEdit;
    QVERIFY(left->addContent(first, first, leftInput));
    QVERIFY(left->addContent(second, second, new QWidget));
    QVERIFY(left->addContent(third, third, new QWidget));
    QVERIFY(right->addContent(fourth, fourth, rightInput));
    QVERIFY(right->addContent(fifth, fifth, new QWidget));
    QVERIFY(right->setCurrentContentId(fourth));
    QVERIFY(left->setCurrentContentId(first));
    left->focusTabBar();
    QCOMPARE(workspace->activePane(), left);
    cycleTab();
    QCOMPARE(left->currentContentId(), second);
    cycleTab(Qt::ShiftModifier);
    QCOMPARE(left->currentContentId(), first);
    cycleTab(Qt::ShiftModifier);
    QCOMPARE(left->currentContentId(), third);
    QCOMPARE(right->currentContentId(), fourth);
    right->focusTabBar();
    QCOMPARE(workspace->activePane(), right);
    cycleTab();
    QCOMPARE(right->currentContentId(), fifth);
    QCOMPARE(left->currentContentId(), third);

    QTest::keyClick(window.windowHandle(), Qt::Key_Comma, Qt::ControlModifier);
    auto *settings = window.findChild<darkeye::SettingsDialog *>();
    QVERIFY(settings && settings->isVisible());
    auto *settingsSearch = settings->findChild<QLineEdit *>();
    QVERIFY(settingsSearch);
    settingsSearch->setText(QStringLiteral("下一个标签页"));
    QTest::keyClick(settingsSearch, Qt::Key_Return);
    auto *page = settings->findChild<darkeye::ShortcutSettingsPage *>();
    QVERIFY(page && page->isVisible());
    auto *nextRow = page->findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_next_tab"));
    auto *previousRow = page->findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_previous_tab"));
    QVERIFY(nextRow && previousRow);
    auto *nextEditor = nextRow->findChild<QKeySequenceEdit *>();
    auto *previousEditor = previousRow->findChild<QKeySequenceEdit *>();
    auto *reset = findSettingsButton(nextRow, QStringLiteral("恢复"));
    QVERIFY(nextEditor && previousEditor && reset);
    QCOMPARE(nextEditor->keySequence(), nextDefault);
    QCOMPARE(previousEditor->keySequence(), previousDefault);

    nextEditor->setFocus();
    QTest::keyClick(nextEditor, Qt::Key_F8, Qt::ControlModifier);
    QTRY_VERIFY(QFile::exists(paths.shortcutsFile()));
    QFile shortcutFile(paths.shortcutsFile());
    QVERIFY(shortcutFile.open(QIODevice::ReadOnly));
    QCOMPARE(QJsonDocument::fromJson(shortcutFile.readAll()).object().value(QStringLiteral("next_tab")).toString(),
             QStringLiteral("Ctrl+F8"));
    shortcutFile.close();
    auto *nextAction = window.findChild<QAction *>(QStringLiteral("next_tab"));
    QVERIFY(nextAction);
    const auto customNext = QKeySequence(Qt::CTRL | Qt::Key_F8);
    QCOMPARE(nextAction->shortcut(), customNext);
    settings->hide();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());
    workspace->setActivePane(right);
    cycleTab();
    QCOMPARE(right->currentContentId(), fifth);
    QTest::keyClick(window.windowHandle(), Qt::Key_F8, Qt::ControlModifier);
    QCOMPARE(right->currentContentId(), fourth);
    reset->click();
    QCOMPARE(nextEditor->keySequence(), nextDefault);
    QCOMPARE(nextAction->shortcut(), nextDefault);
    QTest::keyClick(window.windowHandle(), Qt::Key_F8, Qt::ControlModifier);
    QCOMPARE(right->currentContentId(), fourth);
    cycleTab();
    QCOMPARE(right->currentContentId(), fifth);
    QCOMPARE(left->currentContentId(), third);
}

void MainWindowSmokeTest::paneShortcutsFollowLayoutOrder()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.show();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace);
    auto *left = workspace->rootPane();
    auto *input = new QLineEdit;
    QVERIFY(left->addContent(QStringLiteral("left"), QStringLiteral("Left"), input));
    const auto cyclePane = [&window](Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QTest::keyClick(window.windowHandle(), Qt::Key_G);
        QTest::keyClick(window.windowHandle(), Qt::Key_W, modifiers);
    };
    left->focusTabBar();
    cyclePane();
    QCOMPARE(workspace->activePane(), left);

    auto *bottom = workspace->split(left, darkeye::myads::Placement::Bottom);
    QVERIFY(bottom);
    auto *top = workspace->split(left, darkeye::myads::Placement::Top);
    QVERIFY(top);
    QVERIFY(top->addContent(QStringLiteral("top"), QStringLiteral("Top"), new QWidget));
    QVERIFY(bottom->addContent(QStringLiteral("bottom"), QStringLiteral("Bottom"), new QWidget));
    QTRY_VERIFY(input->isVisible());
    left->focusTabBar();
    QCOMPARE(workspace->activePane(), left);
    QTest::keyClick(window.windowHandle(), Qt::Key_Right, Qt::ControlModifier | Qt::AltModifier);
    QCOMPARE(workspace->activePane(), left);

    cyclePane();
    QCOMPARE(workspace->activePane(), bottom);
    QCOMPARE(QApplication::focusWidget(), bottom->findChild<QTabBar *>());
    cyclePane();
    QCOMPARE(workspace->activePane(), top);
    cyclePane(Qt::ShiftModifier);
    QCOMPARE(workspace->activePane(), bottom);
    cyclePane(Qt::ShiftModifier);
    QCOMPARE(workspace->activePane(), left);
    QCOMPARE(left->contentWidget(left->currentContentId()), input);

    QTest::keyClick(window.windowHandle(), Qt::Key_Comma, Qt::ControlModifier);
    auto *settings = window.findChild<darkeye::SettingsDialog *>();
    QVERIFY(settings && settings->isVisible());
    auto *search = settings->findChild<QLineEdit *>();
    QVERIFY(search);
    search->setText(QStringLiteral("下一个窗格"));
    QTest::keyClick(search, Qt::Key_Return);
    auto *page = settings->findChild<darkeye::ShortcutSettingsPage *>();
    QVERIFY(page && page->isVisible());
    auto *next = page->findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_next_pane"));
    auto *previous = page->findChild<QWidget *>(QStringLiteral("ShortcutSettingRow_previous_pane"));
    QVERIFY(next && previous);
    auto *nextEditor = next->findChild<QKeySequenceEdit *>();
    auto *previousEditor = previous->findChild<QKeySequenceEdit *>();
    QVERIFY(nextEditor && previousEditor);
    QCOMPARE(nextEditor->keySequence(), QKeySequence(Qt::Key_G, Qt::Key_W));
    QCOMPARE(previousEditor->keySequence(), QKeySequence(QKeyCombination(Qt::Key_G), Qt::ShiftModifier | Qt::Key_W));

    nextEditor->setFocus();
    QTest::keyClick(nextEditor, Qt::Key_G);
    QTest::keyClick(nextEditor, Qt::Key_J);
    auto *nextAction = window.findChild<QAction *>(QStringLiteral("next_pane"));
    QVERIFY(nextAction);
    QTRY_COMPARE(nextAction->shortcut(), QKeySequence(Qt::Key_G, Qt::Key_J));
    QFile file(paths.shortcutsFile());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("next_pane")).toString(),
             QStringLiteral("G, J"));
    settings->hide();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());
    left->focusTabBar();
    QTest::keyClick(window.windowHandle(), Qt::Key_G);
    QTest::keyClick(window.windowHandle(), Qt::Key_J);
    QCOMPARE(workspace->activePane(), bottom);
}

void MainWindowSmokeTest::vimNavigationShortcutsRespectTextInput()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.show();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());

    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace);
    auto *left = workspace->rootPane();
    auto *right = workspace->split(left, darkeye::myads::Placement::Right);
    QVERIFY(right);
    const auto first = QStringLiteral("first");
    const auto second = QStringLiteral("second");
    const auto third = QStringLiteral("third");
    auto *input = new QLineEdit;
    QVERIFY(left->addContent(first, first, input));
    QVERIFY(left->addContent(second, second, new QWidget));
    QVERIFY(left->addContent(third, third, new QWidget));
    QVERIFY(right->addContent(QStringLiteral("right"), QStringLiteral("Right"), new QWidget));
    QVERIFY(left->setCurrentContentId(first));

    auto *keys = window.windowHandle();
    const auto navigate = [keys](Qt::Key secondKey, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QTest::keyClick(keys, Qt::Key_G);
        QTest::keyClick(keys, secondKey, modifiers);
    };
    left->focusTabBar();
    QCOMPARE(workspace->activePane(), left);
    navigate(Qt::Key_T);
    QCOMPARE(left->currentContentId(), second);
    navigate(Qt::Key_T, Qt::ShiftModifier);
    QCOMPARE(left->currentContentId(), first);
    navigate(Qt::Key_T, Qt::ShiftModifier);
    QCOMPARE(left->currentContentId(), third);
    navigate(Qt::Key_W);
    QCOMPARE(workspace->activePane(), right);
    navigate(Qt::Key_W, Qt::ShiftModifier);
    QCOMPARE(workspace->activePane(), left);

    QVERIFY(left->setCurrentContentId(first));
    QTest::keyClick(keys, Qt::Key_G);
    input->setFocus();
    QTRY_VERIFY(input->hasFocus());
    QTest::keyClick(keys, Qt::Key_T);
    QTest::keyClicks(input, QStringLiteral("gtgTgwgW"));
    QCOMPARE(input->text(), QStringLiteral("tgtgTgwgW"));
    QCOMPARE(left->currentContentId(), first);
    QCOMPARE(workspace->activePane(), left);

    left->focusTabBar();
    QTest::keyClick(keys, Qt::Key_G);
    QTest::keyClick(keys, Qt::Key_Escape);
    QTest::keyClick(keys, Qt::Key_T);
    QCOMPARE(left->currentContentId(), first);
}

void MainWindowSmokeTest::previousActiveTabShortcutFollowsActivationHistory()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime({}, {}, paths);
    darkeye::MainWindow window(themes, {}, {}, paths, windowRuntime);
    window.show();
    setActiveTestWindow(window);
    QTRY_VERIFY(window.isActiveWindow());
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace);
    const auto *action = window.findChild<QAction *>(QStringLiteral("previous_active_tab"));
    QVERIFY(action);
    QCOMPARE(action->shortcut(), QKeySequence(Qt::Key_G, Qt::Key_B));
    const auto goBack = [&window] {
        QTest::keyClick(window.windowHandle(), Qt::Key_G);
        QTest::keyClick(window.windowHandle(), Qt::Key_B);
    };

    auto *left = workspace->rootPane();
    const auto leftFirst = QStringLiteral("left-first");
    const auto leftSecond = QStringLiteral("left-second");
    const auto rightFirst = QStringLiteral("right-first");
    const auto rightSecond = QStringLiteral("right-second");
    QVERIFY(left->addContent(leftFirst, leftFirst, new QWidget));
    left->focusTabBar();
    goBack();
    QCOMPARE(left->currentContentId(), leftFirst);

    auto *right = workspace->split(left, darkeye::myads::Placement::Right);
    QVERIFY(right);
    QVERIFY(right->addContent(rightFirst, rightFirst, new QWidget));
    QVERIFY(right->addContent(rightSecond, rightSecond, new QWidget));
    QVERIFY(right->setCurrentContentId(rightFirst));
    QVERIFY(left->addContent(leftSecond, leftSecond, new QWidget));
    QVERIFY(left->setCurrentContentId(leftSecond));
    left->focusTabBar();
    QCoreApplication::processEvents();

    auto *rightBar = right->findChild<QTabBar *>();
    QVERIFY(rightBar);
    QTest::mouseClick(rightBar, Qt::LeftButton, Qt::NoModifier, rightBar->tabRect(1).center());
    QCoreApplication::processEvents();
    QCOMPARE(workspace->activePane(), right);
    QCOMPARE(right->currentContentId(), rightSecond);

    goBack();
    QCOMPARE(workspace->activePane(), left);
    QCOMPARE(left->currentContentId(), leftSecond);
    goBack();
    QCOMPARE(workspace->activePane(), right);
    QCOMPARE(right->currentContentId(), rightSecond);

    QVERIFY(left->removeContent(leftSecond));
    goBack();
    QCOMPARE(workspace->activePane(), left);
    QCOMPARE(left->currentContentId(), leftFirst);
}

void MainWindowSmokeTest::dvdCoverRoutesWheelAndRightDragToScene()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(privateDatabase.open(directory.filePath(QStringLiteral("private.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));

    darkeye::Work work;
    work.serialNumber = QStringLiteral("WHEEL-001");
    const auto id = darkeye::WorkRepository(database.database()).insertComplete(work, {}, {}, {}, &error);
    QVERIFY(id);
    QList<darkeye::WorkSummary> works;
    for (int i = 1; i <= 21; ++i)
        works.append(darkeye::WorkSummary{.id = *id + i, .serialNumber = QString::number(i)});
    works[10] = darkeye::WorkSummary{.id = *id, .serialNumber = work.serialNumber};

    darkeye::DvdShelfView view(database.database(), privateDatabase.database(), directory.path(), directory.path());
    view.setFixedSize(1280, 800);
    view.setWorks(works);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *scene = view.findChild<darkeye::dvd_scene::DvdSceneWidget *>();
    auto *cover = view.findChild<QScrollArea *>(QStringLiteral("ShelfCoverInfo"));
    QVERIFY(scene && cover);
    QVERIFY(view.openWork(*id));
    QTRY_VERIFY(cover->isVisible());
    QCOMPARE(cover->verticalScrollBar()->maximum(), cover->verticalScrollBar()->minimum());

    auto *code = cover->findChild<QToolButton *>(QStringLiteral("ShelfCode"));
    QVERIFY(code);
    const auto dragStart = code->mapTo(&view, code->rect().center());
    QCOMPARE(view.childAt(dragStart), code);
    const auto yaw = scene->renderWidget()->camera().yaw;
    const auto dragEnd = dragStart + QPoint(40, 20);
    QTest::mousePress(view.windowHandle(), Qt::RightButton, Qt::NoModifier, dragStart);
    QTest::mouseMove(view.windowHandle(), dragEnd);
    QTest::mouseRelease(view.windowHandle(), Qt::RightButton, Qt::NoModifier, dragEnd);
    QCOMPARE(scene->renderWidget()->camera().yaw, yaw - 6.0f);
    QVERIFY(scene->isFullyExpanded());

    QTRY_VERIFY(cover->isVisible());
    code = cover->findChild<QToolButton *>(QStringLiteral("ShelfCode"));
    QVERIFY(code);
    const auto point = code->mapTo(&view, code->rect().center());
    QCOMPARE(view.childAt(point), code);
    const float offsetTarget = scene->shelfTargetOffset();
    QTest::wheelEvent(view.windowHandle(), point, QPoint(0, -120));
    QVERIFY(scene->shelfTargetOffset() > offsetTarget);
    QTRY_VERIFY(scene->selectedId().isEmpty());
    QVERIFY(!scene->isExpanded());
}

void MainWindowSmokeTest::browseScrollShortcutsMoveActivePage()
{
    WorkspaceDirectories temp;
    QVERIFY2(temp.initialize(), qPrintable(temp.error));
    const auto &paths = temp.paths;
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::WorkRepository works(database.database());
    darkeye::PersonRepository people(database.database());
    for (int i = 0; i < 48; ++i) {
        darkeye::Work work;
        work.serialNumber = QStringLiteral("SCROLL-%1").arg(i);
        QVERIFY(works.insertComplete(work, {}, {}, {}, &error));
        QVERIFY(people.create(darkeye::PersonKind::Actor, QStringLiteral("Actor %1").arg(i), {}, &error));
        QVERIFY(people.create(darkeye::PersonKind::Actress, QStringLiteral("Actress %1").arg(i), {}, &error));
    }

    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    window.resize(850, 550);
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    QVERIFY(workspace && search);
    auto *down = window.findChild<QAction *>(QStringLiteral("browse_scroll_down"));
    auto *up = window.findChild<QAction *>(QStringLiteral("browse_scroll_up"));
    QVERIFY(down && up);
    QCOMPARE(down->shortcut(), QKeySequence(Qt::Key_J));
    QCOMPARE(up->shortcut(), QKeySequence(Qt::Key_K));
    QVERIFY(!down->isEnabled());

    search->openRequested(QStringLiteral("shelf"));
    window.show();
    setActiveTestWindow(window);
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTRY_VERIFY(window.isActiveWindow());
    auto *shelfPane = workspace->activePane();
    auto *scene = shelfPane ? shelfPane->findChild<darkeye::dvd_scene::DvdSceneWidget *>() : nullptr;
    QVERIFY(scene);
    QTRY_VERIFY(scene->itemCount() > 10);
    shelfPane->focusTabBar();
    scene->setShelfOffset(0, true);
    QTest::keyClick(window.windowHandle(), Qt::Key_J);
    QVERIFY(scene->shelfTargetOffset() > 0);
    QTRY_VERIFY(scene->shelfOffset() > 0);
    QTest::keyClick(window.windowHandle(), Qt::Key_K);
    QCOMPARE(scene->shelfTargetOffset(), 0.0f);

    for (const auto &route : {QStringLiteral("mutiwork"), QStringLiteral("actor"), QStringLiteral("actress")}) {
        search->openRequested(route);
        auto *pane = workspace->activePane();
        auto *page = pane ? pane->contentWidget(route) : nullptr;
        QVERIFY(page);
        auto *area = page->findChild<QScrollArea *>(QStringLiteral("DesignLazyScrollArea"));
        QVERIFY(area);
        auto *bar = area->verticalScrollBar();
        QTRY_VERIFY(bar->maximum() > bar->minimum());
        pane->focusTabBar();
        bar->setValue(bar->minimum());
        QTest::keyClick(window.windowHandle(), Qt::Key_J);
        QVERIFY(bar->value() > bar->minimum());
        QTest::keyClick(window.windowHandle(), Qt::Key_K);
        QCOMPARE(bar->value(), bar->minimum());

        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_J, Qt::NoModifier, QStringLiteral("j"), true);
        QCoreApplication::sendEvent(QApplication::focusWidget(), &repeat);
        QVERIFY(bar->value() > bar->minimum());
        if (auto *input = page->findChild<QLineEdit *>()) {
            bar->setValue(bar->minimum());
            input->setFocus();
            QTRY_VERIFY(input->hasFocus());
            QTest::keyClick(window.windowHandle(), Qt::Key_J);
            QTest::keyClick(window.windowHandle(), Qt::Key_K);
            QCOMPARE(input->text(), QStringLiteral("jk"));
            QCOMPARE(bar->value(), bar->minimum());
        }
    }
}

void MainWindowSmokeTest::restoredTabsDeferInitialization()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));

    darkeye::PersonRepository people(database.database());
    const auto actress = people.create(darkeye::PersonKind::Actress, QStringLiteral("Test Actress"), {});
    const auto actor = people.create(darkeye::PersonKind::Actor, QStringLiteral("Test Actor"), {});
    QVERIFY(actress && actor);
    const auto actressRoute = QStringLiteral("modify_actress/%1").arg(*actress);
    const auto actorRoute = QStringLiteral("modify_actor/%1").arg(*actor);
    const auto searchRoute = QStringLiteral("search/missing");
    const auto activeRoute = QStringLiteral("inbox");
    darkeye::Work work;
    work.serialNumber = QStringLiteral("FANART-001");
    const auto workId = darkeye::WorkRepository(database.database()).insertComplete(work, {}, {}, {}, &error);
    QVERIFY2(workId, qPrintable(error));
    const auto removedCollectionRoute = QStringLiteral("work_collection/5dfd939b-5da3-4e34-ab94-b25d783c8ab9");
    const QStringList removedRoutes{removedCollectionRoute, removedCollectionRoute + QStringLiteral("/shelf"),
                                    removedCollectionRoute + QStringLiteral("/chart"),
                                    QStringLiteral("fanart"), QStringLiteral("fanart_work/%1").arg(*workId)};
    const QStringList lazyRoutes{
        QStringLiteral("manage_tags"), QStringLiteral("manage_makers"), QStringLiteral("manage_labels"),
        QStringLiteral("manage_series"), QStringLiteral("manage_summary"), QStringLiteral("manage_quality"), QStringLiteral("manage_records"),
        QStringLiteral("manage_deleted"), QStringLiteral("manage_trash"), QStringLiteral("timeline"),
        actressRoute, actorRoute,
    };
    {
        darkeye::myads::WorkspaceWidget saved;
        auto *pane = saved.rootPane();
        for (const auto &route : lazyRoutes + removedRoutes + QStringList{searchRoute, activeRoute})
            QVERIFY(saved.fillPane(pane, {.contentId = route}));
        QVERIFY(saved.saveLayout(QDir(paths.dataDirectory()).filePath(QStringLiteral("workspace-v2.json")),
                                 [](const auto *, const QString &id) {
                                     return QJsonObject{{QStringLiteral("content_id"), id}};
                                 }, {}, &error));
    }

    darkeye::ThemeService themes(*qApp);
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    window.show();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace);
    auto *pane = workspace->findPaneByContentId(activeRoute);
    QVERIFY(pane);
    QCOMPARE(pane->currentContentId(), activeRoute);
    for (const auto &route : removedRoutes)
        QVERIFY(!workspace->findPaneByContentId(route));
    auto *search = pane->contentWidget(searchRoute);
    QVERIFY(search);
    QVERIFY(!search->findChild<QListWidget *>());
    for (const auto &route : lazyRoutes) {
        auto *page = dynamic_cast<darkeye::LazyWidget *>(pane->contentWidget(route));
        QVERIFY2(page, qPrintable(route));
        QVERIFY2(!page->isInitialized(), qPrintable(route));
    }
    for (const auto &route : lazyRoutes) {
        QVERIFY(pane->setCurrentContentId(route));
        auto *page = dynamic_cast<darkeye::LazyWidget *>(pane->contentWidget(route));
        QVERIFY2(page->isInitialized(), qPrintable(route));
    }
    QCOMPARE(pane->contentTitle(actressRoute), QStringLiteral("编辑 · Test Actress"));
    QCOMPARE(qobject_cast<darkeye::PersonEditorPage *>(pane->contentWidget(actressRoute))->personId(), *actress);
    QCOMPARE(qobject_cast<darkeye::PersonEditorPage *>(pane->contentWidget(actorRoute))->personId(), *actor);

    const auto qualityRoute = QStringLiteral("manage_quality");
    auto *quality = qobject_cast<darkeye::DataQualityWidget *>(pane->contentWidget(qualityRoute));
    QVERIFY(quality);
    QVERIFY(pane->setCurrentContentId(qualityRoute));
    QTableWidget *qualityTable = nullptr;
    QTRY_VERIFY(qualityTable = quality->findChild<QTableWidget *>(QStringLiteral("DataQualityDetails")));
    QVERIFY(!quality->findChild<darkeye::SummaryQueryWidget *>());
    // The initial category shows duplicate people. Select incomplete works explicitly.
    auto *issues = quality->findChild<QListWidget *>(QStringLiteral("DataQualityIssues"));
    QVERIFY(issues);
    issues->setCurrentRow(4);
    QTRY_COMPARE(qualityTable->rowCount(), 1);
    QCOMPARE(qualityTable->item(0, 0)->text(), work.serialNumber);
    qualityTable->cellActivated(0, 0);
    QCOMPARE(workspace->activePane()->currentContentId(), QStringLiteral("work_edit/%1").arg(*workId));
    QVERIFY(pane->setCurrentContentId(qualityRoute));
    QPushButton *inboxButton = nullptr;
    for (auto *button : quality->findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("采集任务"))
            inboxButton = button;
    }
    QVERIFY(inboxButton);
    inboxButton->click();
    QCOMPARE(workspace->activePane()->currentContentId(), activeRoute);

    const auto summaryRoute = QStringLiteral("manage_summary");
    auto *summary = qobject_cast<darkeye::SummaryQueryWidget *>(pane->contentWidget(summaryRoute));
    QVERIFY(summary);
    QVERIFY(!summary->findChild<darkeye::DataQualityWidget *>());
    auto *queryType = summary->findChild<QComboBox *>();
    auto *table = summary->findChild<QTableView *>();
    QVERIFY(queryType && table);
    const QStringList personEditorRoutes{actressRoute, actorRoute};
    for (qsizetype i = 0; i < personEditorRoutes.size(); ++i) {
        QVERIFY(pane->setCurrentContentId(summaryRoute));
        queryType->setCurrentIndex(int(i) + 1);
        QCOMPARE(table->model()->rowCount(), 1);
        const auto editCell = table->model()->index(0, 0);
        table->scrollTo(editCell);
        QTRY_VERIFY(table->viewport()->rect().contains(table->visualRect(editCell).center()));
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                          table->visualRect(editCell).center());
        QCOMPARE(pane->currentContentId(), personEditorRoutes.at(i));
    }

    QVERIFY(pane->setCurrentContentId(searchRoute));
    const auto *results = search->findChild<QListWidget *>();
    QVERIFY(results);
    QCOMPARE(results->count(), 1);
    QCOMPARE(results->item(0)->text(), QStringLiteral("没有匹配结果"));
}

void MainWindowSmokeTest::workspaceRecoversWithoutWindowClose()
{
    using namespace darkeye::myads;
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));

    const auto layoutPath = QDir(paths.dataDirectory()).filePath(QStringLiteral("workspace-v2.json"));
    const auto actress = QStringLiteral("actress");
    const auto actor = QStringLiteral("actor");
    const auto tags = QStringLiteral("manage_tags");
    const auto savedTabs = [&layoutPath](const QString &paneId) {
        const auto contents = loadLayoutFile(layoutPath).value(QStringLiteral("pane_contents")).toObject();
        QStringList routes;
        for (const auto &tab : contents.value(paneId).toArray())
            routes.append(tab.toObject().value(QStringLiteral("content_id")).toString());
        return routes;
    };
    QString leftId;
    QString rightId;
    QList<int> splitSizes;
    darkeye::ThemeService themes(*qApp);
    {
        darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
        darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
        window.show();
        auto *workspace = window.findChild<WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
        auto *search = window.findChild<darkeye::WorkspaceSearch *>();
        QVERIFY(workspace && search);
        auto *left = workspace->rootPane();
        leftId = left->paneId();
        search->openRequested(actress);
        search->openRequested(actor);
        search->openRequested(tags);
        QTRY_COMPARE(savedTabs(leftId), (QStringList{actress, actor, tags}));

        auto *tabBar = left->findChild<QTabBar *>();
        QVERIFY(tabBar);
        tabBar->moveTab(0, 1);
        QTRY_COMPARE(savedTabs(leftId), (QStringList{actor, actress, tags}));
        QVERIFY(left->removeContent(actor));
        QTRY_COMPARE(savedTabs(leftId), (QStringList{actress, tags}));

        QVERIFY(workspace->moveContent(leftId, tags, leftId, DropZone::Right));
        auto *right = workspace->findPaneByContentId(tags);
        QVERIFY(right && right != left);
        rightId = right->paneId();
        QTRY_COMPARE(savedTabs(rightId), QStringList{tags});

        auto *splitter = qobject_cast<QSplitter *>(right->parentWidget());
        QVERIFY(splitter);
        splitter->setSizes({700, 300});
        const auto sizes = splitter->sizes();
        QVERIFY(sizes.first() > sizes.last());
        splitter->splitterMoved(sizes.first(), 1);
        QCOMPARE(workspace->layoutTree().root()->sizes, sizes);
        splitSizes = LayoutTree::fromJson(workspace->layoutTree().toJson()).root()->sizes;
        QTRY_COMPARE(LayoutTree::fromJson(loadLayoutFile(layoutPath)
                         .value(QStringLiteral("layout")).toObject()).root()->sizes, splitSizes);

        const auto activePaneKey = QStringLiteral("active_pane_id");
        workspace->setActivePane(left);
        QTRY_COMPARE(loadLayoutFile(layoutPath).value(activePaneKey).toString(), leftId);
        workspace->setActivePane(right);
        QTRY_COMPARE(loadLayoutFile(layoutPath).value(activePaneKey).toString(), rightId);
        // Destroy the window without calling closeEvent().
    }

    QSettings(paths.settingsFile(), QSettings::IniFormat)
        .setValue(QStringLiteral("workspace/activeRoute"), actress);
    darkeye::DesktopRuntime recoveredRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow recovered(themes, database.database(), privateDatabase.database(), paths, recoveredRuntime);
    const auto *workspace = recovered.findChild<WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(workspace && workspace->pane(leftId) && workspace->pane(rightId));
    QCOMPARE(workspace->pane(leftId)->contentIds(), QStringList{actress});
    QCOMPARE(workspace->activePane(), workspace->pane(rightId));
    QCOMPARE(workspace->activePane()->currentContentId(), tags);
    QCOMPARE(workspace->layoutTree().root()->sizes, splitSizes);
}

void MainWindowSmokeTest::workspaceSearchAndSessionLifecycle()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::PersonRepository people(database.database());
    const auto first = people.create(darkeye::PersonKind::Actress, QStringLiteral("测试人物甲"), QStringLiteral("Test A"), &error);
    const auto second = people.create(darkeye::PersonKind::Actress, QStringLiteral("测试人物乙"), QStringLiteral("Test B"), &error);
    QVERIFY(first && second);
    const auto actor = people.create(darkeye::PersonKind::Actor, QStringLiteral("测试男优"), QStringLiteral("Test Actor"), &error);
    const auto similarActor = people.create(darkeye::PersonKind::Actor, QStringLiteral("测试男优二"), QStringLiteral("Other Actor"), &error);
    QVERIFY2(actor && similarActor, qPrintable(error));
    const auto legacyActorRoute = QStringLiteral("actor_detail/%1").arg(*actor);
    darkeye::WorkRepository works(database.database());
    darkeye::ReferenceRepository references(database.database());
    const auto maker = references.create(
        {.kind = darkeye::ReferenceKind::Maker, .japaneseName = QStringLiteral("测试片商")}, &error);
    const auto label = references.create(
        {.kind = darkeye::ReferenceKind::Label, .japaneseName = QStringLiteral("测试厂牌")}, &error);
    const auto series = references.create(
        {.kind = darkeye::ReferenceKind::Series, .chineseName = QStringLiteral("测试系列"),
         .japaneseName = QStringLiteral("测试系列")}, &error);
    QVERIFY2(maker && label && series, qPrintable(error));
    darkeye::Work work; work.serialNumber = QStringLiteral("SEARCH-001"); work.chineseTitle = QStringLiteral("测试作品");
    work.makerId = maker;
    work.seriesId = series;
    const auto workId = works.insertComplete(work, {*first}, {*actor}, {}, &error);
    QVERIFY(workId);
    const auto firstRoute = QStringLiteral("actress_detail/") + QString::number(*first);
    const auto secondRoute = QStringLiteral("actress_detail/") + QString::number(*second);
    const auto workRoute = QStringLiteral("work_detail/") + QString::number(*workId);
    const auto shelfRoute = QStringLiteral("shelf");
    darkeye::Work otherWork;
    otherWork.serialNumber = QStringLiteral("OTHER-002");
    otherWork.labelId = label;
    otherWork.director = QStringLiteral("测试导演/甲");
    const auto otherWorkId = works.insertComplete(otherWork, {}, {*similarActor}, {}, &error);
    QVERIFY2(otherWorkId, qPrintable(error));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    {
        darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
        darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
        window.resize(1200, 800);
        window.show();
        window.raise();
        setActiveTestWindow(window);
        QTRY_VERIFY(window.isActiveWindow());
        auto *search = window.findChild<darkeye::WorkspaceSearch *>();
        auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
        auto *results = search->findChild<QListWidget *>();
        auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
        QVERIFY(input && results && workspace);
        QVERIFY(!search->isVisible());
        auto *startupPane = workspace->rootPane();
        for (auto *button : workspace->findChildren<QPushButton *>())
            QVERIFY(!button->isVisible());
        auto *emptyHint = window.findChild<QLabel *>(QStringLiteral("workspaceEmptyHint"));
        QVERIFY(emptyHint && emptyHint->isVisible());
        const auto openSearch = [&](Qt::Key key = Qt::Key_O) {
            setActiveTestWindow(window);
            QTest::keyClick(window.windowHandle(), key, Qt::ControlModifier);
        };
        openSearch();
        QTRY_VERIFY(search->isVisible() && input->hasFocus());
        QVERIFY(results->isHidden());
        QCOMPARE(window.windowHandle()->focusObject(), input);
        input->setText(QStringLiteral("统计"));
        QTRY_VERIFY(results->count() == 1 && results->item(0)->data(Qt::UserRole).toString().startsWith(QStringLiteral("search/")));
        openSearch(Qt::Key_P);
        QTRY_VERIFY(results->isVisible() && results->count() > 9);
        QVERIFY(input->text().isEmpty());
        QCOMPARE(startupPane->contentCount(), 0);
        const auto unopenedRoute = QStringLiteral("manage_tags");
        QVERIFY(!workspace->findPaneByContentId(unopenedRoute));
        bool listsUnopenedPage = false;
        for (int row = 0; row < results->count(); ++row) {
            const auto *item = results->item(row);
            if (item->data(Qt::UserRole).toString() == unopenedRoute)
                listsUnopenedPage = item->text() == QStringLiteral("页面 · 标签管理");
        }
        QVERIFY(listsUnopenedPage);
        for (int row = 1; row < results->count(); ++row)
            QTest::keyClick(input, Qt::Key_Down);
        QCOMPARE(results->currentRow(), results->count() - 1);
        QTRY_VERIFY(results->viewport()->rect().intersects(results->visualItemRect(results->currentItem())));
        openSearch();
        QVERIFY(results->isHidden());
        QTest::mouseClick(startupPane, Qt::LeftButton, Qt::NoModifier,
                          startupPane->rect().bottomLeft() + QPoint(5, -5));
        QTRY_VERIFY(!search->isVisible());
        openSearch();
        QTRY_VERIFY(search->isVisible() && input->hasFocus());
        startupPane->setFocusPolicy(Qt::ClickFocus);
        startupPane->setFocus();
        QTRY_VERIFY(!search->isVisible());
        openSearch();
        QTRY_VERIFY(search->isVisible());
        QTest::keyClick(input, Qt::Key_Escape);
        QTRY_VERIFY(!search->isVisible());

        openSearch();
        input->setText(QStringLiteral("统计"));
        QTest::keyClick(input, Qt::Key_Return);
        const auto fullResultsRoute = startupPane->currentContentId();
        QVERIFY(fullResultsRoute.startsWith(QStringLiteral("search/")));
        auto *fullResultsPage = startupPane->contentWidget(fullResultsRoute);
        QVERIFY(fullResultsPage);
        QVERIFY(!fullResultsPage->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput")));
        QVERIFY(search->findChildren<QPushButton *>().isEmpty());
        const auto *fullResults = fullResultsPage->findChild<QListWidget *>();
        QVERIFY(fullResults);
        QCOMPARE(fullResults->count(), 1);
        QVERIFY(fullResults->item(0)->data(Qt::UserRole).toString().isEmpty());
        QVERIFY(startupPane->removeContent(fullResultsRoute));

        const auto previousRoute = workspace->activePane()->currentContentId();
        QTest::keyClick(&window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_VERIFY(window.findChild<darkeye::SettingsDialog *>());
        auto *settings = window.findChild<darkeye::SettingsDialog *>();
        QVERIFY(settings->isVisible());
        QCOMPARE(workspace->activePane()->currentContentId(), previousRoute);
        QVERIFY(!workspace->findPaneByContentId(QStringLiteral("setting")));
        QVERIFY(!search->isVisible());
        settings->close();
        setActiveTestWindow(window);

        openSearch(Qt::Key_P);
        QTRY_VERIFY(search->isVisible());
        QInputMethodEvent preedit(QStringLiteral("zuopin"), {});
        QCoreApplication::sendEvent(window.windowHandle()->focusObject(), &preedit);
        QVERIFY(search->isVisible() && input->hasFocus());
        QVERIFY(input->text().isEmpty());
        QInputMethodEvent commit;
        commit.setCommitString(QStringLiteral("作品"));
        QCoreApplication::sendEvent(window.windowHandle()->focusObject(), &commit);
        QCOMPARE(input->text(), QStringLiteral("作品"));
        QTest::keyClick(input, Qt::Key_Return);
        auto *worksPane = workspace->findPaneByContentId(QStringLiteral("mutiwork"));
        QVERIFY(worksPane);
        QCOMPARE(worksPane->contentTitle(QStringLiteral("mutiwork")), QStringLiteral("平铺浏览"));
        window.findChild<darkeye::WorkFilter *>()->findChild<darkeye::WorkTagSelector *>()->clearSelection();
        QVERIFY(!emptyHint->isVisible());
        QVERIFY(!search->isVisible());
        openSearch(Qt::Key_P);
        QTRY_VERIFY(search->isVisible());
        input->setText(QStringLiteral("作品库"));
        QCOMPARE(results->item(0)->text(), QStringLiteral("页面 · 平铺浏览"));
        input->setText(QStringLiteral("DVD 书架"));
        QCOMPARE(results->item(0)->text(), QStringLiteral("页面 · DVD 浏览"));
        input->setText(QStringLiteral("商店"));
        QCOMPARE(results->item(0)->text(), QStringLiteral("页面 · 作品展厅"));
        QCOMPARE(results->item(0)->data(Qt::UserRole).toString(), QStringLiteral("home"));
        input->setText(QStringLiteral("软删除"));
        QCOMPARE(results->item(0)->text(), QStringLiteral("页面 · 批量移入回收站"));
        QCOMPARE(results->item(0)->data(Qt::UserRole).toString(), QStringLiteral("manage_deleted"));
        input->setText(QStringLiteral("女优"));
        QTRY_VERIFY(results->isVisible() && results->count() > 0
                    && results->item(0)->data(Qt::UserRole).toString() == QStringLiteral("actress"));
        QTest::mouseClick(results->viewport(), Qt::LeftButton, Qt::NoModifier,
                          results->visualItemRect(results->item(0)).center());
        QVERIFY(workspace->findPaneByContentId(QStringLiteral("actress")));
        QVERIFY(!search->isVisible());
        openSearch();
        QTRY_VERIFY(search->isVisible());
        input->setText(QStringLiteral("测试人物甲"));
        QTest::keyClick(input, Qt::Key_Return);
        auto *pane = workspace->findPaneByContentId(firstRoute);
        QVERIFY(pane);
        auto *firstPage = qobject_cast<darkeye::PersonDetailPage *>(pane->contentWidget(firstRoute));
        QVERIFY(firstPage);
        search->openRequested(secondRoute);
        auto *secondPage = qobject_cast<darkeye::PersonDetailPage *>(pane->contentWidget(secondRoute));
        QVERIFY(secondPage && firstPage != secondPage);
        QCOMPARE(firstPage->currentPersonId(), *first);
        QCOMPARE(secondPage->currentPersonId(), *second);
        const int count = pane->contentCount();
        search->openRequested(firstRoute);
        QCOMPARE(pane->contentCount(), count + 1);
        QVERIFY(pane->currentContentId().startsWith(firstRoute + u'/'));
        QVERIFY(pane->removeContent(pane->currentContentId()));
        auto *filter = window.findChild<darkeye::WorkFilter *>();
        QVERIFY(filter);
        auto *serial = findWorkControl<QLineEdit>(filter, QStringLiteral("WorkSerialFilter"));
        auto *scope = findWorkControl<QComboBox>(filter, QStringLiteral("WorkScopeSelector"));
        auto *sort = findWorkControl<QComboBox>(filter, QStringLiteral("WorkSortSelector"));
        QVERIFY(serial && scope && sort);
        serial->setText(otherWork.serialNumber);
        scope->setCurrentIndex(scope->findData(static_cast<int>(darkeye::WorkFilter::Scope::Favorites)));
        sort->setCurrentIndex(sort->findData(static_cast<int>(darkeye::WorkSortOrder::SerialAscending)));
        openSearch();
        QTRY_VERIFY(search->isVisible());
        QTest::keyClicks(input, QStringLiteral("search-001"));
        QCOMPARE(input->text(), QStringLiteral("search-001"));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(serial->text().isEmpty());
        QCOMPARE(scope->currentData().toInt(), static_cast<int>(darkeye::WorkFilter::Scope::Public));
        QCOMPARE(sort->currentData().toInt(), static_cast<int>(darkeye::WorkSortOrder::Random));
        QVERIFY(!workspace->findPaneByContentId(workRoute));
        QCOMPARE(workspace->findPaneByContentId(shelfRoute), pane);
        auto *shelfPage = qobject_cast<darkeye::ShelfPage *>(pane->contentWidget(shelfRoute));
        QVERIFY(shelfPage);
        auto *shelfView = shelfPage->findChild<darkeye::DvdShelfView *>();
        QVERIFY(shelfView);
        QTRY_COMPARE(shelfView->expandedWorkCode(), work.serialNumber);
        QVERIFY(workspace->moveContent(pane->paneId(), shelfRoute, pane->paneId(), darkeye::myads::DropZone::Right));
        QCOMPARE(workspace->panes().size(), 2);
        auto *workPane = workspace->findPaneByContentId(shelfRoute);
        QVERIFY(workPane && workPane != pane);
        workspace->setActivePane(pane);
        QVERIFY(pane->setCurrentContentId(firstRoute));
        QCOMPARE(workspace->activePane(), pane);
        serial->setText(otherWork.serialNumber);
        sort->setCurrentIndex(sort->findData(static_cast<int>(darkeye::WorkSortOrder::SerialDescending)));
        openSearch();
        QTRY_VERIFY(search->isVisible());
        input->setText(otherWork.serialNumber);
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(workspace->activePane(), workPane);
        QCOMPARE(workPane->contentWidget(shelfRoute), shelfPage);
        QCOMPARE(serial->text(), otherWork.serialNumber);
        QCOMPARE(sort->currentData().toInt(), static_cast<int>(darkeye::WorkSortOrder::SerialDescending));
        QCOMPARE(shelfPage->filteredWorkIds(), QSet<qint64>{*otherWorkId});
        QTRY_COMPARE(shelfView->expandedWorkCode(), otherWork.serialNumber);

        const QList<QPair<QString, qint64>> shelfSearches{
            {QStringLiteral("片商 · 测试片商"), *workId},
            {QStringLiteral("厂牌 · 测试厂牌"), *otherWorkId},
            {QStringLiteral("系列 · 测试系列"), *workId},
            {QStringLiteral("男演员 · 测试男优"), *workId},
            {QStringLiteral("导演 · 测试导演/甲"), *otherWorkId},
        };
        for (const auto &[resultText, expectedWorkId] : shelfSearches) {
            workspace->setActivePane(pane);
            QVERIFY(pane->setCurrentContentId(firstRoute));
            openSearch();
            QTRY_VERIFY(search->isVisible());
            input->setText(resultText.section(QStringLiteral(" · "), 1));
            QTRY_COMPARE(results->findItems(resultText, Qt::MatchExactly).size(), 1);
            results->setCurrentItem(results->findItems(resultText, Qt::MatchExactly).first());
            const auto filterRoute = results->currentItem()->data(Qt::UserRole).toString();
            QTest::keyClick(input, Qt::Key_Return);
            QCOMPARE(workspace->activePane(), workPane);
            QCOMPARE(workPane->currentContentId(), shelfRoute);
            QCOMPARE(workPane->contentWidget(shelfRoute), shelfPage);
            QVERIFY(!workspace->findPaneByContentId(filterRoute));
            QCOMPARE(shelfPage->filteredWorkIds(), QSet<qint64>{expectedWorkId});
        }
        auto *clearFilter = findWorkControl<QPushButton>(filter, QStringLiteral("WorkClearButton"));
        QVERIFY(clearFilter);
        clearFilter->click();
        // Reopen before deleteLater is processed: the old object must never be reused.
        QPointer<QWidget> oldPage = shelfPage;
        QVERIFY(workPane->removeContent(shelfRoute));
        search->openRequested(workRoute);
        auto *source = workspace->findPaneByContentId(shelfRoute);
        QVERIFY(source);
        QVERIFY(source->contentWidget(shelfRoute) != oldPage.data());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(oldPage.isNull());
        // Recreate a split and persist its order, contents and active tab.
        QVERIFY(workspace->moveContent(source->paneId(), shelfRoute, source->paneId(), darkeye::myads::DropZone::Right));
        const auto editorRoute = QStringLiteral("modify_actress/") + QString::number(*first);
        search->openRequested(editorRoute);
        auto *editorPane = workspace->findPaneByContentId(editorRoute);
        auto *editor = editorPane->contentWidget(editorRoute);
        QLineEdit *birthday = nullptr;
        for (auto *edit : editor->findChildren<QLineEdit *>())
            if (edit->property("testId").toString() == QStringLiteral("PersonBirthdayInput")) birthday = edit;
        QVERIFY(birthday);
        birthday->setText(QStringLiteral("1990-01-01"));
        auto answer = [](QMessageBox::StandardButton choice) {
            QTimer::singleShot(0, [choice] {
                auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (dialog) dialog->button(choice)->click();
            });
        };
        answer(QMessageBox::Cancel);
        QVERIFY(!window.close());
        QCOMPARE(workspace->findPaneByContentId(editorRoute), editorPane);
        answer(QMessageBox::Cancel);
        search->openRequested(QStringLiteral("restore_workspace_preset"));
        QCOMPARE(workspace->findPaneByContentId(editorRoute), editorPane);
        answer(QMessageBox::Cancel);
        QVERIFY(!editorPane->removeContent(editorRoute));
        QVERIFY(workspace->findPaneByContentId(editorRoute));
        answer(QMessageBox::Save);
        QVERIFY(editorPane->removeContent(editorRoute));
        QCOMPARE(people.findDetails(darkeye::PersonKind::Actress, *first)->birthday, QStringLiteral("1990-01-01"));
        search->openRequested(workRoute);
        const auto preview = qEnvironmentVariable("DARKEYE_WORKSPACE_PREVIEW");
        if (!preview.isEmpty()) { QTest::qWait(100); QVERIFY(window.grab().save(preview)); }
        search->openRequested(QStringLiteral("work_filters"));
        QVERIFY(workspace->findPaneByContentId(QStringLiteral("work_filters")));
        search->openRequested(workRoute);
        // Simulate a saved layout containing a pane dedicated to the old person graph.
        auto *legacyPane = workspace->split(workspace->activePane(), darkeye::myads::Placement::Right);
        QVERIFY(legacyPane);
        const auto legacyRoute = QStringLiteral("person_graph/%1").arg(*first);
        QVERIFY(workspace->fillPane(legacyPane, {.contentId = legacyRoute, .widget = new QWidget(&window)}));
        QVERIFY(workspace->fillPane(legacyPane, {.contentId = legacyActorRoute, .widget = new QWidget(&window)}));
        QVERIFY(workspace->fillPane(legacyPane, {
            .contentId = QStringLiteral("manage_batch"), .widget = new QWidget(&window),
        }));
        QVERIFY(workspace->fillPane(legacyPane, {
            .contentId = QStringLiteral("setting"), .widget = new QWidget(&window),
        }));
        workspace->setActivePane(legacyPane);
        legacyPane->setCurrentContentId(QStringLiteral("setting"));
        QCOMPARE(workspace->panes().size(), 3);
        QVERIFY(window.close());
    }
    {
        darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
        darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
        auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
        QCOMPARE(workspace->panes().size(), 2);
        QVERIFY(workspace->findPaneByContentId(firstRoute));
        QVERIFY(workspace->findPaneByContentId(secondRoute));
        QVERIFY(workspace->findPaneByContentId(shelfRoute));
        QVERIFY(workspace->findPaneByContentId(QStringLiteral("work_filters")));
        QVERIFY(!workspace->findPaneByContentId(workRoute));
        QVERIFY(!workspace->findPaneByContentId(legacyActorRoute));
        QVERIFY(!workspace->findPaneByContentId(QStringLiteral("manage_batch")));
        QVERIFY(!workspace->findPaneByContentId(QStringLiteral("setting")));
        QVERIFY(!window.findChild<darkeye::SettingsDialog *>());
        QCOMPARE(qobject_cast<darkeye::PersonDetailPage *>(workspace->findPaneByContentId(firstRoute)->contentWidget(firstRoute))->currentPersonId(), *first);
        window.show();
        setActiveTestWindow(window);
        QTRY_VERIFY(window.isActiveWindow());
        QTest::keyClick(window.windowHandle(), Qt::Key_O, Qt::ControlModifier);
        auto *search = window.findChild<darkeye::WorkspaceSearch *>();
        QTRY_VERIFY(search->isVisible());
        auto *recent = search->findChild<QListWidget *>();
        QVERIFY(recent->count() > 1);
        QCOMPARE(recent->item(0)->data(Qt::UserRole).toString(), workRoute);
        QCOMPARE(recent->item(0)->text(), QStringLiteral("SEARCH-001"));
        QTest::keyClick(search->findChild<QLineEdit *>(), Qt::Key_Escape);

        // Closing the last tab returns to the empty workspace.
        for (auto *pane : workspace->panes()) {
            for (const auto &id : pane->contentIds()) pane->removeContent(id);
        }
        QCoreApplication::processEvents();
        QCOMPARE(workspace->panes().size(), 1);
        QCOMPARE(workspace->rootPane()->contentCount(), 0);
        QVERIFY(workspace->rootPane()->currentContentId().isEmpty());
        QVERIFY(window.findChild<QLabel *>(QStringLiteral("workspaceEmptyHint"))->isVisible());
        QTest::keyClick(window.windowHandle(), Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(search->isVisible());
        auto *input = search->findChild<QLineEdit *>();
        input->setText(QStringLiteral("通知"));
        QTest::keyClick(input, Qt::Key_Return);
        auto *mainPane = workspace->rootPane();
        QCOMPARE(mainPane->currentContentId(), QStringLiteral("inbox"));
        QCOMPARE(mainPane->contentTitle(QStringLiteral("inbox")), QStringLiteral("采集任务"));
    }
}

void MainWindowSmokeTest::actressListScrollsOverAvatar()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error));
    darkeye::PersonRepository people(connection.database());
    for (int i = 0; i < 75; ++i) {
        QVERIFY(people.create(darkeye::PersonKind::Actress,
                              QStringLiteral("Test %1").arg(i), {}, &error).has_value());
    }

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::PersonPage page(darkeye::PersonKind::Actress, connection.database(), {}, themes, {});
    page.resize(640, 360);
    page.initialize();
    auto *scroll = page.findChild<QScrollArea *>(QStringLiteral("DesignLazyScrollArea"));
    QVERIFY(scroll);
    // Keep the name completer from taking wheel events when the standalone page opens.
    scroll->setFocus();
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page));
    auto *bar = scroll->verticalScrollBar();
    QTRY_VERIFY(bar->maximum() > 0);

    auto *avatar = page.findChild<darkeye::OctImage *>(QStringLiteral("PersonCardAvatar"));
    QVERIFY(avatar && avatar->isVisible());
    const auto position = avatar->mapTo(&page, avatar->rect().center());
    QCOMPARE(page.childAt(position), avatar);
    QTest::wheelEvent(page.windowHandle(), position, QPoint(0, -40));
    const int afterDown = bar->value();
    QVERIFY(afterDown > 0);
    QCOMPARE(page.childAt(position), avatar);
    QTest::wheelEvent(page.windowHandle(), position, QPoint(0, 40));
    QVERIFY(bar->value() < afterDown);

    const auto avatars = scroll->widget()->findChildren<darkeye::OctImage *>();
    QVERIFY(!avatars.empty());
    QVERIFY(avatars.size() < 75);
    auto *lastAvatar = avatars.back();
    const auto center = lastAvatar->mapTo(scroll->widget(), lastAvatar->rect().center());
    QVERIFY(center.y() > scroll->viewport()->height());
    const int scrollPosition = bar->value();
    const auto snapshot = page.grabLoadedCards();
    QVERIFY(!snapshot.isNull());
    QCOMPARE(snapshot.width(), qRound(scroll->widget()->width() * snapshot.devicePixelRatio()));
    QVERIFY(snapshot.deviceIndependentSize().height() > center.y());
    // The snapshot includes the off-screen lower rows that the scrolled
    // widget viewport clips; verify the row's avatar state directly.
    QVERIFY(lastAvatar->isVisible());
    QVERIFY(!lastAvatar->source().isEmpty());
    QVERIFY(QFileInfo::exists(lastAvatar->source()));
    QCOMPARE(bar->value(), scrollPosition);
    QCOMPARE(scroll->widget()->findChildren<darkeye::OctImage *>().size(), avatars.size());
}

void MainWindowSmokeTest::manualActressCaptureReturnsToSourceEditor()
{
    QTemporaryDir directory;
    const darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::PersonRepository people(database.database());
    const auto first = people.create(darkeye::PersonKind::Actress, QStringLiteral("甲"), QStringLiteral("First"), &error);
    const auto second = people.create(darkeye::PersonKind::Actress, QStringLiteral("乙"), QStringLiteral("Second"), &error);
    QVERIFY2(first && second, qPrintable(error));

    QList<QJsonObject> requests;
    QHttpServer bridge;
    auto *listener = new QTcpServer(&bridge);
    QVERIFY(listener->listen(QHostAddress::LocalHost));
    QVERIFY(bridge.bind(listener));
    QVERIFY(bridge.route(QStringLiteral("/bridge/api/v1/navigate"), QHttpServerRequest::Method::Post,
                         [&requests](const QHttpServerRequest &request) {
        requests.append(QJsonDocument::fromJson(request.body()).object());
        return QJsonObject{{QStringLiteral("count"), 1}};
    }));
    auto crawler = darkeye::settings::crawler(paths.settingsFile());
    crawler.workApiBaseUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/bridge/api/v1/work").arg(listener->serverPort()));
    darkeye::settings::saveCrawler(crawler, paths.settingsFile());

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    darkeye::LocalApiServer api({});
    window.setLocalApiServer(api);
    window.show();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *pane = workspace->rootPane();
    const auto firstRoute = QStringLiteral("modify_actress/%1").arg(*first);
    const auto secondRoute = QStringLiteral("modify_actress/%1").arg(*second);
    const auto launch = [&](const QString &route) {
        search->openRequested(route);
        auto *editor = pane->contentWidget(route);
        QVERIFY(editor);
        for (auto *button : editor->findChildren<QPushButton *>()) {
            if (button->property("testId").toString() == QStringLiteral("ActressManualMinnanoButton")) {
                button->click();
                return;
            }
        }
        QFAIL("Missing manual capture button");
    };
    launch(firstRoute);
    QTRY_COMPARE(requests.size(), 1);
    launch(secondRoute);
    QTRY_COMPARE(requests.size(), 2);
    const auto firstContext = requests.at(0).value(QStringLiteral("context")).toObject();
    const auto secondContext = requests.at(1).value(QStringLiteral("context")).toObject();
    QCOMPARE(firstContext.value(QStringLiteral("actress_id")).toString(), QString::number(*first));
    QCOMPARE(secondContext.value(QStringLiteral("actress_id")).toString(), QString::number(*second));
    QVERIFY(requests.at(0).value(QStringLiteral("url")).toString().contains(QStringLiteral("search_word=First")));
    const auto heightInput = [pane](const QString &route) -> QSpinBox * {
        for (auto *input : pane->contentWidget(route)->findChildren<QSpinBox *>())
            if (input->property("testId").toString() == QStringLiteral("PersonHeightInput"))
                return input;
        return nullptr;
    };
    auto *firstHeight = heightInput(firstRoute);
    auto *secondHeight = heightInput(secondRoute);
    QVERIFY(firstHeight && secondHeight);
    const auto capture = [&](const QJsonObject &context, int height) {
        emit api.minnanoActressCaptureReceived({
            {QStringLiteral("context"), context},
            {QStringLiteral("data"), QJsonObject{{QStringLiteral("身高"), height}}},
        });
    };
    capture(firstContext, 161);
    QCOMPARE(pane->currentContentId(), firstRoute);
    QCOMPARE(firstHeight->value(), 161);
    QVERIFY(secondHeight->value() != 161);
    capture(secondContext, 172);
    QCOMPARE(pane->currentContentId(), secondRoute);
    QCOMPARE(secondHeight->value(), 172);
    QCOMPARE(firstHeight->value(), 161);
    capture({}, 180);
    QCOMPARE(secondHeight->value(), 172);
    const auto saved = people.findDetails(darkeye::PersonKind::Actress, *first);
    QVERIFY(saved && !saved->height.has_value());
}

void MainWindowSmokeTest::actressDetailOpenModes()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    QVERIFY(saveEmptyWorkspace(paths));
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::PersonRepository people(database.database());
    const auto first = people.create(darkeye::PersonKind::Actress, QStringLiteral("甲"), QStringLiteral("First"), &error);
    const auto second = people.create(darkeye::PersonKind::Actress, QStringLiteral("乙"), QStringLiteral("Second"), &error);
    QVERIFY2(first && second, qPrintable(error));
    const auto firstRoute = QStringLiteral("actress_detail/%1").arg(*first);
    const auto secondRoute = QStringLiteral("actress_detail/%1").arg(*second);
    const auto switchRoute = QStringLiteral("actress_detail/switch");
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    // Stop following the chain when a replacement database contains a real source ID.
    const auto oldRoute = QStringLiteral("actress_detail/999999");
    QSettings redirects(paths.settingsFile(), QSettings::IniFormat);
    const auto prefix = QStringLiteral("workspace/entityRedirects/");
    redirects.setValue(prefix + oldRoute, 999998);
    redirects.setValue(prefix + QStringLiteral("actress_detail/999998"), *first);
    redirects.setValue(prefix + firstRoute, *second);
    QString duplicateRoute;
    {
        darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
        darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
        auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
        auto *search = window.findChild<darkeye::WorkspaceSearch *>();
        search->openRequested(oldRoute);
        auto *root = workspace->rootPane();
        auto *independent = qobject_cast<darkeye::PersonDetailPage *>(root->contentWidget(firstRoute));
        QVERIFY(independent);
        QCOMPARE(root->contentTitle(firstRoute), QStringLiteral("甲"));
        window.show();
        window.raise();
        setActiveTestWindow(window);
        QTRY_VERIFY(window.isActiveWindow());
        auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
        auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
        QVERIFY(input && results);
        QTest::keyClick(window.windowHandle(), Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(search->isVisible());
        input->setText(QStringLiteral("女演员详情"));
        QVERIFY(results->currentItem());
        QCOMPARE(results->currentItem()->text(), QStringLiteral("页面 · 女演员详情（跟随切换）"));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(!search->isVisible());
        auto *detail = qobject_cast<darkeye::PersonDetailPage *>(root->contentWidget(switchRoute));
        QVERIFY(detail && detail != independent);
        QCOMPARE(detail->currentPersonId(), 0);
        QCOMPARE(root->contentTitle(switchRoute), QStringLiteral("女演员详情（跟随切换）"));
        search->openRequested(firstRoute);
        QCOMPARE(detail->currentPersonId(), *first);
        QVERIFY(workspace->moveContent(root->paneId(), switchRoute, root->paneId(), darkeye::myads::DropZone::Right));
        auto *switchPane = workspace->findPaneByContentId(switchRoute);
        QVERIFY(switchPane && switchPane != root);
        workspace->setActivePane(root);
        QTest::keyClick(window.windowHandle(), Qt::Key_O, Qt::ControlModifier);
        QTRY_VERIFY(search->isVisible());
        input->setText(QStringLiteral("乙"));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(!search->isVisible());
        QCOMPARE(workspace->activePane(), switchPane);
        QCOMPARE(switchPane->contentWidget(switchRoute), detail);
        QCOMPARE(detail->currentPersonId(), *second);
        QCOMPARE(independent->currentPersonId(), *first);
        QCOMPARE(switchPane->contentTitle(switchRoute), QStringLiteral("女演员详情（跟随切换）"));
        QVERIFY(!workspace->findPaneByContentId(secondRoute));

        workspace->setActivePane(root);
        QTest::keyClick(window.windowHandle(), Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(search->isVisible());
        input->setText(QStringLiteral("女演员详情"));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(!search->isVisible());
        QCOMPARE(workspace->activePane(), switchPane);
        QCOMPARE(switchPane->contentWidget(switchRoute), detail);
        QCOMPARE(detail->currentPersonId(), *second);

        QTest::keyClick(window.windowHandle(), Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(search->isVisible());
        input->setText(QStringLiteral("独立页"));
        QVERIFY(results->currentItem());
        QCOMPARE(results->currentItem()->text(), QStringLiteral("页面 · 女演员详情（独立页）"));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(search->isVisible());
        QVERIFY(input->hasFocus());
        QVERIFY(input->text().isEmpty());
        input->setText(QStringLiteral("甲"));
        QTRY_COMPARE(results->count(), 1);
        QCOMPARE(results->currentItem()->data(Qt::UserRole).toString(), firstRoute);
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(!search->isVisible());
        QCOMPARE(workspace->activePane(), switchPane);
        duplicateRoute = switchPane->currentContentId();
        QVERIFY(duplicateRoute.startsWith(firstRoute + u'/'));
        auto *duplicate = qobject_cast<darkeye::PersonDetailPage *>(switchPane->contentWidget(duplicateRoute));
        QVERIFY(duplicate && duplicate != independent);
        QCOMPARE(switchPane->contentTitle(duplicateRoute), QStringLiteral("甲"));
        QCOMPARE(duplicate->currentPersonId(), *first);
        QCOMPARE(detail->currentPersonId(), *second);
        QVERIFY(switchPane->setCurrentContentId(switchRoute));
        QVERIFY(window.close());
    }
    {
        darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
        darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
        auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
        auto *switchPane = workspace->findPaneByContentId(switchRoute);
        QVERIFY(switchPane);
        QCOMPARE(workspace->activePane(), switchPane);
        QCOMPARE(switchPane->currentContentId(), switchRoute);
        auto *detail = qobject_cast<darkeye::PersonDetailPage *>(switchPane->contentWidget(switchRoute));
        QVERIFY(detail);
        QCOMPARE(detail->currentPersonId(), *second);
        QVERIFY(workspace->findPaneByContentId(firstRoute));
        QVERIFY(workspace->findPaneByContentId(duplicateRoute));
        QVERIFY(switchPane->removeContent(switchRoute));
        auto *search = window.findChild<darkeye::WorkspaceSearch *>();
        window.show();
        window.raise();
        setActiveTestWindow(window);
        QTRY_VERIFY(window.isActiveWindow());
        QTest::keyClick(window.windowHandle(), Qt::Key_O, Qt::ControlModifier);
        QTRY_VERIFY(search->isVisible());
        auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
        QVERIFY(input);
        input->setText(QStringLiteral("乙"));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(!search->isVisible());
        QVERIFY(workspace->findPaneByContentId(secondRoute));
        QVERIFY(!workspace->findPaneByContentId(switchRoute));
    }
}

void MainWindowSmokeTest::openingPagesLeavesFocusUnset()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    QVERIFY(darkeye::PersonRepository(database.database()).create(darkeye::PersonKind::Actress,
        QStringLiteral("焦点测试"), QStringLiteral("Focus Test"), &error));
    darkeye::Work work;
    work.serialNumber = QStringLiteral("FOCUS-001");
    const auto workId = darkeye::WorkRepository(database.database()).insertComplete(work, {}, {}, {}, &error);
    QVERIFY2(workId, qPrintable(error));
    const auto editorRoute = QStringLiteral("work_edit/%1").arg(*workId);
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);
    search->openRequested(QStringLiteral("actress"));
    window.resize(1100, 700);
    window.show();
    window.raise();
    setActiveTestWindow(window);
    QTRY_COMPARE(QApplication::activeWindow(), &window);
    QTRY_VERIFY(QApplication::focusWidget() == nullptr);
    auto *actressPane = workspace->findPaneByContentId(QStringLiteral("actress"));
    auto *actress = actressPane->contentWidget(QStringLiteral("actress"));
    auto *filter = actress->findChild<QLineEdit *>();
    QVERIFY(filter);
    QCOMPARE(QApplication::focusWidget(), nullptr);
    filter->setFocus();
    QTRY_VERIFY(filter->hasFocus());
    search->openRequested(QStringLiteral("home"));
    auto *pane = workspace->activePane();
    QCOMPARE(QApplication::focusWidget(), nullptr);
    search->openRequested(QStringLiteral("actress"));
    filter->setFocus();
    QTRY_VERIFY(filter->hasFocus());
    search->openRequested(QStringLiteral("mutiwork"));
    QCOMPARE(QApplication::focusWidget(), nullptr);
    // Selecting a tab must not restore an old filter as its keyboard target.
    pane = workspace->findPaneByContentId(QStringLiteral("actress"));
    pane->setCurrentContentId(QStringLiteral("actress"));
    QCOMPARE(QApplication::focusWidget(), nullptr);
    auto *tabs = pane->findChild<QTabBar *>(QStringLiteral("MyAdsTabBar"));
    QVERIFY(tabs);
    for (int index = 0; index < tabs->count(); ++index)
        if (tabs->tabData(index).toString() == QStringLiteral("mutiwork"))
            QTest::mouseClick(tabs, Qt::LeftButton, Qt::NoModifier, tabs->tabRect(index).center());
    QCOMPARE(pane->currentContentId(), QStringLiteral("mutiwork"));
    QCOMPARE(QApplication::focusWidget(), nullptr);
    QTest::keyClick(window.windowHandle(), Qt::Key_Tab);
    QTRY_VERIFY(QApplication::focusWidget() != nullptr);
    // An explicit click into a filter continues to work.
    pane->setCurrentContentId(QStringLiteral("actress"));
    QTest::mouseClick(filter, Qt::LeftButton);
    QTRY_VERIFY(filter->hasFocus());
    // A visible filter in another split must not capture newly opened pages.
    QVERIFY(workspace->moveContent(pane->paneId(), QStringLiteral("actress"), pane->paneId(), darkeye::myads::DropZone::Right));
    filter->setFocus();
    QTRY_VERIFY(filter->hasFocus());
    search->openRequested(QStringLiteral("mutiwork"));
    QCOMPARE(QApplication::focusWidget(), nullptr);
    auto *destination = workspace->activePane();
    search->openRequested(QStringLiteral("library_overview"));
    QCOMPARE(workspace->activePane(), destination);
    QTest::qWait(50);
    QCOMPARE(QApplication::focusWidget(), nullptr);
    search->openRequested(editorRoute);
    QVERIFY(workspace->moveContent(destination->paneId(), editorRoute,
                                   destination->paneId(), darkeye::myads::DropZone::Bottom));
    auto *editorPane = workspace->findPaneByContentId(editorRoute);
    QVERIFY(editorPane && editorPane != destination);
    auto *editor = qobject_cast<darkeye::AddWorkTabPage3 *>(editorPane->contentWidget(editorRoute));
    QVERIFY(editor);
    QTRY_VERIFY(editor->isInitialized());
    auto *serial = findWorkControl<QLineEdit>(editor, QStringLiteral("WorkSerialInput"));
    QVERIFY(serial);

    QVERIFY(editor->isVisible());
    QVERIFY(!findWorkControl<QLineEdit>(editor, QStringLiteral("WorkImageUrlInput")));
    QVERIFY(!findWorkControl<QLineEdit>(editor, QStringLiteral("WorkVideoUrlInput")));

    destination->setCurrentContentId(QStringLiteral("mutiwork"));
    QCOMPARE(QApplication::focusWidget(), nullptr);
    QCOMPARE(workspace->activePane(), destination);
    serial->setFocus();
    QTRY_VERIFY(serial->hasFocus());
    QCOMPARE(workspace->activePane(), editorPane);

    QTest::keyClick(serial, Qt::Key_P, Qt::ControlModifier);
    auto *input = search->findChild<QLineEdit *>();
    QTRY_VERIFY(input->hasFocus());
    input->setText(QStringLiteral("统计"));
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(workspace->findPaneByContentId(QStringLiteral("chart")), editorPane);
    QCOMPARE(workspace->activePane(), editorPane);
    QTRY_VERIFY(QApplication::focusWidget() == nullptr);
    QVERIFY(!search->isVisible());
}

void MainWindowSmokeTest::managementWorkFormScrollsInShortWindow()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::Work work;
    work.serialNumber = QStringLiteral("SCROLL-001");
    work.fanzaVideoId = QStringLiteral("video00001");
    work.fanzaDvdId = QStringLiteral("00001");
    work.dugaId = QStringLiteral("duga-0001");
    work.mgsId = QStringLiteral("001mgs00001");
    darkeye::WorkRepository repository(database.database());
    const auto workId = repository.insertComplete(work, {}, {}, {}, &error);
    QVERIFY2(workId, qPrintable(error));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    window.resize(1100, 300);
    window.show();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);

    const auto editorRoute = QStringLiteral("work_edit/%1").arg(*workId);
    search->openRequested(editorRoute);
    auto *editorPane = workspace->findPaneByContentId(editorRoute);
    QVERIFY(editorPane);
    auto *editor = qobject_cast<darkeye::AddWorkTabPage3 *>(editorPane->contentWidget(editorRoute));
    QVERIFY(editor);
    QTRY_VERIFY(editor->isInitialized());
    auto *editorWorkspace = editor->findChild<darkeye::myads::WorkspaceWidget *>();
    QVERIFY(editorWorkspace);
    const auto formId = QStringLiteral("addwork_basic");
    auto *formPane = editorWorkspace->findPaneByContentId(formId);
    QVERIFY(formPane);
    auto *formScroll = formPane->contentWidget(formId)->findChild<QScrollArea *>();
    QVERIFY(formScroll);
    QTRY_VERIFY(formScroll->verticalScrollBar()->maximum() > 0);
    QVERIFY(formScroll->viewport()->height() <= 300);
    formScroll->verticalScrollBar()->setValue(formScroll->verticalScrollBar()->maximum());
    QVERIFY(formScroll->widget()->y() < 0);

    auto *saveButton = editor->findChild<QPushButton *>(QStringLiteral("WorkSaveButton"));
    QVERIFY(saveButton);
    QTRY_COMPARE(editor->currentSerialNumber(), work.serialNumber);
    const QString hiddenId = QStringLiteral("addwork_hidden_info");
    QCOMPARE(editorWorkspace->findPaneByContentId(hiddenId), formPane);
    auto *hiddenTab = formPane->contentWidget(hiddenId);
    QVERIFY(hiddenTab);
    QVERIFY(!findWorkControl<QLineEdit>(formScroll, QStringLiteral("WorkFanzaVideoIdInput")));
    QVERIFY(formPane->setCurrentContentId(hiddenId));
    auto *fanzaVideoId = findWorkControl<QLineEdit>(hiddenTab, QStringLiteral("WorkFanzaVideoIdInput"));
    auto *fanzaDvdId = findWorkControl<QLineEdit>(hiddenTab, QStringLiteral("WorkFanzaDvdIdInput"));
    auto *dugaId = findWorkControl<QLineEdit>(hiddenTab, QStringLiteral("WorkDugaIdInput"));
    auto *mgsId = findWorkControl<QLineEdit>(hiddenTab, QStringLiteral("WorkMgsIdInput"));
    QVERIFY(fanzaVideoId && fanzaDvdId && dugaId && mgsId);
    QCOMPARE(fanzaVideoId->text(), work.fanzaVideoId);
    QCOMPARE(fanzaDvdId->text(), work.fanzaDvdId);
    QCOMPARE(dugaId->text(), work.dugaId);
    QCOMPARE(mgsId->text(), work.mgsId);
    QVERIFY(!saveButton->isEnabled());
    fanzaVideoId->setText(QStringLiteral("video00002"));
    fanzaDvdId->setText(QStringLiteral("00002"));
    dugaId->setText(QStringLiteral("duga-0002"));
    mgsId->clear();
    QVERIFY(formPane->setCurrentContentId(formId));
    QVERIFY(saveButton->isEnabled());
    saveButton->click();
    QTRY_VERIFY(!saveButton->isEnabled());
    const auto workWithUpdatedIds = repository.findById(*workId);
    QVERIFY(workWithUpdatedIds);
    QCOMPARE(workWithUpdatedIds->fanzaVideoId, QStringLiteral("video00002"));
    QCOMPARE(workWithUpdatedIds->fanzaDvdId, QStringLiteral("00002"));
    QCOMPARE(workWithUpdatedIds->dugaId, QStringLiteral("duga-0002"));
    QVERIFY(workWithUpdatedIds->mgsId.isNull());
}

void MainWindowSmokeTest::editsCoverSourcesAndDownloadsOriginalCover()
{
    QTemporaryDir directory;
    darkeye::SqliteConnection database;
    QString error;
    QVERIFY(database.open(directory.filePath(QStringLiteral("public.db")), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    darkeye::WorkRepository repository(database.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("SOURCE-001");
    const QString previousUrl = QStringLiteral(
        "https://awsimgsrc.dmm.co.jp/pics_dig/digital/video/sample00002/sample00002pl.jpg");
    const auto workId = repository.insertComplete(work, {}, {}, {}, &error, {previousUrl});
    QVERIFY2(workId, qPrintable(error));
    QImage alternate(12, 8, QImage::Format_RGB32);
    alternate.fill(Qt::green);
    QVERIFY(alternate.save(directory.filePath(QStringLiteral("alternate.png"))));
    QVERIFY(repository.updateCustomCover(*repository.findById(*workId), QStringLiteral("alternate.png"), &error));

    QImage original(24, 16, QImage::Format_RGB32);
    original.fill(Qt::blue);
    const auto imageResponse = [](const QImage &image) {
        QByteArray png;
        QBuffer buffer(&png);
        if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
            return QByteArray{};
        return QJsonDocument(QJsonObject{
            {QStringLiteral("success"), true},
            {QStringLiteral("image"), QString::fromLatin1(png.toBase64())}}).toJson(QJsonDocument::Compact);
    };
    QByteArray response = imageResponse(original);
    QVERIFY(!response.isEmpty());
    QByteArray request;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QString newUrl = QStringLiteral("https://example.invalid/new.jpg?size=24,16");
    const QByteArray dimensions = QJsonDocument(QJsonObject{
        {QStringLiteral("success"), true},
        {QStringLiteral("width"), original.width()},
        {QStringLiteral("height"), original.height()}}).toJson(QJsonDocument::Compact);
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, &server, [&, socket, pending = QByteArray{}]() mutable {
            pending += socket->readAll();
            if (!pending.contains(newUrl.toUtf8()) && !pending.contains(previousUrl.toUtf8()))
                return;
            request += pending;
            const QByteArray &body = pending.startsWith("POST /image-dimensions ") ? dimensions : response;
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });

    darkeye::ThemeService themes(*qApp);
    darkeye::CrawlerScheduler crawler(QUrl{});
    darkeye::AddWorkTabPage3 editor(database.database(), themes, crawler, directory.path(), directory.path(),
        QUrl(QStringLiteral("http://127.0.0.1:%1/image").arg(server.serverPort())));
    editor.show();
    QVERIFY(editor.loadWork(*workId));
    auto *sources = editor.findChild<QDialog *>(QStringLiteral("WorkCoverSourcesEditor"));
    auto *save = editor.findChild<QPushButton *>(QStringLiteral("WorkSaveButton"));
    auto *cover = editor.findChild<QWidget *>(QStringLiteral("WorkCoverDropWidget"));
    QVERIFY(sources && save && cover);
    QVERIFY(!sources->isVisible());
    auto *preview = cover->findChild<darkeye::AsyncImageLabel *>(QStringLiteral("ImageDropPreview"));
    auto *sourcesAction = cover->findChild<QAction *>(QStringLiteral("WorkCoverSourcesAction"));
    const QString originalCoverId = QStringLiteral("addwork_cover");
    auto *editorWorkspace = editor.findChild<darkeye::myads::WorkspaceWidget *>();
    QVERIFY(editorWorkspace);
    auto *coverPane = editorWorkspace->findPaneByContentId(originalCoverId);
    auto *alternateDrop = editor.findChild<darkeye::ImageDropWidget *>(
        QStringLiteral("WorkAlternateCoverDropWidget"));
    QVERIFY(alternateDrop);
    auto *alternatePreview = alternateDrop->findChild<darkeye::AsyncImageLabel *>(
        QStringLiteral("ImageDropPreview"));
    QVERIFY(preview && sourcesAction && coverPane && alternatePreview);
    QCOMPARE(alternatePreview->source(), directory.filePath(QStringLiteral("alternate.png")));
    QVERIFY(coverPane->setCurrentContentId(originalCoverId));
    QVERIFY(QTest::qWaitForWindowExposed(&editor));
    setActiveTestWindow(editor);
    QTimer::singleShot(0, cover, [cover, sourcesAction] {
        if (auto *menu = cover->findChild<QMenu *>()) {
            if (menu->actions().contains(sourcesAction)) {
                menu->setActiveAction(sourcesAction);
                QTest::keyClick(menu, Qt::Key_Return);
            }
            menu->close();
        }
    });
    const QPoint position = preview->rect().center();
    QContextMenuEvent context(QContextMenuEvent::Mouse, position, preview->mapToGlobal(position));
    QApplication::sendEvent(preview, &context);
    QTRY_VERIFY(sources->isVisible());
    auto *input = findWorkControl<QLineEdit>(sources, QStringLiteral("WorkCoverSourceUrlInput"));
    auto *add = sources->findChild<QPushButton *>(QStringLiteral("WorkCoverSourceAddButton"));
    auto *remove = sources->findChild<QPushButton *>(QStringLiteral("WorkCoverSourceRemoveButton"));
    QVERIFY(input && add && remove);
    remove->click();
    input->setText(newUrl);
    add->click();
    QTRY_COMPARE(sources->findChildren<QPushButton *>(QStringLiteral("WorkCoverSourceDownloadButton")).size(), 1);
    sources->close();
    QVERIFY(save->isEnabled());
    save->click();
    QCOMPARE(repository.findDetailsById(*workId)->coverSourceUrls, QStringList{newUrl});

    sourcesAction->trigger();
    QTRY_VERIFY(sources->isVisible());
    auto *download = sources->findChild<QPushButton *>(QStringLiteral("WorkCoverSourceDownloadButton"));
    QVERIFY(download);
    download->click();
    QTRY_VERIFY(save->isEnabled());
    QVERIFY(!sources->isVisible());
    QCOMPARE(coverPane->currentContentId(), originalCoverId);
    QCOMPARE(alternatePreview->source(), directory.filePath(QStringLiteral("alternate.png")));
    QCOMPARE(QImage(preview->source()).size(), original.size());
    save->click();
    const auto saved = repository.findById(*workId);
    QVERIFY(saved);
    QCOMPARE(saved->image2Url, QStringLiteral("alternate.png"));
    const QImage savedOriginal(directory.filePath(saved->imageUrl));
    QCOMPARE(savedOriginal.size(), original.size());
    QVERIFY(savedOriginal.pixelColor(0, 0).blue() > 245);

    auto *hiddenOption = editor.findChild<QCheckBox *>(QStringLiteral("CrawlerField_hidden_info"));
    QVERIFY(hiddenOption);
    QVERIFY(!hiddenOption->isChecked());
    const QJsonObject crawledMetadata{
        {QStringLiteral("fanza_video_id"), QStringLiteral("sample00001")},
        {QStringLiteral("cover_url_list"), QJsonArray{newUrl, previousUrl, previousUrl}}};
    hiddenOption->setChecked(true);
    request.clear();
    // MainWindow normally forwards the result to the active editor.
    editor.applyCrawledData(work.serialNumber, crawledMetadata, {QStringLiteral("hidden_info")});
    QVERIFY(save->isEnabled());
    save->click();
    const auto crawled = repository.findDetailsById(*workId);
    QVERIFY(crawled);
    QCOMPARE(crawled->work.fanzaVideoId, QStringLiteral("sample00001"));
    QCOMPARE(crawled->coverSourceUrls, QStringList{newUrl});
    QVERIFY(request.isEmpty());

    hiddenOption->setChecked(false);
    QImage replacement(original.size(), QImage::Format_RGB32);
    replacement.fill(Qt::red);
    response = imageResponse(replacement);
    QVERIFY(!response.isEmpty());
    const QString savedPreview = preview->source();
    QJsonObject coverMetadata = crawledMetadata;
    coverMetadata.insert(QStringLiteral("fanza_video_id"), QStringLiteral("sample00002"));
    coverMetadata.insert(QStringLiteral("fanza_dvd_id"), QStringLiteral("sample001"));
    coverMetadata.insert(QStringLiteral("cover_url_list"), QJsonArray{previousUrl, newUrl, previousUrl});
    editor.applyCrawledData(work.serialNumber, coverMetadata, {QStringLiteral("cover")});
    const auto sourcesBeforeSave = repository.findDetailsById(*workId);
    QVERIFY(sourcesBeforeSave);
    QCOMPARE(sourcesBeforeSave->coverSourceUrls, QStringList({previousUrl, newUrl}));
    QTRY_VERIFY(request.contains(previousUrl.toUtf8()));
    QTRY_VERIFY(preview->source() != savedPreview);
    const QImage downloadedPreview(preview->source());
    QCOMPARE(downloadedPreview.size(), original.size());
    QVERIFY(downloadedPreview.pixelColor(0, 0).red() > 245);
    QVERIFY(save->isEnabled());
    save->click();
    const auto downloaded = repository.findDetailsById(*workId);
    QVERIFY(downloaded);
    QCOMPARE(downloaded->work.fanzaVideoId, QStringLiteral("sample00001"));
    QCOMPARE(downloaded->coverSourceUrls, QStringList({previousUrl, newUrl}));

    const QString lastUrl = QStringLiteral("https://example.invalid/aaa.jpg");
    sourcesAction->trigger();
    QTRY_VERIFY(sources->isVisible());
    input->setText(lastUrl);
    add->click();
    sources->close();
    QVERIFY(save->isEnabled());
    save->click();
    QCOMPARE(repository.findDetailsById(*workId)->coverSourceUrls, QStringList({previousUrl, newUrl, lastUrl}));

    QVERIFY(editor.loadWork(*workId));
    sourcesAction->trigger();
    QTRY_VERIFY(sources->isVisible());
    const auto findLastMoveUp = [&] {
        const auto buttons = sources->findChildren<QPushButton *>(QStringLiteral("WorkCoverSourceMoveUpButton"));
        for (auto *button : buttons) {
            if (button->isVisible() && button->parentWidget()->findChild<QLineEdit *>()->text() == lastUrl)
                return button;
        }
        return static_cast<QPushButton *>(nullptr);
    };
    QTRY_VERIFY(findLastMoveUp());
    auto *moveUp = findLastMoveUp();
    QVERIFY(moveUp && moveUp->isEnabled());
    QVERIFY(moveUp->mapTo(sources, QPoint()).y() < input->mapTo(sources, QPoint()).y());
    moveUp->click();
    QTRY_VERIFY(findLastMoveUp());
    moveUp = findLastMoveUp();
    QVERIFY(moveUp && moveUp->isEnabled());
    moveUp->click();
    sources->close();
    QVERIFY(save->isEnabled());
    save->click();
    QCOMPARE(repository.findDetailsById(*workId)->coverSourceUrls, QStringList({lastUrl, previousUrl, newUrl}));
}

void MainWindowSmokeTest::savesAndPreviewsProcessedWorkCover()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));

    const QDir covers(paths.workCoverDirectory());
    QVERIFY(covers.mkpath(QStringLiteral("nested")));
    darkeye::Work work;
    work.serialNumber = QStringLiteral("COVER-001");
    work.imageUrl = QStringLiteral("nested/original.png");
    QImage original(128, 86, QImage::Format_RGB32);
    original.fill(Qt::green);
    const QString originalPath = covers.filePath(work.imageUrl);
    QVERIFY(original.save(originalPath));
    const QDir fanart(paths.fanartDirectory());
    QVERIFY(QDir().mkpath(fanart.path()));
    const QString fanartPath = fanart.filePath(QStringLiteral("still.png"));
    QImage still(180, 100, QImage::Format_RGB32);
    still.fill(Qt::magenta);
    QVERIFY(still.save(fanartPath));
    work.fanartJson = QStringLiteral("[{\"file\":\"still.png\"},{\"url\":\"https://example.invalid/unfetched.jpg\"}]");
    darkeye::WorkRepository repository(database.database());
    const auto workId = repository.insertComplete(work, {}, {}, {}, &error);
    QVERIFY2(workId, qPrintable(error));

    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    window.resize(1100, 740);
    window.show();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    QVERIFY(search && workspace);
    const auto editorRoute = QStringLiteral("work_edit/%1").arg(*workId);
    search->openRequested(editorRoute);
    auto *editorPane = workspace->findPaneByContentId(editorRoute);
    QVERIFY(editorPane);
    auto *editor = qobject_cast<darkeye::AddWorkTabPage3 *>(editorPane->contentWidget(editorRoute));
    QVERIFY(editor);
    QTRY_COMPARE(editor->currentSerialNumber(), work.serialNumber);
    auto *cover = editor->findChild<QWidget *>(QStringLiteral("WorkCoverDropWidget"));
    auto *title = findWorkControl<QPlainTextEdit>(editor, QStringLiteral("WorkChineseTitleInput"));
    QVERIFY(cover && title);
    auto *preview = cover->findChild<darkeye::AsyncImageLabel *>(QStringLiteral("ImageDropPreview"));
    QVERIFY(preview);
    QCOMPARE(preview->source(), originalPath);
    const QString originalCoverId = QStringLiteral("addwork_cover");
    const QString alternateCoverId = QStringLiteral("addwork_alternate_cover");
    auto *editorWorkspace = editor->findChild<darkeye::myads::WorkspaceWidget *>();
    QVERIFY(editorWorkspace);
    auto *coverPane = editorWorkspace->findPaneByContentId(originalCoverId);
    auto *alternateDrop = editor->findChild<darkeye::ImageDropWidget *>(
        QStringLiteral("WorkAlternateCoverDropWidget"));
    QVERIFY(alternateDrop);
    auto *alternatePreview = alternateDrop->findChild<darkeye::AsyncImageLabel *>(
        QStringLiteral("ImageDropPreview"));
    QVERIFY(coverPane && alternatePreview);
    QVERIFY(!cover->findChild<QAction *>(QStringLiteral("WorkDeleteAlternateCoverAction")));
    QCOMPARE(alternatePreview->fitMode(), preview->fitMode());
    QCOMPARE(editorWorkspace->findPaneByContentId(alternateCoverId), coverPane);
    const auto coverIds = coverPane->contentIds();
    QCOMPARE(coverIds.indexOf(alternateCoverId), coverIds.indexOf(originalCoverId) + 1);
    QCOMPARE(coverPane->contentTitle(originalCoverId), QCoreApplication::translate("Darkeye", "原封面"));
    QCOMPARE(coverPane->contentTitle(alternateCoverId), QCoreApplication::translate("Darkeye", "处理后封面（选填）"));
    QVERIFY(coverPane->setCurrentContentId(alternateCoverId));
    QVERIFY(alternatePreview->isVisible());
    QVERIFY(alternatePreview->source().isEmpty());
    QCOMPARE(alternatePreview->text(), QCoreApplication::translate(
        "Darkeye", "可制作或超分封面，生成后将优先显示在作品卡片上。"));
    QVERIFY(coverPane->setCurrentContentId(originalCoverId));
    title->setPlainText(QStringLiteral("尚未保存的标题"));

    const auto selectCoverAction = [cover, preview, coverPane, &originalCoverId](QAction *action) {
        if (!coverPane->setCurrentContentId(originalCoverId))
            return false;
        setActiveTestWindow(*cover->window());
        bool selected = false;
        // A dismissed popup must not leave a callback holding references to this stack frame.
        QObject selection;
        QTimer::singleShot(0, &selection, [&] {
            auto *menu = cover->findChild<QMenu *>();
            if (!menu)
                return;
            if (action && menu->actions().contains(action) && action->isEnabled())
            {
                selected = true;
                menu->setActiveAction(action);
                QTest::keyClick(menu, Qt::Key_Return);
            }
            menu->close();
        });
        const QPoint position = preview->rect().center();
        QContextMenuEvent context(QContextMenuEvent::Mouse, position, preview->mapToGlobal(position));
        QApplication::sendEvent(preview, &context);
        return selected;
    };
    auto *customCover = cover->findChild<QAction *>(QStringLiteral("WorkCustomCoverAction"));
    QVERIFY(customCover);
    const auto coverRoute = QStringLiteral("work_cover/%1").arg(*workId);
    QSignalSpy saves(editor, &darkeye::AddWorkTabPage3::workSaved);
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        QVERIFY(selectCoverAction(customCover));
        QCOMPARE(workspace->findPaneByContentId(coverRoute), editorPane);
        QCOMPARE(editorPane->currentContentId(), coverRoute);
        auto *page = editorPane->contentWidget(coverRoute);
        QVERIFY(page && page->isVisible());
        QCOMPARE(page->window(), &window);

        editorPane->setCurrentContentId(editorRoute);
        QVERIFY(selectCoverAction(customCover));
        QCOMPARE(editorPane->currentContentId(), coverRoute);
        QCOMPARE(editorPane->contentWidget(coverRoute), page);

        if (attempt == 0)
        {
            auto *commands = window.findChild<QAction *>(QStringLiteral("workspace_commands"));
            auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
            auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
            QVERIFY(commands && input && results);
            commands->trigger();
            QVERIFY(search->isVisible());
            input->setText(QStringLiteral("制作封面"));
            QCOMPARE(results->count(), 1);
            QCOMPARE(results->item(0)->text(), QCoreApplication::translate("Darkeye", "没有匹配的命令"));
            search->hide();
        }

        auto *strip = page->findChild<QWidget *>(QStringLiteral("WorkCoverAssetStrip"));
        QVERIFY(strip && strip->isVisible());
        QStringList assetSources;
        for (auto *asset : strip->findChildren<QPushButton *>(QStringLiteral("WorkCoverAsset")))
        {
            auto *thumbnail = asset->findChild<darkeye::AsyncImageLabel *>(QStringLiteral("WorkCoverAssetThumbnail"));
            QVERIFY(thumbnail);
            assetSources.append(thumbnail->source());
            if (attempt == 0 && thumbnail->source() == fanartPath)
                QTest::mouseClick(asset, Qt::LeftButton);
        }
        QCOMPARE(assetSources, (QStringList{originalPath, fanartPath, QString()}));

        auto *save = page->findChild<QPushButton *>(QStringLiteral("sleeveApply"));
        QVERIFY(save && save->isVisible());
        QString warningText;
        QTimer warningTimer;
        warningTimer.setSingleShot(true);
        connect(&warningTimer, &QTimer::timeout, page, [&] {
            if (auto *warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            {
                warningText = warning->text();
                warning->reject();
            }
        });
        warningTimer.start(0);
        save->click();
        QVERIFY2(warningText.isEmpty(), qPrintable(warningText));
        QVERIFY(!workspace->findPaneByContentId(coverRoute));
        QCOMPARE(editorPane->currentContentId(), editorRoute);
        QCOMPARE(saves.size(), 0);
        const auto beforeSave = repository.findById(*workId);
        QVERIFY(beforeSave);
        QVERIFY(beforeSave->image2Url.isEmpty());
        QCOMPARE(beforeSave->imageUrl, work.imageUrl);
        QVERIFY(beforeSave->chineseTitle.isEmpty());
        QCOMPARE(title->toPlainText(), QStringLiteral("尚未保存的标题"));
        QCOMPARE(QImage(originalPath).convertToFormat(original.format()), original);
        QVERIFY(covers.entryList(QDir::Files).isEmpty());
        QCOMPARE(QDir(covers.filePath(QStringLiteral("nested"))).entryList(QDir::Files).size(), 1);
        QCOMPARE(coverPane->currentContentId(), alternateCoverId);
        QCOMPARE(preview->source(), originalPath);
        QVERIFY(alternateDrop->isDirty());
        const QImage composition(alternatePreview->source());
        QCOMPARE(composition.size(), QSize(2184, 1468));
        QCOMPARE(composition.pixelColor(composition.rect().center()), QColor(Qt::magenta));
    }

    auto *saveWork = editor->findChild<QPushButton *>(QStringLiteral("WorkSaveButton"));
    QVERIFY(saveWork && saveWork->isEnabled());
    saveWork->click();
    QCOMPARE(saves.size(), 1);
    const auto saved = repository.findById(*workId);
    QVERIFY(saved && !saved->image2Url.isEmpty());
    QCOMPARE(saved->imageUrl, work.imageUrl);
    QCOMPARE(saved->chineseTitle, title->toPlainText());
    const auto savedFanart = QJsonDocument::fromJson(saved->fanartJson.toUtf8()).array();
    QCOMPARE(savedFanart.size(), 2);
    QCOMPARE(savedFanart.at(0).toObject().value(QStringLiteral("file")).toString(), QStringLiteral("still.png"));
    QCOMPARE(savedFanart.at(1).toObject().value(QStringLiteral("url")).toString(),
             QStringLiteral("https://example.invalid/unfetched.jpg"));
    const QString customCoverPath = saved->image2Url;
    QCOMPARE(alternatePreview->source(), covers.filePath(customCoverPath));
    QCOMPARE(QImage(covers.filePath(customCoverPath)).size(), QSize(2184, 1468));
    QVERIFY(!alternateDrop->isDirty());

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QImage enhanced(original.size() * 2, QImage::Format_RGB32);
    enhanced.fill(Qt::blue);
    QByteArray png;
    QBuffer output(&png);
    QVERIFY(output.open(QIODevice::WriteOnly));
    QVERIFY(enhanced.save(&output, "PNG"));
    QByteArray request;
    bool replyToUpscale = true;
    QPointer<QTcpSocket> upscaleSocket;
    connect(&server, &QTcpServer::newConnection, this, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, &server, [&, socket, bytes = QByteArray{}]() mutable {
            bytes += socket->readAll();
            if (!bytes.contains("\r\n"))
                return;
            if (bytes.startsWith("GET /health ")) {
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}");
                socket->disconnectFromHost();
                return;
            }
            upscaleSocket = socket;
            request = bytes;
            if (!replyToUpscale)
                return;
            const qsizetype headersEnd = request.indexOf("\r\n\r\n");
            if (headersEnd < 0)
                return;
            qsizetype length = -1;
            for (const auto &header : request.left(headersEnd).split('\n'))
                if (header.toLower().startsWith("content-length:"))
                    length = header.mid(15).trimmed().toLongLong();
            if (length < 0 || request.size() < headersEnd + 4 + length)
                return;
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: "
                          + QByteArray::number(png.size()) + "\r\nConnection: close\r\n\r\n" + png);
            socket->disconnectFromHost();
        });
    });
    const auto previousUrl = qgetenv("DARKEYE_SR_URL");
    const auto restoreUrl = qScopeGuard([&] {
        if (previousUrl.isNull()) qunsetenv("DARKEYE_SR_URL");
        else qputenv("DARKEYE_SR_URL", previousUrl);
    });
    QVERIFY(qputenv("DARKEYE_SR_URL", "http://127.0.0.1:" + QByteArray::number(server.serverPort()) + "/v1/upscale"));
    auto *upscaleAction = cover->findChild<QAction *>(QStringLiteral("WorkUpscaleCoverAction"));
    QVERIFY(upscaleAction);
    QSignalSpy upscaleTriggered(upscaleAction, &QAction::triggered);
    QVERIFY(selectCoverAction(upscaleAction));
    QCOMPARE(upscaleTriggered.size(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(request.startsWith("POST /v1/upscale "), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(saves.size(), 2, 5000);
    const QString enhancedPath = QStringLiteral("nested/original-upscale.jpg");
    const auto isEnhanced = [](const QImage &image) {
        if (image.isNull())
            return false;
        const QColor pixel = image.pixelColor(0, 0);
        return pixel.blue() > 245 && pixel.red() < 10 && pixel.green() < 10;
    };
    {
        QImageReader savedImage(covers.filePath(enhancedPath));
        QCOMPARE(savedImage.format(), QByteArrayLiteral("jpeg"));
        QCOMPARE(savedImage.size(), enhanced.size());
        QVERIFY(isEnhanced(savedImage.read()));
    }
    QCOMPARE(alternatePreview->source(), covers.filePath(enhancedPath));
    QTRY_VERIFY(isEnhanced(alternatePreview->pixmap().toImage()));
    QCOMPARE(coverPane->currentContentId(), alternateCoverId);
    QVERIFY(coverPane->setCurrentContentId(originalCoverId));
    QVERIFY(preview->isVisible());
    QVERIFY(!alternatePreview->isVisible());
    QCOMPARE(preview->source(), originalPath);
    QVERIFY(coverPane->setCurrentContentId(alternateCoverId));
    QVERIFY(alternatePreview->isVisible());
    QCOMPARE(alternatePreview->source(), covers.filePath(enhancedPath));
    QCOMPARE(saves.size(), 2);
    QCOMPARE(QImage(originalPath).convertToFormat(original.format()), original);
    QCOMPARE(QImage(covers.filePath(customCoverPath)).size(), QSize(2184, 1468));
    QCOMPARE(repository.findById(*workId)->image2Url, enhancedPath);
    const auto works = repository.search({}, &error);
    QCOMPARE(works.size(), 1);
    QCOMPARE(works.first().imageUrl, work.imageUrl);
    QCOMPARE(works.first().image2Url, enhancedPath);
    darkeye::WorkCard preferred(works.first(), covers.path(), false);
    const auto coverSource = [](const darkeye::WorkCard &card) {
        return card.findChild<darkeye::AsyncImageLabel *>(QStringLiteral("WorkCardCover"))->source();
    };
    QCOMPARE(coverSource(preferred), covers.filePath(enhancedPath));
    const auto clearAlternateCover = [&] {
        if (!coverPane->setCurrentContentId(alternateCoverId))
            return false;
        setActiveTestWindow(*alternateDrop->window());
        const QString clearText = QCoreApplication::translate("Darkeye", "清除%1")
            .arg(QCoreApplication::translate("Darkeye", "处理后封面"));
        bool selected = false;
        QObject selection;
        QTimer::singleShot(0, &selection, [&] {
            if (auto *menu = alternateDrop->findChild<QMenu *>())
            {
                for (auto *action : menu->actions())
                {
                    if (action->text() == clearText && action->isEnabled())
                    {
                        selected = true;
                        menu->setActiveAction(action);
                        QTest::keyClick(menu, Qt::Key_Return);
                        break;
                    }
                }
                menu->close();
            }
        });
        const QPoint position = alternatePreview->rect().center();
        QContextMenuEvent clearMenu(QContextMenuEvent::Mouse, position, alternatePreview->mapToGlobal(position));
        QApplication::sendEvent(alternatePreview, &clearMenu);
        return selected;
    };
    QVERIFY(clearAlternateCover());
    QVERIFY(alternateDrop->isDirty());
    QVERIFY(QFileInfo::exists(covers.filePath(enhancedPath)));
    QCOMPARE(repository.findById(*workId)->image2Url, enhancedPath);
    QCOMPARE(saves.size(), 2);
    QVERIFY(saveWork->isEnabled());
    saveWork->click();
    QCOMPARE(saves.size(), 3);
    QVERIFY(!QFileInfo::exists(covers.filePath(enhancedPath)));
    const auto afterDelete = repository.findById(*workId);
    QVERIFY(afterDelete);
    QVERIFY(afterDelete->image2Url.isEmpty());
    QCOMPARE(afterDelete->imageUrl, work.imageUrl);
    QCOMPARE(QImage(originalPath).convertToFormat(original.format()), original);
    QCOMPARE(title->toPlainText(), QStringLiteral("尚未保存的标题"));
    QCOMPARE(preview->source(), originalPath);
    QCOMPARE(coverPane->currentContentId(), alternateCoverId);
    QVERIFY(alternatePreview->source().isEmpty());
    QCOMPARE(alternatePreview->text(), alternatePreview->placeholderText());
    const auto worksAfterDelete = repository.search({}, &error);
    QCOMPARE(worksAfterDelete.size(), 1);
    QVERIFY(worksAfterDelete.first().image2Url.isEmpty());
    darkeye::WorkCard fallback(worksAfterDelete.first(), covers.path(), false);
    QCOMPARE(coverSource(fallback), originalPath);

    // A missing file still leaves a database reference the user can clear.
    for (const auto &alternatePath : {customCoverPath, QStringLiteral("nested/missing.png")})
    {
        const auto current = repository.findById(*workId);
        QVERIFY(current);
        QVERIFY2(repository.updateCustomCover(*current, alternatePath, &error), qPrintable(error));
        QVERIFY(editor->loadWork(*workId));
        QVERIFY(clearAlternateCover());
        QVERIFY(saveWork->isEnabled());
        saveWork->click();
        QVERIFY(!QFileInfo::exists(covers.filePath(alternatePath)));
        QVERIFY(repository.findById(*workId)->image2Url.isEmpty());
        QCOMPARE(preview->source(), originalPath);
    }

    QVERIFY(coverPane->setCurrentContentId(alternateCoverId));
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(fanartPath)});
    const QPoint position = alternatePreview->rect().center();
    const QPointF dropPosition(alternatePreview->mapTo(alternateDrop, position));
    QDragEnterEvent enter(dropPosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(alternateDrop, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(dropPosition, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(alternateDrop, &drop);
    QVERIFY(drop.isAccepted());
    QVERIFY(alternateDrop->isDirty());
    QCOMPARE(QImage(alternatePreview->source()).size(), still.size());

    {
        const bool nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([nativeDialogsDisabled] {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
        });
        QTimer selectFile;
        QElapsedTimer pickerWait;
        pickerWait.start();
        connect(&selectFile, &QTimer::timeout, alternateDrop, [&] {
            auto *dialog = alternateDrop->findChild<QFileDialog *>();
            if (!dialog || !dialog->isVisible())
                return;
            if (pickerWait.hasExpired(3000))
            {
                dialog->reject();
                return;
            }
            dialog->setDirectory(QFileInfo(originalPath).absolutePath());
            if (auto *fileName = dialog->findChild<QLineEdit *>(QStringLiteral("fileNameEdit")))
                fileName->setText(QFileInfo(originalPath).fileName());
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
        });
        selectFile.start(20);
        QTest::mouseClick(alternatePreview, Qt::LeftButton, Qt::NoModifier, position);
    }
    QCOMPARE(QImage(alternatePreview->source()).size(), original.size());
    QVERIFY(repository.findById(*workId)->image2Url.isEmpty());
    QVERIFY(saveWork->isEnabled());
    saveWork->click();
    QCOMPARE(saves.size(), 6);
    const auto afterImport = repository.findById(*workId);
    QVERIFY(afterImport && !afterImport->image2Url.isEmpty());
    QCOMPARE(afterImport->imageUrl, work.imageUrl);
    const QString importedPath = covers.filePath(afterImport->image2Url);
    QCOMPARE(QImage(importedPath).size(), original.size());
    QCOMPARE(alternatePreview->source(), importedPath);

    QVERIFY(clearAlternateCover());
    QVERIFY(alternateDrop->isDirty());
    QVERIFY(alternatePreview->source().isEmpty());
    QVERIFY(saveWork->isEnabled());
    saveWork->click();
    QCOMPARE(saves.size(), 7);
    QVERIFY(!QFileInfo::exists(importedPath));
    QVERIFY(QFileInfo::exists(fanartPath));
    QVERIFY(repository.findById(*workId)->image2Url.isEmpty());

    title->setPlainText(QStringLiteral("待保存的修改"));
    replyToUpscale = false;
    request.clear();
    upscaleAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(request.startsWith("POST /v1/upscale "), 5000);
    QVERIFY(!upscaleAction->isEnabled());
    QVERIFY(upscaleSocket && upscaleSocket->state() == QAbstractSocket::ConnectedState);
    const QPointer<darkeye::AddWorkTabPage3> closingEditor(editor);
    QTimer::singleShot(0, editor, [] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->reject();
    });
    QVERIFY(!editorPane->removeContent(editorRoute));
    QVERIFY(!upscaleAction->isEnabled());
    QCOMPARE(upscaleSocket->state(), QAbstractSocket::ConnectedState);

    title->setPlainText(QStringLiteral("尚未保存的标题"));
    QVERIFY(editorPane->removeContent(editorRoute));
    QVERIFY(closingEditor);
    QVERIFY(upscaleAction->isEnabled());
    QTRY_VERIFY(!closingEditor);
    QTRY_COMPARE(upscaleSocket->state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(saves.size(), 7);
    QVERIFY(!QFileInfo::exists(covers.filePath(enhancedPath)));
    QVERIFY(repository.findById(*workId)->image2Url.isEmpty());
}

void MainWindowSmokeTest::statisticsPagesOpenIndependentlyAndScroll()
{
    QTemporaryDir directory;
    darkeye::settings::Paths paths(directory.path(), directory.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureRuntimeDirectories());
    const auto overviewRoute = QStringLiteral("library_overview");
    const auto favoritesRoute = QStringLiteral("top_actresses");
    const auto heatmapRoute = QStringLiteral("record_heatmap");
    const auto birthplaceRoute = QStringLiteral("actress_birthplace");
    const auto legacyRoute = QStringLiteral("information");
    const auto paneId = QStringLiteral("pane_1");
    darkeye::myads::LayoutTree tree;
    tree.addPaneToRoot(paneId);
    const QJsonObject savedLayout{
        {QStringLiteral("schema_version"), darkeye::myads::LayoutTree::SchemaVersion},
        {QStringLiteral("layout"), tree.toJson()},
        {QStringLiteral("pane_contents"), QJsonObject{
            {paneId, QJsonArray{QJsonObject{{QStringLiteral("content_id"), overviewRoute}},
                                QJsonObject{{QStringLiteral("content_id"), heatmapRoute}},
                                QJsonObject{{QStringLiteral("content_id"), legacyRoute}}}}}},
        {QStringLiteral("pane_metadata"), QJsonObject{
            {paneId, QJsonObject{{QStringLiteral("current_content_id"), overviewRoute}}}}}
    };
    QVERIFY(darkeye::myads::saveLayoutAtomic(
        QDir(paths.dataDirectory()).filePath(QStringLiteral("workspace-v2.json")), savedLayout));
    darkeye::SqliteConnection database, privateDatabase;
    QString error;
    QVERIFY(database.open(paths.publicDatabase(), false, &error));
    QVERIFY(privateDatabase.open(paths.privateDatabase(), false, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(database, darkeye::DatabaseKind::Public, &error));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateDatabase, darkeye::DatabaseKind::Private, &error));
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    darkeye::DesktopRuntime windowRuntime(database.database(), privateDatabase.database(), paths);
    darkeye::MainWindow window(themes, database.database(), privateDatabase.database(), paths, windowRuntime);
    window.resize(1100, 360);
    window.show();
    auto *search = window.findChild<darkeye::WorkspaceSearch *>();
    auto *workspace = window.findChild<darkeye::myads::WorkspaceWidget *>(QStringLiteral("mainWorkspace"));
    auto *restoredPane = workspace->findPaneByContentId(overviewRoute);
    QVERIFY(restoredPane);
    QCOMPARE(restoredPane->contentIds(), (QStringList{overviewRoute, heatmapRoute}));
    QCOMPARE(restoredPane->currentContentId(), overviewRoute);
    QVERIFY(!workspace->findPaneByContentId(legacyRoute));
    QCOMPARE(restoredPane->contentWidget(overviewRoute)->windowTitle(), QStringLiteral("库藏概览"));
    QCOMPARE(restoredPane->contentWidget(heatmapRoute)->windowTitle(), QStringLiteral("个人记录热力图"));
    search->openRequested(QStringLiteral("chart"));
    auto *pane = workspace->findPaneByContentId(QStringLiteral("chart"));
    QVERIFY(pane);
    auto *plots = qobject_cast<darkeye::StatisticsChartPage *>(pane->contentWidget(QStringLiteral("chart")));
    QVERIFY(plots);
    QCOMPARE(plots->windowTitle(), QStringLiteral("统计"));
    auto *plotScroll = plots->findChild<QScrollArea *>(Qt::FindDirectChildrenOnly);
    QVERIFY(plotScroll);
    QTRY_VERIFY(plotScroll->verticalScrollBar()->maximum() > 0);
    window.resize(1100, 300);
    QTRY_COMPARE(window.height(), 300);
    search->open(darkeye::WorkspaceSearch::Mode::Commands, {});
    search->search(QStringLiteral("出生地分布"));
    auto *results = search->findChild<QListWidget *>(QStringLiteral("workspaceSearchResults"));
    QVERIFY(results);
    QVERIFY(results->count() > 0);
    QCOMPARE(results->item(0)->text(), QStringLiteral("命令 · 出身地分布"));
    auto *input = search->findChild<QLineEdit *>(QStringLiteral("workspaceSearchInput"));
    QVERIFY(input);
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(pane->currentContentId(), birthplaceRoute);
    auto *birthplace = qobject_cast<darkeye::ActressBirthplacePage *>(pane->contentWidget(birthplaceRoute));
    QVERIFY(birthplace);
    QCOMPARE(birthplace->windowTitle(), QStringLiteral("出身地分布"));
    auto *map = birthplace->captureContent();
    QCOMPARE(map->accessibleName(), birthplace->windowTitle());
    const QPoint mapCenter = map->rect().center();
    const auto zoomMapOut = [map, mapCenter] {
        QWheelEvent wheel(mapCenter, map->mapToGlobal(mapCenter), {}, QPoint(0, -120 * 40),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(map, &wheel);
    };
    // Zooming out below the fit scale clamps at 1.0 and keeps the view offset.
    QCOMPARE(map->property("mapZoom").toDouble(), 1.0);
    const QPointF initialOffset = map->property("mapOffset").toPointF();
    zoomMapOut();
    QCOMPARE(map->property("mapZoom").toDouble(), 1.0);
    QCOMPARE(map->property("mapOffset").toPointF(), initialOffset);
    search->openRequested(birthplaceRoute);
    QCOMPARE(pane->contentWidget(birthplaceRoute), birthplace);
    search->openRequested(favoritesRoute);
    auto *favorites = qobject_cast<darkeye::TopActressesPage *>(pane->contentWidget(favoritesRoute));
    QVERIFY(favorites);
    QCOMPARE(favorites->windowTitle(), QStringLiteral("最喜欢的女优"));
    auto *favoritesScroll = favorites->findChild<QScrollArea *>(QString{}, Qt::FindDirectChildrenOnly);
    QVERIFY(favoritesScroll);
    QTRY_VERIFY(favoritesScroll->verticalScrollBar()->maximum() > 0);
    favoritesScroll->verticalScrollBar()->setValue(favoritesScroll->verticalScrollBar()->maximum());
    QVERIFY(favoritesScroll->verticalScrollBar()->value() > 0);
    QVERIFY(workspace->moveContent(pane->paneId(), heatmapRoute, pane->paneId(),
                                   darkeye::myads::DropZone::Bottom));
    auto *heatmapPane = workspace->findPaneByContentId(heatmapRoute);
    QVERIFY(heatmapPane && heatmapPane != pane);
    QCOMPARE(workspace->panes().size(), 2);
    QVERIFY(pane->removeContent(QStringLiteral("chart")));
    QVERIFY(!workspace->findPaneByContentId(QStringLiteral("chart")));
    QCOMPARE(workspace->findPaneByContentId(birthplaceRoute), pane);
    QCOMPARE(workspace->findPaneByContentId(overviewRoute), pane);
    QCOMPARE(workspace->findPaneByContentId(favoritesRoute), pane);
    search->openRequested(favoritesRoute);
    QCOMPARE(pane->contentWidget(favoritesRoute), favorites);

    QPointer<QWidget> closing = heatmapPane->contentWidget(heatmapRoute);
    QVERIFY(closing);
    QVERIFY(heatmapPane->removeContent(heatmapRoute));
    search->openRequested(heatmapRoute);
    auto *reopenedPane = workspace->findPaneByContentId(heatmapRoute);
    QVERIFY(reopenedPane);
    QPointer<QWidget> replacement = reopenedPane->contentWidget(heatmapRoute);
    QVERIFY(qobject_cast<darkeye::RecordHeatmapPage *>(replacement.data()));
    QVERIFY(replacement != closing);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!closing);
    QVERIFY(replacement);
}

QTEST_MAIN(MainWindowSmokeTest)
#include "MainWindowSmokeTest.moc"
