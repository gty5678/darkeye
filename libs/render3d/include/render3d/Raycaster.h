#pragma once

#include "Camera.h"
#include "Scene.h"
#include <functional>
#include <optional>

namespace darkeye::render3d {
struct RayHit {
    NodeId node = 0;
    float distance = 0;
    QVector3D position;
};

enum class RaycastMode { Bounds, Triangles };
// Bounds is the inexpensive shelf broad phase. Triangles resolves overlapping
// boxes and holes against the actual surface, in world ray distance units.
// worldOffset can translate individual meshes for picking without moving them in the scene.
[[nodiscard]] std::optional<RayHit> raycast(const Scene &scene, const Ray &ray,
    RaycastMode mode=RaycastMode::Bounds, const std::function<bool(NodeId)> &include={},
    const std::function<QVector3D(NodeId)> &worldOffset={});
} // namespace darkeye::render3d
