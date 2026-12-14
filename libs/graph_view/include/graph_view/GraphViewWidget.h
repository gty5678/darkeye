#pragma once

#include "graph/GraphViewSession.h"
#include "graph_view/GraphViewPresenter.h"

#include <QWidget>
#include <functional>
#include <utility>

class QLabel;
class QTimer;

class ForceViewRhiWidget;
class QShowEvent;

namespace darkeye::graph_view {

/** Presentation adapter: graph store in, QRhi graph view out. */
class GraphViewWidget final : public QWidget
{
    Q_OBJECT

public:
    explicit GraphViewWidget(const graph::GraphStore &store, QWidget *parent = nullptr);

    /** Prepare CPU data, simulation and font atlas while hidden when requested. */
    void setEgoGraph(const QString &centerId, int radius = 1, bool prepareWhileHidden = false);
    void showNeighborhood(QSet<QString> ids, QString seedGroup, QString neighborGroup);
    void showEmpty();
    void setEgoRadius(int radius);
    void setNodeColor(const QString &group, const QColor &color);
    /** Enable or disable the image overlay shown while hovering a graph node. */
    void setImageOverlayEnabled(bool enabled);
    void setPreviewProvider(std::function<QImage(const QString &)> provider)
    {
        m_preview = std::move(provider);
    }
    void applyStoreChange();
    void invalidatePreview();
    [[nodiscard]] const QSet<QString> &expandedNodes() const { return m_session.expandedNodes(); }
    void setExpandedNodes(QSet<QString> nodeIds);
    [[nodiscard]] ForceViewRhiWidget *view() const noexcept;

signals:
    void nodeLeftClicked(const QString &nodeId);
    void viewReloaded();
    void visibleGraphChanged();

private:
    void showEvent(QShowEvent *event) override;
    void reloadView();
    void loadVisibleSnapshot();
    void showNodeImage(const QString &nodeId, float radius, bool dragging);
    void updateNodeImagePosition();
    void hideNodeImage();
    std::function<QImage(const QString &)> m_preview;
    graph::GraphViewSession m_session;
    ForceViewRhiWidget *m_view = nullptr;
    GraphViewPresenter m_presenter;
    GraphViewStyle m_style;
    int m_egoRadius = 2;
    bool m_loaded = false;
    bool m_pendingVisibleLoad = false;
    bool m_pendingStoreChange = false;
    bool m_prepareWhileHidden = false;
    bool m_imageOverlayEnabled = true;
    QString m_hoveredNodeId;
    float m_hoveredNodeRadius = 0.0F;
    QLabel *m_nodeImage = nullptr;
    QTimer *m_nodeImagePositionTimer = nullptr;
};

} // namespace darkeye::graph_view
