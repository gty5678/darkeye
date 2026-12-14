#include "WorkspaceContext.h"
#include "DataChangeNotifier.h"
#include "PageRegistry.h"
#include "PageRoutes.h"
#include "ui/components/ActressWorkTimeline.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "ui/pages/ActressBirthplacePage.h"
#include "ui/pages/ForceDirectPage.h"
#include "ui/pages/PersonDetailPage.h"
#include "ui/pages/PersonEditorPage.h"
#include "ui/pages/PersonPage.h"
#include "ui/pages/WorkPage.h"

#include <QScopedValueRollback>

namespace darkeye
{
WorkspaceContext::WorkspaceContext(myads::WorkspaceWidget *workspace, PageRegistry *registry,
                                   DataChangeNotifier &changes, QSqlDatabase publicDb, QObject *parent)
    : QObject(parent), m_workspace(workspace), m_publicDatabase(publicDb)
{
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged,
            this, &WorkspaceContext::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged,
            this, &WorkspaceContext::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged,
            this, &WorkspaceContext::updateLocalGraphFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activePaneChanged,
            this, &WorkspaceContext::updateTimelineFocus);
    connect(m_workspace, &myads::WorkspaceWidget::activeContentChanged,
            this, &WorkspaceContext::updateTimelineFocus);
    connect(m_workspace, &myads::WorkspaceWidget::layoutChanged,
            this, &WorkspaceContext::updateTimelineFocus);
    connect(&changes, &DataChangeNotifier::pagesUpdated, this, [this](const DataChangeSet &batch) {
        if (batch.workData() && (qobject_cast<PersonDetailPage *>(m_timelineSource.data())
                                || qobject_cast<PersonEditorPage *>(m_timelineSource.data())))
            updateTimeline();
        if (batch.has(WorksChanged)) {
            const auto *people = qobject_cast<PersonPage *>(m_localGraphSource.data());
            if (people && people->kind() == PersonKind::Actor) updateLocalGraph();
        }
    });
    connect(registry, &PageRegistry::shelfPageCreated, this, &WorkspaceContext::followShelf);
    connect(registry, &PageRegistry::workPageCreated, this, [this](WorkPage *works) {
        connect(works, &WorkPage::filteredWorksChanged, this, [this, works] { selectionChanged(works); });
    });
    connect(registry, &PageRegistry::personPageCreated, this, [this](PersonPage *people) {
        connect(people, &PersonPage::filteredPeopleChanged, this, [this, people] { selectionChanged(people); });
    });
    connect(registry, &PageRegistry::actressBirthplacePageCreated, this, [this](ActressBirthplacePage *page) {
        connect(page, &ActressBirthplacePage::selectedActressIdsChanged, this, [this, page] {
            if (m_localGraphSource == page) updateLocalGraph();
        });
    });
    connect(registry, &PageRegistry::actressWorkTimelineCreated, this, [this](ActressWorkTimeline *timeline) {
        m_timelinePage = timeline;
        connect(timeline, &ActressWorkTimeline::initialized, this, &WorkspaceContext::updateTimeline);
    });
    connect(registry, &PageRegistry::forceDirectPageCreated, this, [this](ForceDirectPage *graph) {
        m_localGraphPage = graph;
        updateLocalGraph();
        const auto openDvd = [this, source = QPointer(graph)](qint64 workId, bool expand) {
            if (!source || source != m_localGraphPage || workId <= 0) return;
            {
                // Activation and filter resets may both change the selection during navigation.
                const QScopedValueRollback openingWork(m_openingWorkFromGraph, true);
                emit openDvdRequested(workId, expand);
            }
            updateLocalGraph();
        };
        connect(graph, &ForceDirectPage::workRequested, this,
                [openDvd](qint64 workId) { openDvd(workId, true); }, Qt::QueuedConnection);
        connect(graph, &ForceDirectPage::dvdBrowseRequested, this,
                [openDvd](qint64 workId) { openDvd(workId, false); }, Qt::QueuedConnection);
    });
}

void WorkspaceContext::detach(QWidget *page)
{
    if (!page) return;
    if (m_localGraphPage == page) m_localGraphPage.clear();
    if (m_timelinePage == page) m_timelinePage.clear();
    if (m_localGraphSource == page) {
        m_localGraphSource.clear();
        updateLocalGraph();
    }
    if (m_timelineSource == page) {
        m_timelineSource.clear();
        updateTimeline();
    }
}

void WorkspaceContext::selectionChanged(QWidget *source)
{
    if (m_localGraphSource == source) updateLocalGraph();
    if (m_timelineSource == source) updateTimeline();
}

void WorkspaceContext::updateLocalGraphFocus()
{
    const auto *pane = m_workspace->activePane();
    if (!pane) return;
    const QString route = pane->currentContentId();
    const QString base = route.section(u'/', 0, 0);
    auto *page = pane->contentWidget(route);
    if (base == QStringLiteral("actress_detail") || base == QStringLiteral("modify_actress")
        || base == QStringLiteral("work_edit") || qobject_cast<WorkPage *>(page)
        || qobject_cast<PersonPage *>(page)
        || qobject_cast<ActressBirthplacePage *>(page)
        || qobject_cast<ShelfPage *>(page)) {
        m_localGraphSource = page;
        updateLocalGraph();
    } else if (route == QStringLiteral("local_graph") && !m_localGraphSource) {
        // The graph and its DVD source can share a pane, with the source tab hidden on restore.
        if (auto *shelf = qobject_cast<ShelfPage *>(pane->contentWidget(QStringLiteral("shelf")))) {
            m_localGraphSource = shelf;
            shelf->initialize();
            updateLocalGraph();
        }
    }
}

void WorkspaceContext::updateLocalGraph()
{
    if (!m_localGraphPage || m_openingWorkFromGraph) return;
    if (!m_localGraphSource) {
        m_localGraphPage->showEmptyGraph();
        return;
    }

    if (auto *works = qobject_cast<WorkPage *>(m_localGraphSource.data())) {
        m_localGraphPage->showFilteredWorks(works->filteredWorkIds());
    } else if (auto *people = qobject_cast<PersonPage *>(m_localGraphSource.data())) {
        if (people->kind() == PersonKind::Actress)
            m_localGraphPage->showFilteredActresses(people->filteredPersonIds());
        else
            m_localGraphPage->showFilteredWorks(people->relatedWorkIds());
    } else if (auto *birthplace = qobject_cast<ActressBirthplacePage *>(m_localGraphSource.data())) {
        m_localGraphPage->showFilteredActresses(birthplace->selectedActressIds());
    } else if (auto *shelf = qobject_cast<ShelfPage *>(m_localGraphSource.data())) {
        if (shelf->isReturningToShelf()) return;
        const qint64 id = shelf->graphWorkId();
        if (id > 0) m_localGraphPage->setEgoGraph(QStringLiteral("w%1").arg(id));
        else m_localGraphPage->showFilteredWorks(shelf->filteredWorkIds());
    } else if (auto *detail = qobject_cast<PersonDetailPage *>(m_localGraphSource.data())) {
        const auto id = detail->currentPersonId();
        if (id > 0) m_localGraphPage->setEgoGraph(QStringLiteral("a%1").arg(id));
        else m_localGraphPage->showEmptyGraph();
    } else {
        const QString route = m_localGraphSource->property("workspaceRoute").toString();
        const QChar prefix = route.startsWith(QStringLiteral("work_edit/")) ? u'w' : u'a';
        m_localGraphPage->setEgoGraph(prefix + route.section(u'/', 1));
    }
}

void WorkspaceContext::updateTimelineFocus()
{
    const auto sourceInPane = [](const myads::PaneWidget *pane) -> QWidget * {
        if (!pane) return nullptr;
        const QString route = pane->currentContentId();
        auto *page = pane->contentWidget(route);
        if (route.startsWith(QStringLiteral("actress_detail/"))
            || route.startsWith(QStringLiteral("modify_actress/"))
            || qobject_cast<WorkPage *>(page) || qobject_cast<ShelfPage *>(page))
            return page;
        return nullptr;
    };

    auto *source = sourceInPane(m_workspace->activePane());
    // A restored layout can start with the timeline active beside a source page.
    if (!source && !m_timelineSource && m_timelinePage) {
        for (const auto *pane : m_workspace->panes()) {
            source = sourceInPane(pane);
            if (source) break;
        }
    }
    if (!source || source == m_timelineSource) return;
    m_timelineSource = source;
    updateTimeline();
}

void WorkspaceContext::updateTimeline()
{
    if (!m_timelinePage || !m_timelinePage->isInitialized()) return;
    auto *source = m_timelineSource.data();
    if (auto *works = qobject_cast<WorkPage *>(source)) {
        m_timelinePage->setFilteredWorks(works->filteredWorks());
    } else if (auto *shelf = qobject_cast<ShelfPage *>(source)) {
        const qint64 workId = shelf->focusedWorkId();
        if (workId <= 0) {
            m_timelinePage->setFilteredWorks(shelf->filteredWorks());
            return;
        }
        QList<PersonDetails> actresses;
        const auto work = WorkRepository(m_publicDatabase).findDetailsById(workId);
        if (work) {
            const PersonRepository people(m_publicDatabase);
            actresses.reserve(work->actresses.size());
            for (const auto &actress : work->actresses) {
                if (auto details = people.findDetails(PersonKind::Actress, actress.id))
                    actresses.append(std::move(*details));
            }
        }
        m_timelinePage->setActresses(actresses);
    } else {
        auto *detail = qobject_cast<PersonDetailPage *>(source);
        const auto personId = detail ? detail->currentPersonId()
            : source ? source->property("workspaceRoute").toString().section(u'/', 1).toLongLong() : 0;
        const auto details = source
            ? PersonRepository(m_publicDatabase).findDetails(PersonKind::Actress, personId)
            : std::nullopt;
        if (details) m_timelinePage->setActress(*details);
        else m_timelinePage->setWorks({});
    }
}

void WorkspaceContext::followShelf(ShelfPage *shelf)
{
    connect(shelf, &ShelfPage::filteredWorksChanged, this, [this, shelf] {
        if (m_timelineSource == shelf) updateTimeline();
    });
    connect(shelf, &ShelfPage::focusedWorkChanged, this, [this, shelf = QPointer(shelf)] {
        if (!shelf) return;
        const auto route = shelf->property("workspaceRoute").toString();
        const auto *owner = m_workspace->findPaneByContentId(route);
        if (!owner || owner->contentWidget(route) != shelf) return;
        if (m_timelineSource == shelf) updateTimeline();

        const auto workId = shelf->focusedWorkId();
        auto *pane = m_workspace->findPaneByContentId(actressSwitchRoute);
        if (workId <= 0 || !pane) return;
        auto *detail = static_cast<PersonDetailPage *>(pane->contentWidget(actressSwitchRoute));
        const auto work = WorkRepository(m_publicDatabase).findDetailsById(workId);
        if (!work) return;
        const auto actressId = work->actresses.isEmpty() ? 0 : work->actresses.first().id;
        if (detail->currentPersonId() == actressId) return;
        if (actressId == 0) detail->clearPerson();
        else if (!detail->showPerson(actressId, false)) return;
        emit switchingPersonChanged();
        selectionChanged(detail);
    }, Qt::QueuedConnection);
    connect(shelf, &ShelfPage::graphContextChanged, this, [this, shelf = QPointer(shelf)] {
        if (shelf && m_localGraphSource == shelf) updateLocalGraph();
    }, Qt::QueuedConnection);
}
} // namespace darkeye
