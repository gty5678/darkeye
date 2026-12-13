#include "ui/components/CrawlerFieldSelector.h"
#include "darkeye_ui/theme/Spacing.h"

#include "darkeye_ui/components/TokenControls.h"
#include "settings/Settings.h"

#include <QCoreApplication>
#include <QCheckBox>
#include <QGridLayout>
#include <QHash>
#include <QSignalBlocker>

namespace darkeye
{

CrawlerFieldSelector::CrawlerFieldSelector(QWidget *parent, bool includeHiddenInformation)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("CrawlerFieldSelector"));
    m_layout = new QGridLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setHorizontalSpacing(Spacing::ColumnGap);
    m_layout->setVerticalSpacing(Spacing::ControlGap);

    // This pane may be docked into a narrow workspace column.  Keep the
    // requested two-column layout so a third intrinsic column cannot force
    // the entire workspace wider.
    constexpr int columns = 2;
    QList<CrawlerFieldDefinition> fields = availableFields();
    if (includeHiddenInformation)
        fields.append({QStringLiteral("hidden_info"), QCoreApplication::translate("Darkeye", "隐藏信息")});
    for (int index = 0; index < fields.size(); ++index)
    {
        const CrawlerFieldDefinition &field = fields.at(index);
        auto *checkBox = new TokenCheckBox(field.label, this);
        checkBox->setObjectName(QStringLiteral("CrawlerField_%1").arg(field.key));
        checkBox->setProperty("fieldKey", field.key);
        m_checkBoxes.insert(field.key, checkBox);
        m_layout->addWidget(checkBox, index / columns, index % columns);
        connect(checkBox, &QCheckBox::toggled, this,
                [this](bool) { emit selectionChanged(selectedFields()); });
    }
}

QList<CrawlerFieldDefinition> CrawlerFieldSelector::availableFields()
{
    QList<CrawlerFieldDefinition> fields{
        {QStringLiteral("release_date"), QCoreApplication::translate("Darkeye", "发布日期")},
        {QStringLiteral("director"), QCoreApplication::translate("Darkeye", "导演")},
        {QStringLiteral("cover"), QCoreApplication::translate("Darkeye", "封面")},
        {QStringLiteral("cn_title"), QCoreApplication::translate("Darkeye", "中文标题")},
        {QStringLiteral("jp_title"), QCoreApplication::translate("Darkeye", "日文标题")},
        {QStringLiteral("actress"), QCoreApplication::translate("Darkeye", "女优")},
        {QStringLiteral("cn_story"), QCoreApplication::translate("Darkeye", "中文故事")},
        {QStringLiteral("jp_story"), QCoreApplication::translate("Darkeye", "日文故事")},
        {QStringLiteral("actor"), QCoreApplication::translate("Darkeye", "男优")},
        {QStringLiteral("tag"), QCoreApplication::translate("Darkeye", "标签")},
        {QStringLiteral("runtime"), QCoreApplication::translate("Darkeye", "时长")},
        {QStringLiteral("maker"), QCoreApplication::translate("Darkeye", "片商")},
        {QStringLiteral("label"), QCoreApplication::translate("Darkeye", "厂牌")},
        {QStringLiteral("series"), QCoreApplication::translate("Darkeye", "系列")},
        {QStringLiteral("fanart"), QCoreApplication::translate("Darkeye", "剧照")},
    };
    if (!settings::allowsSimplifiedChineseCrawlFields())
    {
        fields.removeIf([](const CrawlerFieldDefinition &field) {
            return field.key == QStringLiteral("cn_title") || field.key == QStringLiteral("cn_story");
        });
    }
    return fields;
}

QSet<QString> CrawlerFieldSelector::selectedFields() const
{
    QSet<QString> result;
    for (auto iterator = m_checkBoxes.constBegin(); iterator != m_checkBoxes.constEnd(); ++iterator)
    {
        if (iterator.value()->isChecked())
            result.insert(iterator.key());
    }
    return result;
}

void CrawlerFieldSelector::setSelectedFields(const QSet<QString> &fields)
{
    applySelection(fields);
}

bool CrawlerFieldSelector::setFieldChecked(const QString &field, bool checked)
{
    QCheckBox *checkBox = m_checkBoxes.value(field);
    if (checkBox == nullptr)
        return false;
    checkBox->setChecked(checked);
    return true;
}

bool CrawlerFieldSelector::isFieldChecked(const QString &field) const
{
    const QCheckBox *checkBox = m_checkBoxes.value(field);
    return checkBox != nullptr && checkBox->isChecked();
}

void CrawlerFieldSelector::selectAll()
{
    QSet<QString> fields;
    for (const QString &key : m_checkBoxes.keys())
        fields.insert(key);
    applySelection(fields);
}

void CrawlerFieldSelector::clearSelection()
{
    applySelection({});
}

void CrawlerFieldSelector::invertSelection()
{
    QSet<QString> fields;
    for (const QString &key : m_checkBoxes.keys())
    {
        if (!isFieldChecked(key))
            fields.insert(key);
    }
    applySelection(fields);
}

void CrawlerFieldSelector::appendRowWidget(QWidget *widget, int column, int columnSpan)
{
    if (widget == nullptr)
        return;
    m_layout->addWidget(widget, m_layout->rowCount(), qMax(0, column), 1, qMax(1, columnSpan));
}

void CrawlerFieldSelector::applySelection(const QSet<QString> &fields)
{
    const QSet<QString> oldSelection = selectedFields();
    for (auto iterator = m_checkBoxes.begin(); iterator != m_checkBoxes.end(); ++iterator)
    {
        const QSignalBlocker blocker(iterator.value());
        iterator.value()->setChecked(fields.contains(iterator.key()));
    }
    const QSet<QString> newSelection = selectedFields();
    if (newSelection != oldSelection)
        emit selectionChanged(newSelection);
}

} // namespace darkeye
