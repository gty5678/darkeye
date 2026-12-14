#include "WorkspaceSelection.h"

#include "database/repositories/PersonRepository.h"
#include "database/repositories/WorkRepository.h"
#include "ui/components/ActressWorkTimeline.h"
#include "ui/pages/ForceDirectPage.h"

namespace darkeye
{
using Kind = WorkspaceSelection::Kind;
using Scope = WorkspaceSelection::Scope;

void applyGraphSelection(ForceDirectPage &graph, const WorkspaceSelection &selection, const QSqlDatabase &db)
{
    if (selection.scope == Scope::Hold) return;
    if (selection.scope == Scope::None) {
        graph.showEmptyGraph();
    } else if (selection.kind == Kind::Actor) {
        const auto ids = selection.scope == Scope::Single ? QSet<qint64>{selection.id} : selection.ids;
        graph.showFilteredWorks(PersonRepository(db).relatedWorkIds(PersonKind::Actor, ids));
    } else if (selection.scope == Scope::Single) {
        const auto prefix = selection.kind == Kind::Work ? u'w' : u'a';
        graph.setEgoGraph(prefix + QString::number(selection.id));
    } else if (selection.kind == Kind::Actress) {
        graph.showFilteredActresses(selection.ids);
    } else {
        graph.showFilteredWorks(selection.ids);
    }
}

void applyTimelineSelection(ActressWorkTimeline &timeline, const WorkspaceSelection &selection, const QSqlDatabase &db)
{
    if (selection.scope == Scope::Hold) return;
    if (selection.scope == Scope::FilteredSet) {
        timeline.setFilteredWorks(selection.works);
        return;
    }
    const PersonRepository people(db);
    if (selection.scope == Scope::Single && selection.kind == Kind::Work) {
        QList<PersonDetails> actresses;
        if (const auto work = WorkRepository(db).findDetailsById(selection.id)) {
            for (const auto &actress : work->actresses) {
                if (auto details = people.findDetails(PersonKind::Actress, actress.id))
                    actresses.append(std::move(*details));
            }
        }
        timeline.setActresses(actresses);
        return;
    }
    if (selection.scope == Scope::Single && selection.kind == Kind::Actress) {
        if (const auto person = people.findDetails(PersonKind::Actress, selection.id)) {
            timeline.setActress(*person);
            return;
        }
    }
    timeline.setWorks({});
}
} // namespace darkeye
