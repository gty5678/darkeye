#include "McpTagMergeDialog.h"

#include "ui/components/WorkspaceSearch.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QWidget>

namespace darkeye
{
namespace
{

QString optionalText(const QJsonValue &value)
{
    return value.isString() ? value.toString() : QString();
}

QString aliasesText(const QJsonObject &object)
{
    QStringList parts;
    const QJsonArray aliases = object.value(QStringLiteral("aliases")).toArray();
    for (const QJsonValue &value : aliases) {
        const QJsonObject alias = value.toObject();
        const QString language = optionalText(alias.value(QStringLiteral("name_language")));
        parts.append(QStringLiteral("%1 (%2)%3")
                         .arg(alias.value(QStringLiteral("name")).toString(),
                              alias.value(QStringLiteral("id")).toString(),
                              language.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(language)));
    }
    return parts.isEmpty() ? QStringLiteral("无") : parts.join(QStringLiteral("、"));
}

QString warningLines(const QJsonArray &warnings)
{
    QStringList lines;
    for (const QJsonValue &value : warnings) {
        const QJsonObject warning = value.toObject();
        lines.append(QStringLiteral("  - [%1] %2")
                         .arg(warning.value(QStringLiteral("code")).toString(),
                              warning.value(QStringLiteral("message")).toString()));
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace

McpTagMergeDialog::McpTagMergeDialog(const QJsonObject &planSummary, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("确认 MCP 标签归并批次"));
    setModal(true);
    setMinimumSize(680, 460);
    auto *layout = new QVBoxLayout(this);

    auto *intro = new QLabel(
        tr("外部 AI 客户端请求合并以下标签。只有点击“确认执行”后才会创建可验证备份并原子写入；"
           "关闭窗口或取消不会修改数据库。请核对计划哈希、当前数据库、源/保留标签与警告。"),
        this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *binding = new QLabel(
        tr("计划哈希：%1\n批次：%2\n当前数据库：%3")
            .arg(optionalText(planSummary.value(QStringLiteral("plan_hash"))),
                 optionalText(planSummary.value(QStringLiteral("operation_id"))),
                 optionalText(planSummary.value(QStringLiteral("database_path")))),
        this);
    binding->setObjectName(QStringLiteral("McpTagMergeBinding"));
    binding->setTextInteractionFlags(Qt::TextSelectableByMouse);
    binding->setWordWrap(true);
    layout->addWidget(binding);

    m_summaryText = new QTextEdit(this);
    m_summaryText->setObjectName(QStringLiteral("McpTagMergeSummary"));
    m_summaryText->setReadOnly(true);
    m_summaryText->setLineWrapMode(QTextEdit::WidgetWidth);
    layout->addWidget(m_summaryText, 1);
    fillSummary(planSummary);

    auto *buttons = new QHBoxLayout;
    auto *inspect = new QPushButton(tr("打开标签管理页核对"), this);
    inspect->setObjectName(QStringLiteral("McpTagMergeOpenTags"));
    connect(inspect, &QPushButton::clicked, this, &McpTagMergeDialog::openTagManagement);
    buttons->addWidget(inspect);
    buttons->addStretch();
    auto *cancel = new QPushButton(tr("取消"), this);
    cancel->setObjectName(QStringLiteral("McpTagMergeCancel"));
    cancel->setDefault(false);
    cancel->setAutoDefault(false);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    buttons->addWidget(cancel);
    auto *confirm = new QPushButton(tr("确认执行"), this);
    confirm->setObjectName(QStringLiteral("McpTagMergeConfirm"));
    confirm->setDefault(false);
    confirm->setAutoDefault(false);
    connect(confirm, &QPushButton::clicked, this, [this] {
        m_confirmed = true;
        accept();
    });
    buttons->addWidget(confirm);
    layout->addLayout(buttons);
}

void McpTagMergeDialog::fillSummary(const QJsonObject &planSummary)
{
    QStringList lines;
    const QJsonObject summary = planSummary.value(QStringLiteral("summary")).toObject();
    lines.append(tr("影响源标签：%1；保留目标：%2；影响作品（去重）：%3")
                     .arg(summary.value(QStringLiteral("source_count")).toInteger())
                     .arg(summary.value(QStringLiteral("target_count")).toInteger())
                     .arg(summary.value(QStringLiteral("affected_work_ids")).toInteger()));
    lines.append(tr("源关联行：%1；迁移：%2；重复丢弃（目标已存在 %3 / 跨源 %4）；别名迁移：%5")
                     .arg(summary.value(QStringLiteral("source_relation_rows")).toInteger())
                     .arg(summary.value(QStringLiteral("migrated_relation_rows")).toInteger())
                     .arg(summary.value(QStringLiteral("target_existing_duplicate_rows")).toInteger())
                     .arg(summary.value(QStringLiteral("cross_source_duplicate_rows")).toInteger())
                     .arg(summary.value(QStringLiteral("aliases_migrated")).toInteger()));
    lines.append(tr("合并后根标签数：%1（之前 %2）")
                     .arg(summary.value(QStringLiteral("root_count_after")).toInteger())
                     .arg(summary.value(QStringLiteral("root_count_before")).toInteger()));
    const QJsonArray globalWarnings = planSummary.value(QStringLiteral("warnings")).toArray();
    if (!globalWarnings.isEmpty()) {
        lines.append(tr("警告："));
        lines.append(warningLines(globalWarnings));
    }
    lines.append(QString());
    const QJsonArray groups = planSummary.value(QStringLiteral("groups")).toArray();
    for (const QJsonValue &groupValue : groups) {
        const QJsonObject group = groupValue.toObject();
        const QJsonObject target = group.value(QStringLiteral("target")).toObject();
        lines.append(tr("保留目标 [%1] %2（语言 %3；分类 %4）")
                         .arg(target.value(QStringLiteral("id")).toString(),
                              target.value(QStringLiteral("name")).toString(),
                              optionalText(target.value(QStringLiteral("name_language"))),
                              optionalText(target.value(QStringLiteral("type_name")))));
        const QString targetDetail = optionalText(target.value(QStringLiteral("detail")));
        if (!targetDetail.isEmpty())
            lines.append(tr("  目标说明：%1").arg(targetDetail));
        lines.append(tr("  目标已有别名：%1").arg(aliasesText(target)));
        const QJsonArray sources = group.value(QStringLiteral("sources")).toArray();
        for (const QJsonValue &sourceValue : sources) {
            const QJsonObject source = sourceValue.toObject();
            lines.append(tr("  ← 源 [%1] %2（语言 %3；分类 %4；原因：%5；关系：%6）")
                             .arg(source.value(QStringLiteral("id")).toString(),
                                  source.value(QStringLiteral("name")).toString(),
                                  optionalText(source.value(QStringLiteral("name_language"))),
                                  optionalText(source.value(QStringLiteral("type_name"))),
                                  optionalText(source.value(QStringLiteral("reason"))),
                                  optionalText(source.value(QStringLiteral("relation")))));
            lines.append(tr("     别名：%1").arg(aliasesText(source)));
            lines.append(tr("     关联行 %1 → 迁移 %2，丢弃目标已有 %3 / 跨源重复 %4，影响作品 %5")
                             .arg(source.value(QStringLiteral("source_relation_rows")).toInteger())
                             .arg(source.value(QStringLiteral("migrated_relation_rows")).toInteger())
                             .arg(source.value(QStringLiteral("target_existing_duplicate_rows")).toInteger())
                             .arg(source.value(QStringLiteral("cross_source_duplicate_rows")).toInteger())
                             .arg(source.value(QStringLiteral("affected_work_id_count")).toInteger()));
            const QString sourceDetail = optionalText(source.value(QStringLiteral("detail")));
            if (!sourceDetail.isEmpty())
                lines.append(tr("     源说明：%1").arg(sourceDetail));
            const QJsonArray warnings = source.value(QStringLiteral("warnings")).toArray();
            if (!warnings.isEmpty())
                lines.append(warningLines(warnings));
        }
        lines.append(QString());
    }
    m_summaryText->setPlainText(lines.join(QLatin1Char('\n')));
}

void McpTagMergeDialog::openTagManagement()
{
    if (QWidget *host = window()) {
        if (auto *search = host->findChild<WorkspaceSearch *>()) {
            search->openRequested(QStringLiteral("manage_tags"));
            return;
        }
    }
    raise();
}

} // namespace darkeye
