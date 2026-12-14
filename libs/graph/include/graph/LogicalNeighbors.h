#pragma once

#include <QSet>
#include <QString>

namespace darkeye::graph {

// Each hub connects its members in one logical hop.
template <typename Adjacent, typename IsHub, typename Visit>
void visitLogicalNeighbors(int index, const Adjacent &adjacent, const IsHub &isHub,
                           QSet<int> &expandedHubs, const Visit &visit)
{
    if (isHub(index)) expandedHubs.insert(index);
    for (int neighbor : adjacent(index)) {
        if (!isHub(neighbor)) {
            visit(neighbor);
        } else if (!expandedHubs.contains(neighbor)) {
            expandedHubs.insert(neighbor);
            for (int member : adjacent(neighbor)) {
                if (member != index) visit(member);
            }
        }
    }
}

} // namespace darkeye::graph
