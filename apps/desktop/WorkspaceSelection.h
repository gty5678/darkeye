#pragma once

#include "domain/Work.h"

#include <QSet>
#include <functional>
#include <utility>

class QSqlDatabase;

namespace darkeye
{
class ActressWorkTimeline;
class ForceDirectPage;

enum class SelectionChannel { Graph, Timeline, Both };

struct WorkspaceSelection
{
    enum class Kind { Work, Actress, Actor };
    enum class Scope { None, Single, FilteredSet, ExplicitSet, Hold };

    Scope scope = Scope::None;
    Kind kind = Kind::Work;
    qint64 id = 0;
    QSet<qint64> ids;
    QList<WorkSummary> works;

    static WorkspaceSelection single(Kind kind, qint64 id)
    {
        return id > 0 ? WorkspaceSelection{Scope::Single, kind, id, {}, {}} : WorkspaceSelection{};
    }
    static WorkspaceSelection filtered(QList<WorkSummary> works)
    {
        return {Scope::FilteredSet, Kind::Work, 0, {}, std::move(works)};
    }
    static WorkspaceSelection nodes(Kind kind, QSet<qint64> ids, Scope scope = Scope::FilteredSet)
    {
        return {scope, kind, 0, std::move(ids), {}};
    }
};

// Missing channel means this source cannot take over that panel. Evaluate only
// for a live consumer, so graph focus never materializes timeline summaries.
struct SelectionProvider
{
    std::function<WorkspaceSelection()> graph;
    std::function<WorkspaceSelection()> timeline;
    std::function<void()> prepareOnRestore;
};

struct DataChangeSet;

// A consumer follows one focus channel. An absent refresh predicate means
// selection events alone drive it.
struct SelectionConsumer
{
    SelectionChannel channel;
    std::function<void(const WorkspaceSelection &)> apply;
    std::function<bool(const DataChangeSet &, WorkspaceSelection::Kind)> refresh;
    std::function<bool()> ready;
};

void applyGraphSelection(ForceDirectPage &graph, const WorkspaceSelection &selection, const QSqlDatabase &db);
void applyTimelineSelection(ActressWorkTimeline &timeline, const WorkspaceSelection &selection, const QSqlDatabase &db);
} // namespace darkeye
