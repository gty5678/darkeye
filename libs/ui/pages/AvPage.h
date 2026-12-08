#pragma once

#include "darkeye_ui/base/LazyWidget.h"
#include "domain/Person.h"

#include <QSqlDatabase>
#include <QByteArray>
#include <QString>

class QLabel;
class QFileSystemWatcher;
class MarkdownEditorWidget;
class QSplitter;
class QTimer;

namespace mdedit { class ProjectFileTree; class ProjectFilesPanel; }

namespace darkeye
{

class ThemeService;
class WikiImagePreview;

class AvPage final : public LazyWidget
{
    Q_OBJECT

public:
    enum class Mode { Wiki, Help };
    explicit AvPage(QWidget *parent = nullptr);
    explicit AvPage(QString wikiDirectory, QWidget *parent = nullptr);
    AvPage(QString wikiDirectory, ThemeService &themes, QWidget *parent = nullptr);
    AvPage(QString directory, ThemeService &themes, Mode mode, QWidget *parent = nullptr);
    AvPage(QString wikiDirectory, ThemeService &themes, QSqlDatabase database, QWidget *parent = nullptr);

signals:
    void workRequested(qint64 workId);
    void personRequested(darkeye::PersonKind kind, qint64 personId);

private:
    void paintEvent(QPaintEvent *event) override;
    void lazyLoad() override;
    void registerWorkLinks();
    void registerPersonLinks(PersonKind kind);
    void applyTheme();
    [[nodiscard]] QString resolveWikiDirectory() const;
    void openDocument(const QString &filePath);
    void openImage(const QString &filePath);
    void createDocument(const QString &filePath);
    void closeDocument();
    bool loadEditor(const QString &filePath);
    void watchOpenDocument();
    void refreshOpenDocument();
    void displayMarkdown(const QString &filePath, const QByteArray &contents);
    bool autoSave();

    QString m_requestedWikiDirectory;
    QString m_wikiDirectory;
    QString m_currentPath;
    QByteArray m_diskContents;
    Mode m_mode = Mode::Wiki;
    mdedit::ProjectFileTree *m_tree = nullptr;
    mdedit::ProjectFilesPanel *m_filesPanel = nullptr;
    QSplitter *m_splitter = nullptr;
    QWidget *m_filesFrame = nullptr;
    MarkdownEditorWidget *m_editor = nullptr;
    WikiImagePreview *m_imagePreview = nullptr;
    QWidget *m_documentPanel = nullptr;
    QLabel *m_emptyMessage = nullptr;
    QTimer *m_saveTimer = nullptr;
    QFileSystemWatcher *m_documentWatcher = nullptr;
    ThemeService *m_themes = nullptr;
    QSqlDatabase m_database;
};

} // namespace darkeye
