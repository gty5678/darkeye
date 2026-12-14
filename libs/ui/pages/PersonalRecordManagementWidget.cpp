#include "database/repositories/PrivateRepository.h"
#include "ui/pages/PersonalRecordManagementWidget.h"
#include "ui/pages/PageScrollArea.h"

#include "database/CsvExport.h"
#include "ui/components/ModelSearchBar.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/components/TokenViews.h"
#include "darkeye_ui/theme/ThemeService.h"

#include <QCoreApplication>
#include <QAbstractItemView>
#include <QComboBox>
#include <QCloseEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMessageBox>
#include <QModelIndexList>
#include <QSqlError>
#include <QSqlRecord>
#include <QSqlTableModel>
#include <QSignalBlocker>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>

namespace darkeye
{
PersonalRecordManagementWidget::PersonalRecordManagementWidget(QSqlDatabase privateDatabase,
                                                               ThemeService &themes, QWidget *parent)
    : LazyWidget(parent), m_privateDatabase(std::move(privateDatabase)), m_themes(themes)
{
    setObjectName(QStringLiteral("PersonalRecordManagementWidget"));
}

void PersonalRecordManagementWidget::lazyLoad()
{
    auto *root = new QVBoxLayout(addPageScrollArea(this));
    root->setContentsMargins(0, 0, 0, 0);

    auto *toolbar = new QHBoxLayout;
    toolbar->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "选择表:"), this));
    m_tableChoice = new DesignComboBox(this);
    m_tableChoice->setProperty("managementControlId", QStringLiteral("personalRecordTableChoice"));
    m_tableChoice->addItems({QStringLiteral("love_making"), QStringLiteral("masturbation"),
                             QStringLiteral("sexual_arousal")});
    toolbar->addWidget(m_tableChoice);
    auto *addButton = new IconButton(QStringLiteral("list_plus"), QCoreApplication::translate("Darkeye", "新增行"),
                                     &m_themes, this);
    auto *deleteButton = new IconButton(QStringLiteral("list_x"), QCoreApplication::translate("Darkeye", "删除行"),
                                        &m_themes, this);
    auto *saveButton = new IconButton(QStringLiteral("save"), QCoreApplication::translate("Darkeye", "保存修改"),
                                      &m_themes, this);
    auto *revertButton = new IconButton(QStringLiteral("undo"), QCoreApplication::translate("Darkeye", "撤销修改"),
                                        &m_themes, this);
    auto *refreshButton = new IconButton(QStringLiteral("refresh"), QCoreApplication::translate("Darkeye", "刷新数据"),
                                         &m_themes, this);
    auto *exportButton = new IconButton(QStringLiteral("arrow_up_to_line"),
                                        QCoreApplication::translate("Darkeye", "导出为 CSV"), &m_themes, this);
    for (QPushButton *button : {addButton, deleteButton, saveButton, revertButton, refreshButton,
                                exportButton})
        toolbar->addWidget(button);

    m_model = new QSqlTableModel(this, m_privateDatabase);
    m_model->setEditStrategy(QSqlTableModel::OnManualSubmit);
    m_table = new TokenTableView(this);
    m_table->setObjectName(QStringLiteral("personalRecordTable"));
    m_table->setModel(m_model);
    m_table->setSortingEnabled(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setStretchLastSection(true);

    auto *searchBar = new ModelSearchBar(m_table, m_themes, this);
    searchBar->layout()->setContentsMargins(0, 0, 0, 0);
    m_search = searchBar->input();
    m_search->setProperty("managementControlId", QStringLiteral("personalRecordSearch"));
    toolbar->addStretch();
    toolbar->addWidget(searchBar, 0, Qt::AlignRight);
    root->addLayout(toolbar);
    root->addWidget(m_table, 1);

    connect(m_tableChoice, &QComboBox::currentTextChanged, this,
            &PersonalRecordManagementWidget::loadTable);
    connect(addButton, &QPushButton::clicked, this, &PersonalRecordManagementWidget::addRow);
    connect(deleteButton, &QPushButton::clicked, this,
            &PersonalRecordManagementWidget::deleteSelectedRows);
    connect(saveButton, &QPushButton::clicked, this, &PersonalRecordManagementWidget::saveChanges);
    connect(revertButton, &QPushButton::clicked, this,
            &PersonalRecordManagementWidget::revertChanges);
    connect(refreshButton, &QPushButton::clicked, this, [this] {
        if (confirmPendingChanges()) refresh();
    });
    connect(exportButton, &QPushButton::clicked, this, &PersonalRecordManagementWidget::exportCsv);

    loadTable(m_tableChoice->currentText());
}

void PersonalRecordManagementWidget::refresh()
{
    if (!m_model || m_model->isDirty()) return;
    if (!m_model->select())
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "刷新数据失败: %1").arg(m_model->lastError().text()),
                         &m_themes);
}

void PersonalRecordManagementWidget::loadTable(const QString &tableName)
{
    if (!confirmPendingChanges()) {
        const QSignalBlocker blocker(m_tableChoice);
        m_tableChoice->setCurrentText(m_model->tableName());
        return;
    }
    m_model->setTable(tableName);
    if (!m_model->select())
    {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "加载表 %1 失败: %2")
                                      .arg(tableName, m_model->lastError().text()),
                         &m_themes);
        return;
    }
    const QSqlRecord record = m_model->record();
    const int primaryKey = record.indexOf(tableName + QStringLiteral("_id"));
    if (primaryKey >= 0)
        m_table->setColumnHidden(primaryKey, true);
}

void PersonalRecordManagementWidget::addRow()
{
    m_search->clear();
    const int row = m_model->rowCount();
    if (!m_model->insertRow(row))
    {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "新增行失败: %1").arg(m_model->lastError().text()),
                         &m_themes);
        return;
    }
    const QModelIndex index = m_model->index(row, 0);
    m_table->selectRow(index.row());
    m_table->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void PersonalRecordManagementWidget::deleteSelectedRows()
{
    const QModelIndexList selected = m_table->selectionModel()->selectedRows();
    if (selected.isEmpty())
    {
        Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "请先选择要删除的行"), &m_themes);
        return;
    }
    QList<int> rows;
    for (const QModelIndex &index : selected)
        rows.append(index.row());
    std::sort(rows.begin(), rows.end(), [](int left, int right) { return left > right; });
    for (const int row : rows)
        if (!m_model->removeRow(row))
        {
            Toast::showError(window(), QCoreApplication::translate("Darkeye", "删除行失败: %1").arg(m_model->lastError().text()),
                             &m_themes);
            return;
        }
}

bool PersonalRecordManagementWidget::saveChanges()
{
    if (!PrivateRepository::submitPersonalRecords(*m_model))
    {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "保存失败: %1").arg(m_model->lastError().text()),
                         &m_themes);
        return false;
    }
    refresh();
    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "保存成功"), &m_themes);
    emit recordsChanged();
    return true;
}

bool PersonalRecordManagementWidget::confirmPendingChanges()
{
    if (!m_model || !m_model->isDirty()) return true;
    const auto choice = QMessageBox::question(this,
        QCoreApplication::translate("Darkeye", "未保存的修改"),
        QCoreApplication::translate("Darkeye", "保存个人记录的修改？"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (choice == QMessageBox::Save) return saveChanges();
    if (choice == QMessageBox::Cancel) return false;
    m_model->revertAll();
    return true;
}

void PersonalRecordManagementWidget::closeEvent(QCloseEvent *event)
{
    event->setAccepted(confirmPendingChanges());
}

void PersonalRecordManagementWidget::revertChanges()
{
    m_model->revertAll();
    refresh();
    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "已撤销修改"), &m_themes);
}

void PersonalRecordManagementWidget::exportCsv()
{
    QString path = QFileDialog::getSaveFileName(this, QCoreApplication::translate("Darkeye", "保存为 CSV 文件"), {},
                                                QStringLiteral("CSV Files (*.csv)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive))
        path += QStringLiteral(".csv");
    QString errorMessage;
    if (!exportModelToCsv(m_model, path, &errorMessage))
    {
        Toast::showError(window(), QCoreApplication::translate("Darkeye", "导出失败: %1").arg(errorMessage), &m_themes);
        return;
    }
    Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "已导出 CSV 文件"), &m_themes);
}

} // namespace darkeye
