#pragma once

#include "ui/layouts/myads/DockTheme.h"
#include "ui/layouts/myads/LayoutTree.h"
#include "ui/layouts/myads/PaneWidget.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QPixmap>
#include <QPointer>
#include <QSet>
#include <QWidget>
#include <functional>
#include <optional>

class QSplitter;
class QToolButton;
class QVariantAnimation;

namespace darkeye::myads {

enum class Placement { Left, Right, Top, Bottom };
enum class SidebarSide { Left, Right };
enum class DropZone {
    Center, Left, Right, Top, Bottom,
    RootLeft, RootRight, RootTop, RootBottom
};

struct ContentConfig
{
    QString contentId{};
    QWidget *widget = nullptr;
    QString title{};
    QIcon icon{};
    bool closeable = true;
    ClosePolicy closePolicy = ClosePolicy::DeleteLater;
};

class WorkspaceWidget final : public QWidget
{
    Q_OBJECT
public:
    using ContentDescriptor = std::function<QJsonObject(const PaneWidget *, const QString &)>;
    using PaneMetadata = std::function<QJsonObject(const PaneWidget *)>;
    using ContentFactory = std::function<std::optional<ContentConfig>(const QJsonObject &)>;

    explicit WorkspaceWidget(QWidget *parent = nullptr,
                             const DockTheme &theme = {});
    ~WorkspaceWidget() override;
    [[nodiscard]] const LayoutTree &layoutTree() const noexcept;
    [[nodiscard]] PaneWidget *rootPane() const;
    [[nodiscard]] PaneWidget *activePane() const;
    void setActivePane(PaneWidget *pane);
    [[nodiscard]] PaneWidget *pane(const QString &paneId) const;
    [[nodiscard]] PaneWidget *findPaneByContentId(const QString &contentId) const;
    [[nodiscard]] QList<PaneWidget *> panes() const;

    [[nodiscard]] PaneWidget *sidebarPane(SidebarSide side) const;
    [[nodiscard]] bool isSidebarOpen(SidebarSide side) const;
    [[nodiscard]] bool isSidebar(const PaneWidget *pane) const;
    [[nodiscard]] QList<QString> visiblePaneIds() const;
    void toggleSidebar(SidebarSide side);
    void setSidebarOpen(SidebarSide side, bool open);
    void setSidebarAutoCollapse(SidebarSide side, bool enabled);
    void setSidebarToggleVisible(SidebarSide side, bool visible);

    ContentConfig createContentConfig(const QString &contentId = {});
    bool fillPane(PaneWidget *pane, const ContentConfig &content);
    void beginLayoutUpdate();
    void endLayoutUpdate();
    PaneWidget *split(PaneWidget *pane, Placement placement, int percent = 50);
    bool moveContent(const QString &sourcePaneId, const QString &contentId,
                     const QString &targetPaneId, DropZone zone, int insertionIndex = -1);
    bool resetToSingleEmptyPane();
    // Ask the docked pages to approve closing the window, keeping the layout available to save.
    bool requestWindowClose();

    [[nodiscard]] QJsonObject layoutDocument(const ContentDescriptor &descriptor = {},
                                             const PaneMetadata &metadata = {}) const;
    bool saveLayout(const QString &path,
                    const ContentDescriptor &descriptor = {},
                    const PaneMetadata &metadata = {},
                    QString *errorMessage = nullptr) const;
    bool loadLayout(const QString &path, const ContentFactory &factory = {},
                    QString *errorMessage = nullptr);
    // A page can veto replacement. A veto returns false with an empty error message.
    bool restoreLayout(const QJsonObject &document, const ContentFactory &factory,
                       QString *errorMessage = nullptr);
    void applyTheme(const DockTheme &theme);
    [[nodiscard]] DockTheme theme() const;
    // Internal physical-pixel budget for before+after transition snapshots.
    // Exceeding it falls back to themed placeholders instead of grabbing.
    static constexpr qint64 DefaultLayoutSnapshotPixelBudget = 16'000'000;
    void setLayoutSnapshotPixelBudget(qint64 budgetPixels);
    [[nodiscard]] qint64 layoutSnapshotPixelBudget() const noexcept;
    [[nodiscard]] static DropZone hitTest(const QRect &paneRect,
                                          const QPoint &position);
    [[nodiscard]] static QRect previewRectForZone(const QRect &area,
                                                  DropZone zone);
    // Pure, window-independent heavy-page detection used for placeholder transitions.
    [[nodiscard]] static bool usesLayoutPlaceholder(const QWidget *contentWidget);
    void showDropPreview(PaneWidget *target, DropZone zone);
    void hideDropPreview();

signals:
    void contentClosed(const QString &contentId);
    void layoutChanged();
    void layoutPreferencesChanged();
    void contentMoved(const QString &contentId, const QString &paneId);
    void activeContentChanged();
    void activePaneChanged(const QString &paneId);
    void tabContextMenuCreated(QMenu *menu, const QString &contentId);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    class PreviewOverlay;
    class LayoutTransitionOverlay;
    // Edge a newly created pane grows out of during a layout transition.
    // Center collapses toward the middle of its final rectangle.
    enum class TransitionEdge { Left, Right, Top, Bottom, Center };
    struct LayoutPaneSnapshot {
        QRect rect;
        QPixmap pixmap;
        bool placeholder = false;
    };
    using LayoutSnapshot = QHash<QString, LayoutPaneSnapshot>;
    WorkspaceWidget(QWidget *parent, const DockTheme &theme, bool createSidebars);
    void updateWorkspaceMargins();
    void updateActiveTabEmphasis();
    struct Sidebar {
        LayoutTree tree;
        QWidget *host = nullptr;
        QWidget *root = nullptr;
        bool open = false;
        // Fraction of the sidebar's target width currently shown (0 closed, 1 open).
        double progress = 0.0;
    };
    void createSidebars(LayoutTree left = {}, LayoutTree right = {});
    void hideSidebar(QWidget *host);
    void openSidebar(SidebarSide side);
    void animateSidebar(SidebarSide side, double target);
    void finishSidebarAnimation(SidebarSide side);
    [[nodiscard]] SidebarSide sideFor(const Sidebar &sidebar) const;
    [[nodiscard]] const Sidebar &sidebar(SidebarSide side) const;
    Sidebar &sidebar(SidebarSide side);
    [[nodiscard]] bool sidebarAutoCollapse(SidebarSide side) const;
    [[nodiscard]] const Sidebar *sidebarFor(const QString &paneId) const;
    LayoutTree &treeFor(const QString &paneId);
    void applySidebarWidths();
    void placeSidebarToggles();
    void updateSidebarToggles();
    void rebuild(bool preserveContents = true);
    void rebuild(LayoutTree &tree, bool preserveContents = true);
    QWidget *buildNode(const std::shared_ptr<LayoutNode> &node, bool sidebar);
    PaneWidget *createPane(const QString &paneId, bool sidebar);
    void connectPane(PaneWidget *pane);
    void connectSplitters(QWidget *widget, const std::shared_ptr<LayoutNode> &node);
    QString nextPaneId() const;
    QString nextContentId();
    void handleDragMove(PaneWidget *target, const QPoint &globalPosition);
    void handleDrop(PaneWidget *target, const QPoint &globalPosition,
                    const QString &sourcePaneId, const QString &contentId);
    DropZone dropZone(PaneWidget *target, const QPoint &globalPosition) const;
    QRect previewRect(PaneWidget *target, DropZone zone) const;
    void removeEmptyPane(const QString &paneId);
    struct DockedContent {
        QPointer<PaneWidget> pane;
        QString id;
        QPointer<QWidget> widget;
        bool operator==(const DockedContent &) const = default;
    };
    [[nodiscard]] QList<DockedContent> dockedContents() const;
    bool requestContentClose(const QList<DockedContent> &contents, const QSet<QWidget *> &reused);
    [[nodiscard]] LayoutSnapshot captureLayoutSnapshot(const QSet<QString> *onlyPaneIds = nullptr,
                                                       bool grabImages = true);
    [[nodiscard]] bool capturePaneSnapshot(PaneWidget *pane, LayoutPaneSnapshot &entry);
    void resetLayoutSnapshotStats();
    void publishLayoutSnapshotStats();
    void settleWorkspaceLayout();
    void animateLayoutTransition(const LayoutSnapshot &before,
                                 const QSet<QString> &changedPanes = {},
                                 const QHash<QString, TransitionEdge> &entering = {});

    LayoutTree m_tree;
    static constexpr double DefaultSidebarWidthRatio = 0.22;

    QSplitter *m_sidebarSplitter = nullptr;
    QVariantAnimation *m_leftSidebarAnimation = nullptr;
    QVariantAnimation *m_rightSidebarAnimation = nullptr;
    QWidget *m_center = nullptr;
    QWidget *m_rootWidget = nullptr;
    Sidebar m_leftSidebar;
    Sidebar m_rightSidebar;
    double m_leftWidthRatio = DefaultSidebarWidthRatio;
    double m_rightWidthRatio = DefaultSidebarWidthRatio;
    QToolButton *m_leftSidebarToggle = nullptr;
    QToolButton *m_rightSidebarToggle = nullptr;
    bool m_leftSidebarAutoCollapse = false;
    bool m_rightSidebarAutoCollapse = false;
    QHash<QString, PaneWidget *> m_panes;
    QHash<QString, PaneWidget *> m_reusablePanes;
    PreviewOverlay *m_preview = nullptr;
    LayoutTransitionOverlay *m_layoutTransition = nullptr;
    LayoutSnapshot m_batchLayoutSnapshot;
    QSet<QString> m_batchCapturedPanes;
    QHash<QString, TransitionEdge> m_batchEntering;
    qint64 m_layoutSnapshotBudgetPixels = DefaultLayoutSnapshotPixelBudget;
    qint64 m_layoutSnapshotPixelsUsed = 0;
    qint64 m_layoutSnapshotPhysicalPixels = 0;
    int m_layoutSnapshotGrabs = 0;
    int m_layoutSnapshotPlaceholders = 0;
    QElapsedTimer m_layoutSnapshotTimer;
    QPointer<QWidget> m_dockDragTarget;
    DockTheme m_theme;
    QString m_activePaneId;
    bool m_nestedWorkspace = false;
    int m_contentCounter = 0;
    int m_layoutUpdateDepth = 0;
    QSet<LayoutTree *> m_pendingLayoutRebuilds;
    bool m_layoutTransitionInProgress = false;
};

} // namespace darkeye::myads

