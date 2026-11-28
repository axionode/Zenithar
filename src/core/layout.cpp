#include "core/layout.h"

#include <algorithm>
#include <cstdint>

namespace zn {

std::vector<GridPos> gridPack(const std::vector<GridItem>& items, int cols, int* rowsOut) {
    cols = std::max(1, std::min(cols, 64));
    std::vector<uint64_t> occ;  // bit c of occ[r] = taken
    std::vector<GridPos> out;
    out.reserve(items.size());
    int rows = 0;
    // first row that may still have a free cell, so packing stays near linear
    size_t firstOpen = 0;
    uint64_t full = cols == 64 ? ~0ULL : ((1ULL << cols) - 1);
    for (const GridItem& it : items) {
        int w = std::clamp(it.w, 1, cols), h = std::max(1, it.h);
        uint64_t mask = (w == 64 ? ~0ULL : ((1ULL << w) - 1));
        while (firstOpen < occ.size() && occ[firstOpen] == full) ++firstOpen;
        for (size_t r = firstOpen;; ++r) {
            bool placed = false;
            for (int c = 0; c + w <= cols; ++c) {
                uint64_t m = mask << c;
                bool fits = true;
                for (int k = 0; k < h; ++k) {
                    size_t rr = r + k;
                    if (rr < occ.size() && (occ[rr] & m)) { fits = false; break; }
                }
                if (!fits) continue;
                if (occ.size() < r + h) occ.resize(r + h, 0);
                for (int k = 0; k < h; ++k) occ[r + k] |= m;
                out.push_back({c, (int)r, w, h});
                rows = std::max(rows, (int)r + h);
                placed = true;
                break;
            }
            if (placed) break;
        }
    }
    if (rowsOut) *rowsOut = rows;
    return out;
}

std::vector<int> assignLanes(const std::vector<LaneSpan>& spans, int* laneCount) {
    std::vector<int> out(spans.size(), 0);
    std::vector<std::vector<LaneSpan>> lanes;
    for (size_t i = 0; i < spans.size(); ++i) {
        const LaneSpan& s = spans[i];
        size_t l = 0;
        for (; l < lanes.size(); ++l) {
            bool clash = false;
            for (auto& o : lanes[l]) if (!(s.b < o.a || o.b < s.a)) { clash = true; break; }
            if (!clash) break;
        }
        if (l == lanes.size()) lanes.emplace_back();
        lanes[l].push_back(s);
        out[i] = (int)l;
    }
    if (laneCount) *laneCount = (int)lanes.size();
    return out;
}

}  // namespace zn
