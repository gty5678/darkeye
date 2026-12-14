#pragma once

#include "darkeye_ui/base/LazyWidget.h"

#include <QSet>
#include <QPointF>
#include <QList>

class QShowEvent;
class QResizeEvent;
class QAction;
class QLabel;
class QMenu;

namespace darkeye {
class ThemeService;
class StateToggleButton;
class ForceViewSettingsPanel;
namespace graph {
class GraphManager;
}
namespace graph_view {
class GraphViewWidget;
}
namespace settings {
class Paths;
}

/** Python ForceDirectPage equivalent: page-only controls around GraphViewWidget. */
class ForceDirectPage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit ForceDirectPage(ThemeService &themeService, graph::GraphManager &graphManager,
                             QWidget *parent = nullptr, const settings::Paths *paths = nullptr);
    void refreshGraph();
    void setEgoGraph(const QString &centerId, int radius = -1);
    void showFilteredWorks(QSet<qint64> workIds);
    void showFilteredActresses(const QSet<qint64> &actressIds);
    void showEmptyGraph();

signals:
    void workRequested(qint64 workId);
    void actressRequested(qint64 actressId);
    void dvdBrowseRequested(qint64 workId);
    void workEditRequested(qint64 workId);
    void actressEditRequested(qint64 actressId);

private:
    void lazyLoad() override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void applyTheme();
    void openNodeDetails(const QString &nodeId);
    void showNodeMenu(const QString &nodeId, const QPoint &globalPos);
    void populateCanvasMenu(QMenu *menu);
    void searchNodes();
    void rememberView();
    void restorePreviousView();
    void updateOverlayGeometry();

    struct ViewState {
        QPointF center;
        float zoom;
        QSet<QString> expandedNodes;
    };
    QList<ViewState> m_viewHistory;

    ThemeService &m_themeService;
    graph::GraphManager &m_graphManager;
    graph_view::GraphViewWidget *m_graphView = nullptr;
    QAction *m_searchAction = nullptr;
    QAction *m_fitAction = nullptr;
    QAction *m_centerAction = nullptr;
    QLabel *m_loadingOverlay = nullptr;
    StateToggleButton *m_settingsButton = nullptr;
    ForceViewSettingsPanel *m_settingsPanel = nullptr;
    int m_egoRadius = 3;
    bool m_loadFailed = false;
    bool m_needsRefresh = false;
};

} // namespace darkeye
