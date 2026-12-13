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
#include <utility>

namespace darkeye
{
namespace
{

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

const QStringList &workCompletenessKeys()
{
    static const QStringList keys = {
        QStringLiteral("cover"),       QStringLiteral("actress"),
        QStringLiteral("actor"),       QStringLiteral("director"),
        QStringLiteral("release_date"), QStringLiteral("runtime"),
        QStringLiteral("tag"),         QStringLiteral("cn_title"),
        QStringLiteral("jp_title"),    QStringLiteral("cn_story"),
        QStringLiteral("jp_story"),    QStringLiteral("maker"),
        QStringLiteral("label"),       QStringLiteral("series"),
        QStringLiteral("fanart"),
    };
    return keys;
}

const QStringList &workCompletenessLabels()
{
    static const QStringList labels = {
        QCoreApplication::translate("Darkeye", "封面"),     QCoreApplication::translate("Darkeye", "女优"),     QCoreApplication::translate("Darkeye", "男优"),
        QCoreApplication::translate("Darkeye", "导演"),     QCoreApplication::translate("Darkeye", "发售日"),   QCoreApplication::translate("Darkeye", "时长"),
        QCoreApplication::translate("Darkeye", "标签"),     QCoreApplication::translate("Darkeye", "中文标题"), QCoreApplication::translate("Darkeye", "日文标题"),
        QCoreApplication::translate("Darkeye", "中文简介"), QCoreApplication::translate("Darkeye", "日文简介"), QCoreApplication::translate("Darkeye", "片商"),
        QCoreApplication::translate("Darkeye", "厂牌"),     QCoreApplication::translate("Darkeye", "系列"),     QCoreApplication::translate("Darkeye", "剧照"),
    };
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
