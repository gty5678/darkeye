#pragma once

#include <QObject>
#include <QSet>

namespace darkeye
{
enum WorkspaceChange {
    WorksChanged = 0x01,
    ActressesChanged = 0x02,
    ActorsChanged = 0x04,
    TagsChanged = 0x08,
    ReferencesChanged = 0x10,
    WorkFavoritesChanged = 0x20,
    ActressFavoritesChanged = 0x40,
    PersonalRecordsChanged = 0x80,
};
Q_DECLARE_FLAGS(WorkspaceChanges, WorkspaceChange)

struct DataChangeSet
{
    WorkspaceChanges flags;
    QSet<qint64> workIds;
    bool allWorks = false;

    bool has(WorkspaceChange flag) const { return flags.testFlag(flag); }
    bool people() const { return has(ActressesChanged) || has(ActorsChanged); }
    bool workData() const { return has(WorksChanged) || people() || has(TagsChanged) || has(ReferencesChanged); }
    bool fullGraph() const
    {
        return allWorks || people() || has(TagsChanged) || has(ReferencesChanged)
            || has(WorkFavoritesChanged) || has(ActressFavoritesChanged);
    }
};

// Publish from the owning event loop, after a successful write. Worker signals
// must use this object as the receiver so their deliveries are queued to it.
class DataChangeNotifier final : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    void publish(WorkspaceChanges flags, qint64 workId = 0);
    void unsubscribe(QObject *receiver);

signals:
    void changed(const DataChangeSet &changes);
    // Linked panels read the refreshed selections only after page subscribers finish.
    void pagesUpdated(const DataChangeSet &changes);

private:
    DataChangeSet m_pending;
};

} // namespace darkeye

Q_DECLARE_METATYPE(darkeye::DataChangeSet)
