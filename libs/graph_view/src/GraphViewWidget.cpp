#include "graph_view/GraphViewWidget.h"

#include "graph_view/ForceViewRhiWidget.h"
#include "motion/Motion.h"

#include <QShowEvent>
#include <QLabel>
#include <QPixmap>
#include <QTimer>
#include <QVBoxLayout>

#include <utility>

namespace darkeye::graph_view {

GraphViewWidget::GraphViewWidget(const graph::GraphStore &store, QWidget *parent)
    : QWidget(parent), m_session(store),
      m_view(new ForceViewRhiWidget(this)), m_presenter(*m_view)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_view);
    m_nodeImage = new QLabel(this);
    m_nodeImage->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_nodeImage->setAlignment(Qt::AlignCenter);
    m_nodeImage->setStyleSheet(QStringLiteral("background: transparent;"));
    m_nodeImage->hide();
    m_nodeImagePositionTimer = new QTimer(this);
    m_nodeImagePositionTimer->setInterval(16);
    connect(m_nodeImagePositionTimer, &QTimer::timeout, this,
            &GraphViewWidget::updateNodeImagePosition);
    connect(m_view, &ForceViewRhiWidget::nodeLeftClicked, this,
            [this](const QString &nodeId) {
                hideNodeImage();
                emit nodeLeftClicked(nodeId);
            });
    connect(m_view, &ForceViewRhiWidget::nodeHoveredWithInfo, this,
            [this](const QString &nodeId, float, float, float radius, float, bool dragging) {
                if (m_view->motionLevel() != darkeye::motion::MotionLevel::Full) {
                    hideNodeImage();
                    return;
                }
                showNodeImage(nodeId, radius, dragging);
            });
    m_view->setRelationStyle(store.rules());
}

void GraphViewWidget::setEgoGraph(const QString &centerId, int radius, bool prepareWhileHidden)
{
    if (m_session.filterMode() == graph::GraphFilterMode::Ego
        && m_style.centerId == centerId && m_egoRadius == radius
        && m_prepareWhileHidden == prepareWhileHidden) return;
    m_prepareWhileHidden = prepareWhileHidden;
    m_session.setFilterMode(graph::GraphFilterMode::Ego);
    m_session.setEgoCenter(centerId);
    m_session.setEgoRadius(radius);
    m_egoRadius = radius;
    m_style.centerId = centerId;
    reloadView();
}

void GraphViewWidget::showNeighborhood(QSet<QString> ids, QString seedGroup, QString neighborGroup)
{
    const bool changed = m_session.setSeeds(std::move(ids), std::move(seedGroup), std::move(neighborGroup));
    if (!changed && m_session.filterMode() == graph::GraphFilterMode::Neighborhood) return;
    m_session.setFilterMode(graph::GraphFilterMode::Neighborhood);
    m_style.centerId.clear();
    reloadView();
}

void GraphViewWidget::showEmpty()
{
    if (m_session.filterMode() == graph::GraphFilterMode::Empty) return;
    m_session.setFilterMode(graph::GraphFilterMode::Empty);
    m_style.centerId.clear();
    reloadView();
}

void GraphViewWidget::setEgoRadius(int radius)
{
    if (m_egoRadius == radius) return;
    m_egoRadius = radius;
    m_session.setEgoRadius(radius);
    if (m_session.filterMode() != graph::GraphFilterMode::Ego) return;
    if (!m_loaded || m_pendingVisibleLoad || m_view->getNodeIds().isEmpty()) {
        reloadView();
        return;
    }

    hideNodeImage();
    m_presenter.apply(m_session.refresh(), m_style, /*preserveLayout=*/true);
    emit visibleGraphChanged();
    m_pendingStoreChange = false;
}

void GraphViewWidget::setNodeColor(const QString &group, const QColor &color)
{
    if (group == QStringLiteral("center")) m_style.centerColor = color;
    else if (group == QStringLiteral("default")) m_style.defaultColor = color;
    else m_style.groupColors.insert(group, color);
    // Appearance changes must preserve positions, camera and simulation state.
    // A pending initial/full load will pick up m_style when it runs.
    if (m_loaded) m_presenter.updateColors(m_session.snapshot(), m_style);
}

void GraphViewWidget::setImageOverlayEnabled(bool enabled)
{
    m_imageOverlayEnabled = enabled;
    // Match Python's image-overlay switch: hiding is immediate, and no
    // position updates remain active while the feature is disabled.
    if (!m_imageOverlayEnabled) hideNodeImage();
}

ForceViewRhiWidget *GraphViewWidget::view() const noexcept
{
    return m_view;
}

void GraphViewWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_pendingVisibleLoad && !m_pendingStoreChange && m_loaded) {
        // Hidden preparation already started the layout and atlas build. Fit
        // the prepared positions to the now-visible viewport without reloading.
        if (m_prepareWhileHidden) m_view->fitInitialViewToContent();
        return;
    }

    // QRhiWidget only owns a QRhi after it has become visible. Mirror the
    // Python widget's first-show retry instead of calling setGraph while this
    // stacked page is hidden.
    QTimer::singleShot(0, this, [this] {
        if (isVisible()) {
            if (m_pendingVisibleLoad || !m_loaded) {
                loadVisibleSnapshot();
            } else if (m_pendingStoreChange) {
                applyStoreChange();
            }
        }
    });
}

void GraphViewWidget::setExpandedNodes(QSet<QString> nodeIds)
{
    if (m_session.expandedNodes() == nodeIds) return;
    m_session.setExpandedNodes(std::move(nodeIds));
    hideNodeImage();
    m_presenter.apply(m_session.refresh(), m_style, /*preserveLayout=*/true);
    emit visibleGraphChanged();
}

void GraphViewWidget::reloadView()
{
    m_session.setExpandedNodes({});
    if ((!isVisible() && !m_prepareWhileHidden) || width() <= 0 || height() <= 0) {
        m_pendingVisibleLoad = true;
        return;
    }
    loadVisibleSnapshot();
}

void GraphViewWidget::applyStoreChange()
{
    hideNodeImage();
    if (!m_loaded || m_pendingVisibleLoad) {
        m_pendingVisibleLoad = true;
        return;
    }
    if ((!isVisible() && !m_prepareWhileHidden) || width() <= 0 || height() <= 0) {
        // Keep the previous session snapshot and renderer positions. Coalesce
        // hidden updates into one delta when this view becomes visible again.
        m_pendingStoreChange = true;
        return;
    }

    // The initial visible load can legitimately happen before the
    // asynchronous database load completes.  In that case setGraph(0, ...)
    // clears the QRhi view's PhysicsState.  apply_diff_runtime deliberately
    // has no state to apply an "add node" delta to, so the first real graph
    // would otherwise be dropped and remain blank until a later refresh.
    // Python handles this path by issuing a complete setGraph on its first
    // dataReady notification.  Do the same here, then retain diffs for every
    // subsequent non-empty graph update.
    if (m_view->getNodeIds().isEmpty()) {
        loadVisibleSnapshot();
        return;
    }
    m_presenter.apply(m_session.refresh(), m_style);
    emit visibleGraphChanged();
    m_pendingStoreChange = false;
}

void GraphViewWidget::showNodeImage(const QString &nodeId, float radius, bool dragging)
{
    const QImage image = m_imageOverlayEnabled && !dragging && !nodeId.isEmpty() && m_preview
        ? m_preview(nodeId) : QImage{};
    if (image.isNull()) {
        hideNodeImage();
        return;
    }
    m_nodeImage->setFixedSize(image.size());
    m_nodeImage->setPixmap(QPixmap::fromImage(image));
    m_hoveredNodeId = nodeId;
    m_hoveredNodeRadius = radius;
    updateNodeImagePosition();
    m_nodeImage->show();
    m_nodeImage->raise();
    m_nodeImagePositionTimer->start();
}

void GraphViewWidget::updateNodeImagePosition()
{
    if (m_hoveredNodeId.isEmpty() || m_nodeImage == nullptr) return;
    const QPointF position = m_view->getNodePosition(m_hoveredNodeId);
    if (position.isNull()) return;
    const float zoom = m_view->getZoom();
    const qreal screenX = (position.x() - m_view->getPanX()) * zoom + m_view->width() / 2.0;
    const qreal screenY = (position.y() - m_view->getPanY()) * zoom + m_view->height() / 2.0;
    m_nodeImage->move(qRound(screenX - m_nodeImage->width() / 2.0),
                      qRound(screenY - m_hoveredNodeRadius * zoom
                             - m_nodeImage->height() - 20.0));
}

void GraphViewWidget::invalidatePreview()
{
    if (!m_hoveredNodeId.isEmpty()) showNodeImage(m_hoveredNodeId, m_hoveredNodeRadius, false);
}

void GraphViewWidget::hideNodeImage()
{
    m_hoveredNodeId.clear();
    if (m_nodeImage != nullptr) m_nodeImage->hide();
    if (m_nodeImagePositionTimer != nullptr) m_nodeImagePositionTimer->stop();
}

void GraphViewWidget::loadVisibleSnapshot()
{
    if ((!isVisible() && !m_prepareWhileHidden) || width() <= 0 || height() <= 0) {
        m_pendingVisibleLoad = true;
        return;
    }
    m_view->setInitialFitMode(m_session.filterMode() == graph::GraphFilterMode::All
                                 ? ForceViewRhiWidget::FitViewMode::GlobalInitial
                                 : ForceViewRhiWidget::FitViewMode::Initial);
    m_presenter.load(m_session.reload(), m_style);
    emit viewReloaded();
    emit visibleGraphChanged();
    m_loaded = true;
    m_pendingVisibleLoad = false;
    m_pendingStoreChange = false;
    m_view->fitInitialViewToContent();
    m_view->update();
}

} // namespace darkeye::graph_view
