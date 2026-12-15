#include "WorkspaceContext.h"
#include "DataChangeNotifier.h"
#include "PageRegistry.h"
#include "ui/layouts/myads/WorkspaceWidget.h"

#include <QScopedValueRollback>
#include <optional>

namespace darkeye
{
WorkspaceContext::WorkspaceContext(myads::WorkspaceWidget *workspace, PageRegistry *registry,
                                   DataChangeNotifier &changes, QObject *parent)
    : QObject(parent), m_workspace(workspace)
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
        dispatch(SelectionChannel::Graph, &batch);
        dispatch(SelectionChannel::Timeline, &batch);
    });
    connect(registry, &PageRegistry::sourceCreated, this, &WorkspaceContext::registerSource);
    connect(registry, &PageRegistry::selectionChanged, this, &WorkspaceContext::selectionChanged);
    connect(registry, &PageRegistry::consumerCreated, this, &WorkspaceContext::registerConsumer);
    connect(registry, &PageRegistry::consumerReady, this, [this](QWidget *page) {
        if (m_consumers.contains(page)) dispatch(m_consumers.value(page).channel, nullptr, page);
    });
    connect(registry, &PageRegistry::graphNavigationRequested, this,
            [this](QWidget *page, qint64 workId, bool expand) {
        if (!m_consumers.contains(page) || workId <= 0 || m_openingWorkFromGraph) return;
        {
            const QScopedValueRollback openingWork(m_openingWorkFromGraph, true);
            emit openDvdRequested(workId, expand);
        }
        dispatch(SelectionChannel::Graph);
    });
}

void WorkspaceContext::registerConsumer(QWidget *page, const SelectionConsumer &consumer)
{
    if (!page || !consumer.apply || consumer.channel == SelectionChannel::Both) return;
    m_consumers.insert(page, consumer);
    connect(page, &QObject::destroyed, this, [this, page] { m_consumers.remove(page); });
    dispatch(consumer.channel, nullptr, page);
}

bool WorkspaceContext::hasConsumer(SelectionChannel channel) const
{
    for (const auto &consumer : m_consumers)
        if (consumer.channel == channel) return true;
    return false;
}

void WorkspaceContext::dispatch(SelectionChannel channel, const DataChangeSet *batch, QWidget *only)
{
    const bool graph = channel == SelectionChannel::Graph;
    if (graph && m_openingWorkFromGraph) return;
    auto &state = graph ? m_graph : m_timeline;
    const auto revision = only ? state.revision : ++state.revision;
    const auto previousKind = state.kind;
    const auto source = state.source;
    const auto provider = m_sources.value(source);
    const auto &read = graph ? provider.graph : provider.timeline;
    // Snapshot keys only. Reading a selection or applying it can close another
    // tab or synchronously trigger a newer selection.
    std::optional<WorkspaceSelection> selection;
    for (auto *page : m_consumers.keys()) {
        if (only && page != only) continue;
        const auto consumer = m_consumers.value(page);
        if (!consumer.apply || consumer.channel != channel || (consumer.ready && !consumer.ready())) continue;
        if (batch && (!consumer.refresh || !consumer.refresh(*batch, previousKind))) continue;
        if (!selection) {
            selection = read ? read() : WorkspaceSelection{};
            if (revision != state.revision || (read && !source) || source != state.source) return;
            state.kind = selection->kind;
        }
        if (m_consumers.contains(page)) consumer.apply(*selection);
        if (revision != state.revision) return;
    }
}

void WorkspaceContext::registerSource(QWidget *page, const SelectionProvider &provider)
{
    m_sources.insert(page, provider);
    connect(page, &QObject::destroyed, this, [this, page] {
        // QPointer is already null during destroyed(). Closed tabs were detached earlier.
        if (!m_sources.remove(page)) return;
        if (!m_graph.source) dispatch(SelectionChannel::Graph);
        if (!m_timeline.source) dispatch(SelectionChannel::Timeline);
    });
}

void WorkspaceContext::detach(QWidget *page)
{
    if (!page) return;
    m_sources.remove(page);
    m_consumers.remove(page);
    if (m_graph.source == page) {
        m_graph.source.clear();
        dispatch(SelectionChannel::Graph);
    }
    if (m_timeline.source == page) {
        m_timeline.source.clear();
        dispatch(SelectionChannel::Timeline);
    }
}

void WorkspaceContext::selectionChanged(QWidget *source, SelectionChannel channel)
{
    if (!source || !m_sources.contains(source)) return;
    if (channel != SelectionChannel::Timeline && m_graph.source == source) dispatch(SelectionChannel::Graph);
    if (channel != SelectionChannel::Graph && m_timeline.source == source) dispatch(SelectionChannel::Timeline);
}

void WorkspaceContext::updateLocalGraphFocus()
{
    const auto *pane = m_workspace->activePane();
    if (!pane) return;
    auto *page = pane->contentWidget(pane->currentContentId());
    if (m_sources.value(page).graph) {
        if (page == m_graph.source) return;
        m_graph.source = page;
        dispatch(SelectionChannel::Graph);
    } else if (!m_graph.source && m_consumers.contains(page)
               && m_consumers.value(page).channel == SelectionChannel::Graph) {
        // Restore a hidden primary source sharing the graph pane.
        for (const auto &id : pane->contentIds()) {
            auto *candidate = pane->contentWidget(id);
            const auto prepare = m_sources.value(candidate).prepareOnRestore;
            if (!prepare) continue;
            m_graph.source = candidate;
            prepare();
            dispatch(SelectionChannel::Graph);
            break;
        }
    }
}

void WorkspaceContext::updateTimelineFocus()
{
    const auto sourceInPane = [this](const myads::PaneWidget *pane) -> QWidget * {
        if (!pane) return nullptr;
        auto *page = pane->contentWidget(pane->currentContentId());
        return m_sources.value(page).timeline ? page : nullptr;
    };
    auto *source = sourceInPane(m_workspace->activePane());
    if (!source && !m_timeline.source && hasConsumer(SelectionChannel::Timeline)) {
        for (const auto *pane : m_workspace->panes()) {
            source = sourceInPane(pane);
            if (source) break;
        }
    }
    if (!source || source == m_timeline.source) return;
    m_timeline.source = source;
    dispatch(SelectionChannel::Timeline);
}

} // namespace darkeye
