#include "render3d/Animator.h"
#include <algorithm>
#include <cmath>

namespace darkeye::render3d {
Transform Animator::sample(const Track &track, double now) const
{
    const float t = float(std::clamp((now - track.start) / track.duration, 0.0, 1.0));
    float eased = t;
    switch (track.easing) {
    case Easing::SmoothStep:
        eased = t * t * (3 - 2 * t);
        break;
    case Easing::EaseInOutQuint: {
        // Smootherstep: monotonic, zero end velocity, gentle final absorption.
        const float t2 = t * t;
        const float t3 = t2 * t;
        eased = t3 * (t * (t * 6 - 15) + 10);
        break;
    }
    }
    return Transform::interpolate(track.from, track.to, eased);
}

bool Animator::animateTo(Scene &scene, NodeId id, const Transform &target,
                          double now, double duration, Easing easing)
{
    if (!scene.node(id) || !target.isFinite() || !std::isfinite(now)
        || !std::isfinite(duration) || duration < 0)
        return false;
    if (const auto it = m_tracks.find(id); it != m_tracks.end())
        scene.setTransform(id, sample(it->second, now));
    const auto from = scene.node(id)->transform;
    if (duration == 0) {
        m_tracks.erase(id);
        return scene.setTransform(id, target);
    }
    m_tracks[id] = {from, target, now, duration, easing};
    return true;
}

std::vector<NodeId> Animator::advance(Scene &scene, double now)
{
    std::vector<NodeId> finished;
    if (!std::isfinite(now))
        return finished;
    for (auto it = m_tracks.begin(); it != m_tracks.end();) {
        if (!scene.node(it->first)) {
            it = m_tracks.erase(it);
            continue;
        }
        scene.setTransform(it->first, sample(it->second, now));
        if (now >= it->second.start + it->second.duration) {
            // Set the exact endpoint; no accumulated frame deltas or drift.
            scene.setTransform(it->first, it->second.to);
            finished.push_back(it->first);
            it = m_tracks.erase(it);
        } else {
            ++it;
        }
    }
    return finished;
}
void Animator::setTarget(NodeId id, const Transform &target)
{
    if (const auto it = m_tracks.find(id); it != m_tracks.end() && target.isFinite())
        it->second.to = target;
}

void Animator::setTargetX(NodeId id, float x, bool moveStart)
{
    if (const auto it = m_tracks.find(id); it != m_tracks.end()) {
        if (moveStart)
            it->second.from.translation.setX(it->second.from.translation.x()
                + (x - it->second.to.translation.x()));
        it->second.to.translation.setX(x);
    }
}

void Animator::retargetFollowingSlot(NodeId id, const Transform &previousSlot,
                                     const Transform &currentSlot)
{
    const auto it = m_tracks.find(id);
    if (it == m_tracks.end() || !previousSlot.isFinite() || !currentSlot.isFinite())
        return;
    const QQuaternion deltaRotation = currentSlot.rotation * previousSlot.rotation.conjugated();
    auto &track = it->second;
    track.from.translation = currentSlot.translation
        + deltaRotation.rotatedVector(track.from.translation - previousSlot.translation);
    track.to.translation = currentSlot.translation
        + deltaRotation.rotatedVector(track.to.translation - previousSlot.translation);
    track.from.rotation = (deltaRotation * track.from.rotation).normalized();
    track.to.rotation = (deltaRotation * track.to.rotation).normalized();
}

void Animator::cancel(NodeId id) { m_tracks.erase(id); }
void Animator::clear() { m_tracks.clear(); }
} // namespace darkeye::render3d
