#pragma once

#include "Scene.h"
#include <map>

namespace darkeye::render3d {

class Animator {
public:
    // Default smoothstep keeps every existing scene on its original curve.
    // EaseInOutQuint adds a slightly longer deceleration tail for the DVD lid
    // close without overshooting the hinge limit.
    enum class Easing { SmoothStep, EaseInOutQuint };
    // Times are monotonic seconds supplied by the controller. Retargeting
    // samples an existing animation at 'now' before replacing it.
    bool animateTo(Scene &scene, NodeId id, const Transform &target,
                   double now, double duration, Easing easing = Easing::SmoothStep);
    std::vector<NodeId> advance(Scene &scene, double now);
    void setTarget(NodeId id, const Transform &target);
    void setTargetX(NodeId id, float x, bool moveStart=false);
    // Translate and rotate an in-flight relative trajectory so it follows a
    // slot whose world transform moved while the case is inserting.
    void retargetFollowingSlot(NodeId id, const Transform &previousSlot,
                               const Transform &currentSlot);
    void cancel(NodeId id);
    void clear();
    [[nodiscard]] bool active() const { return !m_tracks.empty(); }
    [[nodiscard]] bool active(NodeId id) const { return m_tracks.contains(id); }

private:
    struct Track { Transform from, to; double start = 0, duration = 0; Easing easing = Easing::SmoothStep; };
    [[nodiscard]] Transform sample(const Track &track, double now) const;
    std::map<NodeId, Track> m_tracks;
};
} // namespace darkeye::render3d
