#include "WorkspaceContext.h"
#include "DataChangeNotifier.h"
#include "PageRegistry.h"
#include "ui/components/ActressWorkTimeline.h"
#include "ui/layouts/myads/WorkspaceWidget.h"
#include "ui/pages/ForceDirectPage.h"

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
        if (batch.workData() && m_timelineUsesPerson) updateTimeline();
        if ((batch.has(WorksChanged) || batch.has(ActorsChanged)) && m_graphUsesActors) updateLocalGraph();
    });
    connect(registry, &PageRegistry::sourceCreated, this, &WorkspaceContext::registerSource);
    connect(registry, &PageRegistry::selectionChanged, this, &WorkspaceContext::selectionChanged);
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

void WorkspaceContext::registerSource(QWidget *page, const SelectionProvider &provider)
{
    m_sources.insert(page, provider);
    connect(page, &QObject::destroyed, this, [this, page] {
        // QPointer is already null during destroyed(). Closed tabs were detached earlier.
        if (!m_sources.remove(page)) return;
        if (!m_localGraphSource) updateLocalGraph();
        if (!m_timelineSource) updateTimeline();
    });
}

void WorkspaceContext::detach(QWidget *page)
{
    if (!page) return;
    m_sources.remove(page);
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

void WorkspaceContext::selectionChanged(QWidget *source, SelectionChannel channel)
{
    if (!source || !m_sources.contains(source)) return;
    if (channel != SelectionChannel::Timeline && m_localGraphSource == source) updateLocalGraph();
    if (channel != SelectionChannel::Graph && m_timelineSource == source) updateTimeline();
}

void WorkspaceContext::updateLocalGraphFocus()
{
    const auto *pane = m_workspace->activePane();
    if (!pane) return;
    auto *page = pane->contentWidget(pane->currentContentId());
    if (m_sources.value(page).graph) {
        m_localGraphSource = page;
        updateLocalGraph();
    } else if (page && page == m_localGraphPage && !m_localGraphSource) {
        // Restore a hidden primary source sharing the graph pane.
        for (const auto &id : pane->contentIds()) {
            auto *candidate = pane->contentWidget(id);
            const auto prepare = m_sources.value(candidate).prepareOnRestore;
            if (!prepare) continue;
            m_localGraphSource = candidate;
            prepare();
            updateLocalGraph();
            break;
        }
    }
}

void WorkspaceContext::updateLocalGraph()
{
    if (!m_localGraphPage || m_openingWorkFromGraph) return;
    const auto source = m_localGraphSource;
    const auto read = m_sources.value(source).graph;
    const auto selection = read ? read() : WorkspaceSelection{};
    if (!m_localGraphPage || (read && !source) || source != m_localGraphSource) return;
    m_graphUsesActors = selection.kind == WorkspaceSelection::Kind::Actor;
    applyGraphSelection(*m_localGraphPage, selection, m_publicDatabase);
}

void WorkspaceContext::updateTimelineFocus()
{
    const auto sourceInPane = [this](const myads::PaneWidget *pane) -> QWidget * {
        if (!pane) return nullptr;
        auto *page = pane->contentWidget(pane->currentContentId());
        return m_sources.value(page).timeline ? page : nullptr;
    };
    auto *source = sourceInPane(m_workspace->activePane());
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
    const auto source = m_timelineSource;
    const auto read = m_sources.value(source).timeline;
    const auto selection = read ? read() : WorkspaceSelection{};
    if (!m_timelinePage || (read && !source) || source != m_timelineSource) return;
    m_timelineUsesPerson = selection.kind == WorkspaceSelection::Kind::Actress;
    applyTimelineSelection(*m_timelinePage, selection, m_publicDatabase);
}
} // namespace darkeye
