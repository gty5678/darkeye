#include "ui/pages/DataQualityWidget.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ui/pages/PageScrollArea.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/EmptyState.h"
#include "darkeye_ui/components/TokenViews.h"
#include "ui/components/FanartStripWidget.h"
#include "ui/components/WorkCompletenessIndicators.h"
#include "utils/MediaUtils.h"

#include <QCoreApplication>
#include <QDate>
#include <QFileInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QListWidget>
#include <QLocale>
#include <QMap>
#include <QSet>
#include "database/repositories/DataQualityRepository.h"
#include <QStackedWidget>
#include <QTableWidget>

#include <algorithm>
#include <utility>

namespace darkeye
{
namespace
{
QString label(const char *source)
{
    return QCoreApplication::translate("Darkeye", source);
}

const auto issueLabels = std::to_array({
    QT_TRANSLATE_NOOP("Darkeye", "发行日期缺失或无效"),
    QT_TRANSLATE_NOOP("Darkeye", "作品标题缺失"),
    QT_TRANSLATE_NOOP("Darkeye", "作品时长缺失"),
    QT_TRANSLATE_NOOP("Darkeye", "图片资源缺失"),
    QT_TRANSLATE_NOOP("Darkeye", "疑似重复人物"),
    QT_TRANSLATE_NOOP("Darkeye", "未归类标签"),
    QT_TRANSLATE_NOOP("Darkeye", "未关联作品的人物"),
    QT_TRANSLATE_NOOP("Darkeye", "失效关联"),
    QT_TRANSLATE_NOOP("Darkeye", "未完整信息"),
});

QString rate(qint64 complete, qint64 total)
{
    return total > 0 ? label(QT_TRANSLATE_NOOP("Darkeye", "%1%")).arg(QLocale().toString(100.0 * complete / total, 'f', 1))
                     : QStringLiteral("—");
}
} // namespace

DataQualityWidget::DataQualityWidget(QSqlDatabase database, QString coverDirectory,
                                     QString fanartDirectory, QWidget *parent)
    : LazyWidget(parent), m_database(std::move(database)), m_coverDirectory(std::move(coverDirectory)),
      m_fanartDirectory(std::move(fanartDirectory))
{
}

void DataQualityWidget::lazyLoad()
{
    auto *content = addPageScrollArea(this);
    content->setObjectName(QStringLiteral("DataQualityContent"));
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(Spacing::Page);
    root->setSpacing(Spacing::GroupGap);

    auto *navigation = new QHBoxLayout;
    navigation->setSpacing(Spacing::ControlGap);
    const auto addLink = [this, content, navigation](const QString &title, const QString &route) {
        auto *button = new DesignButton(title, content);
        connect(button, &QPushButton::clicked, this, [this, route] { emit maintenancePageRequested(route); });
        navigation->addWidget(button);
    };
    navigation->addStretch();
    addLink(label(QT_TRANSLATE_NOOP("Darkeye", "批量移入回收站")), QStringLiteral("manage_deleted"));
    addLink(label(QT_TRANSLATE_NOOP("Darkeye", "回收站")), QStringLiteral("manage_trash"));
    addLink(label(QT_TRANSLATE_NOOP("Darkeye", "采集任务")), QStringLiteral("inbox"));
    root->addLayout(navigation);

    auto *metrics = new QGridLayout;
    metrics->setSpacing(Spacing::ControlGap);
    const auto addMetric = [&](int index, const QString &title, const QString &description) {
        auto *card = new QFrame(content);
        card->setObjectName(QStringLiteral("DataQualityMetric"));
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(Spacing::Panel);
        layout->setSpacing(Spacing::ControlGap);
        auto *heading = new DesignLabel(title, QStringLiteral("muted"), card);
        heading->setWordWrap(true);
        layout->addWidget(heading);
        auto *value = new DesignLabel(QStringLiteral("—"), card);
        value->setProperty("metricValue", true);
        value->setAccessibleName(title);
        card->setToolTip(description);
        layout->addWidget(value);
        metrics->addWidget(card, 0, index);
        metrics->setColumnStretch(index, 1);
        m_metrics[index] = value;
    };
    addMetric(0, label(QT_TRANSLATE_NOOP("Darkeye", "作品信息完整度")),
              label(QT_TRANSLATE_NOOP("Darkeye", "本地封面、女优、男优、导演、发行日期、时长、标签、日文标题、日文简介、片商、厂牌、系列和剧照均齐全的在库作品占比")));
    addMetric(1, label(QT_TRANSLATE_NOOP("Darkeye", "封面完整度")),
              label(QT_TRANSLATE_NOOP("Darkeye", "有本地封面文件的在库作品占比")));
    addMetric(2, label(QT_TRANSLATE_NOOP("Darkeye", "待确认实体")),
              label(QT_TRANSLATE_NOOP("Darkeye", "按同类人物的同名和别名查找待核对的人物，按人物去重")));
    root->addLayout(metrics);

    auto *toolbar = new QHBoxLayout;
    auto *heading = new DesignLabel(label(QT_TRANSLATE_NOOP("Darkeye", "待处理问题")), content);
    heading->setProperty("sectionHeading", true);
    auto *refresh = new DesignButton(label(QT_TRANSLATE_NOOP("Darkeye", "刷新数据")), content);
    toolbar->addWidget(heading);
    toolbar->addStretch();
    toolbar->addWidget(refresh);
    root->addLayout(toolbar);

    auto *lists = new QHBoxLayout;
    lists->setSpacing(Spacing::GroupGap);
    m_issues = new TokenListWidget(content);
    m_issues->setObjectName(QStringLiteral("DataQualityIssues"));
    m_issues->setAccessibleName(heading->text());
    m_issues->setUniformItemSizes(true);
    for (const char *title : issueLabels)
        m_issues->addItem(label(title));
    m_issues->setMinimumWidth(m_issues->sizeHintForColumn(0) + 65);
    lists->addWidget(m_issues);

    m_results = new QStackedWidget(content);
    m_results->setObjectName(QStringLiteral("DataQualityResults"));
    m_results->setMinimumHeight(220);
    m_details = new TokenTableWidget(m_results);
    m_details->setObjectName(QStringLiteral("DataQualityDetails"));
    m_details->setColumnCount(2);
    auto completenessLabels = workCompletenessLabels();
    const auto &completenessKeys = workCompletenessKeys();
    completenessLabels.removeAt(completenessKeys.indexOf(QStringLiteral("cn_story")));
    completenessLabels.removeAt(completenessKeys.indexOf(QStringLiteral("cn_title")));
    m_completenessDelegate = new WorkCompletenessBitsDelegate(
        std::move(completenessLabels), WorkCompletenessBitsDelegate::Shape::Diamond, m_details);
    m_details->horizontalHeader()->setStretchLastSection(true);
    m_details->horizontalHeader()->resizeSection(0, 185);
    m_details->verticalHeader()->hide();
    m_details->setAlternatingRowColors(true);
    m_details->setShowGrid(false);
    m_details->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_details->setSelectionMode(QAbstractItemView::SingleSelection);
    m_details->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_results->addWidget(m_details);
    m_emptyState = new EmptyState({}, {}, {}, m_results);
    m_results->addWidget(m_emptyState);
    lists->addWidget(m_results, 1);
    root->addLayout(lists, 1);

    auto *actions = new QHBoxLayout;
    m_status = new DesignLabel({}, QStringLiteral("muted"), content);
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    auto *edit = new DesignButton(label(QT_TRANSLATE_NOOP("Darkeye", "编辑所选记录")), content);
    edit->setVariant(QStringLiteral("primary"));
    m_edit = edit;
    actions->addWidget(m_status, 1);
    actions->addWidget(m_edit);
    root->addLayout(actions);

    connect(refresh, &QPushButton::clicked, this, &DataQualityWidget::scan);
    connect(m_issues, &QListWidget::currentRowChanged, this, &DataQualityWidget::showIssue);
    connect(m_details, &QTableWidget::cellActivated, this, [this](int row) { openEntry(row); });
    connect(m_details, &QTableWidget::currentCellChanged, this, [this](int row) {
        const int category = m_issues->currentRow();
        m_edit->setEnabled(category >= 0 && row >= 0 && row < m_entries[category].size()
                           && m_entries[category][row].target != None);
    });
    connect(m_edit, &QPushButton::clicked, this, [this] { openEntry(m_details->currentRow()); });
}

void DataQualityWidget::showEvent(QShowEvent *event)
{
    LazyWidget::showEvent(event);
    if (m_dirty)
        scan();
}

void DataQualityWidget::invalidate()
{
    m_dirty = true;
    if (isInitialized() && isVisible())
        scan();
}

void DataQualityWidget::scan()
{
    m_dirty = false;
    m_error.clear();
    m_entries = {};
    for (auto *metric : m_metrics)
        metric->setText(QStringLiteral("—"));

    qint64 total = 0;
    qint64 complete = 0;
    qint64 withCover = 0;
    DataQualityRepository quality(m_database);
    quality.works([&](const WorkQuality &work) {
        const auto id = work.id;
        const auto &name = work.serial;
        const auto &date = work.date;
        const auto hasLocalCover = [this](const QString &storedPath) {
            const QFileInfo file(utils::preferredCoverPath(m_coverDirectory, storedPath, {}));
            return file.isNativePath() && file.isFile();
        };
        const bool hasCover = hasLocalCover(work.alternateCover) || hasLocalCover(work.cover);
        ++total;
        // Match the indicator order from workCompletenessKeys(), omitting Chinese title and synopsis.
        const std::array fields{
            hasCover, work.hasActress, work.hasActor, work.hasDirector, work.validDate,
            work.hasRuntime, work.hasTag, work.hasJapaneseTitle, work.hasJapaneseStory,
            work.hasMaker, work.hasLabel, work.hasSeries, work.hasFanart,
        };
        if (std::all_of(fields.begin(), fields.end(), [](bool present) { return present; })) {
            ++complete;
        } else {
            QString bits;
            bits.reserve(fields.size());
            for (bool present : fields)
                bits.append(present ? u'1' : u'0');
            m_entries[Incomplete].append({name, bits, Work, id});
        }
        if (!work.validDate)
            m_entries[Dates].append({name, date.isEmpty() ? label(QT_TRANSLATE_NOOP("Darkeye", "未填写发行日期")) : date,
                                     Work, id, QStringLiteral("WorkReleaseDateInput")});
        if (!work.hasTitle)
            m_entries[Titles].append({name, label(QT_TRANSLATE_NOOP("Darkeye", "各语言标题均为空")),
                                      Work, id, QStringLiteral("WorkJapaneseTitleInput")});
        if (!work.hasRuntime)
            m_entries[Runtimes].append({name, label(QT_TRANSLATE_NOOP("Darkeye", "时长未填写或无效")),
                                        Work, id, QStringLiteral("WorkRuntimeInput")});
        if (hasCover)
            ++withCover;
        else
            m_entries[Images].append({name, label(QT_TRANSLATE_NOOP("Darkeye", "缺少本地封面")), Work, id,
                                      QStringLiteral("cover")});
    });

    quality.fanart([&](qint64 id, const QString &serial, const QString &file) {
        const FanartEntry entry{.url = {}, .file = file, .localPath = {}};
        if (entry.resolvedPath(m_fanartDirectory, m_coverDirectory).isEmpty())
            m_entries[Images].append({serial, label(QT_TRANSLATE_NOOP("Darkeye", "缺少剧照文件 %1")).arg(entry.file),
                                      Work, id, QStringLiteral("fanart")});
    });

    for (const auto target : {Actress, Actor}) {
        const auto kind = target == Actress ? label(QT_TRANSLATE_NOOP("Darkeye", "女演员"))
                                            : label(QT_TRANSLATE_NOOP("Darkeye", "男演员"));
        const auto result = quality.people(target == Actress ? PersonKind::Actress : PersonKind::Actor);
        const auto personLabel = [&](qint64 id) {
            return QStringLiteral("%1 · %2 (#%3)").arg(kind, result.displayNames.value(id, QStringLiteral("—"))).arg(id);
        };
        for (auto it = result.duplicates.cbegin(); it != result.duplicates.cend(); ++it)
            m_entries[Duplicates].append({personLabel(it.key()),
                                          label(QT_TRANSLATE_NOOP("Darkeye", "重名或共用别名：%1")).arg(it.value().join(QStringLiteral("、"))),
                                          target, it.key()});
        for (const auto id : result.unlinked)
            m_entries[Unlinked].append({personLabel(id), label(QT_TRANSLATE_NOOP("Darkeye", "未关联任何在库作品")), target, id});
    }

    quality.unclassifiedTags([&](qint64 id, const QString &name) {
        m_entries[Tags].append({name, label(QT_TRANSLATE_NOOP("Darkeye", "缺少有效标签分类")), Tag, id});
    });
    quality.brokenReferences([&](const QString &row, const QString &table, const QString &key) {
        m_entries[Broken].append({row,
            label(QT_TRANSLATE_NOOP("Darkeye", "引用的 %1 记录不存在（外键 %2）")).arg(table, key)});
    });

    m_error = quality.error();
    if (m_error.isEmpty()) {
        m_metrics[0]->setText(rate(complete, total));
        m_metrics[1]->setText(rate(withCover, total));
        m_metrics[2]->setText(QLocale().toString(m_entries[Duplicates].size()));
    } else {
        m_entries = {};
    }
    for (int i = 0; i < IssueCount; ++i) {
        const auto count = m_error.isEmpty() ? QLocale().toString(m_entries[i].size()) : QStringLiteral("—");
        m_issues->item(i)->setText(QStringLiteral("%1   %2").arg(label(issueLabels[i]), count));
    }
    if (m_issues->currentRow() < 0)
        m_issues->setCurrentRow(0);
    else
        showIssue();
}

void DataQualityWidget::showIssue()
{
    const int category = m_issues->currentRow();
    if (category < 0)
        return;
    m_details->setRowCount(0);
    m_edit->setEnabled(false);
    const bool incomplete = category == Incomplete;
    m_details->setHorizontalHeaderLabels({
        incomplete ? label(QT_TRANSLATE_NOOP("Darkeye", "番号")) : label(QT_TRANSLATE_NOOP("Darkeye", "记录")),
        incomplete ? label(QT_TRANSLATE_NOOP("Darkeye", "完整度")) : label(QT_TRANSLATE_NOOP("Darkeye", "问题详情")),
    });
    m_details->setItemDelegateForColumn(1, incomplete ? m_completenessDelegate : nullptr);
    const auto &entries = m_entries[category];
    m_details->setRowCount(entries.size());
    for (int row = 0; row < entries.size(); ++row) {
        const auto &entry = entries[row];
        m_details->setItem(row, 0, new QTableWidgetItem(entry.name));
        m_details->setItem(row, 1, new QTableWidgetItem(entry.detail));
    }
    m_status->clear();
    m_results->setCurrentWidget(m_details);
    if (!m_error.isEmpty())
        m_status->setText(label(QT_TRANSLATE_NOOP("Darkeye", "读取数据质量指标失败：%1")).arg(m_error));
    else if (entries.isEmpty()) {
        m_emptyState->setTitle(label(QT_TRANSLATE_NOOP("Darkeye", "未发现此类问题")));
        m_results->setCurrentWidget(m_emptyState);
    } else if (category == Duplicates)
        m_status->setText(label(QT_TRANSLATE_NOOP("Darkeye", "请核对同名人物及其别名。")));
}

void DataQualityWidget::openEntry(int row)
{
    const int category = m_issues->currentRow();
    if (category < 0 || row < 0 || row >= m_entries[category].size())
        return;
    const auto &entry = m_entries[category][row];
    switch (entry.target) {
    case Work:
        emit workRequested(entry.id, entry.field);
        break;
    case Actress:
    case Actor:
        emit personRequested(entry.target == Actress ? PersonKind::Actress : PersonKind::Actor, entry.id);
        break;
    case Tag:
        emit tagRequested(entry.id);
        break;
    case None:
        break;
    }
}

} // namespace darkeye
