#pragma once

#include <QObject>
#include <QSet>
#include <QSqlDatabase>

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
    ResourcesChanged = 0x100,
    WorkMetadataChanged = 0x200,
    SeriesChanged = 0x400,
    ActressMetadataChanged = 0x800,
};
Q_DECLARE_FLAGS(WorkspaceChanges, WorkspaceChange)

struct DataChangeSet
{
    WorkspaceChanges flags;
    QSet<qint64> workIds;
    QSet<qint64> resourceIds;
    bool allWorks = false;
    bool allResources = false;

    bool has(WorkspaceChange flag) const { return flags.testFlag(flag); }
    bool actresses() const { return has(ActressesChanged) || has(ActressMetadataChanged); }
    bool people() const { return actresses() || has(ActorsChanged); }
    bool workContent() const { return has(WorksChanged) || has(ResourcesChanged) || has(WorkMetadataChanged); }
    bool workData() const
    {
        return workContent() || people() || has(TagsChanged) || has(ReferencesChanged);
    }
    bool fullGraph() const { return allWorks || has(ActressesChanged) || has(SeriesChanged); }
    void merge(const DataChangeSet &other)
    {
        flags |= other.flags;
        allResources |= other.allResources;
        if (allResources) resourceIds.clear();
        else resourceIds.unite(other.resourceIds);
        allWorks |= other.allWorks;
        if (allWorks) workIds.clear();
        else workIds.unite(other.workIds);
    }
    void add(WorkspaceChanges changes, qint64 workId = 0)
    {
        flags |= changes;
        if (changes.testFlag(ResourcesChanged)) {
            if (workId <= 0) {
                allResources = true;
                resourceIds.clear();
            } else if (!allResources) resourceIds.insert(workId);
        }
        if (!changes.testFlag(WorksChanged)) return;
        if (workId <= 0) {
            allWorks = true;
            workIds.clear();
        } else if (!allWorks) workIds.insert(workId);
    }
};

// One commit signal, scoped by database identity across SQLite connections.
// Use Transaction for enclosing writes so released savepoints remain provisional.
class DatabaseChanges final : public QObject
{
    Q_OBJECT
public:
    static DatabaseChanges &instance();
    static QString identity(const QSqlDatabase &db);
    static void record(const QSqlDatabase &db, WorkspaceChanges flags, qint64 workId = 0);
signals:
    void committed(const QString &database, const DataChangeSet &changes);
};

} // namespace darkeye

Q_DECLARE_METATYPE(darkeye::DataChangeSet)
