#include "ui/dialogs/ReferenceRedirectDialog.h"
#include "darkeye_ui/theme/Spacing.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "database/repositories/ReferenceRepository.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QCoreApplication>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QVBoxLayout>

namespace darkeye
{
namespace
{

QComboBox *createReferencePicker(QWidget *parent, const QString &placeholder)
{
    auto *combo = new DesignComboBox(parent);
    combo->setEditable(true);
    combo->setInsertPolicy(QComboBox::NoInsert);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    combo->lineEdit()->setPlaceholderText(placeholder);
    auto *completer = combo->completer();
    completer->setCompletionMode(QCompleter::PopupCompletion);
    completer->setFilterMode(Qt::MatchContains);
    completer->popup()->setObjectName(QStringLiteral("DesignComboBoxPopup"));
    return combo;
}

qint64 selectedReferenceId(const QComboBox *combo)
{
    // While typing, QComboBox still holds the previous selection in currentData().
    return combo->currentText() == combo->itemText(combo->currentIndex())
        ? combo->currentData().toLongLong() : 0;
}

} // namespace

ReferenceRedirectDialog::ReferenceRedirectDialog(const QString &kindName,
                                                 const QList<ReferenceRecord> &records,
                                                 qint64 selectedSourceId, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QCoreApplication::translate("Darkeye", "重定向%1").arg(kindName));
    setModal(true);
    setMinimumWidth(620);

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(Spacing::ColumnGap);
    m_source = createReferencePicker(this,
        QCoreApplication::translate("Darkeye", "请选择被重定向%1").arg(kindName));
    m_target = createReferencePicker(this,
        QCoreApplication::translate("Darkeye", "请选择保留%1").arg(kindName));
    for (const ReferenceRecord &record : records)
    {
        const QString name = record.chineseName.trimmed().isEmpty()
            ? record.japaneseName.trimmed() : record.chineseName.trimmed();
        const QString displayName = QStringLiteral("%1 (#%2)").arg(name).arg(record.id);
        m_source->addItem(displayName, record.id);
        m_target->addItem(displayName, record.id);
    }
    m_source->setCurrentIndex(m_source->findData(selectedSourceId));
    m_target->setCurrentIndex(-1);
    form->addRow(QCoreApplication::translate("Darkeye", "被重定向%1").arg(kindName), m_source);
    form->addRow(QCoreApplication::translate("Darkeye", "保留%1").arg(kindName), m_target);
    layout->addLayout(form);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *confirmButton = new DesignButton(QCoreApplication::translate("Darkeye", "确定"), this);
    confirmButton->setVariant(QStringLiteral("primary"));
    auto *cancelButton = new DesignButton(QCoreApplication::translate("Darkeye", "取消"), this);
    buttons->addWidget(confirmButton);
    buttons->addWidget(cancelButton);
    layout->addLayout(buttons);

    const auto updateConfirm = [this, confirmButton] {
        const qint64 source = sourceId();
        const qint64 target = targetId();
        confirmButton->setEnabled(source > 0 && target > 0 && source != target);
    };
    for (QComboBox *combo : {m_source, m_target})
    {
        connect(combo, &QComboBox::currentIndexChanged, this, updateConfirm);
        connect(combo, &QComboBox::editTextChanged, this, updateConfirm);
    }
    updateConfirm();
    connect(confirmButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
}

qint64 ReferenceRedirectDialog::sourceId() const
{
    return selectedReferenceId(m_source);
}

qint64 ReferenceRedirectDialog::targetId() const
{
    return selectedReferenceId(m_target);
}

} // namespace darkeye
