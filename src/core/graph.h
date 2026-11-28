#pragma once
// Deterministic force-directed layout for the connections map (ADR-0010).
#include <vector>

#include "core/base.h"

namespace zn {

struct GNode {
    i64 id = 0;
    double r = 20;      // radius, used for spacing
    bool fixed = false; // keeps x, y
    double x = 0, y = 0;
};
struct GEdge { int a = 0, b = 0; double w = 1; };

void graphLayout(std::vector<GNode>& nodes, const std::vector<GEdge>& edges, int iterations = 400);

// Convex hull (monotone chain), counter-clockwise.
struct GPt { double x, y; };
std::vector<GPt> convexHull(std::vector<GPt> pts);

}  // namespace zn
