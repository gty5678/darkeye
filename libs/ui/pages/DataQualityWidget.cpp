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
#include <QSqlError>
#include <QSqlQuery>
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

    QString error;
    qint64 total = 0;
    qint64 complete = 0;
    qint64 withCover = 0;
    const auto read = [&](const QString &sql, auto consume) {
        if (!error.isEmpty())
            return;
        QSqlQuery query(m_database);
        query.setForwardOnly(true);
        if (query.exec(sql)) {
            while (query.next())
                consume(query);
        }
        if (query.lastError().isValid())
            error = query.lastError().text();
    };

    read(QStringLiteral(
        "WITH actress_credits AS ("
        "SELECT DISTINCT r.work_id FROM work_actress_relation r JOIN actress USING (actress_id)), "
        "actor_credits AS ("
        "SELECT DISTINCT r.work_id FROM work_actor_relation r JOIN actor USING (actor_id)) "
        "SELECT w.work_id, w.serial_number, w.release_date, w.runtime, "
        "w.image_url, w.image2_url, w.cn_title, w.jp_title, w.zh_tw_title, w.ko_title, "
        "w.director, w.jp_story, "
        "m.maker_id IS NOT NULL AS has_maker, l.label_id IS NOT NULL AS has_label, "
        "s.series_id IS NOT NULL AS has_series, "
        "ac.work_id IS NOT NULL AS has_actress, oc.work_id IS NOT NULL AS has_actor, "
        "EXISTS (SELECT 1 FROM work_tag_relation r JOIN tag USING (tag_id) WHERE r.work_id=w.work_id) AS has_tag, "
        "EXISTS (SELECT 1 FROM work_fanart f WHERE f.work_id=w.work_id) AS has_fanart "
        "FROM work w "
        "LEFT JOIN maker m ON m.maker_id=w.maker_id "
        "LEFT JOIN label l ON l.label_id=w.label_id "
        "LEFT JOIN series s ON s.series_id=w.series_id "
        "LEFT JOIN actress_credits ac ON ac.work_id=w.work_id "
        "LEFT JOIN actor_credits oc ON oc.work_id=w.work_id "
        "WHERE COALESCE(w.is_deleted, 0)=0 ORDER BY w.serial_number"),
        [&](const QSqlQuery &q) {
            const auto id = q.value(0).toLongLong();
            const auto name = q.value(1).toString();
            const auto date = q.value(2).toString().trimmed();
            const auto parsedDate = QDate::fromString(date, Qt::ISODate);
            const bool validDate = parsedDate.isValid() && parsedDate.toString(Qt::ISODate) == date;
            const bool hasRuntime = q.value(3).toLongLong() > 0;
            bool hasTitle = false;
            for (int column = 6; column <= 9; ++column)
                hasTitle |= !q.value(column).toString().trimmed().isEmpty();
            const auto hasLocalCover = [this](const QString &storedPath) {
                const QFileInfo file(utils::preferredCoverPath(m_coverDirectory, storedPath, {}));
                return file.isNativePath() && file.isFile();
            };
            const bool hasCover = hasLocalCover(q.value(5).toString()) || hasLocalCover(q.value(4).toString());
            const bool hasJapaneseTitle = !q.value(7).toString().trimmed().isEmpty();
            const bool hasDirector = !q.value(10).toString().trimmed().isEmpty();
            const bool hasJapaneseStory = !q.value(11).toString().trimmed().isEmpty();
            ++total;
            // Match the indicator order from workCompletenessKeys(), omitting Chinese title and synopsis.
            const std::array fields{
                hasCover, q.value(QStringLiteral("has_actress")).toBool(), q.value(QStringLiteral("has_actor")).toBool(),
                hasDirector, validDate, hasRuntime, q.value(QStringLiteral("has_tag")).toBool(),
                hasJapaneseTitle, hasJapaneseStory, q.value(QStringLiteral("has_maker")).toBool(),
                q.value(QStringLiteral("has_label")).toBool(), q.value(QStringLiteral("has_series")).toBool(),
                q.value(QStringLiteral("has_fanart")).toBool(),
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
            if (!validDate)
                m_entries[Dates].append({name, date.isEmpty() ? label(QT_TRANSLATE_NOOP("Darkeye", "未填写发行日期")) : date,
                                         Work, id, QStringLiteral("WorkReleaseDateInput")});
            if (!hasTitle)
                m_entries[Titles].append({name, label(QT_TRANSLATE_NOOP("Darkeye", "各语言标题均为空")),
                                          Work, id, QStringLiteral("WorkJapaneseTitleInput")});
            if (!hasRuntime)
                m_entries[Runtimes].append({name, label(QT_TRANSLATE_NOOP("Darkeye", "时长未填写或无效")),
                                            Work, id, QStringLiteral("WorkRuntimeInput")});
            if (hasCover)
                ++withCover;
            else
                m_entries[Images].append({name, label(QT_TRANSLATE_NOOP("Darkeye", "缺少本地封面")), Work, id,
                                          QStringLiteral("cover")});
        });

    read(QStringLiteral(
        "SELECT w.work_id, w.serial_number, f.local_file FROM work_fanart f "
        "JOIN work w ON w.work_id=f.work_id WHERE COALESCE(w.is_deleted, 0)=0 "
        "AND NULLIF(TRIM(f.local_file), '') IS NOT NULL ORDER BY w.serial_number, f.position, f.fanart_id"),
        [&](const QSqlQuery &q) {
            const FanartEntry entry{.url = {}, .file = q.value(2).toString().trimmed(), .localPath = {}};
            if (entry.resolvedPath(m_fanartDirectory, m_coverDirectory).isEmpty())
                m_entries[Images].append({q.value(1).toString(), label(QT_TRANSLATE_NOOP("Darkeye", "缺少剧照文件 %1")).arg(entry.file),
                                          Work, q.value(0).toLongLong(), QStringLiteral("fanart")});
        });

    for (const auto target : {Actress, Actor}) {
        const auto table = target == Actress ? QStringLiteral("actress") : QStringLiteral("actor");
        const auto kind = target == Actress ? label(QT_TRANSLATE_NOOP("Darkeye", "女演员"))
                                            : label(QT_TRANSLATE_NOOP("Darkeye", "男演员"));
        QMap<QString, QSet<qint64>> byName;
        QMap<qint64, QString> displayNames;
        QSet<qint64> unlinked;
        read(QStringLiteral(
            "WITH linked AS (SELECT DISTINCT r.%1_id FROM work_%1_relation r "
            "JOIN work w ON w.work_id=r.work_id WHERE COALESCE(w.is_deleted,0)=0) "
            "SELECT p.%1_id, n.jp, n.cn, n.en, n.kana, n.zh_tw, n.ko, linked.%1_id IS NULL "
            "FROM %1 p LEFT JOIN %1_name n ON p.%1_id=n.%1_id "
            "LEFT JOIN linked ON linked.%1_id=p.%1_id "
            "ORDER BY p.%1_id, n.name_type DESC, n.%1_name_id").arg(table),
            [&](const QSqlQuery &q) {
                const auto id = q.value(0).toLongLong();
                if (q.value(7).toBool())
                    unlinked.insert(id);
                for (int column = 1; column <= 6; ++column) {
                    const auto name = q.value(column).toString().simplified();
                    if (name.isEmpty())
                        continue;
                    if (!displayNames.contains(id))
                        displayNames.insert(id, name);
                    byName[name.normalized(QString::NormalizationForm_KC).toCaseFolded()].insert(id);
                }
            });
        QMap<qint64, QStringList> matches;
        for (auto it = byName.cbegin(); it != byName.cend(); ++it) {
            if (it.value().size() > 1) {
                for (const auto id : it.value())
                    matches[id].append(it.key());
            }
        }
        const auto personLabel = [&](qint64 id) {
            return QStringLiteral("%1 · %2 (#%3)").arg(kind, displayNames.value(id, QStringLiteral("—"))).arg(id);
        };
        for (auto it = matches.cbegin(); it != matches.cend(); ++it)
            m_entries[Duplicates].append({personLabel(it.key()),
                                          label(QT_TRANSLATE_NOOP("Darkeye", "重名或共用别名：%1")).arg(it.value().join(QStringLiteral("、"))),
                                          target, it.key()});
        auto sortedIds = unlinked.values();
        std::sort(sortedIds.begin(), sortedIds.end());
        for (const auto id : sortedIds)
            m_entries[Unlinked].append({personLabel(id), label(QT_TRANSLATE_NOOP("Darkeye", "未关联任何在库作品")), target, id});
    }

    read(QStringLiteral(
        "SELECT t.tag_id, t.tag_name FROM tag t LEFT JOIN tag_type tt ON tt.tag_type_id=t.tag_type_id "
        "WHERE t.redirect_tag_id IS NULL AND tt.tag_type_id IS NULL ORDER BY t.tag_name"),
        [&](const QSqlQuery &q) {
            m_entries[Tags].append({q.value(1).toString(), label(QT_TRANSLATE_NOOP("Darkeye", "缺少有效标签分类")),
                                    Tag, q.value(0).toLongLong()});
        });

    read(QStringLiteral("PRAGMA foreign_key_check"), [&](const QSqlQuery &q) {
        const auto row = q.value(1);
        m_entries[Broken].append({
            row.isNull() ? q.value(0).toString() : QStringLiteral("%1 #%2").arg(q.value(0).toString(), row.toString()),
            label(QT_TRANSLATE_NOOP("Darkeye", "引用的 %1 记录不存在（外键 %2）")).arg(q.value(2).toString(), q.value(3).toString())});
    });

    m_error = std::move(error);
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
