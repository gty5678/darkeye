#pragma once

#include "darkeye_ui/base/LazyWidget.h"

#include "database/repositories/ReferenceRepository.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidgetItem;
class QTimer;

namespace darkeye
{

namespace myads { class WorkspaceWidget; }
namespace settings { class Paths; }

class ColorPicker;
class ThemeService;
class TokenTableWidget;
class TagDisplayPreview;
class WorkTagSelector;

class TagManagementWidget final : public LazyWidget
{
    Q_OBJECT

public:
    explicit TagManagementWidget(QSqlDatabase database, ThemeService &themes,
                                 const settings::Paths &paths, QWidget *parent = nullptr);
    ~TagManagementWidget() override;

    void refresh();
    void refreshTagTypes();
    void openTag(qint64 tagId);
    [[nodiscard]] bool hasEditConflict() const noexcept { return m_editConflict; }
    [[nodiscard]] qint64 conflictTargetId() const noexcept { return m_conflictTargetId; }
    void reloadConflictedTag();

signals:
    void tagsChanged();
    void tagTypesChanged();

private:
    void lazyLoad() override;
    void buildUi();
    void saveWorkspaceLayout();
    void selectTag(qint64 tagId);
    void beginNewTag();
    void saveCurrent();
    void removeCurrent();
    void changeSelectedColors();
    void redirectSelectedTags();
    void updateSelectionState();
    void updatePreview();
    void updateConflictUi();
    void clearConflict();
    [[nodiscard]] bool editorDirty() const;
    [[nodiscard]] bool hasRecord(qint64 tagId) const;
    [[nodiscard]] QList<qint64> resolveSelection(const QList<qint64> &ids) const;
    static bool sameTagRecord(const TagRecord &left, const TagRecord &right);
    QTableWidgetItem *appendAlias(const QString &name = {}, const QString &language = {});
    [[nodiscard]] QList<qint64> selectedTagIds() const;
    [[nodiscard]] TagRecord editorRecord() const;

    QSqlDatabase m_database;
    ReferenceRepository m_repository;
    ThemeService &m_themes;
    QString m_workspaceLayoutPath;
    myads::WorkspaceWidget *m_workspace = nullptr;
    QTimer *m_workspaceSaveTimer = nullptr;
    QList<TagRecord> m_records;
    qint64 m_currentId = 0;
    bool m_refreshing = false;
    bool m_loadingForm = false;
    bool m_editConflict = false;
    qint64 m_conflictTargetId = 0;
    TagRecord m_formBaseline;
    QPushButton *m_reloadButton = nullptr;
    WorkTagSelector *m_tagSelector = nullptr;
    QWidget *m_editorPanel = nullptr;
    QWidget *m_aliasEditor = nullptr;
    QLabel *m_editHint = nullptr;
    QPushButton *m_saveButton = nullptr;
    QPushButton *m_removeButton = nullptr;
    QLineEdit *m_name = nullptr;
    QComboBox *m_nameLanguage = nullptr;
    QComboBox *m_type = nullptr;
    ColorPicker *m_color = nullptr;
    QLineEdit *m_detail = nullptr;
    TokenTableWidget *m_aliases = nullptr;
    TagDisplayPreview *m_preview = nullptr;
    QLabel *m_batchStatus = nullptr;
    QPushButton *m_changeColorButton = nullptr;
    QPushButton *m_redirectButton = nullptr;
    ColorPicker *m_multiSelectColor = nullptr;
};

class TagTypeManagementWidget final : public QWidget
{
    Q_OBJECT

public:
    explicit TagTypeManagementWidget(QSqlDatabase database, ThemeService &themes,
                                     QWidget *parent = nullptr);

    void refresh();

signals:
    void typesChanged();

private:
    void selectRow(int row);
    void beginNewType();
    void saveCurrent();
    void removeCurrent();
    void moveCurrent(int offset);
    void moveRow(int sourceRow, int destinationRow);

    ReferenceRepository m_repository;
    ThemeService &m_themes;
    QList<TagTypeRecord> m_records;
    qint64 m_currentId = 0;
    TokenTableWidget *m_table = nullptr;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_japaneseName = nullptr;
    QLineEdit *m_traditionalChineseName = nullptr;
    QLineEdit *m_koreanName = nullptr;
};

} // namespace darkeye
