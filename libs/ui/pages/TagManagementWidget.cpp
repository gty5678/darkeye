#include "ui/pages/TagManagementWidget.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ui/pages/PageScrollArea.h"

#include "darkeye_ui/theme/ThemeService.h"
#include "darkeye_ui/components/ColorPicker.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/components/TokenControls.h"
#include "darkeye_ui/components/TokenViews.h"
#include "ui/components/WorkTagSelector.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "settings/Paths.h"
#include "settings/Settings.h"

#include <QCoreApplication>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace darkeye
{
namespace
{
DesignComboBox *nameLanguageBox(QWidget *parent, const QString &language = {})
{
    auto *box = new DesignComboBox(parent);
    box->addItem(QCoreApplication::translate("Darkeye", "未指定"));
    box->addItem(QStringLiteral("简体中文"), QStringLiteral("zh_CN"));
    box->addItem(QStringLiteral("繁體中文"), QStringLiteral("zh_TW"));
    box->addItem(QStringLiteral("日本語"), QStringLiteral("ja"));
    box->addItem(QStringLiteral("한국어"), QStringLiteral("ko"));
    box->setCurrentIndex(qMax(0, box->findData(language)));
    return box;
}

QList<TagOption> toTagOptions(const QList<TagRecord> &records)
{
    QList<TagOption> options;
    options.reserve(records.size());
    const QString language = settings::activeInterfaceLocale();
    for (const TagRecord &record : records)
    {
        TagOption option;
        option.id = record.id;
        option.name = record.displayName(language);
        option.typeName = record.typeName.isEmpty()
            ? QCoreApplication::translate("Darkeye", "未分类") : record.typeName;
        option.typeId = record.typeId;
        option.color = record.color;
        option.detail = record.detail;
        option.aliases = record.aliases;
        if (option.name != record.name)
        {
            option.aliases.removeAll(option.name);
            option.aliases.append(record.name);
        }
        options.append(option);
    }
    return options;
}
} // namespace

TagManagementWidget::TagManagementWidget(QSqlDatabase database, ThemeService &themes,
                                         const settings::Paths &paths, QWidget *parent)
    : LazyWidget(parent), m_database(std::move(database)), m_repository(m_database), m_themes(themes),
      m_workspaceLayoutPath(paths.tagManagementWorkspaceLayoutFile())
{
}

TagManagementWidget::~TagManagementWidget()
{
    if (m_workspaceSaveTimer && m_workspaceSaveTimer->isActive())
        saveWorkspaceLayout();
}

void TagManagementWidget::lazyLoad()
{
    buildUi();
    refreshTagTypes();
    beginNewTag();
    refresh();
}

void TagManagementWidget::buildUi()
{
    auto *pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    m_workspace = new myads::WorkspaceWidget(this);
    m_workspace->setObjectName(QStringLiteral("tagManagementWorkspace"));
    myads::bindDarkeyeTheme(m_workspace, &m_themes);
    pageLayout->addWidget(m_workspace);

    auto *previewPanel = new QWidget(this);
    auto *previewLayout = new QVBoxLayout(previewPanel);
    m_preview = new TagDisplayPreview(&m_themes, previewPanel);
    previewLayout->addWidget(m_preview);

    auto *detailsPanel = new QWidget(this);
    auto *detailsLayout = new QVBoxLayout(detailsPanel);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    m_editHint = new DesignLabel(QCoreApplication::translate("Darkeye", "选择一个标签即可编辑详情。"), detailsPanel);
    m_editHint->setObjectName(QStringLiteral("TagEditHint"));
    m_editHint->setWordWrap(true);
    m_editHint->setContentsMargins(Spacing::PanelMargin, Spacing::PanelMargin, Spacing::PanelMargin, 0);
    detailsLayout->addWidget(m_editHint);
    auto *editorColumn = new QWidget(detailsPanel);
    m_editorPanel = editorColumn;
    detailsLayout->addWidget(editorColumn, 1);
    auto *editorColumnLayout = new QVBoxLayout(editorColumn);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(Spacing::ColumnGap);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_name = new DesignLineEdit(editorColumn);
    m_nameLanguage = nameLanguageBox(editorColumn);
    m_type = new DesignComboBox(editorColumn);
    m_color = new ColorPicker(QColor(QStringLiteral("#cccccc")), true, ColorPicker::Shape::Octagon,
                              editorColumn);
    m_color->setMaximumHeight(40);
    m_detail = new DesignLineEdit(editorColumn);
    m_detail->setObjectName(QStringLiteral("TagDetailInput"));
    auto *aliasEditor = new QWidget(this);
    m_aliasEditor = aliasEditor;
    auto *aliasLayout = new QVBoxLayout(aliasEditor);
    auto *aliasButtons = new QHBoxLayout;
    auto *addAlias = new IconButton(QStringLiteral("list_plus"), &m_themes, aliasEditor);
    addAlias->setToolTip(QCoreApplication::translate("Darkeye", "添加重定向别名"));
    auto *removeAlias = new IconButton(QStringLiteral("list_x"), &m_themes, aliasEditor);
    removeAlias->setToolTip(QCoreApplication::translate("Darkeye", "删除选中的别名"));
    removeAlias->setEnabled(false);
    aliasButtons->addWidget(addAlias);
    aliasButtons->addWidget(removeAlias);
    aliasButtons->addStretch();
    aliasLayout->addLayout(aliasButtons);
    m_aliases = new TokenTableWidget(aliasEditor);
    m_aliases->setObjectName(QStringLiteral("TagAliasTable"));
    m_aliases->setColumnCount(2);
    m_aliases->setHorizontalHeaderLabels({QCoreApplication::translate("Darkeye", "标签名字"),
                                         QCoreApplication::translate("Darkeye", "名称语言")});
    m_aliases->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_aliases->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_aliases->setSelectionMode(QAbstractItemView::SingleSelection);
    m_aliases->setEditTriggers(QAbstractItemView::DoubleClicked
                              | QAbstractItemView::EditKeyPressed
                              | QAbstractItemView::AnyKeyPressed);
    aliasLayout->addWidget(m_aliases);
    const auto addAliasRow = [this]
    {
        auto *item = appendAlias();
        m_aliases->setCurrentItem(item);
        m_aliases->scrollToBottom();
        m_aliases->editItem(item);
    };
    const auto deleteAlias = [this]
    {
        if (!m_aliases->selectedItems().isEmpty())
        {
            m_aliases->removeRow(m_aliases->currentRow());
            updatePreview();
        }
    };
    connect(addAlias, &QPushButton::clicked, this, addAliasRow);
    connect(removeAlias, &QPushButton::clicked, this, deleteAlias);
    connect(m_aliases, &TokenTableWidget::addRequested, this, addAliasRow);
    connect(m_aliases, &TokenTableWidget::deleteRequested, this, deleteAlias);
    connect(m_aliases, &QTableWidget::itemSelectionChanged, removeAlias,
            [this, removeAlias]
            { removeAlias->setEnabled(!m_aliases->selectedItems().isEmpty()); });
    form->addRow(QCoreApplication::translate("Darkeye", "标签名字"), m_name);
    form->addRow(QCoreApplication::translate("Darkeye", "名称语言"), m_nameLanguage);
    form->addRow(QCoreApplication::translate("Darkeye", "标签类型"), m_type);
    form->addRow(QCoreApplication::translate("Darkeye", "颜色"), m_color);
    form->addRow(QCoreApplication::translate("Darkeye", "细节"), m_detail);
    editorColumnLayout->addLayout(form);

    auto *saveButton = new DesignButton(QCoreApplication::translate("Darkeye", "新建"), editorColumn);
    saveButton->setVariant(QStringLiteral("primary"));
    saveButton->setObjectName(QStringLiteral("TagSaveButton"));
    m_saveButton = saveButton;
    auto *removeButton = new DesignButton(QCoreApplication::translate("Darkeye", "删除"), editorColumn);
    removeButton->setVariant(QStringLiteral("danger"));
    m_removeButton = removeButton;
    auto *reloadButton = new DesignButton(
        QCoreApplication::translate("Darkeye", "重新加载最新数据"), editorColumn);
    reloadButton->setObjectName(QStringLiteral("TagReloadConflictedButton"));
    reloadButton->setVisible(false);
    m_reloadButton = reloadButton;
    auto *editorButtons = new QHBoxLayout;
    editorButtons->addWidget(saveButton);
    editorButtons->addWidget(removeButton);
    editorButtons->addWidget(reloadButton);
    editorButtons->addStretch();
    editorColumnLayout->addLayout(editorButtons);
    editorColumnLayout->addStretch();

    m_tagSelector = new WorkTagSelector({}, &m_themes, this);
    m_tagSelector->setSelectedColumnLayout(WorkTagSelector::SelectedColumnLayout::ThreeColumns);
    m_tagSelector->useResponsiveLayout(400);
    m_tagSelector->setLoader(
        [this]
        {
            QString errorMessage;
            auto records = m_repository.listTags(&errorMessage, settings::activeInterfaceLocale(), true);
            if (!errorMessage.isEmpty())
                Toast::showError(window(), errorMessage, &m_themes);
            else
                m_records = std::move(records);
            return toTagOptions(m_records);
        });
    auto *multiSelectPanel = new QWidget(this);
    auto *multiSelectLayout = new QVBoxLayout(multiSelectPanel);
    m_batchStatus = new DesignLabel({}, multiSelectPanel);
    m_batchStatus->setWordWrap(true);
    multiSelectLayout->addWidget(m_batchStatus);
    auto *colorRow = new QHBoxLayout;
    m_multiSelectColor = new ColorPicker(QColor(QStringLiteral("#cccccc")), true,
                                         ColorPicker::Shape::Octagon, multiSelectPanel);
    m_multiSelectColor->setObjectName(QStringLiteral("TagBatchColorPicker"));
    auto *changeColorButton = new DesignButton(QCoreApplication::translate("Darkeye", "批量改变标签颜色"),
                                               multiSelectPanel);
    changeColorButton->setObjectName(QStringLiteral("TagBatchColorButton"));
    m_changeColorButton = changeColorButton;
    colorRow->addWidget(m_multiSelectColor);
    colorRow->addWidget(changeColorButton);
    colorRow->addStretch();
    auto *redirectButton = new DesignButton(QCoreApplication::translate("Darkeye", "标签重定向（仅两个标签）"),
                                            multiSelectPanel);
    m_redirectButton = redirectButton;
    redirectButton->setToolTip(QCoreApplication::translate("Darkeye", "选择两个标签后，指定保留的标签。"));
    multiSelectLayout->addLayout(colorRow);
    multiSelectLayout->addWidget(redirectButton, 0, Qt::AlignLeft);
    multiSelectLayout->addStretch();

    auto *typeManager = new TagTypeManagementWidget(m_database, m_themes, this);
    connect(typeManager, &TagTypeManagementWidget::typesChanged, this,
            [this] {
                refreshTagTypes();
                refresh();
                emit tagTypesChanged();
            });
    connect(m_tagSelector, &WorkTagSelector::selectionChanged, this,
            &TagManagementWidget::updateSelectionState);
    connect(m_tagSelector, &WorkTagSelector::tagsReloaded, this,
            &TagManagementWidget::updateSelectionState);
    connect(m_name, &QLineEdit::textChanged, this, [this](const QString &name) {
        m_saveButton->setEnabled(!m_editConflict && !name.trimmed().isEmpty());
    });
    connect(saveButton, &QPushButton::clicked, this, &TagManagementWidget::saveCurrent);
    connect(removeButton, &QPushButton::clicked, this, &TagManagementWidget::removeCurrent);
    connect(reloadButton, &QPushButton::clicked, this, &TagManagementWidget::reloadConflictedTag);
    connect(changeColorButton, &QPushButton::clicked, this,
            &TagManagementWidget::changeSelectedColors);
    connect(redirectButton, &QPushButton::clicked, this,
            &TagManagementWidget::redirectSelectedTags);
    connect(m_name, &QLineEdit::textChanged, this, &TagManagementWidget::updatePreview);
    connect(m_nameLanguage, &QComboBox::currentIndexChanged, this, &TagManagementWidget::updatePreview);
    connect(m_aliases, &QTableWidget::itemChanged, this, &TagManagementWidget::updatePreview);
    connect(m_color, &ColorPicker::colorChanged, this, &TagManagementWidget::updatePreview);
    connect(m_detail, &QLineEdit::textChanged, this, &TagManagementWidget::updatePreview);

    const auto panel = [this](const QString &id, const QString &title, QWidget *content) {
        auto *host = new QWidget(this);
        addPageScrollArea(host, content);
        return myads::ContentConfig{.contentId = id, .widget = host, .title = title, .closeable = false};
    };
    const auto tags = panel(QStringLiteral("tags"), QCoreApplication::translate("Darkeye", "标签选择器"), m_tagSelector);
    const auto types = panel(QStringLiteral("types"), QCoreApplication::translate("Darkeye", "标签类型"), typeManager);
    const auto details = panel(QStringLiteral("details"), QCoreApplication::translate("Darkeye", "标签详情"), detailsPanel);
    const auto aliases = panel(QStringLiteral("aliases"), QCoreApplication::translate("Darkeye", "别名"), aliasEditor);
    const auto preview = panel(QStringLiteral("preview"), QCoreApplication::translate("Darkeye", "标签展示"), previewPanel);
    const auto batch = panel(QStringLiteral("batch"), QCoreApplication::translate("Darkeye", "多选操作"), multiSelectPanel);
    const QList<myads::ContentConfig> panels{tags, types, details, aliases, preview, batch};
    const bool restored = QFileInfo::exists(m_workspaceLayoutPath)
        && m_workspace->loadLayout(m_workspaceLayoutPath,
            [&panels](const QJsonObject &descriptor) -> std::optional<myads::ContentConfig> {
                const QString id = descriptor.value(QStringLiteral("content_id")).toString();
                for (const auto &config : panels)
                    if (config.contentId == id)
                        return config;
                return std::nullopt;
            });

    auto *root = m_workspace->rootPane();
    if (restored)
    {
        for (const auto &config : panels)
            if (!m_workspace->findPaneByContentId(config.contentId))
                m_workspace->fillPane(root, config);
    }
    else
    {
        m_workspace->beginLayoutUpdate();
        auto *editor = m_workspace->split(root, myads::Placement::Right, 43);
        auto *previewPane = m_workspace->split(editor, myads::Placement::Bottom, 40);
        auto *batchPane = m_workspace->split(previewPane, myads::Placement::Right, 60);
        m_workspace->endLayoutUpdate();
        m_workspace->fillPane(root, tags);
        m_workspace->fillPane(root, types);
        root->setCurrentContentId(tags.contentId);
        m_workspace->fillPane(editor, details);
        m_workspace->fillPane(editor, aliases);
        editor->setCurrentContentId(details.contentId);
        m_workspace->fillPane(previewPane, preview);
        m_workspace->fillPane(batchPane, batch);
        m_workspace->setActivePane(root);
    }

    m_workspaceSaveTimer = new QTimer(this);
    m_workspaceSaveTimer->setSingleShot(true);
    m_workspaceSaveTimer->setInterval(250);
    connect(m_workspaceSaveTimer, &QTimer::timeout, this, &TagManagementWidget::saveWorkspaceLayout);
    const auto scheduleSave = [this] { m_workspaceSaveTimer->start(); };
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged, this, scheduleSave);
    connect(m_workspace, &myads::WorkspaceWidget::layoutPreferencesChanged, this, scheduleSave);
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged, this, scheduleSave);
}

void TagManagementWidget::saveWorkspaceLayout()
{
    if (!QDir().mkpath(QFileInfo(m_workspaceLayoutPath).absolutePath()))
    {
        qWarning() << "Tag management layout save: cannot create data directory";
        return;
    }
    QString error;
    if (!m_workspace->saveLayout(m_workspaceLayoutPath,
            [](const myads::PaneWidget *, const QString &id) {
                return QJsonObject{{QStringLiteral("content_id"), id}};
            }, {}, &error))
        qWarning() << "Tag management layout save:" << error;
}

bool TagManagementWidget::sameTagRecord(const TagRecord &left, const TagRecord &right)
{
    return left.id == right.id && left.name == right.name && left.typeId == right.typeId
        && left.color == right.color && left.detail == right.detail
        && left.redirectTagId == right.redirectTagId && left.aliases == right.aliases
        && left.nameLanguage == right.nameLanguage
        && left.aliasLanguages == right.aliasLanguages;
}

bool TagManagementWidget::hasRecord(qint64 tagId) const
{
    return std::any_of(m_records.cbegin(), m_records.cend(),
                       [tagId](const TagRecord &record) { return record.id == tagId; });
}

QList<qint64> TagManagementWidget::resolveSelection(const QList<qint64> &ids) const
{
    QList<qint64> resolved;
    for (qint64 id : ids) {
        const auto target = m_repository.resolveTagId(id);
        if (!target || !hasRecord(*target) || resolved.contains(*target))
            continue;
        resolved.append(*target);
    }
    return resolved;
}

bool TagManagementWidget::editorDirty() const
{
    if (m_loadingForm || m_editorPanel == nullptr)
        return false;
    const TagRecord edited = editorRecord();
    if (m_currentId <= 0) {
        return !edited.name.trimmed().isEmpty() || edited.typeId.has_value()
            || edited.detail != m_formBaseline.detail || !edited.aliases.isEmpty()
            || edited.color != QStringLiteral("#cccccc")
            || !edited.nameLanguage.isEmpty();
    }
    return !sameTagRecord(edited, m_formBaseline);
}

void TagManagementWidget::clearConflict()
{
    m_editConflict = false;
    m_conflictTargetId = 0;
    updateConflictUi();
}

void TagManagementWidget::updateConflictUi()
{
    if (m_editHint != nullptr) {
        m_editHint->setProperty("tagEditConflict", m_editConflict);
        if (m_editConflict) {
            m_editHint->setText(QCoreApplication::translate(
                "Darkeye",
                "标签或关联已更改，当前草稿已保留。"
                "保存已禁用，请点击“重新加载最新数据”放弃冲突草稿并载入目标标签。"));
            m_editHint->setVisible(true);
        }
    }
    if (m_reloadButton != nullptr)
        m_reloadButton->setVisible(m_editConflict);
    if (m_saveButton != nullptr) {
        if (m_editConflict) {
            m_saveButton->setEnabled(false);
            m_saveButton->setToolTip(QCoreApplication::translate(
                "Darkeye", "存在标签编辑冲突，请先重新加载最新数据"));
        } else {
            if (m_saveButton->toolTip().contains(QStringLiteral("冲突")))
                m_saveButton->setToolTip({});
            if (m_name != nullptr)
                m_saveButton->setEnabled(!m_name->text().trimmed().isEmpty());
        }
    }
}

void TagManagementWidget::reloadConflictedTag()
{
    if (!m_editConflict)
        return;
    const qint64 targetId = m_conflictTargetId;
    m_editConflict = false;
    m_conflictTargetId = 0;
    if (targetId > 0 && hasRecord(targetId)) {
        if (selectedTagIds() != QList<qint64>{targetId}) {
            const QSignalBlocker blocker(m_tagSelector);
            m_tagSelector->setSelectedIds({targetId});
        }
        m_currentId = 0;
        selectTag(targetId);
        updateSelectionState();
        updateConflictUi();
        return;
    }
    beginNewTag();
    updateSelectionState();
}

void TagManagementWidget::refresh()
{
    if (m_tagSelector == nullptr)
        return;
    const QList<qint64> previousIds = m_tagSelector->selectedIds();
    const qint64 previousCurrent = m_currentId;
    const bool wasDirty = previousCurrent > 0 && editorDirty();
    const TagRecord baseline = m_formBaseline;
    m_refreshing = true;
    m_tagSelector->reloadTags();
    const QList<qint64> resolved = resolveSelection(previousIds);
    {
        const QSignalBlocker blocker(m_tagSelector);
        m_tagSelector->setSelectedIds(resolved);
    }
    m_refreshing = false;

    qint64 effectiveId = resolved.size() == 1 ? resolved.value(0) : 0;
    if (effectiveId <= 0 && previousCurrent > 0)
        effectiveId = m_repository.resolveTagId(previousCurrent).value_or(0);
    const auto fresh = std::find_if(m_records.cbegin(), m_records.cend(),
                                    [effectiveId](const TagRecord &record) {
                                        return record.id == effectiveId;
                                    });
    const bool recordChanged = fresh != m_records.cend()
        ? fresh->editSnapshot != baseline.editSnapshot || !sameTagRecord(*fresh, baseline)
        : (previousCurrent > 0);
    // Batch selection disables the single-tag editor; its retained draft is not
    // a single-tag conflict. Only resolve/flag conflicts while one tag is edited.
    const bool affected = previousIds.size() <= 1
        && (resolved != previousIds || recordChanged);
    if (wasDirty && affected) {
        // Preserve the draft widgets untouched and surface an explicit conflict;
        // saving is disabled so a stale alias set cannot delete a merged alias.
        m_currentId = effectiveId;
        m_editConflict = true;
        m_conflictTargetId = effectiveId;
        updateSelectionState();
        m_editConflict = true;
        m_conflictTargetId = effectiveId;
        updateConflictUi();
        return;
    }
    if (wasDirty) {
        m_currentId = effectiveId;
        updateSelectionState();
        return;
    }
    m_editConflict = false;
    m_conflictTargetId = 0;
    m_currentId = 0;
    updateSelectionState();
    updateConflictUi();
}

void TagManagementWidget::refreshTagTypes()
{
    QComboBox *const typeCombo = m_type;
    if (typeCombo == nullptr)
        return;

    const std::optional<qint64> selected =
        typeCombo->currentData().isValid()
            ? std::optional<qint64>(typeCombo->currentData().toLongLong())
            : std::nullopt;
    QString errorMessage;
    const QList<TagTypeRecord> types = m_repository.listTagTypes(&errorMessage);
    if (!errorMessage.isEmpty())
    {
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    typeCombo->clear();
    typeCombo->addItem(QCoreApplication::translate("Darkeye", "未分类"), QVariant());
    for (const TagTypeRecord &type : types)
        typeCombo->addItem(type.displayName(settings::activeInterfaceLocale()), type.id);
    if (selected.has_value())
    {
        const int index = typeCombo->findData(*selected);
        typeCombo->setCurrentIndex(index >= 0 ? index : 0);
    }
}

void TagManagementWidget::openTag(qint64 tagId)
{
    initialize();
    m_tagSelector->setSelectedIds({tagId});
}

void TagManagementWidget::selectTag(qint64 tagId)
{
    const auto found = std::find_if(
        m_records.cbegin(), m_records.cend(),
        [tagId](const TagRecord &record) { return record.id == tagId; });
    if (found == m_records.cend())
        return;
    const TagRecord record = *found;
    m_loadingForm = true;
    m_currentId = record.id;
    m_name->setText(record.name);
    m_nameLanguage->setCurrentIndex(qMax(0, m_nameLanguage->findData(record.nameLanguage)));
    const int typeIndex = record.typeId.has_value() ? m_type->findData(*record.typeId) : 0;
    m_type->setCurrentIndex(typeIndex >= 0 ? typeIndex : 0);
    m_color->setColor(record.color);
    m_detail->setText(record.detail);
    m_aliases->setRowCount(0);
    for (const QString &alias : record.aliases)
        appendAlias(alias, record.aliasLanguages.value(alias));
    m_formBaseline = record;
    m_loadingForm = false;
    clearConflict();
    updatePreview();
}

void TagManagementWidget::beginNewTag()
{
    m_loadingForm = true;
    m_currentId = 0;
    m_name->clear();
    m_nameLanguage->setCurrentIndex(0);
    m_type->setCurrentIndex(0);
    m_color->setColor(QStringLiteral("#cccccc"));
    m_detail->clear();
    m_aliases->setRowCount(0);
    m_formBaseline = TagRecord{};
    m_loadingForm = false;
    m_saveButton->setEnabled(false);
    clearConflict();
    updatePreview();
}

void TagManagementWidget::saveCurrent()
{
    const auto ids = selectedTagIds();
    if (m_editConflict || ids.size() > 1 || ids.value(0) != m_currentId
        || m_name->text().trimmed().isEmpty())
        return;
    TagRecord record = editorRecord();
    const bool creating = record.id == 0;
    QString errorMessage;
    if (creating)
    {
        const auto id = m_repository.createTag(record, &errorMessage);
        if (!id.has_value())
        {
            Toast::showError(window(), errorMessage, &m_themes);
            return;
        }
        record.id = *id;
    }
    else if (!m_repository.updateTag(record, &errorMessage, &m_formBaseline))
    {
        refresh();
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    refresh();
    if (creating)
        m_tagSelector->setSelectedIds({record.id});
    else if (selectedTagIds() == QList<qint64>{record.id})
        selectTag(record.id);
    emit tagsChanged();
    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "标签已保存"), &m_themes);
}

void TagManagementWidget::removeCurrent()
{
    const qint64 id = m_currentId;
    if (id <= 0 || selectedTagIds() != QList<qint64>{id})
        return;
    if (QMessageBox::question(this, QCoreApplication::translate("Darkeye", "确认删除"),
                              QCoreApplication::translate("Darkeye", "确定删除当前标签及其别名？已被作品使用时会拒绝。")) !=
        QMessageBox::Yes)
        return;
    QString errorMessage;
    if (!m_repository.removeTag(id, &errorMessage, &m_formBaseline))
    {
        refresh();
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    refresh();
    emit tagsChanged();
}

QList<qint64> TagManagementWidget::selectedTagIds() const
{
    return m_tagSelector->selectedIds();
}

void TagManagementWidget::updateSelectionState()
{
    if (m_refreshing)
        return;
    const QList<qint64> ids = selectedTagIds();
    const bool batch = ids.size() > 1;
    m_editorPanel->setEnabled(!batch);
    m_aliasEditor->setEnabled(!batch);
    m_editHint->setVisible(batch || m_editConflict);
    m_preview->setVisible(!batch);
    m_removeButton->setEnabled(ids.size() == 1 && !m_editConflict);
    m_multiSelectColor->setEnabled(batch);
    m_changeColorButton->setEnabled(batch);
    m_redirectButton->setEnabled(ids.size() == 2 && !m_editConflict);
    m_batchStatus->setText(batch
        ? QCoreApplication::translate("Darkeye", "已选标签：%1").arg(ids.size())
        : QCoreApplication::translate("Darkeye", "请至少选择两个标签"));

    if (batch)
        return;
    const qint64 id = ids.value(0);
    if (!m_editConflict) {
        if (id != m_currentId && id > 0)
            selectTag(id);
        else if (id == 0 && m_currentId > 0)
            beginNewTag();
    }
    m_saveButton->setText(ids.isEmpty() ? QCoreApplication::translate("Darkeye", "新建")
                                      : QCoreApplication::translate("Darkeye", "保存修改"));
    updateConflictUi();
}

void TagManagementWidget::changeSelectedColors()
{
    const QList<qint64> ids = selectedTagIds();
    if (ids.size() < 2)
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "请至少选择两个标签"), &m_themes);
        return;
    }
    QString errorMessage;
    const QString color = m_multiSelectColor->color();
    if (!m_repository.updateTagColors(ids, color, &errorMessage))
    {
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    if (ids.contains(m_currentId)) {
        // Only the color was written. Keep all other baseline values for conflict detection.
        m_formBaseline.color = color;
        m_color->setColor(color);
    }
    refresh();
    emit tagsChanged();
    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "标签颜色已更新"), &m_themes);
}

void TagManagementWidget::redirectSelectedTags()
{
    const QList<qint64> ids = selectedTagIds();
    if (ids.size() != 2)
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "请选择两个标签进行重定向"), &m_themes);
        return;
    }
    const auto findRecord = [this](qint64 id) -> const TagRecord *
    {
        const auto found = std::find_if(m_records.cbegin(), m_records.cend(),
                                        [id](const TagRecord &record) { return record.id == id; });
        return found == m_records.cend() ? nullptr : &*found;
    };
    const TagRecord *first = findRecord(ids.at(0));
    const TagRecord *second = findRecord(ids.at(1));
    if (first == nullptr || second == nullptr)
        return;

    QMessageBox choice(this);
    choice.setWindowTitle(QCoreApplication::translate("Darkeye", "选择重定向方向"));
    choice.setText(QCoreApplication::translate("Darkeye", "请选择要保留的标签："));
    auto *keepFirst = choice.addButton(QCoreApplication::translate("Darkeye", "保留 %1").arg(first->name),
                                       QMessageBox::ActionRole);
    auto *keepSecond = choice.addButton(QCoreApplication::translate("Darkeye", "保留 %1").arg(second->name),
                                        QMessageBox::ActionRole);
    choice.addButton(QCoreApplication::translate("Darkeye", "取消"), QMessageBox::RejectRole);
    choice.exec();
    const qint64 targetId = choice.clickedButton() == keepFirst ? ids.at(0)
                          : choice.clickedButton() == keepSecond ? ids.at(1)
                                                                 : 0;
    if (targetId == 0)
        return;
    const qint64 sourceId = targetId == ids.at(0) ? ids.at(1) : ids.at(0);
    if (QMessageBox::question(
            this, QCoreApplication::translate("Darkeye", "确认重定向"),
            QCoreApplication::translate("Darkeye", "来源标签及其别名会指向保留标签，作品关联会自动合并。")) !=
        QMessageBox::Yes)
        return;
    QString errorMessage;
    if (!m_repository.redirectTag(sourceId, targetId, &errorMessage))
    {
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    // The surviving tag now has the merged aliases, so reload its form.
    m_currentId = 0;
    refresh();
    m_tagSelector->setSelectedIds({targetId});
    emit tagsChanged();
    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "标签重定向完成"), &m_themes);
}

void TagManagementWidget::updatePreview()
{
    const auto tag = editorRecord();
    m_preview->setTag(tag.displayName(settings::activeInterfaceLocale()), tag.color, tag.detail);
}

QTableWidgetItem *TagManagementWidget::appendAlias(const QString &name, const QString &language)
{
    const int row = m_aliases->rowCount();
    m_aliases->insertRow(row);
    auto *item = new QTableWidgetItem(name);
    auto *languageBox = nameLanguageBox(m_aliases, language);
    m_aliases->setCellWidget(row, 1, languageBox);
    m_aliases->setItem(row, 0, item);
    connect(languageBox, &QComboBox::currentIndexChanged, this, &TagManagementWidget::updatePreview);
    return item;
}

TagRecord TagManagementWidget::editorRecord() const
{
    TagRecord record;
    for (const TagRecord &candidate : m_records)
    {
        if (candidate.id == m_currentId)
        {
            record = candidate;
            break;
        }
    }
    record.id = m_currentId;
    record.name = m_name->text();
    record.nameLanguage = m_nameLanguage->currentData().toString();
    if (m_type->currentData().isValid())
        record.typeId = m_type->currentData().toLongLong();
    else
        record.typeId.reset();
    record.color = m_color->color();
    record.detail = m_detail->text();
    record.aliases.clear();
    record.aliasLanguages.clear();
    for (int row = 0; row < m_aliases->rowCount(); ++row)
    {
        const auto *item = m_aliases->item(row, 0);
        if (item == nullptr || item->text().trimmed().isEmpty())
            continue;
        const QString alias = item->text().trimmed();
        record.aliases.append(alias);
        const auto *languageBox = qobject_cast<QComboBox *>(m_aliases->cellWidget(row, 1));
        if (languageBox)
            record.aliasLanguages.insert(alias, languageBox->currentData().toString());
    }
    return record;
}

TagTypeManagementWidget::TagTypeManagementWidget(QSqlDatabase database, ThemeService &themes,
                                                 QWidget *parent)
    : QWidget(parent), m_repository(std::move(database)), m_themes(themes)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    setObjectName(QStringLiteral("TagTypeManagementWidget"));
    auto *reorderableTable = new ReorderableTokenTableWidget(this);
    m_table = reorderableTable;
    const QString primaryLabel = QCoreApplication::translate("Darkeye", "主语言（简体中文）");
    const QString japaneseLabel = QStringLiteral("日本語");
    const QString traditionalChineseLabel = QStringLiteral("繁體中文");
    const QString koreanLabel = QStringLiteral("한국어");
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("ID"), QCoreApplication::translate("Darkeye", "顺序"), primaryLabel,
        japaneseLabel, traditionalChineseLabel, koreanLabel});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(reorderableTable, &ReorderableTokenTableWidget::rowsReordered, this,
            &TagTypeManagementWidget::moveRow);
    root->addWidget(m_table, 1);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(Spacing::ColumnGap);
    m_name = new DesignLineEdit(this);
    m_japaneseName = new DesignLineEdit(this);
    m_traditionalChineseName = new DesignLineEdit(this);
    m_koreanName = new DesignLineEdit(this);
    form->addRow(primaryLabel, m_name);
    form->addRow(japaneseLabel, m_japaneseName);
    form->addRow(traditionalChineseLabel, m_traditionalChineseName);
    form->addRow(koreanLabel, m_koreanName);
    root->addLayout(form);
    auto *buttons = new QHBoxLayout;
    const auto iconButton = [this](const QString &icon, const QString &toolTip) {
        auto *button = new IconButton(icon, &m_themes, this);
        button->setToolTip(toolTip);
        return button;
    };
    auto *newButton = iconButton(QStringLiteral("list_plus"), QCoreApplication::translate("Darkeye", "新建"));
    auto *saveButton = iconButton(QStringLiteral("save"), QCoreApplication::translate("Darkeye", "保存"));
    auto *removeButton = iconButton(QStringLiteral("list_x"), QCoreApplication::translate("Darkeye", "删除"));
    auto *upButton = iconButton(QStringLiteral("arrow_up"), QCoreApplication::translate("Darkeye", "上移"));
    auto *downButton = iconButton(QStringLiteral("arrow_down"), QCoreApplication::translate("Darkeye", "下移"));
    for (QPushButton *button : {newButton, saveButton, removeButton, upButton, downButton})
        buttons->addWidget(button);
    buttons->addStretch();
    root->addLayout(buttons);
    connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int) { selectRow(row); });
    const auto addType = [this] {
        beginNewType();
        m_name->setFocus();
    };
    connect(newButton, &QPushButton::clicked, this, addType);
    connect(saveButton, &QPushButton::clicked, this, &TagTypeManagementWidget::saveCurrent);
    connect(removeButton, &QPushButton::clicked, this, &TagTypeManagementWidget::removeCurrent);
    connect(upButton, &QPushButton::clicked, this, [this] { moveCurrent(-1); });
    connect(downButton, &QPushButton::clicked, this, [this] { moveCurrent(1); });
    connect(m_table, &TokenTableWidget::addRequested, this, addType);
    connect(m_table, &TokenTableWidget::deleteRequested, this,
            &TagTypeManagementWidget::removeCurrent);
    connect(m_table, &TokenTableWidget::submitRequested, this,
            &TagTypeManagementWidget::saveCurrent);
    refresh();
}

void TagTypeManagementWidget::refresh()
{
    QString errorMessage;
    m_records = m_repository.listTagTypes(&errorMessage);
    if (!errorMessage.isEmpty())
    {
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    m_table->setRowCount(m_records.size());
    for (qsizetype row = 0; row < m_records.size(); ++row)
    {
        const TagTypeRecord &record = m_records.at(row);
        m_table->setItem(row, 0, new QTableWidgetItem(QString::number(record.id)));
        m_table->setItem(row, 1, new QTableWidgetItem(QString::number(record.order)));
        m_table->setItem(row, 2, new QTableWidgetItem(record.name));
        m_table->setItem(row, 3, new QTableWidgetItem(record.japaneseName));
        m_table->setItem(row, 4, new QTableWidgetItem(record.traditionalChineseName));
        m_table->setItem(row, 5, new QTableWidgetItem(record.koreanName));
    }
    if (m_currentId > 0)
    {
        for (qsizetype row = 0; row < m_records.size(); ++row)
        {
            if (m_records.at(row).id == m_currentId)
            {
                m_table->selectRow(row);
                selectRow(row);
                return;
            }
        }
    }
    beginNewType();
}

void TagTypeManagementWidget::selectRow(int row)
{
    if (row < 0 || row >= m_records.size())
        return;
    const TagTypeRecord &record = m_records.at(row);
    m_currentId = record.id;
    m_name->setText(record.name);
    m_japaneseName->setText(record.japaneseName);
    m_traditionalChineseName->setText(record.traditionalChineseName);
    m_koreanName->setText(record.koreanName);
}

void TagTypeManagementWidget::beginNewType()
{
    m_currentId = 0;
    m_table->clearSelection();
    m_name->clear();
    m_japaneseName->clear();
    m_traditionalChineseName->clear();
    m_koreanName->clear();
}

void TagTypeManagementWidget::saveCurrent()
{
    QString errorMessage;
    const auto found = std::find_if(
        m_records.cbegin(), m_records.cend(),
        [this](const TagTypeRecord &record) { return record.id == m_currentId; });
    const int order = found != m_records.cend() ? found->order : m_records.size() + 1;
    const TagTypeRecord record{m_currentId, m_name->text(), order, m_japaneseName->text(),
                               m_traditionalChineseName->text(), m_koreanName->text()};
    if (m_currentId == 0)
    {
        const auto id = m_repository.createTagType(record, &errorMessage);
        if (!id.has_value())
        {
            Toast::showError(window(), errorMessage, &m_themes);
            return;
        }
        m_currentId = *id;
    }
    else if (!m_repository.updateTagType(record, &errorMessage))
    {
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    refresh();
    emit typesChanged();
    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "标签类型已保存"), &m_themes);
}

void TagTypeManagementWidget::removeCurrent()
{
    if (m_currentId <= 0)
        return;
    if (QMessageBox::question(this, QCoreApplication::translate("Darkeye", "确认删除"),
                              QCoreApplication::translate("Darkeye", "确定删除当前标签类型？仍有标签使用时会拒绝。")) !=
        QMessageBox::Yes)
        return;
    QString errorMessage;
    if (!m_repository.removeTagType(m_currentId, &errorMessage))
    {
        Toast::showError(window(), errorMessage, &m_themes);
        return;
    }
    m_currentId = 0;
    refresh();
    emit typesChanged();
}

void TagTypeManagementWidget::moveCurrent(int offset)
{
    if (m_currentId <= 0)
        return;
    QString errorMessage;
    if (!m_repository.moveTagType(m_currentId, offset, &errorMessage))
    {
        Toast::showWarning(window(), errorMessage, &m_themes);
        return;
    }
    refresh();
    emit typesChanged();
}

void TagTypeManagementWidget::moveRow(int sourceRow, int destinationRow)
{
    if (sourceRow < 0 || sourceRow >= m_records.size() || destinationRow < 0
        || destinationRow >= m_records.size())
        return;
    m_currentId = m_records.at(sourceRow).id;
    moveCurrent(destinationRow - sourceRow);
}

} // namespace darkeye
