#include "dvd_scene/DvdShelfController.h"
#include <algorithm>
#include <QImageReader>
#include <QCache>
#include <QFileInfo>
#include <QDateTime>
#include <cmath>
#include <limits>
#include <optional>

namespace darkeye::dvd_scene {
float DvdShelfController::standardCenter(int index)
{
    return index*spacing+0.006707f;
}

static std::optional<CaseSize> readCaseSize(const QString &path)
{
    // Refiltering the collection should not reopen every JPEG.
    struct Entry { qint64 bytes,modified; CaseSize size; };
    static thread_local QCache<QString,Entry> cache(16384);
    const QFileInfo file(path);
    if(!file.isFile()) return {};
    if(isFc2Cover(file.fileName())) return CaseSize::Single;
    const auto bytes=file.size(),modified=file.lastModified().toMSecsSinceEpoch();
    if(const auto *entry=cache.object(path);entry && entry->bytes==bytes && entry->modified==modified)
        return entry->size;
    QImageReader reader(path);
    auto size=reader.size();
    if(!size.isValid()) return {};
    if(reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)) size.transpose();
    const auto result=caseSizeFor(size.width(),size.height());
    cache.insert(path,new Entry{bytes,modified,result});
    return result;
}

bool DvdShelfController::setItems(QList<DvdItemViewModel> items, QString *error)
{
    QHash<QString,int> indices;
    if (items.size() > std::numeric_limits<int>::max()) {
        if (error) *error = QStringLiteral("Too many DVD items");
        return false;
    }
    std::stable_sort(items.begin(),items.end(),[](const auto &a,const auto &b) {
        return a.displayOrder < b.displayOrder;
    });
    for (int i=0;i<items.size();++i) {
        const auto &id=items[i].stableId;
        if (id.isEmpty() || indices.contains(id)) {
            if (error) *error = QStringLiteral("DVD IDs must be nonempty and unique: %1").arg(id);
            return false;
        }
        indices.insert(id,i);
    }
    QHash<QString,CaseSize> sizes;
    m_centers.clear();
    m_centers.reserve(items.size());
    m_offsets.clear();
    m_offsets.reserve(items.size());
    qint64 extra=0;
    for(int i=0;i<items.size();++i) {
        auto &item=items[i];
        item.caseSize=CaseSize::Single;
        for(const auto &path:{item.alternateCoverPath,item.coverPath}) {
            if(path.isEmpty()) continue;
            if(!sizes.contains(path)) {
                const auto size=readCaseSize(path);
                if(!size) continue;
                sizes.insert(path,*size);
            }
            item.caseSize=sizes.value(path);
            break;
        }
        const int mm=extraMillimeters(item.caseSize);
        const float shift=float((extra+mm*0.5)*0.001);
        m_offsets.append(i*spacing+shift);
        m_centers.append(standardCenter(i)+shift);
        extra+=mm;
    }
    m_items=std::move(items);
    m_indices=std::move(indices);
    return true;
}

bool DvdShelfController::updateItem(const DvdItemViewModel &item, QString *error)
{
    const int index=indexOf(item.stableId);
    if (index<0) {
        if (error) *error=QStringLiteral("Unknown DVD ID: %1").arg(item.stableId);
        return false;
    }
    auto items=m_items;
    items[index]=item;
    return setItems(std::move(items),error);
}
int DvdShelfController::indexOf(const QString &id) const { return m_indices.value(id,-1); }

int DvdShelfController::nearest(float offset) const
{
    const auto begin=m_offsets.cbegin(),end=m_offsets.cend();
    const auto it=std::lower_bound(begin,end,offset);
    if(it==begin) return 0;
    if(it==end || offset-*(it-1)<*it-offset) return int(it-begin)-1;
    return int(it-begin);
}

std::pair<int,int> DvdShelfController::visibleRange(float offset, float halfWidth) const
{
    const auto begin=m_offsets.cbegin(),end=m_offsets.cend();
    auto first=std::lower_bound(begin,end,offset-halfWidth);
    auto last=std::upper_bound(first,end,offset+halfWidth);
    if(first!=begin && *(first-1)+extraHalf(int(first-begin)-1)>=offset-halfWidth) --first;
    if(last!=end && *last-extraHalf(int(last-begin))<=offset+halfWidth) ++last;
    return {int(first-begin),int(last-first)};
}

float DvdShelfController::clampShelfOffset(float offset) const
{
    if (!std::isfinite(offset)) return 0;
    return std::clamp(offset,0.0f,lastOffset());
}
} // namespace darkeye::dvd_scene
