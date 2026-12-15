#include "ui/pages/AvPage.h"

#include "database/repositories/PersonRepository.h"
#include "database/repositories/WorkRepository.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/IconProvider.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "editor/markdown_editor_widget.h"
#include "editor/project_file_tree.h"
#include "editor/project_files_panel.h"
#include "settings/Paths.h"
#include "settings/Settings.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "utils/Documentation.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFileSystemWatcher>
#include <QImageReader>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QSaveFile>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <utility>
#include <optional>

namespace darkeye
{
class WikiImagePreview final : public QWidget
{
public:
    using QWidget::QWidget;

    void setImage(QImage image)
    {
        m_image = std::move(image);
        setProperty("previewImage", m_image);
        setVisible(!m_image.isNull());
        update();
    }

    bool hasImage() const { return !m_image.isNull(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const QSize fitted = m_image.size().scaled(size(), Qt::KeepAspectRatio);
        QRect target(QPoint{}, fitted);
        target.moveCenter(rect().center());
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target, m_image);
    }

private:
    QImage m_image;
};

namespace
{
constexpr int wikiCorner = 6;
const auto workLinkPrefix = QStringLiteral("work:");

WikiLinkTarget workLink(const QString &serial, const QString &title)
{
    return {workLinkPrefix + serial,
            title.isEmpty() ? serial : title,
            title.isEmpty() ? QString{} : serial,
            QCoreApplication::translate("Darkeye", "作品")};
}

class WikiPanel final : public QWidget
{
public:
    WikiPanel(QPalette::ColorRole fillRole, QWidget *parent)
        : QWidget(parent), m_fillRole(fillRole)
    {
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(palette().color(QPalette::Mid));
        painter.setBrush(palette().color(m_fillRole));
        painter.drawPath(chamferPath(QRectF(rect()).adjusted(.5, .5, -.5, -.5), wikiCorner));
    }

private:
    QPalette::ColorRole m_fillRole;
};

QString normalizedPath(const QString &path)
{
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

std::optional<QByteArray> readMarkdownFile(const QString &path, QString *error = nullptr)
{
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray contents = file.readAll();
        if (file.error() == QFileDevice::NoError) {
            if (contents.isValidUtf8()) return contents;
            if (error) *error = QCoreApplication::translate("Darkeye", "文件不是有效的 UTF-8 文本");
            return std::nullopt;
        }
    }
    if (error) *error = file.errorString();
    return std::nullopt;
}

QIcon wikiProjectIcon(mdedit::ProjectIcon icon, const std::optional<QPalette> &palette)
{
    using mdedit::ProjectIcon;
    QString name;
    switch (icon) {
    case ProjectIcon::File: name = QStringLiteral("file"); break;
    case ProjectIcon::AddFile: name = QStringLiteral("file_plus"); break;
    case ProjectIcon::AddFolder: name = QStringLiteral("folder_plus"); break;
    case ProjectIcon::Collapse: name = QStringLiteral("chevrons_down_up"); break;
    case ProjectIcon::Folder:
        return mdedit::projectIcon(icon, palette);
    }
    const QColor color = palette ? palette->color(QPalette::Text)
        : QColor(icon == ProjectIcon::File ? "#7957a0" : "#644485");
    return IconProvider::builtIn(name, QSize(16, 16), color);
}
} // namespace

AvPage::AvPage(QWidget *parent) : AvPage({}, parent)
{
}

AvPage::AvPage(QString wikiDirectory, QWidget *parent)
    : LazyWidget(parent), m_requestedWikiDirectory(std::move(wikiDirectory))
{
}

AvPage::AvPage(QString wikiDirectory, ThemeService &themes, QWidget *parent)
    : AvPage(std::move(wikiDirectory), parent)
{
    m_themes = &themes;
}

AvPage::AvPage(QString directory, ThemeService &themes, Mode mode, QWidget *parent)
    : AvPage(std::move(directory), themes, parent)
{
    m_mode = mode;
}

AvPage::AvPage(QString wikiDirectory, ThemeService &themes, QSqlDatabase database, QWidget *parent)
    : AvPage(std::move(wikiDirectory), themes, parent)
{
    m_database = std::move(database);
}

void AvPage::registerWorkLinks()
{
    m_editor->registerWikiLinkProvider(QStringLiteral("work"), {
        .search = [this](const QString &keyword, const WikiLinkContext &) {
            WorkSearch search;
            search.keyword = keyword;
            QList<WikiLinkTarget> targets;
            QSet<QString> serials;
            const QString locale = settings::activeInterfaceLocale();
            for (const auto &work : WorkRepository(m_database).search(search)) {
                if (work.serialNumber.isEmpty() || serials.contains(work.serialNumber)) continue;
                serials.insert(work.serialNumber);
                targets.append(workLink(work.serialNumber, work.titleForLocale(locale)));
            }
            return targets;
        },
        .resolve = [this](const QString &reference, const WikiLinkContext &) -> QList<WikiLinkTarget> {
            const QString serial = reference.startsWith(workLinkPrefix)
                ? reference.sliced(workLinkPrefix.size()).trimmed() : reference.trimmed();
            if (serial.isEmpty()) return {};
            const WorkRepository works(m_database);
            const auto id = works.findIdBySerial(serial);
            if (!id) return {};
            const auto work = works.findById(*id);
            if (!work || work->deleted) return {};
            return {workLink(work->serialNumber, work->titleForLocale(settings::activeInterfaceLocale()))};
        },
        .activate = [this](const WikiLinkTarget &target, const WikiLinkContext &) {
            const auto id = WorkRepository(m_database).findIdBySerial(target.reference.sliced(workLinkPrefix.size()));
            if (id) emit workRequested(*id);
        },
        .resolvesUnqualified = true,
    });
}

void AvPage::registerPersonLinks(PersonKind kind)
{
    const bool actress = kind == PersonKind::Actress;
    const QString prefix = actress ? QStringLiteral("actress") : QStringLiteral("actor");
    const auto targetFor = [prefix, actress](const PersonSummary &person) -> WikiLinkTarget {
        const QString type = actress ? QCoreApplication::translate("Darkeye", "女演员")
                                     : QCoreApplication::translate("Darkeye", "男演员");
        return {prefix + u':' + QString::number(person.id), person.name,
                person.alternateNames.join(QStringLiteral(" / ")), type};
    };
    m_editor->registerWikiLinkProvider(prefix, {
        .search = [this, kind, targetFor](const QString &keyword, const WikiLinkContext &) {
            PersonSearch search;
            search.kind = kind;
            search.name = keyword;
            search.limit = 20;
            search.interfaceLocale = settings::activeInterfaceLocale();
            QList<WikiLinkTarget> targets;
            for (const auto &person : PersonRepository(m_database).search(search))
                targets.append(targetFor(person));
            return targets;
        },
        .resolve = [this, kind, targetFor](const QString &reference, const WikiLinkContext &) -> QList<WikiLinkTarget> {
            PersonSearch search;
            search.kind = kind;
            search.interfaceLocale = settings::activeInterfaceLocale();
            if (reference.contains(u':')) {
                const qint64 id = reference.section(u':', 1).toLongLong();
                if (id <= 0) return {};
                search.includedIds = {id};
                search.restrictToIncludedIds = true;
                search.limit = 1;
            } else {
                search.name = reference.trimmed();
                if (search.name.isEmpty()) return {};
                search.exactName = true;
            }
            QList<WikiLinkTarget> targets;
            for (const auto &person : PersonRepository(m_database).search(search))
                targets.append(targetFor(person));
            return targets;
        },
        .activate = [this, kind](const WikiLinkTarget &target, const WikiLinkContext &) {
            emit personRequested(kind, target.reference.section(u':', 1).toLongLong());
        },
        .resolvesUnqualified = true,
    });
}

void AvPage::paintEvent(QPaintEvent *event)
{
    if (m_themes) {
        // The workspace stylesheet supplies a default background for docked pages.
        QPainter painter(this);
        painter.fillRect(event->rect(), palette().brush(QPalette::Window));
    }
}

void AvPage::lazyLoad()
{
    const bool help = m_mode == Mode::Help;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *splitter = m_splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setObjectName(QStringLiteral("AvWikiSplitter"));
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(5);

    m_filesFrame = new WikiPanel(QPalette::AlternateBase, splitter);
    auto *filesLayout = new QVBoxLayout(m_filesFrame);
    filesLayout->setContentsMargins(wikiCorner, wikiCorner, wikiCorner, wikiCorner);
    m_filesPanel = new mdedit::ProjectFilesPanel(m_filesFrame, wikiProjectIcon);
    filesLayout->addWidget(m_filesPanel);
    m_tree = m_filesPanel->tree();
    m_tree->setShowAllFiles(true);

    m_documentPanel = new WikiPanel(QPalette::Base, splitter);
    auto *contentLayout = new QVBoxLayout(m_documentPanel);
    // Keep the scrolling viewport inside the frame's diagonals.
    contentLayout->setContentsMargins(wikiCorner, wikiCorner, wikiCorner, wikiCorner);

    m_editor = new MarkdownEditorWidget(m_documentPanel);
    if (m_database.isOpen()) {
        registerWorkLinks();
        registerPersonLinks(PersonKind::Actress);
        registerPersonLinks(PersonKind::Actor);
    }
    m_editor->setObjectName(QStringLiteral("AvWikiEditor"));
    m_editor->enableOutline();
    m_editor->applyBaseFontSize(13);
    m_editor->setLiveMode(true);
    m_editor->liveModeAction()->setEnabled(false);
    m_editor->hide();
    contentLayout->addWidget(m_editor, 1);

    m_imagePreview = new WikiImagePreview(m_documentPanel);
    m_imagePreview->setObjectName(QStringLiteral("AvWikiImagePreview"));
    m_imagePreview->hide();
    contentLayout->addWidget(m_imagePreview, 1);

    m_emptyMessage = new QLabel(m_documentPanel);
    m_emptyMessage->setAlignment(Qt::AlignCenter);
    m_emptyMessage->setWordWrap(true);
    contentLayout->addWidget(m_emptyMessage, 1);

    splitter->addWidget(m_filesFrame);
    splitter->addWidget(m_documentPanel);
    splitter->setStretchFactor(1, 1);
    layout->addWidget(splitter);

    connect(m_tree, &mdedit::ProjectFileTree::documentActivated, this, &AvPage::openDocument);
    connect(m_tree, &mdedit::ProjectFileTree::attachmentActivated, this, &AvPage::openImage);
    connect(m_filesPanel, &mdedit::ProjectFilesPanel::createFileRequested, this, &AvPage::createDocument);
    m_filesPanel->setBeforeEntryChange([this](const QString &entry) {
        return !mdedit::pathIsWithin(m_currentPath, entry) || autoSave();
    });
    connect(m_filesPanel, &mdedit::ProjectFilesPanel::entryChanged, this,
            [this](const QString &source, const QString &destination) {
        if (!mdedit::pathIsWithin(m_currentPath, source)) return;
        if (destination.isEmpty())
        {
            closeDocument();
            return;
        }
        m_currentPath = mdedit::relocatedPath(m_currentPath, source, destination);
        if (!m_imagePreview->hasImage())
            m_editor->setBaseUrl(QUrl::fromLocalFile(QFileInfo(m_currentPath).absolutePath() + '/'));
        watchOpenDocument();
        m_tree->selectFile(m_currentPath);
    });
    connect(m_editor, &MarkdownEditorWidget::fileLinkActivated, this, &AvPage::openDocument);
    connect(m_tree->fileModel(), &QFileSystemModel::rowsInserted, this, [this] {
        if (!m_currentPath.isEmpty() && !m_tree->currentIndex().isValid())
            m_tree->selectFile(m_currentPath);
    });
    connect(m_tree->fileModel(), &QFileSystemModel::rowsRemoved, this, [this] {
        if (m_currentPath.isEmpty() || QFileInfo::exists(m_currentPath)
            || (!m_imagePreview->hasImage() && m_editor->document()->isModified())) return;
        closeDocument();
    }, Qt::QueuedConnection);

    connect(m_editor, &MarkdownEditorWidget::textChanged, this, [this] {
        m_saveTimer->start(1500);
    });

    m_saveTimer = new QTimer(this);
    m_saveTimer->setSingleShot(true);
    connect(m_saveTimer, &QTimer::timeout, this, [this] {
        if (m_editor->document()->isModified()) autoSave();
        else refreshOpenDocument();
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &AvPage::autoSave);
    m_documentWatcher = new QFileSystemWatcher(this);
    connect(m_documentWatcher, &QFileSystemWatcher::fileChanged, this, &AvPage::refreshOpenDocument);
    connect(m_documentWatcher, &QFileSystemWatcher::directoryChanged, this, &AvPage::refreshOpenDocument);

    m_wikiDirectory = resolveWikiDirectory();
    m_editor->setProjectRoot(m_wikiDirectory);
    const bool exists = QFileInfo(m_wikiDirectory).isDir();
    if (exists)
        m_tree->setDirectory(m_wikiDirectory);
    m_filesFrame->setVisible(exists);
    m_emptyMessage->setTextFormat(Qt::PlainText);
    m_emptyMessage->setText(exists ? QCoreApplication::translate("Darkeye", "请选择文档或图片")
        : (help ? QCoreApplication::translate("Darkeye", "未找到帮助文档：%1")
                : QCoreApplication::translate("Darkeye", "未找到知识库目录：%1")).arg(m_wikiDirectory));
    if (m_themes)
    {
        connect(m_themes, &ThemeService::themeChanged, this, &AvPage::applyTheme);
        applyTheme();
    }
    if (help && exists) {
        const QDir docs(m_wikiDirectory);
        const QString startPage = docs.filePath(utils::documentationLocale() + QStringLiteral("/usage.md"));
        openDocument(QFileInfo::exists(startPage) ? startPage : docs.filePath(QStringLiteral("zh/usage.md")));
    }
}

void AvPage::applyTheme()
{
    const auto tokens = m_themes->currentTokens();
    const QColor pageBackground(tokens.pageBackground);
    const QColor inputBackground(tokens.inputBackground);
    const QColor text(tokens.text);
    const QColor primary(tokens.primary);
    const auto mix = [](const QColor &from, const QColor &to, double weight) {
        return QColor::fromRgbF(from.redF() * (1 - weight) + to.redF() * weight,
                                from.greenF() * (1 - weight) + to.greenF() * weight,
                                from.blueF() * (1 - weight) + to.blueF() * weight);
    };
    const auto dockTheme = myads::dockThemeFromTokens(tokens);
    const QColor line = dockTheme.splitterLine();
    const QColor dividerColor = mix(dockTheme.background, line, line.alphaF());
    m_splitter->setStyleSheet(QStringLiteral(
        "QSplitter#AvWikiSplitter::handle:horizontal:!hover:!pressed { background-color: %1; }")
        .arg(dividerColor.name()));

    QPalette pagePalette = palette();
    pagePalette.setColor(QPalette::Window, pageBackground);
    setPalette(pagePalette);

    QPalette themed = pagePalette;
    themed.setColor(QPalette::WindowText, text);
    themed.setColor(QPalette::Base, inputBackground);
    themed.setColor(QPalette::AlternateBase, pageBackground);
    themed.setColor(QPalette::Button, inputBackground);
    themed.setColor(QPalette::ButtonText, text);
    themed.setColor(QPalette::Text, text);
    themed.setColor(QPalette::Mid, QColor(tokens.borderDivider));
    themed.setColor(QPalette::Link, mix(primary, text, 0.45));
    themed.setColor(QPalette::Highlight, mix(inputBackground, primary, 0.32));
    themed.setColor(QPalette::HighlightedText, text);
    themed.setColor(QPalette::Light, mix(inputBackground, QColor(tokens.warning), 0.26));
    m_documentPanel->setPalette(themed);

    QPalette filesPalette = themed;
    filesPalette.setColor(QPalette::AlternateBase, inputBackground);
    // The file tree uses Button for row hover, and the toolbar uses it for buttons.
    filesPalette.setColor(QPalette::Button, pageBackground);
    m_filesFrame->setPalette(filesPalette);
    m_filesPanel->setThemePalette(filesPalette);

    // MdEdit uses the Button role for code block backgrounds.
    themed.setColor(QPalette::Button, pageBackground);
    m_editor->setThemePalette(themed);
    m_editor->setOutlineDividerColors(dockTheme.background, line, dockTheme.primary, dockTheme.primaryHover);
}

QString AvPage::resolveWikiDirectory() const
{
    if (!m_requestedWikiDirectory.trimmed().isEmpty())
        return normalizedPath(m_requestedWikiDirectory);

    return normalizedPath(settings::Paths().wikiDirectory());
}

void AvPage::openDocument(const QString &filePath)
{
    const QString path = normalizedPath(filePath);
    if (path == m_currentPath && !m_imagePreview->hasImage()) {
        refreshOpenDocument();
        return;
    }

    const QFileInfo file(path);
    const QString suffix = file.suffix();
    const QString canonicalRoot = QFileInfo(m_wikiDirectory).canonicalFilePath();
    if (!file.isFile() || !mdedit::pathIsWithin(file.canonicalFilePath(), canonicalRoot)
        || (suffix.compare(QStringLiteral("md"), Qt::CaseInsensitive) != 0
            && suffix.compare(QStringLiteral("markdown"), Qt::CaseInsensitive) != 0)
        || !autoSave() || !loadEditor(path))
    {
        m_tree->selectFile(m_currentPath);
        return;
    }

    m_currentPath = path;
    m_emptyMessage->hide();
    m_imagePreview->setImage({});
    watchOpenDocument();
    m_editor->show();
    m_tree->selectFile(path);
}

void AvPage::openImage(const QString &filePath)
{
    const QString path = normalizedPath(filePath);
    const QFileInfo file(path);
    const QString canonicalRoot = QFileInfo(m_wikiDirectory).canonicalFilePath();
    if (!file.isFile() || !mdedit::pathIsWithin(file.canonicalFilePath(), canonicalRoot)) return;

    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull())
    {
        if (QImageReader::supportedImageFormats().contains(file.suffix().toLower().toLatin1()))
            Toast::showError(window(), QCoreApplication::translate("Darkeye", "无法读取图片：%1").arg(file.fileName()));
        m_tree->selectFile(m_currentPath);
        return;
    }
    if (!autoSave())
    {
        m_tree->selectFile(m_currentPath);
        return;
    }

    m_currentPath = path;
    m_emptyMessage->hide();
    m_editor->hide();
    m_imagePreview->setImage(std::move(image));
    watchOpenDocument();
    m_tree->selectFile(path);
}

void AvPage::createDocument(const QString &filePath)
{
    if (!autoSave()) return;
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
    {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "无法新建文件：%1").arg(file.errorString()));
        return;
    }
    file.close();
    openDocument(filePath);
}

void AvPage::closeDocument()
{
    m_currentPath.clear();
    m_diskContents.clear();
    watchOpenDocument();
    m_tree->selectFile({});
    m_editor->hide();
    m_imagePreview->setImage({});
    m_emptyMessage->show();
}

bool AvPage::loadEditor(const QString &filePath)
{
    QString error;
    const auto contents = readMarkdownFile(filePath, &error);
    if (!contents)
    {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "读取失败：%1").arg(error));
        return false;
    }
    displayMarkdown(filePath, *contents);
    return true;
}

void AvPage::displayMarkdown(const QString &filePath, const QByteArray &contents)
{
    m_diskContents = contents;
    const QSignalBlocker blocker(m_editor);
    m_editor->setMarkdown(QString::fromUtf8(contents),
                          QUrl::fromLocalFile(QFileInfo(filePath).absolutePath() + '/'));
}

void AvPage::watchOpenDocument()
{
    QString file;
    QString directory;
    if (!m_currentPath.isEmpty() && !m_imagePreview->hasImage()) {
        const QFileInfo info(m_currentPath);
        directory = info.absolutePath();
        if (info.isFile()) file = m_currentPath;
    }
    const auto updateWatch = [this](const QStringList &paths, const QString &wanted) {
        for (const QString &path : paths)
            if (path != wanted) m_documentWatcher->removePath(path);
        if (!wanted.isEmpty() && !paths.contains(wanted)) m_documentWatcher->addPath(wanted);
    };
    updateWatch(m_documentWatcher->files(), file);
    // The parent watch catches replacements made by editors that save atomically.
    updateWatch(m_documentWatcher->directories(), directory);
}

void AvPage::refreshOpenDocument()
{
    watchOpenDocument();
    if (m_currentPath.isEmpty() || m_imagePreview->hasImage() || m_editor->document()->isModified()) return;
    if (!mdedit::pathIsWithin(QFileInfo(m_currentPath).canonicalFilePath(),
                              QFileInfo(m_wikiDirectory).canonicalFilePath())) return;
    const auto contents = readMarkdownFile(m_currentPath);
    if (contents && *contents != m_diskContents) displayMarkdown(m_currentPath, *contents);
}

bool AvPage::autoSave()
{
    if (m_currentPath.isEmpty() || m_imagePreview->hasImage() || !m_editor->document()->isModified()) return true;
    m_saveTimer->stop();
    if (readMarkdownFile(m_currentPath) != std::optional{m_diskContents}) {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "文件已在磁盘上更改，无法自动保存：%1").arg(m_currentPath));
        return false;
    }
    auto contents = m_editor->markdown().toUtf8();
    const auto firstBreak = m_diskContents.indexOf('\r');
    const auto firstLf = m_diskContents.indexOf('\n');
    if (firstBreak >= 0 && (firstLf < 0 || firstBreak < firstLf)) {
        contents.replace("\n", firstLf == firstBreak + 1 ? "\r\n" : "\r");
    }
    if (m_diskContents.startsWith("\xef\xbb\xbf")) contents.prepend("\xef\xbb\xbf");
    QSaveFile file(m_currentPath);
    if (!file.open(QIODevice::WriteOnly)
        || file.write(contents) != contents.size() || !file.commit())
    {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "自动保存失败：%1").arg(file.errorString()));
        return false;
    }
    m_diskContents = contents;
    m_editor->document()->setModified(false);
    return true;
}

} // namespace darkeye
