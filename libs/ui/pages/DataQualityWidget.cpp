#include "ui/pages/DataQualityWidget.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ui/pages/PageScrollArea.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/EmptyState.h"
#include "darkeye_ui/components/TokenControls.h"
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
#include <QLayout>
#include <QLocale>
#include <QMap>
#include <QProgressBar>
#include <QSet>
#include <QSignalBlocker>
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

QString missingFieldDetail(const QString &key)
{
    if (key == QStringLiteral("cover"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "缺少本地封面"));
    if (key == QStringLiteral("actress"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未关联女优"));
    if (key == QStringLiteral("actor"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未关联男优"));
    if (key == QStringLiteral("director"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未填写导演"));
    if (key == QStringLiteral("release_date"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "发行日期缺失或无效"));
    if (key == QStringLiteral("runtime"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "时长未填写或无效"));
    if (key == QStringLiteral("tag"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未关联标签"));
    if (key == QStringLiteral("cn_title"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未填写中文标题"));
    if (key == QStringLiteral("jp_title"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未填写日文标题"));
    if (key == QStringLiteral("cn_story"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未填写中文简介"));
    if (key == QStringLiteral("jp_story"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未填写日文简介"));
    if (key == QStringLiteral("maker"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未关联片商"));
    if (key == QStringLiteral("label"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未关联厂牌"));
    if (key == QStringLiteral("series"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "未关联系列"));
    if (key == QStringLiteral("fanart"))
        return label(QT_TRANSLATE_NOOP("Darkeye", "缺少剧照"));
    return label(QT_TRANSLATE_NOOP("Darkeye", "缺少该字段"));
}

QString missingFieldFocus(const QString &key)
{
    if (key == QStringLiteral("cover"))
        return QStringLiteral("cover");
    if (key == QStringLiteral("actress"))
        return QStringLiteral("WorkActressSelector");
    if (key == QStringLiteral("actor"))
        return QStringLiteral("WorkActorSelector");
    if (key == QStringLiteral("director"))
        return QStringLiteral("WorkDirectorInput");
    if (key == QStringLiteral("release_date"))
        return QStringLiteral("WorkReleaseDateInput");
    if (key == QStringLiteral("runtime"))
        return QStringLiteral("WorkRuntimeInput");
    if (key == QStringLiteral("tag"))
        return QStringLiteral("WorkTagSelector");
    if (key == QStringLiteral("cn_title"))
        return QStringLiteral("WorkChineseTitleInput");
    if (key == QStringLiteral("jp_title"))
        return QStringLiteral("WorkJapaneseTitleInput");
    if (key == QStringLiteral("cn_story"))
        return QStringLiteral("WorkChineseStoryInput");
    if (key == QStringLiteral("jp_story"))
        return QStringLiteral("WorkJapaneseStoryInput");
    if (key == QStringLiteral("maker"))
        return QStringLiteral("WorkMakerInput");
    if (key == QStringLiteral("label"))
        return QStringLiteral("WorkLabelInput");
    if (key == QStringLiteral("series"))
        return QStringLiteral("WorkSeriesInput");
    if (key == QStringLiteral("fanart"))
        return QStringLiteral("fanart");
    return {};
}

// QPushButton's default size hint ignores child layouts, which clips the card content.
class FieldCardButton final : public QPushButton
{
public:
    using QPushButton::QPushButton;

    QSize sizeHint() const override
    {
        const QSize content = layout() ? layout()->sizeHint() : QSize();
        return content.expandedTo(QPushButton::sizeHint());
    }

    QSize minimumSizeHint() const override
    {
        const QSize content = layout() ? layout()->minimumSize() : QSize();
        return content.expandedTo(QPushButton::minimumSizeHint());
    }
};

class MissingCountItem final : public QTableWidgetItem
{
public:
    explicit MissingCountItem(const QString &text) : QTableWidgetItem(text) {}

    bool operator<(const QTableWidgetItem &other) const override
    {
        const int lhs = missingFields(text());
        const int rhs = missingFields(other.text());
        if (lhs != rhs)
            return lhs < rhs;
        return text() < other.text();
    }

private:
    static int missingFields(const QString &bits)
    {
        int missing = 0;
        for (const QChar bit : bits) {
            if (bit == u'0')
                ++missing;
        }
        return missing;
    }
};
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

    auto *fields = new QFrame(content);
    fields->setObjectName(QStringLiteral("DataQualityFieldStats"));
    auto *fieldsLayout = new QVBoxLayout(fields);
    fieldsLayout->setContentsMargins(Spacing::Panel);
    fieldsLayout->setSpacing(Spacing::ControlGap);
    auto *fieldsHeader = new QHBoxLayout;
    fieldsHeader->setSpacing(Spacing::ControlGap);
    auto *fieldsTitle = new DesignLabel(label(QT_TRANSLATE_NOOP("Darkeye", "字段完整度")), fields);
    fieldsTitle->setProperty("sectionHeading", true);
    m_fieldScope = new DesignLabel(QStringLiteral("—"), QStringLiteral("muted"), fields);
    fieldsHeader->addWidget(fieldsTitle);
    fieldsHeader->addStretch(1);
    fieldsHeader->addWidget(m_fieldScope);
    fieldsLayout->addLayout(fieldsHeader);
    auto *fieldGrid = new QGridLayout;
    fieldGrid->setHorizontalSpacing(Spacing::GroupGap);
    fieldGrid->setVerticalSpacing(Spacing::ControlGap);
    const QStringList &fieldKeys = workCompletenessKeys();
    const QStringList &fieldLabels = workCompletenessLabels();
    constexpr int fieldColumns = 3;
    for (qsizetype index = 0; index < fieldKeys.size(); ++index) {
        auto *cell = new FieldCardButton(fields);
        cell->setObjectName(QStringLiteral("DataQualityField_%1").arg(fieldKeys.at(index)));
        cell->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        cell->setProperty("fieldKey", fieldKeys.at(index));
        cell->setProperty("fieldCard", true);
        cell->setCheckable(true);
        cell->setCursor(Qt::PointingHandCursor);
        cell->setToolTip(label(QT_TRANSLATE_NOOP("Darkeye", "点击查看缺少该字段的在库作品")));
        connect(cell, &QPushButton::clicked, this, [this, index] { selectField(int(index)); });
        auto *cellLayout = new QVBoxLayout(cell);
        cellLayout->setContentsMargins(Spacing::S, Spacing::S, Spacing::S, Spacing::S);
        cellLayout->setSpacing(Spacing::XS);
        auto *cellHeader = new QHBoxLayout;
        cellHeader->setContentsMargins(0, 0, 0, 0);
        cellHeader->setSpacing(Spacing::S);
        auto *nameLabel = new DesignLabel(fieldLabels.at(index), QStringLiteral("muted"), cell);
        auto *valueLabel = new DesignLabel(QStringLiteral("—"), cell);
        valueLabel->setObjectName(QStringLiteral("DataQualityFieldValue"));
        valueLabel->setProperty("fieldValue", true);
        valueLabel->setAccessibleName(label(QT_TRANSLATE_NOOP("Darkeye", "%1完整度"))
                                          .arg(fieldLabels.at(index)));
        cellHeader->addWidget(nameLabel);
        cellHeader->addStretch(1);
        cellHeader->addWidget(valueLabel);
        nameLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
        valueLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *bar = new ProgressBar(cell);
        bar->setTextVisible(false);
        bar->setRange(0, 1000);
        bar->setFixedHeight(6);
        bar->setAttribute(Qt::WA_TransparentForMouseEvents);
        cellLayout->addLayout(cellHeader);
        cellLayout->addWidget(bar);
        const int row = int(index) / fieldColumns;
        const int column = int(index) % fieldColumns;
        fieldGrid->addWidget(cell, row, column);
        fieldGrid->setColumnStretch(column, 1);
        m_fieldStats.append({cell, valueLabel, bar});
    }
    fieldsLayout->addLayout(fieldGrid);
    root->addWidget(fields);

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
        const auto *entry = entryAtRow(row);
        m_edit->setEnabled(entry != nullptr && entry->target != None);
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
    const QStringList &fieldKeys = workCompletenessKeys();
    m_fieldMissing = QList<QList<Entry>>(fieldKeys.size());
    for (auto *metric : m_metrics)
        metric->setText(QStringLiteral("—"));

    for (const auto &stat : m_fieldStats) {
        stat.value->setText(QStringLiteral("—"));
        stat.bar->setValue(0);
        stat.cell->setToolTip(label(QT_TRANSLATE_NOOP("Darkeye", "点击查看缺少该字段的在库作品")));
        stat.cell->setProperty("filledCount", 0);
        stat.cell->setProperty("totalCount", 0);
    }
    m_fieldScope->setText(QStringLiteral("—"));

    QStringList fieldDetails;
    QStringList fieldFocus;
    fieldDetails.reserve(fieldKeys.size());
    fieldFocus.reserve(fieldKeys.size());
    for (const QString &key : fieldKeys) {
        fieldDetails.append(missingFieldDetail(key));
        fieldFocus.append(missingFieldFocus(key));
    }

    qint64 total = 0;
    qint64 complete = 0;
    qint64 withCover = 0;
    QList<qint64> fieldFilled(fieldKeys.size(), 0);
    DataQualityRepository quality(m_database);
    quality.works([&](const WorkQuality &work) {
        const auto id = work.id;
        const auto &name = work.serial;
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
        // Per-field statistics cover all indicator fields, including Chinese title and synopsis.
        const std::array fieldValues{
            hasCover, work.hasActress, work.hasActor, work.hasDirector, work.validDate,
            work.hasRuntime, work.hasTag, work.hasChineseTitle, work.hasJapaneseTitle,
            work.hasChineseStory, work.hasJapaneseStory, work.hasMaker, work.hasLabel,
            work.hasSeries, work.hasFanart,
        };
        for (qsizetype index = 0; index < qsizetype(fieldValues.size()); ++index) {
            if (fieldValues.at(index)) {
                ++fieldFilled[index];
            } else {
                m_fieldMissing[index].append({name, fieldDetails.at(index), Work, id, fieldFocus.at(index)});
            }
        }
        if (std::all_of(fields.begin(), fields.end(), [](bool present) { return present; })) {
            ++complete;
        } else {
            QString bits;
            bits.reserve(fields.size());
            for (bool present : fields)
                bits.append(present ? u'1' : u'0');
            m_entries[Incomplete].append({name, bits, Work, id});
        }
        if (hasCover)
            ++withCover;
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
        m_fieldScope->setText(label(QT_TRANSLATE_NOOP("Darkeye", "共 %1 部在库作品")).arg(QLocale().toString(total)));
        const QStringList &labels = workCompletenessLabels();
        for (qsizetype index = 0; index < m_fieldStats.size(); ++index) {
            auto &stat = m_fieldStats.at(index);
            const qint64 filled = fieldFilled.value(index);
            stat.value->setText(rate(filled, total));
            stat.bar->setValue(total > 0 ? int(qRound(1000.0 * double(filled) / double(total))) : 0);
            stat.cell->setProperty("filledCount", filled);
            stat.cell->setProperty("totalCount", total);
            stat.cell->setToolTip(
                total > 0 ? label(QT_TRANSLATE_NOOP("Darkeye", "%1：已填写 %2 / %3 部作品，缺失 %4 部；点击查看缺失作品"))
                                .arg(labels.value(index)).arg(filled).arg(total).arg(total - filled)
                          : label(QT_TRANSLATE_NOOP("Darkeye", "%1：暂无在库作品；点击查看缺失作品")).arg(labels.value(index)));
        }
    } else {
        m_entries = {};
        m_fieldMissing = QList<QList<Entry>>(fieldKeys.size());
    }
    for (int i = 0; i < IssueCount; ++i) {
        const auto count = m_error.isEmpty() ? QLocale().toString(m_entries[i].size()) : QStringLiteral("—");
        m_issues->item(i)->setText(QStringLiteral("%1   %2").arg(label(issueLabels[i]), count));
    }
    if (m_selectedField >= 0 && m_selectedField < m_fieldStats.size()) {
        showField(m_selectedField);
    } else if (m_issues->currentRow() < 0) {
        m_issues->setCurrentRow(0);
    } else {
        showIssue();
    }
}

void DataQualityWidget::showIssue()
{
    const int category = m_issues->currentRow();
    if (category < 0)
        return;
    m_selectedField = -1;
    for (const auto &stat : m_fieldStats)
        stat.cell->setChecked(false);
    m_details->setSortingEnabled(false);
    m_details->horizontalHeader()->setSortIndicatorShown(false);
    m_details->setRowCount(0);
    m_edit->setEnabled(false);
    const bool incomplete = category == Incomplete;
    m_details->setHorizontalHeaderLabels({
        incomplete ? label(QT_TRANSLATE_NOOP("Darkeye", "番号")) : label(QT_TRANSLATE_NOOP("Darkeye", "记录")),
        incomplete ? label(QT_TRANSLATE_NOOP("Darkeye", "完整度")) : label(QT_TRANSLATE_NOOP("Darkeye", "问题详情")),
    });
    if (incomplete) {
        m_details->horizontalHeaderItem(1)->setToolTip(
            label(QT_TRANSLATE_NOOP("Darkeye", "点击表头可按缺失字段数排序")));
    }
    m_details->setItemDelegateForColumn(1, incomplete ? m_completenessDelegate : nullptr);
    const auto &entries = m_entries[category];
    m_details->setRowCount(entries.size());
    for (int row = 0; row < entries.size(); ++row) {
        const auto &entry = entries[row];
        auto *nameItem = new QTableWidgetItem(entry.name);
        nameItem->setData(Qt::UserRole, row);
        auto *detailItem = incomplete ? static_cast<QTableWidgetItem *>(new MissingCountItem(entry.detail))
                                      : new QTableWidgetItem(entry.detail);
        detailItem->setData(Qt::UserRole, row);
        m_details->setItem(row, 0, nameItem);
        m_details->setItem(row, 1, detailItem);
    }
    if (incomplete) {
        m_details->setSortingEnabled(true);
        m_details->sortItems(1, Qt::DescendingOrder);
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

void DataQualityWidget::selectField(int index)
{
    if (index < 0 || index >= m_fieldStats.size())
        return;
    m_selectedField = index;
    for (qsizetype i = 0; i < m_fieldStats.size(); ++i)
        m_fieldStats.at(i).cell->setChecked(i == index);
    {
        const QSignalBlocker blocker(m_issues);
        m_issues->setCurrentRow(-1);
        m_issues->clearSelection();
    }
    showField(index);
}

void DataQualityWidget::showField(int index)
{
    if (index < 0 || index >= m_fieldMissing.size() || index >= m_fieldStats.size())
        return;
    const auto &entries = m_fieldMissing.at(index);
    const auto &stat = m_fieldStats.at(index);
    const QString fieldLabel = label(QT_TRANSLATE_NOOP("Darkeye", "%1完整度"))
                                   .arg(workCompletenessLabels().value(index));
    const qint64 total = stat.cell->property("totalCount").toLongLong();
    m_details->setSortingEnabled(false);
    m_details->horizontalHeader()->setSortIndicatorShown(false);
    m_details->setRowCount(0);
    m_edit->setEnabled(false);
    m_details->setHorizontalHeaderLabels({
        label(QT_TRANSLATE_NOOP("Darkeye", "番号")),
        label(QT_TRANSLATE_NOOP("Darkeye", "缺失情况")),
    });
    m_details->setItemDelegateForColumn(1, nullptr);
    m_details->setRowCount(entries.size());
    for (int row = 0; row < entries.size(); ++row) {
        const auto &entry = entries.at(row);
        auto *nameItem = new QTableWidgetItem(entry.name);
        nameItem->setData(Qt::UserRole, row);
        auto *detailItem = new QTableWidgetItem(entry.detail);
        detailItem->setData(Qt::UserRole, row);
        m_details->setItem(row, 0, nameItem);
        m_details->setItem(row, 1, detailItem);
    }
    m_status->clear();
    m_results->setCurrentWidget(m_details);
    if (!m_error.isEmpty()) {
        m_status->setText(label(QT_TRANSLATE_NOOP("Darkeye", "读取数据质量指标失败：%1")).arg(m_error));
    } else if (entries.isEmpty()) {
        m_emptyState->setTitle(total > 0
            ? label(QT_TRANSLATE_NOOP("Darkeye", "没有缺少「%1」的在库作品")).arg(workCompletenessLabels().value(index))
            : label(QT_TRANSLATE_NOOP("Darkeye", "暂无在库作品")));
        m_results->setCurrentWidget(m_emptyState);
    } else {
        m_status->setText(label(QT_TRANSLATE_NOOP("Darkeye", "%1：%2 部作品缺失（共 %3 部在库作品）"))
                              .arg(fieldLabel).arg(entries.size()).arg(total));
    }
}

const DataQualityWidget::Entry *DataQualityWidget::entryAtRow(int row) const
{
    const auto *item = row >= 0 && m_details ? m_details->item(row, 0) : nullptr;
    if (item == nullptr)
        return nullptr;
    const int entryIndex = item->data(Qt::UserRole).toInt();
    const QList<Entry> *entries = nullptr;
    if (m_selectedField >= 0) {
        if (m_selectedField >= m_fieldMissing.size())
            return nullptr;
        entries = &m_fieldMissing.at(m_selectedField);
    } else {
        const int category = m_issues->currentRow();
        if (category < 0 || category >= IssueCount)
            return nullptr;
        entries = &m_entries.at(category);
    }
    if (entryIndex < 0 || entryIndex >= entries->size())
        return nullptr;
    return &entries->at(entryIndex);
}

void DataQualityWidget::openEntry(int row)
{
    const auto *entry = entryAtRow(row);
    if (entry == nullptr)
        return;
    switch (entry->target) {
    case Work:
        emit workRequested(entry->id, entry->field);
        break;
    case Actress:
    case Actor:
        emit personRequested(entry->target == Actress ? PersonKind::Actress : PersonKind::Actor, entry->id);
        break;
    case Tag:
        emit tagRequested(entry->id);
        break;
    case None:
        break;
    }
}

} // namespace darkeye
