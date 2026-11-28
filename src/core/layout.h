#pragma once
// Pure layout algorithms: note grid packing (ADR-0009), lanes of multi-day tasks (ADR-0007).
#include <vector>

namespace zn {

struct GridItem { int w = 1, h = 1; };
struct GridPos { int col = 0, row = 0, w = 1, h = 1; };

// First-fit dense packing in item order. Widths are clamped to the column count.
std::vector<GridPos> gridPack(const std::vector<GridItem>& items, int cols, int* rowsOut = nullptr);

// Inclusive column spans; returns a lane per span (spans are placed in the given order).
struct LaneSpan { int a = 0, b = 0; };
std::vector<int> assignLanes(const std::vector<LaneSpan>& spans, int* laneCount = nullptr);

}  // namespace zn
