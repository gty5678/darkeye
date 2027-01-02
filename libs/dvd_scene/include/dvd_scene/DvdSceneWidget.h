#pragma once
#include "DvdItemViewModel.h"
#include "CoverTextureCache.h"
#include "DvdInteractionController.h"
#include "motion/Motion.h"
#include "render3d/RhiSceneWidget.h"
#include <QWidget>
#include <QJsonObject>
#include <QRectF>
#include <memory>

namespace darkeye::dvd_scene {
class DvdSceneWidget final:public QWidget {
    Q_OBJECT
public:
    explicit DvdSceneWidget(QWidget *parent=nullptr);
    ~DvdSceneWidget() override;
    bool setModel(std::shared_ptr<const render3d::ModelAsset> model);
    bool setItems(QList<DvdItemViewModel> items, bool animateChanges=true);
    bool updateItem(const DvdItemViewModel &item);
    bool focusItem(const QString &id);
    void returnToShelf();
    void toggleOpen();
    [[nodiscard]] bool canExpand() const;
    void scrollToIndex(int index);
    float pixelsPerSlot() const;
    void scrollShelf(float steps);
    void setShelfOffset(float x, bool immediate=false);
    [[nodiscard]] float shelfOffset() const;
    [[nodiscard]] float shelfTargetOffset() const;
    [[nodiscard]] bool isExpanded() const;
    [[nodiscard]] bool isFullyExpanded() const;
    // Both lid hinges are within 8 degrees of their closed pose.
    [[nodiscard]] bool isNearlyClosed() const;
    [[nodiscard]] std::optional<QRectF> selectedFrontRect() const;
    [[nodiscard]] std::optional<QRectF> selectedCaseRect() const;
    [[nodiscard]] std::optional<QPointF> selectedDiscCenter() const;
    [[nodiscard]] std::optional<QPointF> selectedSpineCenter() const;
    [[nodiscard]] std::optional<QPointF> selectedInfoAnchor() const;
    void setDarkTheme(bool dark);
    // Upper layers pass the shared motion preference down; Off completes
    // focus/open/close/return immediately while keeping user drag and physics.
    void setMotionLevel(motion::MotionLevel level);
    [[nodiscard]] motion::MotionLevel motionLevel() const;
    // Reserve logical pixels below the focused case for an overlay.
    void setFocusBottomInset(int pixels);
    // Cap physical render pixels during movement. Zero uses native resolution throughout.
    void setMotionRenderPixelBudget(int maxPixels);
    // Limit the CPU cache of decoded covers. Live textures keep their source size.
    enum class StreamMode { Legacy, Spine, Predict, Budget, Resident };
    void setStreamMode(StreamMode mode);
    void configureShelfStreaming(const QString &directory,motion::MotionLevel level);
    double streamTimeMs() const;
    void traceDiskKeys();
    QJsonArray decodeTrace() const;
    QStringList diskKeys() const;
    StreamMode streamMode() const;
    void setSpineCacheDirectory(const QString &directory,qint64 budget=256LL*1024*1024);
    CoverTextureCache::Statistics coverStatistics() const;
    void invalidateCover(const QString &path);
    void setCoverBudget(quint64 bytes);
    // Drop off-screen cover cache entries and cancel pending decodes.
    void purgeCoverCache();
    [[nodiscard]] QString selectedId() const;
    [[nodiscard]] DvdInteractionController::State state() const;
    [[nodiscard]] float offsetAt(int index) const;
    [[nodiscard]] int nearestIndex(float offset) const;
    [[nodiscard]] int itemCount() const;
    [[nodiscard]] int visibleItemCount() const;
    [[nodiscard]] int pendingCovers() const;
    [[nodiscard]] quint64 cachedCoverBytes() const;
    [[nodiscard]] render3d::RhiSceneWidget *renderWidget() const;
    [[nodiscard]] const QList<DvdItemViewModel> &items() const;
signals:
    void streamFrame(const QJsonObject &frame);
    void dvdClicked(const QString &stableId);
    void dvdDoubleClicked(const QString &stableId);
    void discClicked(const QString &stableId);
    void selectionChanged(const QString &stableId);
    void stateChanged(const QString &state);
    void expandedChanged(bool expanded);
    void shelfOffsetChanged();
    void presentationChanged();
    void sceneError(const QString &message);
    void coverWarning(const QString &message);
    void expansionBlocked();
protected:
    bool eventFilter(QObject *object,QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
private:
    bool receiversForStream() const;
    std::optional<QRectF> projectedBounds(bool frontOnly) const;
    struct Impl;
    std::unique_ptr<Impl> d;
};
} // namespace darkeye::dvd_scene
