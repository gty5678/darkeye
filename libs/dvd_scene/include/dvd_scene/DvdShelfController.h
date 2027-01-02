#pragma once
#include "DvdItemViewModel.h"
#include <QList>
#include <QHash>
#include <utility>

namespace darkeye::dvd_scene {
class DvdShelfController {
public:
    static constexpr float spacing = 0.0145f;
    float offsetAt(int index) const { return m_offsets.value(index); }
    float extraHalf(int index) const { return extraMillimeters(m_items[index].caseSize)*0.0005f; }
    static float standardCenter(int index);
    float center(int index) const { return m_centers.value(index); }
    float lastOffset() const { return offsetAt(int(m_items.size())-1); }
    int nearest(float offset) const;
    bool setItems(QList<DvdItemViewModel> items, QString *error = nullptr);
    bool updateItem(const DvdItemViewModel &item, QString *error = nullptr);
    [[nodiscard]] const QList<DvdItemViewModel> &items() const { return m_items; }
    [[nodiscard]] int indexOf(const QString &stableId) const;
    [[nodiscard]] std::pair<int,int> visibleRange(float offset, float halfWidth) const;
    [[nodiscard]] float clampShelfOffset(float offset) const;
private:
    QList<float> m_offsets,m_centers;
    QList<DvdItemViewModel> m_items;
    QHash<QString,int> m_indices;
};
} // namespace darkeye::dvd_scene
