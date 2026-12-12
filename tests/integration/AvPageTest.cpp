#include "QtTestEntry.h"

#include "ui/pages/AvPage.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "editor/markdown_editor_widget.h"
#include "editor/project_file_tree.h"
#include "settings/Settings.h"
#include "ui/layouts/myads/DockTheme.h"
#include "ui/layouts/myads/PaneWidget.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "ui/layouts/myads/WorkspaceWidget.h"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileSystemModel>
#include <QInputDialog>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QSaveFile>
#include <QScrollBar>
#include <QSplitter>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QtTest>

class AvPageTest final : public QObject
{
    Q_OBJECT

private slots:
    void buildsDocumentTreeAndRendersMarkdown();
    void navigatesAndCollapsesDocumentOutline();
    void editsAndCreatesLocalHelpInInterfaceLanguage();
    void rendersHelpScreenshotsFromSharedAssets();
    void editsAndAutomaticallySavesMarkdown();
    void preservesMarkdownFileFormat_data();
    void preservesMarkdownFileFormat();
    void refreshesFilesChangedOnDisk();
    void importsDroppedImagesInBothEditorModes();
    void referencesImagesDroppedFromProjectTree();
    void rendersCommonMarkReferenceImages();
    void followsDarkeyeThemeWhileEditing();
    void scrollsInsideChamferedDocumentPanel();
};

void AvPageTest::navigatesAndCollapsesDocumentOutline()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("outline.md")));
    const QString source = QStringLiteral("# Start\n\n```md\n# Hidden\n```\n\n")
        + QStringLiteral("Paragraph.\n\n").repeated(40)
        + QStringLiteral("### Details ###\n\nTail\n\n# Start\n\nEnd");
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(source.toUtf8()), source.toUtf8().size());
    file.close();

    darkeye::AvPage page(directory.path());
    page.initialize();
    page.resize(960, 560);
    page.show();
    auto *files = page.findChild<mdedit::ProjectFileTree *>();
    auto *editor = page.findChild<MarkdownEditorWidget *>();
    auto *outline = page.findChild<QTreeWidget *>(QStringLiteral("markdownOutline"));
    auto *panel = page.findChild<QWidget *>(QStringLiteral("markdownOutlinePanel"));
    auto *resizeHandle = page.findChild<QWidget *>(QStringLiteral("markdownOutlineResizeHandle"));
    auto *toggle = page.findChild<QToolButton *>(QStringLiteral("markdownOutlineToggle"));
    auto *live = page.findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    QVERIFY(files && editor && outline && panel && resizeHandle && toggle && live);
    QTRY_VERIFY(files->fileModel()->index(file.fileName()).isValid());
    files->clicked(files->fileModel()->index(file.fileName()));

    QCOMPARE(outline->topLevelItemCount(), 2);
    auto *start = outline->topLevelItem(0);
    QCOMPARE(start->childCount(), 1);
    QCOMPARE(start->child(0)->text(0), QStringLiteral("Details"));
    QVERIFY(start->isExpanded());

    QTest::mouseClick(outline->viewport(), Qt::LeftButton, Qt::NoModifier,
                      outline->visualItemRect(start->child(0)).center());
    QVERIFY(live->textCursor().block().text().contains(QStringLiteral("Details")));
    QVERIFY(live->verticalScrollBar()->value() > 0);
    QVERIFY(live->viewport()->rect().contains(live->cursorRect().center()));
    QVERIFY(!editor->document()->isModified());

    const QRect headingRow = outline->visualItemRect(start);
    QTest::mouseClick(outline->viewport(), Qt::LeftButton, Qt::NoModifier,
                      QPoint(headingRow.left() - outline->indentation() / 2, headingRow.center().y()));
    QVERIFY(!start->isExpanded());
    const int originalWidth = panel->width();
    const QPoint togglePosition = toggle->mapTo(&page, QPoint());
    const QPoint handleCenter = resizeHandle->rect().center();
    const QPoint dragTarget = handleCenter - QPoint(64, 0);
    QTest::mousePress(resizeHandle, Qt::LeftButton, Qt::NoModifier, handleCenter);
    QMouseEvent resizeEvent(QEvent::MouseMove, dragTarget, resizeHandle->mapToGlobal(dragTarget),
                            Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(resizeHandle, &resizeEvent);
    QTest::mouseRelease(resizeHandle, Qt::LeftButton);
    QTRY_COMPARE(panel->width(), originalWidth + 64);
    QCOMPARE(toggle->mapTo(&page, QPoint()), togglePosition);

    const int expandedWidth = panel->width();
    toggle->click();
    QTRY_VERIFY(!outline->isVisible());
    QVERIFY(panel->width() < expandedWidth);
    QCOMPARE(toggle->mapTo(&page, QPoint()), togglePosition);
    toggle->click();
    QTRY_COMPARE(panel->width(), expandedWidth);
    QCOMPARE(toggle->mapTo(&page, QPoint()), togglePosition);
    QVERIFY(outline->isVisible());
    QVERIFY(!start->isExpanded());

    toggle->click();
    QTRY_VERIFY(panel->width() < expandedWidth && outline->isVisible());
    QCOMPARE(toggle->mapTo(&page, QPoint()), togglePosition);
    toggle->click();
    QTRY_COMPARE(panel->width(), expandedWidth);
    QVERIFY(outline->isVisible());

    editor->setLiveMode(false);
    outline->setCurrentItem(start->child(0));
    start->setExpanded(false);
    editor->replaceSource(0, 0, QStringLiteral("Intro\n\n"), 0, 0);
    const auto oldLabel = QStringLiteral("Details");
    const int detail = editor->markdown().indexOf(oldLabel);
    editor->replaceSource(detail, detail + oldLabel.size(), QStringLiteral("Updated"), detail, detail);
    QTRY_COMPARE(outline->topLevelItem(0)->child(0)->text(0), QStringLiteral("Updated"));
    QVERIFY(!outline->topLevelItem(0)->isExpanded());

    const int secondHeading = editor->markdown().lastIndexOf(QStringLiteral("# Start"));
    QTest::mouseClick(outline->viewport(), Qt::LeftButton, Qt::NoModifier,
                      outline->visualItemRect(outline->topLevelItem(1)).center());
    QCOMPARE(editor->selection().second, secondHeading);
}

void AvPageTest::rendersCommonMarkReferenceImages()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage picture(28, 18, QImage::Format_RGB32);
    picture.fill(Qt::red);
    QVERIFY(picture.save(directory.filePath(QStringLiteral("picture.png"))));
    QVERIFY(picture.save(directory.filePath(QStringLiteral("other.png"))));

    MarkdownEditorWidget editor;
    editor.resize(700, 600);
    editor.show();
    const auto baseUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("note.md")));
    const QString source = QStringLiteral(
        "![foo][BAR]\n\n**Caption** ![bar][] ![bar]\n\n"
        "![**quoted**][a   label]\n\n> [A label]: picture.png 'Title'\n\n"
        "[bar]: <picture.png> \"Title\"\n[BAR]: other.png\n\n"
        "![unknown][fake]\n\n```\n[fake]: other.png\n```");
    editor.setMarkdown(source, baseUrl);
    auto *preview = editor.findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    QVERIFY(preview);
    const auto images = [&] {
        QList<QTextImageFormat> result;
        for (auto block = preview->document()->begin(); block.isValid(); block = block.next()) {
            for (auto fragment = block.begin(); !fragment.atEnd(); ++fragment) {
                const auto format = fragment.fragment().charFormat();
                if (format.isImageFormat())
                    result.append(format.toImageFormat());
            }
        }
        return result;
    };

    QCOMPARE(images().size(), 4);
    for (const auto &image : images()) {
        QCOMPARE(image.name(), QStringLiteral("picture.png"));
        QCOMPARE(image.stringProperty(QTextFormat::ImageTitle), QStringLiteral("Title"));
    }
    QCOMPARE(images().first().stringProperty(QTextFormat::ImageAltText), QStringLiteral("foo"));
    QCOMPARE(images().last().stringProperty(QTextFormat::ImageAltText), QStringLiteral("quoted"));
    QVERIFY(preview->toPlainText().contains(QStringLiteral("![unknown][fake]")));
    QCOMPARE(editor.markdown(), source);
    QTRY_COMPARE(qvariant_cast<QImage>(preview->document()->resource(
        QTextDocument::ImageResource, QUrl(QStringLiteral("picture.png")))).size(), picture.size());

    QString updated = source;
    updated.replace(QStringLiteral("<picture.png>"), QStringLiteral("<other.png>"));
    editor.setMarkdown(updated, baseUrl);
    QCOMPARE(images().size(), 4);
    QCOMPARE(images().first().name(), QStringLiteral("other.png"));
    QCOMPARE(editor.markdown(), updated);
}

void AvPageTest::editsAndCreatesLocalHelpInInterfaceLanguage()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("ja")));
    QFile guide(directory.filePath(QStringLiteral("ja/usage.md")));
    QVERIFY(guide.open(QIODevice::WriteOnly));
    const QByteArray guideText = "# はじめに\n\n[FAQ](faq.md)";
    QCOMPARE(guide.write(guideText), guideText.size());
    guide.close();
    QFile faq(directory.filePath(QStringLiteral("ja/faq.md")));
    QVERIFY(faq.open(QIODevice::WriteOnly));
    QVERIFY(faq.write("# よくある質問") > 0);
    faq.close();

    darkeye::ThemeService themes(*qApp);
    darkeye::AvPage page(directory.path(), themes, darkeye::AvPage::Mode::Help);
    const auto localeProperty = darkeye::settings::activeInterfaceLocaleProperty;
    const auto previousLocale = qApp->property(localeProperty);
    qApp->setProperty(localeProperty, QStringLiteral("ja"));
    page.initialize();
    qApp->setProperty(localeProperty, previousLocale);
    page.resize(900, 600);
    page.show();

    auto *browser = page.findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    QVERIFY(browser);
    QVERIFY(!browser->isReadOnly());
    QVERIFY(browser->toPlainText().contains(QStringLiteral("はじめに")));

    const auto link = browser->document()->find(QStringLiteral("FAQ"));
    QVERIFY(link.charFormat().isAnchor());
    const auto end = browser->cursorRect(link).center();
    auto linkStart = link;
    linkStart.setPosition(link.selectionStart());
    const auto start = browser->cursorRect(linkStart).center();
    QTest::mouseClick(browser->viewport(), Qt::LeftButton, Qt::NoModifier, (start + end) / 2);
    QTRY_VERIFY(browser->toPlainText().contains(QStringLiteral("よくある質問")));
    auto *editor = page.findChild<MarkdownEditorWidget *>();
    QVERIFY(editor);
    editor->selectSource(editor->markdown().size(), editor->markdown().size());
    QTest::keyClicks(browser, "!");
    QCOMPARE(editor->markdown(), QStringLiteral("# よくある質問!"));

    auto *addFile = page.findChild<QToolButton *>(QStringLiteral("newProjectFileButton"));
    auto *tree = page.findChild<mdedit::ProjectFileTree *>();
    QVERIFY(addFile && tree);
    QTRY_VERIFY(tree->visualRect(tree->currentIndex()).isValid());
    addFile->click();
    auto *dialog = page.findChild<QInputDialog *>(QStringLiteral("newMarkdownFileDialog"));
    QVERIFY(dialog);
    dialog->setTextValue(QStringLiteral("notes"));
    dialog->accept();
    const QString notesPath = directory.filePath(QStringLiteral("ja/notes.md"));
    QTRY_COMPARE(tree->fileModel()->filePath(tree->currentIndex()), notesPath);
    QVERIFY(faq.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(faq.readAll()), QStringLiteral("# よくある質問!"));

    QTest::keyClicks(browser, "Local notes");
    QTRY_VERIFY([&] {
        QFile notes(notesPath);
        return notes.open(QIODevice::ReadOnly) && notes.readAll() == "Local notes";
    }());
}

void AvPageTest::rendersHelpScreenshotsFromSharedAssets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir docs(directory.path());
    QVERIFY(docs.mkpath(QStringLiteral("zh")));
    QVERIFY(docs.mkpath(QStringLiteral("assets")));
    QImage image(320, 100, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(docs.filePath(QStringLiteral("assets/截图.JPG"))));
    image.fill(Qt::green);
    QVERIFY(image.save(docs.filePath(QStringLiteral("assets/sample.jpg"))));
    QFile guide(docs.filePath(QStringLiteral("zh/usage.md")));
    QVERIFY(guide.open(QIODevice::WriteOnly));
    QVERIFY(guide.write(QStringLiteral("# 帮助\n\n![截图](../assets/截图.JPG) 说明。\n\n![](../assets/sample.jpg)\n").toUtf8()) > 0);
    guide.close();

    darkeye::ThemeService themes(*qApp);
    darkeye::AvPage page(directory.path(), themes, darkeye::AvPage::Mode::Help);
    page.resize(900, 600);
    page.initialize();
    page.show();
    auto *browser = page.findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    QVERIFY(browser);
    const auto screenshotsVisible = [browser] {
        const QImage rendered = browser->viewport()->grab().toImage();
        bool hasRed = false;
        bool hasGreen = false;
        for (int y = 0; y < rendered.height(); y += 2) {
            for (int x = 0; x < rendered.width(); x += 2) {
                const QColor color = rendered.pixelColor(x, y);
                hasRed |= color.red() > 240 && color.green() < 15 && color.blue() < 15;
                hasGreen |= color.green() > 240 && color.red() < 15 && color.blue() < 15;
            }
        }
        return hasRed && hasGreen;
    };
    QTRY_VERIFY(screenshotsVisible());
}

void AvPageTest::buildsDocumentTreeAndRendersMarkdown()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("分类")));

    QFile first(directory.filePath(QStringLiteral("01-首页.md")));
    QVERIFY(first.open(QIODevice::WriteOnly | QIODevice::Text));
    QVERIFY(first.write("# 首页\n\n进入[[./分类/详情.markdown|详情]]") > 0);
    first.close();

    QFile second(directory.filePath(QStringLiteral("分类/详情.markdown")));
    QVERIFY(second.open(QIODevice::WriteOnly | QIODevice::Text));
    QVERIFY(second.write("## 详情\n\n正文") > 0);
    second.close();

    const QString imagePath = directory.filePath(QStringLiteral("分类/样图.png"));
    QImage image(40, 10, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(imagePath));
    QFile attachment(directory.filePath(QStringLiteral("附件.txt")));
    QVERIFY(attachment.open(QIODevice::WriteOnly));
    attachment.close();

    darkeye::AvPage page(directory.path());
    page.initialize();
    page.resize(900, 600);
    page.show();

    auto *tree = page.findChild<mdedit::ProjectFileTree *>();
    auto *browser = page.findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    auto *editor = page.findChild<MarkdownEditorWidget *>(QStringLiteral("AvWikiEditor"));
    auto *preview = page.findChild<QWidget *>(QStringLiteral("AvWikiImagePreview"));
    QVERIFY(tree != nullptr);
    QVERIFY(browser != nullptr);
    QVERIFY(editor != nullptr);
    QVERIFY(preview != nullptr);
    auto *model = tree->fileModel();
    QCOMPARE(QFileInfo(model->filePath(tree->rootIndex())).canonicalFilePath(),
             QFileInfo(directory.path()).canonicalFilePath());
    QVERIFY(!tree->currentIndex().isValid());
    QTRY_COMPARE(model->rowCount(tree->rootIndex()), 3);
    QTRY_VERIFY(model->index(attachment.fileName()).isValid());
    QTRY_VERIFY(model->index(first.fileName()).isValid());
    tree->clicked(model->index(first.fileName()));
    QCOMPARE(model->filePath(tree->currentIndex()), first.fileName());
    QVERIFY(browser->toPlainText().contains(QStringLiteral("进入详情")));
    QTextCursor link = browser->document()->find(QStringLiteral("详情"));
    QVERIFY(link.charFormat().isAnchor());
    browser->anchorClicked(QUrl(link.charFormat().anchorHref()));
    QTRY_COMPARE(model->filePath(tree->currentIndex()), second.fileName());
    QVERIFY(tree->isExpanded(tree->currentIndex().parent()));
    QVERIFY(browser->toPlainText().contains(QStringLiteral("正文")));
    const int end = editor->markdown().size();
    editor->selectSource(end, end);
    QTest::keyClicks(browser, "!");
    const QString edited = editor->markdown();
    QVERIFY(edited.endsWith(QStringLiteral("正文!")));

    QTRY_VERIFY(model->index(imagePath).isValid());
    const QRect imageRow = tree->visualRect(model->index(imagePath));
    QVERIFY(imageRow.isValid());
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, imageRow.center());
    QCOMPARE(model->filePath(tree->currentIndex()), imagePath);
    QVERIFY(preview->isVisible());
    QVERIFY(editor->isHidden());
    QImage rendered(preview->size(), QImage::Format_RGB32);
    preview->render(&rendered);
    QCOMPARE(rendered.pixelColor(rendered.rect().center()), QColor(Qt::red));
    QVERIFY(rendered.pixelColor(rendered.width() / 2, 0) != QColor(Qt::red));
    QVERIFY(second.open(QIODevice::ReadOnly | QIODevice::Text));
    QCOMPARE(QString::fromUtf8(second.readAll()), edited);
    second.close();

    tree->clicked(model->index(second.fileName()));
    QVERIFY(preview->isHidden());
    QVERIFY(editor->isVisible());
    QCOMPARE(editor->markdown(), edited);

    QVERIFY(second.remove());
    QTRY_VERIFY(editor->isHidden());
}

void AvPageTest::editsAndAutomaticallySavesMarkdown()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath(QStringLiteral("首页.md"));
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
    QVERIFY(file.write("# 原始内容") > 0);
    file.close();

    darkeye::AvPage page(directory.path());
    page.initialize();
    auto *editor = page.findChild<MarkdownEditorWidget *>(QStringLiteral("AvWikiEditor"));
    QVERIFY(editor != nullptr);
    auto *tree = page.findChild<mdedit::ProjectFileTree *>();
    QVERIFY(tree != nullptr);
    QTRY_COMPARE(tree->fileModel()->rowCount(tree->rootIndex()), 1);
    tree->clicked(tree->fileModel()->index(0, 0, tree->rootIndex()));
    QVERIFY(editor->isLiveMode());
    QVERIFY(!editor->liveModeAction()->isEnabled());
    QCOMPARE(editor->markdown(), QStringLiteral("# 原始内容"));

    auto *liveEditor = editor->findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    QVERIFY(liveEditor != nullptr);
    const QString expected = QStringLiteral("# 原始内容!");
    const int end = editor->markdown().size();
    editor->selectSource(end, end);
    QTest::keyClicks(liveEditor, "!");
    QCOMPARE(editor->markdown(), expected);
    QTRY_VERIFY_WITH_TIMEOUT([&] {
        QFile saved(filePath);
        return saved.open(QIODevice::ReadOnly | QIODevice::Text)
               && QString::fromUtf8(saved.readAll()) == expected;
    }(), 2500);

    QVERIFY(liveEditor->toPlainText().contains(QStringLiteral("原始内容!")));

    page.resize(900, 600);
    page.show();
    QTRY_VERIFY(tree->width() >= 175 && tree->width() <= 200);
    auto *addFolder = page.findChild<QToolButton *>(QStringLiteral("addProjectFolderButton"));
    auto *addFile = page.findChild<QToolButton *>(QStringLiteral("newProjectFileButton"));
    QVERIFY(addFolder != nullptr);
    QVERIFY(addFile != nullptr);
    addFolder->click();
    auto *folderDialog = page.findChild<QInputDialog *>(QStringLiteral("newProjectFolderDialog"));
    QVERIFY(folderDialog != nullptr);
    folderDialog->setTextValue(QStringLiteral("新目录"));
    folderDialog->accept();

    const QString folder = directory.filePath(QStringLiteral("新目录"));
    QVERIFY(QFileInfo(folder).isDir());
    QTRY_COMPARE(tree->fileModel()->rowCount(tree->rootIndex()), 2);
    const auto folderIndex = tree->fileModel()->index(folder);
    QTRY_VERIFY(tree->visualRect(folderIndex).isValid());
    tree->setCurrentIndex(folderIndex);
    addFile->click();
    auto *fileDialog = page.findChild<QInputDialog *>(QStringLiteral("newMarkdownFileDialog"));
    QVERIFY(fileDialog != nullptr);
    fileDialog->setTextValue(QStringLiteral("新文档"));
    fileDialog->accept();
    const QString newFile = QDir(folder).filePath(QStringLiteral("新文档.md"));
    QTRY_COMPARE(tree->fileModel()->filePath(tree->currentIndex()), newFile);
    QVERIFY(QFileInfo(newFile).isFile());
    QVERIFY(editor->markdown().isEmpty());
}

void AvPageTest::preservesMarkdownFileFormat_data()
{
    QTest::addColumn<QByteArray>("prefix");
    QTest::addColumn<QByteArray>("newline");
    QTest::newRow("lf") << QByteArray{} << QByteArray("\n");
    QTest::newRow("bom-crlf") << QByteArray("\xef\xbb\xbf") << QByteArray("\r\n");
    QTest::newRow("cr") << QByteArray{} << QByteArray("\r");
}

void AvPageTest::preservesMarkdownFileFormat()
{
    QFETCH(QByteArray, prefix);
    QFETCH(QByteArray, newline);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto original = prefix + "one" + newline + "two";
    QFile file(root.filePath("guide.md"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(original), original.size());
    file.close();
    darkeye::AvPage page(root.path());
    page.initialize();
    auto *tree = page.findChild<mdedit::ProjectFileTree *>();
    auto *editor = page.findChild<MarkdownEditorWidget *>();
    QVERIFY(tree && editor);
    tree->documentActivated(file.fileName());
    QCOMPARE(editor->markdown(), QStringLiteral("one\ntwo"));
    editor->replaceSource(7, 7, "!", 8, 8);
    QTRY_VERIFY(!editor->document()->isModified());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), original + '!');
    QFile invalid(root.filePath("invalid.md"));
    QVERIFY(invalid.open(QIODevice::WriteOnly));
    QCOMPARE(invalid.write("\xff", 1), 1);
    invalid.close();
    tree->documentActivated(invalid.fileName());
    QCOMPARE(editor->markdown(), QStringLiteral("one\ntwo!"));
}

void AvPageTest::refreshesFilesChangedOnDisk()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString path = root.filePath(QStringLiteral("guide.md"));
    const auto write = [](const QString &name, const QByteArray &contents) {
        QSaveFile file(name);
        return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.commit();
    };
    QVERIFY(write(path, "# Original"));

    darkeye::AvPage page(root.path());
    page.initialize();
    auto *tree = page.findChild<mdedit::ProjectFileTree *>();
    auto *editor = page.findChild<MarkdownEditorWidget *>(QStringLiteral("AvWikiEditor"));
    QVERIFY(tree && editor);
    QTRY_COMPARE(tree->fileModel()->rowCount(tree->rootIndex()), 1);
    tree->clicked(tree->fileModel()->index(0, 0, tree->rootIndex()));
    QCOMPARE(editor->markdown(), QStringLiteral("# Original"));

    QVERIFY(write(path, "# First replacement"));
    QTRY_COMPARE(editor->markdown(), QStringLiteral("# First replacement"));
    QVERIFY(write(path, "# Second replacement"));
    QTRY_COMPARE(editor->markdown(), QStringLiteral("# Second replacement"));
    QVERIFY(write(root.filePath(QStringLiteral("new.md")), "# New file"));
    QTRY_COMPARE(tree->fileModel()->rowCount(tree->rootIndex()), 2);

    const int end = editor->markdown().size();
    editor->replaceSource(end, end, QStringLiteral(" edited"), end + 7, end + 7);
    QVERIFY(editor->document()->isModified());
    QVERIFY(write(path, "# External change"));
    auto *timer = page.findChild<QTimer *>(QString(), Qt::FindDirectChildrenOnly);
    QVERIFY(timer);
    QVERIFY(timer->isActive());
    QTRY_VERIFY(!timer->isActive());
    QCOMPARE(editor->markdown(), QStringLiteral("# Second replacement edited"));
    QFile disk(path);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QCOMPARE(disk.readAll(), QByteArray("# External change"));
    disk.close();
    editor->document()->undo();
    QTRY_COMPARE(editor->markdown(), QStringLiteral("# External change"));
}

void AvPageTest::importsDroppedImagesInBothEditorModes()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("notes")));

    const QString imageName = QStringLiteral("样图 (1).png");
    const QString imagePath = directory.filePath(imageName);
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(imagePath));

    const QString notes = directory.filePath(QStringLiteral("notes"));
    MarkdownEditorWidget editor;
    editor.resize(640, 480);
    editor.setMarkdown({}, QUrl::fromLocalFile(notes + '/'));
    editor.show();

    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(imagePath)});
    for (const bool live : {true, false}) {
        editor.setLiveMode(live);
        auto *view = editor.findChild<QAbstractScrollArea *>(
            live ? QStringLiteral("markdownPreview") : QStringLiteral("markdownEditor"));
        QVERIFY(view != nullptr);
        const QPointF point(20, 20);
        QDragEnterEvent enter(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &drop);
        QVERIFY(drop.isAccepted());
    }

    const QDir resources(QDir(notes).filePath(QStringLiteral("resources")));
    for (const auto &name : {imageName, QStringLiteral("样图 (1)-2.png")}) {
        QFile imported(resources.filePath(name));
        QFile original(imagePath);
        QVERIFY(imported.open(QIODevice::ReadOnly));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(imported.readAll(), original.readAll());
        const QString reference = QStringLiteral("![](resources/%1)")
            .arg(QString::fromLatin1(QUrl::toPercentEncoding(name)));
        QVERIFY(editor.markdown().contains(reference));
    }
    QVERIFY(editor.document()->isModified());
}

void AvPageTest::referencesImagesDroppedFromProjectTree()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir project(directory.path());
    QVERIFY(project.mkpath(QStringLiteral("notes")));
    QVERIFY(project.mkpath(QStringLiteral("assets")));
    const QString imagePath = project.filePath(QStringLiteral("assets/样图 (1)#.png"));
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(imagePath));

    MarkdownEditorWidget editor;
    editor.resize(640, 480);
    editor.show();
    const QString notes = project.filePath(QStringLiteral("notes"));
    const QUrl base = QUrl::fromLocalFile(notes + '/');
    const QString link = QStringLiteral("../assets/%E6%A0%B7%E5%9B%BE%20%281%29%23.png");
    QMimeData mime;
    mime.setData(mdedit::ProjectFileTree::entryMimeType, imagePath.toUtf8());
    const auto actions = Qt::MoveAction | Qt::CopyAction;
    for (const bool live : {true, false}) {
        editor.setMarkdown({}, base);
        editor.setLiveMode(live);
        auto *view = editor.findChild<QAbstractScrollArea *>(
            live ? QStringLiteral("markdownPreview") : QStringLiteral("markdownEditor"));
        QVERIFY(view);
        const QPointF point(20, 20);
        QDragEnterEvent enter(point, actions, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(point, actions, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(drop.dropAction(), Qt::CopyAction);
        QCOMPARE(editor.markdown(), QStringLiteral("![](%1)").arg(link));
    }
    const auto references = mdedit::ResourceManager::referencedUrls(editor.markdown(), base);
    QCOMPARE(references.size(), 1);
    QCOMPARE(references.begin()->toLocalFile(), imagePath);
    editor.setLiveMode(true);
    auto *preview = editor.findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    QVERIFY(preview);
    QTRY_COMPARE(qvariant_cast<QImage>(preview->document()->resource(
        QTextDocument::ImageResource, QUrl(link))).size(), image.size());
    QVERIFY(QFile::exists(imagePath));
    QVERIFY(!QDir(notes).exists(QStringLiteral("resources")));
}

void AvPageTest::followsDarkeyeThemeWhileEditing()
{
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("主题.md")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("# Theme\n\n[Reference](https://example.com)\n\n```text\nsample\n```\n") > 0);
    file.close();

    darkeye::AvPage page(directory.path(), themes);
    page.initialize();
    auto *editor = page.findChild<MarkdownEditorWidget *>();
    auto *tree = page.findChild<mdedit::ProjectFileTree *>();
    QVERIFY(editor != nullptr);
    QVERIFY(tree != nullptr);
    auto *live = editor->findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    QVERIFY(live != nullptr);
    QTRY_COMPARE(tree->fileModel()->rowCount(tree->rootIndex()), 1);
    tree->clicked(tree->fileModel()->index(0, 0, tree->rootIndex()));
    QTest::keyClicks(live, "!");
    QVERIFY(editor->document()->isModified());
    const QString edited = editor->markdown();

    auto *divider = editor->findChild<QWidget *>(QStringLiteral("markdownOutlineResizeHandle"));
    QVERIFY(divider);
    const auto checkDivider = [&] {
        const auto theme = darkeye::myads::dockThemeFromTokens(themes.currentTokens());
        const QImage rendered = divider->grab().toImage();
        QVERIFY(!rendered.isNull());
        QImage expectedLine(1, 1, QImage::Format_RGB32);
        expectedLine.fill(theme.background);
        {
            QPainter painter(&expectedLine);
            painter.fillRect(expectedLine.rect(), theme.splitterLine());
        }
        QCOMPARE(rendered.pixelColor(0, rendered.height() / 2), theme.background);
        QCOMPARE(rendered.pixelColor(rendered.width() / 2, rendered.height() / 2),
                 expectedLine.pixelColor(0, 0));
    };
    checkDivider();
    const QColor lightBase = live->palette().color(QPalette::Base);
    QCOMPARE(lightBase, QColor(themes.currentTokens().inputBackground));
    const QColor lightLink = live->document()->find(QStringLiteral("Reference")).charFormat().foreground().color();
    QVERIFY(themes.setTheme(darkeye::ThemeId::Dark));
    checkDivider();
    const auto dark = themes.currentTokens();
    QCOMPARE(page.palette().color(QPalette::Window), QColor(dark.pageBackground));
    QCOMPARE(live->palette().color(QPalette::Base), QColor(dark.inputBackground));
    QCOMPARE(editor->parentWidget()->palette().color(QPalette::Base), QColor(dark.inputBackground));
    QCOMPARE(live->palette().color(QPalette::Text), QColor(dark.text));
    QVERIFY(lightBase != live->palette().color(QPalette::Base));
    QCOMPARE(tree->palette().color(QPalette::Text), QColor(dark.text));
    QVERIFY(tree->styleSheet().contains(QStringLiteral("background: %1;").arg(dark.inputBackground)));
    const auto link = live->document()->find(QStringLiteral("Reference"));
    QVERIFY(link.charFormat().isAnchor());
    QCOMPARE(link.charFormat().foreground().color(), live->palette().color(QPalette::Link));
    QVERIFY(link.charFormat().foreground().color() != lightLink);
    QCOMPARE(live->document()->find(QStringLiteral("sample")).blockFormat().background().color(),
             QColor(dark.pageBackground));
    QCOMPARE(editor->markdown(), edited);
    QVERIFY(editor->document()->isModified());
    QVERIFY(themes.setTheme(darkeye::ThemeId::Purple));
    QCOMPARE(page.palette().color(QPalette::Window), QColor(themes.currentTokens().pageBackground));
    QCOMPARE(live->palette().color(QPalette::Base), QColor(themes.currentTokens().inputBackground));
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
}

void AvPageTest::scrollsInsideChamferedDocumentPanel()
{
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("scroll.md")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(QByteArray("Text that scrolls past the top of the editor.\n\n").repeated(100)) > 0);
    file.close();

    darkeye::myads::WorkspaceWidget workspace;
    darkeye::myads::bindDarkeyeTheme(&workspace, &themes);
    auto *pane = workspace.rootPane();
    QVERIFY(pane->addContent("plain", "Other", new QWidget));
    auto &page = *new darkeye::AvPage(directory.path(), themes);
    QVERIFY(pane->addContent("wiki", "Wiki", &page));
    workspace.resize(800, 480);
    page.initialize();
    workspace.show();
    auto *tree = page.findChild<mdedit::ProjectFileTree *>();
    auto *editor = page.findChild<MarkdownEditorWidget *>();
    QVERIFY(tree);
    QVERIFY(editor);
    auto *live = editor->findChild<QTextBrowser *>(QStringLiteral("markdownPreview"));
    QVERIFY(live);
    QTRY_COMPARE(tree->fileModel()->rowCount(tree->rootIndex()), 1);
    tree->clicked(tree->fileModel()->index(0, 0, tree->rootIndex()));
    auto *scrollBar = live->verticalScrollBar();
    QTRY_VERIFY(scrollBar->maximum() > 2);
    scrollBar->setValue(scrollBar->maximum() / 2);
    QCoreApplication::processEvents();

    QVERIFY(scrollBar->value() > 0);
    QVERIFY(!editor->graphicsEffect());
    QVERIFY(!live->graphicsEffect());

    auto *splitter = page.findChild<QSplitter *>(QStringLiteral("AvWikiSplitter"));
    QVERIFY(splitter);
    QCOMPARE(splitter->geometry(), page.rect());
    auto *handle = splitter->handle(1);
    QVERIFY(handle);
    QCOMPARE(handle->width(), 5);
    const auto tokens = themes.currentTokens();
    for (const auto index : {0, 1}) {
        auto *panel = splitter->widget(index);
        QImage frame(panel->size(), QImage::Format_ARGB32_Premultiplied);
        frame.fill(Qt::transparent);
        panel->render(&frame, {}, {}, QWidget::DrawChildren);
        for (const auto &corner : {frame.rect().topLeft(), frame.rect().topRight(),
                                   frame.rect().bottomLeft(), frame.rect().bottomRight()})
            QCOMPARE(frame.pixelColor(corner).alpha(), 0);
        QCOMPARE(frame.pixelColor(frame.width() / 2, 0), QColor(tokens.borderDivider));
        QCOMPARE(frame.pixelColor(frame.width() / 2, 3), QColor(tokens.inputBackground));
    }

    QImage renderedPage(page.size(), QImage::Format_ARGB32_Premultiplied);
    page.render(&renderedPage);
    const QPoint dividerCenter = handle->mapTo(&page, handle->rect().center());
    const auto verifyDividerColor = [&](const darkeye::ThemeTokens &currentTokens) {
        const auto dockTheme = darkeye::myads::dockThemeFromTokens(currentTokens);
        QImage pixel(1, 1, QImage::Format_ARGB32_Premultiplied);
        pixel.fill(dockTheme.background);
        QPainter painter(&pixel);
        painter.fillRect(pixel.rect(), dockTheme.splitterLine());
        painter.end();
        const QColor expected = pixel.pixelColor(0, 0);
        const QColor actual = renderedPage.pixelColor(dividerCenter);
        QVERIFY(qAbs(actual.red() - expected.red()) <= 1);
        QVERIFY(qAbs(actual.green() - expected.green()) <= 1);
        QVERIFY(qAbs(actual.blue() - expected.blue()) <= 1);
    };
    verifyDividerColor(tokens);
    const QRect bounds = page.rect();
    for (const auto &corner : {bounds.topLeft(), bounds.topRight(),
                               bounds.bottomLeft(), bounds.bottomRight()})
        QCOMPARE(renderedPage.pixelColor(corner), QColor(tokens.pageBackground));

    auto *bar = pane->findChild<QTabBar *>();
    QVERIFY(bar);
    const auto verifyTabConnection = [bar](const QColor &expected) {
        const auto image = bar->grab().toImage();
        const QRect tab = bar->tabRect(bar->currentIndex());
        for (int y = tab.bottom() - 2; y < bar->height(); ++y)
            QCOMPARE(image.pixelColor(QPoint(tab.center().x(), y) * image.devicePixelRatio()), expected);
    };
    verifyTabConnection(QColor(tokens.pageBackground));
    QVERIFY(themes.setTheme(darkeye::ThemeId::Dark));
    const auto dark = themes.currentTokens();
    verifyTabConnection(QColor(dark.pageBackground));
    page.render(&renderedPage);
    verifyDividerColor(dark);
    QCOMPARE(renderedPage.pixelColor(bounds.topLeft()), QColor(dark.pageBackground));
    const QRect viewport = tree->viewport()->rect();
    const QPoint treeBackground(viewport.center().x(), viewport.bottom() - 2);
    QCOMPARE(renderedPage.pixelColor(tree->viewport()->mapTo(&page, treeBackground)),
             QColor(dark.inputBackground));
    QVERIFY(pane->setCurrentContentId("plain"));
    verifyTabConnection(QColor(dark.pageBackground));
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));

    QVERIFY(pane->setCurrentContentId("wiki"));
    const int originalWidth = splitter->widget(0)->width();
    const QPoint press = handle->rect().center();
    const QPoint offset(24, 0);
    QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, press);
    QMouseEvent move(QEvent::MouseMove, press + offset, handle->mapToGlobal(press) + offset,
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(handle, &move);
    QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, press);
    QCOMPARE(splitter->widget(0)->width(), originalWidth + offset.x());
}

DARKEYE_TEST_MAIN(AvPageTest, QApplication)
#include "AvPageTest.moc"
