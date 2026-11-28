#include "core/graph.h"

#include <algorithm>
#include <cmath>

namespace zn {

void graphLayout(std::vector<GNode>& nodes, const std::vector<GEdge>& edges, int iterations) {
    size_t n = nodes.size();
    if (n == 0) return;
    const double kPi = 3.14159265358979;
    double ring = 120 + 40.0 * (double)n;
    for (size_t i = 0; i < n; ++i) {
        if (nodes[i].fixed) continue;
        double a = 2 * kPi * (double)i / (double)n + 0.3;
        unsigned h = (unsigned)(nodes[i].id * 2654435761u);
        double jitter = (double)(h % 1000) / 1000.0 * 30.0;
        nodes[i].x = std::cos(a) * (ring * 0.5 + jitter);
        nodes[i].y = std::sin(a) * (ring * 0.5 + jitter) * 0.75;
    }
    double k = 170;
    std::vector<double> dx(n), dy(n);
    double temp = ring * 0.25;
    for (int it = 0; it < iterations; ++it) {
        std::fill(dx.begin(), dx.end(), 0.0);
        std::fill(dy.begin(), dy.end(), 0.0);
        for (size_t i = 0; i < n; ++i)
            for (size_t j = i + 1; j < n; ++j) {
                double ex = nodes[i].x - nodes[j].x, ey = nodes[i].y - nodes[j].y;
                double d = std::max(1.0, std::sqrt(ex * ex + ey * ey));
                double minD = nodes[i].r + nodes[j].r + 60;
                double f = k * k / d + (d < minD ? (minD - d) * 4 : 0);
                dx[i] += ex / d * f; dy[i] += ey / d * f;
                dx[j] -= ex / d * f; dy[j] -= ey / d * f;
            }
        for (const GEdge& e : edges) {
            if (e.a < 0 || e.b < 0 || (size_t)e.a >= n || (size_t)e.b >= n || e.a == e.b) continue;
            double ex = nodes[e.a].x - nodes[e.b].x, ey = nodes[e.a].y - nodes[e.b].y;
            double d = std::max(1.0, std::sqrt(ex * ex + ey * ey));
            double f = d * d / k * e.w;
            dx[e.a] -= ex / d * f; dy[e.a] -= ey / d * f;
            dx[e.b] += ex / d * f; dy[e.b] += ey / d * f;
        }
        for (size_t i = 0; i < n; ++i) {
            // gentle pull to the centre keeps disconnected groups together
            dx[i] -= nodes[i].x * 0.02 * k / 10;
            dy[i] -= nodes[i].y * 0.03 * k / 10;
            if (nodes[i].fixed) continue;
            double d = std::sqrt(dx[i] * dx[i] + dy[i] * dy[i]);
            if (d < 1e-9) continue;
            double step = std::min(d, temp);
            nodes[i].x += dx[i] / d * step;
            nodes[i].y += dy[i] / d * step;
        }
        temp = std::max(1.0, temp * 0.985);
    }
}

std::vector<GPt> convexHull(std::vector<GPt> p) {
    if (p.size() < 3) return p;
    std::sort(p.begin(), p.end(), [](const GPt& a, const GPt& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    auto cross = [](const GPt& o, const GPt& a, const GPt& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    std::vector<GPt> h(2 * p.size());
    size_t k = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        while (k >= 2 && cross(h[k - 2], h[k - 1], p[i]) <= 0) --k;
        h[k++] = p[i];
    }
    for (size_t i = p.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross(h[k - 2], h[k - 1], p[i - 1]) <= 0) --k;
        h[k++] = p[i - 1];
    }
    h.resize(k - 1);
    return h;
}

}  // namespace zn
