#include "ui/components/WorkCompletenessIndicators.h"

#include <QCoreApplication>
#include <QAbstractItemView>
#include <QFrame>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QPainter>
#include <QStyle>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <utility>

namespace darkeye
{
namespace
{

struct WorkCompletenessFieldSource final
{
    const char *key;
    const char *label;
    const char *missingDetail;
    const char *editFocus;
    bool countedInSummary;
};

constexpr auto workCompletenessFieldSources = std::to_array<WorkCompletenessFieldSource>({
    {"cover", QT_TRANSLATE_NOOP("Darkeye", "封面"),
     QT_TRANSLATE_NOOP("Darkeye", "缺少本地封面"), "cover", true},
    {"actress", QT_TRANSLATE_NOOP("Darkeye", "女优"),
     QT_TRANSLATE_NOOP("Darkeye", "未关联女优"), "WorkActressSelector", true},
    {"actor", QT_TRANSLATE_NOOP("Darkeye", "男优"),
     QT_TRANSLATE_NOOP("Darkeye", "未关联男优"), "WorkActorSelector", true},
    {"director", QT_TRANSLATE_NOOP("Darkeye", "导演"),
     QT_TRANSLATE_NOOP("Darkeye", "未填写导演"), "WorkDirectorInput", true},
    {"release_date", QT_TRANSLATE_NOOP("Darkeye", "发售日"),
     QT_TRANSLATE_NOOP("Darkeye", "发行日期缺失或无效"), "WorkReleaseDateInput", true},
    {"runtime", QT_TRANSLATE_NOOP("Darkeye", "时长"),
     QT_TRANSLATE_NOOP("Darkeye", "时长未填写或无效"), "WorkRuntimeInput", true},
    {"tag", QT_TRANSLATE_NOOP("Darkeye", "标签"),
     QT_TRANSLATE_NOOP("Darkeye", "未关联标签"), "WorkTagSelector", true},
    {"cn_title", QT_TRANSLATE_NOOP("Darkeye", "中文标题"),
     QT_TRANSLATE_NOOP("Darkeye", "未填写中文标题"), "WorkChineseTitleInput", false},
    {"jp_title", QT_TRANSLATE_NOOP("Darkeye", "日文标题"),
     QT_TRANSLATE_NOOP("Darkeye", "未填写日文标题"), "WorkJapaneseTitleInput", true},
    {"cn_story", QT_TRANSLATE_NOOP("Darkeye", "中文简介"),
     QT_TRANSLATE_NOOP("Darkeye", "未填写中文简介"), "WorkChineseStoryInput", false},
    {"jp_story", QT_TRANSLATE_NOOP("Darkeye", "日文简介"),
     QT_TRANSLATE_NOOP("Darkeye", "未填写日文简介"), "WorkJapaneseStoryInput", true},
    {"maker", QT_TRANSLATE_NOOP("Darkeye", "片商"),
     QT_TRANSLATE_NOOP("Darkeye", "未关联片商"), "WorkMakerInput", true},
    {"label", QT_TRANSLATE_NOOP("Darkeye", "厂牌"),
     QT_TRANSLATE_NOOP("Darkeye", "未关联厂牌"), "WorkLabelInput", true},
    {"series", QT_TRANSLATE_NOOP("Darkeye", "系列"),
     QT_TRANSLATE_NOOP("Darkeye", "未关联系列"), "WorkSeriesInput", true},
    {"fanart", QT_TRANSLATE_NOOP("Darkeye", "剧照"),
     QT_TRANSLATE_NOOP("Darkeye", "缺少剧照"), "fanart", true},
});

constexpr int cellSize = 10;
constexpr int cellGap = 1;

const QColor unknownColor(QStringLiteral("#888888"));
const QColor availableColor(QStringLiteral("#27ae60"));
const QColor missingColor(QStringLiteral("#c0392b"));

QString normalizedBits(const QVariant &value, qsizetype count)
{
    const QString bits = value.toString().trimmed();
    if (bits.size() == count
        && std::all_of(bits.cbegin(), bits.cend(), [](QChar bit) { return bit == u'0' || bit == u'1'; }))
    {
        return bits;
    }
    return QString(count, u'?');
}

QString bitsTooltip(const QString &bits, const QStringList &labels)
{
    const QString normalized = normalizedBits(bits, labels.size());
    if (normalized.contains(u'?'))
        return QCoreApplication::translate("Darkeye", "库内完整度\n未检测");

    QStringList missing;
    for (qsizetype index = 0; index < normalized.size(); ++index)
        if (normalized.at(index) == u'0')
            missing.append(labels.at(index));

    if (missing.isEmpty())
        return QCoreApplication::translate("Darkeye", "库内完整度 %1/%2\n信息完整")
            .arg(labels.size()).arg(labels.size());

    return QCoreApplication::translate("Darkeye", "库内完整度 %1/%2\n缺：%3")
        .arg(labels.size() - missing.size())
        .arg(labels.size())
        .arg(missing.join(u'、'));
}

} // namespace

const QVector<WorkCompletenessField> &workCompletenessFields()
{
    static const QVector<WorkCompletenessField> fields = [] {
        QVector<WorkCompletenessField> result;
        result.reserve(qsizetype(workCompletenessFieldSources.size()));
        for (const auto &source : workCompletenessFieldSources)
        {
            result.append({
                QString::fromLatin1(source.key),
                QCoreApplication::translate("Darkeye", source.label),
                QCoreApplication::translate("Darkeye", source.missingDetail),
                QString::fromLatin1(source.editFocus),
                source.countedInSummary,
            });
        }
        return result;
    }();
    return fields;
}

const QStringList &workCompletenessKeys()
{
    static const QStringList keys = [] {
        QStringList result;
        for (const auto &field : workCompletenessFields())
            result.append(field.key);
        return result;
    }();
    return keys;
}

const QStringList &workCompletenessLabels()
{
    static const QStringList labels = [] {
        QStringList result;
        for (const auto &field : workCompletenessFields())
            result.append(field.label);
        return result;
    }();
    return labels;
}

WorkCompletenessLedStrip::WorkCompletenessLedStrip(
    const std::optional<QMap<QString, bool>> &completeness, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("WorkCompletenessLedStrip"));
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(cellGap);

    for (const QString &key : workCompletenessKeys())
    {
        auto *cell = new QWidget(this);
        cell->setObjectName(QStringLiteral("WorkCompletenessCell_%1").arg(key));
        cell->setFixedSize(14, 14);
        cell->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        cell->setCursor(Qt::PointingHandCursor);

        auto *outer = new QVBoxLayout(cell);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);
        outer->addStretch();
        auto *inner = new QHBoxLayout;
        inner->setContentsMargins(0, 0, 0, 0);
        inner->setSpacing(0);
        inner->addStretch();
        auto *indicator = new QFrame(cell);
        indicator->setObjectName(QStringLiteral("WorkCompletenessIndicator_%1").arg(key));
        indicator->setFixedSize(cellSize, cellSize);
        indicator->setAttribute(Qt::WA_TransparentForMouseEvents);
        inner->addWidget(indicator);
        inner->addStretch();
        outer->addLayout(inner);
        outer->addStretch();
        layout->addWidget(cell);
        m_cells.append(cell);
        m_indicators.append(indicator);
    }
    setCompleteness(completeness);
}

void WorkCompletenessLedStrip::setCompleteness(
    const std::optional<QMap<QString, bool>> &completeness)
{
    const QStringList &keys = workCompletenessKeys();
    const QStringList &labels = workCompletenessLabels();
    for (int index = 0; index < keys.size(); ++index)
    {
        QString color = unknownColor.name();
        QString state = QCoreApplication::translate("Darkeye", "未检测");
        if (completeness.has_value())
        {
            const bool available = completeness->value(keys.at(index), false);
            color = (available ? availableColor : missingColor).name();
            state = available ? QCoreApplication::translate("Darkeye", "已有") : QCoreApplication::translate("Darkeye", "暂无");
        }
        m_indicators.at(index)->setStyleSheet(
            QStringLiteral("QFrame { background-color: %1; border-radius: 0; }").arg(color));
        m_cells.at(index)->setToolTip(
            QCoreApplication::translate("Darkeye", "%1\n（库内完整度）%2").arg(labels.at(index), state));
        m_cells.at(index)->setProperty("completenessState", state);
    }
}

WorkCompletenessBitsDelegate::WorkCompletenessBitsDelegate(QObject *parent)
    : WorkCompletenessBitsDelegate(workCompletenessLabels(), Shape::Square, parent)
{
}

WorkCompletenessBitsDelegate::WorkCompletenessBitsDelegate(QStringList labels, Shape shape, QObject *parent)
    : QStyledItemDelegate(parent), m_labels(std::move(labels)), m_shape(shape)
{
}

void WorkCompletenessBitsDelegate::paint(QPainter *painter,
                                         const QStyleOptionViewItem &option,
                                         const QModelIndex &index) const
{
    const QString bits = normalizedBits(index.data(Qt::DisplayRole), m_labels.size());
    const bool diamond = m_shape == Shape::Diamond;
    painter->save();
    painter->setClipRect(option.rect, Qt::IntersectClip);
    painter->setRenderHint(QPainter::Antialiasing, diamond);
    if (option.state.testFlag(QStyle::State_Selected))
    {
        painter->fillRect(option.rect, option.palette.highlight());
    }

    const int width = int(bits.size()) * (cellSize + cellGap) - cellGap;
    const int startX = option.rect.x() + qMax(0, (option.rect.width() - width) / 2);
    const int startY = option.rect.y() + qMax(0, (option.rect.height() - cellSize) / 2);
    for (int bitIndex = 0; bitIndex < bits.size(); ++bitIndex)
    {
        QColor color = unknownColor;
        if (bits.at(bitIndex) == u'1')
        {
            color = availableColor;
        }
        else if (bits.at(bitIndex) == u'0')
        {
            color = missingColor;
        }
        const int x = startX + bitIndex * (cellSize + cellGap);
        if (diamond)
        {
            constexpr int half = cellSize / 2;
            const QPoint points[] = {{x + half, startY}, {x + cellSize, startY + half},
                                     {x + half, startY + cellSize}, {x, startY + half}};
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            painter->drawConvexPolygon(points, 4);
        }
        else
            painter->fillRect(QRect(x, startY, cellSize, cellSize), color);
    }
    painter->restore();
}

QSize WorkCompletenessBitsDelegate::sizeHint(const QStyleOptionViewItem &option,
                                             const QModelIndex &) const
{
    const int width = int(m_labels.size()) * (cellSize + cellGap) - cellGap;
    return {width + 6, qMax(option.fontMetrics.height() + 2, cellSize + 4)};
}

bool WorkCompletenessBitsDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view,
                                             const QStyleOptionViewItem &option,
                                             const QModelIndex &index)
{
    if (event != nullptr && event->type() == QEvent::ToolTip)
    {
        QToolTip::showText(event->globalPos(),
                           bitsTooltip(index.data(Qt::DisplayRole).toString(), m_labels), view);
        return true;
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

QString WorkCompletenessBitsDelegate::normalizeBits(const QVariant &value)
{
    return normalizedBits(value, workCompletenessLabels().size());
}

QString WorkCompletenessBitsDelegate::tooltipForBits(const QString &bits)
{
    return bitsTooltip(bits, workCompletenessLabels());
}

} // namespace darkeye
