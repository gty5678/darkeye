#pragma once

#include <QMap>
#include <QStyledItemDelegate>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <optional>

class QAbstractItemView;
class QFrame;
class QHelpEvent;
class QPainter;

namespace darkeye
{

// Single ordered definition for the 15 work completeness fields. Labels and
// missing-field details are translated with the "Darkeye" context.
struct WorkCompletenessField final
{
    QString key;
    QString label;
    QString missingDetail;
    QString editFocus;
    bool countedInSummary = true;
};

[[nodiscard]] const QVector<WorkCompletenessField> &workCompletenessFields();
[[nodiscard]] const QStringList &workCompletenessKeys();
[[nodiscard]] const QStringList &workCompletenessLabels();

class WorkCompletenessLedStrip final : public QWidget
{
public:
    explicit WorkCompletenessLedStrip(
        const std::optional<QMap<QString, bool>> &completeness = std::nullopt,
        QWidget *parent = nullptr);

    void setCompleteness(const std::optional<QMap<QString, bool>> &completeness);

private:
    QList<QWidget *> m_cells;
    QList<QFrame *> m_indicators;
};

class WorkCompletenessBitsDelegate final : public QStyledItemDelegate
{
public:
    enum class Shape { Square, Diamond };

    explicit WorkCompletenessBitsDelegate(QObject *parent = nullptr);
    WorkCompletenessBitsDelegate(QStringList labels, Shape shape, QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem &option,
                                 const QModelIndex &index) const override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option,
                   const QModelIndex &index) override;

    [[nodiscard]] static QString normalizeBits(const QVariant &value);
    [[nodiscard]] static QString tooltipForBits(const QString &bits);

private:
    QStringList m_labels;
    Shape m_shape;
};

} // namespace darkeye
